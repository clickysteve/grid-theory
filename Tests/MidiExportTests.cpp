// MidiExportTests.cpp
// Offline .mid rendering checks: tick math, gate lengths, ratchets, swing,
// per-step nudge, drum lane filtering, p-locks, transport modes, and the
// Block / Song flattening rules (stamp, carry, blank, explicit bars).
// Build with:  cmake --build build --target MidiExportTests

#include "MidiExport.h"
#include <iostream>
#include <memory>

using namespace gridtheory;
using namespace gridtheory::midiexport;

static int failures = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { std::cout << "FAIL: " << msg << "\n"; ++failures; } \
} while (0)

namespace
{
    struct Ev { double tick; bool on; int pitch; int vel; int channel; };

    // Flatten the note track of an exported file into a sorted event list.
    std::vector<Ev> events (const juce::MidiFile& mf)
    {
        std::vector<Ev> evs;
        for (int t = 0; t < mf.getNumTracks(); ++t)
        {
            const auto* seq = mf.getTrack (t);
            for (int i = 0; i < seq->getNumEvents(); ++i)
            {
                const auto& m = seq->getEventPointer (i)->message;
                if (m.isNoteOn())
                    evs.push_back ({ m.getTimeStamp(), true,  m.getNoteNumber(),
                                     (int) m.getVelocity(), m.getChannel() });
                else if (m.isNoteOff())
                    evs.push_back ({ m.getTimeStamp(), false, m.getNoteNumber(),
                                     0, m.getChannel() });
            }
        }
        std::sort (evs.begin(), evs.end(),
                   [] (const Ev& a, const Ev& b) { return a.tick < b.tick; });
        return evs;
    }

    std::vector<Ev> ons (const std::vector<Ev>& evs)
    {
        std::vector<Ev> r;
        for (const auto& e : evs) if (e.on) r.push_back (e);
        return r;
    }

    Note note (int pitch, float vel = 0.8f, float gate = 0.5f, int len = 1)
    {
        Note n;
        n.pitch = pitch; n.velocity = vel; n.gate = gate; n.lengthSteps = len;
        return n;
    }

    bool near (double a, double b, double eps = 0.5) { return std::abs (a - b) < eps; }
}

