// PluginProcessor.h

#pragma once

#include <JuceHeader.h>
#include <deque>
#include "GridTheoryTypes.h"
#include "Sequencer.h"

class ControllerHub;

// Note: StateLockType / ScopedStateLock aliases live in GridTheoryTypes.h so
// every UI header that doesn't pull in PluginProcessor still sees them. The
// audio thread uses this lock every processBlock — SpinLock instead of
// juce::CriticalSection so we never block on a kernel mutex. UI writes are
// short; long operations (XML serialisation) clone-under-lock-then-release.

class GridTheoryProcessor : public juce::AudioProcessor
{
public:
    GridTheoryProcessor();
    ~GridTheoryProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock (juce::AudioBuffer<float>& buffer,
                       juce::MidiBuffer& midiMessages) override;
   #if JucePlugin_IsSynth
    // Instrument build — STEREO ONLY. Allowing mono made Logic register the
    // plugin twice (Mono + Stereo entries under the Software Instrument
    // list) which is meaningless for a MIDI-only sequencer. The earlier
    // "blank editor" symptom that pushed us to loosen this turned out to be
    // a stale-bundle install issue (clean-build now wipes & reinstalls
    // both bundles), not a bus-layout rejection. Keep this strict.
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    {
        return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }
   #endif

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override          { return "Grid Theory"; }
    bool acceptsMidi() const override                    { return true; }
    bool producesMidi() const override                   { return true; }
    // We ship both formats. The MIDI FX (aumi) target sets JucePlugin_IsSynth=0;
    // the Instrument (aumu) target sets it to 1. Same source, two builds.
    bool isMidiEffect() const override                   { return ! JucePlugin_IsSynth; }
    double getTailLengthSeconds() const override
    {
        return std::numeric_limits<double>::infinity();
    }

