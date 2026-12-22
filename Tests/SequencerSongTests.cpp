// SequencerSongTests.cpp
// Drives the full Sequencer with a fake AudioPlayHead and checks Song-layer
// semantics: cell durations in Block cycles (robust across Block transport
// modes), explicit bar counts, the Song's own transport mode + loop region,
// Song-cell trig conditions with the Block counter rule, and carry-forward.
// Build with:  cmake --build build --target SequencerSongTests

#include <juce_audio_processors/juce_audio_processors.h>
#include "Sequencer.h"
#include "PatternHelpers.h"
#include "ChordTrack.h"
#include "ActVoices.h"
#include "MidiExport.h"
#include "Generators.h"
#include "GridSplit.h"
#include <iostream>
#include <map>
#include <memory>

using namespace gridtheory;

static int failures = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { std::cout << "FAIL: " << msg << "\n"; ++failures; } \
} while (0)

namespace
{
    struct FakePlayHead : public juce::AudioPlayHead
    {
        double ppq = 0.0, bpm = 120.0;
        bool   playing = true;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setIsPlaying (playing);
            p.setPpqPosition (ppq);
            p.setBpm (bpm);
            return p;
        }
    };

    struct Harness
    {
        // Heap, not members by value: a Project is ~538 KB, and a Debug
        // build gives every local in main() its own stack slot, so two dozen
        // Harnesses by value overflowed the 8 MB main-thread stack.
        std::unique_ptr<Project>   projectStore = std::make_unique<Project>();
        Project&                   project      = *projectStore;
        std::unique_ptr<Sequencer> seqStore     = std::make_unique<Sequencer> (project);
        Sequencer&                 seq          = *seqStore;
        FakePlayHead ph;
        double sampleRate = 44100.0;
        int    blockSize  = 512;
        juce::MidiBuffer out, in;

        Harness()
        {
            project.blockSequencerEnabled = true;
            project.songModeEnabled       = true;
            seq.setSongModeEnabled (true);
        }

        void start() { seq.prepareToPlay (sampleRate); }

        // Mirrors GridTheoryProcessor::processBlock: the processor re-asserts
        // song mode AND the user-selected block index on EVERY audio block.
        // (Regression: setCurrentBlockIndex used to clobber the song-driven
        // activeBlockIndex each block, silently disabling Block switching.)
        int userBlockIndex = 0;

        void runToPpq (double target)
        {
            const double spq = sampleRate * 60.0 / ph.bpm;
            while (ph.ppq < target)
            {
                out.clear();
                seq.setSongModeEnabled (project.songModeEnabled);
                seq.setCurrentBlockIndex (userBlockIndex);
                seq.processBlock (out, blockSize, &ph, 0.0, false, in, nullptr);
                ph.ppq += (double) blockSize / spq;
            }
        }

        // Like runToPpq but counts the note-ons emitted along the way.
        int countNoteOnsTo (double target)
        {
            const double spq = sampleRate * 60.0 / ph.bpm;
            int count = 0;
            while (ph.ppq < target)
            {
                out.clear();
                seq.setSongModeEnabled (project.songModeEnabled);
                seq.setCurrentBlockIndex (userBlockIndex);
                seq.processBlock (out, blockSize, &ph, 0.0, false, in, nullptr);
                for (const auto meta : out)
                    if (meta.getMessage().isNoteOn()) ++count;
                ph.ppq += (double) blockSize / spq;
            }
            return count;
        }

        // Note-ons per MIDI pitch up to `target` (polymeter tests).
        std::map<int, int> noteOnsByPitchTo (double target)
        {
            const double spq = sampleRate * 60.0 / ph.bpm;
            std::map<int, int> counts;
            while (ph.ppq < target)
            {
                out.clear();
                seq.setSongModeEnabled (project.songModeEnabled);
                seq.setCurrentBlockIndex (userBlockIndex);
                seq.processBlock (out, blockSize, &ph, 0.0, false, in, nullptr);
                for (const auto meta : out)
                    if (meta.getMessage().isNoteOn())
                        ++counts[meta.getMessage().getNoteNumber()];
                ph.ppq += (double) blockSize / spq;
            }
            return counts;
        }
    };

    // A single looping 16-step 1/16 Drum Act with a kick lane (36) and a hat
    // lane (42), each with one hit on step 0. hatLength 0 = follow the Act.
    void setupPolymeterAct (Harness& h, int hatLength)
    {
        h.project.songModeEnabled = false;
        h.seq.setSongModeEnabled (false);
        h.project.blockSequencerEnabled = false;
        auto& a = h.project.acts[0];
        a.mode = Mode::Drum;
        a.length = 16;
        a.seqRateDivision = 16;
        a.drum.lanes.clear();
        DrumLane kick; kick.midiNote = 36; kick.name = "Kick";
        DrumLane hat;  hat.midiNote  = 42; hat.name  = "Hat"; hat.length = hatLength;
        a.drum.lanes.push_back (kick);
        a.drum.lanes.push_back (hat);
        for (int p : { 36, 42 })
        {
            Note n; n.pitch = p;
            a.steps[0].notes.push_back (n);
        }
    }

    // A host that cycles [loopStart, loopEnd) like Logic's yellow bar.
    // splitAtLoopEnd = the host cuts its buffer exactly at the cycle end;
    // otherwise a buffer straddles it and the NEXT buffer reports the
    // wrapped position (what Logic actually does).
    struct LoopPlayHead : public juce::AudioPlayHead
    {
        double ppq = 0.0, loopStart = 0.0, loopEnd = 4.0;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setIsPlaying (true);
            p.setPpqPosition (ppq);
            p.setBpm (120.0);
            p.setIsLooping (true);
            p.setLoopPoints (LoopPoints { loopStart, loopEnd });
            return p;
        }
    };

    struct TimedNote { juce::int64 on, off; };

    // Runs the sequencer under a cycling host for `totalSamples` and returns,
    // per pitch, every note with its absolute on/off sample (off = -1 while
    // still sounding at the end).
    std::map<int, std::vector<TimedNote>> runCycling (Project& project, double loopStart,
                                                      double loopEnd, bool splitAtLoopEnd,
                                                      juce::int64 totalSamples)
    {
        auto seqStore = std::make_unique<Sequencer> (project);   // heap: see Harness
        Sequencer& seq = *seqStore;
        seq.prepareToPlay (44100.0);
        LoopPlayHead ph;
        ph.ppq = loopStart; ph.loopStart = loopStart; ph.loopEnd = loopEnd;
        const double spq = 44100.0 * 60.0 / 120.0;
        std::map<int, std::vector<TimedNote>> notes;
        juce::MidiBuffer out, in;
        juce::int64 t = 0;
        while (t < totalSamples)
        {
            int n = 512;
            if (splitAtLoopEnd && ph.ppq + n / spq > loopEnd)
                n = juce::jmax (1, (int) std::llround ((loopEnd - ph.ppq) * spq));
            out.clear();
            seq.processBlock (out, n, &ph, 0.0, false, in, nullptr);
            for (const auto meta : out)
            {
                const auto& m = meta.getMessage();
                const juce::int64 at = t + meta.samplePosition;
                if (m.isNoteOn())
                    notes[m.getNoteNumber()].push_back ({ at, -1 });
                else if (m.isNoteOff())
                    for (auto& tn : notes[m.getNoteNumber()])
                        if (tn.off < 0) { tn.off = at; break; }
            }
            t += n;
            ph.ppq += n / spq;
            if (ph.ppq >= loopEnd - 1.0e-9)
                ph.ppq = loopStart + (ph.ppq - loopEnd);
        }
        return notes;
    }

    // Absolute times in quarter notes.
    struct PlayedNote { double on, off; int pitch, vel, ch; };

    // Live playback of Act 0 on its own, `quarters` long.
    std::vector<PlayedNote> playLive (Project& project, double quarters, int blockSize)
    {
        project.songModeEnabled = false;
        project.blockSequencerEnabled = false;
        auto seqStore = std::make_unique<Sequencer> (project);
        auto& seq = *seqStore;
        seq.prepareToPlay (44100.0);
        FakePlayHead ph;
        const double spq = 22050.0;
        std::vector<PlayedNote> notes;
        juce::MidiBuffer out, in;
        for (juce::int64 t = 0; (double) t / spq < quarters; t += blockSize)
        {
            ph.ppq = (double) t / spq;
            out.clear();
            seq.processBlock (out, blockSize, &ph, 0.0, false, in, nullptr);
            for (const auto meta : out)
            {
                const auto& m = meta.getMessage();
                const double at = (double) (t + meta.samplePosition) / spq;
                if (m.isNoteOn()) notes.push_back ({ at, -1.0, m.getNoteNumber(), m.getVelocity(), m.getChannel() });
                else if (m.isNoteOff())
                    for (auto& n : notes)
                        if (n.off < 0 && n.pitch == m.getNoteNumber() && n.ch == m.getChannel()) { n.off = at; break; }
            }
        }
        return notes;
    }

    void sortNotes (std::vector<PlayedNote>& v)
    {
        std::sort (v.begin(), v.end(), [] (const PlayedNote& a, const PlayedNote& b)
                   { return std::abs (a.on - b.on) > 0.002 ? a.on < b.on : a.ch != b.ch ? a.ch < b.ch : a.pitch < b.pitch; });
    }

    // What you hear is what you drag out: compares live playback with the
    // exported file, first `quarters` of both.
    void checkExportMatches (Project& project, double quarters, const char* what)
    {
        const auto mf = midiexport::exportAct (project, 0, 120.0);
        std::vector<PlayedNote> file;
        for (int t = 0; t < mf.getNumTracks(); ++t)
        {
            juce::MidiMessageSequence seq (*mf.getTrack (t));
            seq.updateMatchedPairs();
            for (const auto* e : seq)
                if (e->message.isNoteOn())
                    file.push_back ({ e->message.getTimeStamp() / midiexport::kTicksPerQuarter,
                                      e->noteOffObject ? e->noteOffObject->message.getTimeStamp() / midiexport::kTicksPerQuarter : -1.0,
                                      e->message.getNoteNumber(), e->message.getVelocity(), e->message.getChannel() });
        }
        for (int bs : { 128, 1024 })
        {
            auto live = playLive (project, quarters + 1.0, bs);
            auto cut = [quarters] (std::vector<PlayedNote> v)
            {
                v.erase (std::remove_if (v.begin(), v.end(), [quarters] (const PlayedNote& n) { return n.on > quarters - 0.05; }), v.end());
                sortNotes (v);
                return v;
            };
            const auto a = cut (live), b = cut (file);
            std::string why;
            if (a.size() != b.size() || a.empty()) why = std::to_string (a.size()) + " live vs " + std::to_string (b.size()) + " exported";
            for (size_t i = 0; why.empty() && i < a.size(); ++i)
                if (std::abs (a[i].on - b[i].on) > 0.003 || a[i].pitch != b[i].pitch || a[i].ch != b[i].ch
                    || std::abs (a[i].vel - b[i].vel) > 1
                    || (a[i].off < quarters && b[i].off < quarters && std::abs (a[i].off - b[i].off) > 0.004))
                    why = "note " + std::to_string (i) + ": live " + std::to_string (a[i].on) + "-" + std::to_string (a[i].off)
                        + " p" + std::to_string (a[i].pitch) + " v" + std::to_string (a[i].vel)
                        + ", file " + std::to_string (b[i].on) + "-" + std::to_string (b[i].off)
                        + " p" + std::to_string (b[i].pitch) + " v" + std::to_string (b[i].vel);
            CHECK (why.empty(), std::string (what) + " (buffer " + std::to_string (bs) + "): export matches playback: " + why);
        }
    }

    // Plays Act 0, splits its steps, plays it again: the same notes at the
    // same times (note ends too, except drums, which are triggers).
    std::string splitDifference (Project& project, double quarters, int bs)
    {
        auto a = playLive (project, quarters, bs);
        if (! splitSteps (project.acts[0])) return "did not split";
        auto b = playLive (project, quarters, bs);
        sortNotes (a); sortNotes (b);
        const bool drum = project.acts[0].mode == Mode::Drum;
        if (a.empty() || a.size() != b.size()) return std::to_string (a.size()) + " notes before, " + std::to_string (b.size()) + " after";
        for (size_t i = 0; i < a.size(); ++i)
            if (std::abs (a[i].on - b[i].on) > 0.0005 || a[i].pitch != b[i].pitch || a[i].ch != b[i].ch || a[i].vel != b[i].vel
                || (! drum && a[i].off > 0 && b[i].off > 0 && std::abs (a[i].off - b[i].off) > 0.0005))
                return "note " + std::to_string (i) + ": before " + std::to_string (a[i].on) + "-" + std::to_string (a[i].off)
                     + " p" + std::to_string (a[i].pitch) + " v" + std::to_string (a[i].vel)
                     + ", after " + std::to_string (b[i].on) + "-" + std::to_string (b[i].off)
                     + " p" + std::to_string (b[i].pitch) + " v" + std::to_string (b[i].vel);
        return {};
    }

    Act& soloAct (Project& p, Mode mode, int length)
    {
        auto& a = p.acts[0];
        a.mode = mode; a.length = length; a.seqRateDivision = 16;
        a.scale = Scale::Major; a.key = 0; a.midiChannel = 1;
        return a;
    }

    Note& put (Act& a, int step, int pitch, float vel = 0.8f)
    {
        Note n; n.pitch = pitch; n.velocity = vel;
        a.steps[(size_t) step].notes.push_back (n);
        return a.steps[(size_t) step].notes.back();
    }

    // A block whose cells advance once per quarter note, N cells long.
    void setupQuarterBlock (Block& b, int length, int stampAct)
    {
        b.seqRateDivision = 4;      // cell = 1/4 bar = one quarter note
        b.length          = length;
        b.cells[0].actIndex = stampAct;
    }
}

