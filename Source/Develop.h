// Develop.h
//
// What Act::motion does to the notes of a step as it plays: Drift, the Act's
// own density, and the rules that silence, move or double part of a pass.
// (Which step is heard is Motion.h.) Shared by the Sequencer and the MIDI
// export. Nothing here writes to the Act; Keep (keepMotion) does.

#pragma once

#include "ActVoices.h"

namespace gridtheory
{

// Where in the music a step is heard.
struct PassPlace { int pass = 0, slot = 0, slots = 1; };   // pass: Act::passBase included

inline PassPlace placeOf (const Act& act, const StepPos& p)
{ return { juce::jmax (0, p.pass + act.passBase), p.slot, p.slots }; }

// Rules and Drift happen in the Act's own time, so a drum lane at another rate
// is silenced together with the rest.
inline PassPlace placeAt (const Act& act, int raw, double actStepsPerStep)
{
    const int len = rhythmLength (act);
    return placeOf (act, stepPosAt (act, (int) std::floor (raw * actStepsPerStep + 1.0e-6), len));
}

inline bool developsNotes (const Act& act)
{
    if (driftOf (act) > 0.0f || act.motion.density != 0.0f || act.fillLive > 0.0f) return true;
    for (const auto& r : act.motion.rules) if (r.every > 0 && ! ruleMovesSteps (r.action)) return true;
    return false;
}

inline bool actDevelops (const Act& act)
{
    if (movesSteps (act) || developsNotes (act)) return true;
    for (const auto& l : act.drum.lanes) if (act.mode == Mode::Drum && l.turn != 0) return true;
    return false;
}

// ---------------------------------------------------------------------------
// Filling
// ---------------------------------------------------------------------------

// Whether an empty step gets a note at this density: more of them the higher
// it is, always the same ones.
inline bool fillsStep (const Act& act, int step, float density)
{
    const int g = gridSplitOf (act);
    if (density <= 0.0f || step % g != 0) return false;
    const int s = step / g;
    const float metric = s % 4 == 0 ? 0.55f : s % 2 == 0 ? 1.0f : 0.4f;     // the gaps between beats first
    const float w = 0.45f * metric + 0.55f * chanceUnit (chanceKey (0x46494c4cu, 0, s, 0, 0, 31));
    return w > 1.0f - density;
}

// The drum that keeps time: the one with the most hits, the higher on a tie.
inline int busiestDrum (const Act& act)
{
    std::array<int, 128> hits {};
    const int al = actLength (act);
    for (int s = 0; s < al; ++s)
        for (const auto& n : act.steps[(size_t) s].notes) ++hits[(size_t) juce::jlimit (0, 127, n.pitch)];
    int best = -1;
    for (int p = 0; p < 128; ++p) if (hits[(size_t) p] > 0 && (best < 0 || hits[(size_t) p] >= hits[(size_t) best])) best = p;
    return best;
}

// Is something still sounding there?
inline bool coveredByNote (const Act& act, int step)
{
    for (int s = step - 1; s >= 0; --s)
        for (const auto& n : act.steps[(size_t) s].notes)
            if (s + juce::jmax (1, n.lengthSteps) * (n.slide ? 1.0f : n.gate) > (float) step + 0.001f) return true;
    return false;
}

// How much is added: the Act's own setting and what plays on top.
inline float fillAmount (const Act& act)
{ return juce::jmin (1.0f, juce::jmax (0.0f, act.motion.density) + act.fillLive); }

inline bool fillNote (const Act& act, int step, const GridStep& here, Note& out)
{
    if (act.mode == Mode::Chord || here.muted || ! fillsStep (act, step, fillAmount (act))) return false;
    if (act.mode == Mode::Drum)
    {
        const int pitch = busiestDrum (act);
        if (pitch < 0) return false;
        for (const auto& n : here.notes) if (n.pitch == pitch) return false;
        const int lane = drumLaneIndexForPitch (act, pitch);
        if (lane >= 0 && step >= laneLength (act, act.drum.lanes[(size_t) lane])) return false;
        out = Note();
        out.pitch = pitch;
        out.velocity = 0.45f;
        out.gate = juce::jmin (1.0f, 0.25f * gridSplitOf (act));
        return true;
    }
    if (! here.notes.empty() || coveredByNote (act, step)) return false;
    // The note before it again, softer; from a chord, one note of it.
    const int al = actLength (act);
    for (int k = 1; k < al; ++k)
    {
        const auto& from = act.steps[(size_t) wrapInto (step - k, al)];
        if (! stepIsOnset (from)) continue;
        out = from.notes[(size_t) (step / gridSplitOf (act)) % from.notes.size()];
        out.velocity *= 0.6f;
        out.lengthSteps = gridSplitOf (act);
        out.gate = 0.5f;
        out.slide = false;
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// One step
// ---------------------------------------------------------------------------

// The step as it is heard at `at`: `src` itself when nothing changes it, else
// `scratch`. `semis` is added to whatever pitch is played. withRules false
// leaves the rules out (Keep).
inline const GridStep& developStep (const Act& act, const GridStep& src, int stepIdx, PassPlace at,
                                    GridStep& scratch, int& semis, bool withRules = true)
{
    semis = 0;
    if (! developsNotes (act)) return src;

    int hits = 1;
    bool silent = false;
    if (withRules)
        for (const auto& r : act.motion.rules)
        {
            if (! ruleActive (r, at.pass)) continue;
            int from, to;
            ruleRange (r, at.slots, from, to);
            if (at.slot < from) continue;
            switch (r.action)
            {
                case PassAction::Silence:    silent = true; break;
                case PassAction::DoubleHits: hits = 2;      break;
                case PassAction::OctaveUp:   semis += 12;   break;
                case PassAction::OctaveDown: semis -= 12;   break;
                case PassAction::FifthUp:    semis += 7;    break;
                case PassAction::Backwards: case PassAction::Stutter: case PassAction::Shuffle: break;
            }
        }
    if (act.mode == Mode::Drum) semis = 0;

    const float d = driftOf (act);
    if (d <= 0.0f && act.motion.density == 0.0f && act.fillLive <= 0.0f && ! silent && hits == 1) return src;

    scratch = src;
    if (silent) { scratch.notes.clear(); return scratch; }

    if (Note extra; fillAmount (act) > 0.0f && fillNote (act, stepIdx, src, extra)) scratch.notes.push_back (extra);
    if (act.motion.density < 0.0f)
        scratch.notes.erase (std::remove_if (scratch.notes.begin(), scratch.notes.end(), [&] (const Note& n)
                             { return ! densityKeeps (act, stepIdx, n.velocity, 1.0f + act.motion.density); }),
                             scratch.notes.end());

    if (d > 0.0f)
    {
        const auto seed = act.motion.driftSeed;
        const int base = chanceStep (act, stepIdx) * 256;
        int out = 0;
        for (size_t i = 0; i < scratch.notes.size(); ++i)
        {
            auto n = scratch.notes[i];
            // Drums by sound, so a hit keeps its own way when others come and go.
            const int key = base + (act.mode == Mode::Drum ? 64 + (n.pitch & 127) : (int) juce::jmin ((size_t) 63, i));
            if (driftNoise (seed, key, at.pass, 23) > 1.35f - 0.7f * d
                && densityWeight (act, stepIdx, n.velocity) < 0.55f) continue;
            n.velocity = juce::jlimit (0.05f, 1.0f, n.velocity * (1.0f + 0.5f * d * driftNoise (seed, key, at.pass, 22)));
            if (act.mode == Mode::Mono || act.mode == Mode::Poly)
            {
                const int pitch = shiftDegrees (n.pitch, act, (int) (3.6f * d * driftNoise (seed, key, at.pass, 24)));
                bool taken = false;
                for (int k = 0; k < out; ++k) taken = taken || scratch.notes[(size_t) k].pitch == pitch;
                if (pitch >= 0 && pitch <= 127 && ! taken) n.pitch = pitch;
            }
            scratch.notes[(size_t) out++] = n;
        }
        scratch.notes.resize ((size_t) out);
    }
    if (hits == 2)
    {
        const bool plain = mostRepeats (act.mode, scratch) <= 1;
        if (plain)
        {
            // A plain step becomes two repeats of it: a repeat's gate is a
            // share of the repeat, a note's a share of its columns.
            const int g = gridSplitOf (act);
            scratch.ratchetSpan = (juce::int8) (stepIdx % g == 0 ? g : 1);
            for (auto& n : scratch.notes)
                n.gate = juce::jmin (1.0f, n.gate * (float) juce::jmax (1, n.lengthSteps) / (float) scratch.ratchetSpan);
        }
        else
            for (auto& n : scratch.notes)       // a plain drum beside one that repeats
                if (noteRepeats (act.mode, scratch, n) <= 1)
                    n.gate = juce::jmin (1.0f, n.gate * (float) juce::jmax (1, n.lengthSteps) / (float) juce::jmax (1, (int) scratch.ratchetSpan));
        scratch.ratchetCount = juce::jlimit (1, 8, scratch.ratchetCount * 2);
        for (auto& n : scratch.notes)
            if (n.repeats > 0) n.repeats = (juce::int8) juce::jlimit (1, 8, n.repeats * 2);
    }
    return scratch;
}

// ---------------------------------------------------------------------------
// Keep
// ---------------------------------------------------------------------------

// The steps as pass `pass` hears them, in their own places in the grid: what
// turning, drifting and density make of them. Direction, path and rules are
// left out: they stay settings.
inline std::unique_ptr<std::array<GridStep, 64>> developedSteps (const Act& act, int pass)
{
    auto out = std::make_unique<std::array<GridStep, 64>> (act.steps);
    const int al = rhythmLength (act);
    const int g  = al % gridSplitOf (act) == 0 ? gridSplitOf (act) : 1;
    GridStep scratch;
    int semis = 0;
    for (int s = 0; s < al; ++s)
    {
        const int from = g * turnedStep (act, s / g, al / g, pass) + s % g;
        auto step = developStep (act, act.steps[(size_t) from], from, { pass, 0, 1 }, scratch, semis, false);
        if (act.mode == Mode::Drum)
        {
            // Lanes with their own loop or their own turn move by themselves.
            auto ownWay = [&] (int pitch)
            {
                const int li = drumLaneIndexForPitch (act, pitch);
                return li >= 0 && (act.drum.lanes[(size_t) li].turn != 0 || laneLength (act, act.drum.lanes[(size_t) li]) != al);
            };
            step.notes.erase (std::remove_if (step.notes.begin(), step.notes.end(),
                                              [&] (const Note& n) { return ownWay (n.pitch); }), step.notes.end());
            for (int li = 0; li < juce::jmin (kMaxDrumLanes, (int) act.drum.lanes.size()); ++li)
            {
                const auto& lane = act.drum.lanes[(size_t) li];
                const int len = laneLength (act, lane);
                if (! ownWay (lane.midiNote) || drumLaneIndexForPitch (act, lane.midiNote) != li) continue;
                const int lfrom = s >= len ? s : turnedLaneStep (act, lane, len == al ? from : s, len, pass);
                const auto& heard = s >= len ? act.steps[(size_t) s]
                                             : developStep (act, act.steps[(size_t) lfrom], lfrom, { pass, 0, 1 }, scratch, semis, false);
                for (const auto& n : heard.notes) if (n.pitch == lane.midiNote) step.notes.push_back (n);
            }
        }
        // How long a step lasts belongs to its place, not to its notes.
        auto times = [] (const PLock& p) { return p.paramID == plock_id::ticks || p.paramID == plock_id::skip; };
        step.pLocks.erase (std::remove_if (step.pLocks.begin(), step.pLocks.end(), times), step.pLocks.end());
        for (const auto& p : act.steps[(size_t) s].pLocks) if (times (p)) step.pLocks.push_back (p);
        (*out)[(size_t) s] = std::move (step);
    }
    return out;
}

// After Keep the pattern IS what was heard, so what made it goes back to zero.
inline void settleMotion (Act& act)
{
    act.motion.drift = act.motion.density = 0.0f;
    act.motion.turn = 0;
    ++act.motion.driftSeed;
    for (auto& l : act.drum.lanes) l.turn = 0;
}

// ---------------------------------------------------------------------------
// Counting passes
// ---------------------------------------------------------------------------

// How many passes have begun after `raw` steps of a section.
inline int passesBegun (const Act& act, int raw)
{ return raw <= 0 ? 0 : rhythmPosAt (act, raw - 1).pass + 1; }

inline int passesBegun (const Act& act, double anchorPpq, double atPpq)
{
    const double stepPpq = 4.0 / juce::jmax (1, act.seqRateDivision);
    return passesBegun (act, (int) std::ceil (juce::jlimit (0.0, 1.0e8, (atPpq - anchorPpq) / stepPpq) - 1.0e-6));
}

// Runtime fields live in the Act but are not part of it.
inline void clearRuntime (Project& p)
{
    for (auto& a : p.acts) { a.passBase = a.holdFrom = a.holdLen = 0; a.driftLive = a.fillLive = 0.0f; a.reverseLive = false; for (auto& l : a.drum.lanes) l.muteQueued = false; }
}

inline void keepRuntime (Act& to, const Act& from)
{
    to.passBase = from.passBase; to.driftLive = from.driftLive;
    to.holdFrom = from.holdFrom; to.holdLen = from.holdLen;
    to.reverseLive = from.reverseLive; to.fillLive = from.fillLive;
    for (size_t i = 0; i < to.drum.lanes.size(); ++i)
        to.drum.lanes[i].muteQueued = i < from.drum.lanes.size() && from.drum.lanes[i].muteQueued;
}

} // namespace gridtheory
