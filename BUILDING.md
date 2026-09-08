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

The `_local/release.sh` script wraps the full ship pipeline: Release build →
Developer ID signing → pkgbuild → productbuild → notary → staple.

Prerequisites:

- Developer ID Application certificate in login keychain
- Developer ID Installer certificate in login keychain
- A notarytool keychain profile (one-time:
  `xcrun notarytool store-credentials GRIDTHEORY_NOTARY ...`)

Usage:

```fish
bash _local/release.sh                # full pipeline
bash _local/release.sh --no-notarize  # skip notarization (dev smoke test)
bash _local/release.sh --verify       # re-verify existing build without rebuilding
```

Output lands at `build_release/release/Grid_Theory_<version>.pkg`.

Version string is derived from `project(GridTheory VERSION x.y.z ...)` in
CMakeLists plus an auto-incrementing build number stored in
`.pkg_build_number`.

## Project layout

```
Grid-Theory/
├── CMakeLists.txt              # Build config — mirrors Loop Saboteur
├── JUCE -> ...                  # Symlink to JUCE 8 checkout
├── DESIGN.md                    # Full v0.1 spec — source of truth
├── README.md                    # Usage guide
├── BUILDING.md                  # This file
├── .gitignore
├── _local/
│   └── release.sh              # Signed + notarized installer pipeline
├── Resources/
│   ├── GridTheory.entitlements # Hardened-runtime entitlements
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
