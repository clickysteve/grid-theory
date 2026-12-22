// StepFx.h
//
// Things a single step can do beyond playing its notes: build up each time it
// plays, play something else when its condition fails, strum, ornament, bend.
//
// They are stored in the step's own lock list (GridStep::pLocks, ids in
// SeqHelpers.h), which copies, pastes, splits, undoes and saves with the step
// and costs nothing on the steps that do not use it.
//
// Pure and allocation-free: the Sequencer calls this on the audio thread and
// the MIDI exporter calls the same code. Sizes are in ORIGINAL steps (see
// Act::gridSplit), so splitting an Act needs no conversion.

#pragma once

#include "SeqHelpers.h"
#include <cmath>

namespace gridtheory
{

enum class AccMode  { Wrap = 0, Bounce = 1, Stop = 2 };
enum class Ornament { None = 0, Flam, Drag, RunUp, Trill, Turn, Echo, Bounce };
enum class NoteShape { None = 0, Swell, Rise, Fall, Scoop, Vibrato };
enum class PitchMove { Next = 0, Repeat, Back, SkipTwo, Restart };

// Where a note shape goes: pitch bend, channel pressure, or 100 + a CC number.
constexpr int kShapeBend = 0, kShapePressure = 1, kShapeCc = 100;

struct StepFx
{
    // Build up: added once more every time the step plays.
    int     accDeg = 0;            // scale steps
    float   accVel = 0.0f;         // 0..1 velocity
    int     accLimit = 4;          // times before it wraps, turns round or stops
    AccMode accMode = AccMode::Wrap;

    // Otherwise: what plays when the condition (or the note's chance) fails.
    bool    hasElse = false;
    float   elseVel = 1.0f;        // multiplies
    int     elseDeg = 0;           // scale steps
    int     elsePitch = -1;        // Drum: play this note instead

    Ornament  orn = Ornament::None;
    float     ornSize = 0.5f;
    int       ornPitch = -1;       // Drum: only this note, -1 = all

    NoteShape shape = NoteShape::None;
    int       shapeDest = kShapeBend;
    float     shapeAmt = 1.0f;     // -1..1

