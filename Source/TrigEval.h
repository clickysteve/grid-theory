// TrigEval.h
//
// Trig condition evaluation. A condition is evaluated against a play counter
// (which counts how many times the containing unit has been active) and a
// "previous fired" flag (which tracks whether the same cell fired last time
// it was evaluated within the current section).
//
// All semantics per DESIGN.md §9. PREV/!PREV use within-section history;
// Ratio/Percent/1ST use playCount; ONCE uses a session-level "already fired"
// bit that does not reset on interruption; FILL/!FILL read the live Fill
// switch.

#pragma once

#include "GridTheoryTypes.h"
#include "ChanceHash.h"
#include <juce_core/juce_core.h>

namespace gridtheory
{

struct TrigEvalState
{
    int  playCount      = 0;     // current counter (1-based on first eval after reset)
    bool prevFired      = false; // did the same cell fire on its previous evaluation?
    bool onceFiredEver  = false; // session-level flag for ONCE conditions
    bool fillActive     = false; // FILL engaged (button / host "fill" param)
    bool heardNote      = true;  // the note Played / NotPlayed listens for was heard
};

// Returns true if the trig fires. Updates the onceFiredEver flag as a side
// effect when appropriate.
inline bool evaluateTrig (const TrigCondition& tc,
                          const TrigEvalState& state,
                          juce::Random& rng,
                          bool& outOnceFiredEver)
{
    outOnceFiredEver = state.onceFiredEver;

    switch (tc.type)
    {
        case TrigConditionType::None:
            return true;

        case TrigConditionType::Ratio:
        {
            if (tc.ratioM <= 0) return false;
            // 1-based playCount: N:M is the Nth pass of every M (2:2 = every
            // second time), the way hardware sequencers write it.
            int posInCycle = ((state.playCount - 1) % tc.ratioM + tc.ratioM) % tc.ratioM;
            return posInCycle == tc.ratioN - 1;
        }

        case TrigConditionType::Percent:
        {
            float r = rng.nextFloat() * 100.0f;
            return r < tc.percent;
        }

        case TrigConditionType::Prev:
            return state.prevFired;

        case TrigConditionType::NotPrev:
            return ! state.prevFired;

        case TrigConditionType::Once:
            if (state.onceFiredEver) return false;
            outOnceFiredEver = true;
            return true;

        case TrigConditionType::Fill:     return state.fillActive;
        case TrigConditionType::NotFill:  return ! state.fillActive;

        // playCount is 1-based and resets when the containing section
        // restarts (Act switch, retrigger, transport start), so "first pass"
        // is simply the first evaluation since then.
        case TrigConditionType::First:    return state.playCount <= 1;
        case TrigConditionType::NotFirst: return state.playCount > 1;

        // Same counter as Ratio: the ticked passes of a 1..8 pass cycle.
        case TrigConditionType::Recurrence: return recurrenceFires (tc, state.playCount);

        case TrigConditionType::Played:    return state.heardNote;
        case TrigConditionType::NotPlayed: return ! state.heardNote;
    }
    return true;
}

} // namespace gridtheory
