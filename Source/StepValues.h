// StepValues.h
//
// The per-step values the Launchpad's NOTE view and the value strip under the
// grid both edit (velocity, gate, chance, nudge, ratchet, condition, slide,
// mute). One writer for both, so the screen and the pads cannot disagree.
// Pure; the caller holds the state lock.

#pragma once

#include "GridTheoryTypes.h"
#include "Controllers/LaunchpadSurface.h"
#include <optional>

namespace gridtheory
{

using launchpad::NoteParam;

inline bool isPerNoteParam (NoteParam p)
{
    return p == NoteParam::Velocity || p == NoteParam::Gate || p == NoteParam::Chance || p == NoteParam::Slide;
}

inline bool isToggleParam (NoteParam p) { return p == NoteParam::Slide || p == NoteParam::Mute; }

// What a step has before anyone touches it.
inline float noteParamDefault (NoteParam p)
{
    switch (p)
    {
        case NoteParam::Velocity: return 0.8f;
        case NoteParam::Gate:     return 0.95f;
        case NoteParam::Chance:
        case NoteParam::Ratchet:
        case NoteParam::Cond:     return 1.0f;
        case NoteParam::Nudge:
        case NoteParam::Slide:
        case NoteParam::Mute:     return 0.0f;
    }
    return 0.0f;
}

// Writes one value. pitch >= 0 limits the per-note values to that pitch (a
// drum lane). toggle: slide and mute flip instead of taking `v`.
inline void applyNoteParam (GridStep& st, NoteParam p, int pitch, float v, bool toggle = false,
                            float nudgeLimit = 0.5f)
{
    auto forNotes = [&] (auto&& fn) { for (auto& n : st.notes) if (pitch < 0 || n.pitch == pitch) fn (n); };
    switch (p)
    {
        case NoteParam::Velocity: forNotes ([&] (Note& n) { n.velocity    = juce::jlimit (0.01f, 1.0f, v); }); break;
        case NoteParam::Gate:     forNotes ([&] (Note& n) { n.gate        = juce::jlimit (0.05f, 1.0f, v); }); break;
        case NoteParam::Chance:   forNotes ([&] (Note& n) { n.probability = juce::jlimit (0.0f, 1.0f, v); }); break;
        case NoteParam::Nudge:    st.timingNudge = juce::jlimit (-nudgeLimit, nudgeLimit, v); break;
        case NoteParam::Ratchet:
            setRepeats (st, pitch, (int) std::lround (v));     // a pitch means a drum: that drum alone
            break;
        case NoteParam::Cond:     st.trig = launchpad::condForLevel ((int) std::lround (v)); break;
        case NoteParam::Slide:
        {
            bool any = false;
            forNotes ([&] (Note& n) { any = any || n.slide; });
            const bool on = toggle ? ! any : v > 0.5f;
            forNotes ([&] (Note& n) { n.slide = on; });
            break;
        }
        case NoteParam::Mute:     st.muted = toggle ? ! st.muted : v > 0.5f; break;
    }
}

// The value a step shows; nothing when it has no note the value belongs to.
// Several notes: the first one's. COND reads as its level, 0 = one of the
// conditions only the menu offers.
inline std::optional<float> noteParamValue (const GridStep& st, NoteParam p, int pitch)
{
    const Note* n = nullptr;
    for (const auto& x : st.notes)
        if (pitch < 0 || x.pitch == pitch) { n = &x; break; }
    if ((isPerNoteParam (p) || (p == NoteParam::Ratchet && pitch >= 0)) && n == nullptr) return {};
    switch (p)
    {
        case NoteParam::Velocity: return n->velocity;
        case NoteParam::Gate:     return n->gate;
        case NoteParam::Chance:   return n->probability;
        case NoteParam::Slide:    return n->slide ? 1.0f : 0.0f;
        case NoteParam::Nudge:    return st.timingNudge;
        case NoteParam::Ratchet:  return (float) (n != nullptr && pitch >= 0 ? noteRepeats (Mode::Drum, st, *n) : mostRepeats (Mode::Drum, st));
        case NoteParam::Cond:     return (float) launchpad::levelForCond (st.trig);
        case NoteParam::Mute:     return st.muted ? 1.0f : 0.0f;
    }
    return {};
}

// Height in the strip (0 bottom .. 1 top) to value and back.
inline float noteParamFromHeight (NoteParam p, float h, float nudgeLimit = 0.5f)
{
    h = juce::jlimit (0.0f, 1.0f, h);
    auto level = [h] (int n) { return juce::jlimit (0, n - 1, (int) (h * (float) n)); };
    switch (p)
    {
        case NoteParam::Velocity: return juce::jmax (1.0f, std::round (h * 127.0f)) / 127.0f;
        case NoteParam::Gate:     return juce::jmax (0.05f, std::round (h * 100.0f) / 100.0f);
        case NoteParam::Chance:   return std::round (h * 100.0f) / 100.0f;
        case NoteParam::Nudge:
        {
            const float v = (h - 0.5f) * 2.0f;
            return std::abs (v) < 0.08f ? 0.0f : std::round (v * nudgeLimit * 100.0f) / 100.0f;   // catches at "on time"
        }
        case NoteParam::Ratchet:  return (float) launchpad::kRatchets[(size_t) level ((int) launchpad::kRatchets.size())];
        case NoteParam::Cond:     return (float) (level (7) + 1);
        case NoteParam::Slide:
        case NoteParam::Mute:     return h >= 0.5f ? 1.0f : 0.0f;
    }
    return 0.0f;
}

inline float noteParamHeight (NoteParam p, float v, float nudgeLimit = 0.5f)
{
    switch (p)
    {
        case NoteParam::Velocity:
        case NoteParam::Gate:
        case NoteParam::Chance:  return juce::jlimit (0.0f, 1.0f, v);
        case NoteParam::Nudge:   return juce::jlimit (0.0f, 1.0f, 0.5f + 0.5f * v / juce::jmax (0.01f, nudgeLimit));
        case NoteParam::Ratchet: return (float) launchpad::noteValueLevel (p, v) / (float) launchpad::kRatchets.size();
        case NoteParam::Cond:    return juce::jlimit (0.0f, 1.0f, v / 7.0f);
        case NoteParam::Slide:
        case NoteParam::Mute:    return v > 0.5f ? 1.0f : 0.0f;
    }
    return 0.0f;
}

} // namespace gridtheory