int main()
{
    constexpr double T = (double) kTicksPerQuarter;   // ticks per quarter
    constexpr double S16 = T / 4.0;                   // ticks per 1/16 step

    // --- 1. Basic Poly act: positions, velocity, gate length ------------------
    {
        auto pStore = std::make_unique<Project>();   // heap: Debug main() frames
        Project& p = *pStore;
        auto& act = p.acts[0];
        act.mode = Mode::Poly;
        act.length = 16;
        act.seqRateDivision = 16;
        act.steps[0].notes.push_back (note (60, 1.0f, 0.5f));
        act.steps[4].notes.push_back (note (64, 0.5f, 1.0f));

        auto evs = events (exportAct (p, 0, 120.0));
        auto on  = ons (evs);
        CHECK (on.size() == 2, "poly: two note-ons");
        CHECK (near (on[0].tick, 0.0),      "poly: step 0 at tick 0");
        CHECK (near (on[1].tick, 4 * S16),  "poly: step 4 at one quarter");
        CHECK (on[0].pitch == 60 && on[1].pitch == 64, "poly: pitches literal");
        CHECK (on[0].vel == 127,            "poly: velocity 1.0 -> 127");

        // gate 0.5 on a single step = half a 1/16 = 120 ticks
        double offTick = -1;
        for (const auto& e : evs) if (! e.on && e.pitch == 60) offTick = e.tick;
        CHECK (near (offTick, 0.5 * S16), "poly: gate 0.5 note-off at half step");
    }

    // --- 2. lengthSteps spans multiply the duration ---------------------------
    {
        auto pStore = std::make_unique<Project>();   // heap: Debug main() frames
        Project& p = *pStore;
        auto& act = p.acts[0];
        act.mode = Mode::Poly;
        act.steps[0].notes.push_back (note (60, 0.8f, 1.0f, 4));   // 4 steps, full gate

        auto evs = events (exportAct (p, 0, 120.0));
        double offTick = -1;
        for (const auto& e : evs) if (! e.on && e.pitch == 60) offTick = e.tick;
        CHECK (near (offTick, 4 * S16), "length: 4-step note lasts 4 steps");
    }

    // --- 3. Ratchets subdivide the step ---------------------------------------
    {
        auto pStore = std::make_unique<Project>();   // heap: Debug main() frames
        Project& p = *pStore;
        auto& act = p.acts[0];
        act.mode = Mode::Poly;
        act.steps[0].notes.push_back (note (60));
        act.steps[0].ratchetCount = 4;

        auto on = ons (events (exportAct (p, 0, 120.0)));
        CHECK (on.size() == 4, "ratchet: 4 fires");
        CHECK (near (on[1].tick - on[0].tick, S16 / 4.0), "ratchet: evenly spaced");
    }

    // --- 4. Swing shifts odd raw steps later ----------------------------------
    {
        auto pStore = std::make_unique<Project>();   // heap: Debug main() frames
        Project& p = *pStore;
        auto& act = p.acts[0];
        act.mode = Mode::Poly;
        act.microTiming = 1.0f;                       // full swing = half step late
        act.steps[0].notes.push_back (note (60));
        act.steps[1].notes.push_back (note (62));

        auto on = ons (events (exportAct (p, 0, 120.0)));
        CHECK (on.size() == 2, "swing: both fire");
        CHECK (near (on[0].tick, 0.0),          "swing: even step unmoved");
        CHECK (near (on[1].tick, 1.5 * S16),    "swing: odd step half a step late");
    }

    // --- 5. Per-step timing nudge ---------------------------------------------
    {
        auto pStore = std::make_unique<Project>();   // heap: Debug main() frames
        Project& p = *pStore;
        auto& act = p.acts[0];
        act.mode = Mode::Poly;
        act.steps[2].notes.push_back (note (60));
        act.steps[2].timingNudge = 0.25f;

        auto on = ons (events (exportAct (p, 0, 120.0)));
        CHECK (on.size() == 1 && near (on[0].tick, 2.25 * S16),
               "nudge: fires a quarter-step late");
    }

    // --- 6. Drum lanes: mute / solo / velocity scale / channel override -------
    {
        auto pStore = std::make_unique<Project>();   // heap: Debug main() frames
        Project& p = *pStore;
        auto& act = p.acts[0];
        act.mode = Mode::Drum;
        act.midiChannel = 1;
        DrumLane kick;  kick.midiNote = 36; kick.velocityScale = 1.0f;
        DrumLane snare; snare.midiNote = 38; snare.muted = true;
        DrumLane hat;   hat.midiNote = 42; hat.velocityScale = 0.5f; hat.channelOverride = 10;
        act.drum.lanes = { kick, snare, hat };
        act.steps[0].notes.push_back (note (36, 1.0f));
        act.steps[0].notes.push_back (note (38, 1.0f));   // muted lane
        act.steps[0].notes.push_back (note (42, 1.0f));

        auto on = ons (events (exportAct (p, 0, 120.0)));
        CHECK (on.size() == 2, "drum: muted lane dropped");
        bool sawHat = false;
        for (const auto& e : on)
            if (e.pitch == 42) { sawHat = true;
                CHECK (e.channel == 10, "drum: lane channel override");
                CHECK (e.vel <= 64 + 2,  "drum: lane velocity scale applied"); }
        CHECK (sawHat, "drum: hat lane exported");
    }

    // --- 7. Step p-locks: velocity + transpose --------------------------------
    {
        auto pStore = std::make_unique<Project>();   // heap: Debug main() frames
        Project& p = *pStore;
        auto& act = p.acts[0];
        act.mode = Mode::Poly;
        act.steps[0].notes.push_back (note (60, 0.2f));
        act.steps[0].pLocks.push_back ({ "velocity", 1.0f });
        act.steps[0].pLocks.push_back ({ "transpose", 7.0f });

        auto on = ons (events (exportAct (p, 0, 120.0)));
        CHECK (on.size() == 1, "plock: fires");
        CHECK (on[0].pitch == 67, "plock: transpose +7");
        CHECK (on[0].vel == 127,  "plock: velocity override");
    }

    // --- 8. Reverse act transport exports reversed ----------------------------
    {
        auto pStore = std::make_unique<Project>();   // heap: Debug main() frames
        Project& p = *pStore;
        auto& act = p.acts[0];
        act.mode = Mode::Poly;
        act.length = 4;
        act.transportMode = TransportMode::Reverse;
        act.steps[0].notes.push_back (note (60));   // plays LAST under reverse
        act.steps[3].notes.push_back (note (67));   // plays FIRST

        auto on = ons (events (exportAct (p, 0, 120.0)));
        CHECK (on.size() == 2, "reverse: both fire");
        CHECK (on[0].pitch == 67 && near (on[0].tick, 0.0), "reverse: step 3 first");
        CHECK (on[1].pitch == 60 && near (on[1].tick, 3 * S16), "reverse: step 0 last");
    }

    // --- 9. Block flatten: stamp, carry, blank --------------------------------
    {
        auto pStore = std::make_unique<Project>();   // heap: Debug main() frames
        Project& p = *pStore;
        auto& a0 = p.acts[0];
        a0.mode = Mode::Poly; a0.length = 4; a0.seqRateDivision = 4;  // 4 quarter steps
        a0.steps[0].notes.push_back (note (60));
        auto& a1 = p.acts[1];
        a1.mode = Mode::Poly; a1.length = 4; a1.seqRateDivision = 4;
        a1.steps[0].notes.push_back (note (72));

        auto& blk = p.blocks[0];
        blk.seqRateDivision = 1;    // cell = 1 bar
        blk.length = 4;
        blk.cells[0].actIndex = 0;                  // bar 1: act 0
        blk.cells[1].actIndex = kBlockCellEmpty;    // bar 2: carry act 0
        blk.cells[2].actIndex = kBlockCellBlank;    // bar 3: silence
        blk.cells[3].actIndex = 1;                  // bar 4: act 1

        auto on = ons (events (exportBlock (p, 0, 120.0)));
        // bar1: act0 (retrigger, step0 fires 60 at 0); bar2 carry: act len 4 =
        // exactly one bar, counter continues -> step 0 again at bar 2; bar3
        // silent; bar4: act1 note at bar 4 start.
        CHECK (on.size() == 3, "block: 3 notes across 4 bars");
        CHECK (on[0].pitch == 60 && near (on[0].tick, 0.0),      "block: bar1 stamp");
        CHECK (on[1].pitch == 60 && near (on[1].tick, 4.0 * T),  "block: bar2 carry");
        CHECK (on[2].pitch == 72 && near (on[2].tick, 12.0 * T), "block: bar4 new act after blank");
    }

    // --- 10. Song flatten: explicit bars + block switch retrigger -------------
    {
        auto pStore = std::make_unique<Project>();   // heap: Debug main() frames
        Project& p = *pStore;
        auto& a0 = p.acts[0];
        a0.mode = Mode::Poly; a0.length = 16; a0.seqRateDivision = 16;
        a0.steps[0].notes.push_back (note (60));
        auto& a1 = p.acts[1];
        a1.mode = Mode::Poly; a1.length = 16; a1.seqRateDivision = 16;
        a1.steps[0].notes.push_back (note (72));

        auto& b0 = p.blocks[0];
        b0.seqRateDivision = 1; b0.length = 4; b0.cells[0].actIndex = 0;
        auto& b1 = p.blocks[1];
        b1.seqRateDivision = 1; b1.length = 4; b1.cells[0].actIndex = 1;

        p.song.cells[0].blockIndex   = 0;
        p.song.cells[0].explicitBars = 2;    // 2 bars only (block cycle would be 4)
        p.song.cells[1].blockIndex   = 1;
        p.song.cells[1].explicitBars = 1;
        p.song.loopStart = 0;
        p.song.loopEnd   = 1;

        auto on = ons (events (exportSong (p, 120.0)));
        // Block cells stamp act each bar (retrigger) -> act restarts each bar.
        // Bars 1,2 = act 0 note at bar starts; bar 3 = block 1 -> act 1.
        CHECK (on.size() == 3, "song: 3 notes over 3 bars");
        CHECK (on[0].pitch == 60 && near (on[0].tick, 0.0),     "song: bar1");
        CHECK (on[1].pitch == 60 && near (on[1].tick, 4.0 * T), "song: bar2 (explicit bars)");
        CHECK (on[2].pitch == 72 && near (on[2].tick, 8.0 * T), "song: block switch at bar3");
    }

    // --- 11. Determinism: same project twice -> identical bytes ---------------
    {
        auto pStore = std::make_unique<Project>();   // heap: Debug main() frames
        Project& p = *pStore;
        auto& act = p.acts[0];
        act.mode = Mode::Poly;
        act.velocityJitter = 1.0f;    // exercises the seeded RNG
        for (int i = 0; i < 16; i += 2)
            act.steps[i].notes.push_back (note (60 + i));

        juce::MemoryOutputStream m1, m2;
        exportAct (p, 0, 120.0).writeTo (m1, 1);
        exportAct (p, 0, 120.0).writeTo (m2, 1);
        CHECK (m1.getDataSize() == m2.getDataSize()
               && memcmp (m1.getData(), m2.getData(), m1.getDataSize()) == 0,
               "determinism: identical output for identical input");
    }

    // --- 12. Polymeter: an Act drag exports the whole lane cycle --------------
    // 16-step Act, kick lane following it, hat lane looping over 12. The two
    // only line up again after LCM(16, 12) = 48 steps, so the file holds
    // three Act passes: 3 kicks and 4 hats, with hats 12 steps apart.
    {
        auto pStore = std::make_unique<Project>();   // heap: Debug main() frames
        Project& p = *pStore;
        auto& act = p.acts[0];
        act.mode = Mode::Drum;
        act.length = 16;
        act.seqRateDivision = 16;
        act.drum.lanes.clear();
        DrumLane kick; kick.midiNote = 36;
        DrumLane hat;  hat.midiNote  = 42; hat.length = 12;
        act.drum.lanes.push_back (kick);
        act.drum.lanes.push_back (hat);
        act.steps[0].notes.push_back (note (36));
        act.steps[0].notes.push_back (note (42));

        CHECK (polymeterCycleSteps (act) == 48, "polymeter: cycle is LCM(16,12) = 48");
        auto on = ons (events (exportAct (p, 0, 120.0)));
        int kicks = 0, hats = 0;
        std::vector<double> hatTicks;
        for (const auto& e : on)
        {
            if (e.pitch == 36) ++kicks;
            if (e.pitch == 42) { ++hats; hatTicks.push_back (e.tick); }
        }
        CHECK (kicks == 3, "polymeter: 3 kicks over the cycle (got " + juce::String (kicks) + ")");
        CHECK (hats == 4,  "polymeter: 4 hats over the cycle (got " + juce::String (hats) + ")");
        const double stepTicks = kTicksPerQuarter / 4.0;
        CHECK (hatTicks.size() == 4 && near (hatTicks[1], 12 * stepTicks)
               && near (hatTicks[3], 36 * stepTicks),
               "polymeter: hats land every 12 steps");

        // Coprime lengths blow up fast; the export is capped to whole passes.
        act.drum.lanes[1].length = 15;
        DrumLane perc; perc.midiNote = 39; perc.length = 13;
        act.drum.lanes.push_back (perc);
        CHECK (polymeterCycleSteps (act) == kMaxExportSteps,
               "polymeter: 16x15x13 cycle capped to whole Act passes");
    }

    // --- 13. Per-lane rate: export walks each lane on its own clock ---------
    // 16-step Act. Hat at x1/2 with gate 0.5: its lane step is two 1/16s, so
    // the note is one 1/16 long and its 16 lane steps take two Act passes.
    // Cycle = LCM(16, 16 * 2) = 32 Act steps: 2 kicks, 1 hat.
    {
        auto pStore = std::make_unique<Project>();   // heap: Debug main() frames
        Project& p = *pStore;
        auto& act = p.acts[0];
        act.mode = Mode::Drum;
        act.length = 16;
        act.seqRateDivision = 16;
        act.drum.lanes.clear();
        DrumLane kick; kick.midiNote = 36;
        DrumLane hat;  hat.midiNote  = 42; hat.rateNum = 1; hat.rateDen = 2;
        act.drum.lanes.push_back (kick);
        act.drum.lanes.push_back (hat);
        act.steps[0].notes.push_back (note (36));
        act.steps[0].notes.push_back (note (42));
        act.steps[4].notes.push_back (note (42));

        CHECK (polymeterCycleSteps (act) == 32, "rate x1/2: cycle 32 (got "
               + juce::String (polymeterCycleSteps (act)) + ")");
        auto evs = events (exportAct (p, 0, 120.0));
        auto on  = ons (evs);
        int kicks = 0;
        std::vector<double> hatOn, hatOff;
        for (const auto& e : evs)
        {
            if (e.on && e.pitch == 36) ++kicks;
            if (e.pitch == 42) (e.on ? hatOn : hatOff).push_back (e.tick);
        }
        CHECK (kicks == 2, "rate x1/2: 2 kicks (got " + juce::String (kicks) + ")");
        CHECK (hatOn.size() == 2 && near (hatOn[0], 0.0) && near (hatOn[1], 8 * S16),
               "rate x1/2: hat lane step 4 lands on Act step 8");
        CHECK (! hatOff.empty() && near (hatOff[0], S16),
               "rate x1/2: gate 0.5 of a double-length step = one 1/16");

        // x3/4 with length 5: period 5 * 4/3 = 20/3 Act steps; LCM with 16 = 80.
        act.drum.lanes[1].rateNum = 3;
        act.drum.lanes[1].rateDen = 4;
        act.drum.lanes[1].length  = 5;
        CHECK (polymeterCycleSteps (act) == 80, "rate x3/4 len 5: cycle 80 (got "
               + juce::String (polymeterCycleSteps (act)) + ")");
        int hats = 0;
        for (const auto& e : ons (events (exportAct (p, 0, 120.0))))
            if (e.pitch == 42) ++hats;
        // 80 Act steps = 60 lane steps = 12 loops of 5; hits on lane steps 0 and 4.
        CHECK (hats == 24, "rate x3/4 len 5: 24 hats (got " + juce::String (hats) + ")");
    }

    // --- 14. CC lanes are exported, change-only, at their steps ------------
    {
        auto pStore = std::make_unique<Project>();   // heap: Debug main() frames
        Project& p = *pStore;
        auto& act = p.acts[0];
        act.mode = Mode::Poly;
        act.length = 16;
        act.seqRateDivision = 16;
        act.midiChannel = 2;
        { Note n; n.pitch = 60; act.steps[0].notes.push_back (n); }
        act.ccLanes[0].cc = 74;
        act.ccLanes[0].values[0] = 20;
        act.ccLanes[0].values[4] = 20;    // unchanged: not repeated
        act.ccLanes[0].values[8] = 100;
        const auto mf = exportAct (p, 0, 120.0);
        std::vector<std::pair<double, int>> ccs;
        for (int t = 0; t < mf.getNumTracks(); ++t)
            for (const auto* e : *mf.getTrack (t))
                if (e->message.isController() && e->message.getControllerNumber() == 74
                    && e->message.getChannel() == 2)
                    ccs.push_back ({ e->message.getTimeStamp(), e->message.getControllerValue() });
        CHECK (ccs.size() == 2, "cc export: two changes (got " + juce::String ((int) ccs.size()) + ")");
        if (ccs.size() == 2)
        {
            CHECK (ccs[0].second == 20 && ccs[0].first == 0.0, "cc export: 20 at the start");
            CHECK (ccs[1].second == 100 && std::abs (ccs[1].first - 2.0 * kTicksPerQuarter) < 1.0,
                   "cc export: 100 at step 8 (beat 3)");
        }
    }

    // --- 15. Chord track: a following Act exports the whole progression ----
    {
        auto pStore = std::make_unique<Project>();   // heap: Debug main() frames
        Project& p = *pStore;
        auto& t = p.acts[0];
        t.mode = Mode::Poly; t.length = 32; t.seqRateDivision = 16;
        for (int q : { 60, 64, 67 }) { Note n; n.pitch = q; n.lengthSteps = 16; t.steps[0].notes.push_back (n); }
        for (int q : { 53, 57, 60 }) { Note n; n.pitch = q; n.lengthSteps = 16; t.steps[16].notes.push_back (n); }
        auto& b = p.acts[1];
        b.mode = Mode::Mono; b.length = 16; b.seqRateDivision = 16;
        b.chordFollow = 1;   // transpose in key
        { Note n; n.pitch = 60; b.steps[0].notes.push_back (n); }
        p.chordTrackAct = 0;
        const auto o = ons (events (exportAct (p, 1, 120.0)));
        CHECK (o.size() == 2 && o[0].pitch == 60 && o[1].pitch == 65,
               "chord track export: two passes, C4 then F4 (got " + juce::String ((int) o.size()) + " notes)");
    }

    if (failures == 0) { std::cout << "all midi export tests passed\n"; return 0; }
    std::cout << failures << " failure(s)\n";
    return 1;
}
