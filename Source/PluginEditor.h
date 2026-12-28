// PluginEditor.h

#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "UI/ActGridComponent.h"
#include "UI/SequenceViews.h"
#include "UI/BlockComponent.h"
#include "UI/ActsPanelComponent.h"
#include "UI/SongComponent.h"
#include "UI/SettingsPanel.h"
#include "UI/LfoPanel.h"
#include "UI/GlyphButton.h"
#include "UI/GeneratorPanel.h"
#include "UI/VoicesPanel.h"
#include "UI/DevelopPanel.h"
#include "UI/PerformPanel.h"
#include "UI/InspectorPanel.h"
#include "UI/HarmonyEditors.h"
#include "UI/VirtualLaunchpad.h"

class GridTheoryEditor : public juce::AudioProcessorEditor,
                         public  juce::FileDragAndDropTarget,
                         private juce::Timer,
                         private juce::KeyListener
{
public:
    explicit GridTheoryEditor (GridTheoryProcessor&);
    ~GridTheoryEditor() override;

    void paint   (juce::Graphics&) override;
    void resized () override;

    void timerCallback() override;
    bool keyPressed (const juce::KeyPress&, juce::Component*) override;

    // -------------------------------------------------------------------------
    // Public accessors used by SettingsPanel — toggle/query editor-side state
    // that used to live in the Tools dropdown menu.
    // -------------------------------------------------------------------------
    void handleTapTempo();

    void toggleAudition()              { auditionOn = ! auditionOn; }
    bool isAuditionOn() const          { return auditionOn; }

    void toggleBlockPageFollow();
    bool isBlockPageFollowEnabled() const;

    void toggleFollowActiveAct()       { followActiveAct = ! followActiveAct; }
    bool isFollowActiveActEnabled() const { return followActiveAct; }

    // MOD page (LFOs) — swaps in over the Act grid from the left rail. Public
    // so menus elsewhere can jump straight to it.
    void setModPageVisible (bool shouldShow);
    void setSeqView (gridtheory::SeqView v);      // Grid / Orbit / Dive / Ahead
    void setDragValue (gridtheory::DragValue v);  // what dragging a note changes
    juce::PopupMenu buildDragMenu();
    // Snapshot tool: open Settings on a tab (3 = Display).
    // Twice the steps at half the length, same sound (GridSplit.h). Undoable.
    void splitCurrentAct();
    void showSettingsForSnapshot (int tab) { toolsButton.onClick(); settingsPanel.showTab (tab); }
    void showDocksForSnapshot (bool gen, bool inspector, bool pads)
    {
        if (gen) toggleGenPanel();
        if (inspector) toggleInspector();
        if (pads) togglePads();
    }
    void showVoicesForSnapshot() { toggleVoicesPanel(); }
    std::unique_ptr<gridtheory::ScaleEditor>  scaleEditorForTest() { return makeScaleEditor(); }
    std::unique_ptr<gridtheory::ChordsEditor> chordsEditorForTest (int slot) { return makeChordsEditor (slot); }
    void openScaleForTest() { openScaleEditor(); }
    juce::PopupMenu actMenuForTest()   { return buildActMenu(); }
    juce::PopupMenu scaleMenuForTest() { return buildScaleMenu(); }
    juce::PopupMenu keyMenuForTest()   { return buildKeyMenu(); }
    juce::PopupMenu patternMenuForTest() { return buildPatternMenu(); }
    void setFollowForTest (int mode) { editAct ([mode] (gridtheory::Act& a) { a.chordFollow = mode; }); }
    void keepForTest() { keepDeveloped(); }
    void nudgeForTest (int by)  { (by < 0 ? nudgeLeftBtn : nudgeRightBtn).onClick(); }
    void octaveForTest (int by) { (by < 0 ? octDownBtn : octUpBtn).onClick(); }
    void tapForTest (bool pitches) { startTap (pitches ? Tap::What::Pitches : Tap::What::Rhythm); }
    void continueForTest (int times) { continueAct (processor.getCurrentActIndex(), times); }
    gridtheory::GeneratorPanel& genPanelForTest() { return genPanel; }
    void showDevelopForSnapshot (bool withPath) { toggleDevelopPanel(); if (withPath) developPanel.openPath(); }
    // Headless renders: no timers run, so light the pads once by hand.
    void renderPadsForSnapshot()
    {
        processor.getControllers().renderForSnapshot();
        if (ControllerHub::isVirtualLinn()) processor.getControllers().renderLinnForSnapshot();
        padsPanel.refreshForSnapshot();
    }
    bool isModPageVisible() const      { return lfoPanel.isVisible(); }
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& f, int x, int y) override { fileDragMove (f, x, y); }
    void fileDragMove  (const juce::StringArray& files, int x, int y) override;
    void fileDragExit  (const juce::StringArray&) override { actGrid.setDropHint ({}); }
    void filesDropped  (const juce::StringArray& files, int x, int y) override;

    // For the UI checks: drag choices 0 drawn, 1 heard, 2 last bars.
    juce::File dragFileForTest (int what, int count) { setMidiDrag ((MidiWhat) what, count); return makeMidiDragFile(); }
    void refreshForTest() { refreshAfterProjectSwap(); }
    // Settings > MIDI. `done` runs after a choice.
    void showInstrumentMenu (juce::Component& target, std::function<void()> done);
    gridtheory::PerformPanel& performPanelForTest() { return performPanel; }
    void showPerformForSnapshot() { togglePerformPanel(); }
    void tickForTest() { performTick(); layoutContent(); }
    void growForTest (int shape, int bars) { growSongFromBlock (shape, bars); }
    void setInstrumentForTest (const juce::String& n) { setInstrument (n); }
    void recordSongForTest() { toggleSongRecording(); }
    SongComponent&  songForTest()  { return songView; }
    BlockComponent& blockForTest() { return blockView; }
    void keepLastBarsForTest (int bars, int act) { keepLastBars (bars, act); }
    void importForTest (const gridtheory::Take& t, int first, int parts) { putTakeInActs (t, first, parts, -1); }

    ActGridComponent& gridForSnapshot() { return actGrid; }
    gridtheory::SequenceViews& viewsForTest() { return seqViews; }
    bool isInspectorVisible() const     { return inspector.isVisible(); }

    // UI scale (100%..150%) — persisted on the Project, applied as a
    // transform on the content holder so fonts and cells scale together.
    void  setUiScale (float s);
    float getUiScale() const
    {
        return juce::jlimit (1.0f, 1.5f, processor.getProject().uiScale);
    }

    // UI theme (Source/UI/Theme.h). Per machine, saved in the user's app
    // data folder rather than the project, so a session looks the same on
    // whichever theme the person opening it prefers.
    void setThemeIndex (int index);
    void applyLook();      // after ui::setPixelLook: the top bar is laid out differently

    // Re-applies the current theme to LookAndFeel colours, explicitly set
    // label fonts/colours, and repaints everything.
    void applyTheme();

    // tools/ui-snapshot only: show a static playhead column (no transport)
    // and select a mode, so offscreen renders look like a session in use.
    void setSnapshotPlayhead (int step);
    void paintOneBitDesktop (juce::Graphics&);
    void layoutBoldTopBar (juce::Rectangle<int>);
    static juce::Rectangle<int> transportLedBounds() { return gridtheory::ui::boldLook() ? juce::Rectangle<int> (66, 31, 8, 8) : juce::Rectangle<int> (246, 27, 7, 7); }
    static juce::Rectangle<int> midiLedBounds()      { return transportLedBounds().translated (12, 0); }
    juce::Rectangle<int> actWindowR;   // the Act "window" in 1-bit themes
    void setSnapshotMode (gridtheory::Mode m) { setMode (m); }

