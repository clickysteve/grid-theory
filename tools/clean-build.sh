#!/usr/bin/env bash
# -----------------------------------------------------------------------------
# Grid Theory — clean-build + AU registration diagnostic
#
# Lives in tools/ (tracked) since 2026-12-22: it used to sit in the gitignored
# _local/, so a fresh checkout had no build pipeline and go.sh failed with
# exit 127. Logs still go to _local/ (created on demand, still gitignored).
#
# Nukes every cache that could hold a stale version, rebuilds, installs,
# runs AU validation, and tees the whole thing to _local/build.log so you
# can attach it rather than copy-paste.
#
# Usage:
#   tools/clean-build.sh             # Debug build
#   tools/clean-build.sh --release   # Release build
#   tools/clean-build.sh --resign        # Additionally re-sign ad-hoc (usually worse)
# -----------------------------------------------------------------------------
set -uo pipefail
# NB: no 'e' — diagnostic commands (codesign -d, nm, auval) routinely exit
# non-zero and we want them all to run so we see the full picture.

readonly REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
# Two bundles ship from this repo: aumi (MIDI FX) + aumu (Software Instrument).
# Both have to be wiped + reinstalled together — only refreshing one of them
# led to the "Grid Theory Inst editor blank" symptom because Logic was
# loading a stale aumu bundle while the aumi was current.
readonly INSTALLED_AU="$HOME/Library/Audio/Plug-Ins/Components/Grid Theory.component"
readonly INSTALLED_AU_INST="$HOME/Library/Audio/Plug-Ins/Components/Grid Theory Capture.component"
# Legacy name (pre-rename) — purge if it lingers so Logic never sees both.
readonly INSTALLED_AU_INST_LEGACY="$HOME/Library/Audio/Plug-Ins/Components/Grid Theory Inst.component"
readonly BUILT_AU="$REPO_ROOT/build/GridTheory_artefacts/Debug/AU/Grid Theory.component"
readonly BUILT_AU_INST="$REPO_ROOT/build/GridTheoryInst_artefacts/Debug/AU/Grid Theory Capture.component"
readonly LOG_FILE="$REPO_ROOT/_local/build.log"

CONFIG="Debug"
RESIGN=0
for arg in "$@"; do
    case "$arg" in
        --release) CONFIG="Release" ;;
        --resign)  RESIGN=1 ;;
    esac
done

# Tee everything from here on to the log file
mkdir -p "$(dirname "$LOG_FILE")"
exec > >(tee -a "$LOG_FILE") 2>&1
echo ""
echo "===== $(date) ====="
echo "Config:  $CONFIG"
echo "Resign:  $RESIGN"
echo ""

c_bold=$'\e[1m'; c_grn=$'\e[32m'; c_red=$'\e[31m'; c_yel=$'\e[33m'; c_off=$'\e[0m'
say()  { printf "%s==>%s %s\n" "$c_bold" "$c_off" "$*"; }
ok()   { printf "%s\xe2\x9c\x94%s  %s\n" "$c_grn" "$c_off" "$*"; }
warn() { printf "%s!%s  %s\n"           "$c_yel" "$c_off" "$*"; }
die()  { printf "%s\xe2\x9c\x98%s  %s\n" "$c_red" "$c_off" "$*" >&2; exit 1; }

cd "$REPO_ROOT"

# --- 1. Purge installed bundles + caches -----------------------------------
say "Purging installed bundles + AU caches"
rm -rf "$INSTALLED_AU"
rm -rf "$INSTALLED_AU_INST"
rm -rf "$INSTALLED_AU_INST_LEGACY"
rm -rf "$HOME/Library/Audio/Plug-Ins/VST3/Grid Theory Inst.vst3"   # legacy VST3 name
rm -rf "$HOME/Library/Caches/AudioUnitCache"
rm -rf "$HOME/Library/Caches/com.apple.audio.InfoHelper"
killall -9 coreaudiod 2>/dev/null || true
killall -9 AudioComponentRegistrar 2>/dev/null || true
ok "Caches cleared"

# --- 1b. UTF-8 guard ------------------------------------------------------
# Catches the viiÂ° class of bugs: non-ASCII bytes in a juce::String-bound
# literal render as mojibake under macOS's default locale handling.
#
# Policy: non-ASCII bytes are allowed in a single-line `//` comment or inside
# a `/* ... */` block, OR inside a literal wrapped by juce::String::fromUTF8 /
# juce::CharPointer_UTF8. Anything else fails the build.
# Pre-flight static checks. Catches the C++ mistakes that have round-tripped
# from claude / dev → build → fail in the past (ambiguous \x escapes,
# setTooltip on TooltipClient-only types, brace imbalance, non-ASCII bytes
# outside fromUTF8). Cheap to run, fails fast before xcodebuild burns 60s.
say "Pre-flight checks"
/usr/bin/python3 "$REPO_ROOT/tools/preflight.py" || die "Pre-flight checks failed — see output above. Fix and re-run."
ok "Pre-flight clean"