    bool accumulates() const { return accDeg != 0 || accVel != 0.0f; }
};

inline StepFx readStepFx (const GridStep& s)
{
    StepFx f;
    for (const auto& pl : s.pLocks)
    {
        const auto& id = pl.paramID;
        const int   n  = (int) std::lround (juce::jlimit (-1000.0f, 1000.0f, pl.value));
        if      (id == plock_id::accDeg)    f.accDeg    = juce::jlimit (-7, 7, n);
        else if (id == plock_id::accVel)    f.accVel    = juce::jlimit (-1.0f, 1.0f, pl.value);
        else if (id == plock_id::accLimit)  f.accLimit  = juce::jlimit (1, 16, n);
        else if (id == plock_id::accMode)   f.accMode   = (AccMode) juce::jlimit (0, 2, n);
        else if (id == plock_id::elseVel)   { f.hasElse = true; f.elseVel = juce::jlimit (0.0f, 2.0f, pl.value); }
        else if (id == plock_id::elseDeg)   { f.hasElse = true; f.elseDeg = juce::jlimit (-21, 21, n); }
        else if (id == plock_id::elsePitch) { f.hasElse = true; f.elsePitch = juce::jlimit (0, 127, n); }
        else if (id == plock_id::orn)       f.orn       = (Ornament) juce::jlimit (0, (int) Ornament::Bounce, n);
        else if (id == plock_id::ornSize)   f.ornSize   = juce::jlimit (0.0f, 1.0f, pl.value);
        else if (id == plock_id::ornPitch)  f.ornPitch  = juce::jlimit (-1, 127, n);
        else if (id == plock_id::shape)     f.shape     = (NoteShape) juce::jlimit (0, (int) NoteShape::Vibrato, n);
        else if (id == plock_id::shapeDest) f.shapeDest = n >= kShapeCc ? juce::jmin (kShapeCc + 119, n) : juce::jlimit (0, 1, n);
        else if (id == plock_id::shapeAmt)  f.shapeAmt  = juce::jlimit (-1.0f, 1.0f, pl.value);
    }
    return f;
}

// ---------------------------------------------------------------------------
// Build up
// ---------------------------------------------------------------------------

// How many times over the amount is added, for the count-th play (from 0).
inline int accumulatorSteps (const StepFx& f, int count)
{
    count = juce::jmax (0, count);
    switch (f.accMode)
    {
        case AccMode::Wrap:   return count % (f.accLimit + 1);
        case AccMode::Bounce: { const int p = count % (2 * f.accLimit); return p <= f.accLimit ? p : 2 * f.accLimit - p; }
        case AccMode::Stop:   return juce::jmin (count, f.accLimit);
    }
    return 0;
}

// Plays before the build-up is back where it began (Stop: has arrived).
inline int accumulatorPeriod (const StepFx& f)
{
    return f.accMode == AccMode::Bounce ? 2 * f.accLimit : f.accLimit + 1;
}

// ---------------------------------------------------------------------------
// Ornaments
// ---------------------------------------------------------------------------

inline bool ornamentsApply (const Act& act)
{ return act.mode == Mode::Mono || act.mode == Mode::Poly || act.mode == Mode::Drum; }

// How far ahead of the beat a step has to start for its grace notes, in grid
// steps. The step's boundary moves this much earlier and its main notes are
// held back by as much, so they stay on the beat.
inline double ornamentLead (const Act& act, int stepIdx)
{
    const auto& s = act.steps[(size_t) juce::jlimit (0, 63, stepIdx)];
    if (s.pLocks.empty() || s.notes.empty() || s.muted || ! ornamentsApply (act)) return 0.0;
    const auto f = readStepFx (s);
    const double g = gridSplitOf (act);
    switch (f.orn)
    {
        case Ornament::Flam:  return (0.08 + 0.22 * f.ornSize) * g;
        case Ornament::Drag:  return (0.15 + 0.30 * f.ornSize) * g;
        case Ornament::RunUp: return (0.30 + 0.20 * f.ornSize) * g;
        case Ornament::None: case Ornament::Trill: case Ornament::Turn: case Ornament::Echo: case Ornament::Bounce: break;
    }
    return 0.0;
}

// How far a bounce runs before it settles, in original steps.
inline int bounceSteps (float ornSize)
{
    constexpr int spans[] { 2, 4, 6, 8, 16 };
    return spans[juce::jlimit (0, 4, juce::roundToInt (4.0f * ornSize))];
}

struct NoteHit
{
    double at = 0.0;       // grid steps from the main note (negative = before)
    double hold = 1.0;     // grid steps
    float  vel = 1.0f;     // multiplies
    int    degrees = 0;
    bool   last = true;    // carries the slide, when there is one
};
constexpr int kMaxNoteHits = 40;

// Turns one note into what its ornament makes of it. `hold` is how long the
// plain note would sound; `lead` is how early the step really started (0 when
// there was no room, and then the grace notes are left out). A ratcheted step
// keeps its repeats and only takes grace notes.
inline int ornamentHits (const Act& act, const StepFx& f, int pitch, double hold, double lead,
                         bool firstRepeat, bool ratcheted, NoteHit (&out)[kMaxNoteHits])
{
    int n = 0;
    const bool on = f.orn != Ornament::None && ornamentsApply (act)
                 && (act.mode != Mode::Drum || f.ornPitch < 0 || f.ornPitch == pitch);
    const double g = gridSplitOf (act);

    if (on && firstRepeat)
    {
        const int graces = f.orn == Ornament::Flam ? 1 : f.orn == Ornament::Drag ? 2 : f.orn == Ornament::RunUp ? 3 : 0;
        const double full = f.orn == Ornament::Flam ? (0.08 + 0.22 * f.ornSize) * g
                          : f.orn == Ornament::Drag ? (0.15 + 0.30 * f.ornSize) * g
                                                    : (0.30 + 0.20 * f.ornSize) * g;
        if (graces > 0 && lead >= full - 1.0e-6)
            for (int i = 0; i < graces; ++i)
            {
                const bool run = f.orn == Ornament::RunUp;
                out[n++] = { -full * (graces - i) / graces, 0.85 * full / graces,
                             run ? 0.55f + 0.12f * (float) i : 0.45f, run ? i - graces : 0, false };
            }
    }

    if (! on || ratcheted)
    {
        out[n++] = { 0.0, hold, 1.0f, 0, true };
        return n;
    }

    switch (f.orn)
    {
        case Ornament::Trill:
        {
            const int perStep = 2 + juce::roundToInt (4.0f * f.ornSize);
            const int hits = juce::jlimit (2, 32, (int) std::lround (hold / g * perStep));
            for (int i = 0; i < hits; ++i)
                out[n++] = { hold * i / hits, hold / hits, i % 2 ? 0.85f : 1.0f, i % 2, i == hits - 1 };
            break;
        }
        case Ornament::Turn:
        {
            const double u = juce::jmin ((0.12 + 0.26 * f.ornSize) * g, hold / 4.0);
            const int d[] { 1, 0, -1 };
            for (int i = 0; i < 3; ++i) out[n++] = { u * i, u, 0.9f, d[i], false };
            out[n++] = { 3.0 * u, hold - 3.0 * u, 1.0f, 0, true };
            break;
        }
        case Ornament::Echo:
        {
            out[n++] = { 0.0, hold, 1.0f, 0, true };
            const double gaps[] { 0.5, 1.0, 1.5, 2.0, 3.0, 4.0 };
            const double gap = gaps[juce::jlimit (0, 5, juce::roundToInt (5.0f * f.ornSize))] * g;
            float v = 1.0f;
            for (int i = 1; i <= 3; ++i)
                out[n++] = { gap * i, juce::jmin (hold, 0.9 * gap), v *= 0.6f, 0, false };
            break;
        }
        case Ornament::Bounce:
        {
            // A dropped ball: every gap and every hit is three quarters of the
            // one before, so it runs out at the end of the span.
            const double span = bounceSteps (f.ornSize) * g;
            double at = 0.0, gap = 0.25 * span;
            float v = 1.0f;
            for (int i = 0; i < 16 && gap >= 0.12 * g; ++i)
            {
                out[n++] = { at, juce::jmin (hold, 0.8 * gap), v, 0, false };
                at += gap; gap *= 0.75; v *= 0.82f;
            }
            break;
        }
        case Ornament::None: case Ornament::Flam: case Ornament::Drag: case Ornament::RunUp:
            out[n++] = { 0.0, hold, 1.0f, 0, true };
            break;
    }
    return n;
}

// ---------------------------------------------------------------------------
// Strum
// ---------------------------------------------------------------------------

// How late this note of a Poly chord plays, in grid steps. Positive strums
// from the lowest note up, negative from the highest down; the size is how
// long the whole chord takes.
inline double strumDelay (const Act& act, const GridStep& step, const Note& note, float strum)
{
    const int count = (int) step.notes.size();
    if (act.mode != Mode::Poly || count < 2 || std::abs (strum) < 0.005f) return 0.0;
    int rank = 0;
    for (const auto& o : step.notes) if (o.pitch < note.pitch) ++rank;
    if (strum < 0.0f) rank = count - 1 - rank;
    return (double) rank / (count - 1) * juce::jlimit (0.0f, 1.0f, std::abs (strum)) * gridSplitOf (act);
}

// ---------------------------------------------------------------------------
// Velocity locks that slide
// ---------------------------------------------------------------------------

// The velocity of a step between two velocity locks when the first one is set
// to slide, or -1 when nothing slides here.
inline float slidingVelocity (const Act& act, int stepIdx)
{
    const int len = actLength (act);
    if (stepIdx < 0 || stepIdx >= len) return -1.0f;
    auto lockAt = [&act] (int s, float& vel, bool& glide)
    {
        bool has = false; glide = false;
        for (const auto& pl : act.steps[(size_t) s].pLocks)
        {
            if (pl.paramID == plock_id::velocity) { has = true; vel = juce::jlimit (0.0f, 1.0f, pl.value); }
            else if (pl.paramID == plock_id::glide) glide = pl.value > 0.5f;
        }
        return has;
    };
    float a = 0.0f, b = 0.0f;
    bool glide = false, unused = false;
    int back = 0;
    while (back < len && ! lockAt (((stepIdx - back) % len + len) % len, a, glide)) ++back;
    if (back == 0 || back >= len || ! glide) return -1.0f;
    int ahead = 1;
    while (ahead < len && ! lockAt ((stepIdx + ahead) % len, b, unused)) ++ahead;
    if (ahead >= len) return -1.0f;
    return a + (b - a) * (float) back / (float) (back + ahead);
}

// ---------------------------------------------------------------------------
// Note shapes and CC glides
// ---------------------------------------------------------------------------

// A movement sent as a stream of MIDI values while a note (or the gap between
// two CC steps) lasts.
struct Sweep
{
    int       dest  = kShapeBend;
    NoteShape shape = NoteShape::None;   // None = a straight line from..to
    float     amount = 0.0f;
    float     from = 0.0f, to = 0.0f;    // 0..127, the line
};

// Steps between values, in quarter notes (5 ms at 120 BPM).
constexpr double kSweepStepPpq = 1.0 / 96.0;

// x: 0..1 through the movement. quarters: how long it lasts.
inline int sweepValue (const Sweep& s, double x, double quarters)
{
    x = juce::jlimit (0.0, 1.0, x);
    if (s.shape == NoteShape::None)
        return juce::jlimit (0, 127, (int) std::lround (s.from + (s.to - s.from) * x));

    const double pi = juce::MathConstants<double>::pi;
    double v = 0.0;
    switch (s.shape)
    {
        case NoteShape::Swell:   v = std::sin (pi * x); break;
        case NoteShape::Rise:    v = x; break;
        case NoteShape::Fall:    v = 1.0 - x; break;
        case NoteShape::Scoop:   { const double t = 1.0 - juce::jmin (1.0, x / 0.35); v = -t * t; break; }
        case NoteShape::Vibrato: v = std::sin (2.0 * pi * 3.0 * x * quarters) * juce::jmin (1.0, 2.5 * x); break;
        case NoteShape::None:    break;
    }
    if (s.dest == kShapeBend)
        return juce::jlimit (0, 16383, 8192 + (int) std::lround (v * s.amount * 8192.0));
    if (s.shape == NoteShape::Vibrato) v = 0.5 + 0.5 * v;
    if (s.shape == NoteShape::Scoop)   v = 1.0 + v;
    if (s.amount < 0.0f) v = 1.0 - v;
    return juce::jlimit (0, 127, (int) std::lround (v * std::abs (s.amount) * 127.0));
}

// Message = juce::MidiMessage (a template so this header needs only juce_core).
template <typename Message>
inline Message sweepMessage (const Sweep& s, int channel, int value)
{
    if (s.dest == kShapeBend)     return Message::pitchWheel (channel, value);
    if (s.dest == kShapePressure) return Message::channelPressureChange (channel, value);
    return Message::controllerEvent (channel, s.dest - kShapeCc, value);
}

} // namespace gridtheory
