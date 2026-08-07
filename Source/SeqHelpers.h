// SeqHelpers.h
//
// Small pure-function helpers used by the Sequencer. Pulled out of Sequencer.cpp
// so they can also be exercised by unit tests without dragging in JUCE audio.

#pragma once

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
}

struct PLockResolved
{
    bool  overrideVelocity = false;
    float velocity         = 0.0f;
    bool  overrideGate     = false;
    float gate             = 0.0f;
    int   transposeSemis   = 0;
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
        else if (pl.paramID == plock_id::ratchet)
        {
            r.overrideRatchet  = true;
            r.ratchet          = juce::jlimit (1, 8, (int) std::round (pl.value));
        }
    }
    return r;
}

} // namespace gridtheory
