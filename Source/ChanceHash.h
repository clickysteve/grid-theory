// ChanceHash.h
//
// Seeded, repeatable chance. With an Act's chanceLoop > 0, every random
// decision the engine makes for that Act's steps (Chance trig, per-note
// probability, velocity jitter) is a pure function of
//
//     (Act::chanceSeed, Act index, step, sub-key, pass mod chanceLoop, salt)
//
// instead of a draw from a running RNG. The same pass of the loop therefore
// rolls the same way every time it comes round, a new seed re-rolls the whole
// Act, and anything that knows the pass number (a preview, MIDI export) can
// reproduce what the engine played.
//
// Pass = the step's own play counter (stepPlayCount, or the lane's counter in
// polymetric Acts) minus one, the same counter Ratio and Recurrence read. It
// restarts with the section (Act switch, retrigger, transport start), so a
// locked Act plays the same way each time it starts.
//
// Pure, header-only, allocation-free: safe on the audio thread.

#pragma once

#include "GridTheoryTypes.h"
#include <juce_core/juce_core.h>

namespace gridtheory
{

// Loop lengths offered in the UI. 0 (free) is not in the list.
constexpr int kChanceLoopChoices[] = { 1, 2, 4, 8, 16 };
constexpr int kChanceLoopMax       = 16;

// What a roll is for, so the decisions on one step are independent.
enum ChanceSalt : int
{
    kSaltStepTrig  = 1,   // the step's Chance (Percent) trig
    kSaltNoteProb  = 2,   // a note's probability
    kSaltVelJitter = 3    // velocity jitter
};

// SplitMix64 finaliser: a good 64-bit avalanche in a few multiplies.
inline juce::uint64 chanceMix (juce::uint64 x) noexcept
{
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

inline juce::uint64 chanceKey (juce::uint32 seed, int act, int step, int sub,
                               int pass, int salt) noexcept
{
    juce::uint64 h = chanceMix ((juce::uint64) seed);
    h = chanceMix (h ^ (juce::uint64) (juce::uint32) act);
    h = chanceMix (h ^ ((juce::uint64) (juce::uint32) step << 8));
    h = chanceMix (h ^ ((juce::uint64) (juce::uint32) sub  << 16));
    h = chanceMix (h ^ ((juce::uint64) (juce::uint32) pass << 24));
    h = chanceMix (h ^ ((juce::uint64) (juce::uint32) salt << 40));
    return h;
}

// [0, 1) from the top 24 bits (exactly representable in a float).
inline float chanceUnit (juce::uint64 h) noexcept
{
    return (float) (h >> 40) * (1.0f / 16777216.0f);
}

inline bool chanceLocked (const Act& act) noexcept
{
    return act.chanceLoop > 0;
}

// Pass index inside the lock loop for a 1-based play counter.
inline int chancePass (int playCount, int loop) noexcept
{
    const int p = juce::jmax (0, playCount - 1);
    const int l = juce::jlimit (1, kChanceLoopMax, loop);
    return p % l;
}

// Recurrence: does the ticked-pass mask include this 1-based play count?
inline bool recurrenceFires (const TrigCondition& tc, int playCount) noexcept
{
    const int len = juce::jlimit (1, kRecurrenceMaxLength, tc.ratioM);
    const int pos = ((playCount - 1) % len + len) % len;
    return ((tc.ratioN >> pos) & 1) != 0;
}

// The passes of its cycle a Ratio or Recurrence plays on, as bits; 0 = it is
// neither. "2:2" and "tick pass 2 of 2" are the same condition.
inline int passMask (const TrigCondition& tc)
{
    if (tc.type == TrigConditionType::Ratio)      return tc.ratioN >= 1 && tc.ratioN <= 30 ? 1 << (tc.ratioN - 1) : 0;
    if (tc.type == TrigConditionType::Recurrence) return tc.ratioN;
    return 0;
}

} // namespace gridtheory
