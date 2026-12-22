// NewMaterial.cpp: see NewMaterial.h.

#include "NewMaterial.h"
#include "ActVoices.h"
#include "ChanceHash.h"
#include "Generators.h"
#include "ScaleUtil.h"
#include "SeqHelpers.h"
#include <algorithm>
#include <cmath>

namespace gridtheory
{

namespace
{
    // One stream of random numbers per seed and purpose.
    struct Dice
    {
        juce::uint64 s;
        Dice (juce::uint32 seed, juce::uint32 salt) : s (((juce::uint64) seed << 32) ^ ((juce::uint64) salt * 0x9E3779B97F4A7C15ULL)) { next(); }
        juce::uint32 next()
        {
            s += 0x9E3779B97F4A7C15ULL;
            juce::uint64 z = s;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            return (juce::uint32) ((z ^ (z >> 31)) >> 32);
        }
        float uni()           { return (float) (next() >> 8) * (1.0f / 16777216.0f); }
        bool  chance (float p) { return uni() < p; }
        int   below (int n)   { return n <= 1 ? 0 : (int) (next() % (juce::uint32) n); }
        template <size_t N> int pick (const int (&v)[N]) { return v[below ((int) N)]; }
    };

    // How strong a 1/16 position is, 0 (weakest) to 4 (the downbeat).
    int weight (int step)
    {
        const int s = ((step % 16) + 16) % 16;
        return s == 0 ? 4 : s == 8 ? 3 : s % 4 == 0 ? 2 : s % 2 == 0 ? 1 : 0;
    }

    float accentFor (int step) { return 0.62f + 0.08f * (float) weight (step); }

    Note noteOf (int pitch, float vel, float gate)
    {
        Note n;
        n.pitch    = juce::jlimit (0, 127, pitch);
        n.velocity = juce::jlimit (0.05f, 1.0f, vel);
        n.gate     = gate;
        return n;
    }

    int  rowOf (const Act& a, int pitch) { return rowForPitch (a.scale, a.key, pitch, 0); }
    int  pitchOf (const Act& a, int row) { return pitchForRow (a.scale, a.key, row, 0); }

    // Takes one lane's hits off every step, and the nudge off a step that is
    // empty afterwards.
    void clearLane (Act& act, int note)
    {
        for (int s = 0; s < actLength (act); ++s)
        {
            auto& st = act.steps[(size_t) s];
            const auto had = st.notes.size();
            st.notes.erase (std::remove_if (st.notes.begin(), st.notes.end(), [note] (const Note& n) { return n.pitch == note; }), st.notes.end());
            if (had > 0 && st.notes.empty()) st.timingNudge = 0.0f;
        }
    }

    void putHit (Act& act, int note, int step, float vel)
    {
        auto& notes = act.steps[(size_t) step].notes;
        for (auto& n : notes) if (n.pitch == note) { n.velocity = juce::jmax (n.velocity, vel); return; }
        notes.push_back (noteOf (note, vel, 0.4f));
    }

