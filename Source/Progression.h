// Progression.h
//
// Chords as words. Reads "Am F C G", "ii V7 I" or "Cmaj7 | Dm7 G7", names the
// chords an Act holds, and writes a progression into an Act as the notes of
// the chord track. Pure: the editor, the Launchpad and the tests share it.

#pragma once

#include "ChordTrack.h"
#include "KeyChange.h"

namespace gridtheory
{

// A chord as typed: semitones above the root, low to high (may pass 12).
struct ChordSymbol
{
    int root = 0;                 // pitch class
    int bass = -1;                // pitch class under a slash, -1 = the root
    std::vector<int> tones;
};

struct TypedChord
{
    ChordSymbol chord;
    double start = 0.0, length = 0.0;     // in bars
};

struct TypedProgression
{
    std::vector<TypedChord> chords;
    double bars = 0.0;
    juce::String error;           // empty = fine
    bool  numerals = false;       // roman numerals: relative to the key
    int   key = 0;                // what the chords are in
    Scale scale = Scale::Major;
    bool  ok() const { return error.isEmpty() && ! chords.empty(); }
};

// `key` and `scale` are what numerals count from. Letters keep them when they
// fit; otherwise the key they fit best is returned.
//   One chord a bar. With | between bars, the chords of a bar share it.
//   "." or "%" holds the chord for one more turn. P, L and R (or PL, LRP...)
//   move one note of the last chord at a time (parallel, leading-tone,
//   relative).
TypedProgression readProgression (const juce::String& text, int key, Scale scale);

// Whether a key spells its black notes with flats.
bool usesFlats (int key, Scale scale);
juce::String noteName (int pc, bool flats);

// "Am7", "F/A", "Csus4". Pitches in any order.
juce::String nameChord (const std::vector<int>& pitches, bool flats);

// The chords an Act holds: a new one wherever the notes of a step change.
struct ActChord
{
    int step = 0, steps = 1;
    std::vector<int> pitches;     // low to high
};
std::vector<ActChord> chordsIn (const Act&);
// The same without allocating: where each starts. Returns how many.
int chordStarts (const Act&, std::array<int, 64>& steps);
// Which of them sounds at a host position (-1 = there are none).
int chordIndexAt (const Act&, double ppq);

// Up to eight notes in one number, a byte each, for the pads: they are played
// on the MIDI thread, which can read a number in one go.
constexpr juce::uint64 kNoNotes = ~(juce::uint64) 0;
juce::uint64 packNotes (const std::vector<int>&);
juce::uint64 packStep (const GridStep&);
std::vector<int> unpackNotes (juce::uint64);

// The same as text, to type over: bars with | where a bar has several.
juce::String progressionText (const Act&, double barPpq);

// The inversion of a chord (low to high) with the least movement from `prev`.
std::vector<int> nearestVoicing (const std::vector<int>& chord, const std::vector<int>& prev);

// Puts the chords in the octave around middle C, each in the inversion
// nearest the one before.
std::vector<std::vector<int>> voiceProgression (const TypedProgression&);

// Writes them into an Act (which becomes Poly, plain and straight, as long as
// the progression). False when they do not fit in 64 steps.
bool writeProgression (Act&, const TypedProgression&, double barPpq);

// Replaces the notes of one chord and keeps its rhythm.
void replaceChord (Act&, const ActChord& at, const std::vector<int>& pitches);
// Adds a chord after the last one, as long as that one. False = no room.
bool appendChord (Act&, const std::vector<int>& pitches);
// Either of them: chord `slot`, or one more after the last. An empty Act gets
// one bar of it.
bool putChord (Act&, int slot, const std::vector<int>& pitches, double barPpq);

// Where a song's chords live: its chord track, else the open Act when it is an
// empty Poly one, else the next empty Act. -1 = every Act is taken.
bool isEmptyAct (const Act&);
int  chordHome (const Project&, int openAct);

// ---------------------------------------------------------------------------
// The palette: chords to pick from
// ---------------------------------------------------------------------------

enum class ChordKind { Triad, Seventh, Ninth, Sus2, Sus4, Sixth };
constexpr int kNumChordKinds = 6;
const char* chordKindName (ChordKind);

struct PaletteShape
{
    ChordKind kind = ChordKind::Triad;
    int  inversion = 0;           // 0..2
    bool spread    = false;       // the second note goes up an octave
    int  octave    = 5;           // of the root
};

// Chord on a degree (0-based) of the key. `borrowed` takes it from the
// parallel key: minor chords in a major key and the other way round.
std::vector<int> paletteChord (int key, Scale scale, int degree, bool borrowed, const PaletteShape&);

} // namespace gridtheory
