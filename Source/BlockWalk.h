// BlockWalk.h
//
// Which cell of a Block plays at each arrival, when cells say what happens
// next (BlockCell::follow): play this many times, then carry on, go to a cell,
// or any other; and now and then somewhere else instead.
//
// Everything follows from the arrival number: the walk is made from the start
// of the section, and "now and then" is a hash of the arrival and a salt. So
// the Sequencer, the MIDI export and the screen agree, and the same section
// played again under the same salt goes the same way. A Block without any
// follow keeps the plain sum. Allocation-free.

#pragma once

#include "SeqHelpers.h"

namespace gridtheory
{

inline bool followActive (const CellFollow& f)
{ return f.plays > 1 || f.then != kFollowOn || f.oneIn > 0; }

inline bool blockFollows (const Block& b)
{
    for (int i = 0; i < juce::jlimit (1, 64, b.length); ++i) if (followActive (b.cells[(size_t) i].follow)) return true;
    return false;
}

inline int plainBlockCell (const Block& b, int raw)
{ return juce::jlimit (0, 63, applyTransportMode (raw, juce::jlimit (1, 64, b.length), b.transportMode)); }

struct BlockWalk
{
    static constexpr int kMaxSteps = 4096;       // further on than that, plain again

    int raw = -1, slot = 0, played = 0, jumps = 0;
    int block = -1, forced = -1;                 // forced: a direction that never gets there by itself
    juce::uint32 salt = 0;

    int cell (const Block& b) const { return forced >= 0 ? forced : plainBlockCell (b, slot); }

    void step (const Block& b)
    {
        const auto& f = b.cells[(size_t) cell (b)].follow;
        ++raw;
        if (++played < juce::jlimit (1, 16, (int) f.plays)) return;
        played = 0;
        int to = f.then;
        if (f.oneIn > 0 && roll (1) % (juce::uint32) f.oneIn == 0) to = f.orElse;
        const int here = cell (b), len = juce::jlimit (1, 64, b.length);
        if (to == kFollowAny)
        {
            // Any other cell with something in it.
            int n = 0, pick[64];
            for (int i = 0; i < len; ++i) if (i != here && b.cells[(size_t) i].actIndex != kBlockCellEmpty) pick[n++] = i;
            to = n > 0 ? pick[roll (2) % (juce::uint32) n] : kFollowOn;
        }
        ++slot;
        forced = -1;
        if (to < 0 || to >= len) return;
        ++jumps;
        // From there on in the Block's own direction.
        for (int k = 0; k < 2 * len; ++k) if (plainBlockCell (b, slot + k) == to) { slot += k; return; }
        forced = to;
    }

    // The cell of arrival `target`. Cheap when it moves forward one at a time.
    int at (const Block& b, int blockIndex, juce::uint32 newSalt, int target)
    {
        if (! blockFollows (b)) { raw = -1; return plainBlockCell (b, target); }
        if (raw < 0 || target < raw || block != blockIndex || salt != newSalt)
        { *this = {}; raw = 0; block = blockIndex; salt = newSalt; }
        for (int n = 0; raw < target; ++n)
        {
            if (n >= kMaxSteps) { slot += target - raw; raw = target; played = 0; forced = -1; break; }
            step (b);
        }
        return cell (b);
    }

private:
    juce::uint32 roll (int what) const
    { return (juce::uint32) (chanceKey (0x424c4bu + salt, block, slot & 63, 0, raw, 60 + what) >> 20); }
};

// Arrivals in one time through the Block, repeats and jumps included: until it
// is back at its first cell.
inline int blockPassArrivals (const Block& b, int blockIndex)
{
    const int len = juce::jlimit (1, 64, b.length);
    if (! blockFollows (b)) return len;
    BlockWalk w;
    const int first = w.at (b, blockIndex, 0, 0), most = juce::jmin (256, 4 * len + 32);
    for (int raw = 1; raw < most; ++raw)
        if (w.at (b, blockIndex, 0, raw) == first && w.played == 0 && raw >= len) return raw;
    return juce::jmin (64, 4 * len);
}

} // namespace gridtheory