    // The chords (or single notes) of a line in playing order.
    std::vector<std::vector<Note>> lineOf (const Act& act)
    {
        std::vector<std::vector<Note>> out;
        for (int s = 0; s < actLength (act); ++s)
            if (! act.steps[(size_t) s].notes.empty()) out.push_back (act.steps[(size_t) s].notes);
        for (auto& notes : out) for (auto& n : notes) n.pinned = false;      // a pin stays with its step
        if (out.empty()) out.push_back ({ noteOf (pitchForRow (act.scale, act.key, 0, 5), 0.8f, 0.5f) });
        return out;
    }
}

// ===========================================================================
// The Muse
// ===========================================================================

juce::String musePositionName (int p)
{
    static const char* const names[] = { "OFF", "ON", "C1/2", "C1", "C2", "C4", "C8", "C3", "C6" };
    return p < 9 ? juce::String (names[juce::jmax (0, p)]) : "B" + juce::String (juce::jmin (kNumMusePositions - 1, p) - 8);
}

std::vector<int> museNotes (const std::array<juce::int8, 8>& sliders, int count, int skip)
{
    // C1/2 is low for the first half of a beat and high for the second. On an
    // interval slider that doubles the speed, so a note is then half a beat.
    bool halves = false;
    for (int i = 0; i < 4; ++i) halves = halves || sliders[(size_t) i] == 2;

    juce::uint32 reg = 0;          // bit 0 = B1
    auto light = [&reg] (int pos, juce::int64 beat, bool secondHalf) -> int
    {
        switch (pos)
        {
            case 0: return 0;
            case 1: return 1;
            case 2: return secondHalf ? 1 : 0;
            case 3: return (int) (beat & 1);
            case 4: return (int) ((beat >> 1) & 1);
            case 5: return (int) ((beat >> 2) & 1);
            case 6: return (int) ((beat >> 3) & 1);
            case 7: return (int) ((beat / 3) & 1);
            case 8: return (int) ((beat / 6) & 1);
            default: return (int) ((reg >> juce::jlimit (0, 30, pos - 9)) & 1u);
        }
    };

    std::vector<int> out;
    out.reserve ((size_t) juce::jmax (0, count));
    skip = juce::jmax (0, skip);
    const juce::int64 total = (juce::int64) skip + count;
    juce::int64 made = 0;
    for (juce::int64 beat = 1; made < total; ++beat)
    {
        // At each beat a one goes in at B1 when an even number of the theme
        // sliders stood on a one just before it.
        int ones = 0;
        for (int i = 4; i < 8; ++i) ones += light (sliders[(size_t) i], beat - 1, true);
        reg = ((reg << 1) | (ones % 2 == 0 ? 1u : 0u)) & 0x7FFFFFFFu;

        for (int half = 0; half < (halves ? 2 : 1) && made < total; ++half, ++made)
        {
            if (made < skip) continue;
            int v = 0;
            for (int i = 0; i < 4; ++i) v |= light (sliders[(size_t) i], beat, half == 1) << i;
            out.push_back (v);
        }
    }
    return out;
}

void generateMuse (Act& act, const GenSettings& g)
{
    const int len = actLength (act);
    const int deg = scaleDegreesPerOctave (act.scale);
    const int skip = juce::jmin (400000, juce::jmax (0, g.generation) * len);
    const auto notes = museNotes (g.muse, len, skip);
    for (int s = 0; s < len; ++s) act.steps[(size_t) s].notes.clear();
    int last = -1, lastStep = 0;
    for (int s = 0; s < len; ++s)
    {
        const int v = notes[(size_t) s];
        if (v == 0 && g.museRest) { last = -1; continue; }
        // The machine has no key to strike again: the same note goes on.
        if (v == last) { ++act.steps[(size_t) lastStep].notes[0].lengthSteps; continue; }
        // A, B and C add up to a step of the scale, D is an octave.
        const int row = (v & 7) + ((v & 8) != 0 ? deg : 0);
        act.steps[(size_t) s].notes.push_back (noteOf (pitchForRow (act.scale, act.key, row, juce::jlimit (1, 7, g.melOctave)), accentFor (s), 0.9f));
        last = v; lastStep = s;
    }
}

// ===========================================================================
// Shapes
// ===========================================================================

std::vector<double> shapeCorners (const GenShape& s, int loopLen)
{
    std::vector<double> out;
    const int sides = juce::jmin ((int) s.sides, kMaxShapeSides, loopLen);
    for (int k = 0; k < sides; ++k)
        out.push_back (std::fmod ((double) k * loopLen / sides + s.turn, (double) loopLen));
    return out;
}

void generateShapes (Act& act, const GenSettings& g)
{
    const int len = actLength (act);
    // The nearest step, and how far off it the corner is.
    auto snap = [] (double at, int n) { const int near = (int) std::floor (at + 0.5); return std::pair<int, float> (near % n, (float) (at - near)); };

    if (act.mode == Mode::Drum)
    {
        const int lanes = (int) act.drum.lanes.size();
        auto laneOf = [&] (const GenShape& s) { return s.sides > 0 && s.lane < lanes ? (int) s.lane : -1; };
        // What the last take wrote goes too, when it was made of shapes.
        for (const GenSettings* set : { &g, (const GenSettings*) &act.gen })
            if (set->drumEngine == kEngineShapes)
                for (const auto& s : set->shapes)
                    if (const int li = laneOf (s); li >= 0) clearLane (act, act.drum.lanes[(size_t) li].midiNote);

        std::array<bool, 64> shared {};
        for (const auto& s : g.shapes)
        {
            const int li = laneOf (s);
            if (li < 0) continue;
            const auto& lane = act.drum.lanes[(size_t) li];
            const int n = juce::jmin (len, laneLength (act, lane));
            for (const double c : shapeCorners (s, n))
            {
                const auto [step, off] = snap (c, n);
                auto& st = act.steps[(size_t) step];
                // Timing belongs to the whole step, so a corner between two
                // steps is only placed exactly when it has the step to itself.
                if (st.notes.empty() && ! shared[(size_t) step]) st.timingNudge = off;
                else if (std::abs (st.timingNudge - off) > 0.01f) { st.timingNudge = 0.0f; shared[(size_t) step] = true; }
                putHit (act, lane.midiNote, step, accentFor (step));
            }
        }
        return;
    }

    std::vector<TapHit> hits;
    std::array<float, 64> nudge {};
    for (const auto& s : g.shapes)
        for (const double c : shapeCorners (s, len))
        {
            const auto [step, off] = snap (c, len);
            const bool there = std::any_of (hits.begin(), hits.end(), [x = step] (const TapHit& h) { return h.step == x; });
            if (! there) { hits.push_back ({ step, accentFor (step), 1 }); nudge[(size_t) step] = off; }
            else if (std::abs (off) < std::abs (nudge[(size_t) step])) nudge[(size_t) step] = off;
        }
    if (hits.empty()) { for (int s = 0; s < len; ++s) act.steps[(size_t) s] = GridStep{}; return; }
    applyTappedRhythm (act, hits);
    for (const auto& h : hits) act.steps[(size_t) h.step].timingNudge = nudge[(size_t) h.step];
}

// ===========================================================================
// Counters
// ===========================================================================

void generateCounters (Act& act, const GenSettings& g)
{
    const int len = actLength (act);
    const int n = juce::jmin (kNumGenCounters, (int) act.drum.lanes.size());
    for (const GenSettings* set : { &g, (const GenSettings*) &act.gen })
        if (set->drumEngine == kEngineCounters)
            for (int i = 0; i < n; ++i)
                if (set->counters[(size_t) i].count > 0) clearLane (act, act.drum.lanes[(size_t) i].midiNote);

    std::array<int, kNumGenCounters> count {}, left {};
    for (int i = 0; i < n; ++i) count[(size_t) i] = juce::jlimit (0, kMaxCounter, (int) g.counters[(size_t) i].count);
    Dice dice (g.seed, 71);

    // NEXT lets the counters run on from where the last take ended.
    const int skip = juce::jmin (400000, juce::jmax (0, g.generation) * len);
    for (int t = 0; t < skip + len; ++t)
    {
        std::array<bool, kNumGenCounters> plays {};
        for (int i = 0; i < n; ++i)
            if (count[(size_t) i] > 0 && --left[(size_t) i] < 0)
            {
                plays[(size_t) i] = true;
                left[(size_t) i] = count[(size_t) i] - 1;
            }
        for (int i = 0; i < n; ++i)
        {
            if (! plays[(size_t) i]) continue;
            const auto& c = g.counters[(size_t) i];
            const auto to = (size_t) juce::jlimit (0, kNumGenCounters - 1, (int) c.target);
            if (count[to] > 0)
            {
                auto& x = count[to];
                switch ((CounterRule) c.rule)
                {
                    case CounterRule::None:    break;
                    case CounterRule::Restart: break;
                    case CounterRule::Longer:  x = x % kMaxCounter + 1; break;
                    case CounterRule::Shorter: x = x > 1 ? x - 1 : kMaxCounter; break;
                    case CounterRule::Random:  x = 1 + dice.below (kMaxCounter); break;
                }
                // Any change starts the other counter afresh, so the new
                // number is what you hear from here on.
                if ((CounterRule) c.rule != CounterRule::None) left[to] = x - 1;
            }
            if (t < skip) continue;
            const auto& lane = act.drum.lanes[(size_t) i];
            const int s = t - skip;
            if (s < laneLength (act, lane)) putHit (act, lane.midiNote, s, accentFor (s));
        }
    }
}

// ===========================================================================
// Map
// ===========================================================================

std::pair<float, float> stylePosition (int style)
{
    // Straight on the left, broken on the right; laid back below, busy above.
    // In the order of the style table.
    static const std::pair<float, float> at[] = {
        { 0.12f, 0.38f }, { 0.10f, 0.82f }, { 0.36f, 0.88f }, { 0.60f, 0.52f }, { 0.42f, 0.14f }, { 0.66f, 0.18f },
        { 0.34f, 0.52f }, { 0.68f, 0.80f }, { 0.88f, 0.56f }, { 0.90f, 0.12f }, { 0.92f, 0.90f } };
    return at[(size_t) juce::jlimit (0, (int) (sizeof (at) / sizeof (at[0])) - 1, style)];
}

void generateStyleMap (Act& act, const GenSettings& g)
{
    const int len = actLength (act), styles = numDrumStyles();
    const auto kit = kitLanesOf (act);

    // Nearer styles count for more; on top of one there is nothing else.
    std::vector<float> w ((size_t) styles);
    float total = 0.0f, claps = 0.0f;
    for (int i = 0; i < styles; ++i)
    {
        const auto [x, y] = stylePosition (i);
        const float d2 = (x - g.mapX) * (x - g.mapX) + (y - g.mapY) * (y - g.mapY);
        const float v = 1.0f / (d2 * d2 + 1.0e-5f);
        w[(size_t) i] = v; total += v;
        if (styleClaps (i)) claps += v;
    }

    const int back = kit.clap >= 0 && (claps > 0.5f * total || kit.snare < 0) ? kit.clap : kit.snare;
    const int hat  = kit.hat >= 0 ? kit.hat : kit.ride;
    int perc = kit.perc;
    if (perc < 0 && kit.clap >= 0 && back != kit.clap) perc = kit.clap;
    const std::array<int, kNumMapDrums> lanes { { kit.kick, back, hat, kit.open, perc } };
    for (const int li : { kit.kick, kit.snare, kit.clap, hat, kit.open, perc })
        if (li >= 0) clearLane (act, act.drum.lanes[(size_t) li].midiNote);

    Dice dice (g.seed ^ (juce::uint32) (g.generation * 7919), 72);
    for (int s = 0; s < len; ++s)
    {
        bool openHere = false;
        for (int d : { (int) kMapOpen, (int) kMapKick, (int) kMapSnare, (int) kMapHats, (int) kMapPerc })
        {
            const float wobble = (dice.uni() - 0.5f) * 0.7f * g.mapVary;     // always drawn: a knob never shifts the rest
            const int li = lanes[(size_t) d];
            if (li < 0 || g.mapFill[(size_t) d] <= 0.0f || (d == kMapHats && openHere)) continue;
            float level = 0.0f;
            for (int i = 0; i < styles; ++i) level += w[(size_t) i] * styleLevel (i, (MapDrum) d, s);
            level /= total;
            if (level <= 0.02f || level + (s % 16 == 0 && d == kMapKick ? 0.0f : wobble) < 1.0f - g.mapFill[(size_t) d]) continue;
            if (d == kMapOpen) openHere = true;
            const auto& lane = act.drum.lanes[(size_t) li];
            if (s >= laneLength (act, lane)) continue;
            // A hit the style only half wants is a soft one.
            const float vel = d == kMapHats ? 0.45f + 0.1f * (float) juce::jmin (3, weight (s)) + 0.1f * level : 0.3f + 0.65f * level;
            putHit (act, lane.midiNote, s, vel);
        }
    }
}

// ===========================================================================
// Rolling settings
// ===========================================================================

void rollGenSettings (GenSettings& g, const Act& act)
{
    Dice dice (g.seed, 73);
    const int len = actLength (act);
    const bool drum = act.mode == Mode::Drum;

    if (! drum && g.melRole == kRoleMuse)
    {
        auto b = [&dice] (int from, int to) { return (juce::int8) (8 + from + dice.below (to - from + 1)); };
        static const int counts[] { 3, 4, 5, 7, 8 };
        // One slider or two on a counter gives the ear something steady.
        for (int i = 0; i < 3; ++i) g.muse[(size_t) i] = dice.chance (0.35f) ? (juce::int8) dice.pick (counts) : b (1, 12);
        g.muse[3] = dice.chance (0.35f) ? (juce::int8) 0 : dice.chance (0.3f) ? (juce::int8) 6 : b (4, 31);
        // The theme needs the register in it, or nothing ever changes.
        const int at = dice.below (4);
        for (int i = 0; i < 4; ++i)
            g.muse[(size_t) (4 + i)] = i == at ? b (3, 31) : dice.chance (0.35f) ? (juce::int8) 0
                                     : dice.chance (0.25f) ? (juce::int8) dice.pick (counts) : b (1, 31);
        return;
    }

    if ((! drum && g.melRole == kRoleShapes) || (drum && g.drumEngine == kEngineShapes))
    {
        const auto kit = kitLanesOf (act);
        const int lanes[] { kit.kick, kit.hat >= 0 ? kit.hat : kit.ride, kit.snare >= 0 ? kit.snare : kit.clap, kit.perc };
        const int shapes = 2 + dice.below (3);
        static const int first[] { 3, 4, 5, 4, 3 }, later[] { 2, 3, 4, 5, 6, 7, 8 };
        for (int i = 0; i < kNumGenShapes; ++i)
        {
            auto& s = g.shapes[(size_t) i];
            const int li = drum ? lanes[i] : 0;
            s.lane  = (juce::int8) juce::jmax (0, li);
            s.sides = (juce::int8) (i >= shapes || li < 0 ? 0 : i == 0 ? dice.pick (first) : drum && i == 1 ? 5 + dice.below (5) : dice.pick (later));
            s.turn  = (juce::int8) (i == 0 ? 0 : dice.below (juce::jmin (16, len)));
        }
        return;
    }

    if (drum && g.drumEngine == kEngineCounters)
    {
        const auto kit = kitLanesOf (act);
        std::vector<int> used;
        for (auto& c : g.counters) c = {};
        auto set = [&] (int li, int count)
        {
            if (li < 0 || li >= kNumGenCounters || count <= 0) return;
            g.counters[(size_t) li].count = (juce::int8) count;
            used.push_back (li);
        };
        static const int kicks[] { 3, 4, 4, 5, 6 }, snares[] { 7, 8, 8, 5, 6 }, hats[] { 1, 2, 2, 3 }, rest[] { 7, 9, 10, 11, 13 };
        set (kit.kick, dice.pick (kicks));
        set (kit.snare >= 0 ? kit.snare : kit.clap, dice.pick (snares));
        set (kit.hat >= 0 ? kit.hat : kit.ride, dice.pick (hats));
        if (dice.chance (0.7f)) set (kit.open, dice.pick (rest));
        if (dice.chance (0.7f)) set (kit.perc, dice.pick (rest));
        if (! kit.toms.empty() && dice.chance (0.4f)) set (kit.toms[0], dice.pick (rest));
        for (int k = 0; k < 2 && used.size() > 1; ++k)
        {
            const int from = used[(size_t) dice.below ((int) used.size())];
            int to = used[(size_t) dice.below ((int) used.size())];
            static const int rules[] { 1, 1, 2, 3, 4 };
            g.counters[(size_t) from].rule = (juce::int8) dice.pick (rules);
            if (to == from && g.counters[(size_t) from].rule == (int) CounterRule::Restart) to = used[0] == from ? used[1] : used[0];
            g.counters[(size_t) from].target = (juce::int8) to;
        }
        return;
    }

    if (drum && g.drumEngine == kEngineMap)
    {
        g.mapX = std::round (dice.uni() * 100.0f) / 100.0f;
        g.mapY = std::round (dice.uni() * 100.0f) / 100.0f;
    }
}

bool generatorNeedsBase (const Act& act, const GenSettings& g)
{
    return act.mode == Mode::Drum ? g.drumEngine >= kEngineMap : g.melRole == kRoleShapes;
}

// ===========================================================================
// Continue
// ===========================================================================

bool canContinue (const Act& act, int times)
{
    if (times < 2 || actLength (act) * times > 64 || act.mode == Mode::Chord) return false;
    for (int s = 0; s < actLength (act); ++s) if (! act.steps[(size_t) s].notes.empty()) return true;
    return false;
}

namespace
{
    enum class Part { Answer, Again, Ending };

