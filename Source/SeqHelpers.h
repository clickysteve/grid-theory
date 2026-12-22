// SeqHelpers.h
//
// Small pure-function helpers used by the Sequencer. Pulled out of Sequencer.cpp
// so they can also be exercised by unit tests without dragging in JUCE audio.

#pragma once

#include <numeric>

#include "GridTheoryTypes.h"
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
    if (g == 1 || length % g != 0) return applyTransportMode (raw, length, act.transportMode);
    const int whole = floorDiv (raw, g);
    return g * applyTransportMode (whole, length / g, act.transportMode) + (raw - whole * g);
}

// The original step a grid step belongs to (velocity curves accent these).
inline int accentStep (const Act& act, int step) { return step / gridSplitOf (act); }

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
            || laneHasOwnSwing (act, lane))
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
    const int mainStep = actTransport (act, raw, rhythmLength (act));
    if (! actIsPolymetric (act))
    {
        if (! clock.isUnity()) return 0;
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
    if (clock.isUnity())
        addToGroup (mainStep, kOrphanLaneBit, juce::jlimit (0.0f, 1.0f, act.microTiming));
    const int n = juce::jmin (kMaxDrumLanes, (int) act.drum.lanes.size());
    for (int i = 0; i < n; ++i)
    {
        const auto& lane = act.drum.lanes[(size_t) i];
        if (laneRate (lane) != clock) continue;
        const int len  = laneLength (act, lane);
        const int step = (len == al) ? mainStep
                                     : actTransport (act, raw, len);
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
    const int* steps;
    int count;
    switch (scale)
    {
        case Scale::Chromatic:       return juce::jlimit (0, 127, pitch);
        default: break;
    }
    // Fall back to scaleDefinition if defined — but we want to avoid pulling in
    // ScaleUtil.h here to keep this header lean. Open-coded Major-pattern table:
    // instead callers should pass the pre-fetched scale degrees. For simplicity
    // we implement snap using the user's scale by walking semitone offsets.
    static constexpr int major          [] = { 0, 2, 4, 5, 7, 9, 11 };
    static constexpr int naturalMinor   [] = { 0, 2, 3, 5, 7, 8, 10 };
    static constexpr int harmonicMinor  [] = { 0, 2, 3, 5, 7, 8, 11 };
    static constexpr int melodicMinor   [] = { 0, 2, 3, 5, 7, 9, 11 };
    static constexpr int dorian         [] = { 0, 2, 3, 5, 7, 9, 10 };
    static constexpr int phrygian       [] = { 0, 1, 3, 5, 7, 8, 10 };
    static constexpr int lydian         [] = { 0, 2, 4, 6, 7, 9, 11 };
    static constexpr int mixolydian     [] = { 0, 2, 4, 5, 7, 9, 10 };
    static constexpr int locrian        [] = { 0, 1, 3, 5, 6, 8, 10 };
    static constexpr int pentatonicMaj  [] = { 0, 2, 4, 7, 9 };
    static constexpr int pentatonicMin  [] = { 0, 3, 5, 7, 10 };
    static constexpr int blues          [] = { 0, 3, 5, 6, 7, 10 };

    switch (scale)
    {
        case Scale::Major:           steps = major;          count = 7; break;
        case Scale::NaturalMinor:    steps = naturalMinor;   count = 7; break;
        case Scale::HarmonicMinor:   steps = harmonicMinor;  count = 7; break;
        case Scale::MelodicMinor:    steps = melodicMinor;   count = 7; break;
        case Scale::Dorian:          steps = dorian;         count = 7; break;
        case Scale::Phrygian:        steps = phrygian;       count = 7; break;
        case Scale::Lydian:          steps = lydian;         count = 7; break;
        case Scale::Mixolydian:      steps = mixolydian;     count = 7; break;
        case Scale::Locrian:         steps = locrian;        count = 7; break;
        case Scale::PentatonicMajor: steps = pentatonicMaj;  count = 5; break;
        case Scale::PentatonicMinor: steps = pentatonicMin;  count = 5; break;
        case Scale::Blues:           steps = blues;          count = 6; break;
        default:                     return juce::jlimit (0, 127, pitch);
    }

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
namespace plock_id
{
    constexpr const char* velocity  = "velocity";   // override: absolute 0..1
    constexpr const char* gate      = "gate";       // override: absolute 0..1
    constexpr const char* transpose = "transpose";  // offset: semis, added
    constexpr const char* octave    = "octave";     // offset: semis * 12
    constexpr const char* ratchet   = "ratchet";    // override: 1..8
    constexpr const char* degree    = "degree";     // offset: steps of the Act's scale, added
}

struct PLockResolved
{
    bool  overrideVelocity = false;
    float velocity         = 0.0f;
    bool  overrideGate     = false;
    float gate             = 0.0f;
    int   transposeSemis   = 0;
    int   transposeDegrees = 0;      // stays in the Act's scale (pitched modes)
    bool  overrideRatchet  = false;
    int   ratchet          = 1;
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
    inner.transposeSemis   += outer.transposeSemis;
    inner.transposeDegrees += outer.transposeDegrees;
    return inner;
}

} // namespace gridtheory
