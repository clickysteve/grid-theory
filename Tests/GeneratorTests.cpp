// GeneratorTests.cpp: the GEN panel's melody and beat generators.

#include <juce_core/juce_core.h>
#include "Generators.h"
#include "Breakery.h"
#include "NewMaterial.h"
#include "ChordTrack.h"
#include "ScaleUtil.h"
#include "SeqHelpers.h"
#include <iostream>
#include <set>

using namespace gridtheory;

static int failures = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { std::cout << "FAIL: " << msg << "\n"; ++failures; } \
} while (0)

namespace
{
    Act pitchedAct (int length, Scale scale = Scale::Major, int key = 0)
    {
        Act a;
        a.mode = Mode::Mono;
        a.length = length;
        a.scale = scale;
        a.key = key;
        return a;
    }

    Act drumAct (int length)
    {
        Act a;
        a.mode = Mode::Drum;
        a.length = length;
        struct D { int note; const char* name; };
        for (D d : { D { 36, "Kick" }, D { 38, "Snare" }, D { 42, "HH-C" }, D { 46, "HH-O" },
                     D { 41, "Tom-L" }, D { 45, "Tom-R" }, D { 48, "FX" }, D { 39, "Clap" },
                     D { 49, "Crash" }, D { 51, "Ride" } })
        {
            DrumLane l; l.midiNote = d.note; l.name = d.name;
            a.drum.lanes.push_back (l);
        }
        return a;
    }

    int pitchAt (const Act& a, int s) { return a.steps[(size_t) s].notes.empty() ? -1 : a.steps[(size_t) s].notes[0].pitch; }

    int hitsOf (const Act& a, int pitch, int from = 0, int to = 64)
    {
        int n = 0;
        for (int s = from; s < juce::jmin (to, a.length); ++s)
            for (const auto& x : a.steps[(size_t) s].notes) if (x.pitch == pitch) ++n;
        return n;
    }

    int totalHits (const Act& a)
    {
        int n = 0;
        for (int s = 0; s < a.length; ++s) n += (int) a.steps[(size_t) s].notes.size();
        return n;
    }

    bool sameNotes (const Act& a, const Act& b)
    {
        for (int s = 0; s < 64; ++s)
        {
            const auto& x = a.steps[(size_t) s].notes;
            const auto& y = b.steps[(size_t) s].notes;
            if (x.size() != y.size()) return false;
            for (size_t i = 0; i < x.size(); ++i)
                if (x[i].pitch != y[i].pitch || x[i].lengthSteps != y[i].lengthSteps
                    || std::abs (x[i].velocity - y[i].velocity) > 1e-6f) return false;
        }
        return true;
    }

    bool inScale (int pitch, Scale sc, int key)
    {
        auto def = scaleDefinition (sc);
        const int pc = ((pitch - key) % 12 + 12) % 12;
        for (int i = 0; i < def.count; ++i) if (def.steps[i] == pc) return true;
        return false;
    }
}

