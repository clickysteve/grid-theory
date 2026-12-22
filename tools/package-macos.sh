#!/usr/bin/env bash
# -----------------------------------------------------------------------------
# package-macos.sh: build, sign, package and notarise Grid Theory for macOS.
#
# Produces one installer, dist/Grid_Theory_<version>.pkg, holding all four
# plugins (each one an installer choice, all ticked by default):
#   Grid Theory.component          AU MIDI FX (aumi)      /Library/Audio/Plug-Ins/Components
#   Grid Theory Capture.component  AU Instrument (aumu)   /Library/Audio/Plug-Ins/Components
#   Grid Theory Capture.vst3       VST3                   /Library/Audio/Plug-Ins/VST3
#   Grid Theory Capture.clap       CLAP                   /Library/Audio/Plug-Ins/CLAP
#
# Used by .github/workflows/release.yml, and runnable on a Mac by hand.
#
# Environment:
#   GT_VERSION           version string for the pkg name + receipts
#                        (default: project VERSION from CMakeLists.txt)
#   GT_APP_IDENTITY      "Developer ID Application: ..." (default: first one
#                        found in the keychain)
#   GT_INSTALLER_IDENTITY "Developer ID Installer: ..." (default: first one
#                        found in the keychain)
#   Notarisation, one of:
#     GT_NOTARY_PROFILE  a `xcrun notarytool store-credentials` profile name
#     GT_NOTARY_KEY_PATH + GT_NOTARY_KEY_ID + GT_NOTARY_ISSUER
#                        App Store Connect API key (.p8)
#     GT_NOTARY_APPLE_ID + GT_NOTARY_PASSWORD + GT_NOTARY_TEAM_ID
#                        Apple ID + app-specific password
#
# Flags:
#   --skip-build     package what is already in build_release/
#   --no-notarize    sign + package only (local smoke test)
#
# Local example:
#   GT_NOTARY_PROFILE=GRIDTHEORY_NOTARY tools/package-macos.sh
# -----------------------------------------------------------------------------
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$REPO_ROOT"

SKIP_BUILD=0
NOTARIZE=1
for arg in "$@"; do
    case "$arg" in
        --skip-build)  SKIP_BUILD=1 ;;
        --no-notarize) NOTARIZE=0 ;;
        *) echo "unknown flag: $arg" >&2; exit 2 ;;
    esac
done

log() { printf '\n[package-macos] %s\n' "$*"; }
die() { printf '\n[package-macos] ERROR: %s\n' "$*" >&2; exit 1; }

[[ "$(uname)" == "Darwin" ]] || die "macOS only"

CMAKE_VERSION="$(sed -nE 's/^project\(GridTheory VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)"
[[ -n "$CMAKE_VERSION" ]] || die "could not read project VERSION from CMakeLists.txt"
VERSION="${GT_VERSION:-$CMAKE_VERSION}"
# Receipts want a plain dotted version; the pkg file name keeps any suffix.
RECEIPT_VERSION="$CMAKE_VERSION"

BUILD_DIR="$REPO_ROOT/build_release"
STAGE="$BUILD_DIR/pkgstage"
DIST="$REPO_ROOT/dist"
PKG_NAME="Grid_Theory_${VERSION}.pkg"

# ---------- identities -------------------------------------------------------
find_identity() { # $1 = policy, $2 = label prefix
    security find-identity -v -p "$1" 2>/dev/null \
        | sed -nE "s/^ *[0-9]+\) [0-9A-F]+ \"($2[^\"]*)\"$/\1/p" | head -n 1
}
APP_ID="${GT_APP_IDENTITY:-$(find_identity codesigning 'Developer ID Application')}"
INST_ID="${GT_INSTALLER_IDENTITY:-$(find_identity basic 'Developer ID Installer')}"
[[ -n "$APP_ID"  ]] || die "no 'Developer ID Application' identity in the keychain"
[[ -n "$INST_ID" ]] || die "no 'Developer ID Installer' identity in the keychain"
log "Version:   $VERSION"
log "Signing:   $APP_ID"
log "Installer: $INST_ID"

