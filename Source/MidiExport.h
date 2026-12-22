// MidiExport.h
//
// Offline rendering of Grid Theory patterns to standard MIDI files, so the
// user can drag a .mid straight into their DAW (or Save As...). Three scopes:
//
//   exportAct   — one pass of a single Act (act.length steps). A polymetric
//                 Drum Act exports its FULL cycle instead (the LCM of its
//                 lane periods incl. per-lane rates, capped at
//                 kMaxExportSteps), so the dropped
//                 region loops exactly like the plugin does.
//   exportBlock — one full cycle of a Block (length cells; stamped cells
//                 switch/retrigger Acts, empty cells carry forward, BLANK
//                 cells are silence).
//   exportSong  — one pass of the Song loop region (each cell holds its
//                 Block for cycleCount cycles or explicitBars bars).
//
// Deterministic by design: trig conditions and per-note probability are NOT
// rolled (the base pattern exports as-written, as heard with Fill off, so
// FILL steps are left out), LFO modulation is not baked
// in, and Random/RandomWalk arp patterns + velocity jitter use a fixed-seed
// RNG so the same project always produces the same file. Everything else
// mirrors live playback: transport modes, swing (microTiming), per-step
// timing nudge, ratchets, note lengths + gate, p-locks (step + Block-cell +
// Song-cell), octave transpose, velocity curves, drum lane mute/solo/scale,
// legacy Chord-mode voicings, and the shared Arp pool walk (ArpHelpers.h).

#pragma once

#include "GridTheoryTypes.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace gridtheory::midiexport
{

constexpr int kTicksPerQuarter = 960;

// Longest Act export, in steps (64 bars of 1/16). Only a polymetric Act can
// get anywhere near it: 16 x 15 x 13 lanes would otherwise be 3120 steps.
constexpr int kMaxExportSteps = 1024;

// Steps exportAct renders: act.length, or the capped polymeter cycle (the
// LCM of every lane's period in Act steps, length * den / num with per-lane
// rate).
int polymeterCycleSteps (const Act& act);

// tsNum / tsDen: the host's time signature. Sets the length of a one-bar
// Block cell and of a Song cell's explicit bars, and is stamped in the file.
juce::MidiFile exportAct   (const Project& p, int actIndex,   double bpm, int tsNum = 4, int tsDen = 4);
juce::MidiFile exportBlock (const Project& p, int blockIndex, double bpm, int tsNum = 4, int tsDen = 4);
juce::MidiFile exportSong  (const Project& p,                 double bpm, int tsNum = 4, int tsDen = 4);

// Write to disk. Returns false on any I/O failure.
bool writeMidiFile (const juce::MidiFile& mf, const juce::File& dest);

} // namespace gridtheory::midiexport