say "UTF-8 guard"
/usr/bin/python3 - <<'PY' || die "Non-ASCII bytes found outside comments/UTF8 helpers. Wrap them in juce::String::fromUTF8(...) or move them to comments."
import os, re, sys
bad = []
root = "Source"
for dp, _, fs in os.walk(root):
    for fn in fs:
        if not fn.endswith((".cpp", ".h", ".mm")): continue
        p = os.path.join(dp, fn)
        with open(p, "rb") as f:
            data = f.read()
        # Quick short-circuit: file is pure ASCII.
        if all(b < 0x80 for b in data):
            continue
        text = data.decode("utf-8", errors="replace")
        in_block_comment = False
        for lineno, line in enumerate(text.splitlines(), 1):
            # Determine whether this line has non-ASCII bytes.
            if all(ord(c) < 0x80 for c in line):
                # Even ASCII-only lines can toggle block-comment state.
                i = 0
                while i < len(line):
                    if in_block_comment:
                        j = line.find("*/", i)
                        if j < 0: break
                        in_block_comment = False
                        i = j + 2
                    else:
                        j = line.find("/*", i)
                        if j < 0: break
                        in_block_comment = True
                        i = j + 2
                continue

            # Non-ASCII-bearing line. Track comment state up to the first non-ASCII char.
            first_non_ascii = next(i for i, c in enumerate(line) if ord(c) >= 0x80)
            safe = False

            # Inside a /* */ block comment that opened on a previous line?
            if in_block_comment:
                safe = True
            else:
                # Scan for // before the non-ASCII char, not inside a string.
                in_str = False
                in_char = False
                esc = False
                i = 0
                while i < first_non_ascii:
                    c = line[i]
                    if esc:
                        esc = False
                    elif c == "\\":
                        esc = True
                    elif in_str:
                        if c == '"': in_str = False
                    elif in_char:
                        if c == "'": in_char = False
                    elif c == '"':
                        in_str = True
                    elif c == "'":
                        in_char = True
                    elif c == "/" and i + 1 < first_non_ascii and line[i+1] == "/":
                        safe = True
                        break
                    elif c == "/" and i + 1 < first_non_ascii and line[i+1] == "*":
                        in_block_comment = True
                        safe = True
                        break
                    i += 1

            # Also allow non-ASCII inside a fromUTF8 or CharPointer_UTF8 call on the same line.
            if not safe and ("juce::String::fromUTF8" in line or "CharPointer_UTF8" in line):
                safe = True

            if not safe:
                bad.append(f"{p}:{lineno}: {line.strip()}")

            # Update block-comment state using the whole line for subsequent lines.
            i = 0
            while i < len(line):
                if in_block_comment:
                    j = line.find("*/", i)
                    if j < 0: break
                    in_block_comment = False
                    i = j + 2
                else:
                    j = line.find("/*", i)
                    if j < 0: break
                    in_block_comment = True
                    i = j + 2
if bad:
    for b in bad: print(b, file=sys.stderr)
    sys.exit(1)
PY
ok "UTF-8 clean"

# --- 2. Wipe build/ --------------------------------------------------------
say "Wiping build/"
rm -rf build
ok "build/ removed"

# --- 3. Configure + build --------------------------------------------------
say "Configuring CMake"
cmake -B build -G Xcode >/dev/null
ok "Configured"

say "Building ${CONFIG} (this is the long part)"
# Full build output goes to a raw log so we can always recover the real error.
# Summary print filters to errors / warnings / key lines.
readonly RAW_LOG="$REPO_ROOT/_local/build-raw.log"
cmake --build build --config "$CONFIG" 2>&1 | tee "$RAW_LOG" | \
    grep -E "(error:|warning:|\*\*|Signing|CodeSign|Undefined|ld: |linker command|Symbol not|Command .* failed|Ld |Clang |clang:|fatal)" \
    | tail -n 80 || true

# If the build failed, dump the last 40 lines of raw output so we don't have
# to go digging in build-raw.log to see what broke.
if grep -q "BUILD FAILED" "$RAW_LOG"; then
    echo ""
    warn "Build failed. Tail of raw output:"
    tail -n 40 "$RAW_LOG" | sed 's/^/     /'
fi
ok "Build step completed"

# --- 3b. Unit tests (opt-in build) ----------------------------------------
# Tests target is EXCLUDE_FROM_ALL — build it separately so a compile problem
# in a test file never tanks the plugin install.
say "Building + running GridTheoryTests"
cmake --build build --config "$CONFIG" --target GridTheoryTests 2>&1 | tail -n 5 || true

TESTS_BIN=""
for candidate in \
    "$REPO_ROOT/build/${CONFIG}/GridTheoryTests" \
    "$REPO_ROOT/build/GridTheoryTests" \
    "$REPO_ROOT/build/Source/GridTheoryTests"
do
    if [[ -x "$candidate" ]]; then TESTS_BIN="$candidate"; break; fi
done

if [[ -n "$TESTS_BIN" && -x "$TESTS_BIN" ]]; then
    if "$TESTS_BIN"; then
        ok "All unit tests passed"
    else
        warn "Unit tests FAILED — plugin install below will continue anyway"
    fi