int main()
{
    // --- 1. Forward: cell holds for exactly length * cycles cell-arrivals ---
    {
        Harness h;
        setupQuarterBlock (h.project.blocks[0], 4, 0);
        setupQuarterBlock (h.project.blocks[1], 4, 1);
        h.project.song.cells[0].blockIndex = 0;
        h.project.song.cells[1].blockIndex = 1;
        h.project.song.loopStart = 0;
        h.project.song.loopEnd   = 1;

        h.start();
        h.runToPpq (2.0);
        CHECK (h.seq.getCurrentSongCell()  == 0, "fwd: still on song cell 0 mid-way");
        CHECK (h.seq.getActiveBlockIndex() == 0, "fwd: block 0 active mid-way");

        h.runToPpq (4.5);   // 5th cell arrival at ppq 4.0 advances the song
        CHECK (h.seq.getCurrentSongCell()  == 1, "fwd: song cell 1 after one block cycle");
        CHECK (h.seq.getActiveBlockIndex() == 1, "fwd: block 1 active after advance");

        h.runToPpq (8.5);   // loop wraps back
        CHECK (h.seq.getCurrentSongCell()  == 0, "fwd: looped back to cell 0");
        CHECK (h.seq.getActiveBlockIndex() == 0, "fwd: block 0 active again");
    }

    // --- 2. Reverse Block transport must not fast-advance the Song ----------
    // (regression: the old wrap-detect saw prevCell > newCell on EVERY
    //  reversed step and burned a cycle per cell)
    {
        Harness h;
        setupQuarterBlock (h.project.blocks[0], 4, 0);
        setupQuarterBlock (h.project.blocks[1], 4, 1);
        h.project.blocks[0].transportMode = TransportMode::Reverse;
        h.project.song.cells[0].blockIndex = 0;
        h.project.song.cells[1].blockIndex = 1;
        h.project.song.loopEnd = 1;

        h.start();
        h.runToPpq (3.5);
        CHECK (h.seq.getCurrentSongCell() == 0,
               "reverse: song holds cell 0 for the full block cycle");
        h.runToPpq (4.5);
        CHECK (h.seq.getCurrentSongCell() == 1, "reverse: advances after full cycle");
    }

    // --- 3. Explicit bars override cycles ------------------------------------
    {
        Harness h;
        setupQuarterBlock (h.project.blocks[0], 16, 0);   // 16 cells = 4 bars/cycle
        setupQuarterBlock (h.project.blocks[1], 16, 1);
        h.project.song.cells[0].blockIndex   = 0;
        h.project.song.cells[0].explicitBars = 2;          // advance after 2 bars = 8 cells
        h.project.song.cells[1].blockIndex   = 1;
        h.project.song.loopEnd = 1;

        h.start();
        h.runToPpq (7.5);
        CHECK (h.seq.getCurrentSongCell() == 0, "bars: still on cell 0 before 2 bars");
        h.runToPpq (8.5);
        CHECK (h.seq.getCurrentSongCell() == 1, "bars: advanced after 2 bars");
        CHECK (h.seq.getActiveBlockIndex() == 1, "bars: block 1 active");
    }

    // --- 4. Song transport Reverse starts at the loop end --------------------
    {
        Harness h;
        for (int i = 0; i < 4; ++i)
        {
            setupQuarterBlock (h.project.blocks[i], 4, i);
            h.project.song.cells[i].blockIndex = i;
        }
        h.project.song.loopStart     = 0;
        h.project.song.loopEnd       = 3;
        h.project.song.transportMode = TransportMode::Reverse;

        h.start();
        h.runToPpq (0.5);
        CHECK (h.seq.getCurrentSongCell()  == 3, "rev song: starts at loop end");
        CHECK (h.seq.getActiveBlockIndex() == 3, "rev song: block 3 active first");
        h.runToPpq (4.5);
        CHECK (h.seq.getCurrentSongCell()  == 2, "rev song: walks backwards");
        CHECK (h.seq.getActiveBlockIndex() == 2, "rev song: block 2 second");
    }

    // --- 5. Failed trig carries the current Block forward ---------------------
    {
        Harness h;
        setupQuarterBlock (h.project.blocks[0], 4, 0);
        setupQuarterBlock (h.project.blocks[1], 4, 1);
        h.project.song.cells[0].blockIndex = 0;
        h.project.song.cells[1].blockIndex = 1;
        h.project.song.cells[1].trig.type    = TrigConditionType::Percent;
        h.project.song.cells[1].trig.percent = 0.0f;       // never fires
        h.project.song.loopEnd = 1;

        h.start();
        h.runToPpq (4.5);
        CHECK (h.seq.getCurrentSongCell()  == 1, "trig: playhead reached cell 1");
        CHECK (h.seq.getActiveBlockIndex() == 0, "trig: failed roll carries block 0");
    }

    // --- 6. Counter rule: interruption resets the Block's play counter -------
    // Cells: B0, B0, B1 over a 0..2 loop. Block 0's counter must count 1, 2
    // across its two cells, then reset to 0 when Block 1 interrupts.
    {
        Harness h;
        setupQuarterBlock (h.project.blocks[0], 4, 0);
        setupQuarterBlock (h.project.blocks[1], 4, 1);
        h.project.song.cells[0].blockIndex = 0;
        h.project.song.cells[1].blockIndex = 0;
        h.project.song.cells[2].blockIndex = 1;
        h.project.song.loopEnd = 2;

        h.start();
        h.runToPpq (0.5);
        CHECK (h.project.blocks[0].playCount == 1, "counter: 1 on first cell");
        h.runToPpq (4.5);
        CHECK (h.project.blocks[0].playCount == 2, "counter: 2 on second cell (same block)");
        h.runToPpq (8.5);
        CHECK (h.project.blocks[0].playCount == 0, "counter: reset when block 1 interrupts");
        CHECK (h.project.blocks[1].playCount == 1, "counter: block 1 at 1");
    }

    // --- 7. Song mode toggled ON mid-play enters the loop-start cell ---------
    // (regression: without the edge detector, cell 0's stamp was skipped and
    //  the first advance jumped straight to cell 1)
    {
        Harness h;
        h.project.songModeEnabled = false;      // start with song mode OFF
        h.seq.setSongModeEnabled (false);
        setupQuarterBlock (h.project.blocks[0], 4, 0);
        setupQuarterBlock (h.project.blocks[2], 4, 2);
        h.project.song.cells[0].blockIndex = 2;  // loop start stamps Block 2
        h.project.song.loopEnd = 0;

        h.start();
        h.runToPpq (1.5);                        // rolling with song mode off
        CHECK (h.seq.getActiveBlockIndex() == 0, "toggle: block 0 before enable");

        h.project.songModeEnabled = true;        // user flips Song ON mid-play
        h.seq.setSongModeEnabled (true);
        h.runToPpq (2.5);
        CHECK (h.seq.getCurrentSongCell()  == 0, "toggle: entered loop-start cell");
        CHECK (h.seq.getActiveBlockIndex() == 2, "toggle: cell 0 stamp applied immediately");
    }

    // --- 8. Song-driven Block switch RETRIGGERS the Act playhead --------------
    // (regression for the documented v0.1 limitation: positions derived from
    //  absolute host ppq, so a switch at ppq 4 with a 3-step Act landed on
    //  step 4 % 3 = 1 instead of restarting at step 0. Per-layer ppq anchors
    //  make the switch boundary the new step 0.)
    {
        Harness h;
        // Acts with an ODD length (3 quarter-note steps) so the global-modulo
        // bug is visible: 4 quarters into the timeline is NOT a multiple of 3.
        for (int i = 0; i < 2; ++i)
        {
            auto& a = h.project.acts[i];
            a.mode = Mode::Poly;
            a.length = 3;
            a.seqRateDivision = 4;          // step = one quarter
            a.steps[0].notes.push_back ([] { Note n; n.pitch = 60; return n; }());
        }
        setupQuarterBlock (h.project.blocks[0], 4, 0);
        setupQuarterBlock (h.project.blocks[1], 4, 1);
        h.project.song.cells[0].blockIndex = 0;
        h.project.song.cells[1].blockIndex = 1;
        h.project.song.loopEnd = 1;

        h.start();
        h.runToPpq (3.5);
        // Act cycles 0,1,2,0... but every quarter-note block cell re-stamps
        // act 0 (retrigger), so the act restarts each cell: always step 0
        // shortly after each boundary. At 3.5 the last boundary was 3.0.
        CHECK (h.seq.getCurrentActStep() == 0,
               "anchor: act restarts at each stamped cell");
        h.runToPpq (4.2);   // song switched to block 1 / act 1 at ppq 4.0
        CHECK (h.seq.getActiveBlockIndex() == 1, "anchor: block 1 after switch");
        CHECK (h.seq.getCurrentActStep()   == 0,
               "anchor: act playhead RESTARTED at the switch (not global modulo)");
        h.runToPpq (5.2);   // one quarter later: step 1 of the new act
        CHECK (h.seq.getCurrentActStep()   == 1,
               "anchor: act advances from its own step 0 after the switch");
    }

    // --- 9. Full swing must not drop notes at audio-block edges ---------------
    // (regression: boundaries were generated per audio block and a swung fire
    //  time that landed past the block's end was discarded, never rescanned —
    //  odd steps vanished whenever their shifted time crossed a buffer edge.)
    {
        Harness h;
        h.project.songModeEnabled = false;
        h.seq.setSongModeEnabled (false);
        h.project.blockSequencerEnabled = false;    // single act looping
        auto& a = h.project.acts[0];
        a.mode = Mode::Poly;
        a.length = 16;
        a.seqRateDivision = 16;
        a.microTiming = 1.0f;                       // full swing: odd steps +1/2 step
        for (int i = 0; i < 16; ++i)
            a.steps[i].notes.push_back ([] { Note n; n.pitch = 60; return n; }());

        h.start();
        // One bar of 16 steps: the last swung fire lands at ppq 3.875, and
        // stopping at 3.95 keeps bar 2's step 0 (ppq 4.0) out of the count.
        int fired = h.countNoteOnsTo (3.95);
        CHECK (fired == 16, "swing: all 16 steps fire across buffer edges (got "
                            + std::to_string (fired) + ")");
    }

    // --- 10. Polymeter: a 3-step hat lane loops independently of the Act ------
    // Three bars = 48 steps (stopping at 11.9 keeps bar 4 out: each audio
    // block runs ~0.02 ppq past the loop target). The 16-step kick hits on raw 0/16/32; the hat
    // lane wraps every 3 steps, so its step 0 comes round on 0,3,...,45.
    {
        Harness h;
        setupPolymeterAct (h, 3);
        h.start();
        auto counts = h.noteOnsByPitchTo (11.9);
        CHECK (counts[36] == 3,  "poly: kick follows the Act (3 hits, got "
                                 + std::to_string (counts[36]) + ")");
        CHECK (counts[42] == 16, "poly: 3-step hat lane wraps on its own (16 hits, got "
                                 + std::to_string (counts[42]) + ")");
    }

    // --- 11. Polymeter off: the same Act with the hat following the Act -------
    {
        Harness h;
        setupPolymeterAct (h, 0);
        h.start();
        auto counts = h.noteOnsByPitchTo (11.9);
        CHECK (counts[36] == 3 && counts[42] == 3,
               "poly off: both lanes follow the Act (got kick "
               + std::to_string (counts[36]) + ", hat " + std::to_string (counts[42]) + ")");
    }

    // --- 12. A lane longer than the Act is clamped to the Act -----------------
    {
        Harness h;
        setupPolymeterAct (h, 40);
        h.start();
        auto counts = h.noteOnsByPitchTo (11.9);
        CHECK (counts[42] == 3, "poly clamp: hat length 40 plays as 16 (got "
                                + std::to_string (counts[42]) + ")");
    }

    // --- 13. Ratio trigs count each lane's OWN visits to the step -------------
    // Step 0 carries 1:2. The hat (3-step loop) visits it 16 times in three
    // bars and fires on visits 1,3,5,...: 8 hits. The kick visits it 3 times
    // and fires on visits 1 and 3: 2 hits. A shared column counter would
    // interleave the two lanes' visits and give neither of these.
    {
        Harness h;
        setupPolymeterAct (h, 3);
        auto& tc = h.project.acts[0].steps[0].trig;
        tc.type = TrigConditionType::Ratio;
        tc.ratioN = 1;
        tc.ratioM = 2;
        h.start();
        auto counts = h.noteOnsByPitchTo (11.9);
        CHECK (counts[42] == 8, "poly ratio: hat fires every other visit (8, got "
                                + std::to_string (counts[42]) + ")");
        CHECK (counts[36] == 2, "poly ratio: kick fires every other visit (2, got "
                                + std::to_string (counts[36]) + ")");
    }

    // --- 14. Per-lane timing nudge only moves the lane that owns the step -----
    // Hat (3-step loop) has a hit on step 1 nudged late by half a step; the
    // kick lane is on step 0. Both still fire the right number of times
    // across buffer edges (nudged boundaries are scanned per lane group).
    {
        Harness h;
        setupPolymeterAct (h, 3);
        auto& a = h.project.acts[0];
        a.steps[0].notes.clear();
        { Note n; n.pitch = 36; a.steps[0].notes.push_back (n); }
        { Note n; n.pitch = 42; a.steps[1].notes.push_back (n); }
        a.steps[1].timingNudge = 0.5f;
        h.start();
        auto counts = h.noteOnsByPitchTo (11.9);
        CHECK (counts[36] == 3,  "poly nudge: kick unaffected (3, got "
                                 + std::to_string (counts[36]) + ")");
        CHECK (counts[42] == 16, "poly nudge: nudged hat still fires every loop (16, got "
                                 + std::to_string (counts[42]) + ")");
    }

    // --- 15. GEN transforms keep polymetric lanes inside their own loop -------
    {
        Act a;
        a.mode = Mode::Drum;
        a.length = 16;
        DrumLane kick; kick.midiNote = 36;
        DrumLane perc; perc.midiNote = 39; perc.length = 5;
        a.drum.lanes = { kick, perc };
        auto hitsOf = [&a] (int pitch)
        {
            std::vector<int> v;
            for (int i = 0; i < 16; ++i)
                for (const auto& n : a.steps[(size_t) i].notes)
                    if (n.pitch == pitch) v.push_back (i);
            return v;
        };
        auto put = [&a] (int step, int pitch) { Note n; n.pitch = pitch; a.steps[(size_t) step].notes.push_back (n); };

        put (0, 36); put (1, 39);
        reverseGrid (a);
        CHECK (hitsOf (36) == std::vector<int> { 15 }, "gen: kick reversed over 16 steps");
        CHECK (hitsOf (39) == std::vector<int> { 3 },  "gen: 5-step perc reversed within its loop");

        rotateGrid (a, 3);   // perc 3 -> (3+3)%5 = 1; kick 15 -> 2
        CHECK (hitsOf (36) == std::vector<int> { 2 },  "gen: kick rotated over 16 steps");
        CHECK (hitsOf (39) == std::vector<int> { 1 },  "gen: perc rotated within its loop");

        applyEuclideanLane (a, 39, 3, 0);   // E(3,5) inside the perc lane only
        auto perc3 = hitsOf (39);
        CHECK (perc3.size() == 3 && perc3.back() < 5, "gen: per-lane euclid uses the lane length");
        CHECK (hitsOf (36) == std::vector<int> { 2 },  "gen: per-lane euclid leaves other lanes alone");
    }

    // --- 16. FILL / !FILL / 1ST / !1ST ----------------------------------------
    // One bar = one pass of a 16-step Act. Step 0 = FILL (pitch 60), step 4 =
    // !FILL (62), step 8 = 1ST (64), step 12 = !1ST (65). Three passes with
    // Fill off for the first two and on for the third.
    {
        Harness h;
        h.project.songModeEnabled = false;
        h.seq.setSongModeEnabled (false);
        h.project.blockSequencerEnabled = false;
        auto& a = h.project.acts[0];
        a.mode = Mode::Poly;
        a.length = 16;
        a.seqRateDivision = 16;
        auto put = [&a] (int step, int pitch, TrigConditionType t)
        {
            Note n; n.pitch = pitch;
            a.steps[(size_t) step].notes.push_back (n);
            a.steps[(size_t) step].trig.type = t;
        };
        put (0,  60, TrigConditionType::Fill);
        put (4,  62, TrigConditionType::NotFill);
        put (8,  64, TrigConditionType::First);
        put (12, 65, TrigConditionType::NotFirst);

        h.start();
        auto off = h.noteOnsByPitchTo (7.9);          // passes 1-2, Fill off
        h.seq.setFillActive (true);
        auto on  = h.noteOnsByPitchTo (11.9);         // pass 3, Fill on
        CHECK (off[60] == 0 && on[60] == 1, "fill: FILL plays only while Fill is on");
        CHECK (off[62] == 2 && on[62] == 0, "fill: !FILL drops out while Fill is on");
        CHECK (off[64] + on[64] == 1,       "1st: 1ST plays on the first pass only");
        CHECK (off[65] + on[65] == 2,       "1st: !1ST plays on every pass but the first");
    }

    // --- 17. Per-lane rate: double and half speed ---------------------------
    // 16-step 1/16 Act, one bar = 4 ppq. Kick at the Act rate hits once per
    // bar. A hat at x2 runs its 16 lane steps in half a bar (2 hits/bar); at
    // x1/2 it needs two bars per loop.
    {
        Harness h;
        setupPolymeterAct (h, 0);
        h.project.acts[0].drum.lanes[1].rateNum = 2;
        h.project.acts[0].drum.lanes[1].rateDen = 1;
        h.start();
        auto c = h.noteOnsByPitchTo (11.9);   // 3 bars
        CHECK (c[36] == 3, "rate x2: kick 3 (got " + std::to_string (c[36]) + ")");
        CHECK (c[42] == 6, "rate x2: hat 6 (got " + std::to_string (c[42]) + ")");
    }
    {
        Harness h;
        setupPolymeterAct (h, 0);
        h.project.acts[0].drum.lanes[1].rateNum = 1;
        h.project.acts[0].drum.lanes[1].rateDen = 2;
        h.start();
        auto c = h.noteOnsByPitchTo (11.9);   // 3 bars: hat at 0 and 8 ppq
        CHECK (c[36] == 3, "rate x1/2: kick 3 (got " + std::to_string (c[36]) + ")");
        CHECK (c[42] == 2, "rate x1/2: hat 2 (got " + std::to_string (c[42]) + ")");
    }

    // --- 18. Per-lane rate: x3/4 timing + lane length together ---------------
    // Hat on every step at x3/4: lane step = 4/3 of a 1/16 = 1/3 ppq, so one
    // bar (4 ppq) holds exactly 12 hats, none on a 1/16 grid line except
    // every third. With length 5 as well, a 1/16 kick on all steps is
    // unaffected (16 per bar).
    {
        Harness h;
        setupPolymeterAct (h, 5);
        auto& a = h.project.acts[0];
        a.drum.lanes[1].rateNum = 3;
        a.drum.lanes[1].rateDen = 4;
        for (int s2 = 1; s2 < 16; ++s2)
            for (int p : { 36, 42 })
            {
                Note n; n.pitch = p;
                a.steps[(size_t) s2].notes.push_back (n);
            }
        h.start();
        auto c = h.noteOnsByPitchTo (3.95);
        CHECK (c[36] == 16, "rate x3/4: kick 16 per bar (got " + std::to_string (c[36]) + ")");
        CHECK (c[42] == 12, "rate x3/4: hat 12 per bar (got " + std::to_string (c[42]) + ")");

        // The published Act playhead follows the Act clock, not the hat's.
        CHECK (h.seq.getCurrentActStep() == 15, "rate: Act playhead stays on the Act clock");
    }

    // --- 19. Per-lane rate: changing a rate mid-play moves the lane ----------
    {
        Harness h;
        setupPolymeterAct (h, 0);
        h.start();
        auto c1 = h.noteOnsByPitchTo (3.9);
        h.project.acts[0].drum.lanes[1].rateNum = 2;   // hat to x2 from bar 2
        auto c2 = h.noteOnsByPitchTo (7.9);
        CHECK (c1[42] == 1 && c2[42] == 2, "rate: switching to x2 mid-play doubles the hat");
        CHECK (c1[36] == 1 && c2[36] == 1, "rate: kick unaffected by the hat's rate");
    }

    // --- 20. Host cycle wrap is seamless ------------------------------------
    // Logic cycling bar 2 (ppq 4..8) over a 16-step Poly Act. Step 0 holds a
    // 4-step note (11025 samples at gate 0.5), step 15 a 2-step note that
    // rings across the loop point (11025 samples at gate 1.0). Regression:
    // a cycle wrap was treated as a rewind, which sent all-notes-off and
    // dropped scheduled note-offs, chopping the downbeat note to about one
    // buffer and cutting the step-15 note at the loop point, every pass.
    for (bool split : { false, true })
    {
        auto projectStore = std::make_unique<Project>();   // heap: see Harness
        Project& project = *projectStore;
        project.songModeEnabled = false;
        project.blockSequencerEnabled = false;
        auto& a = project.acts[0];
        a.mode = Mode::Poly;
        a.length = 16;
        a.seqRateDivision = 16;
        Note down; down.pitch = 60; down.lengthSteps = 4; down.gate = 0.5f;
        Note tail; tail.pitch = 64; tail.lengthSteps = 2; tail.gate = 1.0f;
        a.steps[0].notes.push_back (down);
        a.steps[15].notes.push_back (tail);

        const juce::int64 pass = 4 * 22050;      // one cycle = 4 quarters
        auto notes = runCycling (project, 4.0, 8.0, split, 3 * pass - 2000);
        const std::string tag = split ? " (host splits at loop end)" : " (wrap mid-buffer)";

        const auto& d = notes[60];
        CHECK (d.size() == 3, "cycle: downbeat plays every pass" + tag
                              + " (got " + std::to_string (d.size()) + ")");
        bool downOk = true, spacingOk = true;
        for (size_t i = 0; i < d.size(); ++i)
        {
            if (d[i].off < 0 || std::abs ((d[i].off - d[i].on) - 11025) > 2) downOk = false;
            if (i > 0 && std::abs ((d[i].on - d[i - 1].on) - pass) > 2) spacingOk = false;
        }
        CHECK (downOk,    "cycle: downbeat note keeps its full length" + tag);
        CHECK (spacingOk, "cycle: downbeats exactly one cycle apart" + tag);

        const auto& t2 = notes[64];
        bool tailOk = t2.size() >= 2;
        for (const auto& tn : t2)
            if (tn.off >= 0 && std::abs ((tn.off - tn.on) - 11025) > 2) tailOk = false;
        CHECK (tailOk, "cycle: a note ringing across the loop point ends naturally" + tag);
    }

    // --- 21. Per-lane swing ----------------------------------------------------
    // 16-step Drum Act, kick (36) and hat (42) on every step. One step is
    // 5512.5 samples; 50% swing pushes odd steps 1378 samples late. First the
    // hat swings on its own over a straight Act, then the Act swings and the
    // kick opts out with its own "straight" setting.
    for (int variant = 0; variant < 2; ++variant)
    {
        auto projectStore = std::make_unique<Project>();   // heap: see Harness
        Project& project = *projectStore;
        project.songModeEnabled = false;
        project.blockSequencerEnabled = false;
        auto& a = project.acts[0];
        a.mode = Mode::Drum;
        a.length = 16;
        a.seqRateDivision = 16;
        DrumLane kick; kick.midiNote = 36;
        DrumLane hat;  hat.midiNote  = 42;
        if (variant == 0) { a.microTiming = 0.0f; hat.swing  = 0.5f; }
        else              { a.microTiming = 0.5f; kick.swing = 0.0f; }
        a.drum.lanes = { kick, hat };
        for (int i = 0; i < 16; ++i)
            for (int p : { 36, 42 })
            {
                Note n; n.pitch = p; n.gate = 0.25f;
                a.steps[(size_t) i].notes.push_back (n);
            }
        CHECK (actIsPolymetric (a), "lane swing: a lane's own swing takes the per-lane path");

        auto notes = runCycling (project, 0.0, 64.0, false, 4 * 22050 - 1000);
        const std::string tag = variant == 0 ? " (hat swings, Act straight)"
                                             : " (Act swings, kick straight)";
        const auto& k = notes[36];
        const auto& hh = notes[42];
        bool kickOk = k.size() == 16, hatOk = hh.size() == 16;
        for (size_t i = 0; kickOk && i < k.size(); ++i)
            if (std::abs ((double) k[i].on - i * 5512.5) > 1.5) kickOk = false;
        for (size_t i = 0; hatOk && i < hh.size(); ++i)
        {
            const double want = i * 5512.5 + ((i & 1) ? 1378.125 : 0.0);
            if (std::abs ((double) hh[i].on - want) > 1.5) hatOk = false;
        }
        CHECK (kickOk, "lane swing: kick plays straight" + tag
                       + " (" + std::to_string (k.size()) + " hits)");
        CHECK (hatOk,  "lane swing: hat swings its odd steps" + tag
                       + " (" + std::to_string (hh.size()) + " hits)");
    }

    // --- 22. ONCE is per lane when swing splits a column ----------------------
    // Kick straight, hat swung: step 1 holds both and carries ONCE, so the two
    // lanes fire as separate groups. Each must play exactly once. (A column
    // flag let the first group through and silenced the second for good.)
    {
        Harness h;
        setupPolymeterAct (h, 0);
        auto& a = h.project.acts[0];
        a.steps[0].notes.clear();
        for (int p : { 36, 42 })
        {
            Note n; n.pitch = p;
            a.steps[1].notes.push_back (n);
        }
        a.drum.lanes[1].swing = 0.5f;
        a.steps[1].trig.type = TrigConditionType::Once;
        h.start();
        auto c = h.noteOnsByPitchTo (11.9);
        CHECK (c[36] == 1, "once/swing: kick fires once (got " + std::to_string (c[36]) + ")");
        CHECK (c[42] == 1, "once/swing: hat fires once (got " + std::to_string (c[42]) + ")");
    }

    // --- 23. Host loop: restart trig counting vs count across passes ----------
    // One-bar host cycle over a one-bar Act. Step 0 = 1:2 (pitch 60), step 8 =
    // 1ST (pitch 64). Four passes. Restart: every pass is a first pass, so
    // both play 4 times. Count across: 1:2 plays every other pass (2) and
    // 1ST only once.
    for (bool restart : { true, false })
    {
        auto projectStore = std::make_unique<Project>();   // heap: see Harness
        Project& project = *projectStore;
        project.songModeEnabled = false;
        project.blockSequencerEnabled = false;
        project.loopRestartsTrigs = restart;
        auto& a = project.acts[0];
        a.mode = Mode::Poly;
        a.length = 16;
        a.seqRateDivision = 16;
        { Note n; n.pitch = 60; a.steps[0].notes.push_back (n); }
        a.steps[0].trig.type = TrigConditionType::Ratio;
        a.steps[0].trig.ratioN = 1;
        a.steps[0].trig.ratioM = 2;
        { Note n; n.pitch = 64; a.steps[8].notes.push_back (n); }
        a.steps[8].trig.type = TrigConditionType::First;

        for (bool split : { false, true })
        {
            auto notes = runCycling (project, 0.0, 4.0, split, 4 * 4 * 22050 - 2000);
            const std::string tag = std::string (restart ? " (restart" : " (count across")
                                  + (split ? ", host splits)" : ", wrap mid-buffer)");
            const int r = (int) notes[60].size(), f = (int) notes[64].size();
            CHECK (r == (restart ? 4 : 2), "loop count: 1:2 step" + tag
                                           + " (got " + std::to_string (r) + ")");
            CHECK (f == (restart ? 4 : 1), "loop count: 1ST step" + tag
                                           + " (got " + std::to_string (f) + ")");
        }
    }

    // --- 24. CC lanes: values land on their steps, only on change ---------
    // Step 0 = 10, step 4 = 10 (same value: not re-sent), step 8 = 90 on
    // CC 74, channel 3. Two bars at 1/16 = two passes: the second pass
    // starts at 10 again after 90, so it sends 10 and 90 again.
    {
        Harness h;
        h.project.songModeEnabled = false;
        h.seq.setSongModeEnabled (false);
        h.project.blockSequencerEnabled = false;
        auto& a = h.project.acts[0];
        a.mode = Mode::Poly;
        a.length = 16;
        a.seqRateDivision = 16;
        a.midiChannel = 3;
        a.ccLanes[0].cc = 74;
        a.ccLanes[0].values[0] = 10;
        a.ccLanes[0].values[4] = 10;
        a.ccLanes[0].values[8] = 90;
        a.ccLanes[1].values[2] = 50;      // lane with no controller: silent
        h.start();

        const double spq = h.sampleRate * 60.0 / h.ph.bpm;
        std::vector<std::pair<double, int>> ccs;   // (ppq, value)
        while (h.ph.ppq < 8.0 - 1.0e-9)
        {
            h.out.clear();
            h.seq.setSongModeEnabled (false);
            h.seq.processBlock (h.out, h.blockSize, &h.ph, 0.0, false, h.in, nullptr);
            for (const auto meta : h.out)
            {
                const auto& m = meta.getMessage();
                if (m.isController() && m.getControllerNumber() < 120)   // skip the start-up all-notes-off
                {
                    CHECK (m.getChannel() == 3 && m.getControllerNumber() == 74, "cc lanes: channel 3, CC 74");
                    const double at = h.ph.ppq + meta.samplePosition / spq;
                    if (at < 8.0 - 1.0e-6)   // the last buffer overlaps pass 3's downbeat
                        ccs.push_back ({ at, m.getControllerValue() });
                }
            }
            h.ph.ppq += (double) h.blockSize / spq;
        }
        CHECK (ccs.size() == 4, "cc lanes: 4 changes over 2 passes (got " + std::to_string (ccs.size()) + ")");
        if (ccs.size() == 4)
        {
            CHECK (ccs[0].second == 10 && std::abs (ccs[0].first - 0.0) < 0.01, "cc lanes: 10 at step 0");
            CHECK (ccs[1].second == 90 && std::abs (ccs[1].first - 2.0) < 0.01, "cc lanes: 90 at step 8");
            CHECK (ccs[2].second == 10 && std::abs (ccs[2].first - 4.0) < 0.01, "cc lanes: 10 again on pass 2");
        }
    }

    // --- 25. Recording capture: Act-step positions, step input, thru -----
    {
        Harness h;
        h.project.songModeEnabled = false;
        h.seq.setSongModeEnabled (false);
        h.project.blockSequencerEnabled = false;
        auto& a = h.project.acts[0];
        a.mode = Mode::Mono;
        a.length = 16;
        a.seqRateDivision = 16;
        h.start();
        h.seq.setRecordArmed (true);

        const double spq = h.sampleRate * 60.0 / h.ph.bpm;   // samples per quarter
        // Play to ppq 1.0 (= Act step 4), then send a note-on 100 samples into
        // the next block and its note-off in the block after.
        h.runToPpq (1.0);
        const double startPpq = h.ph.ppq;
        h.in.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 100);
        h.out.clear();
        h.seq.processBlock (h.out, h.blockSize, &h.ph, 0.0, false, h.in, nullptr);
        bool thru = false;
        for (const auto meta : h.out)
            if (meta.getMessage().isNoteOn() && meta.getMessage().getNoteNumber() == 64) thru = true;
        CHECK (thru, "record: armed input is echoed to the output");
        h.in.clear();
        h.ph.ppq += h.blockSize / spq;

        Sequencer::RecordEvent ev[8];
        int n = h.seq.popRecordEvents (ev, 8);
        CHECK (n == 1 && ev[0].noteOn && ev[0].playing && ev[0].pitch == 64, "record: live note-on queued");
        if (n == 1)
        {
            const double expect = (startPpq + 100.0 / spq) * 4.0;   // Act steps at 1/16
            CHECK (std::abs (ev[0].stepPos - expect) < 0.01,
                   "record: step position of the note's own sample (got " + std::to_string (ev[0].stepPos)
                   + ", want " + std::to_string (expect) + ")");
        }

        // Transport stopped: notes arrive as step input.
        h.ph.playing = false;
        h.in.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 90), 10);
        h.out.clear();
        h.seq.processBlock (h.out, h.blockSize, &h.ph, 0.0, false, h.in, nullptr);
        h.in.clear();
        n = h.seq.popRecordEvents (ev, 8);
        CHECK (n == 1 && ! ev[0].playing && ev[0].pitch == 67, "record: stopped = step input");

        // Disarmed: nothing queued.
        h.seq.setRecordArmed (false);
        h.in.addEvent (juce::MidiMessage::noteOn (1, 69, (juce::uint8) 90), 10);
        h.seq.processBlock (h.out, h.blockSize, &h.ph, 0.0, false, h.in, nullptr);
        h.in.clear();
        CHECK (h.seq.popRecordEvents (ev, 8) == 0, "record: disarmed queues nothing");
    }

    // --- 26. Chord track: a following Act moves with the progression -------
    // Act A (the track, not playing): C bar 1, F bar 2 (32 steps). Act B,
    // Mono, 16 steps, one C4 on step 0, transpose in key. B plays on loop:
    // pass 1 sounds C4, pass 2 F4, pass 3 C4 again.
    {
        Harness h;
        h.project.songModeEnabled = false;
        h.seq.setSongModeEnabled (false);
        h.project.blockSequencerEnabled = false;
        auto& t = h.project.acts[0];
        t.mode = Mode::Poly; t.length = 32; t.seqRateDivision = 16;
        for (int p : { 60, 64, 67 }) { Note n; n.pitch = p; n.lengthSteps = 16; t.steps[0].notes.push_back (n); }
        for (int p : { 53, 57, 60 }) { Note n; n.pitch = p; n.lengthSteps = 16; t.steps[16].notes.push_back (n); }
        auto& b = h.project.acts[1];
        b.mode = Mode::Mono; b.length = 16; b.seqRateDivision = 16;
        b.chordFollow = kFollowTranspose;
        { Note n; n.pitch = 60; b.steps[0].notes.push_back (n); }
        h.project.chordTrackAct = 0;
        h.seq.setEditorFocusAct (1);
        h.start();

        const double spq = h.sampleRate * 60.0 / h.ph.bpm;
        std::vector<int> played;
        while (h.ph.ppq < 12.0 - 1.0e-9)
        {
            h.out.clear();
            h.seq.setSongModeEnabled (false);
            h.seq.processBlock (h.out, h.blockSize, &h.ph, 0.0, false, h.in, nullptr);
            for (const auto meta : h.out)
                if (meta.getMessage().isNoteOn()) played.push_back (meta.getMessage().getNoteNumber());
            h.ph.ppq += (double) h.blockSize / spq;
        }
        CHECK (played.size() >= 3 && played[0] == 60 && played[1] == 65 && played[2] == 60,
               "chord track: follower plays C4, F4, C4 over C, F, C");

        b.chordFollow = kFollowOff;
        h.ph.ppq = 0.0;
        h.seq.reset();
        played.clear();
        while (h.ph.ppq < 8.0 - 1.0e-9)
        {
            h.out.clear();
            h.seq.processBlock (h.out, h.blockSize, &h.ph, 0.0, false, h.in, nullptr);
            for (const auto meta : h.out)
                if (meta.getMessage().isNoteOn()) played.push_back (meta.getMessage().getNoteNumber());
            h.ph.ppq += (double) h.blockSize / spq;
        }
        CHECK (played.size() >= 2 && played[0] == 60 && played[1] == 60, "chord track: follow off = as written");
    }

    // Note-ons (pass index, pitch, velocity) for a looping one-bar Act.
    struct Hit { int pass; int pitch; int vel; };
    auto collectHits = [] (Project& project, double toPpq)
    {
        auto seqp = std::make_unique<Sequencer> (project);   // heap: Debug main() frames are huge
        auto& seq = *seqp;
        FakePlayHead ph;
        seq.setSongModeEnabled (false);
        seq.prepareToPlay (44100.0);
        juce::MidiBuffer out, in;
        const double spq = 44100.0 * 60.0 / ph.bpm;
        std::vector<Hit> hits;
        while (ph.ppq < toPpq - 1.0e-9)
        {
            out.clear();
            seq.setSongModeEnabled (false);
            seq.processBlock (out, 512, &ph, 0.0, false, in, nullptr);
            for (const auto meta : out)
                if (meta.getMessage().isNoteOn())
                {
                    const double at = ph.ppq + (double) meta.samplePosition / spq;
                    hits.push_back ({ (int) std::floor (at / 4.0 + 1.0e-6), meta.getMessage().getNoteNumber(),
                                      meta.getMessage().getVelocity() });
                }
            ph.ppq += 512.0 / spq;
        }
        return hits;
    };
    auto onePolyBar = [] (Project& project) -> Act&
    {
        project.songModeEnabled = false;
        project.blockSequencerEnabled = false;
        auto& a = project.acts[0];
        a.mode = Mode::Poly;
        a.length = 16;
        a.seqRateDivision = 16;
        return a;
    };

    // --- 27. Recurrence: plays on the ticked passes of its cycle -----------
    // Step 0 (60): last of 4. Step 8 (64): passes 1 and 3 of 3. Eight bars:
    // 60 on passes 4 and 8; 64 on passes 1, 3, 4, 6, 7.
    {
        auto pp = std::make_unique<Project>();
        auto& project = *pp;
        auto& a = onePolyBar (project);
        { Note n; n.pitch = 60; a.steps[0].notes.push_back (n); }
        a.steps[0].trig.type   = TrigConditionType::Recurrence;
        a.steps[0].trig.ratioM = 4;
        a.steps[0].trig.ratioN = 0b1000;
        { Note n; n.pitch = 64; a.steps[8].notes.push_back (n); }
        a.steps[8].trig.type   = TrigConditionType::Recurrence;
        a.steps[8].trig.ratioM = 3;
        a.steps[8].trig.ratioN = 0b101;

        std::vector<int> p60, p64;
        for (const auto& hh : collectHits (project, 31.5))
            (hh.pitch == 60 ? p60 : p64).push_back (hh.pass + 1);
        CHECK ((p60 == std::vector<int> { 4, 8 }), "recurrence: last of 4 plays on passes 4 and 8");
        CHECK ((p64 == std::vector<int> { 1, 3, 4, 6, 7 }), "recurrence: 1+3 of 3 plays on passes 1,3,4,6,7");
    }

    // --- 28. Recurrence in a polymetric Act counts each lane's own visits ---
    // Kick (16 steps) and hat (8 steps) share step 0 = 2nd of 2. Four bars:
    // the kick visits 4 times (plays 2), the hat 8 times (plays 4).
    {
        auto hp = std::make_unique<Harness>();
        auto& h = *hp;
        setupPolymeterAct (h, 8);
        auto& a = h.project.acts[0];
        a.steps[0].trig.type   = TrigConditionType::Recurrence;
        a.steps[0].trig.ratioM = 2;
        a.steps[0].trig.ratioN = 0b10;
        h.start();
        auto c = h.noteOnsByPitchTo (16.0 - 1.0e-9);
        CHECK (c[36] == 2, "recurrence polymeter: kick plays 2 of 4 visits (got " + std::to_string (c[36]) + ")");
        CHECK (c[42] == 4, "recurrence polymeter: hat plays 4 of 8 visits (got " + std::to_string (c[42]) + ")");
    }

    // --- 29. Locked chance repeats every N passes, per seed ----------------
    // Steps 0-7: notes at 50% probability. Steps 8-15: Chance 50% trigs.
    // Lock 2: pass k plays exactly what pass k+2 plays. Same seed in a fresh
    // engine = same hits; another seed = different hits.
    {
        auto build = [&] (Project& project, juce::uint32 seed, int loop)
        {
            auto& a = onePolyBar (project);
            for (int st = 0; st < 16; ++st)
            {
                Note n; n.pitch = 48 + st;
                if (st < 8) n.probability = 0.5f;
                a.steps[(size_t) st].notes.push_back (n);
                if (st >= 8) { a.steps[(size_t) st].trig.type = TrigConditionType::Percent;
                               a.steps[(size_t) st].trig.percent = 50.0f; }
            }
            a.chanceSeed = seed;
            a.chanceLoop = loop;
        };
        auto passSets = [&] (const std::vector<Hit>& hits, int passes)
        {
            std::vector<std::vector<int>> sets ((size_t) passes);
            for (const auto& hh : hits)
                if (hh.pass >= 0 && hh.pass < passes) sets[(size_t) hh.pass].push_back (hh.pitch);
            return sets;
        };

        auto p1p = std::make_unique<Project>(); auto& p1 = *p1p; build (p1, 1234u, 2);
        const auto s1 = passSets (collectHits (p1, 24.0), 6);
        CHECK (s1[0] == s1[2] && s1[2] == s1[4], "locked chance: passes 1, 3, 5 identical");
        CHECK (s1[1] == s1[3] && s1[3] == s1[5], "locked chance: passes 2, 4, 6 identical");
        CHECK (s1[0] != s1[1], "locked chance: the two passes of a lock-2 loop differ");
        CHECK (! s1[0].empty() && s1[0].size() < 16, "locked chance: a 50% bar plays some, not all");

        auto p2p = std::make_unique<Project>(); auto& p2 = *p2p; build (p2, 1234u, 2);
        CHECK (passSets (collectHits (p2, 24.0), 6) == s1, "locked chance: same seed, same hits");

        auto p3p = std::make_unique<Project>(); auto& p3 = *p3p; build (p3, 98765u, 2);
        CHECK (passSets (collectHits (p3, 24.0), 6) != s1, "locked chance: new seed re-rolls");

        auto p4p = std::make_unique<Project>(); auto& p4 = *p4p; build (p4, 1234u, 1);
        const auto s4 = passSets (collectHits (p4, 16.0), 4);
        CHECK (s4[0] == s4[1] && s4[1] == s4[2] && s4[2] == s4[3], "locked chance: lock 1 = every pass the same");
    }

    // --- 30. Locked chance repeats velocity jitter too --------------------
    {
        auto pp = std::make_unique<Project>();
        auto& project = *pp;
        auto& a = onePolyBar (project);
        for (int st = 0; st < 16; st += 2) { Note n; n.pitch = 60; a.steps[(size_t) st].notes.push_back (n); }
        a.velocityJitter = 1.0f;
        a.chanceLoop = 1;
        a.chanceSeed = 77u;
        std::vector<int> v0, v1;
        for (const auto& hh : collectHits (project, 8.0))
            if (hh.pass <= 1) (hh.pass == 0 ? v0 : v1).push_back (hh.vel);
        CHECK (v0.size() == 8 && v0 == v1, "locked chance: jittered velocities repeat each pass");
        bool varied = false;
        for (int v : v0) varied |= (v != v0[0]);
        CHECK (varied, "locked chance: jitter still varies from step to step");
    }

    // --- 31. Locked chance in a polymetric Act rolls per lane group --------
    // Lock 1: each group rolls the same on every visit, so over four bars the
    // kick plays 0 or 4 times and the hat 0 or 8, never in between.
    for (juce::uint32 seed : { 1u, 2u, 3u, 4u, 5u, 6u })
    {
        auto hp = std::make_unique<Harness>();
        auto& h = *hp;
        setupPolymeterAct (h, 8);
        auto& a = h.project.acts[0];
        a.steps[0].trig.type    = TrigConditionType::Percent;
        a.steps[0].trig.percent = 50.0f;
        a.chanceLoop = 1;
        a.chanceSeed = seed;
        h.start();
        auto c = h.noteOnsByPitchTo (15.5);
        CHECK ((c[36] == 0 || c[36] == 4) && (c[42] == 0 || c[42] == 8),
               "locked chance polymeter: all-or-nothing per lane (kick " + std::to_string (c[36])
               + ", hat " + std::to_string (c[42]) + ")");
    }

    // --- 32. The chance hash is roughly uniform ---------------------------
    {
        double sum = 0.0;
        int below = 0;
        for (int i = 0; i < 20000; ++i)
        {
            const float u = chanceUnit (chanceKey (42u, i % 16, i % 64, i, i / 7, kSaltNoteProb));
            sum += u;
            below += u < 0.25f ? 1 : 0;
        }
        CHECK (std::abs (sum / 20000.0 - 0.5) < 0.01, "chance hash: mean near 0.5");
        CHECK (std::abs (below / 20000.0 - 0.25) < 0.015, "chance hash: quartile near 0.25");
    }

    // --- 33. Ratchets are evenly spaced at every buffer size ---------------
    // (They used to pile up at the end of the buffer they started in.)
    for (int bs : { 32, 128, 512, 4096 })
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        put (a, 4, 60);
        a.steps[4].ratchetCount = 4;
        const auto n = playLive (*p, 2.0, bs);
        bool ok = n.size() == 4;
        for (size_t i = 0; ok && i < 4; ++i) ok = std::abs (n[i].on - (1.0 + 0.0625 * (double) i)) < 0.0002;
        CHECK (ok, "ratchet x4 evenly spaced at buffer " + std::to_string (bs));
    }

    // --- 34. Ratchet shapes ------------------------------------------------
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        put (a, 0, 60);
        a.steps[0].ratchetCount = 4;
        a.steps[0].ratchetCurve = 80;
        a.steps[0].ratchetFade  = -80;
        a.steps[0].ratchetPitch = 1;
        const auto n = playLive (*p, 1.0, 512);
        CHECK (n.size() == 4, "shaped ratchet: four hits");
        if (n.size() == 4)
        {
            CHECK (n[1].on - n[0].on > n[2].on - n[1].on && n[2].on - n[1].on > n[3].on - n[2].on, "speed up: gaps shrink");
            CHECK (n[0].vel > n[1].vel && n[1].vel > n[2].vel && n[2].vel > n[3].vel, "fade out: each hit quieter");
            CHECK (n[0].pitch == 60 && n[1].pitch == 62 && n[2].pitch == 64 && n[3].pitch == 65, "climb: up the scale");
            CHECK (n[3].on < 0.25 && n[3].off <= 0.26, "shaped ratchet stays inside its step");
        }
        checkExportMatches (*p, 4.0, "shaped ratchet");
    }

    // --- 35. Slides overlap, and a legato slide sends no pitch bend --------
    for (int style : { (int) kSlideBend, (int) kSlideLegato })
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        a.slideStyle = style;
        a.microTiming = 0.5f;
        put (a, 0, 48).slide = true;
        put (a, 1, 50).slide = true;   // within the sweep's 2 semitones
        put (a, 2, 51);
        const auto n = playLive (*p, 2.0, 256);
        CHECK (n.size() == 3 && n[0].off > n[1].on && n[1].off > n[2].on, "slide: held until the next note starts");
        CHECK (n.size() == 3 && n[0].off < n[1].on + 0.1, "slide: let go soon after");
        checkExportMatches (*p, 4.0, style == kSlideBend ? "bend slides" : "legato slides");

        Sequencer seq (*p);
        seq.prepareToPlay (44100.0);
        FakePlayHead ph;
        juce::MidiBuffer out, in;
        int bends = 0;
        for (int i = 0; i < 80; ++i, ph.ppq += 512.0 / 22050.0)
        {
            out.clear();
            seq.processBlock (out, 512, &ph, 0.0, false, in, nullptr);
            for (const auto m : out) bends += m.getMessage().isPitchWheel() && m.getMessage().getPitchWheelValue() != 0x2000;
        }
        CHECK ((bends > 0) == (style == kSlideBend), "slide style decides about pitch bend");
    }

    // --- 36. Separate loops ------------------------------------------------
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        const int pitches[] { 60, 62, 64, 65 };
        for (int i = 0; i < 4; ++i) put (a, i * 4, pitches[i], 0.4f + 0.15f * (float) i);
        a.loops.pitchLen = 3;
        auto n = playLive (*p, 11.9, 512);
        bool ok = n.size() == 12;
        for (size_t i = 0; ok && i < 12; ++i) ok = n[i].pitch == pitches[i % 3] && std::abs (n[i].on - (double) i) < 0.001;
        CHECK (ok, "pitch loop: three pitches over four hits");
        checkExportMatches (*p, 12.0, "pitch loop");

        a.loops.pitchLen = 0; a.loops.velLen = 2;
        n = playLive (*p, 7.9, 512);
        ok = n.size() == 8;
        for (size_t i = 0; ok && i < 8; ++i) ok = n[i].pitch == pitches[i % 4] && n[i].vel == n[i % 2].vel;
        CHECK (ok, "velocity loop: two levels over four hits");

        a.loops = {}; a.loops.rhythmLen = 12;
        n = playLive (*p, 5.9, 512);
        ok = n.size() == 6;
        for (size_t i = 0; ok && i < 6; ++i) ok = n[i].pitch == pitches[i % 3];
        CHECK (ok, "rhythm loop: turns round after 12 steps");
        checkExportMatches (*p, 3.0, "rhythm loop");

        a.loops = { 12, 5, 7, true };
        a.transportMode = TransportMode::PingPong;
        a.microTiming = 0.4f;
        checkExportMatches (*p, 16.0, "all loops, per step, ping-pong, swung");
    }

    // --- 37. Canon voices --------------------------------------------------
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        put (a, 0, 60); put (a, 4, 64); put (a, 8, 67);
        auto& v = a.canon[0];
        v.on = true; v.delaySteps = 2; v.transpose = 2; v.channel = 5; v.level = 0.5f;
        auto voice = [&] (double q) { auto n = playLive (*p, q, 512);
            n.erase (std::remove_if (n.begin(), n.end(), [] (const PlayedNote& x) { return x.ch != 5; }), n.end()); return n; };
        auto n = voice (3.9);
        CHECK (n.size() == 3 && std::abs (n[0].on - 0.5) < 0.001 && std::abs (n[1].on - 1.5) < 0.001, "canon: enters late");
        CHECK (n.size() == 3 && n[0].pitch == 64 && n[1].pitch == 67 && n[2].pitch == 71, "canon: a third up, in key");
        CHECK (n.size() == 3 && n[0].vel < 60, "canon: its own level");
        checkExportMatches (*p, 4.0, "canon, first pass");

        v = {}; v.on = true; v.channel = 5; v.delaySteps = 0; v.invert = true;
        n = voice (3.9);
        CHECK (n.size() == 3 && n[0].pitch == 60 && n[1].pitch == 57 && n[2].pitch == 53, "canon: mirrored in key");

        v = {}; v.on = true; v.channel = 5; v.delaySteps = 0; v.reverse = true;
        n = voice (3.9);
        CHECK (n.size() == 3 && n[0].pitch == 67 && n[2].pitch == 60 && std::abs (n[0].on - 1.75) < 0.001, "canon: backwards");

        v = {}; v.on = true; v.channel = 5; v.delaySteps = 0; v.rateNum = 2; v.rateDen = 1;
        n = voice (3.9);
        CHECK (n.size() == 6 && std::abs (n[1].on - 0.5) < 0.001, "canon: twice as fast");
        checkExportMatches (*p, 4.0, "canon at double speed");
        v.rateNum = 3; v.rateDen = 4;
        a.canon[1].on = true; a.canon[1].reverse = true; a.canon[1].channel = 6; a.canon[1].delaySteps = 0;
        a.steps[4].ratchetCount = 3; a.steps[4].ratchetCurve = -60;
        a.microTiming = 0.3f; a.loops.pitchLen = 2;
        checkExportMatches (*p, 4.0, "two voices, loops, swing and a shaped ratchet");
    }

    // --- 38. Block cell transpose in key -----------------------------------
    {
        auto hp = std::make_unique<Harness>();
        auto& h = *hp;
        h.project.songModeEnabled = false;
        auto& a = soloAct (h.project, Mode::Mono, 16);
        put (a, 0, 60); put (a, 8, 64);
        auto& b = h.project.blocks[0];
        b.seqRateDivision = 1; b.length = 2;
        b.cells[0].actIndex = 0; b.cells[1].actIndex = 0;
        b.cells[1].pLocks.push_back ({ plock_id::degree, 3.0f });
        h.start();
        auto n = h.noteOnsByPitchTo (7.9);
        CHECK (n[60] == 1 && n[64] == 1 && n[65] == 1 && n[69] == 1, "cell transpose: +3 scale steps in the second bar");
    }

    // --- 39. Nothing is left hanging ---------------------------------------
    // Stop in the middle of ratchets, slides and canon voices: every note-on
    // got its note-off and nothing plays after the stop.
    for (int stopAt = 1; stopAt < 40; stopAt += 3)
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        p->blockSequencerEnabled = false;
        for (int s = 0; s < 16; ++s) { put (a, s, 48 + s).slide = true; a.steps[(size_t) s].ratchetCount = 1 + s % 5; a.steps[(size_t) s].ratchetCurve = 60; }
        a.canon[0].on = true; a.canon[0].channel = 2; a.canon[0].rateNum = 3; a.canon[0].rateDen = 2;
        auto seq = std::make_unique<Sequencer> (*p);
        seq->prepareToPlay (44100.0);
        FakePlayHead ph;
        juce::MidiBuffer out, in;
        std::map<int, int> held;
        int after = 0;
        for (int i = 0; i < stopAt + 30; ++i)
        {
            ph.playing = i < stopAt;
            out.clear();
            seq->processBlock (out, 1024, &ph, 0.0, false, in, nullptr);
            for (const auto meta : out)
            {
                const auto& m = meta.getMessage();
                const int key = m.getChannel() * 128 + m.getNoteNumber();
                if (m.isNoteOn())  { ++held[key]; after += i >= stopAt; }
                if (m.isNoteOff()) held[key] = juce::jmax (0, held[key] - 1);
            }
            if (ph.playing) ph.ppq += 1024.0 / 22050.0;
        }
        int hanging = 0;
        for (auto& [k, c] : held) hanging += c;
        CHECK (after == 0 && hanging == 0, "stop at buffer " + std::to_string (stopAt) + ": " + std::to_string (after)
               + " late notes, " + std::to_string (hanging) + " hanging");
    }

    // --- 40. A generated acid line plays and exports the same --------------
    for (juce::uint32 seed = 1; seed <= 6; ++seed)
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        GenSettings g; applyAcidDefaults (g); g.melRole = kRoleAcid; g.seed = seed;
        generateAct (a, g, nullptr);
        adoptGenSettings (a, g);
        CHECK (a.slideStyle == kSlideLegato, "acid: slides become overlap-only");
        checkExportMatches (*p, 4.0, "acid line");
    }

    // --- 41. Split steps: twice the steps, the same sound --------------------
    // Random Acts using everything at once, so features are also checked
    // against each other.
    int splitCount = 0;
    for (int seed = 1; seed <= 240; ++seed)
    {
        juce::Random r (seed);
        auto p = std::make_unique<Project>();
        const Mode modes[] { Mode::Mono, Mode::Poly, Mode::Drum };
        const Mode mode = modes[seed % 3];
        const int lens[] { 16, 8, 12, 7, 32, 5 };
        auto& a = soloAct (*p, mode, lens[r.nextInt (6)]);
        const int rates[] { 16, 8, 12, 24, 4 };
        a.seqRateDivision = rates[r.nextInt (5)];
        a.transportMode   = (TransportMode) r.nextInt (4);
        a.microTiming     = r.nextBool() ? r.nextFloat() : 0.0f;
        a.velocityCurve   = (VelocityCurve) r.nextInt (6);
        a.slideStyle      = r.nextInt (2);
        const int kit[] { 36, 38, 42, 46 };
        for (int s = 0; s < a.length; ++s)
        {
            if (r.nextInt (3) == 0) continue;
            auto& st = a.steps[(size_t) s];
            const int count = mode == Mode::Mono ? 1 : 1 + r.nextInt (2);
            for (int k = 0; k < count; ++k)
            {
                Note n;
                n.pitch       = mode == Mode::Drum ? kit[(r.nextInt (2) + 2 * k) % 4] : 48 + 12 * k + r.nextInt (12);
                n.velocity    = 0.2f + 0.8f * r.nextFloat();
                n.gate        = 0.1f + 0.85f * r.nextFloat();
                n.lengthSteps = mode == Mode::Drum || r.nextInt (3) ? 1 : 1 + r.nextInt (4);
                n.slide       = mode == Mode::Mono && r.nextInt (4) == 0;
                n.probability = r.nextInt (5) == 0 ? 0.5f : 1.0f;
                st.notes.push_back (n);
            }
            if (r.nextInt (4) == 0)
            {
                const int counts[] { 2, 3, 4, 6, 8 };
                st.ratchetCount = counts[r.nextInt (5)];
                st.ratchetCurve = (juce::int8) (r.nextInt (201) - 100);
                st.ratchetFade  = (juce::int8) (r.nextInt (201) - 100);
                st.ratchetPitch = (juce::int8) (r.nextInt (5) - 2);
            }
            if (r.nextInt (3) == 0) st.timingNudge = r.nextFloat() - 0.5f;
            if (r.nextInt (6) == 0) st.pLocks.push_back ({ plock_id::gate, 0.3f });
            if (r.nextInt (8) == 0) st.pLocks.push_back ({ plock_id::ratchet, 3.0f });
            const int t = r.nextInt (8);
            if (t == 0) { st.trig.type = TrigConditionType::Percent; st.trig.percent = 50.0f; }
            if (t == 1) { st.trig.type = TrigConditionType::Ratio; st.trig.ratioN = 1; st.trig.ratioM = 2; }
            if (t == 2) st.trig.type = TrigConditionType::NotFirst;
        }
        Note anchor; anchor.pitch = mode == Mode::Drum ? 36 : 48;
        if (a.steps[0].notes.empty()) a.steps[0].notes.push_back (anchor);
        a.chanceLoop = 4; a.chanceSeed = (juce::uint32) seed; a.velocityJitter = r.nextBool() ? 0.6f : 0.0f;
        if (mode != Mode::Drum)
        {
            if (r.nextInt (3) == 0) a.loops.rhythmLen = 1 + r.nextInt (a.length);
            if (r.nextInt (3) == 0) a.loops.pitchLen  = 1 + r.nextInt (a.length);
            if (r.nextInt (3) == 0) a.loops.velLen    = 1 + r.nextInt (a.length);
            a.loops.perStep = r.nextBool();
            for (int v = 0; v < 2; ++v)
                if (r.nextInt (3) == 0)
                {
                    auto& c = a.canon[(size_t) v];
                    c.on = true; c.delaySteps = r.nextInt (12); c.rateNum = 1 + r.nextInt (4); c.rateDen = 1 + r.nextInt (4);
                    c.reverse = r.nextBool(); c.invert = r.nextBool(); c.transpose = r.nextInt (9) - 4; c.channel = 2 + v;
                }
        }
        else
        {
            for (auto& lane : a.drum.lanes)
            {
                if (r.nextInt (3) == 0) lane.length = 1 + r.nextInt (a.length);
                if (r.nextInt (4) == 0) { lane.rateNum = 1 + r.nextInt (3); lane.rateDen = 1 + r.nextInt (3); }
                if (r.nextInt (4) == 0) lane.swing = r.nextFloat();
            }
        }
        if (seed % 5 == 0)
        {
            a.lfos[0].depth = 0.4f;
            a.lfos[0].internalTargetParamID = seed % 2 ? lfo_target::gate : lfo_target::velocity;
        }
        const int bs = seed % 2 ? 512 : 96;
        auto why = splitDifference (*p, 11.0, bs);
        if (why.empty() && splitBlocker (a) == nullptr) { ++splitCount; why = splitDifference (*p, 11.0, bs); if (! why.empty()) why = "second split: " + why; }
        CHECK (why.empty(), "split, seed " + std::to_string (seed) + ": " + why);
    }
    CHECK (splitCount > 50, "split: enough Acts were split twice");

    // A split Act also exports what it plays, and can take notes in between.
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        a.microTiming = 0.6f;
        for (int s = 0; s < 16; s += 2) put (a, s, 48 + s);
        put (a, 3, 70).slide = true; put (a, 4, 72);
        a.steps[6].ratchetCount = 3; a.steps[6].ratchetCurve = 50;
        a.steps[8].timingNudge = -0.45f;
        a.ccLanes[0].cc = 74; a.ccLanes[0].values[0] = 10; a.ccLanes[0].values[5] = 90;
        a.canon[0].on = true; a.canon[0].channel = 2; a.canon[0].reverse = true; a.canon[0].delaySteps = 0;
        CHECK (splitSteps (a), "splits");
        CHECK (a.length == 32 && a.seqRateDivision == 32 && a.gridSplit == 2, "32 steps of 1/32");
        CHECK (a.ccLanes[0].values[0] == 10 && a.ccLanes[0].values[10] == 90 && a.ccLanes[0].values[5] == -1, "CC values moved with their steps");
        put (a, 21, 90);
        checkExportMatches (*p, 4.0, "split Act");
        a.canon[0].on = false; a.steps[8].timingNudge = 0.0f; a.microTiming = 0.0f;
        double at = -1;
        for (const auto& n : playLive (*p, 3.9, 512)) if (n.pitch == 90) at = n.on;
        CHECK (std::abs (at - 21.0 / 8.0) < 0.001, "a note between the old steps plays between them");
    }

    // What cannot be split says why and is left alone.
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 33);
        CHECK (splitBlocker (a) != nullptr && ! splitSteps (a) && a.length == 33, "33 steps do not split");
        a.length = 16; a.seqRateDivision = 32;
        CHECK (! splitSteps (a), "1/32 does not split");
        a.seqRateDivision = 16; a.mode = Mode::Arp;
        CHECK (! splitSteps (a), "Arp does not split");
    }

    if (failures == 0) { std::cout << "all sequencer song tests passed\n"; return 0; }
    std::cout << failures << " failure(s)\n";
    return 1;
}
