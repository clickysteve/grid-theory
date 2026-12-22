// Generators.h
//
// The GEN panel's pattern generators. Pure functions on an Act: no locks, no
// UI, no global state. Every random decision comes from a seeded RNG, so the
// same settings, seed and generation always write the same notes (which is
// what lets a knob re-render the pattern live without it jumping about).
//
// MELODY (Mono / Poly) is a Turing Machine: a shift register whose last bit
// loops back to the front, flipped with probability CHANGE on the way round.
// CHANGE 0 locks the loop (a LENGTH-step phrase that repeats forever), small
// values let it drift, 1 makes every step new. The register's low byte is the
// pitch (quantised to the Act's scale and range), a bit-reversed copy decides
// the gate. On top of the raw machine sit a few musical rules: a downbeat
// anchor, octave folding to tame leaps (SMOOTH), chord tones on strong beats
// when following another Act's chords, and a BASS role that plays roots,
// fifths and octaves low down.
//
// BEAT (Drum) follows The Breakery's layered approach, with styles adapted
// from it: backbeat first, then kicks chosen by generate-and-test against a
// target syncopation (Longuet-Higgins & Lee) and density, then hats with an
// accent cycle, ghost notes around the backbeat, and a phrase form across the
// Act's bars (A, A2 answer, T turnaround with a fill). Hits only go to lanes
// the kit already has, so it never writes notes the grid cannot show.
//
// THIN / THICKEN (fillDrums) are DOWNBEAT's density moves on the written pattern:
// thin removes the metrically weakest hits first, thicken adds hits where each
// lane's style suggests.

#pragma once

#include "GridTheoryTypes.h"
#include <array>

namespace gridtheory
{

// Pitch classes sounding at each step of a chord source Act (Poly). A note
// covers its own step and the lengthSteps after it; a step with no chord of
// its own inherits the last chord before it (wrapping round the loop).
struct ChordMap
{
    std::array<std::array<bool, 12>, 64> pcs {};
    std::array<int, 64>                  root {};   // lowest note's pitch class, -1 = none
    bool                                 any = false;
};

// Steps are mapped by TIME: target step i of an Act running at
// `targetRateDivision` steps per bar reads the source step sounding at that
// moment (each Act looping on its own length), so a one-bar 1/16 melody can
// follow a four-bar progression, or a 1/8 bass a 1/16 chord part.
ChordMap chordMapFromAct (const Act& src, int targetRateDivision = 16);

void generateMelody (Act& act, const GenSettings& g, const ChordMap* chords);

// CHORDS role (Poly): a diatonic progression picked by the seed (NEXT steps
// to the next one), stacked thirds in the Act's scale, one chord per quarter
// of the loop. DENSITY sets the rhythm (held, then stabs on the beat, then
// off-beat pushes), SMOOTH the voice leading (nearest inversion), OCTAVE the
// register; DENSITY above two thirds adds sevenths.
void generateChords (Act& act, const GenSettings& g);

int         numDrumStyles();
const char* drumStyleName (int index);

void generateDrums (Act& act, const GenSettings& g);
void thinDrums (Act& act, float amount, juce::uint32 seed);
void fillDrums (Act& act, float amount, juce::uint32 seed);

// Exposed for tests.
int syncopationLHL (const std::array<bool, 16>& onsets);

} // namespace gridtheory