int main()
{
    // --- Melody: deterministic, seed-dependent, in scale, in range ----------
    {
        GenSettings g; g.seed = 1234; g.melRange = 2; g.melOctave = 5;
        Act a = pitchedAct (32, Scale::Dorian, 2), b = a;
        generateMelody (a, g, nullptr);
        generateMelody (b, g, nullptr);
        CHECK (sameNotes (a, b), "melody: same settings give the same notes");

        Act c = pitchedAct (32, Scale::Dorian, 2);
        g.seed = 99;
        generateMelody (c, g, nullptr);
        CHECK (! sameNotes (a, c), "melody: a new seed gives a new line");

        bool scaleOk = true, rangeOk = true;
        const int lo = 5 * 12 + 2, hi = lo + 24;
        for (int s = 0; s < 32; ++s)
            for (const auto& n : a.steps[(size_t) s].notes)
            {
                if (! inScale (n.pitch, Scale::Dorian, 2)) scaleOk = false;
                if (n.pitch < lo || n.pitch > hi) rangeOk = false;
            }
        CHECK (scaleOk, "melody: every note is in the Act's scale");
        CHECK (rangeOk, "melody: every note is inside the chosen range");
        CHECK (pitchAt (a, 0) >= 0, "melody: the downbeat always has a note");
        CHECK (pitchAt (a, 16) >= 0, "melody: the second bar's downbeat too");
    }

    // --- Melody: CHANGE 0 locks the loop (Turing) ---------------------------
    // With SMOOTH 0 the pitch at each step depends only on the register, so
    // a locked 4-step register repeats its pitches every 4 steps.
    {
        GenSettings g; g.melPhrase = 0.0f; g.seed = 7; g.melLength = 4; g.melChange = 0.0f; g.melSmooth = 0.0f;
        g.melDensity = 1.0f;
        Act a = pitchedAct (16);
        generateMelody (a, g, nullptr);
        bool periodic = true;
        for (int s = 0; s + 4 < 16; ++s)
            if (pitchAt (a, s) >= 0 && pitchAt (a, s + 4) >= 0 && pitchAt (a, s) != pitchAt (a, s + 4))
                periodic = false;
        CHECK (periodic, "melody: a locked 4-step register repeats every 4 steps");

        // NEXT on a locked loop changes nothing; on a drifting one it does.
        Act b = pitchedAct (16);
        GenSettings g2 = g; g2.generation = 3;
        generateMelody (b, g2, nullptr);
        CHECK (sameNotes (a, b), "melody: NEXT leaves a locked loop alone");

        GenSettings d = g; d.melChange = 0.7f; d.melLength = 8;
        Act c0 = pitchedAct (16), c1 = pitchedAct (16);
        generateMelody (c0, d, nullptr);
        d.generation = 1;
        generateMelody (c1, d, nullptr);
        CHECK (! sameNotes (c0, c1), "melody: NEXT drifts an unlocked loop");

        // A 16-step locked register over 32 steps: bar 2 copies bar 1 exactly.
        GenSettings e; e.melPhrase = 0.0f; e.seed = 31; e.melLength = 16; e.melChange = 0.0f; e.melSmooth = 0.0f;
        Act f = pitchedAct (32);
        generateMelody (f, e, nullptr);
        bool same = true;
        for (int s = 0; s < 16; ++s) if (pitchAt (f, s) != pitchAt (f, s + 16)) same = false;
        CHECK (same, "melody: a locked 16-step loop repeats bar for bar");
    }

    // --- Melody: SMOOTH keeps leaps small -----------------------------------
    {
        int jumpyMax = 0, smoothMax = 0;
        for (juce::uint32 seed = 1; seed <= 20; ++seed)
        {
            for (float sm : { 0.0f, 1.0f })
            {
                GenSettings g; g.melPhrase = 0.0f; g.seed = seed; g.melSmooth = sm; g.melRange = 3; g.melDensity = 1.0f;
                Act a = pitchedAct (32);
                generateMelody (a, g, nullptr);
                int prev = -1, mx = 0;
                for (int s = 0; s < 32; ++s)
                    if (const int p = pitchAt (a, s); p >= 0) { if (prev >= 0) mx = juce::jmax (mx, std::abs (p - prev)); prev = p; }
                (sm == 0.0f ? jumpyMax : smoothMax) = juce::jmax (sm == 0.0f ? jumpyMax : smoothMax, mx);
            }
        }
        CHECK (smoothMax <= 5, "melody: SMOOTH 1 moves by step (max leap "
                               + std::to_string (smoothMax) + " semis)");
        CHECK (jumpyMax > smoothMax, "melody: SMOOTH 0 allows bigger leaps");
    }

    // --- Melody: following chords ------------------------------------------
    // Chord Act: C major triad for bar 1, A minor for bar 2. Every melody
    // note on a beat is a chord tone of the chord sounding there.
    {
        Act chordsAct = pitchedAct (32);
        chordsAct.mode = Mode::Poly;
        for (int p : { 60, 64, 67 }) { Note n; n.pitch = p; n.lengthSteps = 16; chordsAct.steps[0].notes.push_back (n); }
        for (int p : { 57, 60, 64 }) { Note n; n.pitch = p; n.lengthSteps = 16; chordsAct.steps[16].notes.push_back (n); }
        const auto map = chordMapFromAct (chordsAct);
        CHECK (map.any && map.root[0] == 0 && map.root[20] == 9, "chords: roots read from root-position triads");

        bool ok = true;
        for (juce::uint32 seed = 1; seed <= 10; ++seed)
        {
            GenSettings g; g.seed = seed; g.melDensity = 0.9f;
            Act a = pitchedAct (32);
            generateMelody (a, g, &map);
            for (int s = 0; s < 32; s += 4)
                if (const int p = pitchAt (a, s); p >= 0 && ! map.pcs[(size_t) s][(size_t) (p % 12)]) ok = false;
        }
        CHECK (ok, "melody: notes on the beat are chord tones");

        // Bass: low, and the root on the downbeats.
        GenSettings b; b.seed = 5; b.melRole = 1; b.melOctave = 5;
        Act bass = pitchedAct (32);
        generateMelody (bass, b, &map);
        CHECK (pitchAt (bass, 0) >= 0 && pitchAt (bass, 0) % 12 == 0, "bass: C root on bar 1");
        CHECK (pitchAt (bass, 16) >= 0 && pitchAt (bass, 16) % 12 == 9, "bass: A root on bar 2");
        bool low = true;
        for (int s = 0; s < 32; ++s) if (pitchAt (bass, s) > 3 * 12 + 12) low = false;
        CHECK (low, "bass: stays within an octave of the bass register");
    }

    // --- Chord map: inversions -----------------------------------------------
    // Em/B (B E G), F/C (C F A) and G7/F (F G B D) still name their real roots.
    {
        Act inv = pitchedAct (48);
        inv.mode = Mode::Poly;
        auto put = [&inv] (int step, std::initializer_list<int> ps) {
            for (int p : ps) { Note n; n.pitch = p; n.lengthSteps = 16; inv.steps[(size_t) step].notes.push_back (n); }
        };
        put (0, { 59, 64, 67 });
        put (16, { 60, 65, 69 });
        put (32, { 53, 55, 59, 62 });
        const auto map = chordMapFromAct (inv);
        CHECK (map.root[0] == 4, "chord root: Em/B is E");
        CHECK (map.root[16] == 5, "chord root: F/C is F");
        CHECK (map.root[32] == 7, "chord root: G7/F is G");
    }

    // --- Chord map: aligned by time ------------------------------------------
    // A four-bar progression at 1/16 (one chord per bar) followed by a 1/4
    // Act: four of its steps per bar, so steps 0, 4, 8, 12 fall on the four
    // bars' chords. A 1/16 Act reads it step for step.
    {
        Act prog = pitchedAct (64);
        prog.mode = Mode::Poly;
        const int roots[4] = { 60, 67, 69, 65 };   // C G A F
        for (int c = 0; c < 4; ++c)
        {
            Note n; n.pitch = roots[c]; n.lengthSteps = 16;
            prog.steps[(size_t) (c * 16)].notes.push_back (n);
        }
        const auto quarter = chordMapFromAct (prog, 4);
        CHECK (quarter.root[0] == 0 && quarter.root[3] == 0 && quarter.root[4] == 7
               && quarter.root[8] == 9 && quarter.root[12] == 5,
               "chord map: a 1/4 Act reads the progression bar by bar");
        const auto sixteenth = chordMapFromAct (prog, 16);
        CHECK (sixteenth.root[15] == 0 && sixteenth.root[16] == 7, "chord map: 1/16 reads step for step");
    }

    // --- Chords: diatonic progressions --------------------------------------
    {
        GenSettings g; g.seed = 11; g.melRole = 2; g.melDensity = 0.2f; g.melSmooth = 0.8f;
        Act a = pitchedAct (64, Scale::Major, 0);
        a.mode = Mode::Poly;
        generateChords (a, g);
        bool ok = true;
        int chords = 0;
        for (int s = 0; s < 64; ++s)
        {
            const auto& ns = a.steps[(size_t) s].notes;
            if (ns.empty()) continue;
            ++chords;
            if (ns.size() != 3) ok = false;
            for (const auto& n : ns) if (! inScale (n.pitch, Scale::Major, 0)) ok = false;
            if (ns[0].lengthSteps != 16) ok = false;
        }
        CHECK (ok && chords == 4, "chords: four held in-scale triads, one per bar");

        // Voice leading keeps the top voices close: no voice jumps more than
        // a fifth between neighbouring chords.
        int prevTop = -1, maxMove = 0;
        for (int s = 0; s < 64; s += 16)
        {
            int top = 0;
            for (const auto& n : a.steps[(size_t) s].notes) top = juce::jmax (top, n.pitch);
            if (prevTop >= 0) maxMove = juce::jmax (maxMove, std::abs (top - prevTop));
            prevTop = top;
        }
        CHECK (maxMove <= 7, "chords: smooth voice leading (top voice moved "
                             + std::to_string (maxMove) + ")");

        // Minor scale starts on the minor tonic and stabs at higher density.
        GenSettings m = g; m.melDensity = 0.75f;
        Act b = pitchedAct (16, Scale::NaturalMinor, 9);
        b.mode = Mode::Poly;
        generateChords (b, m);
        CHECK (! b.steps[0].notes.empty() && b.steps[0].notes.size() == 4, "chords: dense setting adds sevenths");
        int hitSteps = 0;
        for (int s = 0; s < 16; ++s) if (! b.steps[(size_t) s].notes.empty()) ++hitSteps;
        CHECK (hitSteps >= 4, "chords: dense setting re-strikes on the beat");

        GenSettings n2 = g; n2.generation = 1;
        Act c = pitchedAct (64); c.mode = Mode::Poly;
        generateChords (c, n2);
        CHECK (! sameNotes (a, c), "chords: NEXT moves to another progression");
    }

    // --- Beat: determinism, lanes, backbeat --------------------------------
    {
        GenSettings g; g.seed = 42; g.drumStyle = 3;   // Funk
        Act a = drumAct (16), b = drumAct (16);
        generateDrums (a, g);
        generateDrums (b, g);
        CHECK (sameNotes (a, b), "beat: same settings give the same beat");

        bool lanesOk = true;
        for (int s = 0; s < 16; ++s)
            for (const auto& n : a.steps[(size_t) s].notes)
                if (drumLaneIndexForPitch (a, n.pitch) < 0) lanesOk = false;
        CHECK (lanesOk, "beat: every hit lands on a lane of the kit");
        CHECK (hitsOf (a, 36, 0, 1) == 1, "beat: kick on the downbeat");
        CHECK (hitsOf (a, 42) >= 4, "beat: hats keep time");

        // Low syncopation Boom bap almost never displaces: snare on 2 and 4.
        int straight = 0;
        for (juce::uint32 seed = 1; seed <= 20; ++seed)
        {
            GenSettings h; h.seed = seed; h.drumStyle = 5; h.drumSync = 0.0f;
            Act x = drumAct (16);
            generateDrums (x, h);
            bool bb = false;
            for (const auto& n : x.steps[4].notes)  if (n.pitch == 38 && n.velocity > 0.8f) bb = true;
            for (const auto& n : x.steps[12].notes) if (n.pitch == 38 && n.velocity > 0.8f) bb = bb && true;
            if (bb) ++straight;
        }
        CHECK (straight >= 19, "beat: boom bap snare on 2 and 4 (" + std::to_string (straight) + "/20)");

        // House: four on the floor, clap on the backbeat.
        GenSettings hs; hs.seed = 3; hs.drumStyle = 0;
        Act house = drumAct (16);
        generateDrums (house, hs);
        CHECK (hitsOf (house, 36, 0, 1) && hitsOf (house, 36, 4, 5) && hitsOf (house, 36, 8, 9)
               && hitsOf (house, 36, 12, 13), "beat: house kick on every beat");
        CHECK (hitsOf (house, 39, 4, 5) && hitsOf (house, 39, 12, 13), "beat: house clap on 2 and 4");
    }

    // --- Beat: density and fills respond -----------------------------------
    {
        int sparse = 0, busy = 0, fillNone = 0, fillLots = 0;
        for (juce::uint32 seed = 1; seed <= 20; ++seed)
        {
            for (float d : { 0.1f, 0.9f })
            {
                GenSettings g; g.seed = seed; g.drumStyle = 3; g.drumDensity = d; g.drumGhosts = d; g.drumHats = d;
                Act a = drumAct (16);
                generateDrums (a, g);
                (d < 0.5f ? sparse : busy) += totalHits (a);
            }
            for (float f : { 0.0f, 1.0f })
            {
                GenSettings g; g.seed = seed; g.drumStyle = 4; g.drumFills = f;
                Act a = drumAct (64);
                generateDrums (a, g);
                int n = 0;
                for (int p : { 38, 41, 45, 48 }) n += hitsOf (a, p, 56, 64);
                (f < 0.5f ? fillNone : fillLots) += n;
            }
        }
        CHECK (busy > sparse, "beat: DENSITY adds hits");
        CHECK (fillLots > fillNone + 20, "beat: FILLS put a run at the end of the phrase");
    }

    // --- Beat: lanes the generator does not own are left alone --------------
    {
        Act a = drumAct (16);
        DrumLane cow; cow.midiNote = 80; cow.name = "Custom";
        a.drum.lanes.push_back (cow);
        Note n; n.pitch = 80; a.steps[3].notes.push_back (n);
        GenSettings g; g.seed = 1;
        generateDrums (a, g);
        CHECK (hitsOf (a, 80) == 1, "beat: a custom lane keeps its hand-written hit");

        // Polymetric lane: no hits past its own end.
        Act p = drumAct (16);
        p.drum.lanes[2].length = 6;   // hats loop over 6 steps
        generateDrums (p, g);
        CHECK (hitsOf (p, 42, 6, 16) == 0, "beat: a short lane gets no hits past its end");
    }

    // --- Thin / Fill --------------------------------------------------------
    {
        GenSettings g; g.seed = 8; g.drumStyle = 3; g.drumDensity = 0.8f; g.drumHats = 0.9f;
        Act a = drumAct (16);
        generateDrums (a, g);
        const int before = totalHits (a);
        Act thin = a; thinDrums (thin, 0.8f, 5);
        Act fill = a; fillDrums (fill, 0.8f, 5);
        CHECK (totalHits (thin) < before, "thin: removes hits");
        CHECK (hitsOf (thin, 36, 0, 1) == 1, "thin: the downbeat kick survives");
        CHECK (totalHits (fill) > before, "fill: adds hits");
    }

    // --- Syncopation measure ------------------------------------------------
    {
        std::array<bool, 16> four {}; for (int s : { 0, 4, 8, 12 }) four[(size_t) s] = true;
        std::array<bool, 16> off {};  for (int s : { 2, 6, 10, 14 }) off[(size_t) s] = true;
        CHECK (syncopationLHL (four) == 0, "sync: four on the floor is not syncopated");
        CHECK (syncopationLHL (off) > 0, "sync: offbeats are");
    }

    // --- Chord track (ChordTrack.h) -----------------------------------------
    // Track: C major for bar 1, A minor (as C/A... voiced A C E) for bar 2,
    // nothing written in bar 3 (holds Am), 1/16, 48 steps.
    {
        Act track = pitchedAct (48);
        track.mode = Mode::Poly;
        for (int p : { 60, 64, 67 }) { Note n; n.pitch = p; n.lengthSteps = 16; track.steps[0].notes.push_back (n); }
        for (int p : { 57, 60, 64 }) { Note n; n.pitch = p; n.lengthSteps = 16; track.steps[16].notes.push_back (n); }
        CHECK (chordTrackAt (track, 0.0).valid && chordTrackAt (track, 0.0).root == 0, "chord track: C at bar 1");
        CHECK (chordTrackAt (track, 4.5).root == 9, "chord track: Am at bar 2");
        CHECK (chordTrackAt (track, 9.0).root == 9, "chord track: a gap holds the last chord");
        CHECK (chordTrackAt (track, 12.0).root == 0, "chord track: loops on its own length (48 steps)");

        Act riff = pitchedAct (16);   // C major
        const auto am = chordTrackAt (track, 4.0);
        CHECK (followPitch (60, riff, am, kFollowTranspose) == 69
            && followPitch (64, riff, am, kFollowTranspose) == 72
            && followPitch (67, riff, am, kFollowTranspose) == 76,
               "chord track: transpose in key moves C E G to A C E");
        CHECK (followPitch (62, riff, am, kFollowSnap) == 60, "chord track: snap D to C (ties go down)");
        CHECK (followPitch (65, riff, am, kFollowSnap) == 64, "chord track: snap F to E");
        CHECK (followPitch (62, riff, am, kFollowOff) == 62, "chord track: off leaves the pitch");
        Act empty = pitchedAct (16);
        CHECK (! chordTrackAt (empty, 0.0).valid, "chord track: an empty track has no chord");
    }

    // --- Breakery (The Breakery's break generator) ---------------------------
    {
        auto brk = [] (int recipe, juce::uint32 seed)
        {
            GenSettings g;
            g.drumEngine = 1;
            applyBreakeryRecipeDefaults (g, recipe);
            g.seed = seed;
            return g;
        };

        // Deterministic: the same knobs and seed write the same notes.
        {
            Act a = drumAct (32), b = drumAct (32);
            generateBreakery (a, brk (0, 7));
            generateBreakery (b, brk (0, 7));
            bool same = true;
            for (int s = 0; s < 32; ++s)
            {
                const auto& x = a.steps[(size_t) s]; const auto& y = b.steps[(size_t) s];
                same = same && x.notes.size() == y.notes.size() && x.ratchetCount == y.ratchetCount;
                for (size_t i = 0; same && i < x.notes.size(); ++i)
                    same = x.notes[i].pitch == y.notes[i].pitch && x.notes[i].velocity == y.notes[i].velocity;
            }
            CHECK (same, "breakery: same seed and knobs write the same pattern");
            Act c = drumAct (32);
            generateBreakery (c, brk (0, 8));
            bool differs = false;
            for (int s = 0; s < 32 && ! differs; ++s) differs = a.steps[(size_t) s].notes.size() != c.steps[(size_t) s].notes.size();
            for (int s = 0; s < 32 && ! differs; ++s)
                for (size_t i = 0; i < a.steps[(size_t) s].notes.size() && ! differs; ++i)
                    differs = a.steps[(size_t) s].notes[i].pitch != c.steps[(size_t) s].notes[i].pitch;
            CHECK (differs, "breakery: another seed writes another pattern");
        }

        // Every recipe, many seeds: a downbeat kick, backbeats, timekeeping, and
        // only lanes the kit has, never past the Act.
        for (int r = 0; r < numBreakeryRecipes(); ++r)
        {
            int downbeat = 0, backbeat = 0, timed = 0, runs = 0;
            for (juce::uint32 seed = 1; seed <= 24; ++seed)
            {
                Act a = drumAct (64);
                generateBreakery (a, brk (r, seed));
                ++runs;
                if (hitsOf (a, 36, 0, 1) > 0) ++downbeat;
                const bool halfTime = juce::String (breakeryRecipeName (r)) == "Half-time";
                const int bbHits = halfTime ? hitsOf (a, 38, 7, 11) : hitsOf (a, 38, 3, 6) + hitsOf (a, 38, 11, 15);
                if (bbHits > 0) ++backbeat;
                if (hitsOf (a, 42) + hitsOf (a, 51) >= 8) ++timed;
                for (int s = 0; s < 64; ++s)
                    for (const auto& n : a.steps[(size_t) s].notes)
                        CHECK (drumLaneIndexForPitch (a, n.pitch) >= 0 && n.pitch != 48,
                               "breakery: writes only the kit's lanes (and never the FX lane), recipe " << r);
            }
            CHECK (downbeat == runs, "breakery: the downbeat kick is always there, recipe " << breakeryRecipeName (r));
            CHECK (backbeat == runs, "breakery: a backbeat in the first bar, recipe " << breakeryRecipeName (r));
            CHECK (timed >= runs * 3 / 4, "breakery: hats or ride keep time, recipe " << breakeryRecipeName (r));
        }

        // Phrase plans: A A2 A T, or A A2 B T in the chop recipes.
        {
            const auto funk = breakeryPlan (0, 4), jungle = breakeryPlan (2, 4);
            CHECK (funk.size() == 4 && funk[2] == 0 && funk[3] == 3, "breakery: funk plays A A2 A T");
            CHECK (jungle.size() == 4 && jungle[2] == 2, "breakery: jungle develops the third bar");
            CHECK (breakeryPlan (0, 1).size() == 1 && breakeryPlan (0, 2)[1] == 3, "breakery: 1 and 2 bar plans");
        }

        // The answer and turnaround differ from the groove (fills on).
        {
            int differ = 0;
            for (juce::uint32 seed = 1; seed <= 12; ++seed)
            {
                auto g = brk (0, seed);
                g.brkFills = 0.8f;
                const auto hits = breakeryPhrase (g, 2);
                std::set<std::pair<int,int>> b0, b1;
                for (const auto& h : hits) (h.bar == 0 ? b0 : b1).insert ({ (int) h.cat, h.step * 12 + h.sub });
                if (b0 != b1) ++differ;
            }
            CHECK (differ == 12, "breakery: the turnaround bar is not a copy of the groove");
        }

        // Layers: a drum switched off is left exactly as it was.
        {
            Act a = drumAct (32);
            for (int s : { 0, 3, 6, 9, 12 }) { Note n; n.pitch = 36; n.velocity = 0.5f; a.steps[(size_t) s].notes.push_back (n); }
            Note fx; fx.pitch = 48; a.steps[5].notes.push_back (fx);
            auto g = brk (5, 3);
            g.brkLayers = kBrkAll & ~kBrkKick;
            generateBreakery (a, g);
            int kicks = 0; bool untouched = true;
            for (int s = 0; s < 32; ++s)
                for (const auto& n : a.steps[(size_t) s].notes)
                    if (n.pitch == 36) { ++kicks; untouched = untouched && n.velocity == 0.5f && (s % 3 == 0) && s <= 12; }
            CHECK (kicks == 5 && untouched, "breakery: kick layer off keeps the hand-written kick exactly");
            CHECK (hitsOf (a, 48) == 1, "breakery: a lane it does not know is left alone");
            CHECK (hitsOf (a, 38) > 0, "breakery: the other layers are still written");

            Act b = drumAct (32);
            auto onlyHats = brk (0, 3);
            onlyHats.brkLayers = kBrkCymbals;
            generateBreakery (b, onlyHats);
            CHECK (hitsOf (b, 36) == 0 && hitsOf (b, 38) == 0 && hitsOf (b, 42) + hitsOf (b, 51) > 0,
                   "breakery: cymbals only writes only cymbals");
        }

        // Ratchets only where one drum plays alone (a ratchet retriggers the whole step).
        {
            int rolls = 0;
            for (juce::uint32 seed = 1; seed <= 40; ++seed)
            {
                Act a = drumAct (64);
                auto g = brk (10, seed);   // Breakcore: rolls and stutters
                generateBreakery (a, g);
                for (int s = 0; s < 64; ++s)
                {
                    const auto& st = a.steps[(size_t) s];
                    if (st.ratchetCount > 1)
                    {
                        ++rolls;
                        CHECK (st.notes.size() == 1, "breakery: a ratchet sits on a step with one drum only");
                        CHECK (st.ratchetCount >= 2 && st.ratchetCount <= 4, "breakery: ratchet 2..4");
                    }
                }
            }
            CHECK (rolls > 0, "breakery: breakcore produces some rolls");
        }

        // A short Act and a short lane are respected.
        {
            Act a = drumAct (12);
            a.drum.lanes[2].length = 6;   // hats loop over 6 steps
            generateBreakery (a, brk (0, 5));
            CHECK (hitsOf (a, 42, 6, 64) == 0, "breakery: nothing past a lane's own length");
            for (int s = 12; s < 64; ++s) CHECK (a.steps[(size_t) s].notes.empty(), "breakery: nothing past the Act");
        }

        // Recipe defaults land in the settings.
        {
            GenSettings g;
            applyBreakeryRecipeDefaults (g, 9);   // Electro: no ghosts
            CHECK (g.brkRecipe == 9 && g.brkGhosts == 0.0f, "breakery: recipe defaults (electro has no ghosts)");
        }
    }

    // --- Phrase: the third quarter is the motif again, the end comes home ---
    {
        bool returns = true, home = true, scaleOk = true;
        int worst = 0;
        for (juce::uint32 seed = 1; seed <= 40; ++seed)
        {
            GenSettings g; g.seed = seed; g.melPhrase = 1.0f; g.melSmooth = 0.0f;
            Act a = pitchedAct (16, Scale::NaturalMinor, 3);
            generateMelody (a, g, nullptr);
            for (int s = 0; s < 4; ++s)
                if (pitchAt (a, s) != pitchAt (a, 8 + s)) returns = false;
            int last = -1;
            for (int s = 0; s < 16; ++s)
                if (const int p = pitchAt (a, s); p >= 0) { last = p; if (! inScale (p, Scale::NaturalMinor, 3)) scaleOk = false; }
            if (last % 12 != 3) home = false;

            g.melSmooth = 1.0f; g.melRange = 3;
            Act b = pitchedAct (32);
            generateMelody (b, g, nullptr);
            int prev = -1;
            for (int s = 0; s < 32; ++s)
                if (const int p = pitchAt (b, s); p >= 0) { if (prev >= 0) worst = juce::jmax (worst, std::abs (p - prev)); prev = p; }
        }
        CHECK (returns, "phrase: the motif comes back in the third quarter");
        CHECK (home,    "phrase: the line ends on the key note");
        CHECK (scaleOk, "phrase: stays in scale");
        CHECK (worst <= 12, "phrase: smooth joins never leap past an octave (" + std::to_string (worst) + ")");
    }

    // --- Acid --------------------------------------------------------------
    {
        bool scaleOk = true, two = true, slidesTie = true;
        int accents = 0, slides = 0, notes = 0;
        for (juce::uint32 seed = 1; seed <= 40; ++seed)
        {
            GenSettings g; applyAcidDefaults (g);
            g.melRole = kRoleAcid; g.seed = seed;
            Act a = pitchedAct (16, Scale::NaturalMinor, 9), b = a;
            generateAct (a, g, nullptr);
            generateAct (b, g, nullptr);
            if (! sameNotes (a, b)) { CHECK (false, "acid: deterministic"); break; }
            for (int s = 0; s < 16; ++s)
            {
                const auto& ns = a.steps[(size_t) s].notes;
                if (ns.size() > 1) two = false;
                for (const auto& n : ns)
                {
                    ++notes;
                    if (! inScale (n.pitch, Scale::NaturalMinor, 9)) scaleOk = false;
                    if (n.velocity > 0.9f) ++accents;
                    if (n.slide)
                    {
                        ++slides;
                        if (a.steps[(size_t) ((s + juce::jmax (1, n.lengthSteps)) % 16)].notes.empty()) slidesTie = false;
                    }
                }
            }
        }
        CHECK (two, "acid: one note at a time");
        CHECK (scaleOk, "acid: in scale");
        CHECK (notes > 200 && accents > 40 && slides > 40, "acid: accents and slides turn up (" + std::to_string (notes)
               + " notes, " + std::to_string (accents) + " accents, " + std::to_string (slides) + " slides)");
        CHECK (slidesTie, "acid: every slide leads into another note");
        CHECK (kAcidAccentVelocity * 127 > 110 && kAcidPlainVelocity * 127 < 64, "acid: accents clear of any likely threshold");

        GenSettings z; applyAcidDefaults (z); z.melRole = kRoleAcid; z.acidSlide = 0; z.acidAccent = 0; z.seed = 4;
        Act a = pitchedAct (16);
        generateAct (a, z, nullptr);
        bool none = true;
        for (auto& st : a.steps) for (auto& n : st.notes) none = none && ! n.slide && n.velocity < 0.6f;
        CHECK (none, "acid: SLIDE 0 and ACCENT 0 mean none");
    }

    // --- Chords: every style, colour and count -----------------------------
    for (int style = 0; style < numChordStyles(); ++style)
        for (int colour = 0; colour < 4; ++colour)
            for (int count : { 2, 4, 8 })
            {
                bool ok = true, sized = true;
                for (juce::uint32 seed = 1; seed <= 10; ++seed)
                {
                    GenSettings g; g.melRole = kRoleChords; g.seed = seed; g.chordStyle = style;
                    g.chordColour = colour; g.chordCount = count;
                    Act a = pitchedAct (64, Scale::Major, 0); a.mode = Mode::Poly;
                    generateAct (a, g, nullptr);
                    if (a.steps[0].notes.size() < 3) sized = false;
                    for (auto& st : a.steps)
                        for (size_t i = 0; i < st.notes.size(); ++i)
                        {
                            if (st.notes[i].pitch < 24 || st.notes[i].pitch > 108) ok = false;
                            for (size_t j = 0; j < i; ++j) if (st.notes[i].pitch == st.notes[j].pitch) ok = false;
                        }
                }
                CHECK (ok && sized, "chords: style " + std::to_string (style) + " colour " + std::to_string (colour)
                                    + " count " + std::to_string (count));
            }

    // --- Dice locks --------------------------------------------------------
    {
        GenSettings g; g.seed = 5;
        Act base = pitchedAct (16);
        generateAct (base, g, nullptr);
        auto rhythm = [] (const Act& a) { std::vector<int> r; for (int s = 0; s < 16; ++s) if (pitchAt (a, s) >= 0) r.push_back (s); return r; };
        auto pitches = [] (const Act& a) { std::vector<int> r; for (int s = 0; s < 16; ++s) if (pitchAt (a, s) >= 0) r.push_back (pitchAt (a, s)); return r; };

        g.seed = 77;
        Act rh = base; g.lockRhythm = true;
        generateAct (rh, g, nullptr); applyGenLocks (rh, base.steps, g);
        CHECK (rhythm (rh) == rhythm (base) && pitches (rh) != pitches (base), "keep rhythm: same steps, new notes");

        Act pi = base; g.lockRhythm = false; g.lockPitch = true;
        generateAct (pi, g, nullptr); applyGenLocks (pi, base.steps, g);
        const auto a0 = pitches (base), a1 = pitches (pi);
        bool cyc = ! a1.empty();
        for (size_t i = 0; i < a1.size(); ++i) cyc = cyc && a1[i] == a0[i % a0.size()];
        CHECK (cyc && rhythm (pi) != rhythm (base), "keep pitches: same notes in order, new rhythm");

        Act some = base; g.lockPitch = false;
        generateAct (some, g, nullptr); applyGenLocks (some, base.steps, g, { 4, 7 });
        bool outside = true;
        for (int s = 0; s < 16; ++s) if ((s < 4 || s > 7) && pitchAt (some, s) != pitchAt (base, s)) outside = false;
        CHECK (outside, "selection: steps outside it are untouched");

        // A padlocked kick survives Dice in both drum engines.
        for (int engine : { 0, 1 })
        {
            Act d = drumAct (16);
            GenSettings dg; dg.seed = 3; dg.drumEngine = engine;
            generateAct (d, dg, nullptr);
            const Act was = d;
            d.drum.lanes[0].genLocked = true;
            dg.seed = 1234;
            generateAct (d, dg, nullptr); applyGenLocks (d, was.steps, dg);
            bool kick = true;
            for (int s = 0; s < 16; ++s) if (hitsOf (d, 36, s, s + 1) != hitsOf (was, 36, s, s + 1)) kick = false;
            CHECK (kick && ! sameNotes (d, was), "padlock: the kick stays, the rest changes (engine " + std::to_string (engine) + ")");
        }
    }

    // --- MUSE --------------------------------------------------------------
    {
        // The worked example in "Programming the Muse Computer": A=C1 B=B4 C=B2
        // D=B7, theme OFF B1 B3 B6. Notes 1-10: low D G D B A E, high F, low G,
        // high D E.
        const std::array<juce::int8, 8> book { { 3, 12, 10, 15, 0, 9, 11, 14 } };
        const std::vector<int> want { 1, 4, 1, 6, 5, 2, 11, 4, 9, 10 };
        CHECK (museNotes (book, 10) == want, "muse: the booklet's ten notes");
        CHECK (GenSettings{}.muse == book, "muse: that is what the sliders start on");
        const auto all = museNotes (book, 80);
        CHECK (museNotes (book, 30, 50) == std::vector<int> (all.begin() + 50, all.end()), "muse: skipping is the same as listening");
        auto half = book; half[0] = 2;
        const auto h = museNotes (half, 8);
        CHECK (h[1] == h[0] + 1 && h[3] == h[2] + 1, "muse: C1/2 moves twice a beat");
        CHECK (musePositionName (0) == "OFF" && musePositionName (9) == "B1" && musePositionName (39) == "B31", "muse: position names");

        GenSettings g; g.melRole = kRoleMuse; g.melOctave = 4;
        Act a = pitchedAct (16);
        generateAct (a, g, nullptr);
        CHECK (pitchAt (a, 0) == 50 && pitchAt (a, 1) == 55 && pitchAt (a, 6) == 65, "muse: through the scale, D is an octave");
        g.generation = 1;
        Act b = pitchedAct (16);
        generateAct (b, g, nullptr);
        CHECK (! sameNotes (a, b), "muse: NEXT plays on");

        // DICE never gives a machine that is stuck on one note.
        int stuck = 0;
        for (int seed = 1; seed <= 200; ++seed)
        {
            GenSettings d; d.seed = (juce::uint32) seed * 7919u; d.melRole = kRoleMuse;
            rollGenSettings (d, a);
            for (auto v : d.muse) CHECK (v >= 0 && v < kNumMusePositions, "muse: dice in range");
            const auto line = museNotes (d.muse, 64);
            if (std::set<int> (line.begin(), line.end()).size() < 3) ++stuck;
        }
        CHECK (stuck <= 4, "muse: dice makes lines, " + std::to_string (stuck) + " of 200 stuck");
    }

    // --- SHAPES ------------------------------------------------------------
    {
        CHECK ((shapeCorners ({ 4, 2, 0 }, 16) == std::vector<double> { 2, 6, 10, 14 }), "shapes: a square turned by two");
        CHECK (shapeCorners ({ 0, 0, 0 }, 16).empty() && shapeCorners ({ 12, 0, 0 }, 5).size() == 5, "shapes: off, and never more corners than steps");

        Act d = drumAct (16);
        for (int s = 0; s < 16; s += 2) { Note n; n.pitch = 38; d.steps[(size_t) s].notes = { n }; }
        GenSettings g; g.drumEngine = kEngineShapes;
        g.shapes = { { { 4, 0, 0 }, { 3, 1, 2 }, {}, {} } };
        generateAct (d, g, nullptr);
        CHECK (hitsOf (d, 36) == 4 && hitsOf (d, 42) == 3 && hitsOf (d, 38) == 8, "shapes: each plays its drum, the others stay");
        CHECK (std::abs (d.steps[1].timingNudge) < 1e-6f && hitsOf (d, 42, 1, 2) == 1, "shapes: the first corner is on its step");
        CHECK (hitsOf (d, 42, 6, 7) == 1 && hitsOf (d, 42, 12, 13) == 1 && d.steps[6].timingNudge == 0.0f, "shapes: a shared step keeps its timing");
        d.gen = g; g.shapes[0].turn = 1;
        generateAct (d, g, nullptr);
        CHECK (hitsOf (d, 36, 0, 1) == 0 && hitsOf (d, 36, 1, 2) == 1 && hitsOf (d, 36) == 4, "shapes: turning moves the hits");

        // Pitched: a triangle over 16 steps lands exactly, and the tune stays.
        Act m = pitchedAct (16);
        for (int i = 0; i < 3; ++i) { Note n; n.pitch = 60 + i; m.steps[(size_t) i].notes = { n }; }
        GenSettings pg; pg.melRole = kRoleShapes; pg.shapes = { { { 3, 0, 0 }, {}, {}, {} } };
        generateAct (m, pg, nullptr);
        CHECK (pitchAt (m, 0) == 60 && pitchAt (m, 5) == 61 && pitchAt (m, 11) == 62 && totalHits (m) == 3, "shapes: same pitches, new rhythm");
        CHECK (std::abs (5 + m.steps[5].timingNudge - 16.0 / 3) < 1e-4 && std::abs (11 + m.steps[11].timingNudge - 32.0 / 3) < 1e-4, "shapes: corners off the grid are nudged there");
    }

    // --- COUNTERS ----------------------------------------------------------
    {
        Act d = drumAct (16);
        GenSettings g; g.drumEngine = kEngineCounters; g.counters = {};
        g.counters[0] = { 4, 0, 0 };
        g.counters[2] = { 3, 0, 0 };
        generateAct (d, g, nullptr);
        auto steps = [&d] (int pitch) { std::vector<int> r; for (int s = 0; s < 16; ++s) if (hitsOf (d, pitch, s, s + 1)) r.push_back (s); return r; };
        CHECK ((steps (36) == std::vector<int> { 0, 4, 8, 12 }) && (steps (42) == std::vector<int> { 0, 3, 6, 9, 12, 15 }), "counters: plain counting");
        d.gen = g; g.generation = 1;
        generateAct (d, g, nullptr);
        CHECK ((steps (42) == std::vector<int> { 2, 5, 8, 11, 14 }) && steps (36).size() == 4, "counters: NEXT counts on");
        d.gen = g; g.generation = 0; g.counters[0].rule = (int) CounterRule::Restart; g.counters[0].target = 2;
        generateAct (d, g, nullptr);
        CHECK ((steps (42) == std::vector<int> { 0, 3, 7, 11, 15 }), "counters: the kick restarts the hat");
        d.gen = g; g.counters[2] = { 1, (int) CounterRule::Longer, 2 }; g.counters[0].rule = 0;
        generateAct (d, g, nullptr);
        CHECK ((steps (42) == std::vector<int> { 0, 2, 5, 9, 14 }), "counters: adding one to itself slows it down");
    }

    // --- MAP ---------------------------------------------------------------
    {
        CHECK (numDrumStyles() == 11, "map: a place for every style (stylePosition)");
        GenSettings g; g.drumEngine = kEngineMap; g.mapVary = 0.0f; g.mapFill = { { 0.35f, 0.3f, 0.6f, 0.0f, 0.0f } };
        std::tie (g.mapX, g.mapY) = stylePosition (0);
        Act house = drumAct (16);
        generateAct (house, g, nullptr);
        CHECK (hitsOf (house, 36) >= 4 && hitsOf (house, 36, 0, 1) && hitsOf (house, 36, 4, 5) && hitsOf (house, 36, 8, 9) && hitsOf (house, 36, 12, 13), "map: on House the kick is on every beat");
        std::tie (g.mapX, g.mapY) = stylePosition (8);
        Act jungle = drumAct (16);
        generateAct (jungle, g, nullptr);
        CHECK (! sameNotes (house, jungle) && ! hitsOf (jungle, 36, 4, 5) && hitsOf (jungle, 38, 4, 5), "map: on Jungle it is not");
        int before = 0; bool grows = true;
        for (float f : { 0.0f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f })
        {
            g.mapFill[kMapKick] = f;
            Act d = drumAct (16); generateAct (d, g, nullptr);
            const int n = hitsOf (d, 36); grows = grows && n >= before && (f > 0.0f || n == 0); before = n;
        }
        CHECK (grows && before >= 8, "map: more fill, more hits");
        g.mapVary = 1.0f; g.seed = 9;
        Act v = drumAct (64); generateAct (v, g, nullptr);
        bool bars = false;
        for (int s = 0; s < 16; ++s) if (v.steps[(size_t) s].notes.size() != v.steps[(size_t) (s + 16)].notes.size()) bars = true;
        CHECK (bars, "map: Vary makes the bars differ");
        Act bare; bare.mode = Mode::Drum; bare.drum.lanes.clear(); generateAct (bare, g, nullptr);
        CHECK (totalHits (bare) == 0, "map: a kit without lanes is left alone");
    }

    // --- DICE on every engine, every length ---------------------------------
    for (int engine : { (int) kEngineMap, (int) kEngineShapes, (int) kEngineCounters })
        for (int len : { 1, 7, 16, 33, 64 })
            for (int seed = 1; seed <= 20; ++seed)
            {
                Act d = drumAct (len); GenSettings g; g.drumEngine = engine; g.seed = (juce::uint32) seed * 104729u;
                rollGenSettings (g, d); generateAct (d, g, nullptr);
                CHECK (totalHits (d) > 0, "dice: engine " + std::to_string (engine) + " length " + std::to_string (len) + " writes something");
                for (int s = len; s < 64; ++s) CHECK (d.steps[(size_t) s].notes.empty(), "dice: nothing past the end");
                Act e = drumAct (len); generateAct (e, g, nullptr);
                CHECK (sameNotes (d, e), "dice: the same settings give the same pattern");
            }

    // --- CONTINUE ----------------------------------------------------------
    {
        GenSettings g; g.seed = 21;
        int fresh = 0, home = 0;
        for (int seed = 1; seed <= 40; ++seed)
        {
            Act a = pitchedAct (16, Scale::NaturalMinor, 9);
            generateAct (a, g, nullptr);
            a.ccLanes[0].cc = 74; a.ccLanes[0].values[3] = 50;
            const Act was = a;
            CHECK (continuePattern (a, 4, (juce::uint32) seed) && a.length == 64, "continue: four times as long");
            bool first = true, scale = true;
            for (int s = 0; s < 16; ++s) first = first && pitchAt (a, s) == pitchAt (was, s);
            for (int s = 0; s < 64; ++s) if (pitchAt (a, s) >= 0) scale = scale && inScale (pitchAt (a, s), a.scale, a.key);
            CHECK (first && scale && a.ccLanes[0].values[35] == 50, "continue: the start is untouched, all of it in key, CC lanes come along");
            for (int part = 1; part < 4; ++part)
                for (int s = 0; s < 16; ++s) if (pitchAt (a, part * 16 + s) != pitchAt (was, s)) { ++fresh; break; }
            int last = -1; for (int s = 0; s < 64; ++s) if (pitchAt (a, s) >= 0) last = pitchAt (a, s);
            if (((last - 9) % 12 + 12) % 12 == 0) ++home;
        }
        CHECK (fresh == 120 && home == 40, "continue: every part differs and it ends on the key note");
        Act d = drumAct (16); generateAct (d, g, nullptr); d.drum.lanes[2].length = 5;
        const Act dw = d;
        CHECK (continuePattern (d, 4, 3), "continue: drums");
        CHECK (hitsOf (d, 42, 16) == 0 && d.drum.lanes[2].length == 5, "continue: a lane with its own loop is left to it");
        CHECK (hitsOf (d, 38, 60) + hitsOf (d, 41, 60) + hitsOf (d, 45, 60) >= 2, "continue: a fill at the end");
        Act e = pitchedAct (32); CHECK (! canContinue (e, 2), "continue: not from nothing");
        generateAct (e, g, nullptr); CHECK (canContinue (e, 2) && ! canContinue (e, 4), "continue: 64 steps at most");
    }

    // --- TAP and PLAY ------------------------------------------------------
    {
        Act a = pitchedAct (16);
        for (int i = 0; i < 3; ++i) { Note n; n.pitch = 60 + 2 * i; n.lengthSteps = 4; a.steps[(size_t) (i * 5)].notes = { n }; }
        Act b = a;
        applyTappedRhythm (b, { { 2, 0.9f, 0 }, { 4, 0.5f, 1 }, { 5, 0.7f, 9 }, { 12, 0.7f, 0 } });
        CHECK (pitchAt (b, 2) == 60 && pitchAt (b, 4) == 62 && pitchAt (b, 5) == 64 && pitchAt (b, 12) == 60 && totalHits (b) == 4, "tap: the pitches go round over the new rhythm");
        CHECK (b.steps[2].notes[0].lengthSteps == 2 && b.steps[5].notes[0].lengthSteps == 7 && std::abs (b.steps[4].notes[0].velocity - 0.5f) < 1e-6f, "tap: notes end where the next begins, as hard as tapped");
        applyPlayedPitches (b, { { 72 }, { 74, 77 } });
        CHECK (pitchAt (b, 2) == 72 && pitchAt (b, 4) == 74 && b.steps[4].notes.size() == 1 && pitchAt (b, 5) == 64, "play: one pitch per note in Mono, the rest stays");
        a.mode = Mode::Poly; applyPlayedPitches (a, { { 72, 76, 79 } });
        CHECK (a.steps[0].notes.size() == 3 && a.steps[0].notes[2].lengthSteps == 4, "play: a chord in Poly");
        Act d = drumAct (16); GenSettings g; generateAct (d, g, nullptr); const int kicks = hitsOf (d, 36);
        applyTappedRhythm (d, { { 0, 1, 0 }, { 7, 1, 0 } }, 38);
        CHECK (hitsOf (d, 38) == 2 && hitsOf (d, 36) == kicks, "tap: one drum");
    }

    // --- PINS --------------------------------------------------------------
    {
        bool kept = true, near = true, single = true;
        for (int seed = 1; seed <= 100; ++seed)
        {
            Act a = pitchedAct (16);
            Note n; n.pitch = 76; n.pinned = true; n.lengthSteps = 2; a.steps[6].notes = { n }; a.steps[6].ratchetCount = 3;
            const auto was = a.steps;
            GenSettings g; g.seed = (juce::uint32) seed; g.melDensity = 0.9f; g.melOctave = 3;
            generateAct (a, g, nullptr); applyGenLocks (a, was, g);
            kept = kept && pitchAt (a, 6) == 76 && a.steps[6].notes[0].pinned && a.steps[6].ratchetCount == 3;
            single = single && a.steps[6].notes.size() == 1 && a.steps[7].notes.empty();
            for (int s = 0; s < 6; ++s) for (auto& x : a.steps[(size_t) s].notes) single = single && s + x.lengthSteps <= 6;
            for (int s = 8; s < 16; ++s) if (pitchAt (a, s) >= 0) { near = near && std::abs (pitchAt (a, s) - 76) <= 4; break; }
            for (int s = 5; s >= 0; --s) if (pitchAt (a, s) >= 0) { near = near && std::abs (pitchAt (a, s) - 76) <= 4; break; }
        }
        CHECK (kept, "pins: the note and its repeats stay");
        CHECK (single, "pins: nothing under it or over it");
        CHECK (near, "pins: the notes beside it join up");

        Act d = drumAct (16); GenSettings g; generateAct (d, g, nullptr);
        Note c; c.pitch = 49; c.pinned = true; d.steps[3].notes.push_back (c);
        for (auto& x : d.steps[0].notes) if (x.pitch == 36) x.pinned = true;
        const auto was = d.steps;
        g.seed = 5; g.drumStyle = 9; generateAct (d, g, nullptr); applyGenLocks (d, was, g);
        CHECK (hitsOf (d, 49, 3, 4) == 1 && hitsOf (d, 36, 0, 1) == 1, "pins: drums, once each");
        Act r = pitchedAct (4); Note p; p.pitch = 60; p.pinned = true; r.steps[1].notes = { p }; p.pitch = 62; p.pinned = false; r.steps[2].notes = { p };
        const auto rw = r.steps; std::rotate (r.steps.begin(), r.steps.begin() + 3, r.steps.begin() + 4);
        applyGenLocks (r, rw, g, {}, false);
        CHECK (pitchAt (r, 1) == 60 && pitchAt (r, 2) == -1 && pitchAt (r, 3) == 62, "pins: a tool that moves steps leaves it where it was");
    }

    if (failures == 0) { std::cout << "all generator tests passed\n"; return 0; }
    std::cout << failures << " failure(s)\n";
    return 1;
}
