// LFOEngine.cpp

#include "LFOEngine.h"
#include <cmath>

namespace gridtheory
{

double LFOEngine::cyclesPerQuarter (int rateDivision)
{
    // rateDivision encodes the note value: 16 = 1/16 (4 cycles per quarter),
    // 4 = 1/4 (1 cycle per quarter), 1 = whole bar (1 cycle per 4 quarters).
    return (double) juce::jmax (1, rateDivision) / 4.0;
}

float LFOEngine::evaluateShape (const LFOConfig& cfg, double phase01, float followerLevel)
{
    // phase01 in [0, 1); return bipolar -1..1
    phase01 = phase01 - std::floor (phase01);

    switch (cfg.shape)
    {
        case LFOShape::Drawn:
            return drawnLfoValue (cfg, phase01);
        case LFOShape::Sine:
            return (float) std::sin (phase01 * 2.0 * juce::MathConstants<double>::pi);
        case LFOShape::Triangle:
            return phase01 < 0.5 ? (float) (4.0 * phase01 - 1.0)
                                 : (float) (3.0 - 4.0 * phase01);
        case LFOShape::Saw:
            return (float) (2.0 * phase01 - 1.0);
        case LFOShape::Square:
            return phase01 < 0.5 ? 1.0f : -1.0f;
        case LFOShape::SampleHold:
        {
            // Pseudo-random, phase-stable S&H: hash the integer sub-cycle
            // number so a given phase always yields the same held value.
            int cycle = (int) std::floor (phase01 * 8.0);  // 8 holds per cycle
            uint32_t h = (uint32_t) (cycle * 2654435761u);
            return ((h & 0xFFFFu) / 32768.0f) - 1.0f;
        }
        case LFOShape::AHDEnvelope:
            // Attack 0..0.25, Hold 0.25..0.5, Decay 0.5..1.0 (simplified)
            if (phase01 < 0.25) return (float) (phase01 * 4.0);
            if (phase01 < 0.5)  return 1.0f;
            return (float) (1.0 - (phase01 - 0.5) * 2.0);
        case LFOShape::VelocityFollower:
            // Envelope of recent note velocities, mapped 0..1 -> -1..1 so a
            // silent track sits at -1 (CC 0) and full velocity hits +1 (CC 127).
            return followerLevel * 2.0f - 1.0f;
    }
    return 0.0f;
}

void LFOEngine::seedDrawnFrom (LFOConfig& cfg, LFOShape from)
{
    if (from == LFOShape::Drawn) return;
    LFOConfig src = cfg;
    src.shape = from == LFOShape::VelocityFollower ? LFOShape::Sine : from;   // no waveform to copy
    for (int i = 0; i < kLfoDrawPoints; ++i)
    {
        // Sample the middle of each point's slot, rounded to a tidy grid.
        const float v = evaluateShape (src, (i + 0.5) / kLfoDrawPoints);
        cfg.drawn[(size_t) i] = std::round (v * 100.0f) / 100.0f;
    }
}

void LFOEngine::resetAll()
{
    for (auto& actSlots : runtime)
        for (auto& rt : actSlots)
        {
            rt.phase         = 0.0;
            rt.lastValue     = 0.0f;
            rt.lastCCSent    = -1;
            rt.lastCCNumber  = -1;
            rt.lastCCChannel = -1;
            rt.followerLevel = 0.0f;
            rt.uiPhase.store (0.0f, std::memory_order_relaxed);
            rt.uiValue.store (0.0f, std::memory_order_relaxed);
        }
}

void LFOEngine::noteActSwitch (const Act& act, int actIndex)
{
    if (actIndex < 0 || actIndex >= 16) return;
    for (int i = 0; i < 4; ++i)
    {
        const auto& cfg = act.lfos[i];
        auto&       rt  = runtime[actIndex][i];
        if (cfg.resetOnSwitch)
        {
            rt.phase         = 0.0;
            rt.followerLevel = 0.0f;
        }
        // Re-evaluate immediately so a step firing at the very same boundary
        // as the switch (the common case — Block cell and step 0 coincide)
        // reads the incoming Act's phase-correct value, not a stale one from
        // the Act's previous activation. Base depth only — cross-mod catches
        // up on the next advance.
        rt.lastValue = (std::abs (cfg.depth) >= 0.001f)
                           ? evaluate (cfg, rt.phase, rt.followerLevel) * cfg.depth
                           : 0.0f;
        rt.uiPhase.store ((float) rt.phase, std::memory_order_relaxed);
        rt.uiValue.store (rt.lastValue,     std::memory_order_relaxed);

        // Force a CC refresh either way — the downstream synth may have been
        // driven to a different value by another Act (or another CC source).
        rt.lastCCSent = -1;
    }
}

void LFOEngine::advance (const Act& act,
                         int actIndex,
                         double ppqDelta,
                         double secondsDelta,
                         juce::MidiBuffer& midi,
                         int sampleOffsetInBlock)
{
    if (actIndex < 0 || actIndex >= 16) return;
    if (ppqDelta < 0.0)     ppqDelta = 0.0;
    if (secondsDelta < 0.0) secondsDelta = 0.0;

    auto& slots = runtime[actIndex];

    // Cross-mod pass — gather what each source slot contributes to its
    // target's rate and depth, using values from the PREVIOUS advance.
    double rateMul [4] = { 1.0, 1.0, 1.0, 1.0 };
    float  depthAdd[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    for (int s = 0; s < 4; ++s)
    {
        const auto& cfg = act.lfos[s];
        const int   tgt = cfg.crossModTarget;
        if (tgt < 0 || tgt > 3 || tgt == s)          continue;
        if (std::abs (cfg.crossModAmount) < 0.001f)  continue;

        // NB: no depth gate here — lastValue is already depth-scaled, so an
        // inert source contributes 0 naturally, and a source whose depth
        // comes entirely from ANOTHER slot's depth cross-mod still chains.
        const float src = slots[s].lastValue;
        if (cfg.crossModParam == 0)
            // Rate: +/- 2 octaves of speed at full amount.
            rateMul[tgt] *= std::pow (2.0, (double) (src * cfg.crossModAmount) * 2.0);
        else
            depthAdd[tgt] += src * cfg.crossModAmount;
    }

    for (int i = 0; i < 4; ++i)
    {
        const auto& cfg = act.lfos[i];
        auto&       rt  = slots[i];

        // Advance phase regardless of depth/routing so turning depth up
        // mid-performance lands on a phase that kept moving with the music.
        if (cfg.shape == LFOShape::VelocityFollower)
        {
            // Follower decays toward 0 with a time constant of one LFO period.
            double periodSeconds;
            if (cfg.synced)
            {
                const double cpq = cyclesPerQuarter (cfg.rateDivision) * rateMul[i];
                const double quartersPerSecond = (ppqDelta > 1.0e-9 && secondsDelta > 1.0e-9)
                                                     ? ppqDelta / secondsDelta : 2.0;
                periodSeconds = (cpq > 1.0e-9 && quartersPerSecond > 1.0e-9)
                                    ? 1.0 / (cpq * quartersPerSecond) : 0.5;
            }
            else
            {
                periodSeconds = 1.0 / juce::jmax (0.01, (double) cfg.rateHz * rateMul[i]);
            }
            if (secondsDelta > 0.0 && periodSeconds > 1.0e-6)
                rt.followerLevel *= (float) std::exp (-secondsDelta / periodSeconds);
        }
        else if (cfg.synced)
        {
            rt.phase += ppqDelta * cyclesPerQuarter (cfg.rateDivision) * rateMul[i];
        }
        else
        {
            rt.phase += secondsDelta * juce::jmax (0.0, (double) cfg.rateHz) * rateMul[i];
        }
        rt.phase = rt.phase - std::floor (rt.phase);

        const float effDepth = juce::jlimit (-1.0f, 1.0f, cfg.depth + depthAdd[i]);

        // Value is computed whenever the slot has any effective depth — NOT
        // gated on having a destination, because an un-routed slot can still
        // be a cross-mod source for another slot.
        float v = 0.0f;
        if (std::abs (effDepth) >= 0.001f)
            v = evaluate (cfg, rt.phase, rt.followerLevel) * effDepth;

        rt.lastValue = v;
        rt.uiPhase.store ((float) rt.phase, std::memory_order_relaxed);
        rt.uiValue.store (v,               std::memory_order_relaxed);

        // MIDI CC out — only when the quantised 7-bit value actually changes,
        // or when the destination CC number/channel was edited (a static value
        // must still land once on the NEW controller).
        if (cfg.midiCCNumber >= 0 && cfg.midiCCNumber <= 127
            && std::abs (effDepth) >= 0.001f)
        {
            const int ch = juce::jlimit (1, 16, cfg.midiCCChannel);
            if (cfg.midiCCNumber != rt.lastCCNumber || ch != rt.lastCCChannel)
                rt.lastCCSent = -1;

            const int ccVal = juce::jlimit (0, 127,
                (int) std::round ((v + 1.0f) * 63.5f));   // bipolar -1..1 -> 0..127
            if (ccVal != rt.lastCCSent)
            {
                midi.addEvent (juce::MidiMessage::controllerEvent (
                                   ch, cfg.midiCCNumber, ccVal),
                               sampleOffsetInBlock);
                rt.lastCCSent    = ccVal;
                rt.lastCCNumber  = cfg.midiCCNumber;
                rt.lastCCChannel = ch;
            }
        }
    }
}

void LFOEngine::noteVelocity (int actIndex, float velocity01)
{
    if (actIndex < 0 || actIndex >= 16) return;
    const float v = juce::jlimit (0.0f, 1.0f, velocity01);
    for (auto& rt : runtime[actIndex])
        rt.followerLevel = juce::jmax (rt.followerLevel, v);   // fast attack, slow decay
}

float LFOEngine::currentValue (int actIndex, int lfoIndex) const
{
    if (! validIndices (actIndex, lfoIndex)) return 0.0f;
    return runtime[actIndex][lfoIndex].lastValue;
}

float LFOEngine::internalModValue (const Act& act, int actIndex, const char* targetID) const
{
    if (actIndex < 0 || actIndex >= 16 || targetID == nullptr) return 0.0f;
    float sum = 0.0f;
    for (int i = 0; i < 4; ++i)
        if (act.lfos[i].internalTargetParamID == targetID)
            sum += runtime[actIndex][i].lastValue;
    return juce::jlimit (-1.0f, 1.0f, sum);
}

float LFOEngine::displayPhase (int actIndex, int lfoIndex) const
{
    if (! validIndices (actIndex, lfoIndex)) return 0.0f;
    return runtime[actIndex][lfoIndex].uiPhase.load (std::memory_order_relaxed);
}

float LFOEngine::displayValue (int actIndex, int lfoIndex) const
{
    if (! validIndices (actIndex, lfoIndex)) return 0.0f;
    return runtime[actIndex][lfoIndex].uiValue.load (std::memory_order_relaxed);
}

} // namespace gridtheory
