// Sequencer.cpp

#include "Sequencer.h"
#include "ChordTrack.h"
#include "ScaleUtil.h"
#include "ChordUtil.h"
#include "SeqHelpers.h"
#include "ArpHelpers.h"
#include "ActVoices.h"
#include <algorithm>
#include <limits>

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
    resolveScratch.reserve (64);
    pendingNoteOffs.reserve (256);
    loopScratch.notes.reserve (32);
    loopScratch.pLocks.reserve (16);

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

    currentSamplePosition = 0;
    internalPpq = 0.0;
    midiSlaveClocks = 0;
    midiSlavePlaying = false;
    midiSlaveLastClockMs = 0.0;
    midiSlaveLastPpq = 0.0;
    wasPlayingAnySource = false;
    pendingNoteOffs.clear();
    pendingEventCount = 0;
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
    activeActIndex   = project.blockSequencerEnabled
                           ? 0
                           : juce::jlimit (0, (int) project.acts.size() - 1, editorFocusActIndex);
    activeBlockIndex = currentBlockIndex;
    currentSongCell  = 0;
    currentBlockCell = 0;
    currentActStep   = 0;
    currentActRaw    = 0;
    songRawAdvance       = 0;
    songCellCellsElapsed = 0;
    songCellBarsElapsed  = 0.0;
    blockAnchorPpq = 0.0;
    actAnchorPpq   = 0.0;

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
        enterSongCell (0, 0.0, false);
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
        blockCellPrevFired.fill (false);           // fresh PREV history for the new section

        // Re-anchor both layers at the switch: the new Block starts at its
        // first cell HERE, and the stamped Act restarts at step 0 HERE —
        // positions no longer inherit the global timeline's modulo.
        const auto& tb = project.blocks[(size_t) target];
        const double cellPpq = 4.0 / (double) juce::jmax (1, tb.seqRateDivision);
        blockAnchorPpq = alignToGrid
            ? std::floor (anchorPpq / cellPpq + 1.0e-9) * cellPpq
            : anchorPpq;
        actAnchorPpq = blockAnchorPpq;
    }
    project.blocks[target].playCount++;            // active this Song cell (stamped OR carried)

    songCellCellsElapsed = 0;
    songCellBarsElapsed  = 0.0;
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
        if (pendingEvents[(size_t) i].note < 0) bent |= 1u << pendingEvents[(size_t) i].channel;
    pendingEventCount = 0;
    for (int ch = 1; ch <= 16; ++ch)
        if ((bent >> ch) & 1u) midi.addEvent (juce::MidiMessage::pitchWheel (ch, 8192), sampleOffset);

    for (int ch = 1; ch <= 16; ++ch)
        midi.addEvent (juce::MidiMessage::allNotesOff (ch), sampleOffset);
}

