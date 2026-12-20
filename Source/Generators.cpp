// Generators.cpp: see Generators.h for the musical design.

#include "Generators.h"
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
// The root of a pitch-class set: the pc that the most chord tones stack on
// (a third and a fifth above it, then a seventh). Inversions put another
// tone at the bottom, so the lowest note alone would give Em/B a B bass.
// Ties (and anything that is not a tertian chord) go to the lowest note.
int chordRoot (const std::array<bool, 12>& pcs, int lowestPc)
{
    auto has = [&pcs] (int pc) { return pcs[(size_t) (((pc % 12) + 12) % 12)]; };
    int best = lowestPc, bestScore = 0;
    for (int k = 0; k < 12; ++k)
    {
        const int r = (lowestPc + k) % 12;   // lowest note first wins ties
        if (! has (r)) continue;
        int score = 0;
        if (has (r + 4) || has (r + 3)) score += 4;
        if (has (r + 7))                score += 4;
        else if (has (r + 6))           score += 2;   // diminished fifth
        if (has (r + 10) || has (r + 11)) score += 1;
        if (score > bestScore) { bestScore = score; best = r; }
    }
    return best;
}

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
        m.root[(size_t) s] = chordRoot (m.pcs[(size_t) s], ((lowest[(size_t) s] % 12) + 12) % 12);
    }
    for (int s = len; s < 64; ++s) { m.pcs[(size_t) s] = m.pcs[(size_t) (s % len)]; m.root[(size_t) s] = m.root[(size_t) (s % len)]; }
    return m;
}
} // namespace

// ===========================================================================
// Chords
// ===========================================================================

void generateChords (Act& act, const GenSettings& g)
{
    const int  len = activeLength (act);
    const auto def = scaleDefinition (act.scale);
    const int  deg = def.count;

    // Progressions as 0-based scale degrees. Scales with a minor third get
    // the minor set (i, VI, III, VII...), everything else the major set.
    static const int majorProgs[][4] = {
        { 0, 4, 5, 3 }, { 5, 3, 0, 4 }, { 0, 5, 3, 4 }, { 1, 4, 0, 0 },
        { 0, 3, 4, 3 }, { 0, 2, 3, 4 }, { 3, 4, 2, 5 }, { 0, 3, 0, 4 },
    };
    static const int minorProgs[][4] = {
        { 0, 5, 2, 6 }, { 0, 3, 4, 0 }, { 0, 6, 5, 6 }, { 0, 5, 3, 4 },
        { 0, 2, 6, 5 }, { 0, 3, 6, 2 }, { 5, 6, 0, 0 }, { 0, 6, 3, 4 },
    };
    const bool minor = deg >= 3 && def.steps[2] == 3;
    const auto& progs = minor ? minorProgs : majorProgs;
    constexpr int numProgs = 8;
    Rng rng (g.seed, 41);
    const int which = (rng.below (numProgs) + juce::jmax (0, g.generation)) % numProgs;
    const int* prog = progs[which];

    const float dens   = juce::jlimit (0.0f, 1.0f, g.melDensity);
    const float smooth = juce::jlimit (0.0f, 1.0f, g.melSmooth);
    const int   voices = dens > 0.66f ? 4 : 3;
    const int   baseOct = juce::jlimit (1, 7, g.melOctave);
    const int   per    = juce::jmax (1, len / 4);

    auto pitchOfRow = [&] (int row) {
        const int oct = row >= 0 ? row / deg : -((-row + deg - 1) / deg);
        const int d   = row - oct * deg;
        return act.key + 12 * (baseOct + oct) + def.steps[d];
    };

    for (int s = 0; s < len; ++s) act.steps[(size_t) s].notes.clear();

    std::vector<int> prev;
    for (int c = 0; c < 4; ++c)
    {
        const int start = c * per;
        if (start >= len) break;
        const int span = (c == 3) ? len - start : per;

        // Stacked thirds on the degree, then the inversion nearest the last
        // chord when SMOOTH asks for voice leading.
        std::vector<int> chord;
        for (int v = 0; v < voices; ++v) chord.push_back (pitchOfRow (prog[c] + 2 * v));
        if (! prev.empty() && smooth > 0.3f)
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
                 && ((float) gv / 255.0f) < dens + (float) (st - 3) * 0.08f;
        if ((i % 16) == 0 && dens > 0.15f) gate = true;     // downbeat anchor
        if (! gate) continue;

        int row;
        if (bass)
        {
            // Roots on the strong beats, then root / fifth / octave picked by
            // the register's top bits. Root is the chord's when following.
            const int rootPc = (follow && chords->root[(size_t) i] >= 0) ? chords->root[(size_t) i]
                                                                         : act.key % 12;
            const int rootRow  = rowForPc (rootPc, 0);
            const int fifthRow = rowForPc ((rootPc + 7) % 12, rootRow + 4);
            const int choice = (v >> 6) & 3;
            if (st >= 4 || choice <= 1) row = rootRow;
            else if (choice == 2)       row = fifthRow;
            else                        row = (rootRow + deg <= span) ? rootRow + deg : rootRow;
        }
        else
        {
            row = (int) std::lround ((float) v / 255.0f * (float) span);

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
        }

        row = juce::jlimit (0, span, row);
        gated[(size_t) i] = true;
        rows[(size_t) i]  = row;
        vals[(size_t) i]  = v;
        vels[(size_t) i]  = juce::jlimit (0.3f, 1.0f, 0.6f + 0.06f * (float) (st - 1)
                                                      + (((reg >> 5) & 1u) ? 0.08f : 0.0f));
        prevRow = row;
    }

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

        const int pitch = act.key + 12 * baseOct + semisOfRow (rows[(size_t) i]);
        act.steps[(size_t) i].notes.push_back (makeNote (pitch, vels[(size_t) i], gate, lengthSteps));
    }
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
