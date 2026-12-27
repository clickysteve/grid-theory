// StepExplain.h
//
// A step in plain English: when it plays, how it sounds, and why it stays
// silent when it does. Shown when the mouse rests on a note. Pure, so the
// wording is tested without a screen (Tests/LaunchpadTests.cpp).
//
// It describes the step as saved. LFOs and Logic automation move it further
// while it plays and are not mentioned.

#pragma once

#include "ActVoices.h"
#include "ChanceHash.h"
#include "SeqHelpers.h"
#include "StepFx.h"

namespace gridtheory
{

namespace explain
{
    inline juce::String percent (float v) { return juce::String (juce::roundToInt (v)) + "%"; }

    inline juce::String ordinal (int n)   { return juce::String (n) + (n == 2 ? "nd" : n == 3 ? "rd" : "th"); }

    inline juce::String amountOf (int n, const char* unit)
    { return juce::String (std::abs (n)) + " " + unit + (std::abs (n) == 1 ? "" : "s"); }

    inline juce::String times (int n)     { return n == 2 ? juce::String ("twice") : juce::String (n) + " times"; }

    inline juce::String pitchName (int pitch)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        pitch = juce::jlimit (0, 127, pitch);
        return juce::String (names[pitch % 12]) + juce::String (pitch / 12 - 1);
    }

    // "1", "1 and 3", "1, 2 and 4"
    inline juce::String passes (const TrigCondition& tc, int len)
    {
        juce::StringArray a;
        for (int i = 0; i < len; ++i)
            if ((tc.ratioN >> i) & 1) a.add (juce::String (i + 1));
        if (a.size() < 2) return a.joinIntoString ({});
        const auto last = a[a.size() - 1];
        a.remove (a.size() - 1);
        return a.joinIntoString (", ") + " and " + last;
    }

    // The condition alone, without the note's own chance. Empty = every time.
    inline juce::String when (const TrigCondition& tc, const Act* act = nullptr)
    {
        switch (tc.type)
        {
            case TrigConditionType::None: return {};
            case TrigConditionType::Ratio:
                if (tc.ratioM <= 0 || tc.ratioN <= 0) return "never";
                if (tc.ratioN >= tc.ratioM) return {};
                return (tc.ratioN == 1 ? juce::String ("on the first pass")
                                       : "on the first " + juce::String (tc.ratioN) + " passes")
                     + " of every " + juce::String (tc.ratioM);
            case TrigConditionType::Recurrence:
            {
                const int len = juce::jlimit (1, kRecurrenceMaxLength, tc.ratioM);
                int n = 0;
                for (int i = 0; i < len; ++i) n += (tc.ratioN >> i) & 1;
                if (n == 0) return "never";
                if (n == len) return {};
                return (n == 1 ? "on pass " : "on passes ") + passes (tc, len) + " of every " + juce::String (len);
            }
            case TrigConditionType::Percent:
                return tc.percent >= 99.5f ? juce::String() : tc.percent < 0.5f ? juce::String ("never")
                                                            : percent (tc.percent) + " of the time";
            case TrigConditionType::Prev:     return "only if it played last time";
            case TrigConditionType::NotPrev:  return "only if it didn't play last time";
            case TrigConditionType::Once:     return "once, then not again until you restart";
            case TrigConditionType::Fill:     return "only while Fill is on";
            case TrigConditionType::NotFill:  return "only while Fill is off";
            case TrigConditionType::First:    return "only the first time round";
            case TrigConditionType::NotFirst: return "every time except the first";
            case TrigConditionType::Played:
            case TrigConditionType::NotPlayed:
            {
                auto who = tc.ratioN < 0 ? juce::String ("any note") : pitchName (tc.ratioN);
                if (act != nullptr && act->mode == Mode::Drum)
                    for (const auto& l : act->drum.lanes) if (l.midiNote == tc.ratioN) { who = l.name; break; }
                const auto where = tc.ratioM <= 1 ? juce::String (" on the step before") : " in the last " + juce::String (tc.ratioM) + " steps";
                return tc.type == TrigConditionType::Played ? "only if " + who + " played" + where
                     : tc.ratioN < 0                        ? "only if nothing played" + where
                                                            : "only if " + who + " didn't play" + where;
            }
        }
        return {};
    }