private:
    GridTheoryProcessor& processor;

    // Scalable content holder — every visible child lives inside this and
    // the editor scales it as one unit (see resized()/applyUiScale()).
    struct ContentComp : public juce::Component
    {
        explicit ContentComp (GridTheoryEditor& o) : owner (o) {}
        void paint (juce::Graphics& g) override { owner.paintContent (g); }
        GridTheoryEditor& owner;
    };
    ContentComp content { *this };
    float lastAppliedUiScale = 1.0f;

    ActGridComponent    actGrid;
    gridtheory::SequenceViews seqViews;     // Orbit, Dive and Ahead, in the grid's place
    BlockComponent      blockView;
    ActsPanelComponent  actsPanel;
    SongComponent       songView;

    // Single TooltipWindow on the editor — JUCE finds it and uses it for any
    // child Component that has setTooltip("...") set.
    juce::TooltipWindow tooltipWindow { this, 500 };

    // Last-known sequencer activity (updated in timerCallback) — drives the
    // transport LED in the top bar.
    bool transportActive = false;
    // Sticky MIDI-output indicator: lit when at least one MIDI event was
    // emitted recently. Decays after ~250ms so brief notes are still visible.
    int  midiActivityFramesLeft = 0;
    // The on/off state the MIDI LED was last PAINTED with. The counter above
    // is re-armed by incoming notes faster than its 15-frame decay, so testing
    // "counter > 0" every tick meant a repaint on all 60 frames per second
    // during playback; because `content` is not opaque, each of those dragged a
    // full paintContent() pass (six juce::Font constructions, including an
    // "Impact" FontOptions lookup) for a dot that had not changed. The timer
    // now only invalidates the LED when this boolean actually transitions, and
    // paintContent reads THIS rather than the counter so the tracked state and
    // the rendered state can never disagree.
    bool midiActivityLedShown = false;

    // Global / transport buttons
    juce::TextButton panicButton  { "Panic" };
    juce::TextButton muteButton   { "Mute" };
    juce::TextButton freezeButton { "Freeze" };

    // FILL: tap to latch, hold for a momentary fill (released = off). Drives
    // the host "fill" parameter, which FILL / !FILL trig conditions read.
    // Not a ButtonAttachment because a plain toggle cannot do hold-to-fill;
    // the toggle state is synced from the parameter in the 60Hz timer.
    struct FillButton : public juce::TextButton
    {
        FillButton() : juce::TextButton ("Fill") {}
        std::function<void (bool)> setFill;
        std::function<bool()>      isFillOn;
        void mouseDown (const juce::MouseEvent& e) override
        {
            downMs       = juce::Time::getMillisecondCounter();
            wasOnAtDown  = isFillOn && isFillOn();
            if (setFill) setFill (true);
            juce::TextButton::mouseDown (e);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            const bool held = juce::Time::getMillisecondCounter() - downMs > 250;
            // Hold = momentary (off on release). Tap = toggle the latch.
            if (setFill) setFill (held ? false : ! wasOnAtDown);
            juce::TextButton::mouseUp (e);
        }
    private:
        juce::uint32 downMs = 0;
        bool wasOnAtDown = false;
    };
    FillButton fillButton;
    juce::RangedAudioParameter* fillParam = nullptr;

    juce::TextButton toolsButton  { "Settings" };

    // MIDI export chip — CLICK for a scope menu (Act / Block / Song, Save
    // As...), DRAG it straight onto a DAW track to drop a .mid of the
    // current Act. The drag writes a temp file and hands it to the OS.
    struct MidiExportButton : public juce::TextButton
    {
        MidiExportButton() : juce::TextButton ("MIDI") {}
        std::function<juce::File()> makeDragFile;

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragStarted || makeDragFile == nullptr
                || e.getDistanceFromDragStart() < 8)
            {
                juce::TextButton::mouseDrag (e);
                return;
            }
            dragStarted = true;
            auto f = makeDragFile();
            if (f.existsAsFile())
                juce::DragAndDropContainer::performExternalDragDropOfFiles (
                    { f.getFullPathName() }, false, this, nullptr);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            // Swallow the click that would follow a completed drag gesture.
            const bool wasDrag = dragStarted;
            dragStarted = false;
            if (! wasDrag)
                juce::TextButton::mouseUp (e);
        }
    private:
        bool dragStarted = false;
    };
    MidiExportButton midiButton;
    juce::TextButton songButton   { "Song" };
    // Block region toggle — hides the Block sequencer strip when off,
    // mirroring how Song collapses. SEQ ON / OFF (the Sequencer-driven Act
    // switching) is a separate concept on its own button below.
    juce::TextButton blockButton  { "Block" };
    juce::TextButton seqOnButton  { "SEQ" };

    // Modal-style Settings page — replaces the old Tools dropdown menu.
    // Sized to cover the full editor; raised in front of all other components
    // when toolsButton is clicked, hidden again on close.
    SettingsPanel    settingsPanel { processor, *this };

    // MOD page — the four per-Act LFO slots, promoted out of the Settings
    // modal (2026-07-30). Hidden by default; the rail's MOD button swaps it in
    // over the Act grid, leaving the Block and Song strips visible below.
    LfoPanel         lfoPanel { processor };

    // ---- GEN variation run (no UI) ---------------------------------------
    // The on-grid Keep / Revert / Again bar is gone (v0.14.0: Steve found it
    // in the way; Cmd+Z walks back through generator takes instead). The run
    // is kept for one job: a GEN knob turn re-renders the generator version
    // showing IN PLACE (one coalesced undo step) instead of stacking a new
    // take per tick. The run ends on an Act or mode change or ANY other edit
    // to the Act's steps, detected by comparing a signature of the live steps
    // with the one we last put in place.
    using StepsBank = std::array<gridtheory::GridStep, 64>;
    struct VariationRun
    {
        bool                              active = false;
        int                               actIdx = -1;
        gridtheory::Mode                  mode   = gridtheory::Mode::Poly;
        juce::String                      label;
        std::function<void (gridtheory::Act&)> fn;   // what "Again" re-runs
        std::vector<StepsBank>            versions;
        // GEN panel settings that made each version (nullopt = not made by
        // the generator), so browsing back also puts the knobs back.
        std::vector<std::optional<gridtheory::GenSettings>> gens;
        int                               index  = 0;
        juce::uint64                      signature = 0;
        juce::uint64                      lockKey   = 0;   // genLockKey of the newest version
    };
    static constexpr int kMaxVariations = 12;      // versions kept, incl. original
    VariationRun          variation;
    int                   variationCheckTick = 0;

    // Shared body of every GEN item: guards, undo snapshot, copy-out /
    // transform-unlocked / swap-in. Fills before/after when asked. Returns
    // false (and changes nothing) if a guard bailed.
    bool transformAct (int actIdx, const std::function<void (gridtheory::Act&)>& fn,
                       StepsBank* before, StepsBank* after,
                       const char* coalesceUndoTag = nullptr);
    void applyVariation (int actIdx, const juce::String& label,
                         std::function<void (gridtheory::Act&)> fn,
                         const gridtheory::GenSettings* genBefore = nullptr,
                         const gridtheory::GenSettings* genAfter  = nullptr);

    // ---- GEN panel ------------------------------------------------------
    // Docked under the grid, toggled by the rail's GEN button. Knob moves
    // re-render the version showing in place (one coalesced undo step per
    // gesture); DICE / NEXT start a new take (Cmd+Z walks back through them).
    gridtheory::GeneratorPanel genPanel;
    enum class GenAction { Tweak, Dice, Next };
    void toggleGenPanel();
    void unpinAll();
    void refreshGenPanel();
    gridtheory::StepRange selectedRange() const;   // the grid's selection, or every step
    // Wraps a tool so padlocked drums (and, for per-step tools, everything
    // outside the selection) come through untouched.
    std::function<void (gridtheory::Act&)> guarded (std::function<void (gridtheory::Act&)> fn, bool selectionOnly) const;

    // VOICES panel: separate loops + canon voices. Shares GEN's dock.
    gridtheory::VoicesPanel voicesPanel;
    void toggleVoicesPanel();
    void refreshVoicesPanel();

    // Develop: how the Act changes from pass to pass (Motion.h, Develop.h).
    gridtheory::DevelopPanel developPanel;
    void toggleDevelopPanel();
    void refreshDevelopPanel();
    void keepDeveloped();
    void closeDock();            // GEN, Voices, Develop and Perform share one place

    // Arranging and performing (PluginEditorPerform.cpp).
    gridtheory::PerformPanel performPanel;
    int  songExtraNow = 0;
    juce::String instrumentShown;
    void wirePerforming();
    void togglePerformPanel();
    void performTick();
    void setLaunch (gridtheory::Project::Launch when, bool carryOn);
    void toggleSongRecording();
    void growSongFromBlock (int shape, int bars);
    void setInstrument (const juce::String& name);

    // L: go round the selected steps, or the beat being played, while it is down.
    int  holdKeyAct = -1;        // the Act being held, -1 = none
    void beginHold();
    void endHold();
    void runGenerator (GenAction how);
    void runBeatDensity (bool thin);
    void storeGenSettings (int actIdx, const gridtheory::GenSettings& g);

    // Live MIDI recording (Rec in the top bar). The audio thread queues the
    // notes; drainRecording() writes them on the message thread.
    gridtheory::PopupButton recButton { "Rec" };
    bool recSnapshotTaken = false;     // one undo step per take
    bool recLastPlaying   = false;
    std::array<int, 128>    recOpenAct  {};   // live note-on waiting for its note-off
    std::array<int, 128>    recOpenStep {};
    std::array<double, 128> recOpenPos  {};
    int  stepRecCursor = 0;
    int  stepRecHeld   = 0;
    void setRecordArmed (bool armed);
    void drainRecording();

    // Tap a rhythm, or play new pitches over the one there (PluginEditorPlay.cpp).
    struct Tap
    {
        enum class What { Off, Rhythm, Pitches };
        struct Open { int pitch; double from; int tap; };       // a key still down
        What  what = What::Off;
        int   act = -1, drumNote = -1, wanted = 0;
        gridtheory::Mode mode = gridtheory::Mode::Poly;
        bool  playing = false, keyDown = false;
        double firstPos = 0.0, firstMs = 0.0, lastInput = 0.0;  // lastInput: ms
        std::vector<gridtheory::TapHit> taps;
        std::vector<Open> open;
        std::vector<std::vector<int>> groups;
    };
    Tap tap;
    void startTap (Tap::What what);
    void cancelTap();
    void finishTap();
    void drainTaps();
    void tapOnce (double pos, bool playing, float velocity, int pitch);
    double tapPosition (double eventPos, bool playing) const;
    bool tapMouse (const juce::MouseEvent& e);
    bool tapKey (const juce::KeyPress& k);
    void continueAct (int actIdx, int times);
    void publishScreenStateToPads();
    void applyModeButtonColours();

    // Inspector: the focused note + step, docked right of the grid.
    gridtheory::InspectorPanel inspector;
    void toggleInspector();

    // On-screen Launchpad (rail Pads button), docked where the Inspector
    // goes; the two are mutually exclusive.
    gridtheory::VirtualLaunchpad padsPanel { processor.getControllers() };
    void togglePads();
    void refreshInspector();
    void applyInspectorEdit (gridtheory::InspectorPanel::Field f, double v);

    int inspectorCheckTick = 0;
    void endVariation();
    void checkVariationStillValid();

    // Pitched-mode controls:
    //   scroll*  — change the visible octave range (display only)
    //   trans*   — actual pitch transpose (act.octaveTranspose at play time)
    // Grid navigation — vector-glyph buttons (crisper than text arrows,
    // proper disabled states at the zoom limits).
    GlyphButton scrollUpBtn { GlyphButton::Glyph::chevronUp };
    GlyphButton scrollDnBtn { GlyphButton::Glyph::chevronDown };
    GlyphButton zoomInBtn   { GlyphButton::Glyph::plus };
    GlyphButton zoomOutBtn  { GlyphButton::Glyph::minus };
    // The whole Act (or the selected steps) a step earlier or later, round the end.
    GlyphButton nudgeLeftBtn  { GlyphButton::Glyph::chevronLeft };
    GlyphButton nudgeRightBtn { GlyphButton::Glyph::chevronRight };
    void nudgeSteps (int by);
    void setActRate (int division);

    // Mode selector
    juce::TextButton monoBtn  { "Mono" };
    juce::TextButton polyBtn  { "Poly" };
    juce::TextButton drumBtn  { "Drum" };
    juce::TextButton arpBtn   { "Arp" };
    juce::TextButton chordBtn { "Chord" };

    // Scale + key + rate + MIDI channel + feel selectors — live on the mode row
    juce::TextButton scaleBtn    { "Major" };
    juce::TextButton keyBtn      { "C" };
    juce::TextButton rateBtn     { "1/16" };
    juce::TextButton feelBtn     { "Feel" };

    // Length stepper — three contiguous chips. minus/plus adjust by 1 each
    // click; clicking the centre text opens a numeric entry dialog so the
    // user can type any value 1..64 directly.
    juce::TextButton lengthMinusBtn { juce::String::fromUTF8 ("\xe2\x88\x92") }; // "−"
    juce::TextButton lengthBtn      { "16" };
    juce::TextButton lengthPlusBtn  { "+" };

    // Mode-specific config button (appears to the right of the rate chip and
    // re-labels itself by mode — "Chord…", "Arp…"). Hidden for Mono/Poly/Drum.
    juce::TextButton modeConfigBtn { "" };

    // The value strip under the grid, and the Act's less frequent settings:
    // MIDI channel, clear, checkpoint.
    juce::TextButton octDownBtn { juce::String::fromUTF8 ("Oct\xe2\x88\x92") }, octUpBtn { "Oct+" };   // rail: the whole Act
    juce::String octaveText;                                     // "+1", empty at 0
    juce::TextButton valuesBtn  { "Values" };
    juce::TextButton actMenuBtn { "Act..." };
    void showValueStrip (bool show);
    void showActMenu() { buildActMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&actMenuBtn)); }
    juce::PopupMenu buildActMenu();
    juce::PopupMenu buildScaleMenu();
    juce::PopupMenu buildKeyMenu();
    void setKeyAndScale (int key, gridtheory::Scale, bool everyAct);
    void addEveryActItems (juce::PopupMenu&);
    // Whole Acts (PluginEditorActs.cpp).
    void actsReplaced();
    void duplicateAct (int from, int to);
    void cutAct (int act);
    void emptyActs (int act, const juce::String& say);
    void addActItems (juce::PopupMenu&, int act);
    void addUndoItems (juce::PopupMenu&);
    void clearActNotes();
    void saveCheckpoint();
    void returnToCheckpoint();
    void flashActMenu (const juce::String& text);   // says it on the chip for a moment
    int  actMenuFlashTicks = 0;
    juce::TextButton followBtn { "Follow" };   // song-wide chord track
    void showFollowMenu();
    void refreshFollowButton();
    // Chords, scales and following (PluginEditorHarmony.cpp).
    void editAct (const std::function<void (gridtheory::Act&)>&);
    void openScaleEditor();
    void openChords (int slot);                    // -1 = none chosen
    bool editChordTrack (const std::function<bool (gridtheory::Act&)>&);
    juce::String writeChords (const juce::String& text);
    void putChord (int slot, const std::vector<int>& pitches);
    void refreshChordStrip();
    std::unique_ptr<gridtheory::ScaleEditor>  makeScaleEditor();
    std::unique_ptr<gridtheory::ChordsEditor> makeChordsEditor (int slot);
    gridtheory::KeyChange chordKeyNow;
    int chordKeyTicks = 0;

    // Inline ARP bar — pattern / rate / octaves / latch, shown only when the
    // current Act is in Arp mode (replaces digging through the Arp... menu).
    juce::Label      arpBarLabel { {}, "ARP" };
    juce::ComboBox   arpPatternBox, arpRateBox, arpOctBox;
    juce::TextButton arpLatchBtn { "Latch" };
    juce::Rectangle<int> arpBarBounds;   // painted backdrop, set in layoutContent

    // Inline CHORD bar — Poly-mode chord assist: toggle + voicing + inversion.
    // Shares the strip below the chip row with the ARP bar (one of the two is
    // visible at a time, keyed off the current Act's mode).
    juce::Label      chordBarLabel { {}, "CLICK ADDS" };
    juce::ComboBox   chordVoicingBox, chordInversionBox;
    juce::Rectangle<int> chordBarBounds; // painted backdrop, set in layoutContent

    // The other end of that strip, in every mode: the four views of the
    // sequence, and what dragging a note up or down changes.
    std::array<juce::TextButton, gridtheory::kNumSeqViews> viewTabs;
    juce::TextButton dragBtn { "Drag" };
    juce::Rectangle<int> viewBarBounds;
    juce::String lastGridMessage;
    void refreshViewBar();
    void showSeqView();
    void showStrips();                   // Song and Block, unless Dive shows them its own way

    // Top-bar / chip-row group furniture (captions + dividers) — geometry
    // captured during layoutContent, painted in paintContent.
    juce::Rectangle<int> modeClusterR, arrangeClusterR, globalClusterR;
    std::vector<int>     chipRowDividers;
    juce::Rectangle<int> chipRowR;

    // Left rail (mode stack / Acts panel / view cluster) — geometry captured
    // during layoutContent, chrome painted in paintContent.
    juce::Rectangle<int> leftRailR, railModeCapR, railViewCapR, railShiftCapR, railToolsCapR;

    // Rail TOOLS group. Make: Generator and Voices. Move: LFOs and CC lanes.
    // Play: the on-screen pads. Lit while one of its panels is open.
    gridtheory::PopupButton makeBtn { "Generator" };
    juce::TextButton patternBtn { "Pattern" };
    juce::TextButton moveBtn { "Move" };
    juce::TextButton playBtn { "Play" };
    void showMoveMenu();
    void showPlayMenu();
    void refreshRailTools();
    bool eraseKeyHeld = false;   // E: rub notes out while it is down

    juce::AudioProcessorValueTreeState::ButtonAttachment panicAttach;
    juce::AudioProcessorValueTreeState::ButtonAttachment muteAttach;
    juce::AudioProcessorValueTreeState::ButtonAttachment freezeAttach;

    // Cached raw parameter pointer for the FROZEN badge. refreshNavAndTransport
    // Buttons runs at 60Hz and used to call getRawParameterValue("blockFreeze")
    // every tick, which is a string-keyed lookup through the APVTS parameter
    // map; the pointer it returns is stable for the life of the processor, so
    // it is resolved once in the constructor instead.
    std::atomic<float>* blockFreezeParam = nullptr;

    // Cache for refreshArpBar's early-out. The ARP/CHORD strip's tenant (and
    // therefore whether layoutContent has anything to do) is decided purely by
    // the current Act's mode, so re-running a ~40-call layout pass plus a full
    // content repaint on every refresh was pure waste: refreshArpBar is
    // reachable from the 60Hz timer via setCurrentAct -> refreshModeConfig
    // Button, so a Block alternating two Acts at 1/16 with "grid follows active
    // Act" on triggered several full layout passes per second. -1 means "never
    // laid out yet", which forces the first call through.
    int  arpBarLastMode    = -1;
    bool arpBarLastVisible = false;

    // Whether the Act grid is currently being fed a held-chord snapshot. Used
    // to clear the grid's held-chord display exactly once when the Act leaves
    // Arp mode, instead of pushing an empty vector at it every frame.
    bool heldChordDisplayed = false;

    // Last value seen from GridTheoryProcessor::getStateVersion(). The counter
    // is bumped whenever the whole Project is replaced wholesale (preset load,
    // host setStateInformation, undo, redo); polling it in timerCallback is
    // what finally makes preset loads and host state pushes refresh the editor,
    // which previously only happened on undo/redo. Seeded from the processor in
    // the constructor because the counter does not start at any known value.
    int seenLookVersion = 0;
    int  lastSeenStateVersion = 0;
    int  lastSeenControllerEdit = 0;

    // Audition lives in the Tools menu (toggleable) — stored on the editor so
    // the Tools menu can read/write it without coupling to the processor.
    bool auditionOn        = true;
    // When true, the Act grid auto-focuses whichever Act the Block sequencer
    // is currently playing. Useful for hearing/seeing A B A B alternation.
    bool followActiveAct   = false;

    // Tap tempo — ring buffer of recent "tap" timestamps (ms). Average gives BPM.
    std::vector<double> tapTimestamps;

    void paintContent (juce::Graphics&);
    void layoutContent();
    void applyUiScale();
    void refreshArpBar();
    void refreshChordBar();
    void refreshNavAndTransportButtons();

    void setCurrentAct (int idx);
    void setMode (gridtheory::Mode mode);
    void refreshModeButtons();
    void refreshScaleAndKeyButtons();
    // Re-read everything the UI caches from the Project. Call after undo/redo
    // (or anything else that replaces the whole Project).
    void refreshAfterProjectSwap();
    // GEN — pattern generators + transforms (PatternHelpers). Rail button.
    void showPatternToolsMenu (juce::Component* from = nullptr);
    juce::PopupMenu buildPatternMenu();
    void showScaleMenu();
    void showKeyMenu();
    void showRateMenu();
    void showLengthMenu();
    void showChordMenu();
    void showArpMenu();
    void showFeelMenu();
    void refreshModeConfigButton();
    void showPresetsMenu();
    void showMidiExportMenu();

    // MIDI out and in (PluginEditorMidi.cpp). What dragging the chip gives:
    // the Act as drawn, the Act as heard, or the last bars played.
    enum class MidiWhat { Drawn, Heard, LastBars };
    MidiWhat midiDragWhat  = MidiWhat::Drawn;
    int      midiDragCount = 1;
    void setMidiDrag (MidiWhat, int count);
    juce::File makeMidiDragFile();
    juce::MidiFile renderMidi (MidiWhat, int scope, int count, juce::String& name);   // scope 0 Act, 1 Block, 2 Song
    void saveMidi (MidiWhat, int scope, int count);
    gridtheory::BarGrid hostBars() const;
    gridtheory::Take lastBarsPlayed (int bars);
    void keepLastBars (int bars, int act);
    void putTakeInActs (const gridtheory::Take&, int firstAct, int parts, int like);
    void importMidiFile (const juce::File&, int act);
    int  actForDrop (int x, int y) const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GridTheoryEditor)
};
