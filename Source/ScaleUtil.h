// ScaleUtil.h
//
// Scale-degree → MIDI pitch mapping. Each Scale has a list of semitone
// offsets from its root (key). getPitch(scale, key, scaleDegree, octave)
// returns an absolute MIDI pitch.
//
// scaleDegree is 0-based: 0 = root, 1 = 2nd, 2 = 3rd, etc.
// For Major scale this yields: 0, 2, 4, 5, 7, 9, 11.

#pragma once

#include "GridTheoryTypes.h"
#include <array>

namespace gridtheory
{

struct ScaleDef
{
    const int* steps;    // semitone offsets from root
    int        count;    // number of steps
};

inline ScaleDef scaleDefinition (Scale s)
{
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

} // namespace gridtheory
