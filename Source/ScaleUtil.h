// ScaleUtil.h
//
// Scale-degree → MIDI pitch mapping. Each Scale has a list of semitone
// offsets from its root (key). getPitch(scale, key, scaleDegree, octave)
// returns an absolute MIDI pitch.
//
// scaleDegree is 0-based: 0 = root, 1 = 2nd, 2 = 3rd, etc.
// For Major scale this yields: 0, 2, 4, 5, 7, 9, 11.

#pragma once

#include <vector>

#include "GridTheoryTypes.h"
#include <array>

namespace gridtheory
{

struct ScaleDef
{
    const int* steps;    // semitone offsets from root
    int        count;    // number of steps
};

// ---------------------------------------------------------------------------
// Scales of your own
// ---------------------------------------------------------------------------
//
// Any set of notes is a Scale: kCustomScaleBit plus twelve bits, bit n = the
// note n semitones above the key (bit 0 is always set). The note lists for all
// of them are made once at startup, so nothing here allocates.

constexpr int kCustomScaleBit = 0x1000;
constexpr int kMinScaleNotes  = 3;

struct CustomScaleTable
{
    int steps[2048][12] {};
    int count[2048] {};
    CustomScaleTable()
    {
        for (int m = 0; m < 2048; ++m)
        {
            steps[m][count[m]++] = 0;
            for (int n = 1; n < 12; ++n)
                if ((m >> (n - 1)) & 1) steps[m][count[m]++] = n;
        }
    }
};

inline const CustomScaleTable customScaleTable;

inline bool isCustomScale (Scale s) { return (int) s >= kCustomScaleBit && (int) s < 2 * kCustomScaleBit; }

inline ScaleDef scaleDefinition (Scale s)
{
    if (isCustomScale (s))
    {
        const int m = ((int) s & 0xFFF) >> 1;
        return { customScaleTable.steps[m], customScaleTable.count[m] };
    }
    static constexpr int chromatic      [] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
    static constexpr int major          [] = { 0, 2, 4, 5, 7, 9, 11 };
    static constexpr int naturalMinor   [] = { 0, 2, 3, 5, 7, 8, 10 };
    static constexpr int harmonicMinor  [] = { 0, 2, 3, 5, 7, 8, 11 };
    static constexpr int melodicMinor   [] = { 0, 2, 3, 5, 7, 9, 11 };
    static constexpr int dorian         [] = { 0, 2, 3, 5, 7, 9, 10 };
    static constexpr int phrygian       [] = { 0, 1, 3, 5, 7, 8, 10 };
    static constexpr int lydian         [] = { 0, 2, 4, 6, 7, 9, 11 };
    static constexpr int mixolydian     [] = { 0, 2, 4, 5, 7, 9, 10 };
    static constexpr int locrian        [] = { 0, 1, 3, 5, 6, 8, 10 };
    static constexpr int pentatonicMaj  [] = { 0, 2, 4, 7, 9 };
    static constexpr int pentatonicMin  [] = { 0, 3, 5, 7, 10 };
    static constexpr int blues          [] = { 0, 3, 5, 6, 7, 10 };

    switch (s)
    {
        case Scale::Chromatic:       return { chromatic,     12 };
        case Scale::Major:           return { major,          7 };
        case Scale::NaturalMinor:    return { naturalMinor,   7 };
        case Scale::HarmonicMinor:   return { harmonicMinor,  7 };
        case Scale::MelodicMinor:    return { melodicMinor,   7 };
        case Scale::Dorian:          return { dorian,         7 };
        case Scale::Phrygian:        return { phrygian,       7 };
        case Scale::Lydian:          return { lydian,         7 };
        case Scale::Mixolydian:      return { mixolydian,     7 };
        case Scale::Locrian:         return { locrian,        7 };
        case Scale::PentatonicMajor: return { pentatonicMaj,  5 };
        case Scale::PentatonicMinor: return { pentatonicMin,  5 };
        case Scale::Blues:           return { blues,          6 };
    }
    return { major, 7 };
}

inline int scaleDegreesPerOctave (Scale s)
{
    return scaleDefinition (s).count;
}

inline int scaleMask (Scale s)
{
    int m = 0;
    const auto def = scaleDefinition (s);
    for (int i = 0; i < def.count; ++i) m |= 1 << def.steps[i];
    return m;
}

// The scale with these notes: a built-in one when there is one.
inline Scale scaleForMask (int mask)
{
    mask = (mask & 0xFFF) | 1;
    for (int i = 0; i <= (int) Scale::Blues; ++i)
        if (scaleMask ((Scale) i) == mask) return (Scale) i;
    return (Scale) (kCustomScaleBit | mask);
}

// From a saved or sent number; anything that is not a scale is Major.
inline Scale scaleFromInt (int v)
{
    if (v >= 0 && v <= (int) Scale::Blues) return (Scale) v;
    if (! isCustomScale ((Scale) v)) return Scale::Major;
    int notes = 0;
    for (int m = (v & 0xFFF) | 1; m != 0; m &= m - 1) ++notes;
    return notes >= kMinScaleNotes ? scaleForMask (v & 0xFFF) : Scale::Major;
}

// rowIndex is bottom-up: row 0 = lowest visible pitch.
// baseOctave is where row 0 sits; rows above climb through scale degrees and octaves.
//
// IMPORTANT: rowIndex can be negative (when the user has scrolled the grid
// down with rowScrollOffset). C++ '%' returns a sign-of-dividend result, so
// rowIndex=-1, count=7 yields degree=-1 — an out-of-bounds index into
// def.steps. Using a floor-modulo here keeps `degree` in [0, count-1] no
// matter what rowIndex is.
// Unclamped variant — returns the raw semitone, which may fall outside
// 0..127. Use this for "is this row actually a playable pitch" range checks
// (chord-assist tones near the top of the grid); clamp only for storage.
inline int rawSemitoneForRow (Scale s, int key, int rowIndex, int baseOctave)
{
    auto def = scaleDefinition (s);
    int count   = def.count;
    int octave  = (rowIndex >= 0)
                      ? (rowIndex / count)
                      : -((-rowIndex + count - 1) / count);   // floor toward -inf
    int degree  = rowIndex - octave * count;                  // always in [0, count-1]
    return def.steps[degree] + (octave + baseOctave) * 12 + key;
}

inline int pitchForRow (Scale s, int key, int rowIndex, int baseOctave)
{
    return juce::jlimit (0, 127, rawSemitoneForRow (s, key, rowIndex, baseOctave));
}

// Map a MIDI pitch to the nearest row index on the scale grid. Used when
// converting live-record input to grid placement (v0.2+).
// Uses floor-style division so the round-trip with pitchForRow stays
// consistent for pitches below the base octave (relative < 0).
inline int rowForPitch (Scale s, int key, int pitch, int baseOctave)
{
    auto def = scaleDefinition (s);
    int relative = pitch - (baseOctave * 12 + key);
    int octave = (relative >= 0) ? (relative / 12)
                                 : -((-relative + 11) / 12);   // floor toward -inf
    int semiInOctave = relative - octave * 12;                 // always 0..11

    // Find nearest scale degree
    int best = 0, bestDist = 12;
    for (int i = 0; i < def.count; ++i)
    {
        int d = std::abs (semiInOctave - def.steps[i]);
        if (d < bestDist) { bestDist = d; best = i; }
    }
    return octave * def.count + best;
}

// Chord assist (Poly): the scale-row offsets of the stack a click stamps.
// Rows are scale degrees, so a triad is +0/+2/+4 rows and the scale gives
// the right major / minor / diminished quality. Inversions move the lowest
// tone(s) up an octave. Shared by the grid and the Launchpad.
//   voicing 0 triad, 1 seventh, 2 ninth, 3 sus2, 4 sus4; inversion 0..2
inline std::vector<int> chordAssistRowOffsets (int voicing, int inversion, Scale scale)
{
    std::vector<int> offs;
    switch (juce::jlimit (0, 4, voicing))
    {
        default:
        case 0: offs = { 0, 2, 4 };          break;
        case 1: offs = { 0, 2, 4, 6 };       break;
        case 2: offs = { 0, 2, 4, 6, 8 };    break;
        case 3: offs = { 0, 1, 4 };          break;
        case 4: offs = { 0, 3, 4 };          break;
    }
    const int degsPerOct = scaleDegreesPerOctave (scale);
    for (int inv = juce::jlimit (0, 2, inversion); inv > 0; --inv)
    {
        offs.push_back (offs.front() + degsPerOct);
        offs.erase (offs.begin());
    }
    return offs;
}

} // namespace gridtheory
