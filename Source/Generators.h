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

// PHRASE shapes the machine's output into motif, answer, motif, cadence over
// the four quarters of the Act (0 = the raw machine).
void generateMelody (Act& act, const GenSettings& g, const ChordMap* chords);

// CHORDS role (Poly): a diatonic progression picked by the seed (NEXT steps
// to the next one), stacked thirds in the Act's scale, one chord per quarter
// of the loop. DENSITY sets the rhythm (held, then stabs on the beat, then
// off-beat pushes), SMOOTH the voice leading (nearest inversion), OCTAVE the
// register; DENSITY above two thirds adds sevenths.
void generateChords (Act& act, const GenSettings& g);

// The progression's flavour (GenSettings::chordStyle).
int         numChordStyles();
const char* chordStyleName (int index);

// ACID role (Mono): a 303 line. Accents are velocities well above the rest and
// slides are notes that overlap the next one, which is how 303 clones take
// both over MIDI. A slide onto the same pitch is a tie.
void generateAcid (Act& act, const GenSettings& g, const ChordMap* chords);
constexpr float kAcidAccentVelocity = 0.95f;   // 121
constexpr float kAcidPlainVelocity  = 0.45f;   // 57
// The knob positions the Acid role starts from.
void applyAcidDefaults (GenSettings& g);

int         numDrumStyles();
const char* drumStyleName (int index);

void generateDrums (Act& act, const GenSettings& g);
void thinDrums (Act& act, float amount, juce::uint32 seed);
void fillDrums (Act& act, float amount, juce::uint32 seed);

// ---------------------------------------------------------------------------
// The one way in for the GEN panel and the hardware controllers
// ---------------------------------------------------------------------------

// Writes the Act with whichever generator its mode and settings ask for.
void generateAct (Act& act, const GenSettings& g, const ChordMap* chords);

// Steps a tool may change; the default is all of them.
struct StepRange
{
    int from = 0, to = 63;
    bool contains (int s) const { return s >= from && s <= to; }
    bool isAll() const          { return from <= 0 && to >= 63; }
};

// Puts back whatever is locked after `act` was generated or transformed.
// `before` is the pattern the locks protect:
//   padlocked drum lanes keep their hits
//   lockRhythm keeps the notes where (and as) they were with the new pitches
//   lockPitch  plays the old pitches, in order, in the new rhythm
//   steps outside `range` are untouched
// `pitchLocks` false = a transform (Mutate, Humanize...): lanes and range only.
void applyGenLocks (Act& act, const std::array<GridStep, 64>& before,
                    const GenSettings& g, StepRange range = {}, bool pitchLocks = true);

// Changes whenever what is protected changes, so a knob turn knows whether it
// may re-render the last take from the same starting point.
juce::uint64 genLockKey (const Act& act, const GenSettings& g, StepRange range);

// FNV-1a over everything an edit can change in a step: tells "the steps are
// still the version we put there" from "something else edited them".
juce::uint64 stepsSignature (const std::array<GridStep, 64>& steps);

// Stores generator settings on the Act. Turning to the Acid role also sets
// the Act's slides to legato: a 303 or a clone does its own glide, and a
// pitch-bend sweep on top would double it.
void adoptGenSettings (Act& act, const GenSettings& g);

// Exposed for tests.
int syncopationLHL (const std::array<bool, 16>& onsets);

} // namespace gridtheory
