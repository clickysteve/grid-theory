// Perform.h
//
// What happens on top of the pattern while it plays: the two scenes and the
// fader between them, the Song's energy line, the locks of Block and Song
// cells, and the effects that last while they are held. They all come together
// in one LiveMods, worked out at each step. Nothing here writes to a pattern.

#pragma once

#include "SeqHelpers.h"

namespace gridtheory
{

// Effects that last as long as they are held (a bit each).
enum HoldFx : juce::uint32
{
    kFxRepeatBeat = 1, kFxRepeatHalf = 2, kFxFreeze = 4, kFxReverse = 8,
    kFxHalfSpeed = 16, kFxDoubleSpeed = 32, kFxOctaveUp = 64, kFxThin = 128
};
constexpr int kNumHoldFx = 8;
constexpr const char* kHoldFxNames[kNumHoldFx] =
    { "Repeat beat", "Repeat half", "Freeze", "Reverse", "Half speed", "Double speed", "Octave up", "Thin out" };

inline double fxSpeed (juce::uint32 fx)
{ return ((fx & kFxHalfSpeed) != 0 ? 0.5 : 1.0) * ((fx & kFxDoubleSpeed) != 0 ? 2.0 : 1.0); }

// Less or more of everything, -1..1.
inline void addDensity (LiveMods& m, float d)
{
    if (d < 0.0f) m.density *= juce::jmax (0.0f, 1.0f + d);
    else          m.fill = juce::jmin (1.0f, m.fill + d);
}

inline Scene sceneAt (const std::array<Scene, 2>& s, float x)
{
    x = juce::jlimit (0.0f, 1.0f, x);
    auto mix = [x] (float a, float b) { return a + (b - a) * x; };
    Scene r = s[x < 0.5f ? 0 : 1];               // whole steps and mutes change over in the middle
    r.density  = mix (s[0].density,  s[1].density);
    r.chance   = mix (s[0].chance,   s[1].chance);
    r.velocity = mix (s[0].velocity, s[1].velocity);
    r.length   = mix (s[0].length,   s[1].length);
    r.swing    = mix (s[0].swing,    s[1].swing);
    r.drift    = mix (s[0].drift,    s[1].drift);
    return r;
}

// Energy 0..1, 0.5 = as written.
inline void addEnergy (LiveMods& m, float e)
{
    const float t = juce::jlimit (-1.0f, 1.0f, 2.0f * e - 1.0f);
    addDensity (m, t < 0.0f ? 0.75f * t : 0.7f * t);
    m.velocity *= 1.0f + (t < 0.0f ? 0.5f : 0.25f) * t;
    m.maybe = juce::jlimit (-1.0f, 1.0f, m.maybe + t);
}

inline float energyAt (const Song& s, int cell, int nextCell, float x)
{
    const float a = (float) s.energy[(size_t) juce::jlimit (0, 63, cell)] / 100.0f;
    if (s.energySteps) return a;
    const float b = (float) s.energy[(size_t) juce::jlimit (0, 63, nextCell)] / 100.0f;
    return a + (b - a) * juce::jlimit (0.0f, 1.0f, x);
}

// host: automation, with the fader in it (scene < 0 = no fader, as in an
// export). energy < 0 = none.
inline LiveMods playMods (const Project& p, const LiveMods& host, const PLockResolved& cells,
                          float energy, juce::uint32 fx)
{
    LiveMods m = host;
    const float fader = cells.scene >= 0.0f ? cells.scene : host.scene;
    if (fader >= 0.0f && ! (p.scenes[0] == Scene() && p.scenes[1] == Scene()))
    {
        const auto s = sceneAt (p.scenes, fader);
        addDensity (m, s.density);
        m.chance   *= s.chance;
        m.velocity *= s.velocity;
        m.length   *= s.length;
        m.swing    += s.swing;
        m.drift     = juce::jmin (1.0f, m.drift + s.drift);
        m.semis    += 12 * s.octave;
        m.degrees  += s.degrees;
        m.lanesOff |= s.lanesOff;
    }
    if (cells.density != 0.0f) addDensity (m, cells.density);
    m.velocity *= cells.level;
    m.lanesOff |= cells.lanesOff;
    if (energy >= 0.0f) addEnergy (m, energy);
    if ((fx & kFxOctaveUp) != 0) m.semis += 12;
    if ((fx & kFxThin) != 0)     m.density *= 0.5f;
    return m;
}

// A chance under 100% with `maybe` applied: at 1 it always happens, at -1 never.
inline float maybeChance (float p, float maybe)
{
    if (p >= 1.0f || maybe == 0.0f) return p;
    return maybe < 0.0f ? p * (1.0f + maybe) : p + (1.0f - p) * maybe;
}

inline TrigCondition maybeTrig (TrigCondition t, float maybe)
{
    if (t.type == TrigConditionType::Percent) t.percent = 100.0f * maybeChance (t.percent * 0.01f, maybe);
    return t;
}

// Length of a Song cell. It ends where a Block cell does, so bars that do not
// divide evenly round up.
inline int songCellArrivals (const SongCell& c, const Block& b, double barPpq)
{
    if (c.explicitBars.has_value())
        return (int) std::ceil (juce::jmax (1, *c.explicitBars) * barPpq / blockCellPpq (b, barPpq) - 1.0e-6);
    return juce::jmax (1, b.length) * juce::jmax (1, c.cycleCount);
}

} // namespace gridtheory
