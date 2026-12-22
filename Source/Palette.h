// Palette.h
//
// Note colours shared by the on-screen grid and the hardware controllers, so
// a Launchpad pad lights in the same colour as the cell it mirrors. Pure
// (juce_core only): the controller surface model and its unit tests use it.

#pragma once

#include "GridTheoryTypes.h"

namespace gridtheory::palette
{

constexpr juce::uint32 kMono  = 0xFF4DD8E6;   // cyan
constexpr juce::uint32 kPoly  = 0xFFF5CB3A;   // yellow (matches default)
constexpr juce::uint32 kArp   = 0xFFFF7A3C;   // orange
constexpr juce::uint32 kChord = 0xFF7DD46A;   // green (legacy Chord Acts)
constexpr juce::uint32 kDrum  = 0xFFE53935;   // kick red (mode chip only)

// Steve's lane assignments: Kick=red, Snare=green, HH-C=orange, HH-O=yellow,
// Tom-L=dark blue, Tom-R=purple, FX=pink, Clap=white, then crash and ride.
inline juce::uint32 drumFallbackARGB (int laneIdx)
{
    static const juce::uint32 p[] = {
        0xFFE53935, 0xFF43A047, 0xFFFB8C00, 0xFFFDD835, 0xFF1E3A8A,
        0xFF8E24AA, 0xFFE91E63, 0xFFFFFFFF, 0xFF00BCD4, 0xFF9E9E9E,
    };
    constexpr int n = (int) (sizeof (p) / sizeof (p[0]));
    return p[((laneIdx % n) + n) % n];
}

inline juce::uint32 drumLaneARGB (const Act& act, int lane)
{
    if (lane >= 0 && lane < (int) act.drum.lanes.size())
        if (const auto argb = act.drum.lanes[(size_t) lane].colourARGB; argb != 0)
            return argb;
    return drumFallbackARGB (lane);
}

// Canon voices 2, 3 and 4 (the panel, the grid and the pads agree).
inline juce::uint32 canonARGB (int voice)
{
    static constexpr juce::uint32 c[] = { 0xFFB48CFF, 0xFF5CE08A, 0xFFFF7AB8 };
    return c[voice < 0 || voice > 2 ? 0 : voice];
}

inline juce::uint32 modeARGB (Mode m)
{
    switch (m)
    {
        case Mode::Mono:  return kMono;
        case Mode::Poly:  return kPoly;
        case Mode::Arp:   return kArp;
        case Mode::Chord: return kChord;
        case Mode::Drum:  return kDrum;
    }
    return kPoly;
}

} // namespace gridtheory::palette
