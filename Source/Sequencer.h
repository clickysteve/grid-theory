// Sequencer.h
//
// Core sequencer engine. v0.1 implementation handles:
//   - Song, Block, Act sequencer layers with independent rates
//   - Empty-cell carry-forward at Song and Block levels
//   - Counter rules + trig condition evaluation at all layers
//   - Mode-aware step firing (Mono, Poly, Drum, Arp, Chord)
//   - Held-chord tracking for Arp mode from incoming MIDI
//   - Audition note queue (UI-driven preview)
//   - LFO evaluation per Act with CC output
//   - Scheduled note-offs with sample-accurate timing

#pragma once

#include "GridTheoryTypes.h"
#include "TrigEval.h"
#include "SeqHelpers.h"
#include "HeldChord.h"
#include "LFOEngine.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace gridtheory
{

class Sequencer
{
public:
    explicit Sequencer (Project& p);

    void prepareToPlay (double sampleRate);
    void reset();
    void allNotesOff (juce::MidiBuffer& midi);

    // Main entry. inputMidi is the host's incoming MIDI (for Arp note tracking).
    // outputMidi is where we write our generated MIDI. externalOnlyMidi, if
    // non-null, receives MIDI Clock / Start / Stop messages bound for an
    // external hardware device (see the processor's external-MIDI-out path).
    void processBlock (juce::MidiBuffer& outputMidi,
                       int numSamples,
                       juce::AudioPlayHead* playHead,
                       double hostBPMFallback,
                       bool globalMute,
                       const juce::MidiBuffer& inputMidi,
                       juce::MidiBuffer* externalOnlyMidi = nullptr);

    int getActiveActIndex()    const { return activeActIndex.load(); }
    int getActiveBlockIndex()  const { return activeBlockIndex.load(); }
    int getCurrentBlockCell()  const { return currentBlockCell.load(); }
    int getCurrentSongCell()   const { return currentSongCell.load(); }
    int getCurrentActStep()    const { return currentActStep.load(); }
    // Raw (pre-transport-mode) Act step counter of the most recent boundary.
    // The grid maps it through each drum lane's own length to draw the
    // per-lane polymeter playheads.
    int getCurrentActRaw()     const { return currentActRaw.load(); }
    bool isPlaying()           const { return wasPlayingAnySource; }

    // Fractional progress (0..1) through the CURRENT Act step, published at
    // the end of every audio block. The editor uses it to draw a smooth
    // sweeping playhead instead of a per-step jump. Freezes on stop.
    float getActStepPhase()    const { return actStepPhase.load (std::memory_order_relaxed); }
    // Continuous position in Act steps since the Act's anchor (UI only):
    // per-lane-rate playheads derive their own lane step from it.
    double getActStepPos()     const { return actStepPos.load (std::memory_order_relaxed); }
    // Host position (ppq) at the end of the last rendered block (UI only):
    // the controller layer reads the chord track at the playhead with it.
    double getHostPpq()        const { return hostPpq.load (std::memory_order_relaxed); }

    // ---- Live MIDI recording ----------------------------------------------
    // While armed, every incoming note (on the Arp input channel filter) is
    // handed to the message thread through a lock-free FIFO: tagged with the
    // playing Act and its continuous Act-step position when the transport
    // runs, or as step input (playing = false) when it is stopped. The audio
    // thread never touches the Project for this; the editor writes the notes.
    struct RecordEvent
    {
        int    act = 0;
        double stepPos = 0.0;      // Act steps since the anchor (live only)
        int    pitch = 60;
        float  velocity = 0.8f;
        bool   noteOn = true;
        bool   playing = false;
    };
    void setRecordArmed (bool armed) { recordArmed.store (armed, std::memory_order_relaxed); }
    bool isRecordArmed() const       { return recordArmed.load (std::memory_order_relaxed); }
    // Message thread: copies up to maxEvents queued events into out.
    int popRecordEvents (RecordEvent* out, int maxEvents)
    {
        int n = 0;
        const auto scope = recFifo.read (juce::jmin (maxEvents, recFifo.getNumReady()));
        for (int i = 0; i < scope.blockSize1; ++i) out[n++] = recBuf[(size_t) (scope.startIndex1 + i)];
        for (int i = 0; i < scope.blockSize2; ++i) out[n++] = recBuf[(size_t) (scope.startIndex2 + i)];
        return n;
    }

    void setCurrentBlockIndex (int idx)
    {
        currentBlockIndex = juce::jlimit (0, 15, idx);
        // In Song mode the SONG owns which Block plays; the user's Block
        // selection is just editing focus. The processor calls this every
        // processBlock, so writing activeBlockIndex unconditionally used to
        // clobber song-driven Block switches on the very next audio block.
        if (! songModeEnabled)
            activeBlockIndex = currentBlockIndex;
    }
    int  getCurrentBlockIndex() const   { return currentBlockIndex; }

    // Editor-focus Act — the Act the user has selected for editing in the
    // panel. Used by reset() to re-aim playback at the right Act after a
    // host-driven loop rewind when SEQ is off (without this, Logic looping
    // back to bar 1 also resets the sequencer to Act A).
    void setEditorFocusAct (int idx) { editorFocusActIndex = juce::jlimit (0, 15, idx); }

    // UI-driven features
    void queueAuditionNote (int midiChannel, int pitch, float velocity);
    void forceSwitchToAct  (int actIndex);

    // Song mode enable/disable
    void setSongModeEnabled (bool e) { songModeEnabled = e; }

    // Steps the separate loops and canon voices are on (UI only), -1 = none.
    int getLoopRhythmStep() const   { return loopRhythmStep.load (std::memory_order_relaxed); }
    int getLoopPitchStep() const    { return loopPitchStep.load (std::memory_order_relaxed); }
    int getLoopVelocityStep() const { return loopVelStep.load (std::memory_order_relaxed); }
    int getCanonStep (int v) const  { return canonStep[(size_t) juce::jlimit (0, kNumCanonVoices - 1, v)]
                                                 .load (std::memory_order_relaxed); }

    // FILL switch (FILL / !FILL trig conditions). The processor pushes the
    // host "fill" parameter in every block, under the state lock.
    void setFillActive (bool f) { fillActive = f; }
    bool isFillActive() const   { return fillActive; }

    // Access held chord for UI display (Arp mode)
    std::vector<int> getHeldChordSnapshot() const { return heldChord.snapshot(); }
    void setArpLatch (bool l) { heldChord.setLatch (l); }

    // LFO engine access — the Settings panel reads display phase/value for
    // the animated previews. Audio thread owns all mutation.
    const LFOEngine& getLFOEngine() const { return lfoEngine; }

    // Last tempo the engine resolved (host, internal or MIDI-slave). The
    // MIDI exporter stamps it into dragged .mid files.
    double getLastKnownBpm() const { return lastBpm.load (std::memory_order_relaxed); }

private:
    Project& project;

    double sampleRate         = 44100.0;
    double samplesPerQuarter  = 22050.0;
    double lastPpqPosition    = -1.0;   // END of the previous scan window
    // START ppq of the previous audio block — rewind detection compares the
    // host position against this (comparing against the window END misfires
    // on MIDI-slave clock-quantised ppq and on downward tempo ramps).
    double lastBlockStartPpq  = -1.0;
    bool   wasPlayingLastBlock = false;
    // The previous buffer straddled the host cycle end and was wrapped
    // internally; lastPpqPosition is then the post-wrap position.
    bool   lastBlockWrappedLoop = false;
    bool   songModeEnabled    = false;
    bool   fillActive         = false;

    // Layer positions
    int currentBlockIndex = 0;                      // user-selected Block (drives Act chain in non-Song mode)
    int editorFocusActIndex = 0;                    // user-selected Act in the editor (sticky across loop rewinds when SEQ is off)
    std::atomic<int> activeBlockIndex { 0 };         // playing Block (set by Song advance)
    std::atomic<int> activeActIndex   { 0 };
    std::atomic<int> currentSongCell  { 0 };
    std::atomic<int> currentBlockCell { 0 };
    std::atomic<int> currentActStep   { 0 };
    std::atomic<int> currentActRaw    { 0 };
    std::atomic<float> actStepPhase   { 0.0f };      // 0..1 within the current step (UI only)
    std::atomic<double> actStepPos    { 0.0 };       // Act steps since anchor (UI only)
    std::atomic<double> hostPpq       { 0.0 };       // host ppq at the last block end (UI only)

    // Recording: this block's captured notes (offset in samples) wait here
    // until the block knows whether it is playing and where the Act is.
    std::atomic<bool> recordArmed { false };
    struct RecPending { int offset; int pitch; float velocity; bool noteOn; };
    std::array<RecPending, 64> recPending {};
    int recPendingCount = 0;
    static constexpr int kRecFifoSize = 512;
    juce::AbstractFifo recFifo { kRecFifoSize };
    std::array<RecordEvent, kRecFifoSize> recBuf {};
    void recPush (const RecordEvent& e)
    {
        const auto scope = recFifo.write (1);
        if (scope.blockSize1 > 0) recBuf[(size_t) scope.startIndex1] = e;
        else if (scope.blockSize2 > 0) recBuf[(size_t) scope.startIndex2] = e;
    }
    // Pending notes as step input (transport stopped, or a block that ended
    // before it knew the Act position).
    void recFlushAsStepInput()
    {
        for (int i = 0; i < recPendingCount; ++i)
        {
            const auto& p = recPending[(size_t) i];
            recPush ({ activeActIndex.load(), 0.0, p.pitch, p.velocity, p.noteOn, false });
        }
        recPendingCount = 0;
    }

    // Song-level counter tracking — same rule as Block→Act counter
    std::array<bool, 64> songCellPrevFired { {} };
    std::array<bool, 64> songCellOnceFired { {} };

    // Block-level trackers
    std::array<bool, 64> blockCellPrevFired { {} };
    std::array<bool, 64> blockCellOnceFired { {} };

    // Act-step trackers (for the CURRENT Act section). Sized at max Act length.
    std::array<bool, 64> stepPrevFired { {} };

    // When true, we're inside a Block cell whose actIndex == kBlockCellBlank.
    // Output is suppressed while this is on. Cleared when a non-blank cell arrives.
    bool silentCell = false;

    // Internal/MIDI-slave clock state. Used when clockSource != HostSync.
    // internalPpq advances sample-accurately each block at internalBPM rate.
    double internalPpq        = 0.0;
    // MIDI-slave state: we increment midiSlaveClocks on every 0xF8 received,
    // and midiSlaveBpmEstimate is derived from recent inter-clock timing.
    int    midiSlaveClocks    = 0;
    bool   midiSlavePlaying   = false;
    double midiSlaveBpmEstimate = 120.0;
    double midiSlaveLastClockMs = 0.0;
    double midiSlaveLastPpq   = 0.0;

    // Transport LED indicator — true when any clock source says we're playing.
    bool wasPlayingAnySource = false;

    // Last resolved tempo — published for the MIDI exporter (UI thread reads).
    std::atomic<double> lastBpm { 120.0 };

    // Per-step play counters (1-based on first evaluation after section start).
    std::array<int, 64> stepPlayCount { {} };

    // Polymeter trig state, per (drum lane, step). Only used when the active
    // Act is polymetric: a lane looping over 12 steps visits step 3 on a
    // different schedule from a 16-step lane, so Ratio and PREV need their
    // own history per lane. Index kOrphanLaneBit (16) holds notes that match
    // no lane. Reset everywhere stepPlayCount / stepPrevFired are.
    std::array<std::array<int,  64>, 17> lanePlayCount { { {} } };
    std::array<std::array<bool, 64>, 17> lanePrevFired { { {} } };

    // Arp v2: a single act-wide counter that ticks every time the arp fires.
    // Drives the pattern index. Resets on act switch / transport restart.
    int arpFireCounter = 0;
    // Last pool index emitted — used by the RandomWalk pattern to step
    // ±1 from the previous fire instead of jumping arbitrarily.
    int lastArpIdx     = 0;

    // Set by forceSwitchToAct (called from the UI thread) when the active
    // Act needs to switch immediately. The audio thread checks this at the
    // start of processBlock and flushes any sounding notes so the previous
    // Act doesn't bleed into the new one.
    std::atomic<bool> pendingPanic { false };

    // Session-level ONCE flags, per (act, step) — 16 acts x 64 step max.
    std::array<std::array<bool, 64>, 16> onceFiredSession { { {} } };
    // ONCE on the per-lane path is per (Act, lane, step): lanes on the same
    // column can fire at different times (own length, rate or swing), and a
    // column-wide flag let only the first of them ever play.
    std::array<std::array<std::array<bool, 64>, kMaxDrumLanes + 1>, 16> laneOnceFired {};

    // ---- Per-layer ppq anchors --------------------------------------------
    // Playhead positions derive from (ppq - anchor) instead of absolute ppq,
    // so a song-driven Block switch (or a Block-cell retrigger) genuinely
    // RESTARTS the layer at the switch boundary instead of landing on
    // whatever global-modulo position the timeline happens to be at. Both
    // are 0 outside Song mode / with SEQ off (global grid, the old behaviour).
    double blockAnchorPpq = 0.0;   // set when the Song switches Blocks
    double actAnchorPpq   = 0.0;   // set on Block-cell retrigger + Song switch

    // Song-cell progress tracking. Arrivals (block-cell advances) and bars
    // are both counted so a cell can be held for N full Block cycles
    // (cycleCount, counted in cell arrivals — robust for every Block
    // transport mode) or for an explicit bar count (explicitBars).
    // songRawAdvance drives the Song's own transport-mode mapping inside
    // the loop region.
    int    songRawAdvance       = 0;
    int    songCellCellsElapsed = 0;
    double songCellBarsElapsed  = 0.0;
    // Edge detector so toggling Song mode ON mid-play (no transport restart)
    // still enters the loop-start cell and applies its Block stamp.
    bool   songModeWasOn        = false;

    // Audition queue — UI thread writes, audio thread reads
    struct AuditionEvent { int channel; int pitch; float velocity; int samplesUntilOff; };
    juce::CriticalSection auditionLock;
    std::vector<AuditionEvent> auditionPending;

    // Scheduled note-offs (both sequencer and audition contribute)
    // slide: the note was held over to slide into the next one, so the same
    // pitch arriving while it sounds is a tie, not a retrigger.
    struct PendingNoteOff { int64_t sampleTimestamp; int channel; int note; bool slide = false; };
    std::vector<PendingNoteOff> pendingNoteOffs;

    // Events still to come: ratchet and arp repeats and pitch-bend sweeps are
    // spaced in musical time, so most of them land in a later buffer than the
    // step that made them. Kept in time order in a fixed array (the audio
    // thread never allocates) and sent by emitScheduledNoteOffs, in order
    // with the note-offs. (They used to be clamped to the end of the current
    // buffer, which squashed every ratchet into a few milliseconds.)
    struct PendingEvent
    {
        int64_t sampleTimestamp = 0;
        int     channel  = 1;
        int     note     = -1;       // -1 = a pitch bend, value in `value`
        int     value    = 0;        // velocity, or the 14-bit bend
        int64_t length   = 0;        // note-on to note-off
        bool    slide    = false;
        bool    bend     = false;    // sweep into this note from the last one
    };
    static constexpr int kMaxPendingEvents = 512;
    std::array<PendingEvent, kMaxPendingEvents> pendingEvents {};
    int  pendingEventCount = 0;
    void schedule  (const PendingEvent& e);
    void startNote (const PendingEvent& e, int sampleOffset, juce::MidiBuffer& midi);

    // Mono-portamento book-keeping: last note-on pitch per channel, so a
    // sliding Mono note can emit a pitch-bend ramp from the previous pitch
    // to the new one (assuming the synth's default +/- 2 semitone bend).
    std::array<int, 17> lastMonoPitch { {} };   // index 1..16 used; 0 unused

    // CC lanes: what each lane last sent (value, controller, channel) and for
    // which Act, so a step only emits on a change and an Act switch or a
    // transport restart re-sends. ccLastRaw stops a polymetric Act with
    // several unity groups on one step from sending twice.
    int ccLastRaw = -1;
    int ccLastAct = -1;
    std::array<int, gridtheory::kNumCcLanes> ccLastSent {}, ccLastNum {}, ccLastCh {};
    void emitCcLanes (const gridtheory::Act& act, int actIndex, int stepIdx,
                      int sampleOffset, juce::MidiBuffer& midi);

    int64_t currentSamplePosition = 0;

    // Number of samples in the block currently being rendered: every event
    // offset is clamped inside it. Events meant for later go through
    // pendingEvents, never through the clamp.
    int currentBlockNumSamples = 0;

    // Reused across blocks so the boundary walk does not malloc a fresh
    // vector on every single audio callback.
    // laneMask: for act boundaries of a polymetric Drum Act, which lanes this
    // boundary fires (see laneStepGroups in SeqHelpers.h). All bits otherwise.
    // clock: the lane step clock an act boundary belongs to (unity = the Act's
    // own grid; per-lane rate adds one walk per distinct clock).
    struct Boundary { double eff; double base; int type; juce::uint32 laneMask;
                      LaneClock clock; int voice = -1; }; // type 1 = block, 2 = act, 3 = canon voice
    std::vector<Boundary> boundaries;

    // Scratch for fireStep's per-note pitch resolution. It used to return a
    // std::vector by value once per note per ratchet fire, which is a malloc
    // and a free on the audio thread for every drum hit.
    struct ResolvedNote { int pitch; float velScale; int channelOverride; };
    std::vector<ResolvedNote> resolveScratch;
    // Host ppq of the Act boundary being executed (unswung): where the
    // chord track is read for Acts that follow it.
    double fireBoundaryPpq = 0.0;

    // Separate loops: the step assembled from them (ActVoices.h).
    GridStep loopScratch;
    // Canon voices: PRE history, and where each one is for the UI (-1 = not
    // playing). loopPitchStep / loopVelStep likewise for the separate loops.
    std::array<std::array<bool, 64>, kNumCanonVoices> canonPrevFired {};
    std::array<std::atomic<int>, kNumCanonVoices> canonStep { { { -1 }, { -1 }, { -1 } } };
    std::atomic<int> loopRhythmStep { -1 }, loopPitchStep { -1 }, loopVelStep { -1 };
    void onCanonVoice (int voice, int rawStep, int sampleOffset, juce::MidiBuffer& midi);

    // What fireStep needs to know about who is playing the step.
    struct FireContext
    {
        const CanonVoice* voice = nullptr;   // nullptr = the lead
        int axis = 60;                       // inversion axis of the voice
        int pass = 0;                        // the voice's own pass, 1-based
        int raw  = 0;
        bool reverse = false;
    };

    juce::Random random;
    // Re-seeded per roll from ChanceHash.h for Acts with locked chance
    // (setSeed is two stores: no allocation, safe on the audio thread).
    juce::Random lockRandom { 0 };
    HeldChord heldChord;
    LFOEngine lfoEngine;

    // Last Act index the LFO engine was told about — lets the audio thread
    // detect Act switches from ANY source (Block advance, UI focus switch,
    // CC-driven select) and apply the per-slot reset-on-switch policy.
    int lfoActIndexLast = 0;

    // Internal operations
    void absorbInputMidi  (const juce::MidiBuffer& input);
    void drainAuditionQueue (juce::MidiBuffer& output, int numSamples);

    // basePpq is the UNSWUNG absolute ppq of the boundary — the cell index is
    // derived inside from (basePpq - blockAnchorPpq) so song-driven switches
    // restart the new Block at its first cell.
    void onBlockCellAdvance (double basePpq, int sampleOffset, juce::MidiBuffer& midi);
    // One contiguous stretch of processBlock's timeline (see Sequencer.cpp).
    void renderWindow (double windowStart, double windowEnd, double ppqPosition,
                       double bpm, int numSamples, bool globalMute,
                       juce::MidiBuffer& outputMidi, juce::MidiBuffer* externalOnlyMidi);
    // reset() minus the sample clock and scheduled note-offs: used when a
    // host cycle wraps, so sounding notes end naturally.
    // keepTrigHistory: leave ratio/PRE/1ST/ONCE counters running (a host
    // cycle wrap with Project::loopRestartsTrigs off).
    void resetPlayState (bool keepTrigHistory = false);
    // rawStep is the pre-transport-mode counter; each lane group maps it
    // through its own length. laneMask limits which lanes may fire (one
    // boundary per lane group when the Act is polymetric).
    // clock: which lane clock rawStep counts (per-lane rate). Only the unity
    // clock publishes the Act playhead; other clocks only fire their lanes.
    void onActStepAdvance   (int rawStep, juce::uint32 laneMask, LaneClock clock,
                             int sampleOffset, juce::MidiBuffer& midi);
    // Polymeter path of onActStepAdvance: one trig evaluation per lane group.
    // stepScale = lane step length in Act steps (gates and ratchets scale).
    void fireLaneGroup      (const Act& act, int stepIdx, juce::uint32 laneMask,
                             double stepScale, int sampleOffset, juce::MidiBuffer& midi);
    void clearStepPrevFired();
    void clearStepPlayCounts();

    // Enter the Song cell selected by rawCounter (mapped through the Song's
    // transport mode within the loop region): evaluates the cell's trig
    // condition against the Block counter rule, switches or carries the
    // active Block, and resets the cell-progress counters. On a Block switch
    // the layer anchors move to anchorPpq (alignToGrid floors it onto the new
    // Block's cell grid — used when Song mode is toggled on mid-play).
    void enterSongCell (int rawCounter, double anchorPpq, bool alignToGrid);

    // stepIdx drives the velocity-curve accents; laneMask filters Drum notes
    // by lane (kAllLanesMask outside polymeter).
    // stepScale stretches the step duration (gate, ratchet spacing) for a
    // lane running at its own rate; 1 everywhere else.
    void fireStep (const GridStep& step, const Act& act, int stepIdx,
                   juce::uint32 laneMask, int sampleOffset, juce::MidiBuffer& midi,
                   double stepScale, const FireContext& ctx);
    // Plays a note `delaySamples` after sampleOffset: now if that is 0,
    // through the event queue otherwise. holdSamples = note-on to note-off.
    void emitNote (int channel, int pitch, float vel, double holdSamples,
                   int sampleOffset, double delaySamples, juce::MidiBuffer& midi,
                   bool slide, bool bend);

    // Sends every scheduled note-off and pending event due in the next
    // lookAheadSamples of the block, in time order.
    void emitScheduledNoteOffs (int lookAheadSamples, juce::MidiBuffer& midi);
    void emitAllNoteOffsNow    (juce::MidiBuffer& midi, int sampleOffset);

    // Tell the LFO engine when the active Act changed (audio thread only).
    void maybeNoteLfoActSwitch();
};

} // namespace gridtheory
