// SequencerSongTests.cpp
// Drives the full Sequencer with a fake AudioPlayHead and checks Song-layer
// semantics: cell durations in Block cycles (robust across Block transport
// modes), explicit bar counts, the Song's own transport mode + loop region,
// Song-cell trig conditions with the Block counter rule, and carry-forward.
// Build with:  cmake --build build --target SequencerSongTests

#include <juce_audio_processors/juce_audio_processors.h>
#include "Sequencer.h"
#include <iostream>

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
        Project      project;
        Sequencer    seq { project };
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
    };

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

    if (failures == 0) { std::cout << "all sequencer song tests passed\n"; return 0; }
    std::cout << failures << " failure(s)\n";
    return 1;
}