# ---------- notary credentials (checked now, before a long build) ------------
if [[ $NOTARIZE -eq 1 ]]; then
    if [[ -n "${GT_NOTARY_PROFILE:-}" ]]; then
        AUTH=(--keychain-profile "$GT_NOTARY_PROFILE")
    elif [[ -n "${GT_NOTARY_KEY_PATH:-}" ]]; then
        AUTH=(--key "$GT_NOTARY_KEY_PATH" --key-id "${GT_NOTARY_KEY_ID:?}" --issuer "${GT_NOTARY_ISSUER:?}")
    elif [[ -n "${GT_NOTARY_APPLE_ID:-}" ]]; then
        AUTH=(--apple-id "$GT_NOTARY_APPLE_ID" --password "${GT_NOTARY_PASSWORD:?}" --team-id "${GT_NOTARY_TEAM_ID:?}")
    else
        die "no notary credentials (see the header of this script), or pass --no-notarize"
    fi
    log "Checking notary credentials"
    # `history` exits 0 even on an HTTP error, so look at what it printed.
    NOTARY_CHECK="$(xcrun notarytool history "${AUTH[@]}" 2>&1 || true)"
    if grep -qiE '^error|status code' <<<"$NOTARY_CHECK"; then
        printf '%s\n' "$NOTARY_CHECK" >&2
        die "notary credentials rejected (a 403 'agreement' error means: sign the latest agreement at developer.apple.com/account)"
    fi
fi

# ---------- build ------------------------------------------------------------
if [[ $SKIP_BUILD -eq 0 ]]; then
    [[ -e JUCE ]] || die "JUCE not found at ./JUCE (clone or symlink it first)"
    log "Preflight"
    /usr/bin/python3 tools/preflight.py
    log "Configure (Xcode, universal)"
    # No copy into ~/Library/Audio/Plug-Ins: a dev copy there would shadow
    # the installed plugins.
    cmake -B "$BUILD_DIR" -G Xcode -DGT_COPY_PLUGIN_AFTER_BUILD=OFF
    log "Build (Release)"
    cmake --build "$BUILD_DIR" --config Release \
        --target GridTheory_AU GridTheoryInst_AU GridTheoryInst_VST3 GridTheoryInst_CLAP \
        -- -quiet
fi

AU_FX="$BUILD_DIR/GridTheory_artefacts/Release/AU/Grid Theory.component"
AU_INST="$BUILD_DIR/GridTheoryInst_artefacts/Release/AU/Grid Theory Capture.component"
VST3="$BUILD_DIR/GridTheoryInst_artefacts/Release/VST3/Grid Theory Capture.vst3"
CLAP="$BUILD_DIR/GridTheoryInst_artefacts/Release/CLAP/Grid Theory Capture.clap"
for b in "$AU_FX" "$AU_INST" "$VST3" "$CLAP"; do
    [[ -d "$b" ]] || die "missing build product: $b"
done

# ---------- sign the bundles -------------------------------------------------
ENT="$REPO_ROOT/Resources/GridTheory.entitlements"
sign_bundle() {
    log "codesign $(basename "$1")"
    /usr/bin/codesign --force --options runtime --timestamp \
        --entitlements "$ENT" --sign "$APP_ID" "$1"
    /usr/bin/codesign --verify --strict --verbose=2 "$1"
}
for b in "$AU_FX" "$AU_INST" "$VST3" "$CLAP"; do sign_bundle "$b"; done

for b in "$AU_FX" "$AU_INST" "$VST3" "$CLAP"; do
    lipo -info "$(find "$b/Contents/MacOS" -type f | head -n 1)"
done

# ---------- component packages ----------------------------------------------
rm -rf "$STAGE"
mkdir -p "$STAGE/pkgs" "$DIST"

