// SeqHelpersTests.cpp
//
// Tiny standalone test binary for pure-function helpers in SeqHelpers.h.
// Run with `cmake --build build --target GridTheoryTests && ./build/.../GridTheoryTests`.
// Exits non-zero on any failure. No JUCE App needed; we just need juce_core
// for juce::Random and juce::jlimit.

#define JUCE_STANDALONE_APPLICATION 1

#include <juce_core/juce_core.h>
#include <iostream>
#include <cmath>

#include "../Source/GridTheoryTypes.h"
#include "../Source/SeqHelpers.h"

static int failures = 0;

#define REQUIRE(cond) do { \
    if (! (cond)) { \
        ++failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " << #cond << "\n"; \
    } \
} while (0)

#define REQUIRE_EQ(a, b) do { \
    auto _a = (a); auto _b = (b); \
    if (! (_a == _b)) { \
        ++failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ \
                  << "  " << #a << " != " << #b \
                  << "  (got " << _a << " vs " << _b << ")\n"; \
    } \
} while (0)

using namespace gridtheory;

// ---------------------------------------------------------------------------
// applyTransportMode
// ---------------------------------------------------------------------------
static void test_transport_forward()
{
    for (int i = 0; i < 32; ++i)
        REQUIRE_EQ (applyTransportMode (i, 16, TransportMode::Forward), i % 16);
}

static void test_transport_reverse()
{
    // Length 16: step 0 -> 15, step 1 -> 14, ...
    REQUIRE_EQ (applyTransportMode (0,  16, TransportMode::Reverse), 15);
    REQUIRE_EQ (applyTransportMode (1,  16, TransportMode::Reverse), 14);
    REQUIRE_EQ (applyTransportMode (15, 16, TransportMode::Reverse), 0);
    REQUIRE_EQ (applyTransportMode (16, 16, TransportMode::Reverse), 15);  // wraps
}

static void test_transport_pingpong()
{
    // Length 4: 0,1,2,3,2,1,0,1,2,3,2,1,... (period = 6)
    int expected[] = { 0, 1, 2, 3, 2, 1, 0, 1, 2, 3, 2, 1 };
    for (int i = 0; i < 12; ++i)
        REQUIRE_EQ (applyTransportMode (i, 4, TransportMode::PingPong), expected[i]);
}

static void test_transport_random_stable_within_cycle()
{
    // Within a single cycle (0..len-1) the mapping is a permutation — each
    // raw index maps to a unique result.
    const int len = 8;
    bool hit[len] = {};
    for (int i = 0; i < len; ++i)
    {
        int m = applyTransportMode (i, len, TransportMode::Random);
        REQUIRE (m >= 0 && m < len);
        REQUIRE (! hit[m]);
        hit[m] = true;
    }
}

// ---------------------------------------------------------------------------
// applyVelocityCurve
// ---------------------------------------------------------------------------
static void test_velocity_linear()
{
    juce::Random r (42);
    REQUIRE_EQ (applyVelocityCurve (0.0f, 0, VelocityCurve::Linear, 0.0f, r), 0.0f);
    REQUIRE_EQ (applyVelocityCurve (1.0f, 0, VelocityCurve::Linear, 0.0f, r), 1.0f);
    REQUIRE_EQ (applyVelocityCurve (0.5f, 0, VelocityCurve::Linear, 0.0f, r), 0.5f);
}

static void test_velocity_soft_lifts_quiet()
{
    juce::Random r (42);
    float v = applyVelocityCurve (0.25f, 0, VelocityCurve::Soft, 0.0f, r);
    REQUIRE (v > 0.25f);   // soft lifts quiet notes (sqrt(0.25) = 0.5)
}

static void test_velocity_hard_pushes_quiet_down()
{
    juce::Random r (42);
    float v = applyVelocityCurve (0.5f, 0, VelocityCurve::Hard, 0.0f, r);
    REQUIRE (v < 0.5f);     // hard squares it (0.25)
}

static void test_velocity_jitter_bounded()
{
    juce::Random r (1);
    for (int i = 0; i < 200; ++i)
    {
        float v = applyVelocityCurve (0.5f, i, VelocityCurve::Linear, 1.0f, r);
        REQUIRE (v >= 0.0f && v <= 1.0f);
    }
}

// ---------------------------------------------------------------------------
// swingOffsetPpq
// ---------------------------------------------------------------------------
static void test_swing_straight_is_zero()
{
    REQUIRE_EQ (swingOffsetPpq (0, 0.25, 0.0f), 0.0);
    REQUIRE_EQ (swingOffsetPpq (1, 0.25, 0.0f), 0.0);
}

static void test_swing_even_steps_unaffected()
{
    REQUIRE_EQ (swingOffsetPpq (0, 0.25, 1.0f), 0.0);
    REQUIRE_EQ (swingOffsetPpq (2, 0.25, 1.0f), 0.0);
}

static void test_swing_odd_steps_shift_later()
{
    double off = swingOffsetPpq (1, 0.25, 1.0f);
    REQUIRE (off > 0.0);
    REQUIRE_EQ (off, 0.125);   // 0.5 * 0.25
}

// ---------------------------------------------------------------------------
// snapPitchToScale
// ---------------------------------------------------------------------------
static void test_snap_chromatic_passthrough()
{
    REQUIRE_EQ (snapPitchToScale (61, Scale::Chromatic, 0), 61);
}

static void test_snap_to_c_major()
{
    // C major = C D E F G A B (0 2 4 5 7 9 11 semitones from C).
    // C#4 (61) should snap to C4 (60) or D4 (62) — closer to D4? Both distance 1.
    // We pick the FIRST-seen closest in the iteration order; for Major that's C (0).
    int s = snapPitchToScale (61, Scale::Major, 0);
    REQUIRE (s == 60 || s == 62);
    // D4 (62) stays D4.
    REQUIRE_EQ (snapPitchToScale (62, Scale::Major, 0), 62);
    // A#4 (70) should snap to A4 (69) or B4 (71). First-found is A.
    int t = snapPitchToScale (70, Scale::Major, 0);
    REQUIRE (t == 69 || t == 71);
}

// ---------------------------------------------------------------------------
// P-lock resolution
// ---------------------------------------------------------------------------
static void test_plock_velocity_override()
{
    std::vector<PLock> locks;
    locks.push_back ({ plock_id::velocity, 0.33f });
    auto r = resolvePLocks (locks);
    REQUIRE (r.overrideVelocity);
    REQUIRE (std::abs (r.velocity - 0.33f) < 0.001f);
}

static void test_plock_transpose_accumulates()
{
    std::vector<PLock> locks;
    locks.push_back ({ plock_id::transpose, 5.0f });
    locks.push_back ({ plock_id::octave,    1.0f });
    auto r = resolvePLocks (locks);
    REQUIRE_EQ (r.transposeSemis, 5 + 12);
}

int main()
{
    test_transport_forward();
    test_transport_reverse();
    test_transport_pingpong();
    test_transport_random_stable_within_cycle();
    test_velocity_linear();
    test_velocity_soft_lifts_quiet();
    test_velocity_hard_pushes_quiet_down();
    test_velocity_jitter_bounded();
    test_swing_straight_is_zero();
    test_swing_even_steps_unaffected();
    test_swing_odd_steps_shift_later();
    test_snap_chromatic_passthrough();
    test_snap_to_c_major();
    test_plock_velocity_override();
    test_plock_transpose_accumulates();

    if (failures > 0)
    {
        std::cerr << "\n" << failures << " failures\n";
        return 1;
    }
    std::cout << "all tests passed\n";
    return 0;
}
