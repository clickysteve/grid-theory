// Generators.cpp: see Generators.h for the musical design.

#include "Generators.h"
#include "Breakery.h"
#include "NewMaterial.h"
#include "ActVoices.h"
#include <cstring>
#include "ChordTrack.h"
#include "ScaleUtil.h"
#include "SeqHelpers.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace gridtheory
{

namespace
{
    // SplitMix64: tiny, fast, and well distributed even for adjacent seeds,
    // which matters because DICE seeds are often consecutive numbers.
    struct Rng
    {
        juce::uint64 s;
        Rng (juce::uint32 seed, juce::uint32 salt)
            : s (((juce::uint64) seed << 32) ^ ((juce::uint64) salt * 0x9E3779B97F4A7C15ULL) ^ 0x632BE59BD9B4E019ULL)
        { next(); }

        juce::uint32 next()
        {
            s += 0x9E3779B97F4A7C15ULL;
            juce::uint64 z = s;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            return (juce::uint32) ((z ^ (z >> 31)) >> 32);
        }
        float uni()                    { return (float) (next() >> 8) * (1.0f / 16777216.0f); }
        bool  chance (float p)         { return uni() < p; }
        float range (float a, float b) { return a + (b - a) * uni(); }
        int   below (int n)            { return n <= 1 ? 0 : (int) (next() % (juce::uint32) n); }

        // Index drawn in proportion to the weights; -1 if they are all zero.
        template <size_t N>
        int weighted (const std::array<float, N>& w)
        {
            float total = 0.0f;
            for (float x : w) total += juce::jmax (0.0f, x);
            if (total <= 0.0f) return -1;
            float r = uni() * total;
            for (size_t i = 0; i < N; ++i)
            {
                r -= juce::jmax (0.0f, w[i]);
                if (r <= 0.0f && w[i] > 0.0f) return (int) i;
            }
            for (size_t i = N; i-- > 0;) if (w[i] > 0.0f) return (int) i;
            return -1;
        }
    };

    // Metrical weights of a 4/4 bar at 1/16 (Longuet-Higgins & Lee: 0 is the
    // strongest). strength() is the positive form, 1..5.
    constexpr int kMetric[16] = { 0, -4, -3, -4, -2, -4, -3, -4, -1, -4, -3, -4, -2, -4, -3, -4 };
    inline int strength (int step) { return 5 + kMetric[((step % 16) + 16) % 16]; }

    inline float lerp (float a, float b, float t) { return a + (b - a) * t; }

    inline int rev8 (int v)
    {
        v &= 0xFF;
        v = ((v & 0xF0) >> 4) | ((v & 0x0F) << 4);
        v = ((v & 0xCC) >> 2) | ((v & 0x33) << 2);
        v = ((v & 0xAA) >> 1) | ((v & 0x55) << 1);
        return v;
    }

    Note makeNote (int pitch, float vel, float gate, int lengthSteps = 1)
    {
        Note n;
        n.pitch       = juce::jlimit (0, 127, pitch);
        n.velocity    = juce::jlimit (0.05f, 1.0f, vel);
        n.gate        = gate;
        n.lengthSteps = juce::jmax (1, lengthSteps);
        return n;
    }

    int activeLength (const Act& act) { return juce::jlimit (1, 64, act.length); }
}

int syncopationLHL (const std::array<bool, 16>& onsets)
{
    int idx[16], n = 0;
    for (int i = 0; i < 16; ++i) if (onsets[(size_t) i]) idx[n++] = i;
    if (n == 0) return 0;
    int total = 0;
    for (int k = 0; k < n; ++k)
    {
        const int i = idx[k];
        const int j = (k + 1 < n) ? idx[k + 1] : idx[0] + 16;
        int rest = -100;
        for (int p = i + 1; p < j; ++p) rest = juce::jmax (rest, kMetric[p % 16]);
        if (rest > kMetric[i]) total += rest - kMetric[i];
    }
    return total;
}

// ===========================================================================
// Chords
// ===========================================================================

namespace
{
    ChordMap chordMapBySourceStep (const Act& src);
}

ChordMap chordMapFromAct (const Act& src, int targetRateDivision)
{
    const ChordMap bySrc = chordMapBySourceStep (src);
    if (! bySrc.any) return bySrc;
    const int srcRate = juce::jlimit (1, 64, src.seqRateDivision);
    const int tgtRate = juce::jlimit (1, 64, targetRateDivision);
    const int srcLen  = activeLength (src);
    ChordMap m;
    m.any = true;
    for (int i = 0; i < 64; ++i)
    {
        // Integer maths: step i of the target starts i/tgtRate bars in.
        const int at = (int) (((juce::int64) i * srcRate / tgtRate) % srcLen);
        m.pcs[(size_t) i]  = bySrc.pcs[(size_t) at];
        m.root[(size_t) i] = bySrc.root[(size_t) at];
    }
    return m;
}

namespace
{
ChordMap chordMapBySourceStep (const Act& src)
{
    ChordMap m;
    m.root.fill (-1);
    const int len = activeLength (src);
    std::array<int, 64> lowest;
    lowest.fill (1000);

    for (int s = 0; s < len; ++s)
        for (const auto& n : src.steps[(size_t) s].notes)
            for (int k = 0; k < juce::jmax (1, n.lengthSteps); ++k)
            {
                const int at = (s + k) % len;
                m.pcs[(size_t) at][(size_t) (((n.pitch % 12) + 12) % 12)] = true;
                lowest[(size_t) at] = juce::jmin (lowest[(size_t) at], n.pitch);
            }

    auto hasChord = [&m] (int s) {
        for (bool b : m.pcs[(size_t) s]) if (b) return true;
        return false;
    };

    int firstWith = -1;
    for (int s = 0; s < len && firstWith < 0; ++s) if (hasChord (s)) firstWith = s;
    if (firstWith < 0) return m;
    m.any = true;

    // Fill gaps forward from the last chord, wrapping round the loop.
    auto lastPcs = m.pcs[(size_t) firstWith];
    int  lastLow = lowest[(size_t) firstWith];
    for (int k = 0; k < len; ++k)
    {
        const int s = (firstWith + k) % len;
        if (hasChord (s)) { lastPcs = m.pcs[(size_t) s]; lastLow = lowest[(size_t) s]; }
        else              { m.pcs[(size_t) s] = lastPcs; lowest[(size_t) s] = lastLow; }
        m.root[(size_t) s] = chordRootOf (m.pcs[(size_t) s], ((lowest[(size_t) s] % 12) + 12) % 12);
    }
    for (int s = len; s < 64; ++s) { m.pcs[(size_t) s] = m.pcs[(size_t) (s % len)]; m.root[(size_t) s] = m.root[(size_t) (s % len)]; }
    return m;
}
} // namespace

// ===========================================================================
// Chords
// ===========================================================================

namespace
{
    enum ChordStyle { kChordClassic = 0, kChordWander, kChordBorrowed, kChordJazz, kChordTonnetz, kChordWalk };
    const char* const kChordStyleNames[] = { "Classic", "Wander", "Borrowed", "Jazz", "Tonnetz", "Walk" };

    enum Quality { kMaj, kMin, kDim, kDom, kHalfDim };

    // A chord as semitones above the key, or as a scale degree (row >= 0),
    // which is then stacked in the Act's own scale.
    // `notes` instead gives the chord's exact notes, semitones above the key.
    struct ChordSpec { int row = -1; int semis = 0; Quality q = kMaj; std::vector<int> notes {}; };

    // WALK: from one three-note chord to the next by moving a single note one
    // or two semitones (voice leading as in Harrington 1200 and neo-Riemannian
    // theory, with diminished, augmented and sus chords as stops too).
    bool isWalkChord (const std::vector<int>& n)
    {
        int m = 0;
        for (int v : n) m |= 1 << (((v % 12) + 12) % 12);
        for (int r = 0; r < 12; ++r)
        {
            const int up = ((m >> r) | (m << (12 - r))) & 0xFFF;    // as seen from note r
            for (int k : { 0x091, 0x089, 0x049, 0x111, 0x0A1, 0x085 }) if (up == k) return true;
        }
        return false;
    }

    struct WalkStep { int voice, move; float weight; };

    std::vector<WalkStep> walkSteps (const std::vector<int>& from, int mask, int lastVoice)
    {
        std::vector<WalkStep> out;
        for (int v = 0; v < (int) from.size(); ++v)
            for (int d : { -2, -1, 1, 2 })
            {
                auto to = from;
                to[(size_t) v] += d;
                if (to.front() < -5 || to.back() > 19 || ! std::is_sorted (to.begin(), to.end())
                    || std::adjacent_find (to.begin(), to.end()) != to.end() || ! isWalkChord (to)) continue;
                float w = 1.0f;
                int outside = 0;
                for (int n : to) outside += ((mask >> (((n % 12) + 12) % 12)) & 1) != 0 ? 0 : 1;
                w *= outside == 0 ? 1.0f : outside == 1 ? 0.45f : 0.2f;
                if (v == lastVoice) w *= 0.35f;      // pass the movement around
                out.push_back ({ v, d, w });
            }
        return out;
    }

    std::vector<ChordSpec> walkProgression (const std::vector<int>& home, int mask, int count, juce::uint32 seed)
    {
        std::vector<ChordSpec> best;
        // Prefer a walk whose last chord is one move from the first, so the
        // loop goes round without a jump.
        for (int attempt = 0; attempt < 60; ++attempt)
        {
            Rng rng (seed + (juce::uint32) attempt * 977u, 43);
            std::vector<ChordSpec> out;
            auto at = home;
            int last = -1;
            for (int c = 0; c < count; ++c)
            {
                if (c > 0)
                {
                    const auto steps = walkSteps (at, mask, last);
                    if (steps.empty()) break;
                    float total = 0.0f;
                    for (const auto& s : steps) total += s.weight;
                    float roll = rng.uni() * total;
                    size_t pick = 0;
                    while (pick + 1 < steps.size() && (roll -= steps[pick].weight) > 0.0f) ++pick;
                    at[(size_t) steps[pick].voice] += steps[pick].move;
                    last = steps[pick].voice;
                }
                ChordSpec spec;
                spec.notes = at;
                out.push_back (spec);
            }
            if ((int) out.size() < count) continue;
            int moved = 0, repeats = 0;
            for (size_t v = 0; v < home.size(); ++v) moved += at[v] != home[v] ? 1 : 0;
            for (size_t i = 2; i < out.size(); ++i) repeats += out[i].notes == out[i - 2].notes ? 1 : 0;
            if (best.empty()) best = out;
            if (moved == 1 && repeats == 0) return out;
        }
        return best;
    }

    void chordTones (Quality q, int colour, std::vector<int>& out)
    {
        const bool minorish = q == kMin || q == kDim || q == kHalfDim;
        const int third = minorish ? 3 : 4;
        const int fifth = (q == kDim || q == kHalfDim) ? 6 : 7;
        const int seventh = q == kMaj ? 11 : q == kDim ? 9 : 10;
        out = { 0, colour == 3 ? 5 : third, fifth };
        if (colour == 1 || colour == 2) out.push_back (seventh);
        if (colour == 2)                out.push_back (14);
    }

    // Diatonic walk: tonic goes anywhere, the pre-dominants lead to the
    // dominants, the dominants lead home. Weights by 0-based degree.
    int nextDegree (int from, bool minor, Rng& rng)
    {
        static const std::array<float, 7> majorW[7] = {
            { 0, .5f, .4f, 1, .9f, 1, .1f },   { .2f, 0, .2f, .3f, 1.2f, .2f, .3f },
            { .1f, .5f, 0, .9f, .1f, 1, 0 },   { .8f, .6f, .1f, 0, 1, .3f, .1f },
            { 1.1f, .1f, .2f, .5f, 0, .8f, 0 }, { .2f, .7f, .4f, 1, .6f, 0, 0 },
            { 1.2f, 0, .4f, 0, 0, .3f, 0 } };
        static const std::array<float, 7> minorW[7] = {
            { 0, .15f, .6f, .9f, .6f, 1, .9f }, { .1f, 0, 0, .1f, 1.2f, 0, .2f },
            { .2f, .1f, 0, .6f, .1f, .9f, .7f }, { .7f, .1f, .3f, 0, .8f, .4f, .8f },
            { 1.1f, 0, .1f, .3f, 0, .7f, .2f }, { .3f, .2f, .7f, .5f, .3f, 0, 1 },
            { .9f, 0, .8f, .3f, .1f, .8f, 0 } };
        return juce::jmax (0, rng.weighted ((minor ? minorW : majorW)[juce::jlimit (0, 6, from)]));
    }

    std::vector<ChordSpec> makeProgression (const GenSettings& g, bool minor, int deg, int mask, int count)
    {
        std::vector<ChordSpec> out;
        const int gen = juce::jmax (0, g.generation);
        const int style = juce::jlimit (0, numChordStyles() - 1, g.chordStyle);

        if (style == kChordClassic || (style == kChordWander && deg != 7))
        {
            // Progressions as 0-based scale degrees. Scales with a minor third
            // get the minor set (i, VI, III, VII...), the rest the major set.
            static const int majorProgs[][4] = {
                { 0, 4, 5, 3 }, { 5, 3, 0, 4 }, { 0, 5, 3, 4 }, { 1, 4, 0, 0 },
                { 0, 3, 4, 3 }, { 0, 2, 3, 4 }, { 3, 4, 2, 5 }, { 0, 3, 0, 4 },
            };
            static const int minorProgs[][4] = {
                { 0, 5, 2, 6 }, { 0, 3, 4, 0 }, { 0, 6, 5, 6 }, { 0, 5, 3, 4 },
                { 0, 2, 6, 5 }, { 0, 3, 6, 2 }, { 5, 6, 0, 0 }, { 0, 6, 3, 4 },
            };
            constexpr int numProgs = 8;
            Rng rng (g.seed, 41);
            const int which = rng.below (numProgs) + gen;
            for (int c = 0; c < count; ++c)
                // Eight changes run two progressions back to back.
                out.push_back ({ (minor ? minorProgs : majorProgs)[(which + c / 4) % numProgs][c % 4], 0, kMaj });
            return out;
        }

        Rng rng (g.seed ^ (juce::uint32) (gen * 7919), 42);
        if (style == kChordWander || style == kChordBorrowed)
        {
            // Major-key chords borrowed from the minor (iv, bVI, bVII, bIII)
            // and minor-key ones from the major and Phrygian (IV, V, bII).
            struct Sub { int degree, semis; Quality q; };
            static const Sub majorSubs[] = { { 3, 5, kMin }, { 5, 8, kMaj }, { 4, 10, kMaj }, { 2, 3, kMaj }, { 1, 8, kMaj } };
            static const Sub minorSubs[] = { { 3, 5, kMaj }, { 4, 7, kDom }, { 1, 1, kMaj }, { 6, 7, kDom }, { 5, 9, kDim } };
            static const int majorSemis[7] = { 0, 2, 4, 5, 7, 9, 11 };
            static const Quality majorQ[7] = { kMaj, kMin, kMin, kMaj, kMaj, kMin, kDim };
            static const int minorSemis[7] = { 0, 2, 3, 5, 7, 8, 10 };
            static const Quality minorQ[7] = { kMin, kDim, kMaj, kMin, kMin, kMaj, kMaj };

            int at = rng.chance (0.75f) ? 0 : (minor ? 5 : 3);
            bool borrowed = false;
            for (int c = 0; c < count; ++c)
            {
                if (c > 0) at = nextDegree (at, minor, rng);
                // Land somewhere that wants to go round again.
                if (c == count - 1 && count > 2 && at == 0) at = minor ? 6 : 4;
                ChordSpec spec { at, 0, kMaj };
                if (style == kChordBorrowed)
                {
                    spec = { -1, (minor ? minorSemis : majorSemis)[at], (minor ? minorQ : majorQ)[at] };
                    // At least one borrowed chord per progression.
                    if (c > 0 && (rng.chance (0.45f) || (! borrowed && c == count - 1)))
                        for (const auto& sub : minor ? minorSubs : majorSubs)
                            if (sub.degree == at) { spec = { -1, sub.semis, sub.q }; borrowed = true; break; }
                }
                out.push_back (spec);
            }
            return out;
        }

        if (style == kChordJazz)
        {
            using P = std::array<ChordSpec, 4>;
            auto c = [] (int semis, Quality q) { return ChordSpec { -1, semis, q }; };
            const P majors[] = {
                P { c (2, kMin), c (7, kDom), c (0, kMaj), c (9, kDom) },
                P { c (0, kMaj), c (9, kMin), c (2, kMin), c (7, kDom) },
                P { c (4, kMin), c (9, kDom), c (2, kMin), c (7, kDom) },
                P { c (0, kMaj), c (0, kDom), c (5, kMaj), c (5, kMin) },
                P { c (5, kMaj), c (10, kDom), c (0, kMaj), c (9, kMin) },
                P { c (0, kMaj), c (3, kMaj), c (8, kMaj), c (1, kMaj) },
            };
            const P minors[] = {
                P { c (2, kHalfDim), c (7, kDom), c (0, kMin), c (0, kMin) },
                P { c (0, kMin), c (8, kMaj), c (2, kHalfDim), c (7, kDom) },
                P { c (5, kMin), c (10, kDom), c (3, kMaj), c (8, kMaj) },
                P { c (0, kMin), c (5, kMin), c (8, kDom), c (7, kDom) },
                P { c (0, kMin), c (10, kDom), c (8, kMaj), c (7, kDom) },
                P { c (0, kMin), c (3, kMaj), c (2, kHalfDim), c (7, kDom) },
            };
            while ((int) out.size() < count)
            {
                const auto& prog = (minor ? minors : majors)[rng.below (6)];
                for (auto spec : prog)
                {
                    // Tritone substitution of a dominant.
                    if (spec.q == kDom && rng.chance (0.25f)) spec.semis = (spec.semis + 6) % 12;
                    out.push_back (spec);
                }
            }
            out.resize ((size_t) count);
            return out;
        }

        if (style == kChordWalk)
            return walkProgression ({ 0, minor ? 3 : 4, 7 }, mask, count, g.seed ^ (juce::uint32) (gen * 7919));

        // Tonnetz: each change is a parallel, leading-tone or relative move,
        // so two of the three notes stay put and the harmony drifts anywhere.
        ChordSpec at { -1, 0, minor ? kMin : kMaj };
        out.push_back (at);
        int lastMove = -1;
        while ((int) out.size() < count)
        {
            int move = rng.below (3);
            if (move == lastMove) move = (move + 1 + rng.below (2)) % 3;   // undoing it goes nowhere
            lastMove = move;
            const bool maj = at.q == kMaj;
            if (move == 1)      at.semis += maj ? 4 : -4;   // L
            else if (move == 2) at.semis += maj ? -3 : 3;   // R
            at.semis = ((at.semis % 12) + 12) % 12;
            at.q = maj ? kMin : kMaj;
            out.push_back (at);
        }
        return out;
    }
}

int numChordStyles() { return (int) (sizeof (kChordStyleNames) / sizeof (kChordStyleNames[0])); }
const char* chordStyleName (int index) { return kChordStyleNames[juce::jlimit (0, numChordStyles() - 1, index)]; }

void generateChords (Act& act, const GenSettings& g)
{
    const int  len = activeLength (act);
    const auto def = scaleDefinition (act.scale);
    const int  deg = def.count;
    const bool minor = deg >= 3 && def.steps[2] == 3;
    const int  count = juce::jlimit (1, juce::jmin (8, len), g.chordCount);
    const auto prog  = makeProgression (g, minor, deg, scaleMask (act.scale), count);

    const float dens   = juce::jlimit (0.0f, 1.0f, g.melDensity);
    const float smooth = juce::jlimit (0.0f, 1.0f, g.melSmooth);
    const int   colour = juce::jlimit (0, 3, g.chordColour);
    const int   baseOct = juce::jlimit (1, 7, g.melOctave);
    const int   per    = juce::jmax (1, len / count);

    auto pitchOfRow = [&] (int row) {
        const int oct = row >= 0 ? row / deg : -((-row + deg - 1) / deg);
        const int d   = row - oct * deg;
        return act.key + 12 * (baseOct + oct) + def.steps[d];
    };

    for (int s = 0; s < len; ++s) act.steps[(size_t) s].notes.clear();

    std::vector<int> prev;
    for (int c = 0; c < count; ++c)
    {
        const int start = c * per;
        if (start >= len) break;
        const int span = (c == count - 1) ? len - start : per;

        // The chord in close position, then the inversion nearest the last
        // chord when SMOOTH asks for voice leading.
        std::vector<int> chord;
        const auto& spec = prog[(size_t) c];
        if (! spec.notes.empty())
        {
            for (int n : spec.notes) chord.push_back (act.key + 12 * baseOct + n);
            if (colour == 1 || colour == 2) chord.push_back (chord.front() - 12);     // a bass note under the walk
        }
        else if (spec.row >= 0)
        {
            // Stacked thirds in the Act's scale.
            for (int off : colour == 3 ? std::initializer_list<int> { 0, 3, 4 }
                                       : std::initializer_list<int> { 0, 2, 4 })
                chord.push_back (pitchOfRow (spec.row + off));
            if (colour == 1 || colour == 2 || (colour == 0 && dens > 0.66f))
                chord.push_back (pitchOfRow (spec.row + 6));
            if (colour == 2) chord.push_back (pitchOfRow (spec.row + 8));
        }
        else
        {
            chordTones (spec.q, colour == 0 && g.chordStyle == kChordJazz ? 1 : colour, chord);
            for (int& p : chord) p += act.key + 12 * baseOct + spec.semis;
        }
        const int voices = (int) chord.size();

        if (! prev.empty() && smooth > 0.3f && spec.notes.empty())
        {
            auto cost = [&prev] (const std::vector<int>& ch) {
                int t = 0;
                for (size_t i = 0; i < ch.size(); ++i) t += std::abs (ch[i] - prev[juce::jmin (i, prev.size() - 1)]);
                return t;
            };
            std::vector<int> best = chord, cand = chord;
            for (int inv = 0; inv < voices * 2; ++inv)
            {
                // Next inversion up, and the same shape an octave down.
                std::rotate (cand.begin(), cand.begin() + 1, cand.end());
                cand.back() += 12;
                std::sort (cand.begin(), cand.end());
                for (int shift : { 0, -12 })
                {
                    std::vector<int> t = cand;
                    for (int& p : t) p += shift;
                    if (t.front() >= 36 && t.back() <= 96 && cost (t) < cost (best)) best = t;
                }
            }
            chord = best;
        }
        prev = chord;

        // Rhythm.
        std::vector<std::pair<int, int>> hits;   // (offset, length)
        if (dens < 0.4f) hits.push_back ({ 0, span });
        else
        {
            for (int o = 0; o < span; o += 4) hits.push_back ({ o, juce::jmin (dens < 0.7f ? 4 : 2, span - o) });
            if (dens > 0.8f)
                for (int o = 2; o < span; o += 8) hits.push_back ({ o, juce::jmin (2, span - o) });
        }
        for (const auto& [off, ln] : hits)
        {
            const float vel = (off % 4 == 0) ? 0.78f : 0.6f;
            for (int p : chord)
                act.steps[(size_t) (start + off)].notes.push_back (
                    makeNote (p, vel, dens < 0.4f ? 0.98f : 0.85f, juce::jmax (1, ln)));
        }
    }
}

// ===========================================================================
// Melody: Turing Machine
// ===========================================================================

void generateMelody (Act& act, const GenSettings& g, const ChordMap* chords)
{
    const int  len    = activeLength (act);
    const auto def    = scaleDefinition (act.scale);
    const int  deg    = def.count;
    const bool bass   = (g.melRole == 1);
    const int  L      = juce::jlimit (2, 16, g.melLength);
    // CHANGE maps to a per-clock flip probability that peaks at 50%: that is
    // already fully random bits (a 100% flip would just invert the loop), and
    // the square keeps the low end gentle, so 10-20% drifts slowly the way a
    // Turing Machine near "locked" does.
    const float changeKnob = juce::jlimit (0.0f, 1.0f, g.melChange);
    const float change     = 0.5f * changeKnob * changeKnob;
    const float dens   = juce::jlimit (0.0f, 1.0f, g.melDensity);
    const float smooth = juce::jlimit (0.0f, 1.0f, g.melSmooth);
    const int  span   = bass ? deg : juce::jlimit (1, 3, g.melRange) * deg;
    const int  baseOct = juce::jlimit (1, 7, bass ? g.melOctave - 2 : g.melOctave);
    const int  leapLimit = juce::jmax (2, (int) std::lround (lerp ((float) span, 2.0f, smooth)));
    const bool follow = (chords != nullptr && chords->any);

    Rng init (g.seed, 1), flips (g.seed, 2);
    juce::uint32 reg = init.next() & 0xFFFFu;
    if (reg == 0) reg = 0xACE1u;

    auto clock = [&]
    {
        juce::uint32 fb = (reg >> (L - 1)) & 1u;
        if (change > 0.0f && flips.chance (change)) fb ^= 1u;
        reg = ((reg << 1) | fb) & 0xFFFFu;
    };

    // NEXT: let the machine run on for whole passes before writing, so each
    // generation is the loop as it has drifted by then (and a locked loop,
    // CHANGE 0, stays exactly the same).
    // Plus 16 priming clocks: the bits above the loop length are delayed
    // copies of the loop, and until 16 clocks have passed they still hold the
    // random start value, so a locked loop would not yet repeat.
    const int warm = 16 + juce::jmin (200000, juce::jmax (0, g.generation) * len);
    for (int k = 0; k < warm; ++k) clock();

    auto pcOfRow = [&] (int row) {
        row = juce::jmax (0, row);
        return (def.steps[row % deg] + act.key) % 12;
    };
    auto semisOfRow = [&] (int row) {
        row = juce::jmax (0, row);
        return def.steps[row % deg] + 12 * (row / deg);
    };
    // Row nearest to `around` whose pitch class is in the set.
    auto snapToSet = [&] (int around, const std::array<bool, 12>& set) {
        for (int d = 0; d <= deg; ++d)
            for (int sgn : { -1, 1 })
            {
                const int r = around + sgn * d;
                if (r >= 0 && r <= span && set[(size_t) pcOfRow (r)]) return r;
            }
        return around;
    };
    // Row in [0, span] whose pitch is closest to pitch class `pc` near `around`.
    auto rowForPc = [&] (int pc, int around) {
        int best = juce::jlimit (0, span, around), bestD = 1000;
        for (int r = 0; r <= span; ++r)
        {
            const int d = std::abs (((pcOfRow (r) - pc) % 12 + 12) % 12);
            const int dist = juce::jmin (d, 12 - d) * 100 + std::abs (r - around);
            if (dist < bestD) { bestD = dist; best = r; }
        }
        return best;
    };

    // The pitch class a phrase comes home to at step i.
    auto homePc = [&] (int i) {
        return (follow && chords->root[(size_t) i] >= 0) ? chords->root[(size_t) i] : act.key % 12;
    };
    // BASS: roots on the strong beats, then root / fifth / octave picked by
    // the register's top bits. Root is the chord's when following.
    auto bassRow = [&] (int i, int v) {
        const int rootPc   = homePc (i);
        const int rootRow  = rowForPc (rootPc, 0);
        const int fifthRow = rowForPc ((rootPc + 7) % 12, rootRow + 4);
        const int octRow = (rootRow + deg <= span) ? rootRow + deg : rootRow;
        const float move = juce::jlimit (0.0f, 1.0f, g.bassMove);
        if (strength (i) >= 4) return rootRow;
        if (v >= 128)       // the fifth or the octave; fewer of them below half way
            return (float) v < 256.0f - 256.0f * move ? rootRow : v < 192 ? fifthRow : octRow;
        // Above half way the root gives up some of its steps to the notes next to it.
        if ((float) v >= 256.0f * (1.0f - move)) return juce::jlimit (0, span, rootRow + 1 + (v & 1));
        return rootRow;
    };

    // NOTES: the scale thinned to its steadiest few, seen from the key.
    std::array<bool, 12> allowed {};
    const bool few = ! bass && g.melNotes < juce::jmin (8, deg);
    if (few)
    {
        int left = juce::jmax (2, g.melNotes);
        for (int semis : { 0, 7, 4, 3, 5, 2, 9, 10, 8, 11, 6, 1 })
            for (int d = 0; d < deg && left > 0; ++d)
                if (def.steps[d] == semis) { allowed[(size_t) ((semis + act.key) % 12)] = true; --left; }
    }
    // SHAPE: the height the line heads for at each point of the Act, 0..1.
    auto heightAt = [&] (int i)
    {
        const float t = len > 1 ? (float) i / (float) (len - 1) : 0.0f;
        switch (g.melShape)
        {
            case kShapeRise: return t;
            case kShapeFall: return 1.0f - t;
            case kShapeArch: return 1.0f - std::abs (2.0f * t - 1.0f);
            case kShapeDip:  return std::abs (2.0f * t - 1.0f);
            default:         return 0.5f;
        }
    };
    const float sync = juce::jlimit (0.0f, 1.0f, g.melSync);
    Rng again (g.seed, 4);

    std::array<bool, 64>  gated {};
    std::array<int, 64>   rows {};
    std::array<float, 64> vels {};
    std::array<int, 64>   vals {};
    int prevRow = -1;

    for (int i = 0; i < len; ++i)
    {
        clock();
        const int v  = (int) (reg & 0xFFu);
        const int gv = rev8 ((int) ((reg >> 3) & 0xFFu));
        const int st = strength (i);

        bool gate = dens > 0.001f
                 && ((float) gv / 255.0f) < dens + (float) (st - 3) * (0.08f - 0.26f * sync);
        if ((i % 16) == 0 && dens > 0.15f && (i == 0 || sync < 0.6f)) gate = true;     // downbeat anchor
        const bool repeats = again.chance (g.melRepeat);
        if (! gate) continue;

        int row;
        if (bass)
            row = bassRow (i, v);
        else
        {
            row = (int) std::lround ((float) v / 255.0f * (float) span);
            if (g.melShape != kShapeFree)
                row = (int) std::lround ((float) span * (0.7f * heightAt (i) + 0.3f * (float) v / 255.0f));

            // Octave folding: bring a leap back towards the last note without
            // changing the pitch class, so SMOOTH tames the line but keeps
            // the machine's melody recognisable.
            if (prevRow >= 0 && smooth > 0.0f)
            {
                while (row - prevRow > leapLimit && row - deg >= 0)    row -= deg;
                while (prevRow - row > leapLimit && row + deg <= span) row += deg;
                if (smooth > 0.75f && std::abs (row - prevRow) > leapLimit)
                    row = prevRow + (row > prevRow ? leapLimit : -leapLimit);
            }

            // Following chords: chord tones on the beat, anything in scale
            // between them (passing notes).
            if (follow && st >= 3)
                row = snapToSet (row, chords->pcs[(size_t) i]);
            else if (few)
                row = snapToSet (juce::jlimit (0, span, row), allowed);
            if (repeats && prevRow >= 0) row = prevRow;
        }

        row = juce::jlimit (0, span, row);
        gated[(size_t) i] = true;
        rows[(size_t) i]  = row;
        vals[(size_t) i]  = v;
        vels[(size_t) i]  = juce::jlimit (0.3f, 1.0f, 0.6f + 0.06f * (float) (st - 1)
                                                      + (((reg >> 5) & 1u) ? 0.08f : 0.0f));
        prevRow = row;
    }

    // PHRASE: four quarters of motif, answer, motif, cadence. The knob is how
    // much of the motif each later quarter takes over, step by step; the
    // machine's own notes fill the rest.
    const float phrase = juce::jlimit (0.0f, 1.0f, g.melPhrase);
    if (phrase > 0.0f && len >= 8)
    {
        Rng pr (g.seed, 3);
        const int seg = len / 4;
        std::array<float, 64> keep {};
        for (auto& k : keep) k = pr.uni();
        const int answerShift = pr.chance (0.5f) ? (pr.chance (0.5f) ? 1 : -1) * (1 + pr.below (2)) : 0;
        const float take = juce::jmin (1.0f, phrase * 1.6f);

        for (int i = seg; i < len; ++i)
        {
            const int part = juce::jmin (3, i / seg);
            const int from = (i - part * seg) % seg;
            const bool tail = 2 * from >= seg;
            // The answer and the cadence start like the motif and end their
            // own way; the return is the motif again.
            if (keep[(size_t) i] >= take || (part == 3 && tail)) continue;
            gated[(size_t) i] = gated[(size_t) from];
            if (! gated[(size_t) i]) continue;
            vals[(size_t) i] = vals[(size_t) from];
            vels[(size_t) i] = vels[(size_t) from];
            if (bass) rows[(size_t) i] = bassRow (i, vals[(size_t) i]);
            else
            {
                rows[(size_t) i] = juce::jlimit (0, span, rows[(size_t) from]
                                                          + (part == 1 && tail ? answerShift : 0));
                if (follow && strength (i) >= 3)
                    rows[(size_t) i] = snapToSet (rows[(size_t) i], chords->pcs[(size_t) i]);
            }
        }

        // Last note of a quarter: the answer hangs on the fifth, the cadence
        // comes home.
        auto endOn = [&] (int part, int semisAboveHome) {
            const int lo = part * seg, hi = part == 3 ? len : lo + seg;
            for (int i = hi; --i >= lo;)
                if (gated[(size_t) i])
                {
                    rows[(size_t) i] = rowForPc ((homePc (i) + semisAboveHome) % 12, rows[(size_t) i]);
                    return;
                }
        };
        if (dens > 0.001f)
        {
            if (! bass && phrase > 0.35f) endOn (1, 7);
            if (phrase >= 0.25f)          endOn (3, 0);
        }

        // The copies start wherever the motif did, so the joins can leap:
        // with SMOOTH up, move each note to the octave nearest the one before
        // it. The pitch class stays, so the motif and the endings survive.
        if (! bass && smooth > 0.0f)
        {
            int prev = -1;
            for (int i = 0; i < len; ++i)
            {
                if (! gated[(size_t) i]) continue;
                int& row = rows[(size_t) i];
                if (prev >= 0 && std::abs (row - prev) > leapLimit)
                {
                    int best = row;
                    for (int r = row % deg; r <= span; r += deg)
                        if (std::abs (r - prev) < std::abs (best - prev)) best = r;
                    row = best;
                }
                prev = row;
            }
        }
    }

    // The phrase's answer and its endings can step off the few notes chosen.
    if (few && ! follow)
        for (int i = 0; i < len; ++i)
            if (gated[(size_t) i]) rows[(size_t) i] = snapToSet (rows[(size_t) i], allowed);

    const float longer = 2.0f * juce::jlimit (0.0f, 1.0f, g.melLong) - 1.0f;     // -1..1, 0 = as below
    const float loud   = 2.0f * juce::jlimit (0.0f, 1.0f, g.melAccent);          // 1 = as made

    for (int i = 0; i < len; ++i)
        act.steps[(size_t) i].notes.clear();

    for (int i = 0; i < len; ++i)
    {
        if (! gated[(size_t) i]) continue;
        int gap = 0;
        while (i + 1 + gap < len && ! gated[(size_t) (i + 1 + gap)]) ++gap;

        int   lengthSteps = 1;
        float gate        = bass ? 0.7f : 0.6f;
        if (bass)
        {
            if (gap >= 1 && (vals[(size_t) i] & 1)) { lengthSteps = 2; gate = 0.8f; }
        }
        else if (dens < 0.75f && gap > 0)
        {
            lengthSteps = 1 + juce::jmin (gap, smooth > 0.5f ? 2 : 1);
            gate = 0.85f;
        }
        if (longer < 0.0f)
        {
            lengthSteps = juce::jmax (1, (int) std::lround ((float) lengthSteps * (1.0f + longer)));
            gate = juce::jmax (0.12f, gate * (1.0f + 0.8f * longer));
        }
        else if (longer > 0.0f)
        {
            lengthSteps = juce::jmax (lengthSteps, (int) std::lround (lerp ((float) lengthSteps, (float) (gap + 1), longer)));
            gate = lerp (gate, 0.98f, longer);
        }
        if (loud != 1.0f) vels[(size_t) i] = juce::jlimit (0.2f, 1.0f, 0.74f + (vels[(size_t) i] - 0.74f) * (loud < 1.0f ? loud : 1.0f + 2.0f * (loud - 1.0f)));

        const int pitch = act.key + 12 * baseOct + semisOfRow (rows[(size_t) i]);
        act.steps[(size_t) i].notes.push_back (makeNote (pitch, vels[(size_t) i], gate, lengthSteps));
    }
}

// ===========================================================================
// Acid
// ===========================================================================

void applyAcidDefaults (GenSettings& g)
{
    g.melRole    = kRoleAcid;
    g.melLength  = 16;
    g.melDensity = 0.75f;
    g.acidSlide  = 0.35f;
    g.acidAccent = 0.35f;
    g.acidJump   = 0.3f;
    g.acidColour = 0.4f;
}

void generateAcid (Act& act, const GenSettings& g, const ChordMap* chords)
{
    const int  len  = activeLength (act);
    const auto def  = scaleDefinition (act.scale);
    const int  deg  = def.count;
    const int  L    = juce::jlimit (2, 16, g.melLength);
    const int  base = act.key + 12 * juce::jlimit (1, 7, g.melOctave - 1);

    // One set of dice per step, so a knob only moves its own threshold and
    // the rest of the line stays put.
    struct Dice { float gate, pitch, accent, slide, jump; };
    std::array<Dice, 16> d {};
    {
        Rng rng (g.seed, 51);
        auto roll = [&rng] (Dice& x) { x = { rng.uni(), rng.uni(), rng.uni(), rng.uni(), rng.uni() }; };
        for (auto& x : d) roll (x);
        // NEXT re-rolls a couple of steps of the line per press.
        for (int k = 0; k < juce::jlimit (0, 10000, g.generation); ++k)
            for (int n = 0; n < 2; ++n) roll (d[(size_t) rng.below (L)]);
    }

    // Scale rows by how much they sound like acid: root, fifth, third,
    // seventh, then the rest. COLOUR opens the list up from the front.
    std::vector<int> pool { 0 };
    auto addNearest = [&] (int semis)
    {
        int best = -1, dist = 3;
        for (int i = 0; i < deg; ++i)
            if (const int e = std::abs (def.steps[i] - semis);
                e < dist && std::find (pool.begin(), pool.end(), i) == pool.end()) { best = i; dist = e; }
        if (best >= 0) pool.push_back (best);
    };
    for (int semis : { 7, 3, 10, 5, 1 }) addNearest (semis);
    for (int i = 0; i < deg; ++i)
        if (std::find (pool.begin(), pool.end(), i) == pool.end()) pool.push_back (i);
    const float colour = juce::jlimit (0.0f, 1.0f, g.acidColour);
    const int   use    = juce::jlimit (1, (int) pool.size(),
                                       2 + (int) std::lround (colour * (float) ((int) pool.size() - 2)));
    const float rootP  = lerp (0.6f, 0.25f, colour);

    const float dens = juce::jlimit (0.0f, 1.0f, g.melDensity);
    std::array<bool, 64> on {};
    std::array<int, 64>  pitch {};
    std::array<Dice, 64> dice {};
    Rng turn (g.seed, 52);
    for (int i = 0; i < len; ++i)
    {
        dice[(size_t) i] = d[(size_t) (i % L)];
        // An Act longer than the line gets a small turnaround at its end.
        if (len > L && i >= len - 4)
        {
            const Dice t { turn.uni(), turn.uni(), turn.uni(), turn.uni(), turn.uni() };
            if (t.gate < 0.6f) dice[(size_t) i] = t;
        }
        const auto& x = dice[(size_t) i];
        on[(size_t) i] = dens > 0.001f && (i % L == 0 || x.gate < dens + 0.05f * (float) (strength (i) - 2));

        const int row = x.pitch < rootP || use < 2
                      ? 0 : pool[(size_t) (1 + juce::jmin (use - 2, (int) ((x.pitch - rootP) / (1.0f - rootP)
                                                                             * (float) (use - 1))))];
        int p = base + def.steps[row];
        if (chords != nullptr && chords->any && chords->root[(size_t) i] >= 0)
        {
            // Move the line to the chord by scale steps, as the chord track
            // does, taking the shorter way round.
            const int rel = ((chords->root[(size_t) i] - act.key) % 12 + 12) % 12;
            int shift = rowForPitch (act.scale, act.key, act.key + rel, 0);
            if (2 * shift > deg) shift -= deg;
            p = shiftDegrees (p, act, shift);
        }
        const float jump = juce::jlimit (0.0f, 1.0f, g.acidJump) * 0.6f;
        if (x.jump < jump * 0.75f) p += 12;
        else if (x.jump < jump)    p -= 12;
        pitch[(size_t) i] = p;
    }

    for (int i = 0; i < len; ++i) act.steps[(size_t) i].notes.clear();
    for (int i = 0; i < len; ++i)
    {
        if (! on[(size_t) i]) continue;
        const auto& x = dice[(size_t) i];
        // The last step slides into the top of the loop.
        const bool slide = on[(size_t) ((i + 1) % len)] && x.slide < juce::jlimit (0.0f, 1.0f, g.acidSlide);
        Note n = makeNote (pitch[(size_t) i],
                           x.accent < juce::jlimit (0.0f, 1.0f, g.acidAccent) ? kAcidAccentVelocity
                                                                              : kAcidPlainVelocity,
                           slide ? 1.0f : 0.5f);
        n.slide = slide;
        act.steps[(size_t) i].notes.push_back (n);
    }
}

// ===========================================================================
// Entry point and locks
// ===========================================================================

void generateAct (Act& act, const GenSettings& settings, const ChordMap* chords)
{
    if (act.mode == Mode::Drum)
    {
        switch (settings.drumEngine)
        {
            case kEngineBreakery: generateBreakery (act, settings); break;
            case kEngineMap:      generateStyleMap (act, settings); break;
            case kEngineShapes:   generateShapes   (act, settings); break;
            case kEngineCounters: generateCounters (act, settings); break;
            default:              generateDrums    (act, settings); break;
        }
        return;
    }
    if (act.mode == Mode::Arp) act.arp.extraKeys = { { 0, 0 } };      // the new line brings its own keys
    if (act.mode == Mode::Poly && settings.melRole == kRoleChords) { generateChords (act, settings); return; }

    if (settings.melRole == kRoleShapes) { generateShapes (act, settings); return; }

    GenSettings g = settings;
    if (g.melRole == kRoleMuse)
    {
        if (g.lockRhythm) g.museRest = false;     // a pitch for every step, as below
        generateMuse (act, g);
        return;
    }
    // The old rhythm will be laid over this: give it a pitch for every step.
    if (g.lockRhythm) g.melDensity = 1.0f;
    if (act.mode == Mode::Mono && g.melRole == kRoleAcid) generateAcid (act, g, chords);
    else
    {
        if (g.melRole > kRoleBass) g.melRole = kRoleMelody;   // chords in Mono, acid in Poly
        generateMelody (act, g, chords);
    }
}

juce::uint64 stepsSignature (const std::array<GridStep, 64>& steps)
{
    juce::uint64 h = 1469598103934665603ull;
    auto mix = [&h] (juce::uint64 v)
    {
        for (int i = 0; i < 8; ++i)
        {
            h ^= (v >> (i * 8)) & 0xFFu;
            h *= 1099511628211ull;
        }
    };
    auto mixF = [&mix] (float f) { juce::uint32 b; std::memcpy (&b, &f, 4); mix (b); };

    for (const auto& st : steps)
    {
        mix ((juce::uint64) st.notes.size());
        for (const auto& n : st.notes)
        {
            mix ((juce::uint64) (juce::int64) n.pitch);
            mixF (n.velocity); mixF (n.gate); mixF (n.probability);
            mix ((juce::uint64) (juce::int64) n.lengthSteps);
            mix ((juce::uint64) ((n.slide ? 1 : 0) | (n.pinned ? 2 : 0) | ((n.repeats & 0xFF) << 2)));
            mix ((juce::uint64) (juce::int64) n.chordVoicingOverride);
            mix ((juce::uint64) (juce::int64) n.chordOctaveOverride);
        }
        mix ((juce::uint64) (juce::int64) st.ratchetCount);
        mix ((juce::uint64) (((st.ratchetCurve & 0xFF) << 16) | ((st.ratchetFade & 0xFF) << 8)
                             | (st.ratchetPitch & 0xFF) | ((juce::uint32) (st.ratchetSpan & 0xFF) << 24)));
        mix ((juce::uint64) st.trig.type);
        mix ((juce::uint64) (juce::int64) st.trig.ratioN);
        mix ((juce::uint64) (juce::int64) st.trig.ratioM);
        mixF (st.trig.percent);
        mix ((juce::uint64) st.pLocks.size());
        for (const auto& pl : st.pLocks)
        {
            mix ((juce::uint64) pl.paramID.hashCode64());
            mixF (pl.value);
        }
        mix ((juce::uint64) ((st.muted ? 1 : 0) | (st.chordStab ? 2 : 0)));
        mixF (st.timingNudge);
    }
    return h;
}

juce::uint64 genLockKey (const Act& act, const GenSettings& g, StepRange range)
{
    juce::uint64 lanes = 0;
    for (size_t i = 0; i < act.drum.lanes.size() && i < 32; ++i)
        if (act.drum.lanes[i].genLocked) lanes |= (juce::uint64) 1 << i;
    return lanes | (juce::uint64) (g.lockRhythm ? 1 : 0) << 32 | (juce::uint64) (g.lockPitch ? 1 : 0) << 33
         | (juce::uint64) (range.from & 63) << 40 | (juce::uint64) (range.to & 63) << 48;
}

void adoptGenSettings (Act& act, const GenSettings& g)
{
    if (act.mode == Mode::Mono && g.melRole == kRoleAcid && act.gen.melRole != kRoleAcid)
        act.slideStyle = kSlideLegato;
    act.gen = g;
}

void applyGenLocks (Act& act, const std::array<GridStep, 64>& before,
                    const GenSettings& g, StepRange range, bool pitchLocks)
{
    const int len = activeLength (act);
    if (act.mode == Mode::Drum)
    {
        auto locked = [&act] (const Note& n)
        {
            const int li = drumLaneIndexForPitch (act, n.pitch);
            return li >= 0 && act.drum.lanes[(size_t) li].genLocked;
        };
        for (int s = 0; s < 64; ++s)
        {
            auto& now = act.steps[(size_t) s];
            const auto& old = before[(size_t) s];
            now.notes.erase (std::remove_if (now.notes.begin(), now.notes.end(), locked), now.notes.end());
            bool any = false;
            for (const auto& n : old.notes) if (locked (n)) { now.notes.push_back (n); any = true; }
            // Repeats and conditions belong to the whole step: a locked hit
            // keeps the ones it had.
            if (any)
            {
                const auto notes = std::move (now.notes);
                now = old;
                now.notes = notes;
            }
        }
    }
    else if (pitchLocks && g.lockRhythm != g.lockPitch)
    {
        // The pattern that gives the rhythm, and the one that gives pitches.
        const auto made = act.steps;
        const auto& rhythm = g.lockRhythm ? before : made;
        const auto& pitches = g.lockRhythm ? made : before;
        std::vector<int> src;                       // steps with notes, in order
        for (int s = 0; s < len; ++s) if (! pitches[(size_t) s].notes.empty()) src.push_back (s);
        const bool anyRhythm = std::any_of (rhythm.begin(), rhythm.begin() + len,
                                            [] (const GridStep& x) { return ! x.notes.empty(); });
        if (! src.empty() && anyRhythm)             // nothing to keep yet: take what was made
        {
            size_t k = 0;
            for (int s = 0; s < len; ++s)
            {
                auto& out = act.steps[(size_t) s];
                out = rhythm[(size_t) s];
                if (out.notes.empty()) continue;
                int from = src[k % src.size()];
                if (g.lockRhythm)                   // the pitch made for this step, or the one before it
                {
                    from = src.front();
                    for (int x : src) if (x <= s) from = x;
                }
                ++k;
                const Note feel = out.notes.front();
                out.notes = pitches[(size_t) from].notes;
                for (auto& n : out.notes)
                {
                    n.velocity = feel.velocity;   n.gate = feel.gate;
                    n.slide = feel.slide;         n.lengthSteps = feel.lengthSteps;
                    n.repeats = feel.repeats;
                    n.probability = feel.probability;
                }
            }
        }
    }
    else if (pitchLocks && g.lockRhythm && g.lockPitch)
        act.steps = before;

    keepPinned (act, before, g, pitchLocks);

    for (int s = 0; s < 64; ++s)
        if (! range.contains (s)) act.steps[(size_t) s] = before[(size_t) s];
}

// ===========================================================================
// Beat
// ===========================================================================

namespace
{
    enum class Role { Kick, Snare, Clap, ClosedHat, OpenHat, Ride, Crash, Tom, Rim, Perc, None };

    Role roleForNote (int n)
    {
        switch (n)
        {
            case 35: case 36:                         return Role::Kick;
            case 38: case 40:                         return Role::Snare;
            case 39:                                  return Role::Clap;
            case 42: case 44:                         return Role::ClosedHat;
            case 46:                                  return Role::OpenHat;
            case 51: case 53: case 59:                return Role::Ride;
            case 49: case 52: case 55: case 57:       return Role::Crash;
            case 41: case 43: case 45: case 47:
            case 48: case 50:                         return Role::Tom;
            case 37:                                  return Role::Rim;
            case 54: case 56: case 69: case 70:
            case 75: case 76: case 77:                return Role::Perc;
            default:                                  return Role::None;
        }
    }

    enum HatMode { Hat8 = 0, Hat16 = 1, HatOffbeat = 2, HatShuffle = 3 };

    struct DrumStyle
    {
        const char* name;
        std::array<float, 16> kickW;
        int   fixedKick;          // -1 = none
        int   kickMin, kickMax;
        float syncLo, syncHi;
        bool  halfTime;           // backbeat on 3 instead of 2 and 4
        float displaceP;
        bool  fourFloor;
        int   hatMode;
        float ghostScale;
        bool  clapBackbeat;       // the backbeat is a clap when the kit has one
        float openHatP;
        float percP;
    };

    // Kick weights, counts and syncopation ranges for the breakbeat styles
    // come from The Breakery's style table; the four-on-the-floor and electro
    // styles are new here.
    const DrumStyle kStyles[] = {
        { "House",     { 0, 0, .1f, .1f, 0, 0, .15f, .1f, 0, 0, .1f, .1f, 0, 0, .25f, .15f },
          -1, 4, 6, 0, 4, false, 0.0f, true,  HatOffbeat, 0.2f, true,  0.8f, 0.25f },
        { "Techno",    { 0, .05f, .1f, .15f, 0, .05f, .1f, .15f, 0, .05f, .1f, .15f, 0, .05f, .2f, .2f },
          -1, 4, 6, 0, 5, false, 0.0f, true,  Hat16,      0.1f, true,  0.6f, 0.4f },
        { "Electro",   { 0, .1f, .3f, .8f, .1f, .2f, .7f, .3f, .2f, .3f, .8f, .4f, 0, .2f, .6f, .3f },
          -1, 3, 6, 2, 9, false, 0.05f, false, Hat16,     0.2f, true,  0.2f, 0.2f },
        { "Funk",      { 0, .15f, .9f, .45f, 0, .3f, .55f, .75f, .55f, .2f, .95f, .6f, 0, .3f, .55f, .4f },
          -1, 2, 6, 1, 9, false, 0.12f, false, Hat16,     1.0f, false, 0.35f, 0.1f },
        { "Hip-hop",   { 0, .05f, .55f, .25f, 0, .1f, .2f, .55f, .45f, .2f, .85f, .35f, 0, .1f, .35f, .35f },
          -1, 2, 5, 0, 7, false, 0.05f, false, Hat8,      0.5f, false, 0.2f, 0.1f },
        { "Boom bap",  { 0, .05f, .75f, .35f, 0, .05f, .15f, .6f, .35f, .15f, .9f, .55f, 0, .05f, .3f, .45f },
          -1, 2, 5, 1, 7, false, 0.02f, false, Hat8,      0.3f, false, 0.15f, 0.05f },
        { "Garage",    { 0, .05f, .4f, .55f, 0, .1f, .2f, .7f, .45f, .2f, .75f, .5f, 0, .1f, .25f, .35f },
          -1, 2, 4, 2, 8, false, 0.05f, false, HatShuffle, 0.4f, false, 0.4f, 0.3f },
        { "D&B",       { 0, .05f, .5f, .25f, 0, .05f, .2f, .3f, .05f, .1f, 0, .5f, 0, .05f, .2f, .3f },
          10, 2, 4, 1, 6, false, 0.05f, false, Hat8,      0.6f, false, 0.25f, 0.1f },
        { "Jungle",    { 0, .1f, .85f, .3f, 0, .25f, .25f, .35f, .3f, .2f, .9f, .85f, 0, .2f, .3f, .35f },
          -1, 2, 5, 2, 10, false, 0.25f, false, Hat16,    0.9f, false, 0.3f, 0.1f },
        { "Half-time", { 0, .1f, .6f, .5f, .3f, .2f, .55f, .6f, 0, .15f, .6f, .55f, .3f, .2f, .55f, .45f },
          -1, 1, 4, 1, 8, true,  0.06f, false, Hat16,     0.6f, false, 0.25f, 0.1f },
        { "Broken",    { 0, .4f, .55f, .6f, .2f, .5f, .6f, .5f, .45f, .5f, .55f, .6f, .2f, .55f, .5f, .5f },
          -1, 2, 6, 3, 13, false, 0.8f, false, Hat16,     0.7f, false, 0.3f, 0.3f },
    };
    constexpr int kNumStyles = (int) (sizeof (kStyles) / sizeof (kStyles[0]));

    // One bar of hits per role: velocity, 0 = no hit.
    struct Bar
    {
        std::array<float, 16> kick {}, back {}, ghost {}, closedHat {}, openHat {},
                              crash {}, perc {}, fillSnare {};
        std::array<int, 16>   fillTom {};   // tom index + 1, 0 = none
        std::array<int, 2>    backbeats { { 4, 12 } };
        int numBackbeats = 2;
    };

    int countPairs (const std::vector<int>& k)
    {
        int n = 0;
        for (size_t i = 1; i < k.size(); ++i) if (k[i] - k[i - 1] <= 2) ++n;
        return n;
    }

    void chooseBackbeats (const DrumStyle& st, float sync, Rng& rng, Bar& b)
    {
        const float p = st.displaceP * (0.35f + 0.65f * sync);
        if (st.halfTime)
        {
            b.numBackbeats = 1;
            b.backbeats[0] = 8;
            if (rng.chance (p)) { const int opts[] = { 9, 10, 7 }; b.backbeats[0] = opts[rng.below (3)]; }
            return;
        }
        b.numBackbeats = 2;
        b.backbeats = { { 4, 12 } };
        if (! rng.chance (p)) return;
        if (rng.chance (0.7f)) { const int opts[] = { 11, 13, 14, 10 }; b.backbeats[1] = opts[rng.below (4)]; }
        else                   { const int opts[] = { 6, 3, 5 };        b.backbeats[0] = opts[rng.below (3)]; }
    }

    bool isBackbeat (const Bar& b, int s)
    {
        for (int i = 0; i < b.numBackbeats; ++i) if (b.backbeats[(size_t) i] == s) return true;
        return false;
    }

    std::vector<int> generateKicks (const DrumStyle& st, const GenSettings& g, const Bar& b, Rng& rng)
    {
        const float dens = g.drumDensity, sync = g.drumSync;
        if (st.fourFloor)
        {
            std::vector<int> k { 0, 4, 8, 12 };
            const int extras = (int) std::lround (sync * 2.0f * dens + rng.range (-0.3f, 0.3f));
            auto w = st.kickW;
            for (int e = 0; e < extras; ++e)
            {
                const int s = rng.weighted (w);
                if (s < 0) break;
                w[(size_t) s] = 0;
                k.push_back (s);
            }
            std::sort (k.begin(), k.end());
            return k;
        }

        const int fixed = (st.fixedKick > 0 && ! isBackbeat (b, st.fixedKick)) ? st.fixedKick : -1;
        std::array<float, 16> kw {};
        const float oddBoost = lerp (0.35f, 1.4f, sync);
        for (int s = 0; s < 16; ++s)
        {
            if (s == 0 || isBackbeat (b, s) || s == fixed) continue;
            float x = st.kickW[(size_t) s];
            if (s % 2 == 1) x *= oddBoost;
            if (isBackbeat (b, s + 1)) x *= 0.7f;    // a pickup into the snare
            if (isBackbeat (b, s - 1)) x *= 1.1f;    // answering it
            kw[(size_t) s] = x;
        }
        const float target = lerp (st.syncLo, st.syncHi, sync) + rng.range (-1.5f, 1.5f);
        const int count = juce::jlimit (1 + (fixed >= 0 ? 1 : 0), 8,
                                        (int) std::lround (lerp ((float) st.kickMin, (float) st.kickMax, dens)
                                                           + rng.range (-0.6f, 0.6f)));
        const int allowedOdd = (int) std::lround (0.5f + 2.5f * sync);

        std::vector<int> best;
        float bestScore = 1.0e9f;
        for (int c = 0; c < 40; ++c)
        {
            std::vector<int> k { 0 };
            if (fixed >= 0) k.push_back (fixed);
            auto w = kw;
            while ((int) k.size() < count)
            {
                const int s = rng.weighted (w);
                if (s < 0) break;
                w[(size_t) s] = 0;
                k.push_back (s);
            }
            std::sort (k.begin(), k.end());

            std::array<bool, 16> on {};
            for (int s : k) on[(size_t) s] = true;
            for (int i = 0; i < b.numBackbeats; ++i) on[(size_t) b.backbeats[(size_t) i]] = true;
            float score = std::abs ((float) syncopationLHL (on) - target);
            for (size_t i = 0; i + 2 < k.size(); ++i) if (k[i + 2] - k[i] == 2) score += 1.5f;
            const bool broken = (st.displaceP > 0.5f);
            if (! broken && ! st.halfTime
                && std::none_of (k.begin(), k.end(), [] (int s) { return s >= 6 && s <= 11; }))
                score += 1.0f;
            if (st.halfTime && std::none_of (k.begin(), k.end(), [] (int s) { return s >= 10; }))
                score += 0.8f;
            const int odd = (int) std::count_if (k.begin(), k.end(), [] (int s) { return s % 2 == 1; });
            score += 0.7f * (float) juce::jmax (0, odd - allowedOdd);
            const int pairs = countPairs (k);
            score -= 0.3f * (float) juce::jmin (pairs, 1);
            score += 0.4f * (float) juce::jmax (0, pairs - 2);
            score += rng.range (0.0f, 0.6f);
            if (score < bestScore) { bestScore = score; best = k; }
        }
        return best;
    }

    void placeHats (const DrumStyle& st, const GenSettings& g, bool haveOpen, Rng& rng, Bar& b)
    {
        const float h = g.drumHats;
        auto accent = [&rng] (int s) {
            const float base = (s % 4 == 0) ? 0.85f : (s % 2 == 0) ? 0.68f : 0.48f;
            return juce::jlimit (0.2f, 1.0f, base + rng.range (-0.06f, 0.06f));
        };
        for (int s = 0; s < 16; ++s)
        {
            bool hit = false;
            switch (st.hatMode)
            {
                case Hat8:
                    hit = (h < 0.25f) ? (s % 4 == 0)
                        : (s % 2 == 0) || (h > 0.7f && rng.chance ((h - 0.7f) / 0.3f * 0.8f));
                    break;
                case Hat16:
                    hit = (h < 0.3f) ? (s % 2 == 0)
                        : (s % 2 == 0) || ! rng.chance ((1.0f - h) * 0.8f);
                    break;
                case HatOffbeat:
                    if (s % 4 == 2)
                    {
                        if (haveOpen && rng.chance (st.openHatP)) { b.openHat[(size_t) s] = 0.75f; continue; }
                        hit = true;
                    }
                    else hit = (s % 2 == 1 && rng.chance (0.15f + 0.7f * h))
                            || (s % 4 == 0 && h > 0.7f);
                    break;
                case HatShuffle:
                    hit = (s % 2 == 0 && h >= 0.3f) || (s % 4 == 0)
                       || (s % 4 == 3 && rng.chance (0.3f + 0.6f * h));
                    break;
                default: break;
            }
            if (hit) b.closedHat[(size_t) s] = accent (s);
        }

        if (st.hatMode != HatOffbeat && haveOpen && rng.chance (st.openHatP * (0.4f + 0.6f * h)))
        {
            const int s = rng.chance (0.6f) ? 14 : 6;
            b.openHat[(size_t) s] = 0.72f;
            b.closedHat[(size_t) s] = 0.0f;
        }
    }

    void placeGhosts (const DrumStyle& st, const GenSettings& g, Rng& rng, Bar& b)
    {
        const int n = juce::jlimit (0, 6, (int) std::lround (g.drumGhosts * 4.0f * st.ghostScale
                                                           + rng.range (-0.5f, 0.5f)));
        std::array<float, 16> w {};
        for (int s = 1; s < 16; s += 2) w[(size_t) s] = 0.2f;
        for (int i = 0; i < b.numBackbeats; ++i)
        {
            const int bb = b.backbeats[(size_t) i];
            auto add = [&w] (int s, float x) { if (s > 0 && s < 16) w[(size_t) s] += x; };
            add (bb - 1, 0.8f); add (bb + 1, 0.5f); add (bb + 3, 0.6f); add (bb - 3, 0.4f);
        }
        for (int s = 0; s < 16; ++s) if (isBackbeat (b, s) || s == 0) w[(size_t) s] = 0;
        for (int k = 0; k < n; ++k)
        {
            const int s = rng.weighted (w);
            if (s < 0) break;
            w[(size_t) s] = 0;
            b.ghost[(size_t) s] = rng.range (0.22f, 0.38f);
        }
    }

    Bar makeGrooveBar (const DrumStyle& st, const GenSettings& g, bool haveOpen, bool havePerc, Rng& rng)
    {
        Bar b;
        chooseBackbeats (st, g.drumSync, rng, b);
        for (int i = 0; i < b.numBackbeats; ++i)
            b.back[(size_t) b.backbeats[(size_t) i]] = (b.backbeats[(size_t) i] % 4 == 0) ? 0.95f : 0.88f;
        for (int s : generateKicks (st, g, b, rng))
            b.kick[(size_t) s] = (s % 4 == 0) ? 0.95f : rng.range (0.72f, 0.88f);
        placeHats (st, g, haveOpen, rng, b);
        placeGhosts (st, g, rng, b);
        if (havePerc)
            for (int s = 1; s < 16; ++s)
                if (b.kick[(size_t) s] == 0 && b.back[(size_t) s] == 0 && s % 2 == (st.fourFloor ? 0 : 1)
                    && (s % 4 != 0) && rng.chance (st.percP * (0.3f + 0.7f * g.drumDensity) * 0.5f))
                    b.perc[(size_t) s] = rng.range (0.55f, 0.75f);
        return b;
    }

    // A2: the answer bar. Same first half; the second half's kicks and
    // ghosts are re-rolled a little.
    Bar answerBar (const Bar& a, const DrumStyle& st, const GenSettings& g, Rng& rng)
    {
        Bar b = a;
        for (int s = 8; s < 16; ++s)
            if (b.kick[(size_t) s] > 0 && s % 4 != 0 && s != st.fixedKick && rng.chance (0.5f))
                b.kick[(size_t) s] = 0;
        std::array<float, 16> w {};
        for (int s = 9; s < 16; ++s)
            if (b.kick[(size_t) s] == 0 && ! isBackbeat (b, s)) w[(size_t) s] = st.kickW[(size_t) s];
        if (rng.chance (0.4f + 0.5f * g.drumSync))
            if (const int s = rng.weighted (w); s >= 0) b.kick[(size_t) s] = rng.range (0.7f, 0.85f);
        for (int s = 8; s < 16; ++s)
            if (b.ghost[(size_t) s] > 0 && rng.chance (0.4f)) b.ghost[(size_t) s] = 0;
        return b;
    }

    // T: the turnaround. The last few steps become a snare / tom run that
    // pushes back into the top of the loop.
    void addFill (Bar& b, const GenSettings& g, int numToms, int fillSteps, Rng& rng)
    {
        const int start = 16 - fillSteps;
        const bool toms = numToms > 0 && g.drumFills > 0.4f;
        for (int s = start; s < 16; ++s)
        {
            b.closedHat[(size_t) s] *= 0.5f;
            b.ghost[(size_t) s] = 0;
            if (s > start && b.kick[(size_t) s] > 0 && s % 4 != 0) b.kick[(size_t) s] = 0;
            if (! rng.chance (0.45f + 0.4f * g.drumFills) && s != 15) continue;
            const float ramp = lerp (0.55f, 0.95f, (float) (s - start) / (float) juce::jmax (1, fillSteps - 1));
            if (toms && rng.chance (0.65f))
                b.fillTom[(size_t) s] = 1 + juce::jlimit (0, numToms - 1,
                                                          (int) ((float) (s - start) / (float) fillSteps * (float) numToms));
            else
                b.fillSnare[(size_t) s] = ramp;
        }
    }
}

int numDrumStyles() { return kNumStyles; }

const char* drumStyleName (int index)
{
    return kStyles[juce::jlimit (0, kNumStyles - 1, index)].name;
}

bool styleClaps (int style) { return kStyles[juce::jlimit (0, kNumStyles - 1, style)].clapBackbeat; }

float styleLevel (int style, MapDrum drum, int step)
{
    const auto& st = kStyles[juce::jlimit (0, kNumStyles - 1, style)];
    const int s = ((step % 16) + 16) % 16;
    auto backbeat = [&st] (int x) { return st.halfTime ? x == 8 : (x == 4 || x == 12); };
    switch (drum)
    {
        case kMapKick:
            if (s == 0 || (st.fourFloor && s % 4 == 0)) return 1.0f;
            if (backbeat (s)) return 0.0f;
            return s == st.fixedKick ? 0.9f : 0.8f * st.kickW[(size_t) s];
        case kMapSnare:
        {
            if (backbeat (s)) return 1.0f;
            // Ghosts, where placeGhosts likes them.
            float near = s % 2 == 1 ? 0.2f : 0.05f;
            for (int b : { 4, 8, 12 })
                if (backbeat (b))
                    near = juce::jmax (near, s == b - 1 ? 0.6f : s == b + 3 ? 0.5f : s == b + 1 ? 0.4f : s == b - 3 ? 0.35f : 0.0f);
            return near * juce::jlimit (0.2f, 1.0f, st.ghostScale);
        }
        case kMapHats:
            switch (st.hatMode)
            {
                case Hat8:       return s % 4 == 0 ? 0.95f : s % 2 == 0 ? 0.8f : 0.3f;
                case Hat16:      return s % 4 == 0 ? 0.95f : s % 2 == 0 ? 0.85f : 0.55f;
                case HatOffbeat: return s % 4 == 2 ? 0.95f : s % 2 == 1 ? 0.45f : 0.3f;
                case HatShuffle: return s % 4 == 0 ? 0.9f : s % 4 == 2 ? 0.7f : s % 4 == 3 ? 0.6f : 0.15f;
                default:         return 0.0f;
            }
        case kMapOpen:
            if (st.hatMode == HatOffbeat && s % 4 == 2) return 0.5f + 0.5f * st.openHatP;
            return s == 14 ? 0.35f + st.openHatP : s == 6 ? 0.2f + st.openHatP : s == 10 ? 0.6f * st.openHatP : 0.0f;
        case kMapPerc:
        {
            static const float where[16] { 0, .3f, .5f, .9f, 0, .4f, .8f, .6f, .1f, .5f, .9f, .7f, 0, .4f, .7f, .8f };
            return where[s] * (0.4f + 1.4f * st.percP);
        }
        case kNumMapDrums: break;
    }
    return 0.0f;
}

KitLanes kitLanesOf (const Act& act)
{
    KitLanes k;
    for (int i = 0; i < (int) act.drum.lanes.size(); ++i)
    {
        const auto& lane = act.drum.lanes[(size_t) i];
        Role role = roleForNote (lane.midiNote);
        if (lane.midiNote == 48 && ! lane.name.containsIgnoreCase ("tom")) role = Role::Perc;   // see generateDrums
        auto first = [i] (int& x) { if (x < 0) x = i; };
        switch (role)
        {
            case Role::Kick:      first (k.kick);  break;
            case Role::Snare:     first (k.snare); break;
            case Role::Clap:      first (k.clap);  break;
            case Role::ClosedHat: first (k.hat);   break;
            case Role::OpenHat:   first (k.open);  break;
            case Role::Ride:      first (k.ride);  break;
            case Role::Tom:       k.toms.push_back (i); break;
            case Role::Rim: case Role::Perc: first (k.perc); break;
            case Role::Crash: case Role::None: break;
        }
    }
    std::sort (k.toms.begin(), k.toms.end(), [&act] (int a, int b)
               { return act.drum.lanes[(size_t) a].midiNote > act.drum.lanes[(size_t) b].midiNote; });
    return k;
}

void generateDrums (Act& act, const GenSettings& g)
{
    if (act.drum.lanes.empty()) return;
    const int len = activeLength (act);
    const auto& st = kStyles[juce::jlimit (0, kNumStyles - 1, g.drumStyle)];
    Rng rng (g.seed ^ (juce::uint32) (g.generation * 7919), 11);

    // Lanes by role (first match wins). Toms are kept high to low by note.
    int kick = -1, snare = -1, clap = -1, chh = -1, ohh = -1, crash = -1, perc = -1;
    std::vector<int> toms;
    for (const auto& lane : act.drum.lanes)
    {
        const int n = lane.midiNote;
        Role role = roleForNote (n);
        // GM 48 is Hi-Mid Tom, but kits (this plugin's default included) often
        // park an FX or perc sound there: only treat it as a tom when named so.
        if (n == 48 && ! lane.name.containsIgnoreCase ("tom")) role = Role::Perc;
        switch (role)
        {
            case Role::Kick:      if (kick  < 0) kick  = n; break;
            case Role::Snare:     if (snare < 0) snare = n; break;
            case Role::Clap:      if (clap  < 0) clap  = n; break;
            case Role::ClosedHat: if (chh   < 0) chh   = n; break;
            case Role::OpenHat:   if (ohh   < 0) ohh   = n; break;
            case Role::Crash:     if (crash < 0) crash = n; break;
            case Role::Tom:       toms.push_back (n);       break;
            case Role::Rim: case Role::Perc: if (perc < 0) perc = n; break;
            default: break;
        }
    }
    std::sort (toms.begin(), toms.end(), std::greater<int>());
    if (chh < 0 && ohh < 0)
        for (const auto& lane : act.drum.lanes)
            if (roleForNote (lane.midiNote) == Role::Ride) { chh = lane.midiNote; break; }

    int backLane = (st.clapBackbeat && clap >= 0) ? clap : (snare >= 0 ? snare : clap);
    const int ghostLane = snare >= 0 ? snare : backLane;
    if (perc < 0 && clap >= 0 && backLane != clap) perc = clap;

    const Bar groove = makeGrooveBar (st, g, ohh >= 0, perc >= 0, rng);

    const int bars = (len + 15) / 16;
    std::vector<Bar> phrase;
    for (int bi = 0; bi < bars; ++bi)
    {
        const bool last = (bi == bars - 1);
        const bool answer = (bars >= 2) && (bi % 2 == 1) && ! (last && bars >= 3);
        Bar b = answer ? answerBar (groove, st, g, rng) : groove;
        int fillSteps = 0;
        if (last && bars >= 3 && g.drumFills > 0.15f) fillSteps = juce::jmin (8, 2 + (int) std::lround (g.drumFills * 6.0f));
        else if (last && bars == 2 && g.drumFills > 0.4f) fillSteps = 2 + (int) std::lround ((g.drumFills - 0.4f) * 6.0f);
        else if (bars == 1 && g.drumFills > 0.75f) fillSteps = 2;
        if (fillSteps > 0) addFill (b, g, (int) toms.size(), fillSteps, rng);
        phrase.push_back (b);
    }
    if (crash >= 0 && g.drumFills > 0.6f && bars >= 2)
        phrase[0].crash[0] = 0.8f;

    // Clear only the lanes the generator writes; anything else (a custom
    // cowbell, a hand-written lane) is left exactly as it was.
    std::vector<int> owned;
    for (int n : { kick, snare, clap, chh, ohh, crash, perc, backLane, ghostLane }) if (n >= 0) owned.push_back (n);
    for (int n : toms) owned.push_back (n);
    for (int s = 0; s < len; ++s)
    {
        auto& notes = act.steps[(size_t) s].notes;
        notes.erase (std::remove_if (notes.begin(), notes.end(), [&owned] (const Note& n) {
            return std::find (owned.begin(), owned.end(), n.pitch) != owned.end();
        }), notes.end());
    }

    auto put = [&act, len] (int lane, int s, float vel)
    {
        if (lane < 0 || vel <= 0.0f || s >= len) return;
        if (const int li = drumLaneIndexForPitch (act, lane); li >= 0
            && s >= laneLength (act, act.drum.lanes[(size_t) li]))
            return;
        auto& notes = act.steps[(size_t) s].notes;
        for (auto& n : notes) if (n.pitch == lane) { n.velocity = juce::jmax (n.velocity, vel); return; }
        notes.push_back (makeNote (lane, vel, 0.4f));
    };

    for (int bi = 0; bi < bars; ++bi)
    {
        const Bar& b = phrase[(size_t) bi];
        for (int p = 0; p < 16; ++p)
        {
            const int s = bi * 16 + p;
            put (kick,      s, b.kick[(size_t) p]);
            put (backLane,  s, b.back[(size_t) p]);
            put (ghostLane, s, b.ghost[(size_t) p]);
            put (snare >= 0 ? snare : backLane, s, b.fillSnare[(size_t) p]);
            put (chh,       s, b.closedHat[(size_t) p]);
            put (ohh,       s, b.openHat[(size_t) p]);
            put (crash,     s, b.crash[(size_t) p]);
            put (perc,      s, b.perc[(size_t) p]);
            if (const int t = b.fillTom[(size_t) p]; t > 0)
                put (toms[(size_t) (t - 1)], s, 0.6f + 0.3f * (float) p / 15.0f);
        }
    }
}

void thinDrums (Act& act, float amount, juce::uint32 seed)
{
    Rng rng (seed, 21);
    amount = juce::jlimit (0.0f, 1.0f, amount);
    const int len = activeLength (act);
    for (int s = 0; s < len; ++s)
    {
        auto& notes = act.steps[(size_t) s].notes;
        const int st = strength (s);
        notes.erase (std::remove_if (notes.begin(), notes.end(), [&] (const Note& n) {
            if (st >= 5) return false;                               // the downbeat stays
            float p = amount * (float) (5 - st) / 4.0f;
            if (n.velocity < 0.45f) p *= 1.4f;                       // ghosts go first
            return rng.chance (juce::jlimit (0.0f, 1.0f, p));
        }), notes.end());
    }
}

void fillDrums (Act& act, float amount, juce::uint32 seed)
{
    Rng rng (seed, 31);
    amount = juce::jlimit (0.0f, 1.0f, amount);
    const int len = activeLength (act);
    static const std::array<float, 16> kickPref = kStyles[3].kickW;   // Funk's weights

    for (const auto& lane : act.drum.lanes)
    {
        const int laneLen = juce::jmin (len, laneLength (act, lane));
        int hits = 0;
        float velSum = 0.0f;
        for (int s = 0; s < laneLen; ++s)
            for (const auto& n : act.steps[(size_t) s].notes)
                if (n.pitch == lane.midiNote) { ++hits; velSum += n.velocity; }
        if (hits == 0) continue;
        const float avg = velSum / (float) hits;
        const Role role = roleForNote (lane.midiNote);

        for (int s = 0; s < laneLen; ++s)
        {
            auto& notes = act.steps[(size_t) s].notes;
            if (std::any_of (notes.begin(), notes.end(), [&lane] (const Note& n) { return n.pitch == lane.midiNote; }))
                continue;
            const int st = strength (s);
            float pref, vel = avg * 0.8f;
            switch (role)
            {
                case Role::ClosedHat: case Role::Ride: pref = (s % 2 == 0) ? 1.0f : 0.8f; break;
                case Role::Kick:   pref = kickPref[(size_t) (s % 16)]; break;
                case Role::Snare: case Role::Clap:
                    pref = (s % 2 == 1) ? 0.5f : 0.15f; vel = 0.3f; break;
                case Role::OpenHat: case Role::Crash: pref = 0.05f; break;
                default: pref = 0.3f * (float) st / 5.0f; break;
            }
            if (rng.chance (amount * 0.5f * pref))
                notes.push_back (makeNote (lane.midiNote, vel, 0.4f));
        }
    }
}

} // namespace gridtheory
