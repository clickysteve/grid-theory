// SeqHelpers.h
//
// Small pure-function helpers used by the Sequencer. Pulled out of Sequencer.cpp
// so they can also be exercised by unit tests without dragging in JUCE audio.

#pragma once

#include <numeric>

#include "GridTheoryTypes.h"
#include "Motion.h"
#include "ScaleUtil.h"
#include <juce_core/juce_core.h>
#include <cmath>

namespace gridtheory
{

// ---------------------------------------------------------------------------
// Velocity curve application
// ---------------------------------------------------------------------------
//
// Takes the raw per-note velocity (0..1), the step index (0..15), an Act's
// curve choice and jitter amount, plus an RNG for the jitter. Returns the
// final 0..1 velocity that should be emitted.
//
// Curves:
//   Linear        — unchanged
//   Soft          — square root (lifts quiet notes)
//   Hard          — squared (makes quiet notes quieter)
//   AccentOdd     — odd steps (1,3,5,...) boosted
//   AccentEven    — even steps (0,2,4,...) boosted
//   AccentDownbeat — every 4th step boosted (the downbeat)
inline float applyVelocityCurve (float raw, int stepIdx, VelocityCurve c,
                                 float jitter, juce::Random& rng)
{
    float v = juce::jlimit (0.0f, 1.0f, raw);
    switch (c)
    {
        case VelocityCurve::Linear:   break;
        case VelocityCurve::Soft:     v = std::sqrt (v);                       break;
        case VelocityCurve::Hard:     v = v * v;                                break;
        case VelocityCurve::AccentOdd:
            v *= (stepIdx % 2 == 1) ? 1.0f : 0.75f;
            break;
        case VelocityCurve::AccentEven:
            v *= (stepIdx % 2 == 0) ? 1.0f : 0.75f;
            break;
        case VelocityCurve::AccentDownbeat:
            v *= (stepIdx % 4 == 0) ? 1.0f : 0.72f;
            break;
    }

    // Humanise: random +/- jitter * 0.25 on the 0..1 scale. jitter=1.0 gives
    // +/- 25% velocity wobble.
    if (jitter > 0.0f)
    {
        float amt = juce::jlimit (0.0f, 1.0f, jitter) * 0.25f;
        v += (rng.nextFloat() * 2.0f - 1.0f) * amt;
    }
    return juce::jlimit (0.0f, 1.0f, v);
}

// ---------------------------------------------------------------------------
// Transport-mode step-index permutation
// ---------------------------------------------------------------------------
//
// The sequencer computes a raw step index from ppq (always ascending). For
// transport modes other than Forward we map the raw index to an "effective"
// index inside the pattern's length.
//
//   Forward   — identity
//   Reverse   — (length - 1) - raw
//   PingPong  — triangle wave: 0..len-1..0..len-1...
//   Random    — deterministic PRNG seeded by (rawIdx / length) so each full
//               cycle produces a stable random permutation.
inline int applyTransportMode (int rawIdx, int length, TransportMode mode)
{
    if (length <= 1) return 0;
    int idx = ((rawIdx % length) + length) % length;
    switch (mode)
    {
        case TransportMode::Forward:
            return idx;
        case TransportMode::Reverse:
            return (length - 1) - idx;
        case TransportMode::PingPong:
        {
            int period = (length - 1) * 2;
            if (period <= 0) return 0;
            int p = ((rawIdx % period) + period) % period;
            return p < length ? p : (period - p);
        }
        case TransportMode::Random:
        {
            // Seed the RNG with the full-cycle counter so a given cycle plays
            // its notes in a consistent shuffled order.
            int cycle = rawIdx / length;
            juce::Random r ((int64_t) cycle * 0x9E3779B1 + (int64_t) length * 17);

            // Stack array, not std::vector. This runs on the AUDIO THREAD,
            // several times per block (once per candidate boundary in the
            // scan loop, again on execution, again per block cell), so the
            // old heap allocation here was roughly 400 to 1000 mallocs a
            // second on the real-time thread whenever the user selected
            // Random transport. Length is hard-capped at 64 everywhere it is
            // read, so a fixed buffer is always big enough.
            constexpr int kMaxLen = 64;
            const int n = juce::jlimit (1, kMaxLen, length);
            if (idx < 0 || idx >= n) return 0;

            int perm[kMaxLen];
            for (int i = 0; i < n; ++i) perm[i] = i;

            // The comment used to claim this stopped at idx+1; it did not, it
            // ran the whole shuffle. Now it genuinely stops as soon as the
            // slot we want is settled, which is the back half of the array,
            // so on average it does about half the swaps.
            for (int i = n - 1; i > 0 && i >= idx; --i)
            {
                int j = r.nextInt (i + 1);
                std::swap (perm[i], perm[j]);
            }
            return perm[idx];
        }
        case TransportMode::Drunk:
        case TransportMode::PendulumEnds:
        case TransportMode::RandomPages:
        case TransportMode::RandomFree:
        {
            int order[kMaxPassSlots];
            fillPassMode (mode, rawIdx >= 0 ? rawIdx / length : -((-rawIdx + length - 1) / length), length, order);
            return order[juce::jlimit (0, kMaxPassSlots - 1, idx)];
        }
    }
    return idx;
}

// ---------------------------------------------------------------------------
// Drum-lane polymeter
// ---------------------------------------------------------------------------
//
// Each drum lane can loop over its own length (DrumLane::length, 0 = follow
// the Act). On every Act step boundary the raw step counter is mapped through
// the Act's transport mode PER LANE, so a 16-step kick, a 12-step hat and a
// 5-step perc drift against each other and only line up every LCM steps.
//
// Lanes that land on the same step index at the same moment are grouped, and
// each group fires as one unit (one boundary, one trig evaluation, one swing
// and nudge value). Notes whose pitch matches no lane are "orphans": they
// always follow the Act's own length, and their bit (kOrphanLaneBit) lives in
// whichever group sits on the Act-length step, so exactly one group per
// boundary carries it. That is also how a non-polymetric reader can tell the
// primary group apart.

namespace plock_id
{
    constexpr const char* velocity  = "velocity";   // override: absolute 0..1
    constexpr const char* gate      = "gate";       // override: absolute 0..1
    constexpr const char* transpose = "transpose";  // offset: semis, added
    constexpr const char* octave    = "octave";     // offset: semis * 12
    constexpr const char* ratchet   = "ratchet";    // override: 1..8
    constexpr const char* degree    = "degree";     // offset: steps of the Act's scale, added

