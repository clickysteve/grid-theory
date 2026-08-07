# Grid Theory

A step sequencer that sequences step sequencers. v0.1 ships as an AU MIDI Effect for macOS (Logic Pro).

## Project setup

JUCE is not vendored. The build expects a `JUCE` directory (or symlink) at the repo root, pointing at a JUCE 8 checkout. The simplest way is to reuse whatever clone sits next to Loop Saboteur:

```fish
cd ~/Documents/Scripts/Grid-Theory
ln -s ../Loop-Saboteur/JUCE JUCE
```

(If Loop Saboteur's `JUCE` is itself a symlink elsewhere, this chain resolves correctly — you end up pointed at the same JUCE checkout LS builds against.)

## Build (dev)

```fish
cd ~/Documents/Scripts/Grid-Theory
cmake -B build -G Xcode
cmake --build build --config Debug
```

Post-build, the `.component` bundle is auto-installed to `~/Library/Audio/Plug-Ins/Components/Grid Theory.component`. Xcode ad-hoc signs during the build; Logic will load it without further steps.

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

The post-build hook reinstalls the new bundle automatically. Close and reopen the plugin window in Logic to pick up the change.

## Release (signed + notarized installer)

The `_local/release.sh` script wraps the full ship pipeline: Release build → Developer ID signing → pkgbuild → productbuild → notary → staple.

Prerequisites:

- Developer ID Application certificate in login keychain
- Developer ID Installer certificate in login keychain
- A notarytool keychain profile (one-time: `xcrun notarytool store-credentials GRIDTHEORY_NOTARY ...`)

Usage:

```fish
bash _local/release.sh                # full pipeline
bash _local/release.sh --no-notarize  # skip notarization (dev smoke test)
bash _local/release.sh --verify       # re-verify existing build without rebuilding
```

Output lands at `build_release/release/Grid_Theory_<version>.pkg`.

Version string is derived from `project(GridTheory VERSION x.y.z ...)` in CMakeLists plus an auto-incrementing build number stored in `.pkg_build_number`.

## Loading in Logic

Grid Theory is a MIDI FX plugin (aumi). Single-track setup:

1. Create a Software Instrument track.
2. In the Instrument slot: your synth (Alchemy, ES2, etc).
3. In the MIDI FX slot: **AMFAS → Grid Theory**.
4. Hit Play. You should hear Grid Theory's sequencer driving your synth.

### Recording Grid Theory's output as a MIDI region

Logic's Cmd+Shift+R (Capture As Recording) does NOT capture MIDI FX output —
Apple's design intent for MIDI FX is "transform what the user plays", not
"generate patterns for recording". For an autonomous sequencer, use IAC
loopback:

1. Open */Applications/Utilities/Audio MIDI Setup* (Tools → Help → How to
   record MIDI has a button that opens it for you). Double-click the IAC
   Driver, tick "Device is online". Bus 1 is created by default.
2. In Grid Theory: **Tools → MIDI output → Send to device → IAC Driver
   Bus 1**. Plugin now mirrors its output to that virtual MIDI port.
3. Create a second track in Logic, set its input to *IAC Driver Bus 1*, arm
   it, hit record. Notes land as a normal region.

## Project layout

```
Grid-Theory/
├── CMakeLists.txt              # Build config — mirrors Loop Saboteur
├── JUCE -> ...                  # Symlink to JUCE 8 checkout
├── DESIGN.md                    # Full v0.1 spec — source of truth
├── README.md                    # This file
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
    ├── ScaleUtil.h             # Scale → pitch mapping
    ├── TrigEval.h              # Trig condition evaluation
    ├── Sequencer.h/.cpp        # Runtime sequencer engine
    ├── LFOEngine.h/.cpp        # Per-Act LFO runtime
    ├── HeldChord.h             # Arp-mode held-chord tracking
    ├── ChordUtil.h             # Chord voicing math
    ├── PatternHelpers.h/.cpp   # Euclidean, randomise, pattern presets
    ├── PluginProcessor.h/.cpp
    ├── PluginEditor.h/.cpp
    └── UI/
        ├── ActGridComponent.h/.cpp
        ├── BlockComponent.h/.cpp
        ├── ActsPanelComponent.h/.cpp
        └── ContextMenus.h/.cpp
```

## Status

v0.1 is the first working prototype. See `DESIGN.md` for the complete feature plan and what's deferred to v0.2+.