    int getNumPrograms() override                        { return 1; }
    int getCurrentProgram() override                     { return 0; }
    void setCurrentProgram (int) override {}
    // Must be non-empty: JUCE always reports >= 1 program, and Steinberg's
    // VST3 validator (run by pluginval in CI) fails an unnamed program.
    const juce::String getProgramName (int) override     { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;
    // Puts a state in place that arrived on another thread. Message thread.
    void applyPendingState();

    // ---- Grid Theory API ----
    gridtheory::Project&       getProject()       { return project; }
    const gridtheory::Project& getProject() const { return project; }

    gridtheory::Sequencer& getSequencer() { return sequencer; }
    StateLockType&         getStateLock() { return stateLock; }

    int  getCurrentActIndex()   const { return currentActIndex; }
    void setCurrentActIndex (int i);

    int  getCurrentBlockIndex() const { return currentBlockIndex; }
    void setCurrentBlockIndex (int i);

    void setActMode (int actIndex, gridtheory::Mode mode);
    void auditionNote (int channel, int pitch, float velocity);

    // ---- Undo / redo ----
    //
    // Coarse-grained: full-project snapshots, which lets every mutation
    // (grid click, menu pick, drag release) push an undo without having to
    // implement UndoableAction plumbing for every site. Call
    // pushUndoSnapshot() BEFORE the mutation.
    //
    // A Project is NOT small: measured with the real layout it is ~538 KB
    // (16 Acts x 30 KB, and 82% of an Act is the five-deep modeStash). An
    // earlier comment here claimed "sub-4KB", which was wrong by ~135x and
    // led to the stacks being manipulated under the audio-thread spinlock.
    // Everything except the single read of `project` now happens OUTSIDE
    // that lock, and the stacks are deques so trimming is O(1) rather than
    // shifting 63 half-megabyte objects down one slot.
    void pushUndoSnapshot();
    // Coalescing variant for hold-to-repeat gestures (length stepper etc.):
    // consecutive calls with the same tag within ~600ms share ONE snapshot.
    void pushUndoSnapshotCoalesced (const juce::String& tag);
    // Changes the song's chords, making the chord track when there is none (in
    // the key of the open Act, which then follows it
    // unless it is a Poly Act with notes). `edit` works on a copy
    // outside the lock and says whether it did anything; one undo step.
    bool editChordTrack (int openAct, const std::function<bool (gridtheory::Act&)>& edit);
    void recycleSnapshot (gridtheory::Project&& p);
    bool undo();
    bool redo();
    bool swapProjectFromStack (std::deque<gridtheory::Project>& from,
                               std::deque<gridtheory::Project>& to);
    bool canUndo() const { return ! undoStack.empty(); }

    // ---- Checkpoint ----
    // One remembered state of the whole session, kept until the next one, a
    // session load or the plugin closing (it is not saved with the project).
    // Returning to it is itself undoable. Message thread.
    void saveCheckpoint();
    bool returnToCheckpoint();
    // One undoable edit of the whole Project, made on a copy outside the lock.
    // `edit` returns false to leave everything as it is.
    bool editProject (const std::function<bool (gridtheory::Project&)>& edit);
    // Starts recording what is played into the Song, or stops and writes it.
    // Returns what to tell the player.
    juce::String toggleSongRecording();
    bool hasCheckpoint() const         { return checkpoint != nullptr; }
    juce::Time getCheckpointTime() const { return checkpointTime; }
    bool canRedo() const { return ! redoStack.empty(); }

    // ---- Preset browser ----
    //
    // Presets are plain XML files under the system-standard preset dir for
    // our company. Saving writes the current Project (under the state lock,
    // cloned before XML serialisation); loading replaces the Project.
    static juce::File getPresetsDirectory();
    juce::StringArray listPresets() const;
    bool savePreset (const juce::String& name);
    bool loadPreset (const juce::String& name);

    // ---- External MIDI output ----
    //
    // Mirrors all generated MIDI to a system output device (or none). Device
    // is selected by identifier so it survives device re-enumeration.
    juce::String getSelectedMidiOutputIdentifier() const { const juce::ScopedLock sl (midiOutLock); return selectedMidiOutIdentifier; }
    void         setSelectedMidiOutputIdentifier (const juce::String& id);
    // How much later that device gets everything. The host's plug-in delay
    // compensation cannot reach what we send ourselves, so with it on the
    // device plays ahead of the song by the host's latency. Saved in the
    // session; not undoable, like the device.
    static constexpr int kMaxMidiOutDelayMs = 500;
    int  getMidiOutDelayMs() const { return midiOutDelayMs.load(); }
    void setMidiOutDelayMs (int ms);

    // ---- Clipboard (Acts & Blocks) ----
    //
    // Kept in-memory on the processor so the UI can call copy/paste without
    // worrying about lifetime. Copying takes a state-lock snapshot; pasting
    // writes under the state lock so the audio thread never sees a torn Act.
    void copyActToClipboard    (int actIndex);
    void pasteActFromClipboard (int actIndex);
    void duplicateAct          (int from, int to);
    void putAct (int actIndex, std::unique_ptr<gridtheory::Act>);
    bool hasActClipboard()       const { return actClipboardValid; }

    void copyBlockToClipboard    (int blockIndex);
    void pasteBlockFromClipboard (int blockIndex);
    bool hasBlockClipboard()       const { return blockClipboardValid; }

    void markStateDirty() { updateHostDisplay(); }

    // Gives a Drum Act without lanes the default kit.
    static void ensureDrumLanes (gridtheory::Act& act);

    // Bumped every time the WHOLE Project is replaced rather than edited in
    // place: preset load, host setStateInformation, undo, redo. The editor
    // polls this and rebuilds all of its mode-dependent chrome when it
    // moves. Without it, loading a preset with the transport stopped left
    // the grid, the MODE rail, the scale/key chips and the LFO page all
    // showing the OLD project while clicks edited the new one.
    int getStateVersion() const { return stateVersion.load (std::memory_order_relaxed); }
    void bumpStateVersion()     { stateVersion.fetch_add (1, std::memory_order_relaxed); }

    // MIDI output activity — set true in processBlock when at least one MIDI
    // event was emitted. The editor reads this to flash a LED so the user
    // can confirm the plugin is actually sending notes downstream.
    std::atomic<bool> midiActivityFlag { false };

    juce::AudioProcessorValueTreeState parameters;

    // Host automation without on-screen knobs (see createParameterLayout).
    // activeLiveMods lists those away from their default, e.g. "Density 60".
    juce::StringArray activeLiveMods() const;
    void resetLiveMods();

    // ---- Hardware controllers (Launchpad, LinnStrument) ----
    //
    // The hub drives the devices from the message thread and edits the
    // Project through the same undo + lock path as the editor. It lives on
    // the processor, not the editor, so the Launchpad keeps working with the
    // plugin window closed.
    ControllerHub& getControllers() { return *controllers; }

    // Notes played on a controller surface (Launchpad KEYS view). Called on
    // the device's MIDI thread (one producer); drained at the top of
    // processBlock into the input buffer, so they record, feed the Arp, and
    // are heard like notes from the host.
    void injectLiveNote (int channel, int pitch, float velocity, bool noteOn);

    // Bumped by the controller hub after it edits the Project; the editor
    // polls it and refreshes (grid, mode rail, Act focus, Rec button).
    int  getControllerEditVersion() const { return controllerEditVersion.load (std::memory_order_relaxed); }
    void bumpControllerEdit()             { controllerEditVersion.fetch_add (1, std::memory_order_relaxed); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void initializeDefaultProject();
    void applyState (const juce::XmlElement&);

    juce::CriticalSection pendingStateLock;
    juce::MemoryBlock     pendingState;                    // see setStateInformation
    juce::CriticalSection saveLock;
    std::unique_ptr<gridtheory::Project> saveScratch;      // guarded by saveLock

    gridtheory::Project   project;
    gridtheory::Sequencer sequencer;

    int currentActIndex   = 0;
    int currentBlockIndex = 0;

    StateLockType stateLock;

    gridtheory::Act    actClipboard;
    gridtheory::Block  blockClipboard;
    bool               actClipboardValid   = false;
    bool               blockClipboardValid = false;

    // Undo/redo snapshots, capped at a sensible depth. Each snapshot is a
    // full ~538 KB Project copy, so the depth is a real memory decision:
    // 32 x 2 stacks is ~35 MB per plugin instance. It used to be 64, which
    // was ~70 MB per instance and ~560 MB across eight instances.
    //
    // std::deque, not std::vector: trimming to depth pops the FRONT, and on
    // a vector that move-assigns every remaining element down one slot. A
    // Project move is elementwise over std::array, so that was ~774,000
    // vector move-assignments (measured at 5.1-5.6 ms) on every single edit
    // once the stack was full, and it was happening under the spinlock the
    // audio thread busy-waits on.
    // Guards the three containers below. NOT the audio-thread spinlock: the
    // audio thread never touches them. It exists because these used to be
    // manipulated under the state lock, which incidentally serialised
    // pushUndoSnapshot against setStateInformation. AudioProcessor gives no
    // thread guarantee for setStateInformation, and several hosts stream
    // plugin state on a loader thread, so a host restoring state while the
    // user drags a note in an already-open editor could race a clear()
    // against a push_back() on a deque.
    juce::CriticalSection undoLock;
    std::unique_ptr<gridtheory::Project> checkpoint;   // guarded by undoLock
    juce::Time checkpointTime;
    // Swaps `incoming` in under the state lock, keeping the view and tool
    // preferences that are not edits.
    void swapInKeepingView (gridtheory::Project& incoming);
    std::deque<gridtheory::Project> undoStack;
    std::deque<gridtheory::Project> redoStack;

    // Recycled Project buffers. Assigning into a Project whose note vectors
    // already have capacity reuses those allocations instead of asking the
    // allocator for several thousand fresh blocks, which matters because the
    // one part of a snapshot that MUST happen under the lock is the copy.
    std::vector<gridtheory::Project> snapshotPool;
    static constexpr size_t kSnapshotPoolMax = 4;

    static constexpr size_t kUndoDepth = 32;
    juce::String  lastCoalesceTag;
    juce::uint32  lastCoalesceMs = 0;

    std::atomic<int> stateVersion { 0 };

    // Reused every processBlock so the audio thread does not allocate. These
    // are only ever touched from processBlock.
    juce::MidiBuffer incomingScratch;
    juce::MidiBuffer externalScratch;
    juce::MidiBuffer combinedScratch;

    std::atomic<int> controllerEditVersion { 0 };

    struct LiveNote { juce::uint8 channel = 1, pitch = 60, velocity = 0; bool on = false; };
    std::array<LiveNote, 256> liveNoteBuf {};
    juce::AbstractFifo        liveNoteFifo { 256 };
    juce::SpinLock            liveNoteProducerLock;   // two producers: MIDI thread + on-screen pads
    juce::MidiBuffer          liveScratch;
    std::array<std::atomic<float>*, 10> liveModParams {};
    gridtheory::LiveMods readLiveMods() const;

    // External MIDI output
    std::unique_ptr<juce::MidiOutput> externalMidiOut;
    juce::String                      selectedMidiOutIdentifier;    // empty = no external output
    std::atomic<int>                  midiOutDelayMs { 0 };
    mutable juce::CriticalSection     midiOutLock;                   // short-held: protects swap of the unique_ptr

    // Declared last so it is destroyed FIRST: it stops its devices (and the
    // MIDI thread calling injectLiveNote) before anything above goes away.
    std::unique_ptr<ControllerHub> controllers;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GridTheoryProcessor)
};
