# Building Grid Theory

Developer setup for building the plugin from source. For using the plugin
once it's installed, see [README.md](README.md).

## Project setup

JUCE is not vendored. The build expects a `JUCE` directory (or symlink) at
the repo root, pointing at a JUCE 8 checkout. From the repo root:

```fish
ln -s /path/to/JUCE JUCE
```

Any JUCE 8 checkout works — reuse one from another local JUCE project if you
have one, or clone JUCE fresh.

## Build (dev)

From the repo root:

```fish
cmake -B build -G Xcode
cmake --build build --config Debug
```

Post-build, the `.component` bundle is auto-installed to
`~/Library/Audio/Plug-Ins/Components/Grid Theory.component`. Xcode ad-hoc
signs during the build; Logic will load it without further steps.

If Logic doesn't see it on first scan:

```fish
rm -rf ~/Library/Caches/AudioUnitCache
killall -9 coreaudiod
```

Then reopen Logic.

Subsequent rebuilds after code changes are just:

```fish
cmake --build build --config Debug
```

The post-build hook reinstalls the new bundle automatically. Close and
reopen the plugin window in Logic to pick up the change.

## Release (signed + notarized installer)

One installer, `Grid_Theory_<version>.pkg`, holds all four macOS plugins
(AU MIDI FX, Capture AU, Capture VST3, Capture CLAP; universal), each an
installer choice. `tools/package-macos.sh` does the whole pipeline: Release
build, Developer ID signing (hardened runtime), one non-relocatable
component pkg per plugin, productbuild, notarytool, staple. The AU pkgs run
`Resources/pkg-scripts/postinstall` to restart AudioComponentRegistrar.

### GitHub Actions minutes

Nothing builds on push or PR, by choice (the repo is public, so standard
runners cost no minutes). Build and test on your Mac. To check Linux and Windows
before a release, use Actions > build > Run workflow (tick the box to include
macOS). Pushing a `v*` tag, below, runs the full three-platform release.

### From GitHub (beta builds for other people)

`.github/workflows/release.yml`. Push a tag whose numbers match
`project(GridTheory VERSION x.y.z)`:

```bash
git tag v0.13.0-beta.1 && git push origin v0.13.0-beta.1
```

It builds the notarised pkg on a macOS runner plus Windows/Linux VST3+CLAP
zips, and publishes a GitHub release (pre-release when the tag has a
suffix). Actions > release > Run workflow with no tag builds the pkg as a
workflow artifact without publishing. Repository secrets it needs are
listed in the workflow's header: `MACOS_CERTS_P12` (base64 .p12 with BOTH
Developer ID certificates and their keys), `MACOS_CERTS_PASSWORD`, and
either an App Store Connect API key (`NOTARY_KEY_P8` base64, `NOTARY_KEY_ID`,
`NOTARY_ISSUER_ID`) or an Apple ID (`NOTARY_APPLE_ID`, `NOTARY_APP_PASSWORD`,
`NOTARY_TEAM_ID`).

Exporting the .p12: Keychain Access > My Certificates, select both
"Developer ID Application" and "Developer ID Installer", File > Export
Items, then `base64 -i certs.p12 | pbcopy` and paste into the secret.

### On your Mac

Prerequisites: both Developer ID certificates in the login keychain and a
notarytool profile (one-time:
`xcrun notarytool store-credentials GRIDTHEORY_NOTARY ...`). A profile is
per team, not per app, so an existing one (e.g. `LOOPSAB_NOTARY`) works too.
Current Xcode builds for macOS 12.0 and later only.

```bash
GT_NOTARY_PROFILE=GRIDTHEORY_NOTARY tools/package-macos.sh   # full pipeline
tools/package-macos.sh --no-notarize                         # sign + package only
tools/package-macos.sh --skip-build                          # repackage build_release/
```

Output lands in `dist/`. `GT_VERSION=0.13.0-beta.1` sets the name.

## Project layout

```
Grid-Theory/
├── CMakeLists.txt              # Build config — mirrors Loop Saboteur
├── JUCE -> ...                  # Symlink to JUCE 8 checkout
├── DESIGN.md                    # Full v0.1 spec — source of truth
├── README.md                    # Usage guide
├── BUILDING.md                  # This file
├── .gitignore
├── _local/                     # Local build scripts + logs (gitignored)
├── tools/
│   ├── preflight.py            # Static checks run before every build
│   └── package-macos.sh        # Signed + notarized installer pipeline
├── .github/workflows/
│   ├── build.yml               # Manual CI: tests, pluginval (macOS optional)
│   └── release.yml             # Tag -> notarized pkg + GitHub release
├── Resources/
│   ├── GridTheory.entitlements # Hardened-runtime entitlements
│   ├── pkg-scripts/postinstall # Restarts the AU registrar after install
│   └── pkg/
│       ├── Distribution.xml    # productbuild installer definition
│       └── welcome.txt         # Installer welcome screen text
└── Source/
    ├── GridTheoryTypes.h       # Core data model (Song/Block/Act/Grid)
    ├── ScaleUtil.h              # Scale → pitch mapping
    ├── TrigEval.h               # Trig condition evaluation
    ├── Sequencer.h/.cpp         # Runtime sequencer engine
    ├── LFOEngine.h/.cpp         # Per-Act LFO runtime
    ├── HeldChord.h              # Arp-mode held-chord tracking
    ├── ChordUtil.h               # Chord voicing math
    ├── PatternHelpers.h/.cpp    # Euclidean, randomise, pattern presets
    ├── PluginProcessor.h/.cpp
    ├── PluginEditor.h/.cpp
    └── UI/
        ├── ActGridComponent.h/.cpp
        ├── BlockComponent.h/.cpp
        ├── ActsPanelComponent.h/.cpp
        └── ContextMenus.h/.cpp
```

## Status

v0.1 is the first working prototype. See `DESIGN.md` for the complete
feature plan and what's deferred to v0.2+.
