// LFOEngine.h
//
// Runtime LFO evaluation. Per Act, four LFO slots. Each slot tracks its own
// phase in cycles — advanced by ppq (tempo-synced) or seconds (free-running).
// The Sequencer advances the ACTIVE Act's LFOs at every step boundary and at
// block end, so values are sample-ordered with the note stream. Each slot's
// value (bipolar -1..1, depth-scaled) is routed to:
//   - an internal destination (velocity / gate / probability, applied by the
//     Sequencer at step-fire time via internalModValue())
//   - a MIDI CC output (mapped to 0..127, emitted only when the 7-bit value
//     changes so we never flood the CC stream)
// Both destinations can be active at once.
//
// Cross-modulation: slot N can modulate slot M's rate (+/- 2 octaves at full
// amount) or depth (additive). Sources use their value from the previous
// advance — one control-period of delay, no ordering puzzles, RT-safe.
//
// Phase policy: phases accumulate from the moment an Act becomes active.
// noteActSwitch() re-zeroes the phase of slots with resetOnSwitch = true
// (the default); free-run slots keep their phase across Act switches.
// Inactive Acts' LFOs are frozen. resetAll() runs on transport restart.

#pragma once

#include "GridTheoryTypes.h"
#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>

namespace gridtheory
{

class LFOEngine
{
public:
    // Zero every slot of every Act (transport restart / rewind).
    void resetAll();

    // Called by the Sequencer when actIndex becomes the active Act. Resets
    // phases per-slot resetOnSwitch policy and forces a CC refresh so the
    // incoming Act's routed CCs re-send immediately.
    void noteActSwitch (const Act& act, int actIndex);

    // Advance the given Act's LFOs by ppqDelta quarter-notes (synced slots)
    // or secondsDelta (free-running slots), then emit any changed CC values
    // into `midi` at `sampleOffsetInBlock`.
    void advance (const Act& act,
                  int actIndex,
                  double ppqDelta,
                  double secondsDelta,
                  juce::MidiBuffer& midi,
                  int sampleOffsetInBlock);

    // Feed a fired note's final velocity (0..1) to VelocityFollower slots.
    void noteVelocity (int actIndex, float velocity01);

    // Depth-scaled bipolar value of one slot after the last advance.
    float currentValue (int actIndex, int lfoIndex) const;

    // Sum of every slot in `act` routed at the given internal target ID
    // (see lfo_target). Bipolar; the Sequencer adds it to the base value.
    float internalModValue (const Act& act, int actIndex, const char* targetID) const;

    // UI mirrors — safe to read from the message thread while audio runs.
    float displayPhase (int actIndex, int lfoIndex) const;
    float displayValue (int actIndex, int lfoIndex) const;

    // The same phases and followers as another engine (Forecast.h).
    void copyFrom (const LFOEngine& o)
    {
        for (size_t a = 0; a < runtime.size(); ++a)
            for (size_t i = 0; i < runtime[a].size(); ++i)
            {
                auto& to = runtime[a][i];
                const auto& from = o.runtime[a][i];
                to.phase = from.phase; to.lastValue = from.lastValue; to.followerLevel = from.followerLevel;
                to.lastCCSent = from.lastCCSent; to.lastCCNumber = from.lastCCNumber; to.lastCCChannel = from.lastCCChannel;
            }
    }

private:
    struct RuntimeLFO
    {
        double phase         = 0.0;    // cycles, wrapped to [0, 1)
        float  lastValue     = 0.0f;   // depth-scaled bipolar -1..1
        int    lastCCSent    = -1;     // last 7-bit CC emitted; -1 = force send
        int    lastCCNumber  = -1;     // CC number/channel the last emit used —
        int    lastCCChannel = -1;     //   a mid-play reassign forces a re-send
        float  followerLevel = 0.0f;   // VelocityFollower envelope, 0..1
        std::atomic<float> uiPhase { 0.0f };
        std::atomic<float> uiValue { 0.0f };
    };

    std::array<std::array<RuntimeLFO, 4>, 16> runtime;

    static bool  validIndices (int actIndex, int lfoIndex)
    {
        return actIndex >= 0 && actIndex < 16 && lfoIndex >= 0 && lfoIndex < 4;
    }
    static double cyclesPerQuarter (int rateDivision);
    float evaluate (const LFOConfig& cfg, double phase01, float followerLevel) const
    {
        return evaluateShape (cfg, phase01, followerLevel);
    }

public:
    // One cycle of a slot's shape at phase 0..1, bipolar, before depth.
    // Static and pure so the UI previews and the Drawn seeding share it.
    static float evaluateShape (const LFOConfig& cfg, double phase01, float followerLevel = 0.0f);

    // Fill a slot's drawn table by sampling another shape (used when a slot
    // first switches to Drawn, so it starts from what it was playing).
    static void seedDrawnFrom (LFOConfig& cfg, LFOShape from);
};

} // namespace gridtheory
