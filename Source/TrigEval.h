// TrigEval.h
//
// Trig condition evaluation. A condition is evaluated against a play counter
// (which counts how many times the containing unit has been active) and a
// "previous fired" flag (which tracks whether the same cell fired last time
// it was evaluated within the current section).
//
// All semantics per DESIGN.md §9. PREV/!PREV use within-section history;
// Ratio/Percent use playCount; ONCE uses a session-level "already fired" bit
// that does not reset on interruption.

#pragma once

#include "GridTheoryTypes.h"
#include <juce_core/juce_core.h>

namespace gridtheory
{

struct TrigEvalState
{
    int  playCount      = 0;     // current counter (1-based on first eval after reset)
    bool prevFired      = false; // did the same cell fire on its previous evaluation?
    bool onceFiredEver  = false; // session-level flag for ONCE conditions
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
            // 1-based playCount: fires on the first tc.ratioN of every tc.ratioM plays
            int posInCycle = ((state.playCount - 1) % tc.ratioM + tc.ratioM) % tc.ratioM;
            return posInCycle < tc.ratioN;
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
    }
    return true;
}

} // namespace gridtheory