# $1 bundle, $2 pkg identifier, $3 install dir, $4 output pkg, $5 scripts dir (optional)
component_pkg() {
    local bundle="$1" ident="$2" dest="$3" out="$4" scripts="${5:-}"
    local root="$STAGE/root-$ident" plist="$STAGE/$ident.plist"
    mkdir -p "$root"
    # Leave quarantine and other extended attributes behind. (macOS re-adds
    # com.apple.provenance on its own; Installer restores that as an xattr.)
    ditto --norsrc --noextattr --noqtn "$bundle" "$root/$(basename "$bundle")"
    # Not relocatable: otherwise Installer "upgrades" a copy it finds
    # elsewhere on disk (a dev build in ~/Library, say) instead of
    # installing into /Library.
    pkgbuild --analyze --root "$root" "$plist" >/dev/null
    local i=0
    while /usr/libexec/PlistBuddy -c "Print :$i" "$plist" >/dev/null 2>&1; do
        # replace = add or overwrite: newer pkgbuild omits the key entirely
        /usr/bin/plutil -replace "$i.BundleIsRelocatable" -bool NO "$plist"
        i=$((i + 1))
    done
    local args=(--root "$root" --component-plist "$plist" --identifier "$ident"
                --version "$RECEIPT_VERSION" --install-location "$dest")
    [[ -n "$scripts" ]] && args+=(--scripts "$scripts")
    log "pkgbuild $(basename "$out")"
    pkgbuild "${args[@]}" "$STAGE/pkgs/$out"
}

SCRIPTS="$STAGE/scripts-au"
mkdir -p "$SCRIPTS"
cp "$REPO_ROOT/Resources/pkg-scripts/postinstall" "$SCRIPTS/postinstall"
chmod +x "$SCRIPTS/postinstall"

component_pkg "$AU_FX"   com.amfas.gridtheory.au           /Library/Audio/Plug-Ins/Components GridTheory_AU.pkg          "$SCRIPTS"
component_pkg "$AU_INST" com.amfas.gridtheory.capture.au   /Library/Audio/Plug-Ins/Components GridTheoryCapture_AU.pkg   "$SCRIPTS"
component_pkg "$VST3"    com.amfas.gridtheory.capture.vst3 /Library/Audio/Plug-Ins/VST3       GridTheoryCapture_VST3.pkg
component_pkg "$CLAP"    com.amfas.gridtheory.capture.clap /Library/Audio/Plug-Ins/CLAP       GridTheoryCapture_CLAP.pkg

# ---------- product archive --------------------------------------------------
RES="$STAGE/resources"
mkdir -p "$RES"
cp "$REPO_ROOT/Resources/pkg/welcome.txt" "$RES/"
sed "s/@VERSION@/$VERSION/g" "$REPO_ROOT/Resources/pkg/Distribution.xml" > "$STAGE/Distribution.xml"

OUT="$DIST/$PKG_NAME"
rm -f "$OUT"
log "productbuild $PKG_NAME"
productbuild --distribution "$STAGE/Distribution.xml" \
    --resources "$RES" --package-path "$STAGE/pkgs" \
    --sign "$INST_ID" --timestamp "$OUT"
pkgutil --check-signature "$OUT"

# ---------- notarise ---------------------------------------------------------
if [[ $NOTARIZE -eq 1 ]]; then
    log "notarytool submit (waits for Apple, usually a few minutes)"
    RESULT="$STAGE/notary.json"
    set +e
    xcrun notarytool submit "$OUT" "${AUTH[@]}" --wait --timeout 1h \
        --output-format json > "$RESULT"
    set -e
    cat "$RESULT"; echo
    STATUS="$(/usr/bin/plutil -extract status raw -o - "$RESULT" 2>/dev/null || echo unknown)"
    SUB_ID="$(/usr/bin/plutil -extract id raw -o - "$RESULT" 2>/dev/null || echo)"
    if [[ "$STATUS" != "Accepted" ]]; then
        [[ -n "$SUB_ID" ]] && xcrun notarytool log "$SUB_ID" "${AUTH[@]}" || true
        die "notarisation status: $STATUS"
    fi

    log "staple"
    xcrun stapler staple "$OUT"
    xcrun stapler validate "$OUT"
    spctl --assess --type install --verbose=2 "$OUT"
fi

( cd "$DIST" && shasum -a 256 "$PKG_NAME" > "$PKG_NAME.sha256" )
log "Done: $OUT"