void Sequencer::forceSwitchToAct (int actIdx)
{
    if (actIdx < 0 || actIdx >= (int) project.acts.size()) return;
    int prev = activeActIndex.load();
    if (prev != actIdx)
    {
        project.acts[prev].playCount = 0;
        clearStepPrevFired();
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
    for (const auto meta : input)
    {
        const auto& m = meta.getMessage();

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
            if (act.mode == Mode::Arp)
                heldChord.noteOn (m.getNoteNumber());
        }
        else if (m.isNoteOff())
        {
            if (act.mode == Mode::Arp)
                heldChord.noteOff (m.getNoteNumber());
        }
    }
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

    if (! isPlaying)
    {
        if (wasPlayingLastBlock)
        {
            emitAllNoteOffsNow (outputMidi, 0);
            if (externalOnlyMidi != nullptr)
                externalOnlyMidi->addEvent (juce::MidiMessage::midiStop(), 0);
        }
        wasPlayingLastBlock = false;
        wasPlayingAnySource = false;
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
        resetPlayState (! project.loopRestartsTrigs);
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
    }
    lastBlockStartPpq = ppqPosition;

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
    if (! songModeEnabled)
        blockAnchorPpq = 0.0;
    if (! project.blockSequencerEnabled)
    {
        blockAnchorPpq = 0.0;
        actAnchorPpq   = 0.0;
    }

    samplesPerQuarter = sampleRate * 60.0 / bpm;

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

    // Host cycle wrapping INSIDE this buffer (Logic does not split buffers
    // at the cycle end): render up to the cycle end, restart the pattern
    // softly, then render the remainder from the cycle start, with sample
    // offsets continuing where the first part stopped.
    if (hostLooping && windowStart < hostLoopEnd - 1.0e-9 && windowEnd > hostLoopEnd + 1.0e-9)
    {
        const double overflow = juce::jmin (windowEnd - hostLoopEnd,
                                            hostLoopEnd - hostLoopStart);
        renderWindow (windowStart, hostLoopEnd, ppqPosition, bpm,
                      numSamples, globalMute, outputMidi, externalOnlyMidi);
        resetPlayState (! project.loopRestartsTrigs);
        const double origin2 = hostLoopStart - (hostLoopEnd - ppqPosition);
        windowEnd = hostLoopStart + overflow;
        renderWindow (hostLoopStart, windowEnd, origin2, bpm,
                      numSamples, globalMute, outputMidi, externalOnlyMidi);
        lastBlockWrappedLoop = true;
    }
    else
    {
        renderWindow (windowStart, windowEnd, ppqPosition, bpm,
                      numSamples, globalMute, outputMidi, externalOnlyMidi);
    }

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

    double blockCellPpq = (block.seqRateDivision <= 0) ? 4.0 : 4.0 / (double) block.seqRateDivision;
    auto& currentAct = project.acts[activeActIndex.load()];
    double actStepPpq = 4.0 / (double) juce::jmax (1, currentAct.seqRateDivision);

    // Song cell rate is bars (quarters * 4) * bars-per-cell. For simplicity at v0.1
    // Song cell advances when the active Block has played its cycles-count number of full cycles.
    // We emit a song-advance pseudo-boundary at Block cycle completion.

    // Boundaries carry the EFFECTIVE fire time (swing + per-step nudge
    // applied) plus the unswung base ppq. Indices are derived at EXECUTION
    // time from (base - layer anchor), so a song-driven Block switch earlier
    // in the same walk re-maps everything after it correctly.
    //
    // The window is inclusive-left [windowStart, windowEnd): consecutive
    // audio blocks tile the timeline exactly, so a boundary landing exactly
    // on a block edge fires once (the old strictly-after scan needed a
    // restart special-case AND silently dropped swung notes whose shifted
    // time fell past the window end — they were never rescanned).
    // `boundaries` is a member (see Sequencer.h): clear() keeps the capacity,
    // so after the first few blocks this stops allocating entirely. It used
    // to be a local with reserve(32), i.e. a malloc and free every callback.
    boundaries.clear();

    // When blockSequencerEnabled is false, the user wants the currently-
    // edited Act to loop in isolation — no Block-driven switching. The
    // editor's setCurrentActIndex calls forceSwitchToAct, so activeActIndex
    // already follows the focus; we just need to skip block boundary
    // emission so the Sequencer doesn't try to switch acts on its own.
    bool blockSeqOn = project.blockSequencerEnabled;

    if (blockSeqOn && ! block.freeze)
    {
        int raw = juce::jmax (0, (int) std::ceil (
                      (windowStart - blockAnchorPpq) / blockCellPpq - 1.0e-9));
        for (;; ++raw)
        {
            const double eff = blockAnchorPpq + (double) raw * blockCellPpq;
            if (eff >= windowEnd) break;
            if (eff >= windowStart)
                boundaries.push_back ({ eff, eff, 1, kAllLanesMask, {} });
        }
    }

    // Act step boundaries — swing + per-step timing nudge shift the audible
    // fire time by up to +/- half a step, so scan a widened base range and
    // keep only the boundaries whose EFFECTIVE time lands in this window.
    // On a split grid those halves are of the original, longer step.
    const double reach = gridSplitOf (currentAct);
    //
    // Per-lane rate: each distinct lane clock gets its own walk on its own
    // step grid (lane step = Act step * den / num), anchored at the same
    // actAnchorPpq so a retrigger restarts every clock together. Swing and
    // nudge are measured in the clock's own step. An Act with no lane rates
    // has only the unity clock, i.e. the original walk.
    {
        LaneClock clocks[kMaxDrumLanes + 1];
        const int nClocks = actLaneClocks (currentAct, clocks);
        // Polymeter: lanes on different steps at the same raw counter get one
        // boundary each, because each step carries its own timing nudge. A
        // non-polymetric Act always yields a single all-lanes group, so this
        // is the original one-boundary-per-step walk.
        LaneStepGroup groups[kMaxDrumLanes + 1];
        for (int ci = 0; ci < nClocks; ++ci)
        {
            const LaneClock clk = clocks[ci];
            const double stepPpq = actStepPpq * clk.actStepsPerLaneStep();
            const int rawLo = juce::jmax (0, (int) std::ceil (
                (windowStart - actAnchorPpq - reach * stepPpq) / stepPpq - 1.0e-9));
            const int rawHi = (int) std::floor (
                (windowEnd - actAnchorPpq + 0.5 * reach * stepPpq) / stepPpq + 1.0e-9);
            for (int raw = rawLo; raw <= rawHi; ++raw)
            {
                const double base = actAnchorPpq + (double) raw * stepPpq;
                const int nGroups = laneStepGroups (currentAct, raw, groups, clk);
                for (int gi = 0; gi < nGroups; ++gi)
                {
                    // Swing per group: lanes with their own swing are
                    // grouped apart (see laneStepGroups).
                    const double swing = actSwingPpq (currentAct, raw, stepPpq, groups[gi].swing);
                    const int stepIdx = groups[gi].stepIdx;
                    const double eff = base + swing
                               + stepNudge (currentAct, stepIdx) * stepPpq;
                    if (eff >= windowStart && eff < windowEnd)
                        boundaries.push_back ({ eff, base, 2, groups[gi].laneMask, clk });
                }
            }
        }
    }

    // Canon voices: one more walk each, on its own clock, starting delaySteps
    // after the lead. Boundaries from the section start onwards are scanned
    // even while the voice is still waiting: onCanonVoice decides whether it
    // has entered yet.
    if (canonActive (currentAct))
        for (int vi = 0; vi < kNumCanonVoices; ++vi)
        {
            const auto& v = currentAct.canon[(size_t) vi];
            if (! v.on) continue;
            const LaneClock clk = canonRate (v);
            const double stepPpq = actStepPpq * clk.actStepsPerLaneStep();
            const double anchor  = actAnchorPpq + canonDelayPpq (v, actStepPpq);
            const int rawLo = (int) std::ceil  ((windowStart - anchor - reach * stepPpq) / stepPpq - 1.0e-9);
            const int rawHi = (int) std::floor ((windowEnd - anchor + 0.5 * reach * stepPpq) / stepPpq + 1.0e-9);
            for (int raw = rawLo; raw <= rawHi; ++raw)
            {
                const double base = anchor + (double) raw * stepPpq;
                if (base < actAnchorPpq - 1.0e-6) continue;
                const int idx = rhythmStepAt (currentAct, canonWrapRaw (currentAct, raw), v.reverse);
                const double eff = base + actSwingPpq (currentAct, raw, stepPpq, currentAct.microTiming)
                                 + stepNudge (currentAct, idx) * stepPpq;
                if (eff >= windowStart && eff < windowEnd)
                    boundaries.push_back ({ eff, base, 3, kAllLanesMask, clk, vi });
            }
        }

    // Stable order: time first, then Block advances BEFORE Act steps at the
    // same instant — a song/block switch at a shared boundary must re-aim
    // the layers before the coincident step fires (so it fires step 0 of
    // the NEW act, not a stale index of the old one).
    std::sort (boundaries.begin(), boundaries.end(),
               [] (const Boundary& a, const Boundary& b)
               { return a.eff < b.eff || (a.eff == b.eff && a.type < b.type); });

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

    // Boundaries were generated against the buffer-start act's step grid.
    // If a Block advance switches to a DIFFERENT act mid-walk, the remaining
    // pre-generated act boundaries sit on the wrong grid — drop them (the
    // next processBlock rescans on the new grid; at most one buffer of tail
    // is deferred, vs. firing duplicated/mistimed steps now). A SAME-act
    // retrigger keeps the grid spacing, so those boundaries stay valid.
    double actGridInvalidAfter = std::numeric_limits<double>::max();

    for (auto& b2 : boundaries)
    {
        int sampleOffset = (int) std::round ((b2.eff - ppqPosition) * samplesPerQuarter);
        // jmax on the upper bound: a zero-sample render call (pluginval at
        // strictness 5 makes them, and the VST3 wrapper only skips the call
        // when inputs, outputs AND samples are all zero) made this
        // jlimit(0, -1, x), which asserts and then returns -1, feeding a
        // negative sample position straight into MidiBuffer::addEvent.
        sampleOffset = juce::jlimit (0, juce::jmax (0, numSamples - 1), sampleOffset);

        emitScheduledNoteOffs (sampleOffset, outputMidi);
        advanceLfoTo (b2.eff, sampleOffset);

        if (b2.type == 1)
        {
            const int actBefore = activeActIndex.load();
            onBlockCellAdvance (b2.base, sampleOffset, outputMidi);
            if (activeActIndex.load() != actBefore)
                actGridInvalidAfter = juce::jmin (actGridInvalidAfter, b2.base);
            maybeNoteLfoActSwitch();
        }
        else if (b2.type == 2 && ! globalMute)
        {
            if (b2.base > actGridInvalidAfter + 1.0e-9)
                continue;   // stale grid after an act switch — see above

            // Index derived NOW from the current anchor + current Act — a
            // Block advance earlier in this walk may have re-anchored the
            // layer (retrigger) or switched the Act entirely.
            auto& actNow = project.acts[(size_t) activeActIndex.load()];
            const double stepPpqNow = 4.0 / (double) juce::jmax (1, actNow.seqRateDivision)
                                    * b2.clock.actStepsPerLaneStep();
            const double rel = b2.base - actAnchorPpq;
            if (rel < -1.0e-6)
                continue;   // boundary predates the section start — never fire
            const int rawNow = (int) std::llround (rel / stepPpqNow);
            fireBoundaryPpq = b2.base;
            onActStepAdvance (rawNow, b2.laneMask, b2.clock, sampleOffset, outputMidi);
        }
        else if (b2.type == 3 && ! globalMute)
        {
            if (b2.base > actGridInvalidAfter + 1.0e-9)
                continue;
            auto& actNow = project.acts[(size_t) activeActIndex.load()];
            const auto& v = actNow.canon[(size_t) b2.voice];
            if (! v.on || ! actHasVoices (actNow) || b2.base < actAnchorPpq - 1.0e-6)
                continue;
            const double actStep = 4.0 / (double) juce::jmax (1, actNow.seqRateDivision);
            const double rel = b2.base - actAnchorPpq - canonDelayPpq (v, actStep);
            fireBoundaryPpq = b2.base;
            onCanonVoice (b2.voice,
                          (int) std::llround (rel / (actStep * canonRate (v).actStepsPerLaneStep())),
                          sampleOffset, outputMidi);
        }
    }

    advanceLfoTo (windowEnd, juce::jmax (0, numSamples - 1));

    // Publish fractional progress through the current step for the editor's
    // smooth playhead. Derived from the raw ppq (pre-swing) — swing shifts
    // audible fire times, but the visual sweep tracking straight grid time
    // reads better than a rubber-banding cursor.
    {
        const double stepPos = (windowEnd - actAnchorPpq) / juce::jmax (1.0e-9, actStepPpq);
        actStepPhase.store ((float) (stepPos - std::floor (stepPos)),
                            std::memory_order_relaxed);
        actStepPos.store (juce::jmax (0.0, stepPos), std::memory_order_relaxed);
        hostPpq.store (windowEnd, std::memory_order_relaxed);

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
        double next = std::ceil (windowStart / kClockPpq) * kClockPpq;
        if (next <= windowStart + 1e-9) next += kClockPpq;
        while (next < windowEnd)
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
        const auto& scNow  = project.song.cells[(size_t) juce::jlimit (0, 63, currentSongCell.load())];
        const auto& blkNow = project.blocks[(size_t) activeBlockIndex.load()];

        bool due;
        if (scNow.explicitBars.has_value())
            due = songCellBarsElapsed
                    >= (double) juce::jmax (1, *scNow.explicitBars) - 1.0e-6;
        else
            due = songCellCellsElapsed
                    >= juce::jmax (1, blkNow.length) * juce::jmax (1, scNow.cycleCount);

        if (due)
            enterSongCell (++songRawAdvance, basePpq, false);   // may re-anchor both layers

        // Count this arrival against the (possibly just-entered) Song cell.
        // One block cell = 1/seqRateDivision bars (a cell at rate 1 is a full
        // bar; at rate 4 it's a quarter of a bar).
        const auto& blkCount = project.blocks[(size_t) activeBlockIndex.load()];
        songCellCellsElapsed += 1;
        songCellBarsElapsed  += 1.0 / (double) juce::jmax (1, blkCount.seqRateDivision);
    }

    // Which cell arrived? Derived HERE, anchor-relative, using the (possibly
    // just-switched) active Block — a song-driven switch above re-anchored
    // the layer at this very boundary, so the new Block enters at raw cell 0.
    auto& block = project.blocks[activeBlockIndex.load()];
    const double cellPpq = 4.0 / (double) juce::jmax (1, block.seqRateDivision);
    const int rawCell = juce::jmax (0, (int) std::llround ((basePpq - blockAnchorPpq) / cellPpq));
    int cellIdx = juce::jlimit (0, 63,
                      applyTransportMode (rawCell, juce::jmax (1, block.length),
                                          block.transportMode));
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

        if (targetAct != prevAct)
        {
            project.acts[prevAct].playCount = 0;
            activeActIndex = targetAct;
            project.acts[targetAct].playCount++;
            clearStepPrevFired();
            clearStepPlayCounts();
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
                clearStepPrevFired();
                clearStepPlayCounts();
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

void Sequencer::emitCcLanes (const Act& act, int actIndex, int stepIdx,
                             int sampleOffset, juce::MidiBuffer& midi)
{
    if (actIndex != ccLastAct)
    {
        ccLastSent.fill (-1);
        ccLastAct = actIndex;
    }
    const int ch  = juce::jlimit (1, 16, act.midiChannel);
    const int off = juce::jlimit (0, juce::jmax (0, currentBlockNumSamples - 1), sampleOffset);
    for (int li = 0; li < kNumCcLanes; ++li)
    {
        const auto& L = act.ccLanes[(size_t) li];
        if (L.cc < 0 || L.cc > 127) continue;
        const int v = L.values[(size_t) juce::jlimit (0, 63, stepIdx)];
        if (v < 0) continue;
        if (L.cc != ccLastNum[(size_t) li] || ch != ccLastCh[(size_t) li])
            ccLastSent[(size_t) li] = -1;   // a new controller still gets the value once
        if (v == ccLastSent[(size_t) li]) continue;
        midi.addEvent (juce::MidiMessage::controllerEvent (ch, L.cc, juce::jlimit (0, 127, v)), off);
        ccLastSent[(size_t) li] = v;
        ccLastNum [(size_t) li] = L.cc;
        ccLastCh  [(size_t) li] = ch;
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
        const int actStep = juce::jlimit (0, 63, actTransport (act, rawStep, actLength (act)));
        currentActStep = juce::jlimit (0, 63, rhythmStepAt (act, rawStep));
        currentActRaw  = juce::jmax (0, rawStep);

        const int actIdx = activeActIndex.load();
        if (rawStep != ccLastRaw || actIdx != ccLastAct)
        {
            ccLastRaw = rawStep;
            emitCcLanes (act, actIdx, actStep, sampleOffset, midi);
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
                fireLaneGroup (act, juce::jlimit (0, 63, groups[gi].stepIdx),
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

    if (! arpFillIn && (step.muted || step.notes.empty()))
    {
        stepPrevFired[sIdx] = false;
        return;
    }

    // Step-level play counter drives Ratio / ONCE cleanly. Increment per
    // evaluation (not per fire) so Ratio cycles line up with step arrivals.
    stepPlayCount[sIdx] = stepPlayCount[sIdx] + 1;

    const auto& evalStep = arpFillIn ? synthStep : step;

    TrigEvalState st;
    st.playCount     = stepPlayCount[sIdx];
    st.prevFired     = stepPrevFired[sIdx];
    st.onceFiredEver = onceFiredSession[activeActIndex.load()][sIdx];
    st.fillActive    = fillActive;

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
    bool fires = evaluateTrig (evalStep.trig, st, *trigRng, onceUpdated);
    onceFiredSession[activeActIndex.load()][sIdx] = onceUpdated;
    stepPrevFired[sIdx] = fires;

    if (! fires) return;

    FireContext ctx;
    ctx.raw = rawStep;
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
    const int sIdx = juce::jlimit (0, 63, rhythmStepAt (act, raw, v.reverse));
    canonStep[(size_t) voice].store (sIdx, std::memory_order_relaxed);

    const auto& step = assembleStep (act, raw, loopScratch, v.reverse);
    auto& prev = canonPrevFired[(size_t) voice][(size_t) sIdx];
    if (! stepIsOnset (step)) { prev = false; return; }

    TrigEvalState st;
    st.playCount     = raw / juce::jmax (1, transportPeriod (act, rhythmLength (act))) + 1;
    st.prevFired     = prev;
    st.onceFiredEver = st.playCount > 1;
    st.fillActive    = fillActive;
    juce::Random* rng = &random;
    if (chanceLocked (act))
    {
        lockRandom.setSeed ((juce::int64) chanceKey (act.chanceSeed, actIdx, chanceStep (act, sIdx), 0,
                                                     chancePass (st.playCount, act.chanceLoop),
                                                     kSaltStepTrig));
        rng = &lockRandom;
    }
    bool unusedOnce = false;
    prev = evaluateTrig (step.trig, st, *rng, unusedOnce);
    if (! prev) return;

    FireContext ctx;
    ctx.voice   = &v;
    ctx.axis    = canonAxis (act);
    ctx.pass    = st.playCount;
    ctx.raw     = raw;
    ctx.reverse = v.reverse;
    fireStep (step, act, sIdx, kAllLanesMask, sampleOffset, midi,
              canonRate (v).actStepsPerLaneStep(), ctx);
}

void Sequencer::fireLaneGroup (const Act& act, int sIdx, juce::uint32 laneMask,
                               double stepScale, int sampleOffset, juce::MidiBuffer& midi)
{
    const auto& step = act.steps[(size_t) sIdx];

    bool anyNote = false;
    if (! step.muted)
        for (const auto& n : step.notes)
            if (noteInLaneMask (act, n, laneMask)) { anyNote = true; break; }

    if (! anyNote)
    {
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
    const auto& tc = step.trig;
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
        fireStep (step, act, sIdx, firedMask, sampleOffset, midi, stepScale, {});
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
    PendingEvent e;
    e.sampleTimestamp = currentSamplePosition + sampleOffset
                      + (int64_t) std::llround (juce::jmax (0.0, delaySamples));
    e.channel = juce::jlimit (1, 16, channel);
    e.note    = juce::jlimit (0, 127, pitch);
    e.value   = juce::jlimit (1, 127, (int) std::round (vel * 127.0f));
    e.length  = (int64_t) std::llround (juce::jmax (1.0, holdSamples));
    e.slide   = slide;
    e.bend    = bend;
    if (delaySamples <= 0.0) startNote (e, sampleOffset, midi);
    else                     schedule (e);
}

// Sends one note-on (or bend) that is due now and books its note-off.
void Sequencer::startNote (const PendingEvent& e, int sampleOffset, juce::MidiBuffer& midi)
{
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
            if (it->slide)
            {
                it->sampleTimestamp = e.sampleTimestamp + e.length;
                it->slide = e.slide;
                return;
            }
            midi.addEvent (juce::MidiMessage::noteOff (e.channel, e.note), sampleOffset);
            pendingNoteOffs.erase (it);
            break;
        }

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
    pendingNoteOffs.push_back ({ e.sampleTimestamp + e.length, e.channel, e.note, e.slide });
}

void Sequencer::fireStep (const GridStep& step, const Act& act, int stepIdx,
                          juce::uint32 laneMask, int sampleOffset, juce::MidiBuffer& midi,
                          double stepScale, const FireContext& ctx)
{
    // Resolve P-locks (step-level + Block-cell-level + Song-cell-level).
    // Precedence: later layer wins on conflicting overrides. Transpose/
    // octave offsets accumulate.
    PLockResolved pl = resolvePLocks (step.pLocks);
    if (activeBlockIndex.load() >= 0
        && activeBlockIndex.load() < (int) project.blocks.size())
    {
        int cellIdx = currentBlockCell.load();
        if (cellIdx >= 0 && cellIdx < (int) project.blocks[activeBlockIndex.load()].cells.size())
        {
            const auto& bcell = project.blocks[activeBlockIndex.load()].cells[cellIdx];
            pl = mergeLocks (pl, resolvePLocks (bcell.pLocks));
        }
    }
    if (songModeEnabled)
    {
        int sCell = currentSongCell.load();
        if (sCell >= 0 && sCell < (int) project.song.cells.size())
            pl = mergeLocks (pl, resolvePLocks (project.song.cells[(size_t) sCell].pLocks));
    }

    // LFO internal modulation — values were advanced to this boundary just
    // before the step fired, so they're sampled at the right musical moment.
    // Bipolar offsets applied on top of the fully-resolved base values.
    const int   lfoActIdx = activeActIndex.load();
    const float lfoVel    = lfoEngine.internalModValue (act, lfoActIdx, lfo_target::velocity);
    const float lfoGate   = lfoEngine.internalModValue (act, lfoActIdx, lfo_target::gate);
    const float lfoProb   = lfoEngine.internalModValue (act, lfoActIdx, lfo_target::probability);

    int ratchet = juce::jlimit (1, 8,
                                pl.overrideRatchet ? pl.ratchet : step.ratchetCount);
    // Arp rate — user picks an absolute musical division (e.g. 1/16, 1/8T).
    // The engine works in "fires per step", so derive the multiplier from
    // the ratio of arp rate to step rate. If the arp rate is slower than
    // the step rate the multiplier clamps to 1 (one fire per step) — true
    // sub-step skipping isn't implemented yet, but in practice users
    // pick an arp rate ≥ step rate which is what musically makes sense.
    int arpRateMul = (act.mode == Mode::Arp) ? arpRateMultiplier (act) : 1;
    int totalFires = ratchet * arpRateMul;
    const int ratchetSpan = ratchetSpanOf (act, step, juce::jlimit (0, 63, stepIdx), pl.overrideRatchet);
    double stepPpq     = 4.0 / (double) juce::jmax (1, act.seqRateDivision)
                       * juce::jlimit (0.25, 4.0, stepScale);
    double stepSamples = stepPpq * samplesPerQuarter;
    int channel = juce::jlimit (1, 16, act.midiChannel);
    if (ctx.voice != nullptr && ctx.voice->channel > 0)
        channel = juce::jlimit (1, 16, ctx.voice->channel);
    const bool pitched = act.mode != Mode::Drum && act.mode != Mode::Chord;
    const int sIdx = juce::jlimit (0, 63, stepIdx);

    // Act-level octave transpose rolls into the same offset.
    const int totalSemiOffset = pl.transposeSemis + 12 * act.octaveTranspose;

    // Drum mode: precompute whether any lane is soloed so we can apply a
    // solo/mute filter to each lane as we resolve pitches.
    bool anyDrumSoloed = false;
    if (act.mode == Mode::Drum)
        for (const auto& lane : act.drum.lanes)
            if (lane.soloed) { anyDrumSoloed = true; break; }

    auto stepsForNote = [] (const Note& n) { return juce::jmax (1, n.lengthSteps); };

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
    const ChordAt chordNow = chordSrc != nullptr ? chordTrackAt (*chordSrc, fireBoundaryPpq) : ChordAt{};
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
                    if (lane->muted) break;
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

    for (int r = 0; r < totalFires; ++r)
    {
        // Later repeats go through the event queue: they are spaced in
        // musical time and usually belong to a later buffer.
        const RatchetHit hit = ratchetShapeAt (step, r, totalFires, ratchetSpan);
        const double delay = r == 0 ? 0.0 : hit.start * stepSamples;

        bool firedThisRatchet = false;

        for (const auto& n : step.notes)
        {
            if (arpSingleTrigger && firedThisRatchet) break;
            // Polymeter: this fire only carries the lanes in laneMask.
            if (! noteInLaneMask (act, n, laneMask)) continue;
            // Per-note probability roll — independent per note within a step,
            // so a 100% kick can coexist with a 30% snare ghost on the same
            // column. An LFO routed at "probability" biases the roll up or
            // down. Skip emitting this note if the roll fails.
            const float effProb = juce::jlimit (0.0f, 1.0f, n.probability + lfoProb);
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
                    continue;
            }

            resolvePitches (n);
            if (ctx.voice != nullptr)
                for (auto& r2 : resolveScratch)
                    r2.pitch = canonPitch (r2.pitch, act, *ctx.voice, ctx.axis);
            if (chordNow.valid)
                for (auto& r : resolveScratch)
                    r.pitch = followPitch (r.pitch, act, chordNow, act.chordFollow);
            const auto& pitches = resolveScratch;
            // In Arp mode with a walking pattern, the visual lengthSteps of
            // a placed note describes how many arp TRIGGERS it should produce
            // (one per covered column) — not the gate of a single note. So
            // each fire here is a single-step note regardless of n.lengthSteps;
            // the next column fires the next pool position via the fill-in
            // path in onActStepAdvance.
            int effectiveSteps = arpSingleTrigger ? 1 : stepsForNote (n);
            double baseDur = (totalFires == 1)
                ? (stepSamples * (double) effectiveSteps)
                : hit.length * stepSamples;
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
                v *= hit.velScale;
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
                const int degrees = pitched ? pl.transposeDegrees + hit.degrees : 0;
                int emitPitch = juce::jlimit (0, 127, shiftDegrees (res.pitch, act, degrees)
                                                      + totalSemiOffset);

                // Per-lane channel override for drums — lane.channelOverride
                // > 0 wins over the Act's channel.
                int emitChan = (res.channelOverride > 0)
                               ? juce::jlimit (1, 16, res.channelOverride)
                               : channel;

                double hold = baseDur * (double) gate;
                if (applySlide)
                    hold = (totalFires == 1 ? slideHoldSteps (act, ctx.raw, sIdx, effectiveSteps)
                                            : slideHoldSteps (act, ctx.raw, sIdx, ratchetSpan) - hit.start)
                         * stepSamples;
                emitNote (emitChan, emitPitch, v, hold, sampleOffset, delay, midi,
                          applySlide, applySlide && act.slideStyle == kSlideBend);
                lfoEngine.noteVelocity (lfoActIdx, vPre);    // feed Vel Follow slots
                firedThisRatchet = true;
            }
        }
    }
}

void Sequencer::emitScheduledNoteOffs (int lookAheadSamples, juce::MidiBuffer& midi)
{
    const int64_t bufferEnd = currentSamplePosition + (int64_t) lookAheadSamples;
    const int lastOffset = juce::jmax (0, lookAheadSamples - 1);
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
    while (pendingEventCount > 0 && pendingEvents[0].sampleTimestamp < bufferEnd)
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
