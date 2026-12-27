// ArpHelpers.h
//
// Arp v2 pool + pattern resolution, extracted from Sequencer::fireStep so the
// SAME walk logic drives live playback (Sequencer.cpp) and offline rendering
// (MidiExport.cpp). Pure functions — no engine state; the caller owns the
// fire counter, the last-index memory, and the RNG (live playback passes the
// system RNG; export passes a fixed-seed RNG so exports are deterministic).

#pragma once

#include "GridTheoryTypes.h"
#include <algorithm>
#include <vector>

namespace gridtheory
{

// The keys without a step, moved along with the pattern.
template <typename Move>
void moveArpKeys (Act& act, Move&& move)
{
    if (act.mode != Mode::Arp) return;
    const auto was = act.arp;
    act.arp.extraKeys = { { 0, 0 } };
    for (int p = 0; p < 128; ++p)
        if (was.hasExtraKey (p)) act.arp.setExtraKey (juce::jlimit (0, 127, move (p)), true);
}

struct ArpPools
{
    // Unique pitches sorted ascending — Up/Down/UpDown/Random/RandomWalk/
    // Pedal/Converge/Diverge walk this one.
    std::vector<int> sortedPool;
    // Pitches in placement order (column 0 ascending, column 1 ascending, ...)
    // — AsPlaced walks this one. Duplicates preserved.
    std::vector<int> placedPool;
};

// Build both pools from the Act's grid plus any live held-chord pitches.
// Octave expansion (act.arp.octaveRange) is applied to both pools; the
// sorted pool is deduped after expansion, the placed pool keeps order.
inline ArpPools buildArpPools (const Act& act, const std::vector<int>& heldPitches)
{
    ArpPools pools;
    for (const auto& s : act.steps)
    {
        // Within a column, lower pitches first so a placed chord walks
        // bottom-up by default.
        std::vector<int> colPitches;
        for (const auto& nn : s.notes)
            colPitches.push_back (nn.pitch);
        std::sort (colPitches.begin(), colPitches.end());
        for (int p : colPitches)
        {
            pools.sortedPool.push_back (p);
            pools.placedPool.push_back (p);
        }
    }
    // Keys without a step of their own come after the placed ones.
    for (int p = 0; p < 128; ++p)
        if (act.arp.hasExtraKey (p)) { pools.sortedPool.push_back (p); pools.placedPool.push_back (p); }
    for (int hp : heldPitches) pools.sortedPool.push_back (hp);
    if (pools.sortedPool.empty()) return pools;

    std::sort (pools.sortedPool.begin(), pools.sortedPool.end());
    pools.sortedPool.erase (std::unique (pools.sortedPool.begin(), pools.sortedPool.end()),
                            pools.sortedPool.end());

    // Octave expansion replicates the pool above the originals, so a 1-pitch
    // placement still walks audibly when octaveRange > 1.
    const int octaveRange = juce::jlimit (1, 4, act.arp.octaveRange);
    auto expand = [octaveRange] (std::vector<int>& v, bool resort)
    {
        if (octaveRange <= 1 || v.empty()) return;
        auto base = v;
        for (int o = 1; o < octaveRange; ++o)
            for (int p : base)
                v.push_back (juce::jlimit (0, 127, p + 12 * o));
        if (resort)
        {
            std::sort (v.begin(), v.end());
            v.erase (std::unique (v.begin(), v.end()), v.end());
        }
    };
    expand (pools.sortedPool, true);
    expand (pools.placedPool, false);    // keep placement order

    return pools;
}

// Resolve the pool index for one arp fire.
//   counter — the act-wide fire counter (ticks once per fire).
//   sz      — walk-pool size (must be >= 1).
//   lastIdx — the index emitted by the PREVIOUS fire (RandomWalk steps ±1
//             from it).
//   rng     — random source for Random/RandomWalk. Live playback passes
//             juce::Random::getSystemRandom(); export passes a seeded one.
inline int arpIndexFor (ArpPattern pat, int counter, int sz, int lastIdx,
                        juce::Random& rng)
{
    if (sz <= 1) return 0;
    auto wrap = [sz] (int x) { return ((x % sz) + sz) % sz; };
    switch (pat)
    {
        case ArpPattern::AsPlaced:
        case ArpPattern::Up:
            return wrap (counter);
        case ArpPattern::Down:
            return (sz - 1) - wrap (counter);
        case ArpPattern::UpDown:
        {
            int period = juce::jmax (1, (sz - 1) * 2);
            int p2 = ((counter % period) + period) % period;
            return (p2 < sz) ? p2 : (period - p2);
        }
        case ArpPattern::Random:
            return rng.nextInt (sz);
        case ArpPattern::RandomWalk:
        {
            // ±1 step from the previous arp index, wrap on edges.
            int delta = (rng.nextInt (2) == 0) ? -1 : 1;
            return wrap (lastIdx + delta);
        }
        case ArpPattern::Pedal:
        {
            // Even fires: root (pool[0]). Odd fires: walk up the remaining
            // pool. Classic bass-pedal arp shape.
            if ((counter % 2) == 0) return 0;
            return wrap (1 + counter / 2);
        }
        case ArpPattern::Converge:
        {
            // Outside-in: pool[0], pool[sz-1], pool[1], pool[sz-2], ...
            int half = wrap (counter);
            return (half % 2 == 0) ? half / 2
                                   : (sz - 1) - (half / 2);
        }
        case ArpPattern::Diverge:
        {
            // Inside-out: centre, centre-1, centre+1, centre-2, ...
            int centre = sz / 2;
            int step2  = (counter + 1) / 2;
            int sign   = (counter % 2 == 0) ? 0 : 1;
            return wrap (centre + (sign == 0 ? -step2 : step2));
        }
    }
    return wrap (counter);
}

// Fires-per-step multiplier: the arp rate is an absolute division compared
// against the Act's step rate at fire time (see ArpSettings::rateDivision).
inline int arpRateMultiplier (const Act& act)
{
    int arpDiv  = juce::jmax (1, act.arp.rateDivision);
    int stepDiv = juce::jmax (1, act.seqRateDivision);
    int mul     = juce::jmax (1, (int) std::round ((double) arpDiv / (double) stepDiv));
    return juce::jlimit (1, 16, mul);
}

} // namespace gridtheory