    // Why nothing here can sound. Empty = it can.
    inline juce::String silentBecause (const Act& act, const GridStep& st, int step, const Note* n)
    {
        if (st.muted) return "the step is muted";
        if (act.mode == Mode::Drum && n != nullptr)
        {
            bool solo = false;
            const DrumLane* lane = nullptr;
            for (const auto& l : act.drum.lanes)
            {
                solo = solo || l.soloed;
                if (lane == nullptr && l.midiNote == n->pitch) lane = &l;
            }
            if (lane != nullptr)
            {
                if (lane->muted)            return "this drum is muted";
                if (solo && ! lane->soloed) return "another drum is soloed";
                if (step >= laneLength (act, *lane))
                    return "this drum starts again after step " + juce::String (laneLength (act, *lane));
            }
        }
        if (step >= rhythmLength (act)) return "the rhythm starts again after step " + juce::String (rhythmLength (act));
        if (stepTimes (act, actLength (act)).every[(size_t) juce::jlimit (0, 63, step)] == 1) return "the step is skipped";
        if (readStepFx (st).hasElse) return {};
        if (const float locked = resolvePLocks (st.pLocks).chance; locked >= 0.0f ? locked < 0.005f : n != nullptr && n->probability < 0.005f) return "its chance is 0%";
        if (when (st.trig) == "never")  return "its condition never comes true";
        return {};
    }
}

