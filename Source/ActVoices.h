// ActVoices.h
//
// How one step of a Mono / Poly Act is turned into notes when the Act uses
// more than a single playhead over a single loop:
//
//   Separate loops  the rhythm, the pitches and the velocities each loop over
//                   their own length (Act::loops)
//   Canon voices    extra playheads on the same notes (Act::canon)
//   Ratchet shape   repeats that speed up, fade or climb (GridStep)
//
// Everything here is a pure function of the Act and a raw step counter, and
// allocation-free once the scratch step has its capacity: the Sequencer calls
// it on the audio thread and the MIDI exporter calls the same code, so a
// dragged .mid plays what you heard.

#pragma once

#include "GridTheoryTypes.h"
#include "ScaleUtil.h"
#include "SeqHelpers.h"
#include "StepFx.h"
#include <cmath>

namespace gridtheory
{

inline bool actHasVoices (const Act& act) { return act.mode == Mode::Mono || act.mode == Mode::Poly; }

// ---------------------------------------------------------------------------
// Scale-step transposition
// ---------------------------------------------------------------------------

// Moves a pitch by whole steps of the Act's scale. A pitch off the scale keeps
// its distance from the row it is drawn on.
inline int shiftDegrees (int pitch, const Act& act, int degrees)
{
    if (degrees == 0) return pitch;
    const int row = rowForPitch (act.scale, act.key, pitch, 0);
    const int off = pitch - rawSemitoneForRow (act.scale, act.key, row, 0);
    return rawSemitoneForRow (act.scale, act.key, row + degrees, 0) + off;
}

// ---------------------------------------------------------------------------
// Ratchet shape
// ---------------------------------------------------------------------------

struct RatchetHit
{
    double start = 0.0;     // in steps from the note (0..1, more on a split step)
    double length = 1.0;    // steps until the next hit
    float  velScale = 1.0f;
    int    degrees = 0;
};

// How many grid steps a step's repeats fill. `locked`: the count comes from a
// p-lock (which can sit on a Block or Song cell), not from the step.
inline int ratchetSpanOf (const Act& act, const GridStep& step, int stepIdx, bool locked)
{
    const int g = gridSplitOf (act);
    if (locked) return stepIdx % g == 0 ? g : 1;
    return juce::jlimit (1, 8, (int) step.ratchetSpan);
}

inline RatchetHit ratchetShapeAt (const GridStep& step, int r, int total, int span = 1)
{
    RatchetHit h;
    total = juce::jmax (1, total);
    if (total == 1) return h;
    const double c = juce::jlimit (-100, 100, (int) step.ratchetCurve) / 100.0;
    // x^p with p < 1 crowds the later hits together (speeding up).
    const double p = std::pow (2.0, -1.2 * c);
    auto at = [&] (int i) { const double x = (double) i / total; return c == 0.0 ? x : std::pow (x, p); };
    h.start  = at (r) * span;
    h.length = at (r + 1) * span - h.start;

    const float f = (float) juce::jlimit (-100, 100, (int) step.ratchetFade) / 100.0f;
    const float x = (float) r / (float) (total - 1);
    h.velScale = 1.0f - 0.85f * (f < 0.0f ? -f * x : f * (1.0f - x));
    h.degrees  = r * juce::jlimit (-7, 7, (int) step.ratchetPitch);
    return h;
}

// ---------------------------------------------------------------------------
// Separate loops
// ---------------------------------------------------------------------------

// Does any step say how to move through the pitches (plock_id::move)?
inline bool hasPitchMoves (const Act& act)
{
    if (! actHasVoices (act)) return false;
    const int al = actLength (act);
    for (int i = 0; i < al; ++i)
        for (const auto& pl : act.steps[(size_t) i].pLocks)
            if (pl.paramID == plock_id::move && pl.value > 0.5f) return true;
    return false;
}

inline bool loopsActive (const Act& act)
{
    return actHasVoices (act)
        && (act.loops.rhythmLen > 0 || act.loops.pitchLen > 0 || act.loops.velLen > 0 || hasPitchMoves (act));
}

// Raw counts after which the Act's playhead starts over.
inline int transportPeriod (const Act& act, int length)
{
    return stepTimes (act, length).total;
}

// The step a playhead is on. `reverse` runs the same transport backwards.
inline StepPos rhythmPosAt (const Act& act, int raw, bool reverse = false)
{
    const int len = rhythmLength (act);
    return stepPosAt (act, raw, len, stepTimes (act, len), reverse);
}

inline int rhythmStepAt (const Act& act, int raw, bool reverse = false)
{ return rhythmPosAt (act, raw, reverse).step; }

// Grid steps covered by a note that starts at `raw` and is `lengthSteps`
// columns wide: more when some of them are long.
inline int columnsToTicks (const Act& act, int raw, int lengthSteps, bool reverse = false)
{
    lengthSteps = juce::jmax (1, lengthSteps);
    const int len = rhythmLength (act);
    const auto t = stepTimes (act, len);
    if (! t.any || lengthSteps == 1) return lengthSteps == 1 && t.any ? stepPosAt (act, raw, len, t, reverse).ticks : lengthSteps;
    int sum = 0;
    for (int i = 0; i < juce::jmin (64, lengthSteps); ++i)
    {
        const auto p = stepPosAt (act, raw + sum, len, t, reverse);
        sum += p.ticks - p.offset;
    }
    return sum;
}

// How long the step itself lasts, for whoever is playing it.
inline int ticksOfStep (const Act& act, int stepIdx, const DrumLane* lane = nullptr)
{
    if (lane != nullptr && laneLength (act, *lane) != actLength (act)) return 1;
    for (const auto& pl : act.steps[(size_t) juce::jlimit (0, 63, stepIdx)].pLocks)
        if (pl.paramID == plock_id::ticks) return juce::jlimit (1, 8, (int) std::lround (juce::jlimit (0.0f, 8.0f, pl.value)));
    return 1;
}

inline bool stepIsOnset (const GridStep& s) { return ! s.muted && ! s.notes.empty(); }

// Notes on the Act that can feed the pitch / velocity loops.
inline int onsetCount (const Act& act, int length)
{
    int n = 0;
    for (int i = 0; i < length; ++i) if (stepIsOnset (act.steps[(size_t) i])) ++n;
    return n;
}

// How often the transport visits a step in one pass.
inline int visitsPerPass (const Act& act, int length, int step)
{
    if (timingMode (act) != TransportMode::PingPong) return 1;
    const int g = length % gridSplitOf (act) == 0 ? gridSplitOf (act) : 1;
    return step / g > 0 && step / g < length / g - 1 ? 2 : 1;
}

// What a pitch does at an onset (PitchMove); kMoveRestart = back to the start.
constexpr int kMoveRestart = 1000;
inline int pitchMoveOf (const GridStep& s)
{
    for (const auto& pl : s.pLocks)
        if (pl.paramID == plock_id::move)
            switch ((PitchMove) juce::jlimit (0, 4, (int) std::lround (juce::jlimit (0.0f, 4.0f, pl.value))))
            {
                case PitchMove::Next:    return 1;
                case PitchMove::Repeat:  return 0;
                case PitchMove::Back:    return -1;
                case PitchMove::SkipTwo: return 3;
                case PitchMove::Restart: return kMoveRestart;
            }
    return 1;
}

// Onsets in one full turn of the rhythm (StepTimes::total grid steps), and how
// far the pitches move in it. Order does not matter, so nothing is walked.
struct RhythmTurn { int onsets = 0; int moves = 0; bool restarts = false; };
inline RhythmTurn rhythmTurn (const Act& act, int len, const StepTimes& t)
{
    RhythmTurn r;
    for (int s = 0; s < len; ++s)
    {
        const auto& st = act.steps[(size_t) s];
        if (! stepIsOnset (st)) continue;
        int times = 0;
        for (int p = 0; p < t.cycle; ++p) if (! skippedOnPass (t, s, p)) ++times;
        times *= visitsPerPass (act, len, s);
        if (times == 0) continue;
        r.onsets += times;
        const int m = pitchMoveOf (st);
        if (m == kMoveRestart) r.restarts = true;
        else                   r.moves += m * times;
    }
    return r;
}

// How many onsets the rhythm has played before `raw`. Passes that are over
// count as written, whatever a rule or a path did in them (Motion.h): the
// pitch loop carries on after a stutter as if it had not happened.
inline int onsetsBefore (const Act& act, int raw, bool reverse = false)
{
    if (raw <= 0) return 0;
    const int len = rhythmLength (act);
    const auto t  = stepTimes (act, len);
    const int turns = raw / t.total;
    int n = turns * rhythmTurn (act, len, t).onsets;
    int left = raw - turns * t.total;
    for (int p = 0; p < t.cycle && left > 0; ++p)
    {
        if (left >= t.passLen[(size_t) p])
        {
            left -= t.passLen[(size_t) p];
            for (int s = 0; s < len; ++s)
                if (stepIsOnset (act.steps[(size_t) s]) && ! skippedOnPass (t, s, p)) n += visitsPerPass (act, len, s);
            continue;
        }
        walkPass (act, len, t, turns * t.cycle + p, reverse, [&] (int s, int ticks)
        {
            if (left <= 0) return false;
            if (stepIsOnset (act.steps[(size_t) s])) ++n;
            left -= ticks;
            return true;
        });
        break;
    }
    return n;
}

// Where the pitches are when steps choose how to move through them: the
// position reached by every onset up to and including `raw`. The very first
// note is always position 0.
inline int pitchOrdinalAt (const Act& act, int raw, bool reverse = false)
{
    raw = juce::jmax (0, raw);
    const int len = rhythmLength (act);
    const auto t  = stepTimes (act, len);
    const auto turn = rhythmTurn (act, len, t);
    if (turn.onsets == 0) return 0;
    const int turns = raw / t.total;

    // Without restarts the whole turns are a multiplication, less the move of
    // the very first note. With them only what follows the last one counts,
    // which is at most a turn back.
    int x = 0;
    bool first = true;
    int fromPass = turns * t.cycle;
    if (turns > 0 && turn.restarts)
        fromPass -= t.cycle;
    else if (turns > 0)
    {
        int firstMove = 0; bool found = false;
        for (int p = 0; p < t.cycle && ! found; ++p)
            walkPass (act, len, t, p, reverse, [&] (int s, int)
            {
                if (! stepIsOnset (act.steps[(size_t) s])) return true;
                firstMove = pitchMoveOf (act.steps[(size_t) s]);
                found = true;
                return false;
            });
        x = turns * turn.moves - firstMove;
        first = false;
    }

    int left = raw - floorDiv (fromPass, t.cycle) * t.total;
    for (int p = fromPass; left >= 0; ++p)
        walkPass (act, len, t, p, reverse, [&] (int s, int ticks)
        {
            if (left < 0) return false;
            if (stepIsOnset (act.steps[(size_t) s]))
            {
                const int m = pitchMoveOf (act.steps[(size_t) s]);
                x = first || m == kMoveRestart ? 0 : x + m;
                first = false;
            }
            left -= ticks;
            return true;
        });
    return x;
}

// The step whose pitches (or velocities) a loop of `loopLen` is on.
//   per note: the k-th onset of the Act, counting the first loopLen of them
//   per step: step raw % loopLen, or the last onset before it if it is empty
// Returns -1 when the Act has no notes.
inline int loopSourceStep (const Act& act, int loopLen, int raw, int onsetOrdinal, bool perStep)
{
    const int al = actLength (act);
    if (perStep)
    {
        const int len = juce::jlimit (1, al, loopLen);
        const int at  = ((raw % len) + len) % len;
        for (int k = 0; k < len; ++k)
        {
            const int s = ((at - k) % len + len) % len;
            if (stepIsOnset (act.steps[(size_t) s])) return s;
        }
        return -1;
    }
    const int total = onsetCount (act, al);
    if (total == 0) return -1;
    const int len = juce::jlimit (1, total, loopLen);
    int want = ((onsetOrdinal % len) + len) % len;
    for (int s = 0; s < al; ++s)
        if (stepIsOnset (act.steps[(size_t) s]) && want-- == 0) return s;
    return -1;
}

struct LoopPositions { int rhythm = -1, pitch = -1, velocity = -1; };

// Where each loop is at `raw`, whether or not the rhythm plays there.
inline LoopPositions loopPositionsAt (const Act& act, int raw, bool reverse = false)
{
    LoopPositions p;
    p.rhythm = rhythmStepAt (act, raw, reverse);
    if (! loopsActive (act)) return p;
    const bool perStep = act.loops.perStep;
    // Steps that choose how to move need notes to move through: the pitch
    // loop's, or every note of the Act when there is no loop.
    const bool moves = hasPitchMoves (act) && ! (perStep && act.loops.pitchLen > 0);
    const int k = perStep || (act.loops.velLen <= 0 && (moves || act.loops.pitchLen <= 0)) ? 0 : onsetsBefore (act, raw, reverse);
    if (moves)                       p.pitch = loopSourceStep (act, act.loops.pitchLen > 0 ? act.loops.pitchLen : 64, raw,
                                                               pitchOrdinalAt (act, raw, reverse), false);
    else if (act.loops.pitchLen > 0) p.pitch = loopSourceStep (act, act.loops.pitchLen, raw, k, perStep);
    if (act.loops.velLen > 0)        p.velocity = loopSourceStep (act, act.loops.velLen, raw, k, perStep);
    return p;
}

// The step to fire at `raw`: the rhythm's own step, or `scratch` holding that
// step with its pitches and velocities swapped for the loops' ones.
inline const GridStep& assembleStep (const Act& act, int raw, GridStep& scratch, bool reverse = false)
{
    const auto pos = loopPositionsAt (act, raw, reverse);
    const auto& src = act.steps[(size_t) juce::jlimit (0, 63, pos.rhythm)];
    if ((pos.pitch < 0 && pos.velocity < 0) || ! stepIsOnset (src)) return src;

    scratch = src;
    if (pos.pitch >= 0)
    {
        // Pitches (and per-note chance) from the pitch loop; length, gate and
        // slide stay with the rhythm.
        const Note feel = src.notes.front();
        const auto& from = act.steps[(size_t) pos.pitch].notes;
        scratch.notes = from;
        for (auto& n : scratch.notes)
        {
            n.velocity    = feel.velocity;
            n.gate        = feel.gate;
            n.slide       = feel.slide;
            n.lengthSteps = feel.lengthSteps;
        }
    }
    if (pos.velocity >= 0)
    {
        float v = 0.0f;
        for (const auto& n : act.steps[(size_t) pos.velocity].notes) v = juce::jmax (v, n.velocity);
        for (auto& n : scratch.notes) n.velocity = v;
    }
    return scratch;
}

// Act steps until the loops line up again (saturates at `cap`).
inline int loopsCycleSteps (const Act& act, int cap)
{
    const int al = actLength (act);
    if (! loopsActive (act))
    {
        const auto t = stepTimes (act, al);
        return t.any ? t.total : al;
    }
    auto lcm = [cap] (juce::int64 a, juce::int64 b)
    { return (int) juce::jmin ((juce::int64) cap + 1, a / std::gcd (a, b) * b); };
    const int period = transportPeriod (act, rhythmLength (act));
    int cycle = period;
    const int total = onsetCount (act, al);
    const int perPeriod = onsetsBefore (act, period);
    const bool moves = hasPitchMoves (act) && ! (act.loops.perStep && act.loops.pitchLen > 0);
    if (moves && total > 0)
    {
        const auto turn = rhythmTurn (act, rhythmLength (act), stepTimes (act, rhythmLength (act)));
        const int len = juce::jlimit (1, total, act.loops.pitchLen > 0 ? act.loops.pitchLen : total);
        if (! turn.restarts) cycle = lcm (cycle, (juce::int64) period * (len / std::gcd (len, turn.moves)));
    }
    for (int want : { moves ? 0 : act.loops.pitchLen, act.loops.velLen })
    {
        if (want <= 0 || total == 0 || perPeriod == 0 || cycle > cap) continue;
        if (act.loops.perStep) cycle = lcm (cycle, juce::jlimit (1, al, want));
        else
        {
            const int len = juce::jlimit (1, total, want);
            cycle = lcm (cycle, (juce::int64) period * (len / std::gcd (len, perPeriod)));
        }
    }
    return cycle;
}

// ---------------------------------------------------------------------------
// Canon voices
// ---------------------------------------------------------------------------

inline bool canonActive (const Act& act)
{
    if (! actHasVoices (act)) return false;
    for (const auto& v : act.canon) if (v.on) return true;
    return false;
}

// The note a voice's inversion mirrors around: the Act's first note.
inline int canonAxis (const Act& act)
{
    const int al = actLength (act);
    for (int i = 0; i < al; ++i)
        if (stepIsOnset (act.steps[(size_t) i])) return act.steps[(size_t) i].notes.front().pitch;
    return 60;
}

inline int canonPitch (int pitch, const Act& act, const CanonVoice& v, int axis)
{
    if (v.invert)
    {
        const int a = rowForPitch (act.scale, act.key, axis, 0);
        const int r = rowForPitch (act.scale, act.key, pitch, 0);
        pitch = rawSemitoneForRow (act.scale, act.key, 2 * a - r, 0);
    }
    return shiftDegrees (pitch, act, juce::jlimit (-21, 21, v.transpose));
}

inline double canonDelayPpq (const CanonVoice& v, double actStepPpq)
{
    return (double) juce::jlimit (0, 64, v.delaySteps) * actStepPpq;
}

// A voice that is still waiting to enter counts from below zero. Once the Act
// has been round, the wait is over for good: wrap those counts into the loop
// so a Block that restarts the Act every bar does not silence the entry.
inline int canonWrapRaw (const Act& act, int raw)
{
    if (raw >= 0) return raw;
    const int period = juce::jmax (1, loopsCycleSteps (act, 4096));
    return ((raw % period) + period) % period;
}

// ---------------------------------------------------------------------------
// Slides
// ---------------------------------------------------------------------------

// A sliding note must still be down when the next one starts, or a mono synth
// (or a 303, which slides on overlapping notes) retriggers instead. Returns
// how long to hold it, in steps, given when the next step really plays.
// lengthSteps is in grid steps (columnsToTicks); swing < 0 = the Act's own.
inline double slideHoldSteps (const Act& act, int raw, int stepIdx, int lengthSteps, float swing = -1.0f,
                              bool reverse = false)
{
    if (swing < 0.0f) swing = act.microTiming;
    const int span = juce::jmax (1, lengthSteps);
    const int next = rhythmStepAt (act, raw + span, reverse);
    const double late = actSwingPpq (act, raw + span, 1.0, swing)
                      - actSwingPpq (act, raw,        1.0, swing)
                      + stepNudge (act, next) - stepNudge (act, stepIdx);
    const double g = gridSplitOf (act);
    return juce::jmax (0.1 * g, (double) span + late + 0.08 * g);
}

// ---------------------------------------------------------------------------
// Gliding CC lanes
// ---------------------------------------------------------------------------

// Grid steps until a gliding lane's next value after the one at `raw`, and
// that value. 0 = nothing to glide to.
inline int ccGlideSteps (const Act& act, const CcLane& lane, int raw, int& target)
{
    if (! lane.glide) return 0;
    const int len = actLength (act);
    const auto t = stepTimes (act, len);
    const int from = stepPosAt (act, raw, len, t).pass;
    // Raw count where that pass began.
    int at = floorDiv (from, t.cycle) * t.total;
    for (int p = 0; p < wrapInto (from, t.cycle); ++p) at += t.passLen[(size_t) p];
    int found = 0;
    for (int pass = from; found == 0 && at <= raw + 256; ++pass)
        walkPass (act, len, t, pass, false, [&] (int s, int ticks)
        {
            const int v = lane.values[(size_t) juce::jlimit (0, 63, s)];
            if (at > raw && v >= 0) { target = v; found = at - raw; return false; }
            at += ticks;
            return true;
        });
    return found <= 256 ? found : 0;
}

} // namespace gridtheory
