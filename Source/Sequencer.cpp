// Sequencer.cpp

#include "Sequencer.h"
#include "ChordTrack.h"
#include "KeyChange.h"
#include "ScaleUtil.h"
#include "ChordUtil.h"
#include "SeqHelpers.h"
#include "ArpHelpers.h"
#include "ActVoices.h"
#include "Develop.h"
#include <algorithm>
#include <limits>
#include <utility>

namespace gridtheory
{

Sequencer::Sequencer (Project& p) : project (p) {}

void Sequencer::prepareToPlay (double sr)
{
    sampleRate = sr;

    // Reserve once, here, so the audio thread never grows these. 64 covers
    // the worst case for both (max boundaries in a window, max chord tones
    // or arp pool entries resolved for one note).
    boundaries.reserve (256);
    playScratch.ensureSize (65536);
    resolveScratch.reserve (64);
    pendingNoteOffs.reserve (256);
    loopScratch.notes.reserve (32);
    loopScratch.pLocks.reserve (48);
    devScratch.notes.reserve (32);
    devScratch.pLocks.reserve (48);

    // reset() drops any scheduled note-offs. We have no output buffer to
    // flush them into from here, so arm the panic flag instead: the next
    // processBlock emits an all-notes-off at sample 0 before anything else.
    // Without this, a host sample-rate or buffer-size change mid-playback
    // left every sounding note hanging.
    pendingPanic.store (true);
    reset();
}

void Sequencer::reset()
{
    lastPpqPosition = -1.0;
    lastBlockStartPpq = -1.0;
    wasPlayingLastBlock = false;
    lastBlockWrappedLoop = false;

    resetPlayState();
    for (auto& a : project.acts) a.passBase = 0;
    sectionPlayed = false;
    walkPasses = 0;

    currentSamplePosition = 0;
    internalPpq = 0.0;
    midiSlaveClocks = 0;
    midiSlavePlaying = false;
    midiSlaveLastClockMs = 0.0;
    midiSlaveLastPpq = 0.0;
    wasPlayingAnySource = false;
    pendingNoteOffs.clear();
    pendingEventCount = 0;
    for (auto& w : sweeps) w.used = false;
    lastProgram.fill (-1);
    clearHeard();
    freshStart = true;

    // A transposition outlives its key, but not a fresh start: playing from
    // the same place twice has to sound the same twice.
    if (controlNote >= 0 && ! controlDown[(size_t) controlNote]) controlNote = -1;
}

Sequencer::Whereabouts Sequencer::adopt (const Sequencer& live)
{
    reset();
    pendingPanic.store (false);
    sampleRate            = live.sampleRate;
    samplesPerQuarter     = live.samplesPerQuarter;
    currentSamplePosition = live.currentSamplePosition;
    bars = live.bars;

    const int act = live.activeActIndex.load();
    editorFocusActIndex = act;
    activeActIndex      = act;
    // Only this Act runs here, so what Blocks or a key decided is an anchor.
    hasNoteAnchor = live.hasNoteAnchor || live.blocksDrive();
    noteAnchorPpq = actAnchorPpq = live.actAnchorPpq;

    random            = live.random;
    stepPrevFired     = live.stepPrevFired;
    stepPlayCount     = live.stepPlayCount;
    lanePlayCount     = live.lanePlayCount;
    trigHistoryAct    = live.trigHistoryAct;
    lanePrevFired     = live.lanePrevFired;
    onceFiredSession  = live.onceFiredSession;
    laneOnceFired     = live.laneOnceFired;
    canonPrevFired    = live.canonPrevFired;
    accumCount        = live.accumCount;
    arpFireCounter    = live.arpFireCounter;
    lastArpIdx        = live.lastArpIdx;
    heardPitch        = live.heardPitch;
    heardAny          = live.heardAny;
    lastMonoPitch     = live.lastMonoPitch;
    controlNote       = live.controlNote;
    fillActive        = live.fillActive;
    hostMods          = live.hostMods;
    hostMods.act      = -1;
    mods              = live.mods;
    fxNow = live.fxNow; fxAct = live.fxAct; fxHolds = live.fxHolds;
    fxSpeedNow = live.fxSpeedNow; fxFrom = live.fxFrom;
    holdFx[0].store (live.getHoldFx());
    lfoEngine.copyFrom (live.lfoEngine);
    lfoActIndexLast = live.lfoActIndexLast;
    ccLastRaw = live.ccLastRaw; ccLastAct = live.ccLastAct;
    freshStart    = live.freshStart;
    sectionPlayed = live.sectionPlayed;

    wasPlayingLastBlock = wasPlayingAnySource = true;
    lastPpqPosition = lastBlockStartPpq = live.lastPpqPosition;

    Whereabouts w;
    w.ppq = live.lastPpqPosition;
    w.bpm = live.lastBpm.load();
    w.actSteps = live.actStepPos.load();
    w.sampleRate = live.sampleRate;
    w.bars = live.bars;
    w.looping = live.cycleOn; w.loopFrom = live.cycleFrom; w.loopTo = live.cycleTo;
    return w;
}

void Sequencer::watchSkipped (const GridStep& step, const Act& act, int stepIdx, juce::uint32 laneMask, int sampleOffset)
{
    for (const auto& n : step.notes)
        if (noteInLaneMask (act, n, laneMask))
        {
            watch->events.push_back ({ currentSamplePosition + sampleOffset,
                                       (act.mode == Mode::Drum ? 1.0 : (double) juce::jmax (1, n.lengthSteps) * n.gate)
                                           * samplesPerQuarter * 4.0 / juce::jmax (1, act.seqRateDivision),
                                       n.velocity, stepIdx, n.pitch, n.pitch, 0, 1, false });
            if (act.mode == Mode::Arp) break;       // one trigger, however many keys stand on it
        }
}

// The section that began at the anchor ends here: remember how many times
// round it went, so an Act that develops goes on from there.
void Sequencer::bankPasses (double atPpq)
{
    if (! std::exchange (sectionPlayed, false)) return;
    auto& act = project.acts[(size_t) activeActIndex.load()];
    act.passBase += passesBegun (act, actAnchorPpq, atPpq);
}

// The host's cycle starts over. With SEQ off the position still counts from
// the top of the song, so take off what it will count again.
void Sequencer::wrapSoftly (double loopStart, double loopEnd, juce::MidiBuffer& midi)
{
    auto& act = project.acts[(size_t) activeActIndex.load()];
    const bool played = sectionPlayed;
    bankPasses (loopEnd);
    ++walkPasses;
    resetPlayState (! project.loopRestartsTrigs);
    if (played && ! blocksDrive() && &act == &project.acts[(size_t) activeActIndex.load()])
        act.passBase -= passesBegun (act, actAnchorPpq, loopStart);
    joinBlock (loopStart, midi);
}

// Playback starts at `ppq`, which need not be where a Block cell begins. Enter
// the cell that is already under way there, or the first Act would play (and
// show) until the next cell came round.
void Sequencer::joinBlock (double ppq, juce::MidiBuffer& midi)
{
    if (! blocksDrive()) return;
    const int b = activeBlockIndex.load();
    const auto& block = project.blocks[(size_t) b];
    if (block.freeze) return;
    const double cellPpq = blockCellPpq (block, bars.barPpq);
    const double at = (ppq - blockAnchorPpq) / cellPpq;
    const int last = (int) std::ceil (at - 1.0e-9) - 1;            // began before ppq
    if (last < 0) return;

    // On a cell line, the window enters that cell itself. All it needs is what
    // an empty one carries on from.
    if (at - last > 1.0 - 1.0e-9)
        if (auto walk = blockWalk; block.cells[(size_t) walk.at (block, b, walkSalt(), last + 1)].actIndex != kBlockCellEmpty) return;

    int from = -1, cellNow = 0;
    for (int raw = juce::jmax (0, last - 63); raw <= last; ++raw)
    {
        cellNow = blockWalk.at (block, b, walkSalt(), raw);
        if (block.cells[(size_t) cellNow].actIndex != kBlockCellEmpty) from = raw;
    }
    if (from >= 0) enterBlockCell (blockAnchorPpq + from * cellPpq, 0, midi);
    currentBlockCell = cellNow;
    blockWalk.raw = -1;                                            // it only looked back
}

// The step under the playhead right after a start: no step line has passed
// yet, so the walk has not published one, and the screen would show step 1
// until it did.
void Sequencer::publishJoined()
{
    if (silentCell) return;
    if (project.noteInput == Project::NoteInput::Step && ! recordArmed.load (std::memory_order_relaxed)) return;
    const auto& act = project.acts[(size_t) activeActIndex.load()];
    const int raw = (int) std::floor (actStepPos.load (std::memory_order_relaxed) + 1.0e-9);
    if (raw <= currentActRaw.load()) return;
    currentActStep = juce::jlimit (0, 63, rhythmStepAt (act, raw));
    currentActRaw  = raw;
    heardPass.store (placeAt (act, raw, 1.0).pass, std::memory_order_relaxed);
}

// The musical half of reset(): positions, anchors, trig history, LFO phase,
// Song entry. It deliberately leaves the sample clock and the scheduled
// note-offs alone, which is what lets a host cycle wrap restart the pattern
// without cutting notes that are already sounding (see processBlock).
void Sequencer::resetPlayState (bool keepTrigHistory)
{
    for (auto& c : canonStep) c.store (-1, std::memory_order_relaxed);
    // When SEQ is OFF the user expects the currently-focused Act to keep
    // playing across host loop rewinds — without this, Logic looping back
    // to bar 1 calls reset() and we'd snap activeActIndex back to 0 (Act
    // A), making the previous Act bleed back in even though the user has
    // moved on. With SEQ ON we still want the engine to pick up Act A as
    // a sensible default; the next Block-cell boundary will adjust.
    activeActIndex   = blocksDrive()
                           ? 0
                           : juce::jlimit (0, (int) project.acts.size() - 1,
                                           mods.act >= 0 ? mods.act : editorFocusActIndex);
    activeBlockIndex = currentBlockIndex;
    currentSongCell  = 0;
    currentBlockCell = 0;
    currentActStep   = 0;
    currentActRaw    = 0;
    songRawAdvance       = 0;
    songPassEnd          = -1.0;
    songCellCellsElapsed = 0;
    songCellBarsElapsed  = 0.0;
    songCellStart        = -1.0;
    walkSong             = 0;
    barSeen              = kNoBar;
    queuedAct.store (-1, std::memory_order_relaxed);
    blockAnchorPpq = bars.anchorPpq;
    actAnchorPpq   = bars.anchorPpq;
    hasNoteAnchor  = false;
    keyStepRaw     = 0;

    arpFireCounter = 0;
    lastArpIdx = 0;
    silentCell = false;
    lastMonoPitch.fill (-1);
    ccLastRaw = -1;
    ccLastAct = -1;          // forces every CC lane to re-send on the first step

    if (! keepTrigHistory)
    {
        clearStepPrevFired();
        clearStepPlayCounts();
        clearAccumulators();
        for (auto& row : onceFiredSession) row.fill (false);
        for (auto& act : laneOnceFired)
            for (auto& row : act) row.fill (false);
        blockCellPrevFired.fill (false);
        blockCellOnceFired.fill (false);
        songCellPrevFired.fill (false);
        songCellOnceFired.fill (false);

        for (auto& a : project.acts)   a.playCount = 0;
        for (auto& b : project.blocks) b.playCount = 0;
    }

    lfoEngine.resetAll();
    lfoActIndexLast = activeActIndex.load();

    // Song mode starts the song at the loop-start cell (mapped through the
    // Song's transport mode), applying its Block stamp immediately — without
    // this, cell 0's stamp only ever took effect after a full first cycle of
    // whatever Block the user happened to have selected.
    if (project.songModeEnabled)
        enterSongCell (0, bars.anchorPpq, false);
    songModeWasOn = project.songModeEnabled;
}

void Sequencer::enterSongCell (int rawCounter, double anchorPpq, bool alignToGrid)
{
    const auto& song = project.song;
    const int len = juce::jlimit (1, 64, song.length);
    const int lo  = juce::jlimit (0, len - 1, song.loopStart);
    const int hi  = juce::jlimit (lo, len - 1, song.loopEnd);

    const int idx = lo + applyTransportMode (rawCounter, hi - lo + 1, song.transportMode);
    currentSongCell = juce::jlimit (0, 63, idx);

    const auto& sc = song.cells[(size_t) currentSongCell.load()];
    const int prevBlock = activeBlockIndex.load();
    int target = prevBlock;

    if (sc.blockIndex >= 0 && sc.blockIndex < (int) project.blocks.size())
    {
        // Counter rule at Song level — evaluate against the target Block's
        // play counter as if this activation counts (mirrors Block -> Act).
        TrigEvalState st;
        st.playCount     = project.blocks[sc.blockIndex].playCount + 1;
        st.prevFired     = songCellPrevFired[(size_t) currentSongCell.load()];
        st.onceFiredEver = songCellOnceFired[(size_t) currentSongCell.load()];
        st.fillActive    = fillActive;

        bool onceUpdated = st.onceFiredEver;
        bool fires = evaluateTrig (sc.trig, st, random, onceUpdated);
        songCellOnceFired[(size_t) currentSongCell.load()] = onceUpdated;
        songCellPrevFired[(size_t) currentSongCell.load()] = fires;

        if (fires) target = sc.blockIndex;
        // Failed trig or probability roll: carry the current Block forward,
        // exactly like an empty cell.
    }

    if (target != prevBlock)
    {
        project.blocks[prevBlock].playCount = 0;   // interrupted by a different Block
        activeBlockIndex = target;
        walkSong = rawCounter;
        blockCellPrevFired.fill (false);           // fresh PREV history for the new section

        // Re-anchor both layers at the switch: the new Block starts at its
        // first cell HERE, and the stamped Act restarts at step 0 HERE —
        // positions no longer inherit the global timeline's modulo.
        const auto& tb = project.blocks[(size_t) target];
        const double cellPpq = blockCellPpq (tb, bars.barPpq);
        blockAnchorPpq = alignToGrid
            ? bars.anchorPpq + std::floor ((anchorPpq - bars.anchorPpq) / cellPpq + 1.0e-9) * cellPpq
            : anchorPpq;
        bankPasses (blockAnchorPpq);
        actAnchorPpq = blockAnchorPpq;
    }
    project.blocks[target].playCount++;            // active this Song cell (stamped OR carried)

    songCellCellsElapsed = 0;
    songCellBarsElapsed  = 0.0;
    songCellStart        = -1.0;
}

void Sequencer::maybeNoteLfoActSwitch()
{
    const int a = activeActIndex.load();
    if (a != lfoActIndexLast)
    {
        lfoEngine.noteActSwitch (project.acts[a], a);
        lfoActIndexLast = a;
    }
}

void Sequencer::allNotesOff (juce::MidiBuffer& midi)
{
    emitAllNoteOffsNow (midi, 0);
}

void Sequencer::emitAllNoteOffsNow (juce::MidiBuffer& midi, int sampleOffset)
{
    for (auto& n : pendingNoteOffs)
        midi.addEvent (juce::MidiMessage::noteOff (n.channel, n.note), sampleOffset);
    pendingNoteOffs.clear();

    // Repeats still to come belong to what is being silenced. A sweep cut
    // short would leave the synth detuned, so centre its bend.
    juce::uint32 bent = 0;
    for (int i = 0; i < pendingEventCount; ++i)
        if (pendingEvents[(size_t) i].note == -1) bent |= 1u << pendingEvents[(size_t) i].channel;
    pendingEventCount = 0;
    for (int ch = 1; ch <= 16; ++ch) settleSweeps (ch, -1, sampleOffset, midi);
    for (auto& w : sweeps) w.used = false;
    for (int ch = 1; ch <= 16; ++ch)
        if ((bent >> ch) & 1u) midi.addEvent (juce::MidiMessage::pitchWheel (ch, 8192), sampleOffset);

    for (int ch = 1; ch <= 16; ++ch)
        midi.addEvent (juce::MidiMessage::allNotesOff (ch), sampleOffset);
}

void Sequencer::forceSwitchToAct (int actIdx)
{
    if (actIdx < 0 || actIdx >= (int) project.acts.size()) return;
    queuedAct.store (-1, std::memory_order_relaxed);
    int prev = activeActIndex.load();
    if (prev != actIdx)
    {
        project.acts[prev].playCount = 0;
        clearStepPrevFired();
        clearAccumulators();
        // Flag the audio thread to flush any sounding notes from the
        // previous Act on its next pass. Without this, long-gate notes
        // keep ringing into the new Act.
        pendingPanic.store (true);
    }
    activeActIndex = actIdx;
    currentActStep = 0;
    currentActRaw  = 0;
    clearStepPlayCounts();
    arpFireCounter = 0;
    lastArpIdx = 0;
    project.acts[actIdx].playCount++;
}

void Sequencer::queueAuditionNote (int channel, int pitch, float velocity)
{
    juce::ScopedLock sl (auditionLock);
    AuditionEvent e;
    e.channel = juce::jlimit (1, 16, channel);
    e.pitch   = juce::jlimit (0, 127, pitch);
    e.velocity = juce::jlimit (0.0f, 1.0f, velocity);
    e.samplesUntilOff = (int) (sampleRate * 0.25);  // 250ms preview
    auditionPending.push_back (e);
}

void Sequencer::absorbInputMidi (const juce::MidiBuffer& input)
{
    const auto& act = project.acts[activeActIndex.load()];
    const int filterCh = project.arpInputChannel;   // 0 = omni
    const bool keysAreControl = project.noteInput == Project::NoteInput::ChooseAct
                             || project.noteInput == Project::NoteInput::Step;
    for (const auto meta : input)
    {
        const auto& m = meta.getMessage();
        if (m.isNoteOn()) keysHeard.fetch_or (1u << (m.getNoteNumber() % 12), std::memory_order_relaxed);

        // MIDI-learn capture: first CC received while learn mode is on
        // becomes the Act-selector controller. Off-thread write here is fine
        // under the state spinlock held by processBlock.
        if (m.isController() && project.learnNextCC)
        {
            project.ccForActSelect        = m.getControllerNumber();
            project.ccChannelForActSelect = m.getChannel();
            project.learnNextCC           = false;
        }

        // Mapped CC: select an Act.
        if (m.isController()
            && project.ccForActSelect >= 0
            && m.getControllerNumber() == project.ccForActSelect
            && (project.ccChannelForActSelect == 0
                || m.getChannel() == project.ccChannelForActSelect))
        {
            int v = juce::jlimit (0, 127, m.getControllerValue());
            int actIdx = (v * (int) project.acts.size()) / 128;
            forceSwitchToAct (actIdx);
        }

        // Channel filter applies to note absorption for the Arp held chord.
        if (filterCh > 0 && m.getChannel() != filterCh) continue;

        if (m.isNoteOn())
        {
            if (act.mode == Mode::Arp && ! keysAreControl)
                heldChord.noteOn (m.getNoteNumber());
        }
        else if (m.isNoteOff())
        {
            if (act.mode == Mode::Arp)
                heldChord.noteOff (m.getNoteNumber());
        }
    }
}

// Everything in the input that is not the sequencer's business goes on to the
// instrument: wheel, bend, pedal, aftertouch, program changes, and the notes
// themselves when asked. Runs before anything is generated, so a program
// change lands ahead of a note at the same sample.
void Sequencer::passThroughInput (const juce::MidiBuffer& input, juce::MidiBuffer& output,
                                  int numSamples, bool globalMute)
{
    const int filterCh = project.arpInputChannel;
    // Armed, the recorder echoes notes itself; in Arp they are the chord.
    const bool notes = project.noteInput == Project::NoteInput::PlayThrough && ! globalMute
                    && ! recordArmed.load (std::memory_order_relaxed)
                    && project.acts[(size_t) activeActIndex.load()].mode != Mode::Arp;
    for (const auto meta : input)
    {
        const auto m = meta.getMessage();
        const int at = juce::jlimit (0, juce::jmax (0, numSamples - 1), meta.samplePosition);
        const int ch = m.getChannel();
        if (ch < 1) continue;                      // clock, start / stop, sysex

        if (m.isNoteOnOrOff())
        {
            auto& down = throughDown[(size_t) ch][(size_t) m.getNoteNumber()];
            // A note that was let through is always let go, whatever has
            // been switched since.
            if (m.isNoteOn()) { if (! notes || (filterCh > 0 && ch != filterCh)) continue; }
            else if (! down) continue;
            down = m.isNoteOn();
            output.addEvent (m, at);
            continue;
        }

        if (m.isController())
        {
            const int cc = m.getControllerNumber();
            if (cc == project.ccForActSelect
                && (project.ccChannelForActSelect == 0 || ch == project.ccChannelForActSelect))
                continue;                          // that one picks Acts
            // All-notes-off and friends would cut the pattern's own notes.
            if (cc == 120 || cc >= 123)
            {
                controlDown.fill (false);
                for (size_t n = 0; n < 128; ++n)
                    if (throughDown[(size_t) ch][n])
                    {
                        throughDown[(size_t) ch][n] = false;
                        output.addEvent (juce::MidiMessage::noteOff (ch, (int) n), at);
                    }
                continue;
            }
        }
        output.addEvent (m, at);
    }
}

void Sequencer::clearControlState()
{
    controlDown.fill (false);
    controlNote       = -1;
    keyVelocityScale  = 1.0f;
    keyStepRaw        = 0;
    hasNoteAnchor     = false;
}

void Sequencer::collectControlEvents (const juce::MidiBuffer& input, int numSamples)
{
    controlCount = controlNext = 0;
    controlNoteOffset = -1;
    if (project.noteInput < Project::NoteInput::Transpose
        || recordArmed.load (std::memory_order_relaxed))
    {
        clearControlState();
        return;
    }
    const int filterCh = project.arpInputChannel;
    for (const auto meta : input)
    {
        const auto m = meta.getMessage();
        if (! m.isNoteOnOrOff() || (filterCh > 0 && m.getChannel() != filterCh)) continue;
        if (controlCount >= (int) controlEvents.size()) break;
        controlEvents[(size_t) controlCount++] =
            { juce::jlimit (0, juce::jmax (0, numSamples - 1), meta.samplePosition),
              m.getNoteNumber(), m.getFloatVelocity(), m.isNoteOn() };
    }
}

int Sequencer::inputSemis (const Act& act) const
{
    if (project.noteInput != Project::NoteInput::Transpose || controlNote < 0 || act.mode == Mode::Arp) return 0;
    return controlNote - 60;
}

int Sequencer::inputDegrees (const Act& act) const
{
    if (project.noteInput != Project::NoteInput::TransposeInKey || controlNote < 0 || act.mode == Mode::Arp) return 0;
    const int key  = ((act.key % 12) + 12) % 12;
    const int home = 60 + (key > 6 ? key - 12 : key);
    return rowForPitch (act.scale, act.key, controlNote, 0) - rowForPitch (act.scale, act.key, home, 0);
}

// Step 1 at the grid line nearest the key, so a key played a little late
// still leaves the pattern on the host's grid.
void Sequencer::restartActAt (double atPpq, double stretchStart, int sampleOffset,
                              bool globalMute, juce::MidiBuffer& midi)
{
    auto& act = project.acts[(size_t) activeActIndex.load()];
    const double stepPpq = 4.0 / (double) juce::jmax (1, act.seqRateDivision);
    const double line = bars.anchorPpq
                      + std::round ((atPpq - bars.anchorPpq) / stepPpq) * stepPpq;
    bankPasses (line);
    actAnchorPpq  = line;
    noteAnchorPpq = line;
    hasNoteAnchor = true;
    silentCell    = false;
    currentActStep = 0;
    currentActRaw  = 0;
    ccLastRaw      = -1;
    clearStepPrevFired();
    clearStepPlayCounts();
    clearAccumulators();
    arpFireCounter = 0;
    lastArpIdx     = 0;
    freshStart     = true;

    // The line has gone by: play step 1 now, the walk carries on from step 2.
    if (line < stretchStart && ! globalMute)
    {
        fireBoundaryPpq = line;
        fireLead        = 0.0;
        fireBaseSample  = currentSamplePosition + sampleOffset;
        LaneClock clocks[kMaxDrumLanes + 1];
        const int n = actLaneClocks (act, clocks);
        sectionPlayed = true;
        for (int i = 0; i < n; ++i)
            onActStepAdvance (0, kAllLanesMask, clocks[i], sampleOffset, midi);
    }
}

void Sequencer::playNextKeyStep (int sampleOffset, juce::MidiBuffer& midi)
{
    const int actIdx = activeActIndex.load();
    auto& act = project.acts[(size_t) actIdx];
    if (keyStepAct != actIdx) { keyStepAct = actIdx; keyStepRaw = 0; }

    LaneStepGroup groups[kMaxDrumLanes + 1];
    for (int tries = 0; tries < 256; ++tries)
    {
        const int raw = keyStepRaw++;
        bool sounds = false;
        if (loopsActive (act))
        {
            const auto pos = rhythmPosAt (act, raw);
            sounds = pos.offset == 0 && stepIsOnset (act.steps[(size_t) juce::jlimit (0, 63, pos.step)]);
        }
        else
        {
            const int n = laneStepGroups (act, raw, groups, LaneClock{});
            for (int i = 0; i < n && ! sounds; ++i)
            {
                const auto& s = act.steps[(size_t) juce::jlimit (0, 63, groups[i].stepIdx)];
                if (s.muted) continue;
                for (const auto& note : s.notes)
                    if (noteInLaneMask (act, note, groups[i].laneMask)) { sounds = true; break; }
            }
        }
        if (! sounds) continue;
        // Keys come when they come: "the step before" is counted in steps.
        fireLead       = 0.0;
        fireBaseSample = (int64_t) std::llround (raw * samplesPerQuarter * 4.0 / juce::jmax (1, act.seqRateDivision));
        onActStepAdvance (raw, kAllLanesMask, LaneClock{}, sampleOffset, midi);
        return;
    }
}

void Sequencer::applyControlEvent (const ControlEvent& e, double atPpq, double stretchStart,
                                   bool playing, bool globalMute, juce::MidiBuffer& midi)
{
    controlDown[(size_t) e.pitch] = e.on;
    if (! e.on) return;

    switch (project.noteInput)
    {
        case Project::NoteInput::Transpose:
        case Project::NoteInput::TransposeInKey:
            // The latest key wins; of a chord, its lowest note.
            if (controlNoteOffset == e.offset && controlNote >= 0 && controlNote < e.pitch) return;
            controlNote       = e.pitch;
            controlNoteOffset = e.offset;
            return;

        case Project::NoteInput::ChooseAct:
        {
            const int target = e.pitch - 36;
            if (target < 0 || target >= (int) project.acts.size()) return;
            if (target != activeActIndex.load())
            {
                emitScheduledNoteOffs (e.offset, midi);
                forceSwitchToAct (target);
                // Silence the old Act here rather than at the next block,
                // which would cut the new one's first note.
                if (pendingPanic.exchange (false)) emitAllNoteOffsNow (midi, e.offset);
            }
            if (playing) restartActAt (atPpq, stretchStart, e.offset, globalMute, midi);
            return;
        }

        case Project::NoteInput::Restart:
            if (playing) restartActAt (atPpq, stretchStart, e.offset, globalMute, midi);
            return;

        case Project::NoteInput::Step:
            if (! playing || globalMute) return;
            emitScheduledNoteOffs (e.offset, midi);
            fireBoundaryPpq  = atPpq;
            // Velocity 100 plays the step as written, harder and softer follow.
            keyVelocityScale = e.velocity * 127.0f / 100.0f;
            playNextKeyStep (e.offset, midi);
            keyVelocityScale = 1.0f;
            return;

        case Project::NoteInput::Ignore:
        case Project::NoteInput::PlayThrough:
            return;
    }
}

void Sequencer::renderStretch (double windowStart, double windowEnd, double ppqPosition,
                               double bpm, int numSamples, bool globalMute, bool endsAtWrap,
                               juce::MidiBuffer& outputMidi, juce::MidiBuffer* externalOnlyMidi)
{
    // A key acts from 2 ms before itself, so one that sits on a step (give or
    // take the host's rounding) governs that step.
    const double tol = 0.002 * sampleRate / samplesPerQuarter;
    double from = windowStart;
    while (controlNext < controlCount)
    {
        const auto e = controlEvents[(size_t) controlNext];
        const double at = ppqPosition + (double) e.offset / samplesPerQuarter;
        if (endsAtWrap && at >= windowEnd - tol) break;
        const double cut = juce::jmin (windowEnd, juce::jmax (from, at - tol));
        if (cut > from)
        {
            renderWindow (from, cut, ppqPosition, bpm, numSamples, globalMute,
                          outputMidi, externalOnlyMidi);
            from = cut;
        }
        applyControlEvent (e, at, from, true, globalMute, outputMidi);
        ++controlNext;
    }
    renderWindow (from, windowEnd, ppqPosition, bpm, numSamples, globalMute,
                  outputMidi, externalOnlyMidi);
}

void Sequencer::drainAuditionQueue (juce::MidiBuffer& output, int numSamples)
{
    juce::ScopedLock sl (auditionLock);
    for (auto& ev : auditionPending)
    {
        int vel = juce::jlimit (1, 127, (int) std::round (ev.velocity * 127.0f));
        output.addEvent (juce::MidiMessage::noteOn (ev.channel, ev.pitch, (juce::uint8) vel), 0);
        int64_t offTs = currentSamplePosition + ev.samplesUntilOff;
        pendingNoteOffs.push_back ({ offTs, ev.channel, ev.pitch, false });
    }
    auditionPending.clear();
    juce::ignoreUnused (numSamples);
}

void Sequencer::processBlock (juce::MidiBuffer& outputMidi,
                              int numSamples,
                              juce::AudioPlayHead* playHead,
                              double hostBPMFallback,
                              bool globalMute,
                              const juce::MidiBuffer& inputMidi,
                              juce::MidiBuffer* externalOnlyMidi)
{
    // Published for fireStep/emitNote so they can clamp sub-step event
    // offsets to this block rather than emitting past its end.
    currentBlockNumSamples = juce::jmax (0, numSamples);

    absorbInputMidi (inputMidi);
    passThroughInput (inputMidi, outputMidi, numSamples, globalMute);
    collectControlEvents (inputMidi, numSamples);
    drainAuditionQueue (outputMidi, numSamples);

    // Recording capture (see RecordEvent). Leftovers from a block that
    // returned early go out as step input first.
    recFlushAsStepInput();
    if (recordArmed.load (std::memory_order_relaxed))
    {
        const int filterCh = project.arpInputChannel;   // 0 = omni
        for (const auto meta : inputMidi)
        {
            const auto& m = meta.getMessage();
            if (! (m.isNoteOn() || m.isNoteOff())) continue;
            if (filterCh > 0 && m.getChannel() != filterCh) continue;
            // Thru while armed, so you hear what you play (the plugin
            // otherwise swallows its input). Arp mode already turns held
            // keys into the arp, so it gets no extra copy.
            if (project.acts[(size_t) activeActIndex.load()].mode != Mode::Arp && ! globalMute)
                outputMidi.addEvent (m, juce::jlimit (0, juce::jmax (0, numSamples - 1), meta.samplePosition));
            if (recPendingCount >= (int) recPending.size()) continue;
            recPending[(size_t) recPendingCount++] = { meta.samplePosition, m.getNoteNumber(),
                                                       m.getFloatVelocity(), m.isNoteOn() };
        }
    }

    // The pattern itself, into its own buffer: what lands there is what the
    // capture log remembers.
    const bool wasPlaying = wasPlayingLastBlock;
    const double barBefore = bars.barPpq;
    playScratch.clear();
    freshBlock = false;
    playBlock (playScratch, numSamples, playHead, hostBPMFallback, globalMute, inputMidi, externalOnlyMidi);
    if (wasPlayingLastBlock)
    {
        const double phase = blockPpq - bars.anchorPpq - std::floor ((blockPpq - bars.anchorPpq) / bars.barPpq) * bars.barPpq;
        const double bpm   = lastBpm.load (std::memory_order_relaxed);
        if (freshBlock || ! wasPlaying || std::abs (barBefore - bars.barPpq) > 1.0e-9) played.begin (phase, bars, bpm);
        else played.correct (phase);
        played.add (playScratch, 1.0 / samplesPerQuarter);
        played.advance (numSamples / samplesPerQuarter, bpm);
    }
    else if (wasPlaying)
    {
        played.add (playScratch, 1.0 / samplesPerQuarter);
        played.stop();
    }
    outputMidi.addEvents (playScratch, 0, -1, 0);
}

void Sequencer::playBlock (juce::MidiBuffer& outputMidi, int numSamples, juce::AudioPlayHead* playHead,
                           double hostBPMFallback, bool globalMute, const juce::MidiBuffer& inputMidi,
                           juce::MidiBuffer* externalOnlyMidi)
{
    // Force-switch panic: the UI thread asked us to drop any sounding notes
    // because the user just switched Acts via SEQ-OFF / Acts panel. Emit
    // note-offs at sample 0 so the previous Act stops cleanly before the
    // new one's first step boundary fires later in this block.
    if (pendingPanic.exchange (false))
        emitAllNoteOffsNow (outputMidi, 0);

    // Muted mid-ratchet: the rest of the repeats stay silent too (bends still
    // finish, so nothing is left detuned).
    if (globalMute)
    {
        int keep = 0;
        for (int i = 0; i < pendingEventCount; ++i)
            if (pendingEvents[(size_t) i].note < 0)
                pendingEvents[(size_t) keep++] = pendingEvents[(size_t) i];
        pendingEventCount = keep;
    }

    if (! (sampleRate > 1.0)) sampleRate = 44100.0;

    // --- Resolve clock source into (ppqPosition, bpm, isPlaying) -----------
    double ppqPosition = 0.0;
    double bpm         = 120.0;
    bool   isPlaying   = false;
    bool   hostLooping = false;          // host cycle (Logic's yellow bar) on
    double hostLoopStart = 0.0, hostLoopEnd = 0.0;
    auto   clockSrc    = project.clockSource;
    BarGrid grid;                        // 4/4 unless the host says otherwise

    if (clockSrc == Project::ClockSource::HostSync)
    {
        if (playHead == nullptr) { emitScheduledNoteOffs (numSamples, outputMidi);
                                   currentSamplePosition += numSamples; return; }
        auto posOpt = playHead->getPosition();
        if (! posOpt.hasValue())  { emitScheduledNoteOffs (numSamples, outputMidi);
                                    currentSamplePosition += numSamples; return; }
        const auto& pos = *posOpt;
        isPlaying   = pos.getIsPlaying();
        ppqPosition = pos.getPpqPosition().orFallback (0.0);
        if (pos.getIsLooping())
            if (auto lp = pos.getLoopPoints())
                if (lp->ppqEnd - lp->ppqStart > 1.0e-3)
                {
                    hostLooping   = true;
                    hostLoopStart = lp->ppqStart;
                    hostLoopEnd   = lp->ppqEnd;
                }
        if (auto ts = pos.getTimeSignature())
        {
            const auto barStart = pos.getPpqPositionOfLastBarStart();
            grid = barStart.hasValue() ? barGridFor (ts->numerator, ts->denominator, *barStart, ppqPosition)
                                       : barGridFor (ts->numerator, ts->denominator);
        }
        bpm         = pos.getBpm().orFallback (hostBPMFallback > 0 ? hostBPMFallback : 120.0);
    }
    else if (clockSrc == Project::ClockSource::Internal)
    {
        // Internal clock — always playing at project.internalBPM. ppq advances
        // sample-accurately per block.
        bpm         = juce::jlimit (20.0f, 300.0f, project.internalBPM);
        isPlaying   = true;
        ppqPosition = internalPpq;
        internalPpq += ((double) numSamples / sampleRate) * (bpm / 60.0);
    }
    else // MidiSlave
    {
        // MIDI slave — count incoming 0xF8 clocks, react to Start/Stop.
        // 24 clocks = 1 quarter note. BPM derived from inter-clock timing.
        double nowMs = juce::Time::getMillisecondCounterHiRes();
        for (const auto meta : inputMidi)
        {
            const auto& m = meta.getMessage();
            if (m.isMidiClock())
            {
                midiSlaveClocks++;
                if (midiSlaveLastClockMs > 0.0)
                {
                    double dtMs = nowMs - midiSlaveLastClockMs;
                    if (dtMs > 1.0 && dtMs < 200.0)
                    {
                        double estBpm = 60000.0 / (dtMs * 24.0);
                        midiSlaveBpmEstimate =
                            0.85 * midiSlaveBpmEstimate + 0.15 * estBpm;
                    }
                }
                midiSlaveLastClockMs = nowMs;
            }
            else if (m.isMidiStart())     { midiSlavePlaying = true;  midiSlaveClocks = 0; internalPpq = 0.0; }
            else if (m.isMidiStop())      { midiSlavePlaying = false; }
            else if (m.isMidiContinue())  { midiSlavePlaying = true; }
        }
        bpm         = juce::jlimit (20.0, 300.0, midiSlaveBpmEstimate);
        isPlaying   = midiSlavePlaying;
        ppqPosition = (double) midiSlaveClocks / 24.0;
    }

    cycleOn = hostLooping; cycleFrom = hostLoopStart; cycleTo = hostLoopEnd;
    bars = grid;
    tsNum.store (grid.num, std::memory_order_relaxed);
    tsDen.store (grid.den, std::memory_order_relaxed);

    if (! isPlaying)
    {
        while (controlNext < controlCount)
            applyControlEvent (controlEvents[(size_t) controlNext++], 0.0, 0.0, false, globalMute, outputMidi);
        if (wasPlayingLastBlock)
        {
            emitAllNoteOffsNow (outputMidi, 0);
            if (externalOnlyMidi != nullptr)
                externalOnlyMidi->addEvent (juce::MidiMessage::midiStop(), 0);
        }
        wasPlayingLastBlock = false;
        wasPlayingAnySource = false;
        if (const int q = queuedAct.load(); q >= 0) forceSwitchToAct (q);     // nothing to wait for
        if (! doMutesWait()) landMutes();
        syncHoldFx (lastPpqPosition);
        recFlushAsStepInput();
        emitScheduledNoteOffs (numSamples, outputMidi);
        currentSamplePosition += numSamples;
        return;
    }
    wasPlayingAnySource = true;

    if (! (bpm > 1.0)) bpm = 120.0;
    lastBpm.store (bpm, std::memory_order_relaxed);

    // Rewind detection compares against the previous block's START position:
    // comparing against the previous window END misfires when ppq is coarser
    // than the buffer (MIDI-slave clock-quantised positions freeze between
    // 0xF8s) or when the host tempo ramps down sharply.
    //
    // A host CYCLE wrap is not a rewind. Two shapes, both seamless:
    //  - the previous buffer straddled the cycle end and we already wrapped
    //    inside it (lastBlockWrappedLoop), so this buffer simply continues
    //    from where that one left off;
    //  - the host split its buffers exactly at the cycle end, so this buffer
    //    starts at the cycle start: restart the pattern now, but softly.
    // Either way nothing is flushed: the old path sent all-notes-off and
    // dropped every scheduled note-off, which chopped the downbeat note that
    // had just started at the loop point (and anything else sounding) on
    // every single pass of the cycle.
    constexpr double kWrapTol = 0.1;   // ppq slack between our estimate and the host
    const bool loopWrapContinuing = hostLooping && wasPlayingLastBlock
                                 && lastBlockWrappedLoop && lastPpqPosition >= 0.0
                                 && std::abs (ppqPosition - lastPpqPosition) < kWrapTol;
    const bool loopWrapAtEdge = hostLooping && wasPlayingLastBlock && ! loopWrapContinuing
                             && lastPpqPosition >= 0.0
                             && std::abs (lastPpqPosition - hostLoopEnd) < kWrapTol
                             && std::abs (ppqPosition - hostLoopStart) < kWrapTol;
    lastBlockWrappedLoop = false;

    bool rewoundOrRestarted = (! wasPlayingLastBlock)
                           || (! loopWrapContinuing && ! loopWrapAtEdge
                               && ppqPosition < lastBlockStartPpq - 0.01);
    if (loopWrapAtEdge)
        wrapSoftly (hostLoopStart, hostLoopEnd, outputMidi);
    if (rewoundOrRestarted)
    {
        // Flush anything still sounding BEFORE reset() throws its scheduled
        // note-offs away. reset() ends with pendingNoteOffs.clear(), and this
        // path runs while isPlaying is still true, so the transport-stop
        // all-notes-off never fires. A Logic cycle looping back to bar 1
        // therefore left any note whose gate straddled the loop point ringing
        // for the whole next pass, clearable only by a transport stop, a
        // panic, a blank cell or an Act switch. Auditioned notes queued
        // earlier in this same block were losing their offs the same way.
        emitAllNoteOffsNow (outputMidi, 0);
        reset();
        freshBlock = true;
    }
    lastBlockStartPpq = ppqPosition;
    blockPpq = ppqPosition;

    // Song mode toggled ON mid-play (no restart, so reset() didn't run):
    // enter the loop-start cell now so its Block stamp and counter seeding
    // apply immediately instead of silently starting from cell 1 later.
    // alignToGrid floors the anchor onto the stamped Block's cell grid so
    // the restarted section stays bar-aligned with the host.
    if (songModeEnabled && ! songModeWasOn)
    {
        songRawAdvance = 0;
        enterSongCell (0, ppqPosition, true);
    }
    songModeWasOn = songModeEnabled;

    // Anchors only mean something while the layer above drives playback.
    // Outside Song mode the Block grid is the global timeline; with SEQ off
    // the Act grid is too (the old behaviour — user edits loop in place).
    // (Both count from the host's bar lines, which is ppq 0 unless the time
    // signature changed on the way here.)
    if (! songModeEnabled)
        blockAnchorPpq = bars.anchorPpq;
    if (! blocksDrive())
    {
        blockAnchorPpq = bars.anchorPpq;
        actAnchorPpq   = hasNoteAnchor ? noteAnchorPpq : bars.anchorPpq;
        silentCell     = false;          // a blank cell only means something to Blocks
    }

    samplesPerQuarter = sampleRate * 60.0 / bpm;
    if (rewoundOrRestarted) joinBlock (ppqPosition, outputMidi);

    // Scan window. During CONTINUOUS playback the left edge is carried over
    // from the previous window's end, so consecutive windows tile the
    // timeline exactly even when the host-reported ppq jitters against our
    // bpm-derived estimate (host jitter / tempo ramps would otherwise
    // double-fire a boundary near a buffer edge, or drop one into the gap),
    // and even when ppq is frozen between MIDI-slave clocks (a re-scanned
    // identical window would re-fire the same boundary every buffer).
    // max() keeps the window empty instead of regressing when the host
    // advanced less than the previous estimate.
    double windowStart = ppqPosition;
    double windowEnd   = ppqPosition + ((double) numSamples / samplesPerQuarter);
    if (! rewoundOrRestarted && ! loopWrapAtEdge && lastPpqPosition >= 0.0
        && std::abs (ppqPosition - lastPpqPosition) < 1.0)
    {
        windowStart = lastPpqPosition;
        windowEnd   = juce::jmax (windowStart, windowEnd);
    }

    // A host that splits at the cycle end accumulates its position in
    // floating point, so the wrapped buffer can report a hair AFTER the cycle
    // start. The inclusive-left window would then skip the boundary sitting
    // exactly on it: the downbeat of every restarted pass. Start the window
    // at the cycle start (offsets clamp to sample 0).
    if (loopWrapAtEdge && windowStart > hostLoopStart)
        windowStart = hostLoopStart;

    // The mirror image: the buffer that ends at the cycle end can overshoot
    // it by rounding error and pull the NEXT pass's first boundary (which
    // sits exactly on the cycle end) into this pass, a sample early and with
    // this pass's trig counters. Trim the window back to the cycle end.
    // Nothing is lost if the host plays on instead: the next window starts
    // here and is inclusive on the left.
    if (hostLooping && windowStart < hostLoopEnd && windowEnd > hostLoopEnd
        && windowEnd <= hostLoopEnd + 1.0e-9)
        windowEnd = hostLoopEnd;

    // Notes steering the pattern can reach us a sample or two after the step
    // they belong to: Logic's reported position runs slightly ahead of where
    // it puts a region's notes. When that step is the last thing in a buffer,
    // its note opens the next one, and the step would already have played the
    // old way. So leave the last 0.25 ms for the next buffer, where the step
    // plays at sample 0. Not when the buffer stops at the cycle end: the next
    // pass starts its own window and would never come back for it.
    const double keyMargin = awaitsKeys() ? 0.00025 * sampleRate / samplesPerQuarter : 0.0;
    if (keyMargin > 0.0 && ! (hostLooping && windowStart < hostLoopEnd && windowEnd >= hostLoopEnd - keyMargin))
        windowEnd = juce::jmax (windowStart, windowEnd - keyMargin);

    // Host cycle wrapping INSIDE this buffer (Logic does not split buffers
    // at the cycle end): render up to the cycle end, restart the pattern
    // softly, then render the remainder from the cycle start, with sample
    // offsets continuing where the first part stopped.
    if (hostLooping && windowStart < hostLoopEnd - 1.0e-9 && windowEnd > hostLoopEnd + 1.0e-9)
    {
        const double overflow = juce::jmin (windowEnd - hostLoopEnd,
                                            hostLoopEnd - hostLoopStart);
        renderStretch (windowStart, hostLoopEnd, ppqPosition, bpm,
                       numSamples, globalMute, true, outputMidi, externalOnlyMidi);
        wrapSoftly (hostLoopStart, hostLoopEnd, outputMidi);
        const double origin2 = hostLoopStart - (hostLoopEnd - ppqPosition);
        windowEnd = hostLoopStart + juce::jmax (0.0, overflow - keyMargin);
        renderStretch (hostLoopStart, windowEnd, origin2, bpm,
                       numSamples, globalMute, false, outputMidi, externalOnlyMidi);
        lastBlockWrappedLoop = true;
    }
    else
    {
        renderStretch (windowStart, windowEnd, ppqPosition, bpm,
                       numSamples, globalMute, false, outputMidi, externalOnlyMidi);
    }
    if (rewoundOrRestarted || loopWrapAtEdge || lastBlockWrappedLoop) publishJoined();

    // Transport edge: emit MIDI Start when we first report "playing".
    if (externalOnlyMidi != nullptr && ! wasPlayingLastBlock)
        externalOnlyMidi->addEvent (juce::MidiMessage::midiStart(), 0);

    emitScheduledNoteOffs (numSamples, outputMidi);

    wasPlayingLastBlock = true;
    lastPpqPosition = windowEnd;
    currentSamplePosition += numSamples;
}

// Boundary walk + execution + LFO advance + UI publish + MIDI clock for ONE
// contiguous stretch of the timeline [windowStart, windowEnd). Sample offsets
// are (ppq - ppqPosition) * samplesPerQuarter, so a stretch rendered after a
// host cycle wrap passes a shifted origin to keep its events in order after
// the first stretch's.
void Sequencer::renderWindow (double windowStart, double windowEnd, double ppqPosition,
                              double bpm, int numSamples, bool globalMute,
                              juce::MidiBuffer& outputMidi, juce::MidiBuffer* externalOnlyMidi)
{
    // Which Block is active? In Song mode, the Song layer owns it. Otherwise use user-selected.
    int blockIdxNow = songModeEnabled ? activeBlockIndex.load() : currentBlockIndex;
    auto& block = project.blocks[blockIdxNow];
    activeBlockIndex = blockIdxNow;

    juce::ignoreUnused (block);

    // Boundaries carry the EFFECTIVE fire time (swing, nudge and grace notes
    // applied) plus the straight-grid base ppq and the raw step.
    //
    // The window is inclusive-left [windowStart, windowEnd): consecutive
    // audio blocks tile the timeline exactly, so a boundary landing exactly
    // on a block edge fires once (the old strictly-after scan needed a
    // restart special-case AND silently dropped swung notes whose shifted
    // time fell past the window end; they were never rescanned).
    // `boundaries` is a member (see Sequencer.h): clear() keeps the capacity,
    // so after the first few blocks this stops allocating entirely.
    //
    // The window is cut at every Block cell. A cell can switch the Act or
    // restart it, so the steps after it are only looked up once it has been
    // entered.

    // Keys walk the steps themselves: no clock then.
    const bool keysStep = project.noteInput == Project::NoteInput::Step
                       && ! recordArmed.load (std::memory_order_relaxed);


    // Finds the steps of `act` counted from `anchor` whose base lies in
    // [baseFrom, baseTo) and that start playing inside [from, to).
    auto scan = [&] (const Act& act, double anchor, double baseFrom, double baseTo,
                     double from, double to, bool fresh)
    {
        const double actStepPpq = 4.0 / (double) juce::jmax (1, act.seqRateDivision) / fxSpeedNow;
        anchor = warpedAnchor (anchor);
        const float  cellSwing  = cellLocks().swing;
        // A step can play up to half an original step late, or a whole one
        // early (nudge and grace notes together).
        const double reach = gridSplitOf (act);

        auto push = [&] (double base, double main, double lead, int raw,
                         juce::uint32 mask, LaneClock clk, int voice)
        {
            if (base < baseFrom - 1.0e-9 || base >= baseTo - 1.0e-9) return;
            double eff = main - lead;
            if (fresh && eff < from && base >= from - 1.0e-9)
            {
                eff  = from;
                lead = juce::jmax (0.0, main - from);
            }
            if (eff >= from && eff < to)
                boundaries.push_back ({ eff, base, lead, raw, mask, clk, voice });
        };

        // Per-lane rate: each distinct lane clock gets its own walk on its own
        // step grid (lane step = Act step * den / num), from the same anchor
        // so a retrigger restarts every clock together. Swing and nudge are
        // measured in the clock's own step. An Act with no lane rates has
        // only the unity clock.
        LaneClock clocks[kMaxDrumLanes + 1];
        const int nClocks = actLaneClocks (act, clocks);
        // Polymeter: lanes on different steps at the same raw counter get one
        // boundary each, because each step carries its own timing nudge.
        LaneStepGroup groups[kMaxDrumLanes + 1];
        for (int ci = 0; ci < nClocks; ++ci)
        {
            const LaneClock clk = clocks[ci];
            const double stepPpq = actStepPpq * clk.actStepsPerLaneStep();
            const int rawLo = juce::jmax (0, (int) std::ceil  ((from - anchor - reach * stepPpq) / stepPpq - 1.0e-9));
            const int rawHi = (int) std::floor ((to - anchor + reach * stepPpq) / stepPpq + 1.0e-9);
            for (int raw = rawLo; raw <= rawHi; ++raw)
            {
                const double base = anchor + (double) raw * stepPpq;
                const int nGroups = laneStepGroups (act, raw, groups, clk);
                for (int gi = 0; gi < nGroups; ++gi)
                {
                    // Swing per group: lanes with their own swing are
                    // grouped apart (see laneStepGroups).
                    const int stepIdx = groups[gi].stepIdx;
                    push (base,
                          base + actSwingPpq (act, raw, stepPpq, modSwing (act, groups[gi].swing, mods.swing, cellSwing))
                               + stepNudge (act, stepIdx) * stepPpq,
                          ornamentLead (act, stepIdx) * stepPpq, raw, groups[gi].laneMask, clk, -1);
                }
            }
        }

        // Canon voices: one more walk each, on its own clock, starting
        // delaySteps after the lead. Boundaries from the section start onwards
        // are scanned even while the voice is still waiting: onCanonVoice
        // decides whether it has entered yet.
        if (! canonActive (act)) return;
        for (int vi = 0; vi < kNumCanonVoices; ++vi)
        {
            const auto& v = act.canon[(size_t) vi];
            if (! v.on) continue;
            const LaneClock clk = canonRate (v);
            const double stepPpq = actStepPpq * clk.actStepsPerLaneStep();
            const double start   = anchor + canonDelayPpq (v, actStepPpq);
            const int rawLo = (int) std::ceil  ((from - start - reach * stepPpq) / stepPpq - 1.0e-9);
            const int rawHi = (int) std::floor ((to - start + reach * stepPpq) / stepPpq + 1.0e-9);
            for (int raw = rawLo; raw <= rawHi; ++raw)
            {
                const double base = start + (double) raw * stepPpq;
                if (base < anchor - 1.0e-6) continue;
                const auto pos = rhythmPosAt (act, canonWrapRaw (act, raw), v.reverse);
                if (pos.offset > 0) continue;
                push (base,
                      base + actSwingPpq (act, raw, stepPpq, modSwing (act, juce::jlimit (0.0f, 1.0f, act.microTiming), mods.swing, cellSwing))
                           + stepNudge (act, pos.step) * stepPpq,
                      ornamentLead (act, pos.step) * stepPpq, raw, kAllLanesMask, clk, vi);
            }
        }
    };

    // LFO advance is interleaved with the boundary walk so CC output stays
    // sample-ordered with the note stream and step fires read LFO values
    // sampled at their own boundary (not one block stale). The cursor tracks
    // how far through the block the active Act's LFOs have advanced.
    double lfoCursorPpq = windowStart;
    auto advanceLfoTo = [&] (double toPpq, int sampleOffset)
    {
        const double d = toPpq - lfoCursorPpq;
        if (d <= 0.0) return;
        const int a = activeActIndex.load();
        lfoEngine.advance (project.acts[a], a,
                           d, d * 60.0 / bpm,
                           outputMidi, sampleOffset);
        lfoCursorPpq = toPpq;
    };

    // Catch Act switches that happened outside the boundary walk (UI focus
    // change with SEQ off, CC-driven Act select, state reload).
    maybeNoteLfoActSwitch();

    // Sample offsets are clamped inside the buffer. jmax on the upper bound: a
    // zero-sample render call (pluginval at strictness 5 makes them) would
    // otherwise ask for jlimit (0, -1, x), which asserts and returns -1.
    auto offsetAt = [&] (double ppq)
    {
        return juce::jlimit (0, juce::jmax (0, numSamples - 1),
                             (int) std::round ((ppq - ppqPosition) * samplesPerQuarter));
    };

    double from = windowStart;
    auto cell = peekBlockCell (from);
    for (;;)
    {
        const bool cellHere = cell.exists && cell.at < windowEnd;
        const double launch = launchPoint (from);
        const bool launchHere = launch < windowEnd;
        const double to = cellHere ? cell.at : launchHere ? launch : windowEnd;
        syncHoldFx (from);
        refreshMods (from);

        // Steps up to the next cell. One that belongs to the next cell but
        // starts early (nudge, grace notes) plays now if the Act carries on
        // into it; otherwise it waits for the cell and starts with it.
        if (! keysStep && ! globalMute && to > from)
        {
            boundaries.clear();
            constexpr double kEver = 1.0e15;
            const auto& act = project.acts[(size_t) activeActIndex.load()];
            const bool fresh = std::exchange (freshStart, false);
            scan (act, actAnchorPpq, -kEver, cell.exists ? cell.at : juce::jmin (kEver, launch), from, to, fresh);
            if (cell.exists && cell.sameAct)
            {
                // What starts early belongs to the pass the cell begins.
                const size_t before = boundaries.size();
                auto& counted = project.acts[(size_t) activeActIndex.load()].passBase;
                const int ahead = cell.restarts ? passesBegun (act, actAnchorPpq, cell.at) : 0;
                counted += ahead;
                scan (act, cell.restarts ? cell.at : actAnchorPpq, cell.at, kEver, from, to, false);
                counted -= ahead;
                for (size_t i = before; i < boundaries.size(); ++i) boundaries[i].ahead = ahead;
            }
            std::sort (boundaries.begin(), boundaries.end(),
                       [] (const Boundary& a, const Boundary& b)
                       { return a.eff < b.eff || (a.eff == b.eff && a.voice < b.voice); });
        }
        else
            boundaries.clear();

        for (const auto& b2 : boundaries)
        {
            const int sampleOffset = offsetAt (b2.eff);
            emitScheduledNoteOffs (sampleOffset, outputMidi, true);
            advanceLfoTo (b2.eff, sampleOffset);
            fireBoundaryPpq = b2.base;
            fireLead        = b2.lead;
            seeBar (b2.base);
            refreshMods (b2.base);
            fireBaseSample  = currentSamplePosition + (int64_t) std::llround ((b2.base - ppqPosition) * samplesPerQuarter);
            auto& counted = project.acts[(size_t) activeActIndex.load()].passBase;
            counted += b2.ahead;
            sectionPlayed = true;
            countFor (activeActIndex.load());
            if (b2.voice < 0) onActStepAdvance (b2.raw, b2.laneMask, b2.clock, sampleOffset, outputMidi);
            else              onCanonVoice (b2.voice, b2.raw, sampleOffset, outputMidi);
            counted -= b2.ahead;
        }

        if (launchHere)
        {
            const int at = offsetAt (launch);
            emitScheduledNoteOffs (at, outputMidi);
            advanceLfoTo (launch, at);
            launchQueued (launch, at, outputMidi);
            maybeNoteLfoActSwitch();
            from = launch;
            continue;
        }
        if (! cellHere) break;
        const int sampleOffset = offsetAt (cell.at);
        emitScheduledNoteOffs (sampleOffset, outputMidi);
        advanceLfoTo (cell.at, sampleOffset);
        onBlockCellAdvance (cell.at, sampleOffset, outputMidi);
        maybeNoteLfoActSwitch();
        if (! cell.sameAct) freshStart = true;
        from = cell.at;
        cell = peekBlockCell (from + 1.0e-7);
    }

    advanceLfoTo (windowEnd, juce::jmax (0, numSamples - 1));
    seeBar (windowEnd);

    // Publish fractional progress through the current step for the editor's
    // smooth playhead. Derived from the raw ppq (pre-swing) — swing shifts
    // audible fire times, but the visual sweep tracking straight grid time
    // reads better than a rubber-banding cursor.
    {
        const auto& actShown = project.acts[(size_t) activeActIndex.load()];
        const double actStepPpq = 4.0 / (double) juce::jmax (1, actShown.seqRateDivision) / fxSpeedNow;
        const double stepPos = keysStep ? (double) juce::jmax (0, currentActRaw.load())
                                        : (windowEnd - warpedAnchor (actAnchorPpq)) / juce::jmax (1.0e-9, actStepPpq);
        // How far through its step, however long that step is.
        const auto at = rhythmPosAt (actShown, (int) std::floor (juce::jmax (0.0, stepPos)));
        actStepPhase.store ((float) ((at.offset + stepPos - std::floor (stepPos)) / juce::jmax (1, at.ticks)),
                            std::memory_order_relaxed);
        actStepPos.store (juce::jmax (0.0, stepPos), std::memory_order_relaxed);
        hostPpq.store (windowEnd - bars.anchorPpq, std::memory_order_relaxed);

        // Live recording: each captured note gets the Act-step position of
        // its own sample (counted back from the block end).
        if (recPendingCount > 0)
        {
            const double samplesPerStep = juce::jmax (1.0e-9, actStepPpq * samplesPerQuarter);
            const int act = activeActIndex.load();
            for (int i = 0; i < recPendingCount; ++i)
            {
                const auto& p = recPending[(size_t) i];
                const double at = stepPos - (double) (numSamples - p.offset) / samplesPerStep;
                recPush ({ act, juce::jmax (0.0, at), p.pitch, p.velocity, p.noteOn, true });
            }
            recPendingCount = 0;
        }
    }

    // External-only MIDI: emit MIDI Clock (0xF8) at every ppq/24 boundary
    // while the transport is playing, plus Start/Stop on transport edges.
    // These messages go ONLY to the external-out mirror, not to the DAW
    // chain, because most hosts don't relay realtime-category MIDI.
    if (externalOnlyMidi != nullptr)
    {
        constexpr double kClockPpq = 1.0 / 24.0;
        // Inclusive on the left, like the boundary walk, so windows tile and
        // a tick on an edge (the very first one, too) is sent exactly once.
        double next = std::ceil (windowStart / kClockPpq - 1.0e-7) * kClockPpq;
        while (next < windowEnd - 1.0e-7 * kClockPpq)
        {
            int off = (int) std::round ((next - ppqPosition) * samplesPerQuarter);
            // jmax on the upper bound, same as the boundary walk above: a
            // zero-sample render call makes this jlimit(0, -1, x), which
            // asserts and then returns -1. This site was missed when the
            // others were hardened.
            off = juce::jlimit (0, juce::jmax (0, numSamples - 1), off);
            externalOnlyMidi->addEvent (juce::MidiMessage::midiClock(), off);
            next += kClockPpq;
        }
    }
}

bool Sequencer::songCellDue() const
{
    const auto& sc  = project.song.cells[(size_t) juce::jlimit (0, 63, currentSongCell.load())];
    const auto& blk = project.blocks[(size_t) activeBlockIndex.load()];
    if (sc.explicitBars.has_value())
        return songCellBarsElapsed >= (double) juce::jmax (1, *sc.explicitBars) - 1.0e-6;
    return songCellCellsElapsed >= juce::jmax (1, blk.length) * juce::jmax (1, sc.cycleCount);
}

// ---------------------------------------------------------------------------
// Performing
// ---------------------------------------------------------------------------

// Everything that plays on top of the pattern, for a step at `ppq`.
void Sequencer::refreshMods (double ppq)
{
    float energy = -1.0f;
    const auto& song = project.song;
    if (songModeEnabled && blocksDrive() && song.energyOn)
    {
        const int len = juce::jlimit (1, 64, song.length);
        const int lo  = juce::jlimit (0, len - 1, song.loopStart);
        const int hi  = juce::jlimit (lo, len - 1, song.loopEnd);
        const int next = lo + applyTransportMode (songRawAdvance + 1, hi - lo + 1, song.transportMode);
        const int here = juce::jlimit (0, 63, currentSongCell.load());
        const auto& blk = project.blocks[(size_t) activeBlockIndex.load()];
        const double whole = songCellArrivals (song.cells[(size_t) here], blk, bars.barPpq) * blockCellPpq (blk, bars.barPpq);
        energy = energyAt (song, here, next, songCellStart < 0.0 ? 0.0f : (float) ((ppq - songCellStart) / whole));
    }
    mods = playMods (project, hostMods, cellLocks(), energy, fxNow);
    auto& act = project.acts[(size_t) activeActIndex.load()];
    act.driftLive = mods.drift;
    act.fillLive  = mods.fill;
}

// Held effects change what is heard, never where the pattern is, so letting
// go lands exactly where it would have been.
void Sequencer::syncHoldFx (double ppq)
{
    const auto want = getHoldFx();
    const int now = activeActIndex.load();
    const double speed = fxSpeed (want);
    // An effect takes hold on a step line: the last one, or the next when it
    // was pressed a touch early.
    const double wasStep = 4.0 / juce::jmax (1, project.acts[(size_t) now].seqRateDivision) / fxSpeedNow;
    const double wasAnchor = warpedAnchor (actAnchorPpq);
    const double nearest = std::floor ((ppq - wasAnchor) / wasStep + 0.25);
    if (speed != fxSpeedNow) { fxSpeedNow = speed; fxFrom = wasAnchor + nearest * wasStep; }
    if (fxFrom > ppq + 1.0) fxFrom = ppq;             // the host went back
    if (want == fxNow && now == fxAct) return;

    constexpr juce::uint32 kRepeats = kFxRepeatBeat | kFxRepeatHalf | kFxFreeze;
    if (fxAct >= 0)
    {
        auto& old = project.acts[(size_t) fxAct];
        if (now != fxAct || (want & kFxReverse) == 0) old.reverseLive = false;
        if (fxHolds && (now != fxAct || ((want ^ fxNow) & kRepeats) != 0)) { old.holdLen = 0; fxHolds = false; }
    }
    auto& act = project.acts[(size_t) now];
    if ((want & kRepeats) != 0 && ! fxHolds)
    {
        const int len = rhythmLength (act), g = len % gridSplitOf (act) == 0 ? gridSplitOf (act) : 1;
        const int raw = juce::jmax (0, (int) nearest);
        act.holdLen = 0;
        const int step = rhythmStepAt (act, raw) / g;
        const int beat = juce::jmax (1, act.seqRateDivision / 4 / g);
        const int n = (want & kFxFreeze) != 0 ? 1 : (want & kFxRepeatHalf) != 0 ? juce::jmax (1, beat / 2) : beat;
        act.holdFrom = step / n * n;
        act.holdLen  = n;
        fxHolds = true;
    }
    act.reverseLive = (want & kFxReverse) != 0;
    fxNow = want;
    fxAct = now;
}

void Sequencer::launchAct (int actIndex)
{
    if (actIndex < 0 || actIndex >= (int) project.acts.size()) return;
    if (actIndex == activeActIndex.load()) { queuedAct.store (-1, std::memory_order_relaxed); return; }
    if (project.launch == Project::Launch::Now || ! wasPlayingAnySource) forceSwitchToAct (actIndex);
    else queuedAct.store (actIndex, std::memory_order_relaxed);
}

// Where the queued Act comes in: the first such place from `from` on.
double Sequencer::launchPoint (double from) const
{
    constexpr double kNever = 1.0e15;
    if (queuedAct.load (std::memory_order_relaxed) < 0 || blocksDrive()) return kNever;
    double unit = bars.barPpq, start = bars.anchorPpq;
    switch (project.launch)
    {
        case Project::Launch::Now:  return from;
        case Project::Launch::Beat: unit = 4.0 / juce::jmax (1, bars.den); break;
        case Project::Launch::Bar:  break;
        case Project::Launch::PatternEnd:
        {
            const auto& act = project.acts[(size_t) activeActIndex.load()];
            const auto t = stepTimes (act, rhythmLength (act));
            unit  = (t.any ? t.total : rhythmLength (act)) * 4.0 / juce::jmax (1, act.seqRateDivision);
            start = actAnchorPpq;
            break;
        }
    }
    return juce::jmax (from, start + std::ceil ((from - start) / unit - 1.0e-9) * unit);
}

void Sequencer::launchQueued (double at, int sampleOffset, juce::MidiBuffer& midi)
{
    const int target = queuedAct.exchange (-1);
    if (target < 0) return;
    bankPasses (at);
    forceSwitchToAct (target);
    if (pendingPanic.exchange (false)) emitAllNoteOffsNow (midi, sampleOffset);
    if (! project.launchCarryOn)
    {
        actAnchorPpq = noteAnchorPpq = at;
        hasNoteAnchor = true;
    }
    freshStart = true;
}

void Sequencer::landMutes()
{
    for (auto& a : project.acts)
        for (auto& l : a.drum.lanes)
            if (l.muteQueued) { l.muteQueued = false; l.muted = ! l.muted; }
}

void Sequencer::seeBar (double ppq)
{
    const double at = (ppq - bars.anchorPpq) / bars.barPpq + 1.0e-6;
    const int bar = (int) std::floor (at);
    if (bar != barSeen)
    {
        if (barSeen != kNoBar && bar < barSeen) return;      // a step heard early, or late
        barSeen = bar;
        barLogged = false;
        if (! doMutesWait()) landMutes();
    }
    if (! barLogOn || barLogged || at - bar < 0.5 || barLogCount >= kMaxPlayedBars) return;
    barLogged = true;
    PlayedBar b;
    if (! silentCell)
    {
        b.act = activeActIndex.load();
        const auto& act = project.acts[(size_t) b.act];
        bool solo = false;
        for (const auto& l : act.drum.lanes) solo = solo || l.soloed;
        for (int i = 0; act.mode == Mode::Drum && i < juce::jmin (16, (int) act.drum.lanes.size()); ++i)
            if (act.drum.lanes[(size_t) i].muted || (solo && ! act.drum.lanes[(size_t) i].soloed)) b.lanesOff |= 1 << i;
    }
    b.scene = juce::jmax (0.0f, hostMods.scene);
    barLog[(size_t) barLogCount++] = b;
}

Sequencer::CellPeek Sequencer::peekBlockCell (double from) const
{
    CellPeek c;
    // With SEQ off the edited Act loops on its own: no cells.
    if (! blocksDrive()) return c;
    const auto& block = project.blocks[(size_t) activeBlockIndex.load()];
    if (block.freeze) return c;
    const double cellPpq = blockCellPpq (block, bars.barPpq);
    int raw = juce::jmax (0, (int) std::ceil ((from - blockAnchorPpq) / cellPpq - 1.0e-9));
    c.at = blockAnchorPpq + (double) raw * cellPpq;
    if (c.at < from) c.at = blockAnchorPpq + (double) ++raw * cellPpq;
    c.exists = true;
    if (silentCell || (songModeEnabled && songCellDue())) return c;

    auto walk = blockWalk;
    const auto& cell = block.cells[(size_t) walk.at (block, activeBlockIndex.load(), walkSalt(), raw)];
    c.sameAct  = cell.actIndex != kBlockCellBlank
              && (cell.actIndex < 0 || cell.actIndex == activeActIndex.load());
    c.restarts = c.sameAct && cell.actIndex >= 0 && cell.retriggerOverride.value_or (true)
              && cell.trig.type == TrigConditionType::None;
    return c;
}

PLockResolved Sequencer::cellLocks() const
{
    PLockResolved pl;
    const int b = activeBlockIndex.load(), c = currentBlockCell.load();
    if (blocksDrive() && b >= 0 && b < (int) project.blocks.size()
        && c >= 0 && c < (int) project.blocks[(size_t) b].cells.size())
        pl = resolvePLocks (project.blocks[(size_t) b].cells[(size_t) c].pLocks);
    const int sc = currentSongCell.load();
    if (songModeEnabled && sc >= 0 && sc < (int) project.song.cells.size())
        pl = mergeLocks (pl, resolvePLocks (project.song.cells[(size_t) sc].pLocks));
    return pl;
}

void Sequencer::onBlockCellAdvance (double basePpq, int sampleOffset, juce::MidiBuffer& midi)
{
    juce::ignoreUnused (sampleOffset, midi);

    // Song-mode handling: the Song advances when the current Song cell has
    // consumed its duration. Duration is either cycleCount full Block cycles
    // (counted in block-cell ARRIVALS — length * cycles — which stays correct
    // for Reverse / PingPong / Random Block transport, unlike the old
    // wrap-detect that saw "prevCell > newCell" on every reversed step), or
    // an explicit bar count when the Song cell sets one.
    if (songModeEnabled)
    {
        if (songCellDue())
        {
            enterSongCell (++songRawAdvance, basePpq, false);   // may re-anchor both layers
            const auto& song = project.song;
            const int len = juce::jlimit (1, 64, song.length);
            const int lo  = juce::jlimit (0, len - 1, song.loopStart);
            if (songPassEnd < 0.0 && songRawAdvance > juce::jlimit (lo, len - 1, song.loopEnd) - lo) songPassEnd = basePpq;
        }

        // Count this arrival against the (possibly just-entered) Song cell.
        // A cell at rate 1 is a full bar; the others are note values, so how
        // much of a bar they fill depends on the time signature.
        const auto& blkCount = project.blocks[(size_t) activeBlockIndex.load()];
        if (songCellCellsElapsed == 0) songCellStart = basePpq;
        songCellCellsElapsed += 1;
        songCellBarsElapsed  += blockCellPpq (blkCount, bars.barPpq) / bars.barPpq;
    }

    enterBlockCell (basePpq, sampleOffset, midi);
}

void Sequencer::enterBlockCell (double basePpq, int sampleOffset, juce::MidiBuffer& midi)
{
    // Which cell arrived? Derived HERE, anchor-relative, using the (possibly
    // just-switched) active Block — a song-driven switch above re-anchored
    // the layer at this very boundary, so the new Block enters at raw cell 0.
    auto& block = project.blocks[activeBlockIndex.load()];
    const double cellPpq = blockCellPpq (block, bars.barPpq);
    const int rawCell = juce::jmax (0, (int) std::llround ((basePpq - blockAnchorPpq) / cellPpq));
    const int cellIdx = blockWalk.at (block, activeBlockIndex.load(), walkSalt(), rawCell);
    const auto& cell = block.cells[(size_t) cellIdx];
    currentBlockCell = cellIdx;

    // Blank cell: silence the output (no retrigger, no carry-forward play).
    // Stays silent until a non-blank cell arrives. Emit note-offs for any
    // still-sounding tails so sustained notes don't bleed through the gap.
    if (cell.actIndex == kBlockCellBlank)
    {
        silentCell = true;
        emitAllNoteOffsNow (midi, sampleOffset);
        return;
    }
    silentCell = false;

    bool willSwitch = false;
    int targetAct = activeActIndex.load();

    if (cell.actIndex >= 0)
    {
        TrigEvalState st;
        st.playCount     = project.acts[cell.actIndex].playCount + 1;
        st.prevFired     = blockCellPrevFired[cellIdx];
        st.onceFiredEver = blockCellOnceFired[cellIdx];
        st.fillActive    = fillActive;

        bool onceUpdated = st.onceFiredEver;
        bool fires = evaluateTrig (cell.trig, st, random, onceUpdated);
        blockCellOnceFired[cellIdx] = onceUpdated;
        blockCellPrevFired[cellIdx] = fires;

        if (fires)
        {
            willSwitch = true;
            targetAct  = cell.actIndex;
        }
    }

    if (willSwitch)
    {
        bool shouldRetrigger = cell.retriggerOverride.value_or (true);
        int prevAct = activeActIndex.load();

        if (shouldRetrigger) bankPasses (basePpq);
        if (targetAct != prevAct)
        {
            project.acts[prevAct].playCount = 0;
            activeActIndex = targetAct;
            project.acts[targetAct].playCount++;
            // Not when a host cycle came back to the Act that was playing.
            countFor (targetAct);
            // Switching to a different Act starts a fresh arp walk —
            // different pool, different musical intent.
            arpFireCounter = 0;
            lastArpIdx = 0;
            if (shouldRetrigger)
            {
                currentActStep = 0;
                currentActRaw  = 0;
                actAnchorPpq   = basePpq;   // act step 0 IS this boundary now
            }
        }
        else
        {
            project.acts[targetAct].playCount++;
            if (shouldRetrigger)
            {
                currentActStep = 0;
                currentActRaw  = 0;
                actAnchorPpq   = basePpq;
                // The step conditions go on counting: a Block that repeats an
                // Act every bar would otherwise play 1:2 every time and 2:2
                // never.
                // DO NOT reset arpFireCounter here. Same-act cell retrigger
                // happens every block-cell boundary (every bar by default),
                // and resetting the counter there means the arp index
                // returns to 0 every bar — within a single bar it walks the
                // pool, but the user hears the same melodic phrase repeat
                // exactly each bar, which sounds like a held note when the
                // pool is small. Letting the counter persist across cells
                // gives an arp that walks continuously through the pool.
            }
        }
    }
    else
    {
        // Empty cell or failed trig: carry forward
        project.acts[activeActIndex.load()].playCount++;
    }
}

// The trig history (play counts, "fired last time", build-ups) belongs to one
// Act at a time. Starts it afresh when another Act takes over.
void Sequencer::countFor (int act)
{
    if (std::exchange (trigHistoryAct, act) == act) return;
    clearStepPrevFired();
    clearStepPlayCounts();
    clearAccumulators();
}

void Sequencer::clearStepPrevFired()
{
    stepPrevFired.fill (false);
    for (auto& row : lanePrevFired) row.fill (false);
    for (auto& row : canonPrevFired) row.fill (false);
}

void Sequencer::clearStepPlayCounts()
{
    stepPlayCount.fill (0);
    for (auto& row : lanePlayCount) row.fill (0);
}

void Sequencer::clearHeard()
{
    const HeardTimes never { std::numeric_limits<int64_t>::min() / 4, std::numeric_limits<int64_t>::min() / 4 };
    heardPitch.fill (never);
    heardAny = never;
}

void Sequencer::noteHeard (const Act& act, int pitch, int ticks)
{
    const double step = samplesPerQuarter * 4.0 / juce::jmax (1, act.seqRateDivision);
    // A long step counts as heard until it ends.
    const int64_t t = fireBaseSample + (int64_t) std::llround ((ticks - 1) * step);
    const int64_t near = (int64_t) (0.25 * step);
    for (auto* h : { &heardPitch[(size_t) juce::jlimit (0, 127, pitch)], &heardAny })
    {
        auto& [last, before] = *h;
        if (std::abs (t - last) <= near) continue;
        if (t > last)                        { before = last; last = t; }
        else if (last - t > 64 * 4 * near)   { last = t; before = std::numeric_limits<int64_t>::min() / 4; }   // counting restarted
        else                                 before = juce::jmax (before, t);
    }
}

bool Sequencer::wasHeard (const Act& act, const TrigCondition& tc) const
{
    const double step = samplesPerQuarter * 4.0 / juce::jmax (1, act.seqRateDivision) * gridSplitOf (act);
    const auto& h = tc.ratioN < 0 ? heardAny : heardPitch[(size_t) juce::jmin (127, tc.ratioN)];
    const double oldest = (double) fireBaseSample - (juce::jlimit (1, 16, tc.ratioM) + 0.5) * step;
    const double newest = (double) fireBaseSample - 0.25 * step;    // not this step itself
    for (const auto t : h)
        if ((double) t >= oldest && (double) t <= newest) return true;
    return false;
}

void Sequencer::beginSweep (const Sweep& sw, int channel, int64_t start, int64_t length, int lane)
{
    ActiveSweep* slot = nullptr;
    for (auto& w : sweeps)
        if (w.used && w.channel == channel && w.sweep.dest == sw.dest) { slot = &w; break; }
    if (slot == nullptr)
        for (auto& w : sweeps) if (! w.used) { slot = &w; break; }
    if (slot == nullptr) return;
    const int last = slot->used ? slot->last : -1;
    *slot = {};
    slot->sweep = sw;
    slot->channel = channel;
    slot->start = start;
    slot->length = juce::jmax ((int64_t) 1, length);
    slot->quarters = (double) length / juce::jmax (1.0, samplesPerQuarter);
    slot->last = last;
    slot->lane = lane;
    slot->fireId = currentFireId;
    slot->gen = ++sweepGen;
    slot->used = true;

    PendingEvent e;
    e.sampleTimestamp = start;
    e.channel = channel;
    e.note    = kSweepTick;
    e.value   = (int) (slot - sweeps.data());
    e.length  = slot->gen;
    schedule (e);
}

void Sequencer::sweepTick (const PendingEvent& e, int sampleOffset, juce::MidiBuffer& midi)
{
    auto& w = sweeps[(size_t) e.value];
    if (! w.used || w.gen != (int) e.length) return;
    const double x = (double) (e.sampleTimestamp - w.start) / (double) w.length;
    const int v = sweepValue (w.sweep, x, w.quarters);
    if (v != w.last)
    {
        midi.addEvent (sweepMessage<juce::MidiMessage> (w.sweep, w.channel, v), sampleOffset);
        w.last = v;
        if (w.lane >= 0) ccLastSent[(size_t) w.lane] = v;
    }
    if (x < 1.0)
    {
        PendingEvent next = e;
        next.sampleTimestamp = juce::jmin (w.start + w.length,
                                           e.sampleTimestamp + (int64_t) juce::jmax (1.0, kSweepStepPpq * samplesPerQuarter));
        schedule (next);
    }
    else if (w.sweep.dest >= kShapeCc)
        w.used = false;
}

void Sequencer::settleSweeps (int channel, int fireId, int sampleOffset, juce::MidiBuffer& midi)
{
    for (auto& w : sweeps)
    {
        if (! w.used || w.channel != channel || w.fireId == fireId || w.sweep.dest >= kShapeCc) continue;
        const int rest = w.sweep.dest == kShapeBend ? 8192 : 0;
        if (w.last >= 0 && w.last != rest) midi.addEvent (sweepMessage<juce::MidiMessage> (w.sweep, channel, rest), sampleOffset);
        w.used = false;
    }
}

void Sequencer::emitCcLanes (const Act& act, int actIndex, int raw,
                             int sampleOffset, juce::MidiBuffer& midi)
{
    if (actIndex != ccLastAct)
    {
        ccLastSent.fill (-1);
        ccLastAct = actIndex;
        for (auto& w : sweeps) if (w.lane >= 0) w.used = false;
    }
    const auto pos = stepPosAt (act, raw, actLength (act));
    if (pos.offset > 0) return;
    const int ch  = juce::jlimit (1, 16, act.midiChannel);
    const int off = juce::jlimit (0, juce::jmax (0, currentBlockNumSamples - 1), sampleOffset);
    for (int li = 0; li < kNumCcLanes; ++li)
    {
        const auto& L = act.ccLanes[(size_t) li];
        if (L.cc < 0 || L.cc > 127) continue;
        const int v = L.values[(size_t) juce::jlimit (0, 63, pos.step)];
        if (v < 0) continue;
        if (L.cc != ccLastNum[(size_t) li] || ch != ccLastCh[(size_t) li])
            ccLastSent[(size_t) li] = -1;   // a new controller still gets the value once
        for (auto& w : sweeps) if (w.lane == li) w.used = false;
        if (v != ccLastSent[(size_t) li])
            midi.addEvent (juce::MidiMessage::controllerEvent (ch, L.cc, juce::jlimit (0, 127, v)), off);
        ccLastSent[(size_t) li] = v;
        ccLastNum [(size_t) li] = L.cc;
        ccLastCh  [(size_t) li] = ch;

        int target = v;
        const int away = ccGlideSteps (act, L, raw, target);
        if (away > 0 && target != v)
            beginSweep ({ kShapeCc + L.cc, NoteShape::None, 0.0f, (float) v, (float) target }, ch,
                        currentSamplePosition + sampleOffset,
                        (int64_t) std::llround (away * samplesPerQuarter * 4.0 / juce::jmax (1, act.seqRateDivision) / fxSpeedNow), li);
    }
}

void Sequencer::onActStepAdvance (int rawStep, juce::uint32 laneMask, LaneClock clock,
                                  int sampleOffset, juce::MidiBuffer& midi)
{
    // Suppress all firing while a blank cell is active.
    if (silentCell) { juce::ignoreUnused (sampleOffset, midi); return; }

    auto& act = project.acts[activeActIndex.load()];
    // Only the Act's own (unity) clock drives the published playhead; a lane
    // running at its own rate counts a different raw.
    if (clock.isUnity())
    {
        // The playhead everyone sees is the rhythm's; CC lanes follow the Act.
        currentActStep = juce::jlimit (0, 63, rhythmStepAt (act, rawStep));
        currentActRaw  = juce::jmax (0, rawStep);
        heardPass.store (placeAt (act, rawStep, 1.0).pass, std::memory_order_relaxed);

        const int actIdx = activeActIndex.load();
        if (rawStep != ccLastRaw || actIdx != ccLastAct)
        {
            ccLastRaw = rawStep;
            emitCcLanes (act, actIdx, rawStep, sampleOffset, midi);
        }
    }

    if (actIsPolymetric (act))
    {
        // Re-group at execution time (lane lengths and rates can change
        // between the scan and now) and fire only the lanes this boundary
        // was made for. A lane whose rate changed is simply not in the
        // regrouped mask; its new clock picks it up from the next scan.
        LaneStepGroup groups[kMaxDrumLanes + 1];
        const int nGroups = laneStepGroups (act, rawStep, groups, clock);
        for (int gi = 0; gi < nGroups; ++gi)
        {
            const juce::uint32 m = groups[gi].laneMask & laneMask;
            if (m != 0)
                fireLaneGroup (act, juce::jlimit (0, 63, groups[gi].stepIdx), rawStep,
                               m, clock.actStepsPerLaneStep(), sampleOffset, midi);
        }
        return;
    }

    // Non-polymetric now, but scanned on another clock while a lane had a
    // rate: nothing on this clock any more.
    if (! clock.isUnity())
        return;

    // Non-polymetric. A partial mask means this boundary was scanned while
    // the Act WAS polymetric (a lane length changed mid-buffer); only the
    // group holding the orphan bit sits on the Act step, so only it fires.
    if (laneMask != kAllLanesMask && ((laneMask >> kOrphanLaneBit) & 1u) == 0)
        return;

    // A long step is still going: nothing starts here.
    const auto here = rhythmPosAt (act, rawStep);
    if (here.offset > 0) return;

    // Separate loops: the rhythm can run over fewer steps than the Act, and
    // the pitches and velocities can come from somewhere else again.
    const bool looped = loopsActive (act);
    int sIdx = looped ? juce::jlimit (0, 63, rhythmStepAt (act, rawStep)) : currentActStep.load();
    if (looped)
    {
        const auto pos = loopPositionsAt (act, rawStep);
        loopRhythmStep.store (pos.rhythm,   std::memory_order_relaxed);
        loopPitchStep .store (pos.pitch,    std::memory_order_relaxed);
        loopVelStep   .store (pos.velocity, std::memory_order_relaxed);
    }
    const auto& step = looped ? assembleStep (act, rawStep, loopScratch) : act.steps[(size_t) sIdx];

    // Arp v2 special case: a long note (lengthSteps > 1) should NOT collapse
    // into a single arp trigger. The arp's rate is set by the rate chip, not
    // by per-step note length — each visible step column under a note's span
    // is a separate trigger that walks the pool by one position.
    //
    // If the current step has no own notes but is COVERED by a previous step's
    // long note, synthesise a placeholder GridStep with one trigger note and
    // hand it to fireStep so the Arp branch fires once for this column.
    bool arpFillIn = false;
    GridStep synthStep;
    if (act.mode == Mode::Arp
        && ! step.muted
        && step.notes.empty())
    {
        // Scan backwards looking for an origin note whose span reaches sIdx.
        for (int origin = sIdx - 1; origin >= 0; --origin)
        {
            const auto& s = act.steps[origin];
            bool found = false;
            for (const auto& nn : s.notes)
            {
                int span = juce::jmax (1, nn.lengthSteps);
                if (origin + span - 1 >= sIdx)
                {
                    Note placeholder = nn;
                    placeholder.lengthSteps = 1;   // single-column trigger
                    synthStep.notes.push_back (placeholder);
                    arpFillIn = true;
                    found = true;
                    break;
                }
            }
            if (found) break;
        }
    }

    FireContext ctx;
    const auto& evalStep = developStep (act, arpFillIn ? synthStep : step, sIdx, placeOf (act, here), devScratch, ctx.semis);

    if (step.muted || evalStep.notes.empty())
    {
        if (watch != nullptr) watchSkipped (step, act, sIdx, kAllLanesMask, sampleOffset);
        stepPrevFired[sIdx] = false;
        return;
    }

    // Step-level play counter drives Ratio / ONCE cleanly. Increment per
    // evaluation (not per fire) so Ratio cycles line up with step arrivals.
    stepPlayCount[sIdx] = stepPlayCount[sIdx] + 1;

    TrigEvalState st;
    st.playCount     = stepPlayCount[sIdx];
    st.prevFired     = stepPrevFired[sIdx];
    st.onceFiredEver = onceFiredSession[activeActIndex.load()][sIdx];
    st.fillActive    = fillActive;
    st.heardNote     = wasHeard (act, evalStep.trig);

    // Locked chance: the Chance trig rolls from a hash of (seed, Act, step,
    // pass mod loop) instead of the running RNG, so it repeats every loop.
    juce::Random* trigRng = &random;
    if (chanceLocked (act))
    {
        lockRandom.setSeed ((juce::int64) chanceKey (act.chanceSeed, activeActIndex.load(), chanceStep (act, sIdx), 0,
                                                     chancePass (st.playCount, act.chanceLoop),
                                                     kSaltStepTrig));
        trigRng = &lockRandom;
    }

    bool onceUpdated = st.onceFiredEver;
    bool fires = evaluateTrig (maybeTrig (evalStep.trig, mods.maybe), st, *trigRng, onceUpdated);
    onceFiredSession[activeActIndex.load()][sIdx] = onceUpdated;
    stepPrevFired[sIdx] = fires;

    ctx.raw = rawStep;
    ctx.ticks = here.ticks;
    ctx.otherwise = ! fires;
    if (! fires && watch != nullptr) watchSkipped (evalStep, act, sIdx, kAllLanesMask, sampleOffset);
    if (! fires && ! readStepFx (evalStep).hasElse) return;
    fireStep (evalStep, act, sIdx, kAllLanesMask, sampleOffset, midi, 1.0, ctx);
}

// One step of a canon voice: the lead's notes through the voice's own
// playhead. Trig conditions count the voice's own passes, and locked chance
// uses the lead's rolls for that pass, so the voice imitates what was played.
void Sequencer::onCanonVoice (int voice, int rawStep, int sampleOffset, juce::MidiBuffer& midi)
{
    if (silentCell) return;
    const int actIdx = activeActIndex.load();
    const auto& act = project.acts[(size_t) actIdx];
    const auto& v = act.canon[(size_t) voice];
    if (rawStep < 0 && act.playCount <= 1)
    {
        canonStep[(size_t) voice].store (-1, std::memory_order_relaxed);
        return;                                   // still waiting to enter
    }
    const int raw  = canonWrapRaw (act, rawStep);
    const auto pos = rhythmPosAt (act, raw, v.reverse);
    if (pos.offset > 0) return;
    const int sIdx = juce::jlimit (0, 63, pos.step);
    canonStep[(size_t) voice].store (sIdx, std::memory_order_relaxed);

    FireContext ctx;
    const auto& step = developStep (act, assembleStep (act, raw, loopScratch, v.reverse), sIdx, placeOf (act, pos), devScratch, ctx.semis);
    auto& prev = canonPrevFired[(size_t) voice][(size_t) sIdx];
    if (! stepIsOnset (step)) { prev = false; return; }

    TrigEvalState st;
    st.playCount     = pos.pass + 1;
    st.prevFired     = prev;
    st.onceFiredEver = st.playCount > 1;
    st.fillActive    = fillActive;
    st.heardNote     = wasHeard (act, step.trig);
    juce::Random* rng = &random;
    if (chanceLocked (act))
    {
        lockRandom.setSeed ((juce::int64) chanceKey (act.chanceSeed, actIdx, chanceStep (act, sIdx), 0,
                                                     chancePass (st.playCount, act.chanceLoop),
                                                     kSaltStepTrig));
        rng = &lockRandom;
    }
    bool unusedOnce = false;
    prev = evaluateTrig (maybeTrig (step.trig, mods.maybe), st, *rng, unusedOnce);
    if (! prev && ! readStepFx (step).hasElse) return;

    ctx.ticks = pos.ticks;
    ctx.otherwise = ! prev;
    ctx.voice   = &v;
    ctx.axis    = canonAxis (act);
    ctx.pass    = st.playCount;
    ctx.raw     = raw;
    ctx.reverse = v.reverse;
    fireStep (step, act, sIdx, kAllLanesMask, sampleOffset, midi,
              canonRate (v).actStepsPerLaneStep(), ctx);
}

void Sequencer::fireLaneGroup (const Act& act, int sIdx, int rawStep, juce::uint32 laneMask,
                               double stepScale, int sampleOffset, juce::MidiBuffer& midi)
{
    FireContext ctx;
    ctx.raw   = rawStep;
    ctx.ticks = stepPosAt (act, rawStep, actLength (act)).ticks;
    const auto& step = developStep (act, act.steps[(size_t) sIdx], sIdx, placeAt (act, rawStep, stepScale), devScratch, ctx.semis);

    bool anyNote = false;
    if (! step.muted)
        for (const auto& n : step.notes)
            if (noteInLaneMask (act, n, laneMask)) { anyNote = true; break; }

    if (! anyNote)
    {
        if (watch != nullptr) watchSkipped (step, act, sIdx, laneMask, sampleOffset);
        for (int bit = 0; bit <= kOrphanLaneBit; ++bit)
            if ((laneMask >> bit) & 1u) lanePrevFired[(size_t) bit][(size_t) sIdx] = false;
        return;
    }

    // The trig is the column's, but its HISTORY is per lane: Ratio and PREV
    // count this lane's own visits to the step. Percent rolls once for the
    // whole group (so a 50% column still fires its lanes together, as it
    // does without polymeter; lanes split into separate groups by their own
    // swing roll separately), ONCE is per lane (laneOnceFired), FILL reads
    // the live switch, and 1ST counts the lane's own first visit.
    const auto tc = maybeTrig (step.trig, mods.maybe);
    const int actIdx = activeActIndex.load();
    bool groupRoll = true;
    if (tc.type == TrigConditionType::Percent)
    {
        if (chanceLocked (act))
        {
            // Keyed like the non-polymetric path (step only, no lane) with
            // the pass of the group's lowest lane, counted as its NEXT visit
            // (the counters are bumped below). Leaving the lane out of the
            // key matters: a hat that shares the column with the kick on
            // some visits and plays it alone on others must not get a
            // different roll just because its group changed.
            int lowBit = 0;
            while (lowBit < kOrphanLaneBit && ((laneMask >> lowBit) & 1u) == 0) ++lowBit;
            const int pc = lanePlayCount[(size_t) lowBit][(size_t) sIdx] + 1;
            const auto h = chanceKey (act.chanceSeed, actIdx, chanceStep (act, sIdx), 0,
                                      chancePass (pc, act.chanceLoop), kSaltStepTrig);
            groupRoll = chanceUnit (h) * 100.0f < tc.percent;
        }
        else
        {
            groupRoll = random.nextFloat() * 100.0f < tc.percent;
        }
    }
    else if (tc.type == TrigConditionType::Fill)
        groupRoll = fillActive;
    else if (tc.type == TrigConditionType::NotFill)
        groupRoll = ! fillActive;
    else if (tc.type == TrigConditionType::Played)
        groupRoll = wasHeard (act, tc);
    else if (tc.type == TrigConditionType::NotPlayed)
        groupRoll = ! wasHeard (act, tc);

    juce::uint32 firedMask = 0;
    for (int bit = 0; bit <= kOrphanLaneBit; ++bit)
    {
        if (((laneMask >> bit) & 1u) == 0) continue;
        auto& count = lanePlayCount[(size_t) bit][(size_t) sIdx];
        auto& prev  = lanePrevFired[(size_t) bit][(size_t) sIdx];
        ++count;

        bool fires = groupRoll;
        if (tc.type == TrigConditionType::Once)
        {
            auto& once = laneOnceFired[(size_t) actIdx][(size_t) bit][(size_t) sIdx];
            fires = ! once;
            once  = true;
        }
        else if (tc.type == TrigConditionType::Ratio
            || tc.type == TrigConditionType::Prev
            || tc.type == TrigConditionType::NotPrev
            || tc.type == TrigConditionType::First
            || tc.type == TrigConditionType::NotFirst
            || tc.type == TrigConditionType::Recurrence)
        {
            TrigEvalState st;
            st.playCount = count;
            st.prevFired = prev;
            bool unusedOnce = false;
            fires = evaluateTrig (tc, st, random, unusedOnce);
        }
        prev = fires;
        if (fires) firedMask |= (1u << bit);
    }

    // Mirror into the column-wide trackers so nothing that reads them (and
    // a later switch back to a non-polymetric layout) sees stale history.
    stepPrevFired[(size_t) sIdx] = firedMask != 0;

    if (firedMask != 0)
        fireStep (step, act, sIdx, firedMask, sampleOffset, midi, stepScale, ctx);
    const juce::uint32 rest = laneMask & ~firedMask;
    if (rest != 0 && watch != nullptr) watchSkipped (step, act, sIdx, rest, sampleOffset);
    if (rest != 0 && readStepFx (step).hasElse)
    {
        ctx.otherwise = true;
        fireStep (step, act, sIdx, rest, sampleOffset, midi, stepScale, ctx);
    }
}

void Sequencer::schedule (const PendingEvent& e)
{
    if (pendingEventCount >= kMaxPendingEvents) return;
    int i = pendingEventCount++;
    // Insertion keeps the queue in time order; equal times stay in the order
    // they were added.
    for (; i > 0 && pendingEvents[(size_t) (i - 1)].sampleTimestamp > e.sampleTimestamp; --i)
        pendingEvents[(size_t) i] = pendingEvents[(size_t) (i - 1)];
    pendingEvents[(size_t) i] = e;
}

void Sequencer::emitNote (int channel, int pitch, float vel, double holdSamples,
                          int sampleOffset, double delaySamples, juce::MidiBuffer& midi,
                          bool slide, bool bend)
{
    // The last repeat of a slid ratchet can be due after the note it slides to.
    // It has no time left, and a one-sample note would cut that one short.
    if (holdSamples <= 0.0) return;
    PendingEvent e;
    e.sampleTimestamp = currentSamplePosition + sampleOffset
                      + (int64_t) std::llround (juce::jmax (0.0, delaySamples));
    e.channel = juce::jlimit (1, 16, channel);
    e.note    = juce::jlimit (0, 127, pitch);
    e.value   = juce::jlimit (1, 127, (int) std::round (vel * 127.0f));
    e.length  = (int64_t) std::llround (juce::jmax (1.0, holdSamples));
    e.slide   = slide;
    e.bend    = bend;
    e.fireId  = currentFireId;
    if (delaySamples <= 0.0) startNote (e, sampleOffset, midi);
    else                     schedule (e);
}

// Sends one note-on (or bend) that is due now and books its note-off.
void Sequencer::startNote (const PendingEvent& e, int sampleOffset, juce::MidiBuffer& midi)
{
    if (e.note == kSweepTick) { sweepTick (e, sampleOffset, midi); return; }
    if (e.note < 0)
    {
        midi.addEvent (juce::MidiMessage::pitchWheel (e.channel, e.value), sampleOffset);
        return;
    }

    // Same pitch still sounding on this channel. Held over by a slide it is a
    // tie: carry on without a new note-on. Otherwise end it first, or its
    // note-off would cut the new note short.
    for (auto it = pendingNoteOffs.begin(); it != pendingNoteOffs.end(); ++it)
        if (it->channel == e.channel && it->note == e.note)
        {
            // An echo of an earlier step, due at the moment this note started:
            // the new note stays. A sample or two apart is rounding.
            if (e.fireId < it->fireId && it->since >= 0 && e.sampleTimestamp - it->since <= 2) return;
            if (it->slide)
            {
                // An echo of this step or an earlier one, while the note is
                // still held: nothing to hear, and it must not take the place
                // of the note it slides to.
                if (e.fireId <= it->fireId && ! e.slide) return;
                it->sampleTimestamp = e.sampleTimestamp + e.length;
                it->slide = e.slide;
                it->since = e.sampleTimestamp;      // from here on it is the new step's note
                it->fireId = e.fireId;
                return;
            }
            midi.addEvent (juce::MidiMessage::noteOff (e.channel, e.note), sampleOffset);
            pendingNoteOffs.erase (it);
            break;
        }

    settleSweeps (e.channel, e.fireId, sampleOffset, midi);

    // Mono slide with pitch-bend sweep: a short ramp from the previous pitch,
    // for intervals inside the synth's default +/- 2 semitone bend range.
    // Acts set to legato slides leave the glide to the synth.
    if (e.bend)
    {
        const int lastPitch = lastMonoPitch[(size_t) e.channel];
        constexpr int kBendRangeSemis = 2;
        const int deltaSemis = lastPitch - e.note;
        if (lastPitch >= 0 && deltaSemis != 0 && std::abs (deltaSemis) <= kBendRangeSemis)
        {
            const int rampSamples = juce::jlimit (16, 8192, (int) std::round (sampleRate * 0.030));
            constexpr int steps = 8;
            for (int i = 0; i <= steps; ++i)
            {
                const float semi = (float) deltaSemis * (1.0f - (float) i / (float) steps);
                PendingEvent b;
                b.sampleTimestamp = e.sampleTimestamp + (int64_t) (i * rampSamples / steps);
                b.channel = e.channel;
                b.value   = juce::jlimit (0, 16383, 8192 + (int) std::round (
                                semi / (float) kBendRangeSemis * 8192.0f));
                if (i == 0) midi.addEvent (juce::MidiMessage::pitchWheel (b.channel, b.value), sampleOffset);
                else        schedule (b);
            }
        }
    }

    // Polyphony cap: if we're already at or over the project's polyphonyCap,
    // send an immediate note-off for the OLDEST still-sounding note so we
    // don't runaway-stack voices on a slow synth.
    const int cap = juce::jmax (1, project.polyphonyCap);
    while ((int) pendingNoteOffs.size() >= cap)
    {
        const auto& oldest = pendingNoteOffs.front();
        midi.addEvent (juce::MidiMessage::noteOff (oldest.channel, oldest.note), sampleOffset);
        pendingNoteOffs.erase (pendingNoteOffs.begin());
    }

    midi.addEvent (juce::MidiMessage::noteOn (e.channel, e.note, (juce::uint8) e.value), sampleOffset);
    lastMonoPitch[(size_t) e.channel] = e.note;
    pendingNoteOffs.push_back ({ e.sampleTimestamp + e.length, e.channel, e.note, e.slide, e.sampleTimestamp, e.fireId });
}

void Sequencer::fireStep (const GridStep& step, const Act& act, int stepIdx,
                          juce::uint32 laneMask, int sampleOffset, juce::MidiBuffer& midi,
                          double stepScale, const FireContext& ctx)
{
    // Resolve P-locks (step-level + Block-cell-level + Song-cell-level).
    // Precedence: later layer wins on conflicting overrides. Transpose/
    // octave offsets accumulate.
    const PLockResolved outer = cellLocks();
    const PLockResolved pl = mergeLocks (resolvePLocks (step.pLocks), outer);
    const StepFx fx = readStepFx (step);
    ++currentFireId;

    // LFO internal modulation — values were advanced to this boundary just
    // before the step fired, so they're sampled at the right musical moment.
    // Bipolar offsets applied on top of the fully-resolved base values.
    const int   lfoActIdx = activeActIndex.load();
    const float lfoVel    = lfoEngine.internalModValue (act, lfoActIdx, lfo_target::velocity);
    const float lfoGate   = lfoEngine.internalModValue (act, lfoActIdx, lfo_target::gate);
    const float lfoProb   = lfoEngine.internalModValue (act, lfoActIdx, lfo_target::probability);

    const int   lfoDegrees = (int) std::lround (7.0f * lfoEngine.internalModValue (act, lfoActIdx, lfo_target::pitch));
    const int   lfoRatchet = (int) std::lround (7.0f * lfoEngine.internalModValue (act, lfoActIdx, lfo_target::ratchet));
    const float strum      = juce::jlimit (-1.0f, 1.0f, (pl.overrideStrum ? pl.strum : 0.0f)
                                           + lfoEngine.internalModValue (act, lfoActIdx, lfo_target::strum));

    auto ratchetFor = [&] (int count) { return juce::jlimit (1, 8, (pl.overrideRatchet ? pl.ratchet : count) + lfoRatchet); };
    // Arp rate — user picks an absolute musical division (e.g. 1/16, 1/8T).
    // The engine works in "fires per step", so derive the multiplier from
    // the ratio of arp rate to step rate. If the arp rate is slower than
    // the step rate the multiplier clamps to 1 (one fire per step) — true
    // sub-step skipping isn't implemented yet, but in practice users
    // pick an arp rate ≥ step rate which is what musically makes sense.
    int arpRateMul = (act.mode == Mode::Arp) ? arpRateMultiplier (act) : 1;
    const int stepTicks = ctx.ticks > 0 ? ctx.ticks : ticksOfStep (act, stepIdx);
    const int firesPerRepeat = arpRateMul * (act.mode == Mode::Arp ? stepTicks : 1);
    const int mostFires = ratchetFor (mostRepeats (act.mode, step)) * firesPerRepeat;
    const int ratchetSpan = ratchetSpanOf (act, step, juce::jlimit (0, 63, stepIdx), pl.overrideRatchet);
    double stepPpq     = 4.0 / (double) juce::jmax (1, act.seqRateDivision)
                       * juce::jlimit (0.25, 4.0, stepScale) / fxSpeedNow;
    double stepSamples = stepPpq * samplesPerQuarter;
    int channel = juce::jlimit (1, 16, act.midiChannel);
    if (ctx.voice != nullptr && ctx.voice->channel > 0)
        channel = juce::jlimit (1, 16, ctx.voice->channel);
    else if (pl.channel > 0)
        channel = pl.channel;
    const double leadSteps = stepPpq > 0.0 ? fireLead / stepPpq : 0.0;
    const bool pitched = act.mode != Mode::Drum && act.mode != Mode::Chord;
    const int sIdx = juce::jlimit (0, 63, stepIdx);

    // Act-level octave transpose rolls into the same offset.
    const int totalSemiOffset = pl.transposeSemis + 12 * act.octaveTranspose + ctx.semis
                              + (pitched ? mods.semis + inputSemis (act) : 0);
    const int liveDegrees     = pitched ? mods.degrees + inputDegrees (act) + lfoDegrees : 0;

    // Drum mode: precompute whether any lane is soloed so we can apply a
    // solo/mute filter to each lane as we resolve pitches.
    bool anyDrumSoloed = false;
    if (act.mode == Mode::Drum)
        for (const auto& lane : act.drum.lanes)
            if (lane.soloed) { anyDrumSoloed = true; break; }

    // Drum lane lookup: returns the lane matching a pitch, or nullptr.
    auto findDrumLane = [&act] (int pitch) -> const DrumLane*
    {
        for (const auto& lane : act.drum.lanes)
            if (lane.midiNote == pitch) return &lane;
        return nullptr;
    };

    // Resolve the actual MIDI pitches to emit, based on mode. Also returns a
    // per-note velocity multiplier for Drum-lane scaling (1.0 elsewhere) and
    // an optional channel override (-1 = use act.midiChannel).
    // Arp pool: built ONCE per step fire, not once per note per ratchet.
    // buildArpPools scans all 64 steps, allocates a vector per non-empty
    // step, and sorts three times; heldChord.snapshot() additionally takes a
    // std::mutex that the UI thread also touches. Doing that inside the fire
    // loop meant a 1/16 grid with a 1/32 arp and ratchet 2 issued roughly a
    // thousand heap operations and four mutex acquisitions per step, on the
    // audio thread, inside the state spinlock.
    ArpPools arpPools;
    if (act.mode == Mode::Arp)
        arpPools = buildArpPools (act, heldChord.snapshot());

    // Fills `resolveScratch` rather than returning a vector by value, which
    // was a malloc and a free per note per ratchet fire.
    using Resolved = ResolvedNote;
    auto& result = resolveScratch;

    // Song-wide chord track: read once per fire, applied to every pitch.
    const Act* chordSrc = chordTrackFor (project, activeActIndex.load());
    const ChordAt chordNow = chordSrc != nullptr ? chordTrackAt (*chordSrc, fireBoundaryPpq - bars.anchorPpq) : ChordAt{};
    const KeyChange keyChange = pitched ? keyChangeFor (project, act, outer) : KeyChange{};
    auto resolvePitches = [&] (const Note& n) -> void
    {
        result.clear();
        switch (act.mode)
        {
            case Mode::Mono:
            case Mode::Poly:
                result.push_back ({ juce::jlimit (0, 127, n.pitch), 1.0f, -1 });
                break;

            case Mode::Drum:
            {
                int p = juce::jlimit (0, 127, n.pitch);
                if (auto* lane = findDrumLane (p))
                {
                    // Respect per-lane mute/solo. Solo dominates: if any lane
                    // is soloed, only soloed lanes play.
                    if (lane->muted || ((mods.lanesOff >> (lane - act.drum.lanes.data())) & 1) != 0) break;
                    if (anyDrumSoloed && ! lane->soloed) break;
                    result.push_back ({ p, juce::jmax (0.0f, lane->velocityScale),
                                        lane->channelOverride });
                }
                else
                {
                    // Unknown pitch — emit as-is at 1.0 scale on Act channel.
                    result.push_back ({ p, 1.0f, -1 });
                }
                break;
            }

            case Mode::Arp:
            {
                // Arp v2: each note in step.notes carries a real pitch (placed
                // on the piano-roll grid like Poly). The pattern selector
                // decides which pool position fires next:
                //
                //   AsPlaced   — walk pool in PLACEMENT order (left-to-right
                //                grid scan, then bottom-to-top for stacks).
                //   Up/Down/UpDown — sorted-ascending pool walk.
                //   Random     — uniform random.
                //   RandomWalk — random ±1 step from the previous index.
                //   Pedal      — alternate between root (pool[0]) and walk-up.
                //   Converge   — outside-in: low, high, low+1, high-1, ...
                //   Diverge    — inside-out from the centre.
                // Pool + pattern resolution live in ArpHelpers.h (shared with
                // the MIDI exporter so a dragged .mid walks the pool exactly
                // like live playback). The Sequencer owns the fire counter,
                // last-index memory, and uses the system RNG.
                auto pat = act.arp.pattern;
                const auto& pools = arpPools;   // built once above, per fireStep

                const auto& walkPool = (pat == ArpPattern::AsPlaced)
                                       ? pools.placedPool : pools.sortedPool;
                if (walkPool.empty()) break;

                int sz  = (int) walkPool.size();
                // The Sequencer's OWN Random, not getSystemRandom(). JUCE's
                // system Random is a plain function-local static, not
                // thread_local, and its own header says it is not
                // thread-safe: using it here raced the message thread and
                // every other JUCE plugin in the host over one shared seed.
                int idx = arpIndexFor (pat, arpFireCounter, sz, lastArpIdx, random);
                ++arpFireCounter;
                lastArpIdx = idx;
                int p = walkPool[juce::jlimit (0, sz - 1, idx)];
                result.push_back ({ juce::jlimit (0, 127, p), 1.0f, -1 });

                if (step.chordStab)
                {
                    // chordStab override: flush all pool notes simultaneously.
                    result.clear();
                    for (int pp : pools.sortedPool)
                        result.push_back ({ juce::jlimit (0, 127, pp), 1.0f, -1 });
                }
                break;
            }

            case Mode::Chord:
            {
                // Per-note overrides win when set (not -1 / sentinel) — lets
                // a single grid cell override the Act's voicing and octave.
                int  octOv  = (n.chordOctaveOverride > -90) ? n.chordOctaveOverride : -1;
                auto vcOv   = (n.chordVoicingOverride < 0)
                                ? (ChordVoicing) -1
                                : (ChordVoicing) n.chordVoicingOverride;
                auto chordPitches = buildChord (act, juce::jmax (0, n.pitch),
                                                octOv, vcOv);
                for (int p : chordPitches)
                    result.push_back ({ juce::jlimit (0, 127, p), 1.0f, -1 });
                break;
            }
        }
    };

    // In Arp mode every column with any placed note is just a TRIGGER for the
    // arpeggiator — not a polyphonic stack. Multiple notes per column define
    // the pool, but a single trigger should fire exactly one pool note.
    // Without this guard, a 4-note column would emit 4 stacked note-ons per
    // step (same pitch via the pattern walk), making the arp feel too dense.
    // Applies to all patterns including AsPlaced now that AsPlaced walks the
    // pool in placement order rather than firing the placed pitch literally.
    bool arpSingleTrigger = (act.mode == Mode::Arp);

    // A build-up counts how often the step really played, per drum lane.
    auto countBit = [&] (int pitch)
    {
        if (laneMask == kAllLanesMask) return (int) kOrphanLaneBit;
        const int li = drumLaneIndexForPitch (act, pitch);
        return li < 0 ? (int) kOrphanLaneBit : li;
    };
    juce::uint32 played = 0;
    bool elseSent = false;      // a replacement drum plays once, not once per note

    if (pl.program >= 0 && lastProgram[(size_t) channel] != pl.program)
    {
        midi.addEvent (juce::MidiMessage::programChange (channel, pl.program), sampleOffset);
        lastProgram[(size_t) channel] = pl.program;
    }
    bool shapeSent = false;
    auto skipped = [&] (const Note& n, int r)
    {
        if (watch != nullptr && r == 0)
            watch->events.push_back ({ currentSamplePosition + sampleOffset, stepSamples * (act.mode == Mode::Drum ? 1.0 : juce::jmax (1, n.lengthSteps) * n.gate),
                                       n.velocity, sIdx, n.pitch, n.pitch, 0, 1, false });
    };

    for (int r = 0; r < mostFires; ++r)
    {
        bool firedThisRatchet = false;

        for (const auto& written : step.notes)
        {
            Note n = written;
            bool otherwise = ctx.otherwise;
            if (arpSingleTrigger && firedThisRatchet) break;
            // Polymeter: this fire only carries the lanes in laneMask.
            if (! noteInLaneMask (act, n, laneMask)) continue;
            // Each drum of a step has its own number of repeats.
            const int totalFires = ratchetFor (noteRepeats (act.mode, step, written)) * firesPerRepeat;
            if (r >= totalFires) continue;
            // Later repeats go through the event queue: they are spaced in
            // musical time and usually belong to a later buffer.
            const RatchetHit hit = ratchetShapeAt (step, r, totalFires, ratchetSpan);
            // Per-note probability roll — independent per note within a step,
            // so a 100% kick can coexist with a 30% snare ghost on the same
            // column. An LFO routed at "probability" biases the roll up or
            // down. Skip emitting this note if the roll fails.
            if (! densityKeeps (act, sIdx, n.velocity, mods.density)) { skipped (written, r); continue; }
            const float effProb = juce::jlimit (0.0f, 1.0f, (maybeChance (pl.chance >= 0.0f ? pl.chance : n.probability, mods.maybe) + lfoProb) * mods.chance);
            // Locked chance: this note's pass (its lane's counter in a
            // polymetric Act) picks a repeatable roll; each ratchet sub-fire
            // keeps its own roll, as it does when free.
            const bool locked = chanceLocked (act);
            int lockPass = 0;
            if (locked)
            {
                int pc = ctx.voice != nullptr ? ctx.pass : stepPlayCount[(size_t) sIdx];
                if (laneMask != kAllLanesMask)
                {
                    const int li = drumLaneIndexForPitch (act, n.pitch);
                    pc = lanePlayCount[(size_t) (li < 0 ? kOrphanLaneBit : li)][(size_t) sIdx];
                }
                lockPass = chancePass (pc, act.chanceLoop);
            }
            const int noteKey = (n.pitch & 0xFF) | (r << 8);
            if (effProb < 1.0f)
            {
                const float roll = locked
                    ? chanceUnit (chanceKey (act.chanceSeed, activeActIndex.load(), chanceStep (act, sIdx),
                                             noteKey, lockPass, kSaltNoteProb))
                    : random.nextFloat();
                if (roll > effProb)
                {
                    skipped (written, r);
                    if (otherwise || ! fx.hasElse) continue;
                    otherwise = true;
                }
            }

            const auto* lane = act.mode == Mode::Drum ? findDrumLane (written.pitch) : nullptr;
            const int ticks = act.mode == Mode::Arp || (lane != nullptr && laneLength (act, *lane) != actLength (act)) ? 1 : stepTicks;
            const int bit = countBit (written.pitch);
            if (otherwise && act.mode == Mode::Drum && fx.elsePitch >= 0)
            {
                if (elseSent && r == 0) continue;
                elseSent = true;
                n.pitch = fx.elsePitch;
            }
            const int grown = otherwise || ! fx.accumulates() ? 0
                            : accumulatorSteps (fx, ctx.voice != nullptr ? ctx.pass - 1
                                                                         : accumCount[(size_t) bit][(size_t) sIdx]);

            resolvePitches (n);
            if (ctx.voice != nullptr)
                for (auto& r2 : resolveScratch)
                    r2.pitch = canonPitch (r2.pitch, act, *ctx.voice, ctx.axis);
            if (chordNow.valid)
                for (auto& r : resolveScratch)
                    r.pitch = followPitch (r.pitch, act, chordNow, act.chordFollow);
            const auto& pitches = resolveScratch;
            if (pitches.empty()) skipped (written, r);        // a muted drum
            // In Arp mode with a walking pattern, the visual lengthSteps of
            // a placed note describes how many arp TRIGGERS it should produce
            // (one per covered column) — not the gate of a single note. So
            // each fire here is a single-step note regardless of n.lengthSteps;
            // the next column fires the next pool position via the fill-in
            // path in onActStepAdvance.
            const int noteTicks = arpSingleTrigger || act.mode == Mode::Drum
                                ? ticks * (act.mode == Mode::Drum ? juce::jmax (1, n.lengthSteps) : 1)
                                : columnsToTicks (act, ctx.raw, n.lengthSteps, ctx.reverse);
            const double hitScale = act.mode == Mode::Arp ? (double) stepTicks : (double) ticks;
            const double baseSteps = totalFires == 1 ? (double) noteTicks : hit.length * hitScale;
            // Only the last repeat of a ratchet slides. A canon voice sharing
            // the lead's channel never does: the two would steal each other's
            // notes.
            const bool applySlide = act.mode == Mode::Mono && n.slide && r == totalFires - 1
                                 && (ctx.voice == nullptr || channel != juce::jlimit (1, 16, act.midiChannel));

            int resIdx = 0;
            for (const auto& res : pitches)
            {
                // Velocity pipeline:
                //   raw (from note) -> curve+jitter -> drum-lane scale -> PLock
                //   override (if any) -> [0,1] clamp
                juce::Random* velRng = &random;
                if (locked && act.velocityJitter > 0.0f)
                {
                    lockRandom.setSeed ((juce::int64) chanceKey (act.chanceSeed, activeActIndex.load(),
                                                                 chanceStep (act, sIdx), noteKey | (resIdx << 16),
                                                                 lockPass, kSaltVelJitter));
                    velRng = &lockRandom;
                }
                ++resIdx;
                float v = applyVelocityCurve (n.velocity, accentStep (act, sIdx),
                                              act.velocityCurve,
                                              act.velocityJitter,
                                              *velRng);
                v *= res.velScale;
                if (pl.overrideVelocity) v = pl.velocity;
                else if (const float slid = slidingVelocity (act, sIdx); slid >= 0.0f) v = slid;
                v += fx.accVel * (float) grown;
                if (otherwise) v *= fx.elseVel;
                v *= hit.velScale * mods.velocity * keyVelocityScale;
                if (ctx.voice != nullptr) v *= juce::jlimit (0.0f, 1.0f, ctx.voice->level);
                // Vel Follow slots track the PRE-modulation velocity — feeding
                // the post-LFO value back would make a follower routed at
                // Velocity modulate its own input (stuck at the clamp rail).
                const float vPre = juce::jlimit (0.0f, 1.0f, v);
                v += lfoVel;                                 // LFO velocity mod
                v = juce::jlimit (0.0f, 1.0f, v);

                // Gate: P-lock absolute override wins over note.gate, then
                // the LFO gate mod offsets whichever value won.
                float gate = pl.overrideGate ? pl.gate : n.gate;
                gate = juce::jlimit (0.05f, 1.0f, gate + lfoGate);

                // Pitch: apply transpose/octave offset (Mono/Poly/Drum/Chord).
                // Arp's held-chord resolution already accounts for octave
                // range, so we only apply the P-lock offset there.
                const int degrees = pitched ? pl.transposeDegrees + hit.degrees + liveDegrees
                                            + fx.accDeg * grown + (otherwise ? fx.elseDeg : 0) : 0;

                // The step's own channel lock wins, then the drum lane's.
                const int emitChan = pl.channel <= 0 && res.channelOverride > 0
                                   ? juce::jlimit (1, 16, res.channelOverride) : channel;

                // Everything from here on is in steps from the beat.
                double hold = baseSteps * (double) gate * (double) mods.length;
                if (applySlide)
                    hold = slideHoldSteps (act, ctx.raw, sIdx, totalFires == 1 ? noteTicks : ratchetSpan * ticks,
                                           modSwing (act, juce::jlimit (0.0f, 1.0f, act.microTiming), mods.swing, outer.swing), ctx.reverse)
                         - (totalFires == 1 ? 0.0 : hit.start * hitScale);
                // A strummed chord ends together, however late a note began.
                const double late = strumDelay (act, step, written, strum) * (totalFires == 1 ? 1.0 : juce::jmin (1.0, hit.length));
                hold = juce::jmax (juce::jmin (hold, 0.05), hold - late);
                const double at = leadSteps + hit.start * hitScale + late;

                StepFx ornament = fx;
                if (otherwise) ornament.orn = Ornament::None;
                NoteHit hits[kMaxNoteHits];
                // A drum has no length of its own: a roll fills the step.
                const int nHits = ornamentHits (act, ornament, written.pitch,
                                                act.mode == Mode::Drum && fx.orn == Ornament::Trill ? baseSteps : hold,
                                                leadSteps, r == 0, totalFires > 1, hits);
                const bool bends = ! otherwise && ! shapeSent && fx.shape != NoteShape::None
                                && (ctx.voice == nullptr || channel != juce::jlimit (1, 16, act.midiChannel));
                for (int h = 0; h < nHits; ++h)
                {
                    const auto& nh = hits[h];
                    const int emitPitch = juce::jlimit (0, 127, keyChange.apply (shiftDegrees (res.pitch, act, degrees + (pitched ? nh.degrees : 0))
                                                                                 + totalSemiOffset));
                    const bool slides = applySlide && nh.last;
                    if (watch != nullptr && h == 0)
                        watch->events.push_back ({ currentSamplePosition + sampleOffset + (int64_t) std::llround (at * stepSamples),
                                                   hold * stepSamples, v, sIdx, written.pitch,
                                                   juce::jlimit (0, 127, shiftDegrees (res.pitch, act, degrees)), r, totalFires, true });
                    emitNote (emitChan, emitPitch, juce::jlimit (0.0f, 1.0f, v * nh.vel), nh.hold * stepSamples, sampleOffset,
                              (at + nh.at) * stepSamples, midi, slides,
                              slides && nHits == 1 && act.slideStyle == kSlideBend
                                     && ! (fx.shape != NoteShape::None && fx.shapeDest == kShapeBend));
                }
                // One movement per step, as long as its first note.
                if (bends && r == 0)
                {
                    shapeSent = true;
                    const double whole = totalFires == 1 ? hold : (double) (ratchetSpan * ticks);
                    beginSweep ({ fx.shapeDest, fx.shape, fx.shapeAmt, 0.0f, 0.0f }, emitChan,
                                currentSamplePosition + sampleOffset + (int64_t) std::llround (at * stepSamples),
                                (int64_t) std::llround (whole * stepSamples), -1);
                }
                lfoEngine.noteVelocity (lfoActIdx, vPre);    // feed Vel Follow slots
                firedThisRatchet = true;
                if (r == 0 && ctx.voice == nullptr) noteHeard (act, n.pitch, stepTicks);
                if (! otherwise) played |= 1u << bit;
            }
        }
    }

    if (ctx.voice == nullptr)
        for (int b = 0; b <= kOrphanLaneBit; ++b)
            if ((played >> b) & 1u) ++accumCount[(size_t) b][(size_t) sIdx];
}

void Sequencer::emitScheduledNoteOffs (int lookAheadSamples, juce::MidiBuffer& midi, bool andNow)
{
    const int64_t bufferEnd = currentSamplePosition + (int64_t) lookAheadSamples;
    const int lastOffset = juce::jmax (0, andNow ? lookAheadSamples : lookAheadSamples - 1);
    auto offsetOf = [&] (int64_t ts)
    { return juce::jlimit (0, lastOffset, (int) (ts - currentSamplePosition)); };

    auto sendOffsUpTo = [&] (int64_t limit)
    {
        for (auto it = pendingNoteOffs.begin(); it != pendingNoteOffs.end(); )
        {
            if (it->sampleTimestamp <= limit)
            {
                midi.addEvent (juce::MidiMessage::noteOff (it->channel, it->note),
                               offsetOf (it->sampleTimestamp));
                it = pendingNoteOffs.erase (it);
            }
            else ++it;
        }
    };

    // Events due strictly inside the stretch, each after the note-offs that
    // come before it. startNote can schedule more (a bend sweep), so take the
    // front one at a time.
    // andNow: also the ones due exactly at the end, before a step that starts
    // there. Of an echo and a new note on one key at once, the new note stays.
    while (pendingEventCount > 0 && pendingEvents[0].sampleTimestamp < bufferEnd + (andNow ? 1 : 0))
    {
        const PendingEvent e = pendingEvents[0];
        --pendingEventCount;
        for (int i = 0; i < pendingEventCount; ++i)
            pendingEvents[(size_t) i] = pendingEvents[(size_t) (i + 1)];
        sendOffsUpTo (e.sampleTimestamp);
        startNote (e, offsetOf (e.sampleTimestamp), midi);
    }
    sendOffsUpTo (bufferEnd);
}

} // namespace gridtheory