else
    # Tests didn't build — find and print any build error so Steve doesn't have
    # to dig for it. Non-fatal for the plugin.
    warn "GridTheoryTests binary not found. Compile errors (if any):"
    cmake --build build --config "$CONFIG" --target GridTheoryTests 2>&1 \
        | grep -E "error:" | head -n 5 | sed 's/^/     /' || true
fi

# Belt-and-braces install: JUCE's COPY_PLUGIN_AFTER_BUILD usually copies
# both bundles into ~/Library/Audio/Plug-Ins/Components/, but if it ever
# fails silently for one of them the user's Logic ends up loading a stale
# (or missing) variant and the editor renders as a blank "Grid Theory Inst"
# placeholder. Re-copy explicitly here to guarantee both are current.
say "Installing fresh bundles into ~/Library/Audio/Plug-Ins/Components"
for pair in "$BUILT_AU::$INSTALLED_AU" "$BUILT_AU_INST::$INSTALLED_AU_INST"; do
    src="${pair%%::*}"
    dst="${pair##*::}"
    if [[ -d "$src" ]]; then
        rm -rf "$dst"
        mkdir -p "$(dirname "$dst")"
        cp -R "$src" "$dst"
        ok "  $(basename "$dst")"
    else
        warn "  Built bundle missing: $src"
    fi
done

if [[ ! -d "$INSTALLED_AU" ]]; then
    die "Bundle NOT found after build at: $INSTALLED_AU"
fi
if [[ ! -d "$INSTALLED_AU_INST" ]]; then
    die "Bundle NOT found after build at: $INSTALLED_AU_INST"
fi
ok "Both bundles installed (aumi + aumu)"

# --- 4. Signing diagnostics ------------------------------------------------
say "Codesign detail on installed bundle"
codesign -d --verbose=2 "$INSTALLED_AU" 2>&1 | sed 's/^/     /'

if [[ $RESIGN -eq 1 ]]; then
    say "Re-signing ad-hoc (you asked for it)"
    codesign --force --deep -s - "$INSTALLED_AU"
    ok "Re-signed"
else
    ok "Leaving Xcode's 'Sign to Run Locally' signature intact"
fi

# --- 5. Bundle structure sanity --------------------------------------------
readonly PLIST="$INSTALLED_AU/Contents/Info.plist"
readonly BINARY="$INSTALLED_AU/Contents/MacOS/Grid Theory"

say "Bundle contents"
ls -la "$INSTALLED_AU/Contents/" | sed 's/^/     /'
ls -la "$INSTALLED_AU/Contents/MacOS/" | sed 's/^/     /'

say "Info.plist AudioComponents"
/usr/libexec/PlistBuddy -c "Print AudioComponents" "$PLIST" 2>/dev/null \
    | sed 's/^/     /' || warn "Couldn't read AudioComponents"

say "Factory function export"
# NB: no `grep -q` here — under pipefail, -q exits at the first match and
# nm dies of SIGPIPE, so the pipeline "fails" even when the symbol exists
# (false "NOT found" while the fallback grep below happily prints it).
if nm -g "$BINARY" 2>/dev/null | grep "Grid_TheoryAUFactory" >/dev/null; then
    ok "Grid_TheoryAUFactory symbol is exported"
    nm -g "$BINARY" 2>/dev/null | grep "Factory" | head -5 | sed 's/^/     /'
else
    warn "Grid_TheoryAUFactory symbol NOT found in binary"
    nm -g "$BINARY" 2>/dev/null | grep -i "factory" | head -10 | sed 's/^/     /'
fi

# --- 6. Force registration rescan ------------------------------------------
say "Forcing AU rescan"
killall -9 AudioComponentRegistrar 2>/dev/null || true
sleep 2
/usr/bin/auval -a >/dev/null 2>&1 || true
sleep 3

# --- 7. Show what aumi plugins macOS sees ----------------------------------
say "aumi plugins currently registered on this system"
/usr/bin/auval -a 2>/dev/null | awk '
    /^aumi/ {inBlock=1; print; next}
    /^aumu|^aufx|^aufc|^auou|^aumx|^augn|^auol|^aupn|^auol|^aurx|^aurn/ {inBlock=0}
    inBlock {print}
' | sed 's/^/     /' || true
echo ""

# --- 8. Validate --------------------------------------------------------
say "auval Grid Theory (aumi Amfs GrdT)"
if /usr/bin/auval -v aumi Amfs GrdT 2>&1 | tee /tmp/auval.log; then
    ok "auval PASSED"
    echo ""
    echo "Now in Logic: Software Instrument track -> MIDI FX slot -> AMFAS -> Grid Theory"
else
    echo ""
    warn "auval failed. Last 10 lines of auval output:"
    tail -n 20 /tmp/auval.log | sed 's/^/     /'
    echo ""
    warn "Also try in Logic directly — sometimes auval fails but Logic loads the plugin fine."
    warn "In Logic, go to Plug-in Manager and rescan manufacturer AMFAS."
fi

echo ""
echo "Full log saved to: $LOG_FILE"
