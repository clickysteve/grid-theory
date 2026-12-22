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

inline bool loopsActive (const Act& act)
{
    return actHasVoices (act)
        && (act.loops.rhythmLen > 0 || act.loops.pitchLen > 0 || act.loops.velLen > 0);
}

// Raw counts after which the Act's transport mode starts over.
inline int transportPeriod (const Act& act, int length)
{
    if (act.transportMode != TransportMode::PingPong) return juce::jmax (1, length);
    const int g = length % gridSplitOf (act) == 0 ? gridSplitOf (act) : 1;
    return g * juce::jmax (1, 2 * (length / g - 1));
}

// The step a playhead is on. `reverse` runs the same transport backwards.
inline int rhythmStepAt (const Act& act, int raw, bool reverse = false)
{
    const int len = rhythmLength (act);
    const int idx = juce::jlimit (0, len - 1, actTransport (act, raw, len));
    if (! reverse) return idx;
    const int g = len % gridSplitOf (act) == 0 ? gridSplitOf (act) : 1;
    return g * (len / g - 1 - idx / g) + idx % g;
}

inline bool stepIsOnset (const GridStep& s) { return ! s.muted && ! s.notes.empty(); }

// Notes on the Act that can feed the pitch / velocity loops.
inline int onsetCount (const Act& act, int length)
{
    int n = 0;
    for (int i = 0; i < length; ++i) if (stepIsOnset (act.steps[(size_t) i])) ++n;
    return n;
}

// How many onsets the rhythm has played before `raw`.
inline int onsetsBefore (const Act& act, int raw, bool reverse = false)
{
    if (raw <= 0) return 0;
    const int period = transportPeriod (act, rhythmLength (act));
    int perPeriod = 0;
    for (int i = 0; i < period; ++i)
        if (stepIsOnset (act.steps[(size_t) rhythmStepAt (act, i, reverse)])) ++perPeriod;
    const int whole = raw / period;
    int n = whole * perPeriod;
    for (int i = whole * period; i < raw; ++i)
        if (stepIsOnset (act.steps[(size_t) rhythmStepAt (act, i, reverse)])) ++n;
    return n;
}

// The step whose pitches (or velocities) a loop of `loopLen` is on.
//   per note: the k-th onset of the Act, counting the first loopLen of them
//   per step: step raw % loopLen, or the last onset before it if it is empty
// Returns -1 when the Act has no notes.
inline int loopSourceStep (const Act& act, int loopLen, int raw, int onsetOrdinal)
{
    const int al = actLength (act);
    if (act.loops.perStep)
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
    const int k = act.loops.perStep ? 0 : onsetsBefore (act, raw, reverse);
    if (act.loops.pitchLen > 0) p.pitch    = loopSourceStep (act, act.loops.pitchLen, raw, k);
    if (act.loops.velLen > 0)   p.velocity = loopSourceStep (act, act.loops.velLen,   raw, k);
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
    if (! loopsActive (act)) return al;
    auto lcm = [cap] (juce::int64 a, juce::int64 b)
    { return (int) juce::jmin ((juce::int64) cap + 1, a / std::gcd (a, b) * b); };
    const int period = transportPeriod (act, rhythmLength (act));
    int cycle = period;
    const int total = onsetCount (act, al);
    const int perPeriod = onsetsBefore (act, period);
    for (int want : { act.loops.pitchLen, act.loops.velLen })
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
inline double slideHoldSteps (const Act& act, int raw, int stepIdx, int lengthSteps)
{
    const int span = juce::jmax (1, lengthSteps);
    const int next = rhythmStepAt (act, raw + span);
    const double late = actSwingPpq (act, raw + span, 1.0, act.microTiming)
                      - actSwingPpq (act, raw,        1.0, act.microTiming)
                      + stepNudge (act, next) - stepNudge (act, stepIdx);
    const double g = gridSplitOf (act);
    return juce::jmax (0.1 * g, (double) span + late + 0.08 * g);
}

} // namespace gridtheory
