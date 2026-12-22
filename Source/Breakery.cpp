// Breakery.cpp: see Breakery.h. A port of The Breakery's GROOVE engine
// (src/engine/foundation.ts, support.ts, phrase.ts, chop.ts, toms.ts and
// performance.ts in https://github.com/clickysteve/the-breakery, Copyright (c)
// 2026 The Breakery contributors, MIT licence), cut down to what a MIDI grid
// can play: no samples, no swing or millisecond timing, no hand-edit layer.

#include "Breakery.h"
#include "SeqHelpers.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace gridtheory
{

namespace
{
    constexpr int kSteps = 16;
    constexpr int kTps   = 12;   // ticks per sixteenth: 6 = a 32nd, 4 = a triplet

    enum class Role
    {
        Backbeat, Displaced, ExtraSnare, Downbeat, Kick, Pickup, Syncopated, Floor,
        Time, Lift, Ghost, Drag, Perc, Fill, Roll, Chop, Crash, Tom
    };

    struct Hit
    {
        BrkCat cat;
        int    step;
        int    sub;
        float  level;
        Role   role;
    };
    using Hits = std::vector<Hit>;

    inline float clampf (float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
    inline float lerp (float a, float b, float t)     { return a + (b - a) * t; }

    // ------------------------------------------------------------------ RNG
    // The Breakery's generator: Mulberry32 behind a SplitMix-style mix, one
    // independent stream per purpose, named by an FNV-1a hash.
    juce::uint32 hashName (const char* s)
    {
        juce::uint32 h = 0x811c9dc5u;
        for (; *s != 0; ++s) { h ^= (juce::uint8) *s; h *= 0x01000193u; }
        return h;
    }

    juce::uint32 mix (juce::uint32 x)
    {
        x += 0x9e3779b9u;
        x = (x ^ (x >> 16)) * 0x85ebca6bu;
        x = (x ^ (x >> 13)) * 0xc2b2ae35u;
        return x ^ (x >> 16);
    }

    struct Rng
    {
        juce::uint32 a;
        Rng (juce::uint32 seed, const char* name) : a (mix (mix (seed ^ hashName (name)))) {}

        double next()
        {
            a += 0x6d2b79f5u;
            juce::uint32 t = a;
            t = (t ^ (t >> 15)) * (t | 1u);
            t ^= t + (t ^ (t >> 7)) * (t | 61u);
            return (double) (t ^ (t >> 14)) / 4294967296.0;
        }
        int   below (int n)                { return n <= 1 ? 0 : juce::jmin (n - 1, (int) (next() * n)); }
        float range (float lo, float hi)   { return lo + (float) next() * (hi - lo); }
        bool  chance (float p)             { return next() < (double) p; }

        int weighted (const float* w, int n)
        {
            double total = 0.0;
            for (int i = 0; i < n; ++i) total += juce::jmax (0.0f, w[i]);
            if (total <= 0.0) return -1;
            double r = next() * total;
            for (int i = 0; i < n; ++i)
            {
                r -= juce::jmax (0.0f, w[i]);
                if (r < 0.0) return i;
            }
            for (int i = n; i-- > 0;) if (w[i] > 0.0f) return i;
            return -1;
        }
        template <size_t N> int weighted (const std::array<float, N>& w) { return weighted (w.data(), (int) N); }

        double gauss()
        {
            const double u = juce::jmax (1.0e-12, next());
            const double v = next();
            return std::sqrt (-2.0 * std::log (u)) * std::cos (2.0 * juce::MathConstants<double>::pi * v);
        }
    };

    // ------------------------------------------------------------------ metre
    constexpr int kMetric[16] = { 0, -4, -3, -4, -2, -4, -3, -4, -1, -4, -3, -4, -2, -4, -3, -4 };

    int syncopation (const std::array<bool, 16>& on)
    {
        int idx[16], n = 0;
        for (int i = 0; i < 16; ++i) if (on[(size_t) i]) idx[n++] = i;
        if (n == 0) return 0;
        int total = 0;
        for (int k = 0; k < n; ++k)
        {
            const int i = idx[k], j = (k + 1 < n) ? idx[k + 1] : idx[0] + 16;
            int rest = -100;
            for (int p = i + 1; p < j; ++p) rest = juce::jmax (rest, kMetric[p % 16]);
            if (rest > kMetric[i]) total += rest - kMetric[i];
        }
        return total;
    }

    std::array<bool, 16> euclid (int k, int n, int rotate)
    {
        std::array<bool, 16> out {};
        if (k <= 0 || n <= 0) return out;
        const int kk = juce::jmin (k, n);
        for (int i = 0; i < n; ++i)
        {
            const bool on = (i == 0) || (int) std::floor ((double) (i * kk) / n) != (int) std::floor ((double) ((i - 1) * kk) / n);
            if (on) out[(size_t) ((((i + rotate) % n) + n) % n)] = true;
        }
        return out;
    }

    // ------------------------------------------------------------------ recipes
    enum FillKind { FRun, FDisplace, FDrop, FStutter, FChop, FRoll, kNumFillKinds };
    enum Cycle { CBeats, COffbeats, CAlternate, CBackbeat, CTresillo, kNumCycles };
    enum TomFig { TDescend, TAscend, TAlternate, TAnswer, TLinear, kNumTomFigs };

    struct Recipe
    {
        const char* name;
        const char* blurb;
        // control defaults: density, complexity, syncopation, ghosts, variation, fills, toms, humanise
        float density, complexity, sync, ghosts, variation, fills, toms, humanise;
        bool  halfTime;                 // one backbeat, on 3
        std::array<float, 16> kickW;
        int   fixedKick;                // -1 = none
        int   kickMin, kickMax;
        float kickPairs, floor;
        float syncLo, syncHi;
        float displaceP;
        float extraSnareP;
        std::array<float, 16> extraSnareW;
        int   ghostMax;
        float ghostLevel;
        float figAnticipate, figRebound, figPickup, figInner, figRolling;
        float dragP;
        float sixteenthsAbove;
        float rideP;
        std::array<float, kNumCycles> cycles;
        int   openMax;
        std::array<float, 16> openW;
        float percP;
        int   fillMax;
        std::array<float, kNumFillKinds> fillKinds;
        float chop, warp;
        bool  loop, restless;
        float crashP;
        bool  programmed;
        float tomP;
        std::array<float, kNumTomFigs> tomFigs;
    };

    // Values from The Breakery's STYLE_DEFS and FLOURISH tables (styles.ts).
    // Weight arrays are per sixteenth: 1 e & a 2 e & a 3 e & a 4 e & a.
    // clang-format off
    const Recipe kRecipes[] = {
        { "Funk", "A live funk drummer: sixteenth hats, ghost notes around the backbeat, kicks that syncopate.",
          0.6f, 0.45f, 0.55f, 0.65f, 0.45f, 0.35f, 0.35f, 0.4f, false,
          { 0, .15f, .9f, .45f, 0, .3f, .55f, .75f, .55f, .2f, .95f, .6f, 0, .3f, .55f, .4f },
          -1, 2, 6, 0.6f, 0.0f, 1, 9, 0.12f,
          0.25f, { 0, 0, 0, 0, 0, 0, 0, 1, 0, .6f, .3f, 0, 0, 0, 0, .8f },
          6, 0.24f, 1, .7f, .6f, .5f, .1f, 0.15f, 0.45f, 0.12f, { 1, .1f, .6f, 1, .1f },
          2, { 0, 0, .35f, 0, 0, 0, .8f, 0, 0, 0, .55f, 0, 0, 0, 1, 0 }, 0.35f,
          6, { .4f, .3f, .15f, .15f, 0, 0 }, 0, 0, false, false, 0.35f, false,
          1.0f, { 1, .3f, .6f, .5f, .4f } },
        { "Hip-hop", "A sampled break under a rap: space, strong accents, a laid-back snare.",
          0.38f, 0.3f, 0.45f, 0.3f, 0.3f, 0.2f, 0.2f, 0.45f, false,
          { 0, .05f, .55f, .25f, 0, .1f, .2f, .55f, .45f, .2f, .85f, .35f, 0, .1f, .35f, .35f },
          -1, 2, 5, 0.7f, 0.0f, 0, 7, 0.05f,
          0.1f, { 0, 0, 0, 0, 0, 0, 0, .5f, 0, 0, 0, 0, 0, 0, 0, 1 },
          3, 0.2f, 1, .4f, .3f, .3f, 0, 0.04f, 0.72f, 0.05f, { 1, .2f, .3f, .8f, 0 },
          1, { 0, 0, 0, 0, 0, 0, .6f, 0, 0, 0, .5f, 0, 0, 0, 1, 0 }, 0.25f,
          4, { .15f, .2f, .5f, .15f, 0, 0 }, 0, 0, false, false, 0.15f, false,
          0.6f, { .6f, .2f, .3f, 1, .2f } },
        { "Jungle", "A break chopped and rearranged: displaced snares, ghosts tied to them, retrigger bursts.",
          0.62f, 0.6f, 0.6f, 0.6f, 0.65f, 0.6f, 0.3f, 0.3f, false,
          { 0, .1f, .85f, .3f, 0, .25f, .25f, .35f, .3f, .2f, .9f, .85f, 0, .2f, .3f, .35f },
          -1, 2, 5, 0.7f, 0.0f, 2, 10, 0.25f,
          0.35f, { 0, 0, 0, 0, 0, 0, 0, 1, 0, .9f, .3f, 0, 0, 0, .4f, .7f },
          4, 0.24f, 1, .5f, 1, .15f, .35f, 0.4f, 0.8f, 0.5f, { .7f, .1f, .5f, 1, .3f },
          1, { 0, 0, 0, 0, 0, 0, .6f, 0, 0, 0, .5f, 0, 0, 0, 1, 0 }, 0.2f,
          8, { .25f, .2f, .05f, .15f, .6f, .5f }, 0.75f, 0.1f, false, true, 0.45f, false,
          0.7f, { .8f, .3f, .6f, .4f, .6f } },
        { "Broken", "Displaced accents and odd groupings around a pulse that never quite settles.",
          0.5f, 0.65f, 0.7f, 0.45f, 0.55f, 0.3f, 0.35f, 0.35f, false,
          { 0, .4f, .55f, .6f, .2f, .5f, .6f, .5f, .45f, .5f, .55f, .6f, .2f, .55f, .5f, .5f },
          -1, 2, 6, 0.3f, 0.0f, 3, 13, 0.8f,
          0.35f, { 0, 0, 0, .6f, 0, 0, 0, .7f, 0, 0, .7f, 0, 0, .6f, 0, .5f },
          5, 0.23f, 1, .8f, .4f, .6f, .2f, 0.2f, 0.35f, 0.2f, { .5f, .4f, .6f, .4f, 1 },
          2, { 0, 0, 0, .4f, 0, 0, .8f, 0, 0, 0, .55f, .4f, 0, 0, 1, 0 }, 0.5f,
          5, { .25f, .35f, .2f, .2f, .15f, 0 }, 0.2f, 0, false, true, 0.2f, false,
          0.9f, { .5f, .5f, .7f, .6f, .8f } },
        { "Boom bap", "Programmed on a sampler: a hard snare on 2 and 4, doubled kicks, a loop that repeats until the turnaround.",
          0.42f, 0.3f, 0.5f, 0.2f, 0.25f, 0.25f, 0.15f, 0.1f, false,
          { 0, .05f, .75f, .35f, 0, .05f, .15f, .6f, .35f, .15f, .9f, .55f, 0, .05f, .3f, .45f },
          -1, 2, 5, 1.0f, 0.0f, 1, 7, 0.02f,
          0.08f, { 0, 0, 0, 0, 0, 0, 0, .4f, 0, 0, 0, 0, 0, 0, 0, 1 },
          2, 0.22f, 1, .2f, .2f, .2f, 0, 0.0f, 0.8f, 0.0f, { 1, .6f, .2f, .3f, 0 },
          1, { 0, 0, 0, 0, 0, 0, .4f, 0, 0, 0, 0, 0, 0, 0, 1, 0 }, 0.15f,
          4, { .05f, .15f, .6f, .1f, .1f, 0 }, 0.05f, 0, true, false, 0.05f, true,
          0.5f, { .5f, .1f, .3f, 1, .1f } },
        { "Hardcore", "Breakbeat hardcore: a looped funk break over a four-on-the-floor kick, chopped into the turnarounds.",
          0.6f, 0.5f, 0.5f, 0.5f, 0.5f, 0.55f, 0.25f, 0.25f, false,
          { 0, .1f, .8f, .4f, 0, .2f, .4f, .5f, .3f, .2f, .9f, .6f, 0, .2f, .4f, .4f },
          -1, 2, 5, 0.6f, 0.85f, 1, 8, 0.1f,
          0.25f, { 0, 0, 0, 0, 0, 0, 0, 1, 0, .5f, 0, 0, 0, 0, 0, .8f },
          5, 0.24f, 1, .6f, .6f, .4f, .4f, 0.2f, 0.5f, 0.1f, { .6f, 1, .4f, .6f, .1f },
          2, { 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0 }, 0.3f,
          8, { .3f, .15f, .1f, .2f, .5f, .4f }, 0.4f, 0, false, false, 0.6f, false,
          0.6f, { 1, .2f, .4f, .2f, .5f } },
        { "D&B", "Drum & bass two-step: kick on 1 and the and of 3, snares on 2 and 4, tight and straight.",
          0.5f, 0.4f, 0.4f, 0.4f, 0.45f, 0.4f, 0.3f, 0.2f, false,
          { 0, .05f, .5f, .25f, 0, .05f, .2f, .3f, .05f, .1f, 0, .5f, 0, .05f, .2f, .3f },
          10, 2, 4, 0.4f, 0.0f, 1, 6, 0.05f,
          0.2f, { 0, 0, 0, 0, 0, 0, 0, 1, 0, .4f, 0, 0, 0, 0, 0, .6f },
          4, 0.2f, 1, .4f, .6f, .2f, .6f, 0.25f, 0.45f, 0.35f, { .4f, 1, .6f, .5f, 0 },
          1, { 0, 0, 0, 0, 0, 0, .7f, 0, 0, 0, 0, 0, 0, 0, 1, 0 }, 0.25f,
          6, { .3f, .2f, .2f, .15f, .3f, .3f }, 0.3f, 0, false, false, 0.4f, false,
          0.7f, { .8f, .3f, .5f, .3f, .7f } },
        { "Half-time", "One backbeat per bar, on 3: the tempo stays fast but the groove feels half as fast.",
          0.45f, 0.4f, 0.5f, 0.45f, 0.4f, 0.35f, 0.4f, 0.25f, true,
          { 0, .1f, .6f, .5f, .3f, .2f, .55f, .6f, 0, .15f, .6f, .55f, .3f, .2f, .55f, .45f },
          -1, 1, 4, 0.5f, 0.0f, 1, 8, 0.06f,
          0.25f, { 0, 0, 0, 0, 0, 0, .3f, 0, 0, 0, 0, 0, 0, 0, .5f, 1 },
          4, 0.22f, 1, .6f, .7f, .4f, .3f, 0.2f, 0.35f, 0.1f, { .6f, .6f, 1, .6f, .3f },
          1, { 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, .8f, 0 }, 0.3f,
          6, { .3f, .15f, .3f, .1f, .2f, .25f }, 0.15f, 0, false, false, 0.35f, false,
          1.0f, { 1, .4f, .5f, .5f, .6f } },
        { "Garage", "UK garage two-step: kicks that skip beats 2 and 4, off-beat hats and percussion.",
          0.5f, 0.45f, 0.55f, 0.3f, 0.4f, 0.25f, 0.1f, 0.15f, false,
          { 0, .05f, .4f, .55f, 0, .1f, .2f, .7f, .45f, .2f, .75f, .5f, 0, .1f, .25f, .35f },
          -1, 2, 4, 0.4f, 0.0f, 2, 9, 0.05f,
          0.2f, { 0, 0, 0, 0, 0, 0, 0, .6f, 0, 0, 0, 0, 0, 0, .4f, 1 },
          3, 0.24f, .6f, .6f, .2f, .6f, 0, 0.05f, 0.4f, 0.0f, { .2f, 1.2f, .4f, .2f, .6f },
          2, { 0, 0, .8f, 0, 0, 0, .8f, 0, 0, 0, .8f, 0, 0, 0, 1, 0 }, 0.75f,
          4, { .1f, .3f, .4f, .2f, 0, .1f }, 0, 0, true, false, 0.1f, true,
          0.4f, { .3f, .2f, .3f, 1, .2f } },
        { "Electro", "A drum machine, not a drummer: straight sixteenths, syncopated kicks, no ghosts.",
          0.55f, 0.45f, 0.6f, 0.0f, 0.3f, 0.25f, 0.3f, 0.0f, false,
          { 0, .2f, .5f, .6f, 0, .3f, .5f, .7f, .2f, .3f, .8f, .6f, 0, .3f, .5f, .5f },
          -1, 2, 5, 0.3f, 0.0f, 3, 10, 0.0f,
          0.15f, { 0, 0, 0, 0, 0, 0, 0, .5f, 0, 0, 0, 0, 0, 0, 0, 1 },
          0, 0.25f, 0, 0, 0, 0, 0, 0.0f, 0.3f, 0.0f, { .4f, .8f, 1, .3f, .4f },
          1, { 0, 0, .4f, 0, 0, 0, .6f, 0, 0, 0, 0, 0, 0, 0, 1, 0 }, 0.6f,
          4, { .2f, .1f, .3f, .4f, 0, .2f }, 0, 0, true, false, 0.05f, true,
          0.8f, { 1, .5f, .3f, .4f, .3f } },
        { "Breakcore", "A break cut to pieces at speed: chops in every development bar, rolls and stutters anywhere.",
          0.7f, 0.8f, 0.7f, 0.5f, 0.85f, 0.8f, 0.3f, 0.15f, false,
          { 0, .3f, .8f, .4f, 0, .3f, .4f, .5f, .4f, .3f, .9f, .7f, 0, .3f, .4f, .5f },
          -1, 2, 6, 0.5f, 0.0f, 3, 12, 0.3f,
          0.4f, { 0, 0, 0, 0, 0, 0, 0, 1, 0, .8f, .4f, 0, 0, 0, .4f, .7f },
          5, 0.24f, 1, .5f, .8f, .3f, 1, 0.5f, 0.6f, 0.3f, { .5f, .3f, .6f, .8f, .6f },
          1, { 0, 0, 0, 0, 0, 0, .6f, 0, 0, 0, 0, 0, 0, 0, 1, 0 }, 0.2f,
          8, { .2f, .1f, .1f, .3f, .8f, .8f }, 1.0f, 0.6f, false, true, 0.5f, false,
          0.7f, { .7f, .5f, .6f, .3f, .8f } },
    };
    // clang-format on
    constexpr int kNumRecipes = (int) (sizeof (kRecipes) / sizeof (kRecipes[0]));

    // The knobs a phrase is generated from (Breakery's Recipe controls).
    struct Controls
    {
        float density, complexity, sync, ghosts, variation, fills, toms, humanise;
    };

    Controls controlsFrom (const GenSettings& g, const Recipe& r)
    {
        return { clampf (g.brkDensity, 0, 1), clampf (g.brkComplexity, 0, 1), clampf (g.brkSync, 0, 1),
                 clampf (g.brkGhosts, 0, 1),  clampf (g.brkVariation, 0, 1),  clampf (g.brkFills, 0, 1),
                 clampf (g.brkToms, 0, 1),    r.humanise };
    }

    // ------------------------------------------------------------------ helpers
    bool has (const Hits& h, BrkCat c, int step)
    {
        for (const auto& x : h) if (x.cat == c && x.step == step && x.sub == 0) return true;
        return false;
    }
    bool hasAnySub (const Hits& h, BrkCat c, int step, int sub)
    {
        for (const auto& x : h) if (x.cat == c && x.step == step && x.sub == sub) return true;
        return false;
    }
    bool isBackbeat (const Hit& h) { return h.cat == BrkCat::Snare && (h.role == Role::Backbeat || h.role == Role::Displaced); }

    template <typename Pred> void removeIf (Hits& h, Pred p) { h.erase (std::remove_if (h.begin(), h.end(), p), h.end()); }

    // Same category and position once (the louder kept); a ghost under a snare
    // and a closed hat under an open one are not played twice. Sorted.
    Hits tidy (Hits in)
    {
        Hits out;
        for (const auto& h : in)
        {
            bool merged = false;
            for (auto& o : out)
                if (o.cat == h.cat && o.step == h.step && o.sub == h.sub)
                {
                    if (h.level > o.level) o = h;
                    merged = true;
                    break;
                }
            if (! merged) out.push_back (h);
        }
        Hits res;
        for (const auto& h : out)
        {
            if (h.cat == BrkCat::Ghost && hasAnySub (out, BrkCat::Snare, h.step, h.sub)) continue;
            if (h.cat == BrkCat::Hat && hasAnySub (out, BrkCat::Open, h.step, h.sub)) continue;
            if (h.step < 0 || h.step >= kSteps) continue;
            res.push_back (h);
        }
        std::stable_sort (res.begin(), res.end(), [] (const Hit& a, const Hit& b)
                          { return a.step * kTps + a.sub < b.step * kTps + b.sub; });
        return res;
    }

    std::vector<int> pickSteps (Rng& rng, std::array<float, 16> w, int count)
    {
        std::vector<int> out;
        for (int i = 0; i < count; ++i)
        {
            const int k = rng.weighted (w);
            if (k < 0) break;
            out.push_back (k);
            w[(size_t) k] = 0;
        }
        std::sort (out.begin(), out.end());
        return out;
    }

    // ------------------------------------------------------------------ foundation
    struct Foundation { Hits hits; std::vector<int> backbeats; };

    Foundation foundation (const Recipe& r, const Controls& c, Rng& rng)
    {
        Foundation f;
        // backbeats, possibly displaced
        std::vector<int> bb, displaced;
        const float p = r.displaceP * (0.35f + 0.65f * c.complexity);
        if (r.halfTime)
        {
            if (! rng.chance (p)) bb = { 8 };
            else { const int opts[] = { 9, 10, 7 }; const std::array<float, 3> w { 1, .7f, .3f }; bb = { opts[rng.weighted (w)] }; displaced = bb; }
        }
        else if (! rng.chance (p)) bb = { 4, 12 };
        else if (rng.chance (0.7f))
        {
            const int opts[] = { 11, 13, 14, 10 }; const std::array<float, 4> w { 1, .6f, .8f, .4f };
            const int to = opts[rng.weighted (w)];
            bb = { 4, to }; displaced = { to };
        }
        else
        {
            const int opts[] = { 6, 3, 5 }; const std::array<float, 3> w { .8f, .5f, .3f };
            const int to = opts[rng.weighted (w)];
            bb = { to, 12 }; displaced = { to };
        }
        for (int s : bb)
        {
            const bool d = std::find (displaced.begin(), displaced.end(), s) != displaced.end();
            f.hits.push_back ({ BrkCat::Snare, s, 0, d ? 0.92f : 1.0f, d ? Role::Displaced : Role::Backbeat });
        }

        // extra snares, never next to a backbeat
        std::array<bool, 16> snare {};
        for (int s : bb) snare[(size_t) s] = true;
        const int nExtra = juce::jlimit (0, 2, (int) std::lround (r.extraSnareP * c.complexity * 2.2f + rng.range (-0.4f, 0.4f)));
        std::array<float, 16> ew {};
        for (int s = 0; s < 16; ++s)
            if (! snare[(size_t) s] && (s == 0 || ! snare[(size_t) (s - 1)]) && (s == 15 || ! snare[(size_t) (s + 1)]))
                ew[(size_t) s] = r.extraSnareW[(size_t) s];
        for (int s : pickSteps (rng, ew, nExtra))
        {
            snare[(size_t) s] = true;
            f.hits.push_back ({ BrkCat::Snare, s, 0, 0.82f, Role::ExtraSnare });
        }

        // kick candidates, conditioned on the snares
        const int fixed = (r.fixedKick > 0 && ! snare[(size_t) r.fixedKick]) ? r.fixedKick : -1;
        const float oddBoost = lerp (0.35f, 1.4f, c.complexity);
        std::array<float, 16> kw {};
        for (int s = 0; s < 16; ++s)
        {
            if (s == 0 || snare[(size_t) s] || s == fixed) continue;
            float x = r.kickW[(size_t) s];
            if (s % 2 == 1) x *= oddBoost;
            if (s < 15 && snare[(size_t) (s + 1)]) x *= 0.7f;
            if (snare[(size_t) (s - 1)]) x *= 1.1f;
            kw[(size_t) s] = x;
        }
        const float target = lerp (r.syncLo, r.syncHi, c.sync);
        const int count = juce::jlimit (1 + (fixed >= 0 ? 1 : 0), 8,
                                        (int) std::lround (lerp ((float) r.kickMin, (float) r.kickMax, c.density) + rng.range (-0.6f, 0.6f)));
        const int allowedOdd = (int) std::lround (0.5f + 2.5f * c.complexity);

        std::vector<int> best;
        float bestScore = 1.0e9f;
        for (int cand = 0; cand < 40; ++cand)
        {
            std::vector<int> k { 0 };
            if (fixed >= 0) k.push_back (fixed);
            for (int s : pickSteps (rng, kw, count - (int) k.size())) k.push_back (s);
            std::sort (k.begin(), k.end());
            std::array<bool, 16> on {};
            for (int s : k) on[(size_t) s] = true;
            for (int s : bb) on[(size_t) s] = true;
            float score = std::abs ((float) syncopation (on) - target);
            for (size_t i = 0; i + 2 < k.size(); ++i) if (k[i + 2] - k[i] == 2) score += 1.5f;
            const bool broken = std::string (r.name) == "Broken";
            if (! broken && ! r.halfTime && std::none_of (k.begin(), k.end(), [] (int s) { return s >= 6 && s <= 11; })) score += 1.0f;
            if (r.halfTime && std::none_of (k.begin(), k.end(), [] (int s) { return s >= 10; })) score += 0.8f;
            const int odd = (int) std::count_if (k.begin(), k.end(), [] (int s) { return s % 2 == 1; });
            score += 0.7f * (float) juce::jmax (0, odd - allowedOdd);
            int pairs = 0;
            for (size_t i = 1; i < k.size(); ++i) if (k[i] - k[i - 1] <= 2) ++pairs;
            score -= r.kickPairs * 0.5f * (float) juce::jmin (pairs, 1);
            score += 0.4f * (float) juce::jmax (0, pairs - 2);
            score += rng.range (0.0f, 0.6f);
            if (score < bestScore) { bestScore = score; best = k; }
        }
        for (int s : best)
        {
            const bool pickup = s < 15 && snare[(size_t) (s + 1)];
            const Role role = s == 0 ? Role::Downbeat : pickup ? Role::Pickup : (s % 2 == 1 ? Role::Syncopated : Role::Kick);
            const float level = s == 0 ? 0.95f : s == 8 ? 0.86f : s == fixed ? 0.88f : (s % 2 == 1 ? 0.74f : 0.8f);
            f.hits.push_back ({ BrkCat::Kick, s, 0, level, role });
        }
        if (r.floor > 0 && rng.chance (r.floor))
            for (int s : { 4, 8, 12 })
                if (std::find (best.begin(), best.end(), s) == best.end())
                    f.hits.push_back ({ BrkCat::Kick, s, 0, 0.84f, Role::Floor });
        f.backbeats = bb;
        return f;
    }

    // ------------------------------------------------------------------ support
    struct Plan { BrkCat timekeeper; bool sixteenths; Cycle cycle; };

    Plan planSupport (const Recipe& r, const Controls& c, Rng& rng)
    {
        Plan p;
        p.timekeeper = rng.chance (r.rideP) ? BrkCat::Ride : BrkCat::Hat;
        p.sixteenths = c.density + rng.range (-0.1f, 0.1f) > r.sixteenthsAbove;
        p.cycle = (Cycle) juce::jmax (0, rng.weighted (r.cycles));
        return p;
    }

    float timeLevel (int step, bool sixteenths, Cycle cycle, const std::vector<int>& backbeats)
    {
        const bool beat = step % 4 == 0, andP = step % 4 == 2, odd = step % 2 == 1;
        switch (cycle)
        {
            case COffbeats:  return andP ? 0.76f : beat ? 0.6f : 0.44f;
            case CAlternate: return odd ? 0.44f : beat ? 0.72f : 0.68f;
            case CBackbeat:
                if (std::find (backbeats.begin(), backbeats.end(), step) != backbeats.end()) return 0.8f;
                return beat ? 0.7f : andP ? 0.6f : 0.45f;
            case CTresillo: { const int h = step % 8; return (h == 0 || h == 3 || h == 6) ? 0.76f : (beat || andP) ? 0.58f : 0.44f; }
            default:
                if (beat) return 0.74f;
                if (! odd) return sixteenths ? 0.6f : 0.62f;
                return 0.46f;
        }
    }

    void timekeeping (const Recipe& r, const Controls& c, const Plan& plan, const std::array<bool, 16>& snare,
                      const std::vector<int>& backbeats, Rng& rng, Hits& out)
    {
        const bool broken = std::string (r.name) == "Broken";
        std::array<bool, 16> time {};
        for (int s = 0; s < 16; ++s)
        {
            if (s % 2 == 0) time[(size_t) s] = true;
            else if (plan.sixteenths && (! broken || rng.chance (0.65f))) time[(size_t) s] = true;
            else if (! plan.sixteenths && s < 15 && snare[(size_t) (s + 1)] && rng.chance (0.25f * c.complexity)) time[(size_t) s] = true;
        }
        int nOpen = juce::jlimit (0, r.openMax, (int) std::lround ((float) r.openMax * c.complexity * rng.range (0.4f, 1.2f)));
        if (plan.timekeeper == BrkCat::Ride) nOpen /= 2;
        auto ow = r.openW;
        if (plan.sixteenths) { ow[7] = juce::jmax (ow[7], 0.2f); ow[15] = juce::jmax (ow[15], 0.25f); }
        for (int i = 0; i < nOpen; ++i)
        {
            const int s = rng.weighted (ow);
            if (s < 0) break;
            ow[(size_t) s] = 0;
            if (s > 0) ow[(size_t) (s - 1)] = 0;
            if (s < 15) ow[(size_t) (s + 1)] = 0;
            if (plan.timekeeper == BrkCat::Hat)
            {
                time[(size_t) s] = false;
                if (s % 2 == 0 && s < 15) time[(size_t) (s + 1)] = false;   // let the lift ring
            }
            out.push_back ({ BrkCat::Open, s, 0, 0.72f, Role::Lift });
        }
        for (int s = 0; s < 16; ++s)
            if (time[(size_t) s])
                out.push_back ({ plan.timekeeper, s, 0, timeLevel (s, plan.sixteenths, plan.cycle, backbeats), Role::Time });
    }

    void ghostsAndPercussion (const Recipe& r, const Controls& c, const std::array<bool, 16>& kicks,
                              const std::array<bool, 16>& snare, const std::vector<int>& backbeats, Rng& rng, Hits& out)
    {
        enum Fig { None, Anticipate, Rebound, PickupF, Inner, Rolling };
        const int nGhost = juce::jlimit (0, 9, (int) std::lround ((float) r.ghostMax * c.ghosts * rng.range (0.75f, 1.15f)));
        std::array<float, 16> gw {};
        std::array<Fig, 16> gfig {};
        for (int s = 1; s < 16; ++s)
        {
            if (snare[(size_t) s]) continue;
            float w = (s % 2 == 1 ? 0.55f : s % 4 == 2 ? 0.3f : 0.08f) * (0.4f + r.figInner);
            Fig fig = (s % 2 == 1 && (s < 4 || (s > 8 && s < 12))) ? Inner : None;
            for (int b : backbeats)
            {
                float fw = 0; Fig ff = None;
                auto take = [&] (float x, Fig f) { if (x > fw) { fw = x; ff = f; } };
                if (s == b - 1) take (3.0f * r.figAnticipate, Anticipate);
                if (s == b + 1) take (2.0f * r.figRebound, Rebound);
                if (s == b - 2) take (1.6f * r.figPickup, PickupF);
                if (b >= 8 && s == b - 3) take (1.4f * r.figRolling, Rolling);
                if (ff != None && fw > 0) { w = juce::jmax (w, 1.0f) * fw; fig = ff; }
            }
            if (kicks[(size_t) s]) w *= 0.45f;
            gw[(size_t) s] = w;
            gfig[(size_t) s] = fig;
        }
        std::array<bool, 16> strokes = snare;
        std::vector<int> ghosts;
        auto isGhost = [&ghosts] (int s) { return std::find (ghosts.begin(), ghosts.end(), s) != ghosts.end(); };
        auto stroke = [&strokes] (int s) { return s >= 0 && s < 16 && strokes[(size_t) s]; };
        for (int guard = 0; (int) ghosts.size() < nGhost && guard < 40; ++guard)
        {
            const int s = rng.weighted (gw);
            if (s < 0) break;
            gw[(size_t) s] = 0;
            int left = 0;  while (stroke (s - left - 1)) ++left;
            int right = 0; while (stroke (s + right + 1)) ++right;
            if (left + right + 1 >= 4) continue;
            if (isGhost (s - 1) && (isGhost (s - 2) || isGhost (s + 1))) continue;
            if (isGhost (s + 1) && isGhost (s + 2)) continue;
            ghosts.push_back (s);
            strokes[(size_t) s] = true;
            if (gfig[(size_t) s] == PickupF && s < 15 && gw[(size_t) (s + 1)] > 0) gw[(size_t) (s + 1)] *= 2.5f;
            if (gfig[(size_t) s] == Rolling && s < 14 && gw[(size_t) (s + 2)] > 0) gw[(size_t) (s + 2)] *= 2.0f;
        }
        std::sort (ghosts.begin(), ghosts.end());
        auto isBB = [&backbeats] (int s) { return std::find (backbeats.begin(), backbeats.end(), s) != backbeats.end(); };
        for (int s : ghosts)
        {
            float level = r.ghostLevel;
            if (isBB (s + 1))                 level += isGhost (s - 1) ? 0.07f : 0.05f;
            else if (isBB (s + 2))            level -= 0.02f;
            else if (isBB (s - 1) || isBB (s - 2)) level -= 0.03f;
            else if (gfig[(size_t) s] != Rolling) level -= 0.02f;
            out.push_back ({ BrkCat::Ghost, s, 0, level, Role::Ghost });
        }

        // 32nd-note drags into backbeats and ghosts
        int drags = 0;
        const float dragP = r.dragP * c.complexity;
        std::vector<int> targets = backbeats;
        targets.insert (targets.end(), ghosts.begin(), ghosts.end());
        for (int s : targets)
        {
            if (drags >= 2 || s < 1 || ! rng.chance (dragP)) continue;
            if (stroke (s - 1)) continue;
            out.push_back ({ BrkCat::Ghost, s - 1, 6, r.ghostLevel - 0.05f, Role::Drag });
            ++drags;
        }

        // percussion
        if (rng.chance (r.percP * (0.5f + c.density)))
        {
            const bool offbeatStyle = std::string (r.name) == "Garage" || std::string (r.name) == "Electro";
            const std::array<float, 3> mw = offbeatStyle ? std::array<float, 3> { .5f, .2f, 1 } : std::array<float, 3> { .65f, .35f, 0 };
            const int mode = rng.weighted (mw);
            if (mode == 0)
            {
                const int k = (int) std::lround (lerp (3, 7, c.density));
                int bestRot = 0; float bestScore = 1.0e9f;
                for (int rot = 0; rot < 16; ++rot)
                {
                    const auto e = euclid (k, 16, rot);
                    int overlap = 0;
                    for (int s = 0; s < 16; ++s) if (e[(size_t) s] && (kicks[(size_t) s] || snare[(size_t) s])) ++overlap;
                    const float score = (float) overlap + rng.range (0.0f, 0.9f);
                    if (score < bestScore) { bestScore = score; bestRot = rot; }
                }
                const auto e = euclid (k, 16, bestRot);
                for (int s = 0; s < 16; ++s) if (e[(size_t) s]) out.push_back ({ BrkCat::Perc, s, 0, s % 4 == 0 ? 0.5f : 0.42f, Role::Perc });
            }
            else if (mode == 1)
            {
                for (int b : backbeats) out.push_back ({ BrkCat::Perc, b, 0, 0.5f, Role::Perc });
                if (rng.chance (0.5f)) out.push_back ({ BrkCat::Perc, 14, 0, 0.38f, Role::Perc });
            }
            else if (mode == 2)
            {
                for (int s : { 2, 6, 10, 14 }) if (! snare[(size_t) s]) out.push_back ({ BrkCat::Perc, s, 0, 0.46f, Role::Perc });
                std::vector<int> extra;
                for (int s : { 3, 7, 11, 15 }) if (! snare[(size_t) s]) extra.push_back (s);
                if (! extra.empty() && rng.chance (0.6f))
                    out.push_back ({ BrkCat::Perc, extra[(size_t) rng.below ((int) extra.size())], 0, 0.36f, Role::Perc });
            }
        }
    }

    // ------------------------------------------------------------------ chops and rolls
    // A snare roll from `start` to the bar end: sixteenths, then 32nds (and
    // triplet 32nds when accelerating), growing louder.
    void addRoll (Hits& out, int start, int end, Rng& rng, bool accelerate, BrkCat cat = BrkCat::Snare)
    {
        const int t0 = start * kTps, t1 = end * kTps, len = juce::jmax (1, t1 - t0);
        for (int t = t0; t < t1;)
        {
            const float f = (float) (t - t0) / (float) len;
            out.push_back ({ cat, t / kTps, t % kTps, 0.42f + 0.5f * f, Role::Roll });
            t += f < 0.5f ? kTps : (accelerate && f >= 0.75f && rng.chance (0.7f)) ? kTps / 3 : kTps / 2;
        }
    }

    bool salient (const Hits& src, int off)
    {
        for (const auto& h : src)
            if (h.step == off && h.sub == 0 && (h.cat == BrkCat::Kick || (h.cat == BrkCat::Snare && h.level >= 0.8f))) return true;
        return false;
    }

    // Event-level resequencing of a bar from `from`: blocks of 2, 3, 4 or 8
    // sixteenths, each kept, or copied (sometimes twice) from a slice of the
    // groove or this bar; optionally ending in a roll.
    Hits chopBar (const Hits& base, const Hits& groove, Rng& rng, float amount, int from, bool withRoll, float warp)
    {
        Hits out;
        for (const auto& h : base) if (h.step < from) out.push_back (h);
        const Hits* sources[2] = { &base, &groove };
        int pos = from, block = 0;
        const int rollLen = withRoll ? (rng.chance (0.5f) ? 2 : rng.chance (0.6f) ? 3 : 4) : 0;
        const int end = kSteps - rollLen;
        while (pos < end)
        {
            const int remaining = end - pos;
            std::array<float, 4> sw {};
            const int sizes[4] = { 2, 3, 4, 8 };
            for (int i = 0; i < 4; ++i)
                if (sizes[i] <= remaining)
                    sw[(size_t) i] = sizes[i] == 3 ? 1.0f : sizes[i] == 2 ? 0.8f : sizes[i] == 4 ? 0.7f : (pos == from && block == 0 ? 0.4f : 0.0f);
            int size = remaining;
            if (remaining > 1) { const int k = rng.weighted (sw); if (k >= 0) size = sizes[k]; }
            if (remaining - size == 1) size = remaining;
            const float keepP = pos == 0 ? 1.0f : (1.0f - amount) * 0.8f + (block == 0 ? 0.25f : 0.0f) - 0.08f * (float) block;
            if (rng.chance (juce::jmax (0.05f, keepP)))
            {
                for (const auto& h : base) if (h.step >= pos && h.step < pos + size) out.push_back (h);
            }
            else
            {
                const int si = rng.chance (0.45f) ? 1 : 0;
                const Hits& src = *sources[si];
                const int reps = (size >= 4 && size % 2 == 0 && rng.chance (0.25f + 0.35f * amount)) ? 2 : 1;
                const int cut = size / reps;
                std::vector<int> offs; std::vector<float> w;
                for (int off = 0; off + cut <= kSteps; ++off)
                {
                    if (off % 2 == 1 && cut % 2 == 0) continue;
                    if (off == pos && si == 0 && reps == 1) continue;
                    offs.push_back (off);
                    w.push_back ((salient (src, off) ? 2.2f : 0.6f) * (off % 4 == 0 ? 1.2f : 1.0f));
                }
                const int oi = offs.empty() ? -1 : rng.weighted (w.data(), (int) w.size());
                const int off = oi < 0 ? 0 : offs[(size_t) oi];
                if (warp > 0 && rng.chance (warp * 0.5f))
                {
                    // a stutter: the slice's loudest sound retriggered, accelerating
                    const Hit* first = nullptr;
                    for (const auto& h : src)
                        if (h.step == off && h.sub == 0 && h.cat != BrkCat::Hat && h.cat != BrkCat::Ride
                            && (first == nullptr || h.level > first->level)) first = &h;
                    if (first != nullptr)
                    {
                        int t = pos * kTps, dt = kTps, i = 0;
                        while (t < (pos + size) * kTps)
                        {
                            out.push_back ({ first->cat, t / kTps, t % kTps, juce::jmin (1.0f, first->level * (0.6f + 0.08f * (float) i)), Role::Roll });
                            ++i; t += dt;
                            if (i % 2 == 0 && dt > kTps / 3) dt = dt == kTps ? kTps / 2 : kTps / 3;
                        }
                        pos += size; ++block;
                        continue;
                    }
                }
                for (int rr = 0; rr < reps; ++rr)
                    for (const auto& h : src)
                    {
                        if (h.step < off || h.step >= off + cut) continue;
                        const int step = pos + rr * cut + (h.step - off);
                        if (step >= kSteps) continue;
                        Hit x = h;
                        x.step = step;
                        x.level = h.level * (rr ? 0.93f : 1.0f);
                        if (! (si == 0 && step == h.step)) x.role = Role::Chop;
                        out.push_back (x);
                    }
            }
            pos += size; ++block;
        }
        if (rollLen > 0)
        {
            for (const auto& h : base) if (h.step == end && h.cat == BrkCat::Kick) out.push_back (h);
            addRoll (out, end, kSteps, rng, warp > 0);
        }
        return out;
    }

    // ------------------------------------------------------------------ phrase
    enum BarRole { RA = 0, RA2 = 1, RB = 2, RT = 3 };

    std::vector<int> planBars (int bars, const Recipe& r)
    {
        std::vector<int> p;
        switch (juce::jlimit (1, 4, bars))
        {
            case 1: p = { RA }; break;
            case 2: p = { RA, RT }; break;
            case 3: p = { RA, RA2, RT }; break;
            default: p = { RA, RA2, RA, RT }; break;
        }
        if (r.chop >= 0.4f && p.size() == 4) p[2] = RB;
        return p;
    }

    int regionStart (const Recipe& r, Rng& rng) { return r.restless && rng.chance (0.4f) ? 4 : 8; }

    bool isFixedKick (const Recipe& r, int s) { return r.fixedKick > 0 && s == r.fixedKick; }

    Hits varyBeat (Hits out, const Recipe& r, const Controls& c, int n, Rng& rng, bool allowSnare, int fromAll = -1)
    {
        for (int i = 0; i < n; ++i)
        {
            const int from = fromAll >= 0 ? fromAll : regionStart (r, rng);
            const std::array<float, 5> ow { 1.2f, 1.0f, 0.6f, (allowSnare && ! r.halfTime) ? 0.5f * c.complexity + 0.1f : 0.0f, 0.6f * r.kickPairs };
            const int op = rng.weighted (ow);
            std::vector<size_t> kicks;
            for (size_t k = 0; k < out.size(); ++k)
            {
                const auto& h = out[k];
                if (h.cat == BrkCat::Kick && h.role != Role::Floor && h.step >= from && h.step != 0 && h.sub == 0 && ! isFixedKick (r, h.step))
                    kicks.push_back (k);
            }
            if (op == 0 && ! kicks.empty())
            {
                const size_t ki = kicks[(size_t) rng.below ((int) kicks.size())];
                const int to = out[ki].step + (rng.chance (0.6f) ? -1 : 1);
                if (to > 0 && to < kSteps && ! has (out, BrkCat::Kick, to) && ! has (out, BrkCat::Snare, to))
                {
                    Hit k = out[ki];
                    out.erase (out.begin() + (long) ki);
                    k.step = to; k.role = to % 2 ? Role::Syncopated : Role::Kick; k.level = to % 2 ? 0.74f : 0.8f;
                    out.push_back (k);
                }
            }
            else if (op == 1)
            {
                std::array<float, 16> w {};
                for (int s = 0; s < 16; ++s)
                    w[(size_t) s] = (s < from || has (out, BrkCat::Kick, s) || has (out, BrkCat::Snare, s)) ? 0.0f : r.kickW[(size_t) s];
                const int s = rng.weighted (w);
                if (s > 0) out.push_back ({ BrkCat::Kick, s, 0, 0.76f, s % 2 ? Role::Syncopated : Role::Kick });
            }
            else if (op == 2 && ! kicks.empty())
            {
                const int total = (int) std::count_if (out.begin(), out.end(), [] (const Hit& h) { return h.cat == BrkCat::Kick; });
                if (total > 2) out.erase (out.begin() + (long) kicks[(size_t) rng.below ((int) kicks.size())]);
            }
            else if (op == 4 && ! kicks.empty())
            {
                const Hit k = out[kicks[(size_t) rng.below ((int) kicks.size())]];
                const int to = k.step + (rng.chance (0.6f) ? 2 : 1);
                if (to < kSteps && ! has (out, BrkCat::Kick, to) && ! has (out, BrkCat::Snare, to) && ! has (out, BrkCat::Kick, to + 1))
                    out.push_back ({ BrkCat::Kick, to, 0, 0.72f, to % 2 ? Role::Syncopated : Role::Kick });
            }
            else if (op == 3)
            {
                const int to = rng.chance (0.6f) ? 13 : 14;
                auto it = std::find_if (out.begin(), out.end(), [] (const Hit& h) { return h.cat == BrkCat::Snare && h.step == 12 && h.sub == 0; });
                if (it != out.end() && ! has (out, BrkCat::Snare, to))
                {
                    Hit bb = *it;
                    out.erase (it);
                    removeIf (out, [to] (const Hit& h) { return h.cat == BrkCat::Ghost && (h.step == to || h.step == to - 1); });
                    bb.step = to; bb.level = 0.94f; bb.role = Role::Displaced;
                    out.push_back (bb);
                }
            }
        }
        return out;
    }

    Hits varyDetail (Hits out, const Recipe& r, int n, Rng& rng, BrkCat timekeeper, int fromAll = -1)
    {
        for (int i = 0; i < n; ++i)
        {
            const int from = fromAll >= 0 ? fromAll : regionStart (r, rng);
            const std::array<float, 3> ow { r.ghostMax > 0 ? 1.0f : 0.0f, 0.7f, timekeeper == BrkCat::Hat ? 0.5f : 0.1f };
            const int op = rng.weighted (ow);
            if (op == 0)
            {
                std::vector<int> cands; std::vector<float> w;
                for (int s = from; s < kSteps; ++s)
                    if (s % 2 == 1 && ! has (out, BrkCat::Snare, s) && ! has (out, BrkCat::Ghost, s)
                        && ! has (out, BrkCat::Ghost, s - 1) && ! has (out, BrkCat::Ghost, s + 1))
                    {
                        cands.push_back (s);
                        w.push_back (has (out, BrkCat::Snare, s + 1) ? 3.0f : 1.0f);
                    }
                if (! cands.empty())
                {
                    const int s = cands[(size_t) juce::jmax (0, rng.weighted (w.data(), (int) w.size()))];
                    out.push_back ({ BrkCat::Ghost, s, 0, r.ghostLevel + (has (out, BrkCat::Snare, s + 1) ? 0.05f : 0.0f), Role::Ghost });
                }
            }
            else if (op == 1)
            {
                std::vector<size_t> g;
                for (size_t k = 0; k < out.size(); ++k) if (out[k].cat == BrkCat::Ghost && out[k].step >= from) g.push_back (k);
                if (! g.empty()) out.erase (out.begin() + (long) g[(size_t) rng.below ((int) g.size())]);
            }
            else if (op == 2)
            {
                const int s = rng.chance (0.6f) ? 14 : 10;
                if (! has (out, BrkCat::Open, s) && s >= from)
                {
                    removeIf (out, [s] (const Hit& h) { return h.cat == BrkCat::Hat && (h.step == s || (h.step == s + 1 && h.sub == 0)); });
                    out.push_back ({ BrkCat::Open, s, 0, 0.72f, Role::Lift });
                }
            }
        }
        return out;
    }

    bool isHands (BrkCat c) { return c == BrkCat::Hat || c == BrkCat::Ride || c == BrkCat::Open || c == BrkCat::Ghost || c == BrkCat::Perc; }

    Hits addFill (Hits out, int kind, const Recipe& r, const Controls& c, int length, Rng& rng, bool crashAtTop, const Hits& groove)
    {
        const int L = juce::jlimit (1, 8, length);
        const int start = kSteps - L;
        auto inFill = [start] (const Hit& h) { return h.step >= start; };

        if (kind == FRun)
        {
            removeIf (out, [&] (const Hit& h) { return inFill (h) && (isHands (h.cat) || (h.cat == BrkCat::Snare && h.role != Role::Backbeat)); });
            removeIf (out, [&] (const Hit& h) { return inFill (h) && h.cat == BrkCat::Kick && h.step % 2 == 1; });
            const int every = (c.fills > 0.6f || L <= 3) ? 1 : 2;
            for (int s = start; s < kSteps; s += every)
            {
                const float t = (float) (s - start + 1) / (float) L;
                out.push_back ({ BrkCat::Snare, s, 0, 0.5f + 0.48f * t, Role::Fill });
                if (s >= kSteps - 2 && rng.chance (r.dragP * c.complexity * 1.5f))
                    out.push_back ({ BrkCat::Snare, s, 6, 0.45f + 0.4f * t, Role::Fill });
            }
        }
        else if (kind == FDisplace)
        {
            auto it = std::find_if (out.begin(), out.end(), [] (const Hit& h) { return h.cat == BrkCat::Snare && h.step == 12 && h.sub == 0; });
            if (it != out.end() && start <= 12)
            {
                const int to = rng.chance (0.5f) ? 13 : 14;
                Hit bb = *it;
                out.erase (it);
                removeIf (out, [] (const Hit& h) { return h.cat == BrkCat::Ghost && h.step >= 12; });
                bb.step = to; bb.level = 0.96f; bb.role = Role::Displaced;
                out.push_back (bb);
                if (! has (out, BrkCat::Kick, 12) && rng.chance (0.6f)) out.push_back ({ BrkCat::Kick, 12, 0, 0.82f, Role::Kick });
            }
            for (int s = juce::jmax (start, 9); s < kSteps; ++s)
                if (s % 2 == 1 && ! has (out, BrkCat::Snare, s) && ! has (out, BrkCat::Snare, s - 1) && ! has (out, BrkCat::Snare, s + 1) && rng.chance (0.45f))
                {
                    removeIf (out, [s] (const Hit& h) { return h.cat == BrkCat::Ghost && h.step == s; });
                    out.push_back ({ BrkCat::Snare, s, 0, 0.86f, Role::Fill });
                }
            const bool wantCrash = rng.chance (0.5f);
            const int s = rng.chance (0.5f) ? 14 : 15;
            if (! crashAtTop && wantCrash)
            {
                removeIf (out, [s] (const Hit& h) { return (h.cat == BrkCat::Hat || h.cat == BrkCat::Ride || h.cat == BrkCat::Open) && h.step >= s; });
                out.push_back ({ BrkCat::Crash, s, 0, 0.85f, Role::Crash });
                if (! has (out, BrkCat::Kick, s)) out.push_back ({ BrkCat::Kick, s, 0, 0.82f, Role::Syncopated });
            }
        }
        else if (kind == FDrop)
        {
            removeIf (out, [&] (const Hit& h) { return inFill (h) && h.role != Role::Backbeat && h.role != Role::Displaced; });
            out.push_back ({ rng.chance (0.6f) ? BrkCat::Snare : BrkCat::Kick, 15, 0, 0.78f, Role::Fill });
        }
        else if (kind == FStutter)
        {
            removeIf (out, [&] (const Hit& h)
            {
                return inFill (h) && (h.cat == BrkCat::Kick || h.cat == BrkCat::Ghost || h.cat == BrkCat::Hat || h.cat == BrkCat::Open
                                      || h.cat == BrkCat::Perc || (h.cat == BrkCat::Snare && h.role != Role::Backbeat));
            });
            for (int s = start; s < kSteps; ++s)
            {
                const bool k = (s - start) % 2 == 0;
                out.push_back ({ k ? BrkCat::Kick : BrkCat::Snare, s, 0, k ? 0.8f : 0.7f + 0.25f * (float) (s - start) / (float) L, Role::Fill });
            }
            out.push_back ({ BrkCat::Snare, 15, 6, 0.75f, Role::Fill });
        }
        else if (kind == FChop)
        {
            out = chopBar (out, groove, rng, 1.0f, start, L >= 3 && rng.chance (0.6f), r.warp);
        }
        else
        {
            removeIf (out, [&] (const Hit& h) { return inFill (h) && h.cat != BrkCat::Kick && h.cat != BrkCat::Crash; });
            removeIf (out, [&] (const Hit& h) { return inFill (h) && h.cat == BrkCat::Kick && h.step != start; });
            addRoll (out, start, kSteps, rng, r.warp > 0);
        }
        return out;
    }

    std::vector<Hits> developPhrase (const Hits& cell, const std::vector<int>& roles, const Recipe& r, const Controls& c,
                                     const Plan& plan, Rng& beatRng, Rng& detailRng, bool crashAtTop)
    {
        const bool loopy = r.loop && c.variation < 0.5f;
        const int nBeat   = loopy ? 0 : (int) std::lround (c.variation * 3.0f * beatRng.range (0.6f, 1.3f));
        const int nDetail = loopy ? 0 : (int) std::lround (c.variation * 2.5f * detailRng.range (0.6f, 1.3f));
        Hits answer = varyBeat (cell, r, c, nBeat, beatRng, r.restless);
        answer = tidy (varyDetail (answer, r, nDetail, detailRng, plan.timekeeper));

        const int fullL = (int) std::lround ((float) r.fillMax * c.fills * beatRng.range (0.7f, 1.15f));
        auto w = r.fillKinds;
        if (fullL <= 2) { w[FRun] *= 0.5f; w[FStutter] *= 1.5f; w[FRoll] *= 0.5f; }
        const int kind = juce::jmax (0, beatRng.weighted (w));

        std::vector<Hits> bars;
        for (int role : roles)
        {
            if (role == RA) bars.push_back (tidy (cell));
            else if (role == RA2)
            {
                if (r.warp >= 0.3f) bars.push_back (tidy (chopBar (answer, cell, beatRng, r.chop * 0.6f, 8, false, r.warp * 0.5f)));
                else bars.push_back (answer);
            }
            else if (role == RB)
            {
                Hits b = varyBeat (answer, r, c, juce::jmax (1, (int) std::lround (c.variation * 2)), beatRng, true, 4);
                b = varyDetail (b, r, juce::jmax (1, (int) std::lround (c.variation * 2)), detailRng, plan.timekeeper, 4);
                if (! plan.sixteenths && plan.timekeeper == BrkCat::Hat && r.sixteenthsAbove < 0.9f
                    && detailRng.chance (0.35f + 0.4f * c.complexity))
                    for (int s = 9; s < kSteps; s += 2)
                        if (! has (b, BrkCat::Hat, s) && ! has (b, BrkCat::Open, s - 1)) b.push_back ({ BrkCat::Hat, s, 0, 0.44f, Role::Time });
                if (r.chop > 0 && beatRng.chance (r.chop * (0.4f + 0.6f * c.variation)))
                {
                    const Hits tb = tidy (b);
                    b = chopBar (tb, cell, beatRng, r.chop * (0.5f + 0.5f * c.variation), beatRng.chance (0.5f) ? 4 : 8, false, r.warp);
                }
                bars.push_back (tidy (b));
            }
            else
            {
                Hits t = answer;
                if (r.warp > 0 && beatRng.chance (r.warp)) t = chopBar (tidy (t), cell, beatRng, r.chop, 4, false, r.warp);
                if (c.fills > 0.05f && fullL > 0) t = addFill (t, kind, r, c, fullL, beatRng, crashAtTop, cell);
                bars.push_back (tidy (t));
            }
        }
        // a 1-bar loop with strong fills: a pickup so the loop turns over
        if (roles.size() == 1 && c.fills > 0.6f && ! r.loop)
        {
            auto& b = bars[0];
            if (! has (b, BrkCat::Snare, 15) && ! has (b, BrkCat::Snare, 14))
            {
                b.push_back ({ BrkCat::Snare, 15, 0, 0.62f, Role::Fill });
                b = tidy (b);
            }
        }
        return bars;
    }

    // ------------------------------------------------------------------ toms
    BrkCat contour (int k, int n, bool down)
    {
        const int i = n <= 1 ? 2 : (int) std::lround ((double) (k * 2) / (double) (n - 1));
        const BrkCat t[3] = { BrkCat::HTom, BrkCat::MTom, BrkCat::LTom };
        return t[down ? i : 2 - i];
    }

    void addToms (std::vector<Hits>& bars, const std::vector<int>& roles, const Recipe& r, const Controls& c, Rng& rng)
    {
        if (c.toms <= 0.0f) return;
        static const float barWeight[4] = { 0.0f, 0.15f, 0.3f, 1.0f };   // A, A2, B, T
        bool haveAnswer = false;
        float answerDraw[4] {};
        for (size_t bi = 0; bi < bars.size(); ++bi)
        {
            const int role = roles[bi];
            float fresh[4] = { (float) rng.next(), (float) rng.next(), rng.range (0.75f, 1.25f), (float) rng.next() };
            if (role == RA2 && ! haveAnswer) { std::copy (fresh, fresh + 4, answerDraw); haveAnswer = true; }
            const float* d = role == RA2 ? answerDraw : fresh;
            const float u = d[0], pick = d[1], lenF = d[2], kickEnd = d[3];
            const bool single = bars.size() == 1;
            const float w = single ? 0.35f : barWeight[role];
            const bool fillBar = role == RT || single;
            const float scale = fillBar ? (c.fills > 0.05f ? 0.5f + 0.8f * c.fills : 0.0f) : c.variation;
            const float p = clampf (c.toms * r.tomP * w * scale * 1.6f, 0.0f, 0.95f);
            if (w <= 0.0f || u >= p) continue;

            std::array<float, kNumTomFigs> wts {};
            for (int f = 0; f < kNumTomFigs; ++f)
            {
                const bool allowed = (role == RA2 || single) ? f == TAnswer
                                   : role == RB ? (f == TAnswer || f == TAlternate || f == TLinear || f == TDescend)
                                   : true;
                wts[(size_t) f] = allowed ? r.tomFigs[(size_t) f] : 0.0f;
            }
            float total = 0; for (float x : wts) total += x;
            int fig = TAnswer;
            float acc = 0;
            for (int f = 0; f < kNumTomFigs && total > 0; ++f)
            {
                acc += wts[(size_t) f] / total;
                if (pick < acc) { fig = f; break; }
            }

            Hits& out = bars[bi];
            if (fig == TAnswer)
            {
                int lastBB = -1;
                for (const auto& h : out) if (isBackbeat (h)) lastBB = juce::jmax (lastBB, h.step);
                const int from = lastBB >= 0 ? lastBB + 2 : 14;
                std::vector<int> slots;
                for (int s : { from, from + 1 })
                    if (s < kSteps && ! has (out, BrkCat::Snare, s) && ! has (out, BrkCat::Kick, s)) slots.push_back (s);
                const bool two = c.toms > 0.45f && slots.size() == 2;
                if (two)
                {
                    out.push_back ({ BrkCat::HTom, slots[0], 0, 0.74f, Role::Tom });
                    out.push_back ({ BrkCat::LTom, slots[1], 0, 0.80f, Role::Tom });
                }
                else if (! slots.empty())
                    out.push_back ({ BrkCat::MTom, slots.back(), 0, 0.74f, Role::Tom });
                out = tidy (out);
                continue;
            }

            int rollAt = kSteps;
            for (const auto& h : out) if (h.role == Role::Roll) rollAt = juce::jmin (rollAt, h.step);
            Hits run;
            for (const auto& h : out) if (h.cat == BrkCat::Snare && h.role == Role::Fill && h.step < rollAt) run.push_back (h);
            if (run.size() > 8) run.erase (run.begin(), run.end() - 8);
            const int L = role == RB ? juce::jlimit (2, 4, (int) std::lround (2.0f + 2.0f * c.toms * lenF))
                                     : juce::jlimit (2, 8, (int) std::lround ((2.0f + 6.0f * c.toms * (0.4f + 0.6f * c.fills)) * lenF));
            const bool down = fig != TAscend;

            if (run.size() >= 2 && fillBar)
            {
                // re-voice the generated snare fill round the toms
                Hits voiced;
                for (size_t k = 0; k < run.size(); ++k) if (fig != TAlternate || k % 2 == 1) voiced.push_back (run[k]);
                for (size_t k = 0; k < voiced.size(); ++k)
                {
                    const auto& e = voiced[k];
                    removeIf (out, [&e] (const Hit& h) { return h.cat == e.cat && h.step == e.step && h.sub == e.sub && h.role == Role::Fill; });
                    out.push_back ({ contour ((int) k, (int) voiced.size(), down), e.step, e.sub, e.level, Role::Tom });
                }
                if (! voiced.empty() && (fig == TDescend || fig == TLinear) && kickEnd < 0.5f && ! has (out, BrkCat::Kick, voiced.back().step))
                    out.push_back ({ BrkCat::Kick, voiced.back().step, voiced.back().sub, 0.8f, Role::Kick });
                out = tidy (out);
                continue;
            }

            const int end = rollAt, start = end - L;
            if (start < 4) continue;
            const int every = (c.fills < 0.3f && L >= 4) ? 2 : 1;
            std::vector<int> steps;
            for (int s = start; s < end; s += every) steps.push_back (s);
            removeIf (out, [&] (const Hit& h) { return h.step >= start && h.step < end && isHands (h.cat); });
            auto backbeatAt = [&out] (int s) { for (const auto& h : out) if (h.step == s && h.sub == 0 && isBackbeat (h)) return true; return false; };
            std::vector<int> tomSteps;
            for (size_t k = 0; k < steps.size(); ++k)
            {
                const int s = steps[k];
                if (fig == TAlternate && k % 2 == 0) continue;
                if (fig == TLinear && s % 4 == 0) continue;
                if (! backbeatAt (s)) tomSteps.push_back (s);
            }
            for (size_t k = 0; k < steps.size(); ++k)
            {
                const int s = steps[k];
                const float f = (float) (k + 1) / (float) steps.size();
                if (fig == TAlternate && k % 2 == 0)
                {
                    if (! has (out, BrkCat::Snare, s)) out.push_back ({ BrkCat::Snare, s, 0, 0.62f + 0.25f * f, Role::Fill });
                    continue;
                }
                if (fig == TLinear && s % 4 == 0)
                {
                    if (! has (out, BrkCat::Kick, s)) out.push_back ({ BrkCat::Kick, s, 0, 0.8f, Role::Kick });
                    continue;
                }
                const auto it = std::find (tomSteps.begin(), tomSteps.end(), s);
                if (it == tomSteps.end()) continue;
                const int j = (int) (it - tomSteps.begin());
                const BrkCat cat = contour (j, (int) tomSteps.size(), down);
                const bool firstOnDrum = j == 0 || contour (j - 1, (int) tomSteps.size(), down) != cat;
                removeIf (out, [s] (const Hit& h) { return h.step == s && h.cat == BrkCat::Snare && ! isBackbeat (h); });
                out.push_back ({ cat, s, 0, (firstOnDrum ? 0.84f : 0.72f) + 0.1f * f, Role::Tom });
            }
            if (! steps.empty() && (fig == TDescend || fig == TLinear) && kickEnd < 0.5f && ! has (out, BrkCat::Kick, steps.back()))
                out.push_back ({ BrkCat::Kick, steps.back(), 0, 0.8f, Role::Kick });
            out = tidy (out);
        }
    }

    // ------------------------------------------------------------------ dynamics
    std::vector<BreakHit> perform (const std::vector<Hits>& bars, const std::vector<int>& roles, const Recipe& r,
                                   const Controls& c, Rng& rng)
    {
        std::vector<BreakHit> out;
        const float h = c.humanise;
        const float idio = r.programmed ? 0.2f : 1.0f;
        std::array<float, 32> accent {};
        for (auto& a : accent) a = rng.range (-0.05f, 0.05f) * (0.3f + h) * idio;
        const int n = (int) roles.size();
        float drift = 0.0f;
        for (int bar = 0; bar < (int) bars.size(); ++bar)
        {
            std::array<bool, 16> bbAt {};
            for (const auto& x : bars[(size_t) bar]) if (isBackbeat (x) && x.sub == 0) bbAt[(size_t) x.step] = true;
            for (const auto& x : bars[(size_t) bar])
            {
                float level = x.level;
                if (x.role == Role::Time)
                {
                    level *= 1.0f + accent[(size_t) ((bar % 2) * 16 + x.step)];
                    if (bbAt[(size_t) x.step]) level += 0.04f;
                }
                if (n > 1 && bar == n - 1 && roles[(size_t) bar] == RT && x.role != Role::Fill && x.role != Role::Roll)
                    level *= 1.0f + 0.05f * ((float) x.step / 16.0f);
                // a small correlated drift, never independent noise
                drift = 0.75f * drift + 0.66f * (float) rng.gauss();
                const bool soft = x.cat == BrkCat::Ghost;
                float vel = level * 127.0f + drift * h * (soft ? 3.0f : 6.0f) * (r.programmed ? 0.25f : 1.0f);
                if (isBackbeat (x) && h * 20.0f > 5.0f) vel += 3.0f;
                BreakHit bh;
                bh.cat = x.cat; bh.bar = bar; bh.step = x.step; bh.sub = x.sub; bh.level = x.level;
                bh.role = (int) x.role;
                bh.vel = clampf (std::round (clampf (vel, 1.0f, 127.0f)) / 127.0f, 0.05f, 1.0f);
                out.push_back (bh);
            }
        }
        return out;
    }

    // ------------------------------------------------------------------ lanes
    enum class Lane { Kick, Snare, Clap, ClosedHat, OpenHat, Ride, Crash, Tom, Perc, None };

    Lane laneRole (const DrumLane& lane)
    {
        switch (lane.midiNote)
        {
            case 35: case 36:                         return Lane::Kick;
            case 38: case 40:                         return Lane::Snare;
            case 39:                                  return Lane::Clap;
            case 42: case 44:                         return Lane::ClosedHat;
            case 46:                                  return Lane::OpenHat;
            case 51: case 53: case 59:                return Lane::Ride;
            case 49: case 52: case 55: case 57:       return Lane::Crash;
            case 41: case 43: case 45: case 47: case 50: return Lane::Tom;
            case 48: return lane.name.containsIgnoreCase ("tom") ? Lane::Tom : Lane::None;   // the default kit's FX lane
            case 37: case 54: case 56: case 69: case 70:
            case 75: case 76: case 77:                return Lane::Perc;
            default:                                  return Lane::None;
        }
    }
}

// ===========================================================================

int numBreakeryRecipes() { return kNumRecipes; }

const char* breakeryRecipeName (int index)  { return kRecipes[juce::jlimit (0, kNumRecipes - 1, index)].name; }
const char* breakeryRecipeBlurb (int index) { return kRecipes[juce::jlimit (0, kNumRecipes - 1, index)].blurb; }

void applyBreakeryRecipeDefaults (GenSettings& g, int recipeIndex)
{
    const auto& r = kRecipes[juce::jlimit (0, kNumRecipes - 1, recipeIndex)];
    g.brkRecipe     = juce::jlimit (0, kNumRecipes - 1, recipeIndex);
    g.brkDensity    = r.density;
    g.brkComplexity = r.complexity;
    g.brkSync       = r.sync;
    g.brkGhosts     = r.ghosts;
    g.brkVariation  = r.variation;
    g.brkFills      = r.fills;
    g.brkToms       = r.toms;
}

std::vector<int> breakeryPlan (int recipeIndex, int bars)
{
    return planBars (bars, kRecipes[juce::jlimit (0, kNumRecipes - 1, recipeIndex)]);
}

std::vector<BreakHit> breakeryPhrase (const GenSettings& g, int bars)
{
    const auto& r = kRecipes[juce::jlimit (0, kNumRecipes - 1, g.brkRecipe)];
    const Controls c = controlsFrom (g, r);
    const juce::uint32 seed = g.seed;

    Rng planRng (seed, "plan"), foundRng (seed, "foundation"), supportRng (seed, "support");
    Rng beatPhrase (seed, "phrase-beat"), detailPhrase (seed, "phrase-detail"), crashRng (seed, "crash");
    Rng tomRng (seed, "toms"), feelRng (seed, "feel");

    const Plan plan = planSupport (r, c, planRng);
    Foundation f = foundation (r, c, foundRng);
    std::array<bool, 16> kicks {}, snare {};
    for (const auto& h : f.hits)
    {
        if (h.cat == BrkCat::Kick)  kicks[(size_t) h.step] = true;
        if (h.cat == BrkCat::Snare) snare[(size_t) h.step] = true;
    }
    Hits cell = f.hits;
    timekeeping (r, c, plan, snare, f.backbeats, supportRng, cell);
    ghostsAndPercussion (r, c, kicks, snare, f.backbeats, supportRng, cell);
    cell = tidy (cell);

    const auto roles = planBars (bars, r);
    const bool crashAtTop = crashRng.chance (r.crashP * (0.4f + c.fills));
    auto phrase = developPhrase (cell, roles, r, c, plan, beatPhrase, detailPhrase, crashAtTop);
    if (crashAtTop && roles.size() >= 2)
    {
        removeIf (phrase[0], [] (const Hit& h) { return (h.cat == BrkCat::Hat || h.cat == BrkCat::Ride) && h.step == 0 && h.sub == 0; });
        phrase[0].push_back ({ BrkCat::Crash, 0, 0, 0.85f, Role::Crash });
        phrase[0] = tidy (phrase[0]);
    }
    addToms (phrase, roles, r, c, tomRng);
    return perform (phrase, roles, r, c, feelRng);
}

void generateBreakery (Act& act, const GenSettings& g)
{
    if (act.drum.lanes.empty()) return;
    const int len = juce::jlimit (1, 64, act.length);
    const int layers = g.brkLayers & kBrkAll;
    if (layers == 0) return;

    // Lanes by role (first match wins); toms high to low.
    int kick = -1, snare = -1, clap = -1, chh = -1, ohh = -1, ride = -1, crash = -1, perc = -1;
    std::vector<int> toms;
    for (const auto& lane : act.drum.lanes)
    {
        const int n = lane.midiNote;
        switch (laneRole (lane))
        {
            case Lane::Kick:      if (kick  < 0) kick  = n; break;
            case Lane::Snare:     if (snare < 0) snare = n; break;
            case Lane::Clap:      if (clap  < 0) clap  = n; break;
            case Lane::ClosedHat: if (chh   < 0) chh   = n; break;
            case Lane::OpenHat:   if (ohh   < 0) ohh   = n; break;
            case Lane::Ride:      if (ride  < 0) ride  = n; break;
            case Lane::Crash:     if (crash < 0) crash = n; break;
            case Lane::Perc:      if (perc  < 0) perc  = n; break;
            case Lane::Tom:       toms.push_back (n);       break;
            default: break;
        }
    }
    std::sort (toms.begin(), toms.end(), std::greater<int>());
    if (snare < 0) snare = clap;                 // a clap carries the backbeat when there is no snare
    if (chh < 0) chh = ride;                     // the ride keeps time when there are no hats
    if (ride < 0) ride = chh;
    if (perc < 0 && clap >= 0 && clap != snare) perc = clap;

    auto laneFor = [&] (BrkCat c) -> int
    {
        switch (c)
        {
            case BrkCat::Kick:  return (layers & kBrkKick)    ? kick  : -1;
            case BrkCat::Snare:
            case BrkCat::Ghost: return (layers & kBrkSnare)   ? snare : -1;
            case BrkCat::Hat:   return (layers & kBrkCymbals) ? chh   : -1;
            case BrkCat::Open:  return (layers & kBrkCymbals) ? ohh   : -1;
            case BrkCat::Ride:  return (layers & kBrkCymbals) ? ride  : -1;
            case BrkCat::Crash: return (layers & kBrkCymbals) ? crash : -1;
            case BrkCat::Perc:  return (layers & kBrkPerc)    ? perc  : -1;
            case BrkCat::HTom: case BrkCat::MTom: case BrkCat::LTom:
            {
                if (! (layers & kBrkToms) || toms.empty()) return -1;
                if (c == BrkCat::HTom) return toms.front();
                if (c == BrkCat::LTom) return toms.back();
                return toms[toms.size() / 2];
            }
        }
        return -1;
    };

    // The lanes this run owns: only these are cleared and written.
    std::vector<int> owned;
    for (BrkCat c : { BrkCat::Kick, BrkCat::Snare, BrkCat::Hat, BrkCat::Open, BrkCat::Ride, BrkCat::Crash,
                      BrkCat::Perc, BrkCat::HTom, BrkCat::MTom, BrkCat::LTom })
        if (const int n = laneFor (c); n >= 0 && std::find (owned.begin(), owned.end(), n) == owned.end())
            owned.push_back (n);
    if (owned.empty()) return;
    auto isOwned = [&owned] (int pitch) { return std::find (owned.begin(), owned.end(), pitch) != owned.end(); };

    for (int s = 0; s < len; ++s)
    {
        auto& st = act.steps[(size_t) s];
        const bool hadAny = ! st.notes.empty();
        st.notes.erase (std::remove_if (st.notes.begin(), st.notes.end(),
                                        [&] (const Note& n) { return isOwned (n.pitch); }), st.notes.end());
        // A ratchet on a step that held only our lanes was ours (or is now
        // meaningless): reset it, so an old roll does not retrigger new hits.
        if (hadAny && st.notes.empty()) st.ratchetCount = st.ratchetSpan = 1;
    }

    const int bars = juce::jlimit (1, 4, (len + 15) / 16);
    const auto hits = breakeryPhrase (g, bars);

    auto inLane = [&act] (int pitch, int s)
    {
        if (const int li = drumLaneIndexForPitch (act, pitch); li >= 0)
            return s < laneLength (act, act.drum.lanes[(size_t) li]);
        return true;
    };

    // Strokes per (step, lane): main hit plus sub-step strokes (rolls, drags).
    struct Strokes { int pitch; float vel; int subs; bool main; };
    std::vector<std::vector<Strokes>> perStep ((size_t) len);
    for (const auto& h : hits)
    {
        const int s = h.bar * 16 + h.step;
        if (s >= len) continue;
        const int pitch = laneFor (h.cat);
        if (pitch < 0 || ! inLane (pitch, s)) continue;
        auto& v = perStep[(size_t) s];
        auto it = std::find_if (v.begin(), v.end(), [pitch] (const Strokes& x) { return x.pitch == pitch; });
        if (it == v.end()) { v.push_back ({ pitch, 0.0f, 0, false }); it = v.end() - 1; }
        if (h.sub == 0) { it->main = true; it->vel = juce::jmax (it->vel, h.vel); }
        else            { ++it->subs; if (! it->main) it->vel = juce::jmax (it->vel, h.vel); }
    }

    for (int s = 0; s < len; ++s)
    {
        auto& st = act.steps[(size_t) s];
        auto& v = perStep[(size_t) s];
        if (v.empty()) continue;
        // A ratchet is per step: only take a roll when one lane is all the step plays.
        int rolling = -1;
        if (v.size() == 1 && v[0].main && v[0].subs > 0 && st.notes.empty()) rolling = 0;
        for (size_t i = 0; i < v.size(); ++i)
        {
            const auto& x = v[i];
            if (! x.main) continue;   // a lone 32nd (a drag) has no step of its own: dropped
            st.notes.push_back ([&] { Note n; n.pitch = x.pitch; n.velocity = juce::jlimit (0.05f, 1.0f, x.vel); n.gate = 0.4f; return n; }());
        }
        if (rolling >= 0)
            st.ratchetCount = juce::jlimit (2, 4, 1 + v[0].subs);
            st.ratchetSpan  = 1;
    }
}

} // namespace gridtheory
