// LFOEngineTests.cpp
// Exercises LFOEngine phase advance, CC change-detection, act-switch reset,
// cross-mod, internal target summing, and the velocity follower. Unlike
// SeqHelpersTests this links juce_audio_basics (MidiBuffer). Build with:
//   cmake --build build --target LFOEngineTests

#include <juce_audio_basics/juce_audio_basics.h>
#include "LFOEngine.h"
#include <iostream>

using namespace gridtheory;

static int failures = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { std::cout << "FAIL: " << msg << "\n"; ++failures; } \
} while (0)

static int countCC (const juce::MidiBuffer& mb)
{
    int n = 0;
    for (const auto meta : mb) if (meta.getMessage().isController()) ++n;
    return n;
}

int main()
{
    // --- Phase advance + value sanity -----------------------------------
    {
        LFOEngine eng;
        Act act;
        act.lfos[0].shape = LFOShape::Sine;
        act.lfos[0].synced = true;
        act.lfos[0].rateDivision = 4;      // 1/4 note = 1 cycle per quarter
        act.lfos[0].depth = 1.0f;
        act.lfos[0].midiCCNumber = 74;

        juce::MidiBuffer mb;
        // Advance a quarter of a cycle: sine(0.25 * 2pi) = 1.0
        eng.advance (act, 0, 0.25, 0.125, mb, 0);
        CHECK (std::abs (eng.currentValue (0, 0) - 1.0f) < 1e-4f,
               "sine at quarter phase should be +1");
        CHECK (countCC (mb) == 1, "first advance emits one CC");

        // Same value again (full cycle later) -> CC unchanged, no re-emit.
        juce::MidiBuffer mb2;
        eng.advance (act, 0, 1.0, 0.5, mb2, 0);
        CHECK (countCC (mb2) == 0, "unchanged CC value must not re-emit");
    }

    // --- CC change detection across a sweep ------------------------------
    {
        LFOEngine eng;
        Act act;
        act.lfos[0].shape = LFOShape::Saw;
        act.lfos[0].rateDivision = 4;
        act.lfos[0].depth = 1.0f;
        act.lfos[0].midiCCNumber = 1;
        int total = 0;
        for (int i = 0; i < 1000; ++i)
        {
            juce::MidiBuffer mb;
            eng.advance (act, 0, 0.001, 0.0005, mb, 0);
            total += countCC (mb);
        }
        // One full saw cycle quantised to 7 bits: at most ~128 distinct values
        // (+ wraparound). Without change detection this would be 1000.
        CHECK (total <= 260, "change detection caps CC count (got "
                              + std::to_string (total) + ")");
        CHECK (total >= 100, "sweep should still emit a healthy CC stream (got "
                              + std::to_string (total) + ")");
    }

    // --- Act switch reset policy -----------------------------------------
    {
        LFOEngine eng;
        Act act;
        act.lfos[0].depth = 1.0f;
        act.lfos[0].rateDivision = 4;
        act.lfos[0].resetOnSwitch = true;
        act.lfos[0].midiCCNumber = 7;
        act.lfos[1].depth = 1.0f;
        act.lfos[1].rateDivision = 4;
        act.lfos[1].resetOnSwitch = false;   // free-run
        act.lfos[1].midiCCNumber = 8;

        juce::MidiBuffer mb;
        eng.advance (act, 3, 0.30, 0.15, mb, 0);
        float p0 = eng.displayPhase (3, 0), p1 = eng.displayPhase (3, 1);
        CHECK (p0 > 0.0f && p1 > 0.0f, "phases advanced");

        eng.noteActSwitch (act, 3);
        CHECK (eng.displayPhase (3, 0) < 0.01f, "resetOnSwitch slot re-zeroed immediately");
        CHECK (std::abs (eng.displayPhase (3, 1) - p1) < 0.01f, "free-run slot phase survives switch");
        juce::MidiBuffer mb2;
        eng.advance (act, 3, 0.0001, 0.00005, mb2, 0);
        CHECK (eng.displayPhase (3, 0) < 0.01f, "resetOnSwitch slot still at phase 0");
        CHECK (std::abs (eng.displayPhase (3, 1) - p1) < 0.01f, "free-run slot kept phase");
        CHECK (countCC (mb2) == 2, "act switch forces CC refresh on both slots");
    }

    // --- Internal target summing ------------------------------------------
    {
        LFOEngine eng;
        Act act;
        act.lfos[0].shape = LFOShape::Square;   // +1 in first half-cycle
        act.lfos[0].rateDivision = 4;
        act.lfos[0].depth = 0.5f;
        act.lfos[0].internalTargetParamID = lfo_target::velocity;
        act.lfos[2].shape = LFOShape::Square;
        act.lfos[2].rateDivision = 4;
        act.lfos[2].depth = 0.25f;
        act.lfos[2].internalTargetParamID = lfo_target::velocity;

        juce::MidiBuffer mb;
        eng.advance (act, 0, 0.1, 0.05, mb, 0);
        float v = eng.internalModValue (act, 0, lfo_target::velocity);
        CHECK (std::abs (v - 0.75f) < 1e-4f, "two slots on velocity sum (0.5 + 0.25)");
        CHECK (eng.internalModValue (act, 0, lfo_target::gate) == 0.0f, "gate untargeted = 0");
    }

    // --- Cross-mod: depth, from an UNROUTED source --------------------------
    // (regression: cross-mod must work when the source slot has no
    //  destination of its own — the canonical "LFO 1 modulates LFO 2" setup)
    {
        LFOEngine eng;
        Act act;
        // Slot 0: square, +1 first half, no destination, cross-mods slot 1's
        // depth by +1.
        act.lfos[0].shape = LFOShape::Square;
        act.lfos[0].rateDivision = 1;           // slow
        act.lfos[0].depth = 1.0f;
        act.lfos[0].crossModTarget = 1;
        act.lfos[0].crossModParam  = 1;         // depth
        act.lfos[0].crossModAmount = 1.0f;
        // Slot 1: square, base depth 0 — only audible via cross-mod.
        act.lfos[1].shape = LFOShape::Square;
        act.lfos[1].rateDivision = 1;
        act.lfos[1].depth = 0.0f;
        act.lfos[1].internalTargetParamID = lfo_target::velocity;

        juce::MidiBuffer mb;
        eng.advance (act, 0, 0.1, 0.05, mb, 0);   // slot0 lastValue -> +1
        eng.advance (act, 0, 0.1, 0.05, mb, 0);   // slot1 now sees depthAdd +1
        float v = eng.internalModValue (act, 0, lfo_target::velocity);
        CHECK (std::abs (v - 1.0f) < 1e-4f,
               "cross-mod depth lifts a zero-depth slot to +1 (got "
               + std::to_string (v) + ")");
    }

    // --- Act switch: step-0 value is phase-correct, not stale ---------------
    // (regression: a step firing at the same boundary as the switch must
    //  read the incoming Act's phase-0 value)
    {
        LFOEngine eng;
        Act act;
        act.lfos[0].shape = LFOShape::Square;   // +1 at phase 0
        act.lfos[0].rateDivision = 4;
        act.lfos[0].depth = 0.8f;
        act.lfos[0].resetOnSwitch = true;
        act.lfos[0].internalTargetParamID = lfo_target::velocity;

        juce::MidiBuffer mb;
        eng.advance (act, 5, 0.6, 0.3, mb, 0);      // park at arbitrary phase (square -> -0.8)
        CHECK (eng.currentValue (5, 0) < 0.0f, "parked in negative half");
        eng.noteActSwitch (act, 5);                  // switch back in
        CHECK (std::abs (eng.internalModValue (act, 5, lfo_target::velocity) - 0.8f) < 1e-4f,
               "step 0 after switch reads phase-0 value (+depth), not stale");
    }

    // --- CC reassignment mid-play forces a send on the new controller -------
    {
        LFOEngine eng;
        Act act;
        act.lfos[0].shape = LFOShape::Square;    // static +1 for a while
        act.lfos[0].rateDivision = 1;
        act.lfos[0].depth = 1.0f;
        act.lfos[0].midiCCNumber = 74;

        juce::MidiBuffer mb;
        eng.advance (act, 0, 0.01, 0.005, mb, 0);
        CHECK (countCC (mb) == 1, "initial send on CC 74");

        act.lfos[0].midiCCNumber = 71;           // user reassigns mid-play
        juce::MidiBuffer mb2;
        eng.advance (act, 0, 0.01, 0.005, mb2, 0);   // value unchanged (+1)
        bool sent71 = false;
        for (const auto meta : mb2)
            if (meta.getMessage().isController()
                && meta.getMessage().getControllerNumber() == 71) sent71 = true;
        CHECK (sent71, "reassigned CC gets an initial value even when static");
    }

    // --- Velocity follower --------------------------------------------------
    {
        LFOEngine eng;
        Act act;
        act.lfos[0].shape = LFOShape::VelocityFollower;
        act.lfos[0].synced = false;
        act.lfos[0].rateHz = 2.0f;              // 0.5s decay constant
        act.lfos[0].depth = 1.0f;
        act.lfos[0].internalTargetParamID = lfo_target::velocity;

        juce::MidiBuffer mb;
        eng.noteVelocity (0, 1.0f);
        eng.advance (act, 0, 0.001, 0.0005, mb, 0);
        float peak = eng.currentValue (0, 0);
        CHECK (peak > 0.95f, "follower jumps to +1 on a loud note");
        for (int i = 0; i < 100; ++i) eng.advance (act, 0, 0.02, 0.01, mb, 0);  // 1s
        float decayed = eng.currentValue (0, 0);
        CHECK (decayed < peak - 0.5f, "follower decays over time");
    }


    // Drawn shape: stepped holds each point, smooth glides to the next
    // (wrapping), and seeding samples the old shape at the point centres.
    {
        LFOConfig cfg;
        cfg.shape = LFOShape::Drawn;
        CHECK (drawnLfoIsEmpty (cfg), "a fresh drawing is empty");
        cfg.drawn[0] = 1.0f;
        cfg.drawn[1] = -1.0f;
        CHECK (! drawnLfoIsEmpty (cfg), "a point makes it non-empty");
        CHECK (std::abs (LFOEngine::evaluateShape (cfg, 0.01) - 1.0f) < 1e-6f, "stepped: point 0");
        CHECK (std::abs (LFOEngine::evaluateShape (cfg, 1.5 / 16.0) + 1.0f) < 1e-6f, "stepped: point 1 holds");
        cfg.drawnSmooth = true;
        CHECK (std::abs (LFOEngine::evaluateShape (cfg, 0.5 / 16.0)) < 1e-5f, "smooth: halfway between +1 and -1");
        cfg.drawn[15] = 0.5f;
        CHECK (std::abs (LFOEngine::evaluateShape (cfg, 15.5 / 16.0) - 0.75f) < 1e-5f, "smooth: wraps from the last point to the first");

        LFOConfig sq;
        sq.shape = LFOShape::Square;
        LFOEngine::seedDrawnFrom (sq, LFOShape::Square);
        bool anyHigh = false, anyLow = false;
        for (auto v : sq.drawn) { anyHigh = anyHigh || v > 0.9f; anyLow = anyLow || v < -0.9f; }
        CHECK (anyHigh && anyLow, "seeding from a square fills both halves");
    }

    if (failures == 0) { std::cout << "all LFO engine tests passed\n"; return 0; }
    std::cout << failures << " failure(s)\n";
    return 1;
}
