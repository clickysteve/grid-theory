// GridSplit.h
//
// "Split steps": turns an Act of N steps at 1/16 into 2N steps at 1/32 that
// plays the same thing, so there are real steps in between to put notes on.
//
// Everything measured in steps doubles here. Everything that COUNTS steps
// (swing, transport modes, accents, locked chance) reads Act::gridSplit
// instead, through the helpers in SeqHelpers.h and ActVoices.h.
//
// Not real-time safe: it moves note vectors around. Run it on a copy.

#pragma once

#include "ActVoices.h"
#include "ArpHelpers.h"

namespace gridtheory
{

// Why this Act cannot be split, or nullptr when it can.
inline const char* splitBlocker (const Act& act)
{
    // The Arp's columns are triggers for a pool of notes, not notes in time.
    if (act.mode == Mode::Arp)                  return "not in Arp mode";
    if (actLength (act) > 32)                   return "needs 32 steps or fewer";
    if (act.seqRateDivision > 24)               return "already at the finest rate";
    if (gridSplitOf (act) > 4)                  return "already split three times";
    for (const auto& v : act.canon)
        if (v.on && v.delaySteps > 32)          return "a voice enters more than 32 steps late";
    return nullptr;
}

namespace split_detail
{
    // Locks that replace a note's gate, or turn it into a share of a repeat.
    inline bool locksGate (const std::vector<PLock>& locks)
    {
        for (const auto& pl : locks)
            if (pl.paramID == plock_id::gate || pl.paramID == plock_id::ratchet) return true;
        return false;
    }

    // One bank of 64 steps. Steps 32..63 fall off the end: the caller only
    // splits Acts of up to 32 steps, so nothing there was playing.
    // keepSpan: notes stay two steps wide even when they sound for less
    // (something other than the note decides the gate).
    inline void splitBank (std::array<GridStep, 64>& steps, Mode mode, bool keepSpan, int arpFires)
    {
        for (int i = 31; i >= 0; --i)
        {
            GridStep s = std::move (steps[(size_t) i]);
            steps[(size_t) i] = {};
            steps[(size_t) (2 * i + 1)] = {};

            s.timingNudge *= 2.0f;
            bool repeats = s.ratchetCount > 1;
            for (const auto& n : s.notes) repeats = repeats || noteRepeats (mode, s, n) > 1;
            s.ratchetSpan  = (juce::int8) juce::jlimit (1, 8, repeats ? 2 * s.ratchetSpan : 1);
            // A long or skipped step stays so: both halves carry it.
            for (const auto& pl : s.pLocks)
                if (pl.paramID == plock_id::ticks || pl.paramID == plock_id::skip)
                    steps[(size_t) (2 * i + 1)].pLocks.push_back (pl);
            const bool keep = keepSpan || locksGate (s.pLocks);
            for (auto& n : s.notes)
            {
                const int len = juce::jmax (1, n.lengthSteps);
                if (mode == Mode::Arp)
                {
                    // Stashed Arp pattern: each column a note covers is one
                    // trigger. Two columns fire half as often each, so this
                    // is exact when a step fired an even number of times.
                    n.lengthSteps = arpFires % 2 == 0 ? 2 * len : juce::jmax (1, 2 * len - 1);
                    continue;
                }
                if (mode == Mode::Drum && len == 1)
                {
                    // Drums are triggers: one pad stays one pad, so the step
                    // after it is free for another hit.
                    if (! keep && noteRepeats (mode, s, n) <= 1) n.gate = juce::jlimit (0.05f, 1.0f, 2.0f * n.gate);
                    continue;
                }
                n.lengthSteps = 2 * len;
                // A ratchet's gate is a share of each repeat, not of the note.
                if (keep || s.ratchetCount > 1 || (mode == Mode::Mono && n.slide)) continue;
                const float sounds = 2.0f * (float) len * juce::jlimit (0.05f, 1.0f, n.gate);
                n.lengthSteps = juce::jmax (1, (int) std::ceil (sounds - 1.0e-4f));
                n.gate        = juce::jlimit (0.05f, 1.0f, sounds / (float) n.lengthSteps);
            }
            steps[(size_t) (2 * i)] = std::move (s);
        }
    }
}

// Does any Block or Song cell lock the gate or the ratchet? Then notes have to
// keep their full width to sound the same under that lock.
inline bool cellsLockGate (const Project& p)
{
    for (const auto& b : p.blocks)
        for (const auto& c : b.cells) if (split_detail::locksGate (c.pLocks)) return true;
    for (const auto& c : p.song.cells) if (split_detail::locksGate (c.pLocks)) return true;
    return false;
}

// Returns false (and changes nothing) when splitBlocker has a reason.
inline bool splitSteps (Act& act, bool cellGateLocks = false)
{
    if (splitBlocker (act) != nullptr) return false;

    bool keepSpan = cellGateLocks;
    for (const auto& l : act.lfos)
        if (l.internalTargetParamID == lfo_target::gate) keepSpan = true;
    // Columns of unequal length: fewer of them would not add up to the same.
    if (stepTimes (act, actLength (act)).any) keepSpan = true;

    const int arpFires = arpRateMultiplier (act);
    split_detail::splitBank (act.steps, act.mode, keepSpan, arpFires);
    // The other modes' patterns share this Act's length and rate.
    for (int m = 0; m < (int) act.modeStash.size(); ++m)
        split_detail::splitBank (act.modeStash[(size_t) m], (Mode) m, keepSpan, arpFires);

    act.length           = 2 * actLength (act);
    act.pageCount        = juce::jlimit (1, 4, 2 * act.pageCount);
    act.seqRateDivision *= 2;
    act.gridSplit        = 2 * gridSplitOf (act);

    for (auto& L : act.ccLanes)
        for (int i = 31; i >= 0; --i)
        {
            const auto v = L.values[(size_t) i];
            L.values[(size_t) (2 * i + 1)] = -1;
            L.values[(size_t) (2 * i)]     = v;
        }

    act.loops.rhythmLen = juce::jmin (64, 2 * act.loops.rhythmLen);
    if (act.loops.perStep)
    {
        act.loops.pitchLen = juce::jmin (64, 2 * act.loops.pitchLen);
        act.loops.velLen   = juce::jmin (64, 2 * act.loops.velLen);
    }
    for (auto& v : act.canon) v.delaySteps = juce::jmin (64, 2 * v.delaySteps);
    for (auto& lane : act.drum.lanes) lane.length = juce::jmin (64, 2 * lane.length);
    return true;
}

} // namespace gridtheory
