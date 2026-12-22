// Motion.h
//
// Where a playhead goes, beyond the four plain directions: the extra
// directions, a path drawn by hand, turning by a few steps every pass, rules
// that act every N passes, the step swaps of Drift, and the held loop.
//
// Timing and content are kept apart. The step the transport is on decides how
// long to stay (steps can be long, or skipped); everything here only decides
// WHICH step's notes are heard there. So uneven steps keep their timing under
// any path, and a pass is always as long as it was.
//
// All of it counts the pattern's original steps (Act::gridSplit), is a pure
// function of the Act and a pass number, and allocates nothing.

#pragma once

#include "GridTheoryTypes.h"
#include "ChanceHash.h"
#include <array>
#include <numeric>

namespace gridtheory
{

constexpr int kMaxPassSlots = 128;       // PingPong over 64 steps takes 126

struct DirectionName { TransportMode mode; const char* label; };
constexpr DirectionName kDirections[] = {
    { TransportMode::Forward,      "Forward" },
    { TransportMode::Reverse,      "Reverse" },
    { TransportMode::PingPong,     "Ping-pong" },
    { TransportMode::PendulumEnds, "Ping-pong, ends twice" },
    { TransportMode::Drunk,        "Drunk walk" },
    { TransportMode::Random,       "Shuffle (every step once)" },
    { TransportMode::RandomPages,  "Shuffled pages" },
    { TransportMode::RandomFree,   "Random (never the same step twice running)" },
};

inline int wrapInto (int x, int n) { n = juce::jmax (1, n); return ((x % n) + n) % n; }

inline juce::uint32 motionHash (int pass, int i, int salt)
{
    return (juce::uint32) (chanceMix (((juce::uint64) (juce::uint32) pass << 32)
                                      ^ ((juce::uint64) (juce::uint32) i << 8) ^ (juce::uint64) salt) >> 32);
}

// The modes that came after the first four. Each is worked out a pass at a
// time and takes as long as going forward.
inline bool isPassMode (TransportMode m) { return (int) m > (int) TransportMode::Random; }

inline void fillPassMode (TransportMode mode, int pass, int n, int* out)
{
    n = juce::jlimit (1, kMaxPassSlots, n);
    switch (mode)
    {
        case TransportMode::PendulumEnds:
            for (int i = 0; i < n; ++i) out[i] = wrapInto (pass, 2) == 0 ? i : n - 1 - i;
            return;

        case TransportMode::Drunk:
        {
            // Mostly onwards, sometimes back, sometimes standing still.
            static constexpr int moves[4] = { 1, 1, -1, 0 };
            int x = 0;
            for (int i = 0; i < n; ++i)
            {
                out[i] = x;
                x += moves[motionHash (pass, i, 11) & 3u];
                if (x < 0)  x = juce::jmin (1, n - 1);
                if (x >= n) x = juce::jmax (0, n - 2);
            }
            return;
        }

        case TransportMode::RandomPages:
        {
            const int size  = n > 16 ? 16 : 4;
            const int pages = (n + size - 1) / size;
            int order[32];
            for (int i = 0; i < pages; ++i) order[i] = i;
            for (int i = pages - 1; i > 0; --i) std::swap (order[i], order[(int) (motionHash (pass, i, 12) % (juce::uint32) (i + 1))]);
            int at = 0;
            for (int p = 0; p < pages; ++p)
                for (int k = 0; k < size && order[p] * size + k < n; ++k)
                    out[at++] = order[p] * size + k;
            return;
        }

        case TransportMode::RandomFree:
        {
            if (n < 3) { for (int i = 0; i < n; ++i) out[i] = i; return; }
            auto first = [n] (int p) { return (int) (motionHash (p, 0, 13) % (juce::uint32) n); };
            out[0] = first (pass);
            for (int i = 1; i < n; ++i)
                out[i] = (out[i - 1] + 1 + (int) (motionHash (pass, i, 13) % (juce::uint32) (n - 1))) % n;
            // The last one must not be what the next pass opens with either.
            const int next = first (pass + 1);
            while (out[n - 1] == next || out[n - 1] == out[n - 2]) out[n - 1] = (out[n - 1] + 1) % n;
            return;
        }

        case TransportMode::Forward: case TransportMode::Reverse:
        case TransportMode::PingPong: case TransportMode::Random:
            break;
    }
    for (int i = 0; i < n; ++i) out[i] = i;
}

// ---------------------------------------------------------------------------
// Rules
// ---------------------------------------------------------------------------

inline bool ruleActive (const PassRule& r, int pass)
{ return r.every > 0 && wrapInto (pass, r.every) == r.every - 1; }

// The slots [from, to) of an n-slot pass a rule works on.
inline void ruleRange (const PassRule& r, int n, int& from, int& to)
{
    to = n;
    const int parts = r.where == PassWhere::Half ? 2 : r.where == PassWhere::Quarter ? 4 : r.where == PassWhere::Eighth ? 8 : 1;
    from = n - juce::jmax (1, n / parts);
}

inline bool ruleMovesSteps (PassAction a)
{ return a == PassAction::Backwards || a == PassAction::Stutter || a == PassAction::Shuffle; }

inline int ruleSlot (const PassRule& r, int slot, int n, int pass)
{
    int from, to;
    ruleRange (r, n, from, to);
    if (slot < from) return slot;
    const int len = to - from;
    switch (r.action)
    {
        case PassAction::Backwards: return from + to - 1 - slot;
        case PassAction::Stutter:   return from + (slot - from) % juce::jlimit (1, 4, len / 4);
        case PassAction::Shuffle:
        {
            int perm[kMaxPassSlots];
            for (int i = 0; i < len; ++i) perm[i] = i;
            for (int i = len - 1; i > 0; --i) std::swap (perm[i], perm[(int) (motionHash (pass, i, 14) % (juce::uint32) (i + 1))]);
            return from + perm[slot - from];
        }
        case PassAction::Silence: case PassAction::OctaveUp: case PassAction::OctaveDown:
        case PassAction::FifthUp: case PassAction::DoubleHits: break;
    }
    return slot;
}

// ---------------------------------------------------------------------------
// Drift
// ---------------------------------------------------------------------------

inline float driftOf (const Act& act)
{ return juce::jlimit (0.0f, 1.0f, act.motion.drift + act.driftLive); }

// A slow wander in -1..1 for one thing (`key`) over the passes. It starts at
// 0, which is how a drifting pattern starts as written.
inline float driftNoise (juce::uint32 seed, int key, int pass, int salt)
{
    constexpr int kSpan = 3;             // passes from one place to the next
    pass = juce::jmax (0, pass);
    auto at = [&] (int k) { return k <= 0 ? 0.0f : 2.0f * chanceUnit (chanceKey (seed, k, key, 0, 0, salt)) - 1.0f; };
    const int k = pass / kSpan;
    const float x = (float) (pass % kSpan) / (float) kSpan;
    return at (k) + (at (k + 1) - at (k)) * x;
}

// Two neighbouring steps trade places now and then. The first two never do:
// they are what keeps the pattern recognisable.
inline int driftStep (const Act& act, int step, int steps, int pass)
{
    const float d = driftOf (act);
    if (d <= 0.0f || step < 2 || (step ^ 1) >= steps) return step;
    return driftNoise (act.motion.driftSeed, step / 2, pass, 21) > 1.1f - 0.75f * d ? step ^ 1 : step;
}

// ---------------------------------------------------------------------------
// One pass
// ---------------------------------------------------------------------------

// The direction that decides the timing.
inline TransportMode timingMode (const Act& act)
{
    return act.motion.pathOn || isPassMode (act.transportMode) ? TransportMode::Forward : act.transportMode;
}

inline bool holdActive (const Act& act) { return act.holdLen > 0; }

// Does anything here change which steps are heard?
inline bool movesSteps (const Act& act)
{
    const auto& m = act.motion;
    if (m.pathOn || m.turn != 0 || isPassMode (act.transportMode) || holdActive (act) || act.reverseLive || driftOf (act) > 0.0f) return true;
    for (const auto& r : m.rules) if (r.every > 0 && ruleMovesSteps (r.action)) return true;
    return false;
}

// Turning and drifting, for one step (what Keep writes into the pattern).
inline int turnedStep (const Act& act, int step, int steps, int pass)
{
    if (act.motion.turn != 0) step = wrapInto (step - act.motion.turn * wrapInto (pass, steps), steps);
    return driftStep (act, step, steps, pass);
}

// Rewrites `order`, the steps a plain playhead plays in pass `pass`, into the
// ones that are heard. slots = how many there are, steps = the loop's length.
inline void movePass (const Act& act, int pass, int slots, int steps, bool reverse, int* order)
{
    const auto& m = act.motion;
    const int heard = juce::jmax (0, pass + act.passBase);     // times round since playback started

    // What there would be without rules.
    int plain[kMaxPassSlots];
    slots = juce::jlimit (1, kMaxPassSlots, slots);
    if (m.pathOn)
        for (int i = 0; i < slots; ++i)
        {
            const int to = m.path[(size_t) juce::jmin (63, i)];
            plain[i] = to >= 0 ? juce::jmin (to, steps - 1) : i;
        }
    else if (isPassMode (act.transportMode))
        fillPassMode (act.transportMode, heard, slots, plain);
    else
        for (int i = 0; i < slots; ++i) plain[i] = order[i];

    const bool mirror = reverse && timingMode (act) != act.transportMode;   // otherwise already done
    const bool mirrorPath = reverse && m.pathOn && act.transportMode == TransportMode::Forward;
    for (int i = 0; i < slots; ++i)
    {
        int slot = i;
        for (const auto& r : m.rules)
            if (ruleActive (r, heard) && ruleMovesSteps (r.action)) slot = ruleSlot (r, slot, slots, heard);
        int s = plain[slot];
        if (mirror || mirrorPath) s = steps - 1 - s;
        s = turnedStep (act, juce::jlimit (0, steps - 1, s), steps, heard);
        if (act.reverseLive) s = steps - 1 - s;
        if (holdActive (act))
        {
            const int from = juce::jlimit (0, steps - 1, (int) act.holdFrom);
            const int len  = juce::jlimit (1, steps - from, (int) act.holdLen);
            s = from + wrapInto (pass * slots + i - from, len);
        }
        order[i] = s;
    }
}

// Passes until all of it comes round again. Drift never does.
inline int motionCycle (const Act& act, int steps)
{
    const auto& m = act.motion;
    int n = ! m.pathOn && act.transportMode == TransportMode::PendulumEnds ? 2 : 1;
    if (const int t = wrapInto (m.turn, steps); t != 0) n = std::lcm (n, steps / std::gcd (steps, t));
    for (const auto& r : m.rules) if (r.every > 0) n = std::lcm (n, juce::jlimit (1, 16, r.every));
    return n;
}

} // namespace gridtheory