    void moveStep (const Act& act, GridStep& st, int rows)
    {
        for (auto& n : st.notes) n.pitch = pitchOf (act, rowOf (act, n.pitch) + rows);
    }

    // Puts a step's lowest note on the scale degree (0 = the key) nearest to
    // where it is, the rest of its chord moving along.
    void landOn (const Act& act, GridStep& st, int degree)
    {
        if (st.notes.empty()) return;
        const int deg = scaleDegreesPerOctave (act.scale);
        int low = 127;
        for (const auto& n : st.notes) low = juce::jmin (low, n.pitch);
        int up = ((degree - rowOf (act, low)) % deg + deg) % deg;
        moveStep (act, st, up > deg / 2 ? up - deg : up);
    }

    void varyLine (Act& act, int from, int len, Part part, Dice& dice)
    {
        std::vector<int> on;
        for (int s = from; s < from + len; ++s) if (! act.steps[(size_t) s].notes.empty()) on.push_back (s);
        if (on.empty()) return;
        const int n = (int) on.size(), fifth = juce::jmin (4, scaleDegreesPerOctave (act.scale) - 1);
        auto step = [&] (int i) -> GridStep& { return act.steps[(size_t) on[(size_t) i]]; };

        if (act.mode == Mode::Arp)      // the notes are the arpeggio's pool: only the odd one moves
        {
            if (part != Part::Again) moveStep (act, step (n - 1), dice.chance (0.5f) ? 1 : -1);
            return;
        }
        // The start comes back with a single note changed.
        if (part == Part::Again)
        {
            const int i = n - 1 - dice.below (juce::jmax (1, n / 2));
            if (n > 1) moveStep (act, step (i), dice.chance (0.5f) ? 1 : -1);
            return;
        }
        // The answer and the ending begin like the start and go their own way
        // from about half way.
        const int turn = juce::jmin (n - 1, juce::jmax (1, n / 2));
        const int dir = part == Part::Answer ? (dice.chance (0.6f) ? 1 : -1) : -1;
        const int by = 1 + dice.below (2);
        for (int i = n > 2 ? turn : n - 1; i < n; ++i) moveStep (act, step (i), dir * by);
        if (n > 4 && dice.chance (0.6f))
        {
            // A small change of rhythm: one weak note moves into a gap next to it.
            for (int i = turn; i < n - 1; ++i)
            {
                const int s = on[(size_t) i], to = s + 1;
                if (weight (s) > 1 || to >= on[(size_t) i + 1] || step (i).notes[0].lengthSteps > 1) continue;
                std::swap (act.steps[(size_t) s], act.steps[(size_t) to]);
                on[(size_t) i] = to;
                break;
            }
        }
        landOn (act, step (n - 1), part == Part::Answer ? fifth : 0);
    }