    constexpr const char* strum     = "strum";      // override: -1..1 of a step, a chord's spread
    constexpr const char* channel   = "channel";    // override: 1..16
    constexpr const char* program   = "program";    // 0..127, sent before the note
    constexpr const char* chance    = "chance";     // override: absolute 0..1
    constexpr const char* swing     = "swing";      // override: 0..1, Block and Song cells only

    // A key change, Block and Song cells only (KeyChange.h).
    constexpr const char* key       = "key";        // 0..11
    constexpr const char* scale     = "scale";      // a Scale as a number

    // How the section is played, Block and Song cells only (Perform.h).
    constexpr const char* lanesOff  = "lanes.off";  // drum lanes left out, a bit each
    constexpr const char* density   = "density";    // -1..1, less or more notes
    constexpr const char* level     = "level";      // 0..2, multiplies the velocity
    constexpr const char* scene     = "scene";      // 0..1, where the scene fader stands

    // How long the step lasts (StepTimes below).
    constexpr const char* ticks     = "ticks";      // 1..8 grid steps
    constexpr const char* skip      = "skip";       // left out on the last of every N passes, 1 = always

    // Step only, see StepFx.h.
    constexpr const char* accDeg    = "acc.deg";
    constexpr const char* accVel    = "acc.vel";
    constexpr const char* accLimit  = "acc.limit";
    constexpr const char* accMode   = "acc.mode";
    constexpr const char* elseVel   = "else.vel";
    constexpr const char* elseDeg   = "else.deg";
    constexpr const char* elsePitch = "else.pitch";
    constexpr const char* orn       = "orn";
    constexpr const char* ornSize   = "orn.size";
    constexpr const char* ornPitch  = "orn.pitch";
    constexpr const char* shape     = "shape";
    constexpr const char* shapeDest = "shape.dest";
    constexpr const char* shapeAmt  = "shape.amt";
    constexpr const char* glide     = "glide";      // the velocity lock slides to the next one
    constexpr const char* move      = "move";       // PitchMove, see ActVoices.h
}

// The locks that replace a setting, as opposed to the step's extras.
inline bool isPlainLock (const juce::String& id)
{
    for (auto* k : { plock_id::velocity, plock_id::gate, plock_id::transpose, plock_id::octave, plock_id::ratchet,
                     plock_id::degree, plock_id::strum, plock_id::channel, plock_id::program, plock_id::chance,
                     plock_id::swing, plock_id::glide, plock_id::key, plock_id::scale,
                     plock_id::lanesOff, plock_id::density, plock_id::level, plock_id::scene })
        if (id == k) return true;
    return false;
}

constexpr int          kMaxDrumLanes  = 16;
constexpr int          kOrphanLaneBit = 16;
constexpr juce::uint32 kAllLanesMask  = 0xFFFFFFFFu;

inline int actLength (const Act& act) { return juce::jlimit (1, 64, act.length); }

// ---------------------------------------------------------------------------
// Split grids (Act::gridSplit, see GridSplit.h)
// ---------------------------------------------------------------------------
//
// After "Split steps" one original step is `g` grid steps. Anything that
// counts steps rather than time goes through these, so the pattern keeps its
// swing, direction, accents and chance. With g == 1 they are the plain rules.

inline int gridSplitOf (const Act& act) { return juce::jlimit (1, 8, act.gridSplit); }

inline int floorDiv (int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

// applyTransportMode for a playhead of an Act: moves whole original steps
// around and plays the grid steps inside each one left to right.
inline int actTransport (const Act& act, int raw, int length)
{
    const int g = gridSplitOf (act);
    const auto mode = timingMode (act);
    if (g == 1 || length % g != 0) return applyTransportMode (raw, length, mode);
    const int whole = floorDiv (raw, g);
    return g * applyTransportMode (whole, length / g, mode) + (raw - whole * g);
}


// ---------------------------------------------------------------------------
// Steps of unequal length, and steps that are left out
// ---------------------------------------------------------------------------
//
// A step normally lasts one step of the grid. It can last 2..8 of them
// (plock_id::ticks) or be left out so the loop gets shorter (plock_id::skip),
// always or on the last of every N passes. Both are the same thing to a
// playhead: how many grid steps to stay. stepPosAt is the only place that
// turns a raw count into a step; anything that shows or plays a position goes
// through it. Drum lanes with a loop length of their own keep even steps.

struct StepTimes
{
    std::array<juce::uint8, 64> ticks {}, every {};
    bool any   = false;
    int  period = 1;                     // steps in one pass (PingPong counts its middle twice)
    int  cycle = 1;                      // passes until the skips repeat
    std::array<int, 24> passLen {};      // grid steps in each of those passes
    int  total = 1;                      // and in all of them
};

// Raw steps after which a plain transport starts over.
inline int plainPeriod (const Act& act, int length)
{
    if (timingMode (act) != TransportMode::PingPong) return juce::jmax (1, length);
    const int g = length % gridSplitOf (act) == 0 ? gridSplitOf (act) : 1;
    return g * juce::jmax (1, 2 * (length / g - 1));
}

inline bool skippedOnPass (const StepTimes& t, int step, int pass)
{
    const int n = t.every[(size_t) step];
    return n > 0 && pass % n == n - 1;
}

inline StepTimes stepTimes (const Act& act, int length)
{
    StepTimes t;
    length = juce::jlimit (1, 64, length);
    for (int s = 0; s < length; ++s)
    {
        t.ticks[(size_t) s] = 1;
        for (const auto& pl : act.steps[(size_t) s].pLocks)
        {
            const int v = (int) std::lround (juce::jlimit (0.0f, 8.0f, pl.value));
            if (pl.paramID == plock_id::ticks)     t.ticks[(size_t) s] = (juce::uint8) juce::jmax (1, v);
            else if (pl.paramID == plock_id::skip) t.every[(size_t) s] = (juce::uint8) (v == 5 ? 4 : v == 7 ? 8 : v);
        }
        if (t.ticks[(size_t) s] != 1 || t.every[(size_t) s] != 0) t.any = true;
    }
    t.period = plainPeriod (act, length);
    t.passLen[0] = t.total = t.period;
    if (! t.any) return t;

    for (int s = 0; s < length; ++s)
        if (t.every[(size_t) s] > 1) t.cycle = std::lcm (t.cycle, (int) t.every[(size_t) s]);   // 1,2,3,4,6,8: 24 at most

    const int g = length % gridSplitOf (act) == 0 ? gridSplitOf (act) : 1;
    const int whole = length / g;
    for (int tries = 0; tries < 2; ++tries)
    {
        t.total = 0;
        for (int p = 0; p < t.cycle; ++p)
        {
            int len = 0;
            for (int s = 0; s < length; ++s)
            {
                if (skippedOnPass (t, s, p)) continue;
                const bool twice = timingMode (act) == TransportMode::PingPong && s / g > 0 && s / g < whole - 1;
                len += (twice ? 2 : 1) * t.ticks[(size_t) s];
            }
            t.passLen[(size_t) p] = len;
            t.total += len;
        }
        if (t.total > 0) return t;
        t.every.fill (0);                // everything skipped: play it all instead
    }
    return t;
}

struct StepPos
{
    int step = 0;
    int offset = 0;                      // grid steps into it: only 0 plays
    int ticks = 1;                       // how long it lasts
    int pass = 0;                        // times round, from 0
    int slot = 0;                        // place in the pass, in original steps
    int slots = 1;                       // of this many
};

// One step through the transport, `virt` steps from the start.
inline int orderedStep (const Act& act, int virt, int length, bool reverse)
{
    const int idx = juce::jlimit (0, length - 1, actTransport (act, virt, length));
    if (! reverse) return idx;
    const int g = length % gridSplitOf (act) == 0 ? gridSplitOf (act) : 1;
    return g * (length / g - 1 - idx / g) + idx % g;
}

// The original steps a pass plays, before anything in Motion.h.
inline void plainPass (const Act& act, int steps, int slots, int pass, bool reverse, int* out)
{
    const auto mode = timingMode (act);
    if (mode == TransportMode::Random)
    {
        // The same shuffle as applyTransportMode, all of it.
        juce::Random r ((juce::int64) pass * 0x9E3779B1 + (juce::int64) steps * 17);
        for (int i = 0; i < steps; ++i) out[i] = i;
        for (int i = steps - 1; i > 0; --i) std::swap (out[i], out[r.nextInt (i + 1)]);
    }
    else
        for (int i = 0; i < slots; ++i) out[i] = applyTransportMode (pass * slots + i, steps, mode);
    if (reverse)
        for (int i = 0; i < slots; ++i) out[i] = steps - 1 - out[i];
}

// Calls f (step, ticks, i) for every step pass number `pass` plays, in order,
// until f returns false: `step` is the one heard, `i` its place in the pass
// in grid steps. One pass at a time because Random has to shuffle the whole
// pass to know any of it: asking step by step costs far too much on the audio
// thread.
template <typename Fn>
inline void walkSlots (const Act& act, int length, const StepTimes& t, int pass, bool reverse, Fn&& f)
{
    const int inCycle = ((pass % t.cycle) + t.cycle) % t.cycle;
    const int g = length % gridSplitOf (act) == 0 ? gridSplitOf (act) : 1;
    const int steps = length / g, slots = juce::jlimit (1, kMaxPassSlots, t.period / g);
    int timed[kMaxPassSlots], heard[kMaxPassSlots];
    plainPass (act, steps, slots, pass, reverse, timed);
    const bool moved = movesSteps (act);
    if (moved)
    {
        for (int i = 0; i < slots; ++i) heard[i] = timed[i];
        movePass (act, pass, slots, steps, reverse, heard);
    }
    for (int i = 0; i < slots * g; ++i)
    {
        const int s = g * timed[i / g] + i % g;
        if (skippedOnPass (t, s, inCycle)) continue;
        if (! f (moved ? g * heard[i / g] + i % g : s, (int) t.ticks[(size_t) s], i)) return;
    }
}

template <typename Fn>
inline void walkPass (const Act& act, int length, const StepTimes& t, int pass, bool reverse, Fn&& f)
{ walkSlots (act, length, t, pass, reverse, [&] (int s, int ticks, int) { return f (s, ticks); }); }

inline StepPos stepPosAt (const Act& act, int raw, int length, const StepTimes& t, bool reverse = false)
{
    StepPos p;
    const int g = length % gridSplitOf (act) == 0 ? gridSplitOf (act) : 1;
    p.slots = juce::jmax (1, t.period / g);
    if (! t.any)
    {
        p.pass = floorDiv (raw, t.period);
        const int in = raw - p.pass * t.period;
        p.slot = in / g;
        if (! movesSteps (act))
        {
            p.step = orderedStep (act, raw, length, reverse);
            return p;
        }
        int order[kMaxPassSlots];
        plainPass (act, length / g, p.slots, p.pass, reverse, order);
        movePass (act, p.pass, p.slots, length / g, reverse, order);
        p.step = g * order[juce::jmin (kMaxPassSlots - 1, p.slot)] + in % g;
        return p;
    }
    const int round = floorDiv (raw, t.total);
    int left = raw - round * t.total, pass = 0;
    while (pass < t.cycle - 1 && left >= t.passLen[(size_t) pass]) left -= t.passLen[(size_t) pass++];
    p.pass = round * t.cycle + pass;
    walkSlots (act, length, t, p.pass, reverse, [&] (int s, int ticks, int i)
    {
        p.step  = s;
        p.ticks = ticks;
        p.slot  = i / g;
        if (left < ticks) { p.offset = left; return false; }
        left -= ticks;
        return true;
    });
    return p;
}

inline StepPos stepPosAt (const Act& act, int raw, int length)
{ return stepPosAt (act, raw, length, stepTimes (act, length)); }

// The original step a grid step belongs to (velocity curves accent these).
inline int accentStep (const Act& act, int step) { return step / gridSplitOf (act); }

// ---------------------------------------------------------------------------
// Bars
// ---------------------------------------------------------------------------

// The host's bar. barPpq is its length in quarter notes; anchorPpq is where
// the bar lines sit relative to ppq 0, which is only non-zero after a bar of
// another length earlier in the song.
struct BarGrid
{
    int    num = 4, den = 4;
    double barPpq = 4.0;
    double anchorPpq = 0.0;
};

inline BarGrid barGridFor (int num, int den)
{
    BarGrid b;
    if (num >= 1 && num <= 64 && den >= 1 && den <= 64)
    {
        b.num = num; b.den = den;
        b.barPpq = 4.0 * (double) num / (double) den;
    }
    return b;
}

// With the start of the current bar, as the host reports it. A bar start that
// does not contain the position is ignored rather than trusted.
inline BarGrid barGridFor (int num, int den, double barStartPpq, double ppq)
{
    BarGrid b = barGridFor (num, den);
    if (barStartPpq > ppq + 1.0e-3 || barStartPpq < ppq - b.barPpq - 1.0e-3) return b;
    const double a = barStartPpq - std::floor (barStartPpq / b.barPpq) * b.barPpq;
    if (a > 1.0e-3 && b.barPpq - a > 1.0e-3) b.anchorPpq = std::round (a * 960.0) / 960.0;
    return b;
}

// Length of one Block cell. Rate 1 is a whole bar, whatever the time
// signature; the others are note values (4 = a quarter note).
inline double blockCellPpq (const Block& block, double barPpq)
{
    return block.seqRateDivision <= 1 ? barPpq : 4.0 / (double) block.seqRateDivision;
}

// ---------------------------------------------------------------------------
// Host automation
// ---------------------------------------------------------------------------

// Offsets on top of whatever the pattern says, from the plugin's automatable
// parameters. The defaults change nothing.
struct LiveMods
{
    int   semis    = 0;        // Mono / Poly / Arp
    int   degrees  = 0;        // scale steps, likewise
    float density  = 1.0f;     // 0..1, see densityWeight
    float chance   = 1.0f;     // multiplies every note's chance
    float velocity = 1.0f;     // multiplies
    float length   = 1.0f;     // multiplies
    float swing    = 0.0f;     // added to the Act's swing
    int   act      = -1;       // Act to play, -1 = leave it alone
    float drift    = 0.0f;     // added to every Act's drift
    float scene    = -1.0f;    // the scene fader, < 0 = none
    // Not from the host: see Perform.h.
    float fill     = 0.0f;     // 0..1, notes added in the gaps
    float maybe    = 0.0f;     // -1..1, for what already has a chance under 100%
    int   lanesOff = 0;        // drum lanes left out, a bit each
};

// How much a note matters, 0..1: strong beats and loud notes most, with a
// little per-step variety so equal notes do not all go at once. A note plays
// while its weight is at least 1 - density, so sweeping the density up only
// ever adds notes, and it is the same ones every time.
inline float densityWeight (const Act& act, int step, float velocity)
{
    const int g = gridSplitOf (act);
    float metric = 0.0f;
    if (step % g == 0)
    {
        const int s = step / g;
        metric = s % 16 == 0 ? 1.0f : s % 8 == 0 ? 0.85f : s % 4 == 0 ? 0.7f : s % 2 == 0 ? 0.4f : 0.15f;
    }
    const auto h = (juce::uint32) ((step % g == 0 ? step / g : 64 + step) + 1) * 2654435761u;
    const float variety = (float) (h >> 16) / 65536.0f;
    return 0.55f * metric + 0.3f * juce::jlimit (0.0f, 1.0f, velocity) + 0.15f * variety;
}

inline bool densityKeeps (const Act& act, int step, float velocity, float density)
{
    if (density >= 0.999f) return true;
    if (density <= 0.001f) return false;
    return densityWeight (act, step, velocity) >= 1.0f - density;
}

// The Act's swing with the automated amount on top. Lanes with a swing of
// their own keep it.
// cellSwing: a Block or Song cell's lock, < 0 = none.
inline float modSwing (const Act& act, float groupSwing, float add, float cellSwing = -1.0f)
{
    if (cellSwing >= 0.0f && groupSwing == juce::jlimit (0.0f, 1.0f, act.microTiming))
        return juce::jlimit (0.0f, 1.0f, cellSwing + add);
    if (add == 0.0f || groupSwing != juce::jlimit (0.0f, 1.0f, act.microTiming)) return groupSwing;
    return juce::jlimit (0.0f, 1.0f, groupSwing + add);
}

// Step number for a locked-chance roll: an original step keeps the number it
// had before the split, the steps in between get numbers of their own.
inline int chanceStep (const Act& act, int step)
{
    const int g = gridSplitOf (act);
    return step % g == 0 ? step / g : 64 + step;
}

// A step's own timing offset, in grid steps.
inline double stepNudge (const Act& act, int step)
{
    const float lim = 0.5f * (float) gridSplitOf (act);
    return (double) juce::jlimit (-lim, lim, act.steps[(size_t) juce::jlimit (0, 63, step)].timingNudge);
}

// Effective loop length of one lane: its own length when set, otherwise the
// Act's, and never longer than the Act.
inline int laneLength (const Act& act, const DrumLane& lane)
{
    const int al = actLength (act);
    return lane.length > 0 ? juce::jlimit (1, al, lane.length) : al;
}

// A lane step clock: the lane advances `num` steps per `den` Act steps.
// Always stored reduced, each side 1..4, so clocks compare with ==.
struct LaneClock
{
    int num = 1;
    int den = 1;
    bool operator== (const LaneClock& o) const { return num == o.num && den == o.den; }
    bool operator!= (const LaneClock& o) const { return ! (*this == o); }
    bool isUnity() const { return num == den; }
    // Length of one lane step, in Act steps.
    double actStepsPerLaneStep() const { return (double) den / (double) num; }
};

inline LaneClock laneRate (const DrumLane& lane)
{
    int n = juce::jlimit (1, 4, lane.rateNum);
    int d = juce::jlimit (1, 4, lane.rateDen);
    const int g = std::gcd (n, d);
    return { n / g, d / g };
}

// Rate of a canon voice, same rules as a lane's.
inline LaneClock canonRate (const CanonVoice& v)
{
    const int n = juce::jlimit (1, 4, v.rateNum), d = juce::jlimit (1, 4, v.rateDen);
    const int g = std::gcd (n, d);
    return { n / g, d / g };
}

// Mono / Poly rhythm loop (ParamLoops): how many steps the rhythm runs over.
inline int rhythmLength (const Act& act)
{
    const int al = actLength (act);
    if (act.mode != Mode::Mono && act.mode != Mode::Poly) return al;
    return act.loops.rhythmLen > 0 ? juce::jlimit (1, al, act.loops.rhythmLen) : al;
}

// Short label for a lane rate: "x2", "x1/2", "x3/4".
inline juce::String laneRateLabel (LaneClock c)
{
    if (c.den == 1) return "x" + juce::String (c.num);
    return "x" + juce::String (c.num) + "/" + juce::String (c.den);
}

// Effective swing of one lane: its own amount when set, else the Act's.
inline float laneSwing (const Act& act, const DrumLane& lane)
{
    return lane.swing >= 0.0f ? juce::jlimit (0.0f, 1.0f, lane.swing)
                              : juce::jlimit (0.0f, 1.0f, act.microTiming);
}

// Does this lane swing differently from the Act?
inline bool laneHasOwnSwing (const Act& act, const DrumLane& lane)
{
    return lane.swing >= 0.0f
        && std::abs (laneSwing (act, lane) - juce::jlimit (0.0f, 1.0f, act.microTiming)) > 1.0e-4f;
}

// True when a Drum Act has at least one lane whose effective length differs
// from the Act's, that runs at its own rate, or that swings on its own.
// Everything else takes the original single-step path. (The name predates
// rate and swing: read it as "needs the per-lane path".)
inline bool actIsPolymetric (const Act& act)
{
    if (act.mode != Mode::Drum) return false;
    const int al = actLength (act);
    const int n  = juce::jmin (kMaxDrumLanes, (int) act.drum.lanes.size());
    for (int i = 0; i < n; ++i)
    {
        const auto& lane = act.drum.lanes[(size_t) i];
        if (laneLength (act, lane) != al || ! laneRate (lane).isUnity()
            || laneHasOwnSwing (act, lane) || lane.turn != 0)
            return true;
    }
    return false;
}

// Distinct lane clocks in `act`. out[0] is ALWAYS the unity clock (the Act's
// own step grid, which also carries orphan notes and publishes the playhead),
// followed by every other rate in use. Returns the count (1..17).
// Allocation-free: safe on the audio thread.
inline int actLaneClocks (const Act& act, LaneClock (&out)[kMaxDrumLanes + 1])
{
    out[0] = {};
    int count = 1;
    if (act.mode != Mode::Drum) return count;
    const int n = juce::jmin (kMaxDrumLanes, (int) act.drum.lanes.size());
    for (int i = 0; i < n; ++i)
    {
        const auto c = laneRate (act.drum.lanes[(size_t) i]);
        bool seen = false;
        for (int k = 0; k < count; ++k)
            if (out[k] == c) { seen = true; break; }
        if (! seen) out[count++] = c;
    }
    return count;
}

// Lane index for a drum pitch (first match, like the engine's lookup), or -1.
inline int drumLaneIndexForPitch (const Act& act, int pitch)
{
    const int n = juce::jmin (kMaxDrumLanes, (int) act.drum.lanes.size());
    for (int i = 0; i < n; ++i)
        if (act.drum.lanes[(size_t) i].midiNote == pitch) return i;
    return -1;
}

// Does this note belong to a lane in `mask`? kAllLanesMask matches everything
// (and is what every non-polymetric path passes).
inline bool noteInLaneMask (const Act& act, const Note& n, juce::uint32 mask)
{
    if (mask == kAllLanesMask) return true;
    const int li  = drumLaneIndexForPitch (act, n.pitch);
    const int bit = li < 0 ? kOrphanLaneBit : li;
    return (mask >> bit) & 1u;
}

// A lane that turns: the step it is on, `pass` times round.
inline int turnedLaneStep (const Act& act, const DrumLane& lane, int step, int len, int pass)
{
    if (lane.turn == 0) return step;
    const int g = len % gridSplitOf (act) == 0 ? gridSplitOf (act) : 1;
    const int steps = len / g;
    return g * wrapInto (step / g - lane.turn * wrapInto (pass, steps), steps) + step % g;
}

// The step a drum lane is on at its own clock's raw count. `main` = where the
// Act would be at that count. A lane with its own length keeps the plain
// directions: a path or a rule about the Act's steps says nothing about it.
inline int laneStepAt (const Act& act, const DrumLane& lane, int laneRaw, const StepPos& main)
{
    const int len = laneLength (act, lane);
    if (holdActive (act) && len != actLength (act))
    {
        const int g = len % gridSplitOf (act) == 0 ? gridSplitOf (act) : 1;
        const int whole = floorDiv (laneRaw, g);
        return g * ((act.holdFrom + wrapInto (whole - act.holdFrom, act.holdLen)) % (len / g)) + (laneRaw - whole * g);
    }
    if (len == actLength (act))
        return holdActive (act) ? main.step : turnedLaneStep (act, lane, main.step, len, juce::jmax (0, main.pass + act.passBase));
    const int g = len % gridSplitOf (act) == 0 ? gridSplitOf (act) : 1;
    const int whole = floorDiv (laneRaw, g);
    const int step = g * applyTransportMode (whole, len / g, act.transportMode) + (laneRaw - whole * g);
    if (act.reverseLive) return len - 1 - step;
    return turnedLaneStep (act, lane, step, len, juce::jmax (0, floorDiv (laneRaw, len) + act.passBase));
}

inline int laneStepAt (const Act& act, const DrumLane& lane, int laneRaw)
{ return laneStepAt (act, lane, laneRaw, stepPosAt (act, laneRaw, actLength (act))); }

struct LaneStepGroup
{
    int          stepIdx  = 0;
    juce::uint32 laneMask = 0;
    float        swing    = 0.0f;   // swing amount these lanes play with
};

// Groups the lanes of `act` that run on `clock` by the step each one plays
// at that clock's raw counter `raw`. Fills `out` and returns the group count
// (0..17). A non-polymetric Act always yields exactly one group on the unity
// clock, { mapped Act step, kAllLanesMask }, and none on any other clock.
// Orphan notes (no lane) only ever ride the unity clock.
// Allocation-free: safe on the audio thread.
inline int laneStepGroups (const Act& act, int raw,
                           LaneStepGroup (&out)[kMaxDrumLanes + 1],
                           LaneClock clock = {})
{
    const int al       = actLength (act);
    const auto main    = stepPosAt (act, raw, rhythmLength (act));
    const int mainStep = main.step;
    const bool held    = main.offset > 0;    // a long step is still going: nothing starts
    if (! actIsPolymetric (act))
    {
        if (! clock.isUnity() || held) return 0;
        out[0] = { mainStep, kAllLanesMask, juce::jlimit (0.0f, 1.0f, act.microTiming) };
        return 1;
    }

    int count = 0;
    // Lanes share a group only when they play the same step with the same
    // swing: each group is one fire time.
    auto addToGroup = [&] (int step, int bit, float swing)
    {
        for (int g = 0; g < count; ++g)
            if (out[g].stepIdx == step && std::abs (out[g].swing - swing) < 1.0e-4f)
            { out[g].laneMask |= (1u << bit); return; }
        out[count++] = { step, 1u << bit, swing };
    };

    // Orphan notes first, so group 0 of the unity clock is always the
    // Act-length (primary) step.
    if (clock.isUnity() && ! held)
        addToGroup (mainStep, kOrphanLaneBit, juce::jlimit (0.0f, 1.0f, act.microTiming));
    const int n = juce::jmin (kMaxDrumLanes, (int) act.drum.lanes.size());
    for (int i = 0; i < n; ++i)
    {
        const auto& lane = act.drum.lanes[(size_t) i];
        if (laneRate (lane) != clock) continue;
        const int len  = laneLength (act, lane);
        if (len == al && held) continue;
        const int step = laneStepAt (act, lane, raw, main);
        addToGroup (step, i, laneSwing (act, lane));
    }
    return count;
}

// ---------------------------------------------------------------------------
// Swing offset for a given step index
// ---------------------------------------------------------------------------
//
// Returns an offset (in ppq) to add to a raw step boundary, or 0 if no swing
// is applied. Classic swing: odd-numbered 1/16 steps shift LATER by up to
// half a step (stepPpq * 0.5). `amount` is 0..1 — 0 = straight, 1 = full
// triplet-style swing.
inline double swingOffsetPpq (int stepIdx, double stepPpq, float amount)
{
    if (amount <= 0.0f) return 0.0;
    if ((stepIdx & 1) == 0) return 0.0;       // only odd steps swing
    return juce::jlimit (0.0f, 1.0f, amount) * 0.5 * stepPpq;
}

// Swing on a grid that may have been split: the original steps swing as they
// did, and the steps in between slide along with them.
inline double actSwingPpq (const Act& act, int raw, double stepPpq, float amount)
{
    const int g = gridSplitOf (act);
    if (g == 1) return swingOffsetPpq (raw, stepPpq, amount);
    const int    whole = floorDiv (raw, g);
    const double from  = swingOffsetPpq (whole,     stepPpq * g, amount);
    const double to    = swingOffsetPpq (whole + 1, stepPpq * g, amount);
    return from + (to - from) * (double) (raw - whole * g) / g;
}

// ---------------------------------------------------------------------------
// Snap a MIDI pitch to the nearest in-scale pitch (used by Arp scale filter)
// ---------------------------------------------------------------------------
inline int snapPitchToScale (int pitch, Scale scale, int key)
{
    if (scale == Scale::Chromatic) return juce::jlimit (0, 127, pitch);
    const auto def = scaleDefinition (scale);
    const int* steps = def.steps;
    const int  count = def.count;

    int rel = pitch - key;
    int oct = rel / 12;
    int semiInOct = ((rel % 12) + 12) % 12;

    int best = steps[0], bestDist = 12;
    for (int i = 0; i < count; ++i)
    {
        int d = std::abs (semiInOct - steps[i]);
        if (d < bestDist) { bestDist = d; best = steps[i]; }
    }
    return juce::jlimit (0, 127, oct * 12 + best + key);
}

// ---------------------------------------------------------------------------
// P-lock well-known parameter IDs + value application
// ---------------------------------------------------------------------------
//
// A PLock is a per-step (or per-Block-cell, per-Song-cell) override. For v0.2
// we recognise a small set of param IDs that the sequencer consumes directly
// at firing time. Anything else is a no-op (reserved for future parameter
// automation via APVTS).
// (ids: near the top of this file)

struct PLockResolved
{
    bool  overrideStrum    = false;
    float strum            = 0.0f;
    int   channel          = 0;        // 0 = not locked
    int   program          = -1;       // -1 = not locked
    float chance           = -1.0f;
    float swing            = -1.0f;
    bool  overrideVelocity = false;
    float velocity         = 0.0f;
    bool  overrideGate     = false;
    float gate             = 0.0f;
    int   transposeSemis   = 0;
    int   transposeDegrees = 0;      // stays in the Act's scale (pitched modes)
    bool  overrideRatchet  = false;
    int   ratchet          = 1;
    int   newKey           = -1;     // -1 = no change
    int   newScale         = -1;
    int   lanesOff         = 0;
    float density          = 0.0f;
    float level            = 1.0f;
    float scene            = -1.0f;
};

inline PLockResolved resolvePLocks (const std::vector<PLock>& locks)
{
    PLockResolved r;
    for (const auto& pl : locks)
    {
        if (pl.paramID == plock_id::velocity)
        {
            r.overrideVelocity = true;
            r.velocity         = juce::jlimit (0.0f, 1.0f, pl.value);
        }
        else if (pl.paramID == plock_id::gate)
        {
            r.overrideGate     = true;
            r.gate             = juce::jlimit (0.05f, 1.0f, pl.value);
        }
        else if (pl.paramID == plock_id::transpose)
        {
            r.transposeSemis  += (int) std::round (pl.value);
        }
        else if (pl.paramID == plock_id::octave)
        {
            r.transposeSemis  += 12 * (int) std::round (pl.value);
        }
        else if (pl.paramID == plock_id::degree)
        {
            r.transposeDegrees += (int) std::round (pl.value);
        }
        else if (pl.paramID == plock_id::strum)   { r.overrideStrum = true; r.strum = juce::jlimit (-1.0f, 1.0f, pl.value); }
        else if (pl.paramID == plock_id::channel) r.channel = juce::jlimit (1, 16, (int) std::round (pl.value));
        else if (pl.paramID == plock_id::program) r.program = juce::jlimit (0, 127, (int) std::round (pl.value));
        else if (pl.paramID == plock_id::chance)  r.chance  = juce::jlimit (0.0f, 1.0f, pl.value);
        else if (pl.paramID == plock_id::swing)   r.swing   = juce::jlimit (0.0f, 1.0f, pl.value);
        else if (pl.paramID == plock_id::key)     r.newKey   = juce::jlimit (0, 11, (int) std::round (pl.value));
        else if (pl.paramID == plock_id::scale)   r.newScale = (int) scaleFromInt ((int) std::round (pl.value));
        else if (pl.paramID == plock_id::lanesOff) r.lanesOff = (int) std::round (pl.value) & 0xFFFF;
        else if (pl.paramID == plock_id::density)  r.density  = juce::jlimit (-1.0f, 1.0f, pl.value);
        else if (pl.paramID == plock_id::level)    r.level    = juce::jlimit (0.0f, 2.0f, pl.value);
        else if (pl.paramID == plock_id::scene)    r.scene    = juce::jlimit (0.0f, 1.0f, pl.value);
        else if (pl.paramID == plock_id::ratchet)
        {
            r.overrideRatchet  = true;
            r.ratchet          = juce::jlimit (1, 8, (int) std::round (pl.value));
        }
    }
    return r;
}

// Outer-layer (Block-cell / Song-cell) locks onto step-level ones: outer
// overrides win, transposes add up.
inline PLockResolved mergeLocks (PLockResolved inner, const PLockResolved& outer)
{
    if (outer.overrideVelocity) { inner.overrideVelocity = true; inner.velocity = outer.velocity; }
    if (outer.overrideGate)     { inner.overrideGate     = true; inner.gate     = outer.gate;     }
    if (outer.overrideRatchet)  { inner.overrideRatchet  = true; inner.ratchet  = outer.ratchet;  }
    if (outer.overrideStrum)    { inner.overrideStrum    = true; inner.strum    = outer.strum;    }
    if (outer.channel > 0)      inner.channel = outer.channel;
    if (outer.program >= 0)     inner.program = outer.program;
    if (outer.chance >= 0.0f)   inner.chance  = outer.chance;
    if (outer.swing >= 0.0f)    inner.swing   = outer.swing;
    if (outer.newKey >= 0)      inner.newKey   = outer.newKey;
    if (outer.newScale >= 0)    inner.newScale = outer.newScale;
    if (outer.scene >= 0.0f)    inner.scene    = outer.scene;
    inner.lanesOff |= outer.lanesOff;
    inner.density   = juce::jlimit (-1.0f, 1.0f, inner.density + outer.density);
    inner.level    *= outer.level;
    inner.transposeSemis   += outer.transposeSemis;
    inner.transposeDegrees += outer.transposeDegrees;
    return inner;
}

} // namespace gridtheory
