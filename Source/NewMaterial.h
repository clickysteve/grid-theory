// NewMaterial.h
//
// More ways to come up with a pattern. Pure functions on an Act, like
// Generators.h, and like there every random choice comes from a seed.
//
// GENERATORS (reached through generateAct):
//   MUSE      the 1972 Triadex Muse: four sliders make the melody out of
//             counters and a 31-bit shift register, four more feed the register.
//             Built from the "Programming the Muse Computer" booklet.
//   SHAPES    polygons in a circle, each corner a hit (as in XronoMorph).
//   COUNTERS  drums that count down, play at zero and act on each other (the
//             idea behind Monome's Meadowphysics).
//   MAP       a square with a drum style at each spot, blended in between, and
//             a fill amount per drum (the idea behind Mutable's Grids; the
//             rhythms are our own BEAT styles).
//
// TOOLS: more bars in the style of the ones there, a tapped rhythm, played
// pitches, and pinned notes that nothing re-rolls.

#pragma once

#include "GridTheoryTypes.h"
#include <utility>
#include <vector>

namespace gridtheory
{

// "OFF", "C2", "B17"...
juce::String musePositionName (int position);
// What the four theme and four interval sliders make: the melody's value at
// each beat, 0..15 (A = 1, B = 2, C = 4, D = 8). `skip` = beats to run first.
std::vector<int> museNotes (const std::array<juce::int8, 8>& sliders, int count, int skip = 0);
void generateMuse (Act& act, const GenSettings& g);

// The corners of a shape, in steps of a loop of `loopLen` (not whole numbers
// when the sides do not divide it).
std::vector<double> shapeCorners (const GenShape& s, int loopLen);
// Mono / Poly keep the pitches that are there and get a new rhythm.
void generateShapes (Act& act, const GenSettings& g);

void generateCounters (Act& act, const GenSettings& g);
void generateStyleMap (Act& act, const GenSettings& g);
// Where a BEAT style sits on the square, 0..1.
std::pair<float, float> stylePosition (int style);

// DICE on an engine whose settings ARE the pattern rolls them from g.seed.
// Does nothing for the others.
void rollGenSettings (GenSettings& g, const Act& act);
// True when the engine works on the pattern that was there before it, so a
// knob sweep has to start from that one each time.
bool generatorNeedsBase (const Act& act, const GenSettings& g);

// ---------------------------------------------------------------------------

// Makes the Act `times` as long, the new parts being variations on what is
// there: an answer, the start again, and an ending. False = no room.
bool canContinue (const Act& act, int times);
bool continuePattern (Act& act, int times, juce::uint32 seed);

struct TapHit { int step = 0; float velocity = 0.8f; int length = 0; };   // length 0 = as the old note
// New rhythm, same pitches in the same order. Drum: replaces one lane's hits.
void applyTappedRhythm (Act& act, const std::vector<TapHit>& taps, int drumNote = -1);
// Steps with notes, in order: what applyPlayedPitches fills.
std::vector<int> stepsWithNotes (const Act& act);
// Same rhythm: the k-th step with notes plays the k-th group.
void applyPlayedPitches (Act& act, const std::vector<std::vector<int>>& groups);

// Puts pinned notes back after a generator or tool ran (applyGenLocks).
void keepPinned (Act& act, const std::array<GridStep, 64>& before, const GenSettings& g, bool generated);

// --- From Generators.cpp, shared with these ---------------------------------
struct KitLanes { int kick = -1, snare = -1, clap = -1, hat = -1, open = -1, ride = -1, perc = -1; std::vector<int> toms; };
KitLanes kitLanesOf (const Act& act);                      // lane indices, -1 = the kit has none
float styleLevel (int style, MapDrum drum, int step);      // 0..1, how much a style wants a hit there
bool  styleClaps (int style);

} // namespace gridtheory