    void varyDrums (Act& act, int from, int len, Part part, Dice& dice)
    {
        const auto kit = kitLanesOf (act);
        // A lane with a loop of its own goes on round by itself.
        auto noteOf2 = [&] (int li) { return li < 0 || act.drum.lanes[(size_t) li].length > 0 ? -1 : act.drum.lanes[(size_t) li].midiNote; };
        auto has = [&] (int s, int note)
        { for (const auto& n : act.steps[(size_t) s].notes) if (n.pitch == note) return true; return false; };
        auto drop = [&] (int s, int note)
        {
            auto& v = act.steps[(size_t) s].notes;
            v.erase (std::remove_if (v.begin(), v.end(), [note] (const Note& n) { return n.pitch == note; }), v.end());
        };

        const int kick = noteOf2 (kit.kick), snare = noteOf2 (kit.snare >= 0 ? kit.snare : kit.clap);
        if (kick >= 0)
        {
            // Move one of the weaker kicks to another weak step.
            std::vector<int> weak, gaps;
            for (int s = from + (part == Part::Again ? 0 : len / 2); s < from + len; ++s)
                if (weight (s) <= 1) (has (s, kick) ? weak : gaps).push_back (s);
            gaps.erase (std::remove_if (gaps.begin(), gaps.end(), [&] (int s) { return snare >= 0 && has (s, snare); }), gaps.end());
            if (! weak.empty() && ! gaps.empty())
            {
                drop (weak[(size_t) dice.below ((int) weak.size())], kick);
                putHit (act, kick, gaps[(size_t) dice.below ((int) gaps.size())], 0.78f);
            }
            else if (part == Part::Answer && ! gaps.empty()) putHit (act, kick, gaps[(size_t) dice.below ((int) gaps.size())], 0.72f);
        }
        if (part != Part::Ending) return;

        // The fill: a run into the top of the loop.
        std::vector<int> run;
        if (snare >= 0) run.push_back (snare);
        for (const int t : kit.toms) if (noteOf2 (t) >= 0) run.push_back (noteOf2 (t));
        const int fill = juce::jlimit (1, 8, len / 4);
        for (int i = 0; i < fill && ! run.empty(); ++i)
        {
            const int s = from + len - fill + i;
            if (kick >= 0 && i > 0) drop (s, kick);
            if (i < fill - 1 && ! dice.chance (0.75f)) continue;
            const size_t at = run.size() == 1 ? 0 : (size_t) juce::jmin ((int) run.size() - 1, i * (int) run.size() / fill);
            putHit (act, run[at], s, 0.55f + 0.4f * (float) (i + 1) / (float) fill);
        }
    }
}

bool continuePattern (Act& act, int times, juce::uint32 seed)
{
    if (! canContinue (act, times)) return false;
    const int len = actLength (act);
    Dice dice (seed, 74);
    // A lane with a shorter loop of its own goes round by itself, so its notes
    // are not copied; one that was as long as the Act grows with it.
    std::array<bool, 128> own {};
    if (act.mode == Mode::Drum)
        for (auto& l : act.drum.lanes)
        {
            if (l.length >= len) l.length = 0;
            else if (l.length > 0) own[(size_t) juce::jlimit (0, 127, l.midiNote)] = true;
        }
    for (int part = 1; part < times; ++part)
    {
        for (int s = 0; s < len; ++s)
        {
            auto& to = act.steps[(size_t) (part * len + s)];
            to = act.steps[(size_t) s];
            for (auto& n : to.notes) n.pinned = false;
            to.notes.erase (std::remove_if (to.notes.begin(), to.notes.end(), [&own] (const Note& n) { return own[(size_t) juce::jlimit (0, 127, n.pitch)]; }), to.notes.end());
        }
        for (auto& lane : act.ccLanes)
            for (int s = 0; s < len; ++s) lane.values[(size_t) (part * len + s)] = lane.values[(size_t) s];
        // The new parts are written out, so what the last one of them is
        // decides how it ends.
        const Part kind = part == times - 1 ? Part::Ending : part % 2 == 1 ? Part::Answer : Part::Again;
        if (act.mode == Mode::Drum) varyDrums (act, part * len, len, kind, dice);
        else                        varyLine  (act, part * len, len, kind, dice);
    }
    act.length    = len * times;
    act.pageCount = juce::jlimit (1, 4, (act.length + 15) / 16);
    return true;
}

// ===========================================================================
// Tapping and playing it in
// ===========================================================================

std::vector<int> stepsWithNotes (const Act& act)
{
    std::vector<int> out;
    for (int s = 0; s < actLength (act); ++s) if (! act.steps[(size_t) s].notes.empty()) out.push_back (s);
    return out;
}

void applyTappedRhythm (Act& act, const std::vector<TapHit>& taps, int drumNote)
{
    const int len = actLength (act);
    // In time order, one per step (the louder of two).
    std::array<const TapHit*, 64> at {};
    for (const auto& t : taps)
    {
        if (t.step < 0 || t.step >= len) continue;
        auto& x = at[(size_t) t.step];
        if (x == nullptr || t.velocity > x->velocity) x = &t;
    }
    if (std::none_of (at.begin(), at.end(), [] (const TapHit* t) { return t != nullptr; })) return;

    if (act.mode == Mode::Drum)
    {
        if (drumNote < 0) return;
        clearLane (act, drumNote);
        for (int s = 0; s < len; ++s) if (at[(size_t) s] != nullptr) putHit (act, drumNote, s, at[(size_t) s]->velocity);
        return;
    }

    const auto line = lineOf (act);
    for (int s = 0; s < len; ++s) act.steps[(size_t) s] = GridStep{};
    size_t k = 0;
    for (int s = 0; s < len; ++s)
    {
        if (at[(size_t) s] == nullptr) continue;
        int room = 1;       // up to the next one, round the end of the loop
        while (room < len && at[(size_t) ((s + room) % len)] == nullptr) ++room;
        auto notes = line[k++ % line.size()];
        for (auto& n : notes)
        {
            n.velocity    = juce::jlimit (0.05f, 1.0f, at[(size_t) s]->velocity);
            n.lengthSteps = juce::jlimit (1, room, at[(size_t) s]->length > 0 ? at[(size_t) s]->length : n.lengthSteps);
        }
        act.steps[(size_t) s].notes = std::move (notes);
    }
}

void applyPlayedPitches (Act& act, const std::vector<std::vector<int>>& groups)
{
    if (act.mode == Mode::Drum || act.mode == Mode::Chord) return;
    const auto steps = stepsWithNotes (act);
    for (size_t k = 0; k < steps.size() && k < groups.size(); ++k)
    {
        auto& notes = act.steps[(size_t) steps[k]].notes;
        const Note feel = notes.front();
        std::vector<Note> made;
        for (const int p : groups[k])
        {
            if (act.mode == Mode::Mono && ! made.empty()) break;
            if (std::any_of (made.begin(), made.end(), [p] (const Note& n) { return n.pitch == p; })) continue;
            made.push_back (feel);
            made.back().pitch  = juce::jlimit (0, 127, p);
            made.back().pinned = false;
        }
        if (! made.empty()) notes = std::move (made);
    }
}

// ===========================================================================
// Pinned notes
// ===========================================================================

void keepPinned (Act& act, const std::array<GridStep, 64>& before, const GenSettings& g, bool generated)
{
    const int len = actLength (act);
    std::vector<int> pins;
    for (int s = 0; s < len; ++s)
        if (std::any_of (before[(size_t) s].notes.begin(), before[(size_t) s].notes.end(), [] (const Note& n) { return n.pinned; }))
            pins.push_back (s);

    // A tool that moves steps took the pinned ones along: they stay put.
    for (auto& st : act.steps)
        st.notes.erase (std::remove_if (st.notes.begin(), st.notes.end(), [] (const Note& n) { return n.pinned; }), st.notes.end());
    if (pins.empty()) return;

    const bool drum = act.mode == Mode::Drum;
    // One line of notes: a pinned step is only the pinned note.
    const bool line = act.mode == Mode::Mono || (generated && ! drum && g.melRole != kRoleChords);
    for (const int s : pins)
    {
        auto now = act.steps[(size_t) s].notes;
        auto& st = act.steps[(size_t) s];
        st = before[(size_t) s];        // its repeats, condition and timing come too
        st.notes.erase (std::remove_if (st.notes.begin(), st.notes.end(), [] (const Note& n) { return ! n.pinned; }), st.notes.end());
        int longest = 1;
        for (const auto& n : st.notes) longest = juce::jmax (longest, n.lengthSteps);
        if (! line)
        {
            for (auto& n : now)
                if (std::none_of (st.notes.begin(), st.notes.end(), [&n] (const Note& p) { return p.pitch == n.pitch; })) st.notes.push_back (n);
            continue;
        }
        // Nothing new under a long pinned note, and nothing held over it.
        for (int k = s + 1; k < juce::jmin (len, s + longest); ++k)
            if (std::find (pins.begin(), pins.end(), k) == pins.end()) act.steps[(size_t) k].notes.clear();
        for (int k = 0; k < s; ++k)
            for (auto& n : act.steps[(size_t) k].notes)
                if (! n.pinned) n.lengthSteps = juce::jmin (n.lengthSteps, s - k);
    }
    if (drum || ! generated || ! line) return;

    // Join up: the notes either side of a pinned one come within reach of it.
    // Whole octaves first; then, when no chords or roots are at stake, the
    // neighbour itself moves to two scale steps away.
    const bool free = g.melRole == kRoleMelody && g.melFollowAct < 0;
    const auto on = stepsWithNotes (act);
    const int n = (int) on.size();
    auto isPin = [&] (int i) { return std::find (pins.begin(), pins.end(), on[(size_t) i]) != pins.end(); };
    for (int i = 0; i < n; ++i)
    {
        if (! isPin (i)) continue;
        const int target = act.steps[(size_t) on[(size_t) i]].notes[0].pitch;
        for (const int dir : { -1, 1 })
            for (int k = 1; k <= 2; ++k)
            {
                const int j = ((i + dir * k) % n + n) % n;
                if (j == i || isPin (j)) break;
                auto& note = act.steps[(size_t) on[(size_t) j]].notes[0];
                while (note.pitch - target > 6)  note.pitch -= 12;
                while (target - note.pitch > 6)  note.pitch += 12;
                const int gap = rowOf (act, note.pitch) - rowOf (act, target);
                if (k == 1 && free && std::abs (gap) > 2) note.pitch = pitchOf (act, rowOf (act, target) + (gap > 0 ? 2 : -2));
            }
    }
}

} // namespace gridtheory
