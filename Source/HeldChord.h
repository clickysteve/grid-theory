// HeldChord.h
//
// Tracks currently-held MIDI notes for Arp mode. Feed it note-on/note-off
// events; it exposes a sorted list of pitches. With latch on, releases are
// held until the next note-on pressed after all keys have been released
// (classic latch behaviour).

#pragma once

#include <vector>
#include <algorithm>
#include <mutex>

namespace gridtheory
{

class HeldChord
{
public:
    void setLatch (bool l) { latch = l; }
    bool isLatched() const { return latch; }

    void noteOn (int pitch)
    {
        std::lock_guard<std::mutex> g (m);
        if (latch && allReleased)
        {
            held.clear();
            allReleased = false;
        }
        if (std::find (held.begin(), held.end(), pitch) == held.end())
        {
            held.push_back (pitch);
            std::sort (held.begin(), held.end());
        }
        pressedCount++;
    }

    void noteOff (int pitch)
    {
        std::lock_guard<std::mutex> g (m);
        pressedCount = std::max (0, pressedCount - 1);
        if (latch)
        {
            // Only mark allReleased when all physical keys lift; don't remove from held.
            if (pressedCount == 0)
                allReleased = true;
        }
        else
        {
            auto it = std::find (held.begin(), held.end(), pitch);
            if (it != held.end()) held.erase (it);
        }
    }

    void clear()
    {
        std::lock_guard<std::mutex> g (m);
        held.clear();
        pressedCount = 0;
        allReleased = true;
    }

    // Thread-safe snapshot (for audio thread)
    std::vector<int> snapshot() const
    {
        std::lock_guard<std::mutex> g (m);
        return held;
    }

    int size() const
    {
        std::lock_guard<std::mutex> g (m);
        return (int) held.size();
    }

private:
    mutable std::mutex m;
    std::vector<int>   held;
    bool               latch = false;
    bool               allReleased = true;
    int                pressedCount = 0;
};

} // namespace gridtheory