// noteIdx < 0 describes the step without a note. followsChords: the Act has a
// chord track to follow. Sentences, one per line.
inline juce::String describeStep (const Act& act, int step, int noteIdx, bool followsChords = false)
{
    using namespace explain;
    if (step < 0 || step >= (int) act.steps.size()) return {};
    const auto& st = act.steps[(size_t) step];
    const Note* n  = noteIdx >= 0 && noteIdx < (int) st.notes.size() ? &st.notes[(size_t) noteIdx] : nullptr;
    const bool pitched = act.mode == Mode::Mono || act.mode == Mode::Poly;
    const auto pl = resolvePLocks (st.pLocks);
    const auto fx  = readStepFx (st);
    const auto tms = stepTimes (act, actLength (act));
    const int every = tms.every[(size_t) juce::jmin (63, step)], ticks = juce::jmax (1, (int) tms.ticks[(size_t) juce::jmin (63, step)]);
    juce::StringArray out;

    // --- What it is ---
    juce::String name;
    if (n != nullptr)
    {
        if (act.mode == Mode::Drum)
        {
            name = "Note " + juce::String (n->pitch);
            for (const auto& l : act.drum.lanes) if (l.midiNote == n->pitch) { name = l.name; break; }
        }
        else if (act.mode == Mode::Chord) name = "Chord";
        else                              name = pitchName (n->pitch);
        name << ", step " << (step + 1);
    }
    else name = "Step " + juce::String (step + 1);
    out.add (name);

    // --- When ---
    if (const auto why = silentBecause (act, st, step, n); why.isNotEmpty())
    {
        out.add ("Never plays: " + why + ".");
        return out.joinIntoString ("\n");
    }
    {
        const auto cond   = when (st.trig, &act);
        const float odds  = pl.chance >= 0.0f ? pl.chance : n != nullptr ? n->probability : 1.0f;
        const bool chance = odds < 0.995f;
        juce::String s = "Plays ";
        if (chance && cond.isEmpty()) s << percent (odds * 100.0f) << " of the time";
        else if (chance)              s << cond << ", and then " << percent (odds * 100.0f) << " of the time";
        else                          s << (cond.isEmpty() ? juce::String ("every time") : cond);
        out.add (s + ".");
        if (fx.hasElse && (chance || cond.isNotEmpty()))
        {
            juce::String e;
            if (fx.elsePitch >= 0 && act.mode == Mode::Drum)
            {
                e = "plays note " + juce::String (fx.elsePitch);
                for (const auto& l : act.drum.lanes) if (l.midiNote == fx.elsePitch) { e = "plays " + l.name; break; }
            }
            else if (fx.elseDeg != 0 && act.mode != Mode::Drum)
                e = "plays " + amountOf (fx.elseDeg, "scale step") + (fx.elseDeg > 0 ? " higher" : " lower");
            if (fx.elseVel < 0.99f) e << (e.isEmpty() ? "plays softer" : ", softer");
            out.add ("Otherwise it " + (e.isEmpty() ? juce::String ("plays just the same") : e) + ".");
        }
        if (every > 1) out.add ("Every " + ordinal (every) + " pass this step is left out.");
        if (ticks > 1) out.add ("The step is " + juce::String (ticks) + " steps long, so the rest of the loop waits.");
        if (chanceLocked (act) && (chance || st.trig.type == TrigConditionType::Percent))
            out.add (act.chanceLoop == 1 ? juce::String ("The roll is locked, so every pass is the same.")
                                         : "The rolls are locked and repeat every " + juce::String (act.chanceLoop) + " passes.");
    }

    // --- How ---
    if (n != nullptr)
    {
        const bool velLoop = pitched && act.loops.velLen > 0, pitchLoop = pitched && act.loops.pitchLen > 0;
        juce::String s;
        if (! velLoop || pl.overrideVelocity)
            s << "Velocity " << juce::jlimit (1, 127, juce::roundToInt ((pl.overrideVelocity ? pl.velocity : n->velocity) * 127.0f));
        if (pitched && ! (act.mode == Mode::Mono && n->slide))
        {
            const float len = (float) juce::jmax (1, n->lengthSteps)
                            * juce::jlimit (0.05f, 1.0f, pl.overrideGate ? pl.gate : n->gate);
            const float r = std::round (len * 10.0f) / 10.0f;
            const auto txt = std::abs (r - std::round (r)) < 0.01f ? juce::String (juce::roundToInt (r)) : juce::String (r, 1);
            if (r < 0.1f) s << (s.isEmpty() ? "Very short" : ", very short");
            else          s << (s.isEmpty() ? "Lasts " : ", lasts ") << txt << (txt == "1" ? " step" : " steps");
        }
        if (s.isNotEmpty()) out.add (s + ".");
        if (act.mode == Mode::Mono && n->slide) out.add ("Slides into the next note.");
        if (act.mode == Mode::Arp) out.add ("The arpeggiator chooses which note you hear.");
        if (velLoop || pitchLoop)
            out.add (juce::String (velLoop && pitchLoop ? "The pitch and velocity come" : pitchLoop ? "The pitch comes" : "The velocity comes")
                     + " from a loop of " + (velLoop && pitchLoop ? "their" : "its") + " own, so what you hear changes.");
    }

    // --- Repeats ---
    if (const int r = pl.overrideRatchet ? pl.ratchet : n != nullptr ? noteRepeats (act.mode, st, *n) : mostRepeats (act.mode, st); r > 1)
    {
        juce::String s = "Hits " + times (r);
        if (st.ratchetCurve != 0) s << (st.ratchetCurve > 0 ? ", speeding up" : ", slowing down");
        if (st.ratchetFade  != 0) s << (st.ratchetFade  > 0 ? ", getting louder" : ", dying away");
        if (act.mode != Mode::Drum && act.mode != Mode::Chord && st.ratchetPitch != 0)
            s << (st.ratchetPitch > 0 ? ", climbing" : ", falling");
        out.add (s + ".");
    }

    // --- Everything else it does ---
    if (pitched || act.mode == Mode::Drum)
    {
        if (fx.orn != Ornament::None && (act.mode != Mode::Drum || n == nullptr || fx.ornPitch < 0 || fx.ornPitch == n->pitch))
        {
            static const char* names[] = { "", "A soft hit comes just before it.", "Two soft hits come just before it.",
                                           "Three notes climb into it.", "Trills with the note above.",
                                           "Turns around the notes above and below.", "Echoes three times, fading.", "" };
            out.add (fx.orn == Ornament::Bounce ? "Bounces like a dropped ball for " + juce::String (bounceSteps (fx.ornSize)) + " steps."
                                                : juce::String (names[(int) fx.orn]));
        }
        if (act.mode == Mode::Poly && st.notes.size() > 1 && pl.overrideStrum && std::abs (pl.strum) >= 0.005f)
            out.add (pl.strum > 0 ? "Strummed from the bottom up." : "Strummed from the top down.");
        if (fx.accumulates())
        {
            juce::String s;
            if (fx.accDeg != 0 && pitched) s << amountOf (fx.accDeg, "scale step") << (fx.accDeg > 0 ? " up" : " down");
            if (fx.accVel != 0.0f) s << (s.isEmpty() ? "" : " and ") << percent (std::abs (fx.accVel) * 100.0f) << (fx.accVel > 0 ? " louder" : " softer");
            if (s.isNotEmpty())
                out.add ("Each time it plays: " + s + ". After " + (fx.accLimit == 1 ? juce::String ("one") : juce::String (fx.accLimit)) + " it "
                         + (fx.accMode == AccMode::Wrap ? "starts again." : fx.accMode == AccMode::Bounce ? "comes back." : "stays there."));
        }
        if (fx.shape != NoteShape::None)
        {
            static const char* names[] = { "", "swells", "rises", "falls", "scoops up", "wobbles" };
            const auto what = fx.shapeDest == kShapeBend ? juce::String ("The pitch bend") : fx.shapeDest == kShapePressure ? juce::String ("The aftertouch")
                                                         : "CC " + juce::String (fx.shapeDest - kShapeCc);
            out.add (what + " " + names[(int) fx.shape] + " while it sounds.");
        }
        if (pitched)
            for (const auto& l : st.pLocks)
                if (l.paramID == plock_id::move)
                    switch (juce::jlimit (0, 4, juce::roundToInt (l.value)))
                    {
                        case 1: out.add ("Repeats the note before it, and the notes after shift along."); break;
                        case 2: out.add ("Goes back one note, and the notes after follow on."); break;
                        case 3: out.add ("Skips two notes ahead."); break;
                        case 4: out.add ("Goes back to the first note."); break;
                        default: break;
                    }
    }
    if (pl.channel > 0)     out.add ("Goes out on MIDI channel " + juce::String (pl.channel) + ".");
    if (pl.program >= 0)    out.add ("Switches to program " + juce::String (pl.program + 1) + " first.");

    // --- Timing: the nudge, and the swing this step gets ---
    {
        const int late = juce::roundToInt (stepNudge (act, step) * 100.0);
        if (late != 0)
            out.add ("Plays " + juce::String (std::abs (late)) + "% of a step " + (late > 0 ? "late." : "early."));
        float swing = act.microTiming;
        if (act.mode == Mode::Drum && n != nullptr)
            for (const auto& l : act.drum.lanes) if (l.midiNote == n->pitch) { swing = laneSwing (act, l); break; }
        if (const int sw = juce::roundToInt (actSwingPpq (act, step, 1.0, swing) * 100.0); sw > 0)
            out.add ("Swing holds it back " + juce::String (sw) + "% of a step.");
    }

    // --- Where the pitch goes ---
    if (n != nullptr)
    {
        const int semis = pl.transposeSemis + 12 * act.octaveTranspose;
        if (semis != 0)
        {
            const int a = std::abs (semis);
            const auto amount = a % 12 == 0 ? (a == 12 ? juce::String ("an octave") : juce::String (a / 12) + " octaves")
                                            : juce::String (a) + (a == 1 ? " semitone" : " semitones");
            out.add ("Sounds " + amount + (semis > 0 ? " higher." : " lower."));
        }
        if (act.mode != Mode::Drum && act.mode != Mode::Chord && pl.transposeDegrees != 0)
        {
            const int a = std::abs (pl.transposeDegrees);
            out.add ("Moved " + juce::String (a) + (a == 1 ? " step " : " steps ")
                     + (pl.transposeDegrees > 0 ? "up" : "down") + " the scale.");
        }
        if (followsChords && act.mode != Mode::Drum) out.add ("Follows the chord track.");
    }
    return out.joinIntoString ("\n");
}

} // namespace gridtheory
