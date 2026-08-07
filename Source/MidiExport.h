// MidiExport.h
//
// Offline rendering of Grid Theory patterns to standard MIDI files, so the
// user can drag a .mid straight into their DAW (or Save As...). Three scopes:
//
//   exportAct   — one pass of a single Act (act.length steps).
//   exportBlock — one full cycle of a Block (length cells; stamped cells
//                 switch/retrigger Acts, empty cells carry forward, BLANK
//                 cells are silence).
//   exportSong  — one pass of the Song loop region (each cell holds its
//                 Block for cycleCount cycles or explicitBars bars).
//
// Deterministic by design: trig conditions and per-note probability are NOT
// rolled (the base pattern exports as-written), LFO modulation is not baked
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

juce::MidiFile exportAct   (const Project& p, int actIndex,   double bpm);
juce::MidiFile exportBlock (const Project& p, int blockIndex, double bpm);
juce::MidiFile exportSong  (const Project& p,                 double bpm);

// Write to disk. Returns false on any I/O failure.
bool writeMidiFile (const juce::MidiFile& mf, const juce::File& dest);

} // namespace gridtheory::midiexport
