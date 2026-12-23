// HeldPads.h
//
// The notes held pads have started. Two pads can be the same note (KEYS
// repeats notes from row to row, CHORDS share tones), so a note ends when
// the LAST pad holding it comes up, and pressing its twin plays it again.
// `emit (channel, note, on)` sends one note event. No allocation.

#pragma once

#include <array>
#include "LaunchpadSurface.h"

namespace gridtheory::launchpad
{

class HeldPads
{
public:
    template <typename Emit> void start (int id, int channel, juce::uint64 notes, Emit&& emit)
    {
        end (id, emit);
        each (notes, [&] (int n)
        {
            if (isHeld (channel, n)) emit (channel, n, false);
            emit (channel, n, true);
        });
        pads[(size_t) id] = { channel, notes };
    }

    template <typename Emit> void end (int id, Emit&& emit)
    {
        const auto was = pads[(size_t) id];
        pads[(size_t) id] = {};
        each (was.notes, [&] (int n) { if (! isHeld (was.channel, n)) emit (was.channel, n, false); });
    }

    template <typename Emit> void endAll (Emit&& emit)
    {
        for (int id = 0; id < kNumIds; ++id) end (id, emit);
    }

    void forget() { pads.fill ({}); }

private:
    struct Pad { int channel = 1; juce::uint64 notes = kNoNotes; };
    std::array<Pad, kNumIds> pads {};

    template <typename Fn> static void each (juce::uint64 notes, Fn&& fn)
    {
        if (notes == kNoNotes) return;
        for (int i = 0; i < 8; ++i)
            if (const int n = (int) ((notes >> (8 * i)) & 0xFF); n < 128) fn (n);
    }

    bool isHeld (int channel, int note) const
    {
        bool held = false;
        for (const auto& p : pads)
            if (p.channel == channel) each (p.notes, [&] (int n) { held |= n == note; });
        return held;
    }
};

} // namespace gridtheory::launchpad
