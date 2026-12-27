// ActGridComponent.h
//
// Custom-painted Act grid. Supports all five modes via mode-dispatched
// rendering and interaction.
//
//   Mono / Poly: 21 scale-constrained rows (3 octaves × 7 notes)
//   Drum:        configurable drum lanes (row count from Act's DrumSettings)
//   Chord:       7 scale-degree rows (I..vii°) + optional extended
//   Arp:         8 note-index rows into the held chord
//
// Interaction:
//   Click empty cell  - add a note (Mono replaces the step's note)
//   Click a note      - remove it (Settings > Display can make it select)
//   Shift-click       - select it
//   Drag up/down      - the note's pitch, level, repeats, shape or chance,
//                       whichever the Drag menu says (PatternEdit.h)
//   Drag a note's end - its length
//   Click a name      - Arp: that key in or out of the arpeggio
//   Cmd-drag          - select steps; Delete clears whatever is selected
//   Option-drag       - rub notes out (or hold E, where the host passes keys on)
//   Right-click       - menus
//   Rest the mouse    - explain the note (StepExplain.h)

#pragma once

#include <JuceHeader.h>
#include "../Progression.h"
#include "../GridTheoryTypes.h"
#include "../StepValues.h"

class ActGridComponent : public juce::Component,
                         public juce::TooltipClient,
                         public juce::Timer
{
public:
    ActGridComponent (gridtheory::Project& p, StateLockType& stateLock);
    ~ActGridComponent() override;

    void paint   (juce::Graphics&) override;
    void resized () override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp   (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    void timerCallback() override;
    juce::String getTooltip() override;

    // Programmatic vertical scroll. The grid scrolls per scale-row (smooth)
    // rather than jumping a full octave at a time. shiftOctave is kept for
    // back-compat — it just shifts a whole octave's worth of rows.
    int  getBaseOctave() const { return baseOctave; }
    void shiftOctave (int delta);
    void shiftRows (int delta);
    // Pitched modes: scroll so the Act's notes are in view (centred when they
    // fit). Used after the generator writes a line that may sit off-screen.
    void scrollToShowNotes();
    void setBaseOctave (int newBase);

    void setCurrentActIndex (int idx);
    int  getCurrentActIndex() const { return currentActIndex; }

    void setPlayheadStep (int step);
    // Raw (pre-transport-mode) Act step counter from the sequencer. Drum Acts
    // with polymetric lanes map it through each lane's own length to draw a
    // playhead per lane; repaints only the lane cells that moved.
    // actStepPos is the continuous Act position (Sequencer::getActStepPos):
    // lanes at their own rate derive their lane step from it.
    void setPlayheadRaw (int raw, double actStepPos = -1.0);
    // Fractional progress (0..1) through the current step + transport state.
    // Drives the smooth sweep line inside the playhead column.
    void setPlayheadPhase (float phase01, bool transportPlaying)
    {
        playheadPhase   = juce::jlimit (0.0f, 1.0f, phase01);
        transportActive = transportPlaying;
    }

    // Where the separate loops and the canon voices are (absolute steps, -1 =
    // nothing to show). Repaints only the columns that changed.
    struct VoiceMarks
    {
        int rhythm = -1, pitch = -1, velocity = -1;
        std::array<int, 3> canon { -1, -1, -1 };
        bool operator== (const VoiceMarks& o) const
        { return rhythm == o.rhythm && pitch == o.pitch && velocity == o.velocity && canon == o.canon; }
    };
    // Sees every press on the grid first; true = it was not for the grid.
    std::function<bool (const juce::MouseEvent&)> onPress;
    void setVoiceMarks (const VoiceMarks& m);
    void setSoundingPitch (int pitch);              // Arp: the key to light, -1 = none
    // What the other views share with the grid (SequenceViews.h).
    int  rowsShown() const                { return rowCount(); }
    int  lowestPitch() const              { return rawPitchAtRow (0); }
    int  playStepOf (int lane) const      // the step a drum is on, -1 = not playing
    { return lane >= 0 && lane < 16 && lanePlayheadStep[(size_t) lane] >= 0 ? lanePlayheadStep[(size_t) lane] : playheadStep; }
    const VoiceMarks& getVoiceMarks() const { return voiceMarks; }
    void openLaneMenu (int lane, juce::Point<int> screenPos) { showDrumLaneMenu (lane, screenPos); }

    // The Cmd-drag column selection: false when there is none.
    bool getSelectedSteps (int& from, int& to) const
    { from = selBegin; to = selEnd; return hasSelection(); }

    // Vertical zoom for pitched modes (Mono/Poly/Arp): change how many scale
    // rows are visible — fewer rows = taller cells. Positive delta zooms IN.
    // Clamped 8..21; persisted on Project::pitchedVisibleRows.
    void zoomRows (int delta);

    // ---- Eraser tool ----
    // Armed while the E key is held. While armed, a left-press (and
    // any drag that follows) rubs out whatever note sits under the cursor
    // instead of placing/editing one. Right-click still opens the usual menus
    // so the escape hatches stay available.
    void setEraserArmed (bool shouldBeArmed);
    bool isEraserArmed() const { return eraserArmed; }

    // ---- Selected note ----------------------------------------------------
    // The selected note (or bare step, noteIdx -1): what Delete removes and the
    // Inspector shows. Set by clicking or placing a note, right-clicking, or
    // Shift-clicking a step.
    // Stored as (step, index, pitch) and re-resolved on read: when the index
    // no longer holds that pitch the note is looked up by pitch in the step,
    // and when it is gone the focus falls back to the step alone.
    struct Focus { int step = -1; int noteIdx = -1; };
    Focus getFocus() const;
    void  setFocus (int absStep, int noteIdx);
    void  clearFocus();
    void  clearSelection();
    // Deletes the selected steps, else the selected note, else the selected
    // step's contents. False when nothing was selected.
    bool  deleteSelected();
    void  togglePin();      // the selected note, or every note in the selected steps
    bool  hasSelection() const { return selBegin >= 0 && selEnd >= selBegin; }
    // The chord strip: the chords this Act is made of or follows, over the
    // grid. Only there when the Act has to do with the chord track.
    struct ChordStripNow
    {
        double ppq = -1.0;                 // -1 = stopped
        double actStart = 0.0;             // where this pass of the Act began
        gridtheory::KeyChange key;         // what the Block / Song cell asks for
    };
    bool chordStripShown() const;
    juce::Rectangle<int> chordStripArea() const;
    void setChordStripNow (const ChordStripNow&);
    std::function<void (int chord)> onChordStrip;     // clicked
    std::function<void()> onFocusChanged;

    // ---- Value strip ------------------------------------------------------
    // One bar per step under the grid, for the value its tabs pick: the
    // Launchpad NOTE view's eight, then the CC lanes. Drag to draw,
    // right-click or Alt-drag to put a step back to its default.
    static constexpr int kStripCc = gridtheory::launchpad::kNumNoteParams;   // the tab after MUTE
    void setValueStripVisible (bool shouldShow);
    bool isValueStripVisible() const { return stripVisible; }
    bool valueStripFits();           // false: the window leaves the grid too little room
    void setStripTab (int tab);
    int  getStripTab() const;        // SLIDE reads as VEL outside Mono
    std::function<void()> onValueStripChanged;

    // The note menu's "Inspect" item.
    std::function<void()> onInspect;

    // Where a cell / a strip column is, for tools/ui-snapshot's click test.
    juce::Point<float> cellCentre (int col, int row) const { return cellBounds (col, row).getCentre().toFloat(); }
    juce::Point<float> stripPoint (int col, float height01) const;
    // The right edge of a column in the condition row, where a step is made longer.
    juce::Point<float> stepEdgePoint (int col) const
    { return { (float) (labelColumnWidth() + (col + 1) * columnWidth()), (float) conditionStripArea().getCentreY() }; }
    // One line over the grid: while a file hovers, or for a few seconds to
    // answer something the user just did. Never on its own accord.
    void setDropHint (const juce::String& text);
    void flash (const juce::String& text, bool stay = false);   // stay = until the next one
    juce::String getMessage() const { return dropHint.isNotEmpty() ? dropHint : message; }

    juce::uint64 look() const { return lookSignature(); }     // changes with anything the Act shows
    int columnWidthForTest() const { return columnWidth(); }
    std::function<void (std::function<void (gridtheory::GridStep&)>)> stepEditorFor (int s) { return stepEditor (s); }
    juce::Point<float> stripTabCentre (int tab) const { return stripTabBounds (tab).getCentre().toFloat(); }

    // Step-record cursor: the column the next recorded note lands on while
    // the transport is stopped and Rec is armed (-1 = none).
    void setRecordCursor (int absStep) { if (recCursor != absStep) { recCursor = absStep; repaint(); } }

    // The Launchpad STEP view's 8x8 window, outlined on the grid so you can
    // see which steps and rows the pads are showing. Rows are absolute scale
    // rows from octave 0 (pitched) or drum lanes. valid = false hides it.
    struct ControllerWindow
    {
        bool valid = false;
        int  act = 0, stepBegin = 0, stepCount = 8, rowLo = 0, rowCount = 8;
        bool drum = false;
        bool columnsOnly = false;   // NOTE / MOD views: the steps, every row
        bool operator== (const ControllerWindow& o) const
        {
            return valid == o.valid && act == o.act && stepBegin == o.stepBegin && stepCount == o.stepCount
                && rowLo == o.rowLo && rowCount == o.rowCount && drum == o.drum && columnsOnly == o.columnsOnly;
        }
    };
    void setControllerWindow (const ControllerWindow& w) { if (! (w == controllerWindow)) { controllerWindow = w; repaint(); } }

    // Opens the step-condition menu (the condition strip and the inspector).
    void showConditionMenu (int absStep, juce::Point<int> screenPos);
    // The Act's chance lock (free / repeat every N passes / re-roll):
    // the condition strip's label opens it, and the condition menu nests it.
    void showChanceMenu (juce::Point<int> screenPos);
    void addChanceItems (juce::PopupMenu& menu);

    std::function<void()> onGridChanged;
    std::function<void (int lane)> onQueueMute;       // Shift-click on a drum's name
    // What the chosen instrument calls its controllers and drums.
    using Names = std::vector<std::pair<int, juce::String>>;
    void setInstrumentNames (Names ccs, Names drums) { ccNames = std::move (ccs); drumNoteNames = std::move (drums); repaint(); }
    juce::String ccName (int cc) const { for (const auto& n : ccNames) if (n.first == cc) return n.second; return {}; }
    // Fired once, BEFORE a user mutation actually happens. Wired to the
    // processor's undo-snapshot call so Cmd-Z can roll back every edit.
    std::function<void()> onBeginEdit;

    // Preview-as-MIDI-audition: emit a MIDI note when audition mode is on.
    // Set by the editor; called from grid clicks/hovers.
    std::function<void (int midiChannel, int pitch, float velocity)> onPreviewNote;

private:
    gridtheory::Project&   project;
    StateLockType& stateLock;
    int currentActIndex = 0;
    int playheadStep    = -1;
    int playheadRaw     = -1;
    // Per-lane playhead step for polymetric drum lanes (-1 = lane follows the
    // Act, drawn by the ordinary column playhead).
    std::array<int, 16> lanePlayheadStep;
    VoiceMarks voiceMarks;
    void paintVoiceMarks (juce::Graphics& g);
    float playheadPhase = 0.0f;      // 0..1 within the current step
    bool  transportActive = false;
    // Region painted by the playhead last frame — timerCallback repaints only
    // the union of old + new playhead regions at 60fps, with a low-rate full
    // repaint as a safety net for out-of-band state changes.
    juce::Rectangle<int> lastPlayheadRepaint;
    int timerTicks = 0, lastSweepX = -1;
    juce::uint64 lastLook = 0;
    int  sweepX() const;
    bool blinks() const;
    juce::uint64 lookSignature() const;

    // Acts longer than 32 steps paginate. currentActPage is the displayed
    // page (0..N-1 where N = ceil(act.length / 32)). Auto-flips with the
    // playhead when the act crosses a page boundary.
    int currentActPage  = 0;

    int baseOctave = 3;   // Pitched modes (Mono/Poly) — bottom visible octave; 3 octaves rendered
    // Row-level scroll offset added on top of baseOctave. Lets the grid scroll
    // by a single scale step (smooth) rather than jumping a full octave.
    // Positive = view shifts upward; negative = downward.
    int rowScrollOffset = 0;
    // Wheel accumulator so trackpads don't flip rows on every tiny tick.
    float wheelAccumulator = 0.0f;
    bool  lastWheelWasZoom = false;

    // Chord-assist hover ghost (Poly + assist on): the cell under the cursor
    // plus the chord tones it would stamp, drawn as dashed outlines.
    int hoverCol = -1;
    int hoverRow = -1;
    // Row offsets (relative to a root row) of the chord the assist would
    // stamp, honouring Project::chordAssistVoicing / Inversion.
    std::vector<int> chordAssistRowOffsets() const;
    // Draws the dashed hover-preview outlines for the assist chord. Called
    // at the end of paint() so the ghost sits on top of everything.
    void paintChordAssistGhost (juce::Graphics& g);

    // ---- Multi-step selection (column range) ----
    // Cmd+drag across the grid selects a run of step columns (stored as
    // page-ABSOLUTE step indices). Right-click inside the selection opens
    // the selection menu (copy / cut / paste / nudge / reverse / clear);
    // a plain click clears it.
    int  selBegin     = -1;    // inclusive; -1 = no selection
    int  selEnd       = -1;    // inclusive; >= selBegin
    int  selAnchorCol = -1;    // marquee drag anchor (absolute step)
    bool selDragging  = false;
    std::vector<gridtheory::GridStep> stepClipboard;

    void showSelectionMenu (juce::Point<int> screenPos, int clickAbsStep);
    void paintSelectionOverlay (juce::Graphics& g);
    ControllerWindow controllerWindow;
    void paintControllerWindow (juce::Graphics& g);

    // ---- Eraser state ----
    bool eraserArmed        = false;   // tool selected in the rail
    bool eraseGestureActive = false;   // mouse is down mid-rub
    bool eraseDidSnapshot   = false;   // one undo snapshot per gesture, not per note
    // Erases the note covering (col, row) if there is one. Returns true if it
    // actually removed something. Takes the undo snapshot on first success.
    bool eraseAt (int col, int row);

    // ---- Drum lane end-bar drag (polymeter loop length) ----
    // Grab the end of a drum lane (the boundary after its last step) and drag
    // it left/right to set DrumLane::length. Dragging back to the Act length
    // stores 0 (follow the Act). One undo snapshot per gesture, taken lazily.
    int  laneDragIdx         = -1;     // lane being resized, -1 when idle
    bool laneDragDidSnapshot = false;
    int  laneHandleHover     = -1;     // lane whose end handle is under the pointer

    // ---- Step length drag ----
    // Grab a column's right edge in the condition row and drag right: the
    // step lasts longer (plock_id::ticks). A press that never moves is a
    // click on the row.
    int  tickDragStep        = -1;     // step being stretched, -1 when idle
    int  tickDragX           = 0;      // where the press was
    int  tickDragFrom        = 1;      // how long it lasted then
    bool tickDragMoved       = false;
    int  stepEdgeAt (juce::Point<int> p) const;

    // Edits one step on behalf of a menu: nothing happens if the Act changed
    // while the menu was open. One undo step each.
    std::function<void (std::function<void (gridtheory::GridStep&)>)> stepEditor (int absStep);
    // Lane index whose end handle sits under p (within a few px), or -1.
    int  laneEndHandleAt (juce::Point<int> p) const;
    // Lane length (1..Act length) a handle dropped at x would set.
    int  laneLengthForX (int x) const;

    // Drag state
    int dragStep  = -1;
    int dragNoteIdx = -1;
    int  focusStep = -1, focusNoteIdx = -1, focusPitch = -1;
    int  recCursor = -1;

    // Value strip
    bool stripVisible = false;
    int  stripTab  = 0;
    int  stripLane = 0;                // Drum: the lane it edits, -1 = every drum
    int  ccLaneShown = 0;
    bool stripDrawing = false, stripErasing = false, stripDidSnapshot = false;
    float stripToggleTo = 1.0f;        // SLIDE / MUTE: what this stroke paints
    int   stripLastCol = -1;
    float stripLastY = 0.0f;           // 0 bottom .. 1 top
    Names ccNames, drumNoteNames;
    juce::String stripReadout;         // the value under the mouse
    int  stripHeight() const;
    struct ChordSpan { int x0, x1, chord; };
    std::vector<ChordSpan> chordSpans (const std::vector<gridtheory::ActChord>&) const;
    void paintChordStrip (juce::Graphics&);
    ChordStripNow chordNow;
    int  chordNowIndex = -1;
    juce::Rectangle<int> stripArea() const;
    juce::Rectangle<int> stripBody() const;             // the bars, right of the label
    juce::Rectangle<int> stripTabBounds (int tab) const;
    int  stripPitchFilter() const;     // -1 = every note
    float stripNudgeLimit() const;
    juce::String stripValueText (int tab, float value) const;
    void stripPaintAt (juce::Point<int> p);
    void paintStrip (juce::Graphics& g);
    void setStripReadout (const juce::String& t);
    void showCcLaneMenu (juce::Point<int> screenPos);
    void showStripLaneMenu (juce::Point<int> screenPos);
    void notifyFocus();
    // Width of one column, padding included.
    int   columnWidth() const;
    // Does this note stop at its gate's share of the steps it covers? Not
    // drums (triggers), Mono slides (held to the next note) or Arp columns.
    static bool endsWhereDrawn (const gridtheory::Act& act, const gridtheory::Note& n);
    // Parts per step a note's end snaps to, 1 = whole steps only.
    static int  endSnapParts (const gridtheory::Act& act, const gridtheory::Note& n);
    // Is x on this note's end, where a drag resizes it?
    bool  onNoteEnd (int x, const gridtheory::Act& act, const gridtheory::Note& n, int originCol, int row) const;
    // An existing note was grabbed: take the undo snapshot when the drag
    // first changes it, so a plain click pushes nothing.
    juce::String dropHint, message;
    int   messageId = 0;
    void  paintMessage (juce::Graphics&);
    bool  clickRemoves = false;        // released without moving = delete the note
    bool  dragNeedsSnapshot = false;
    int   placedStep = -1, placedPitch = -1;   // what the last click added (double-click guard)
    // Explain-on-hover: the note under the mouse and since when.
    int   tipCol = -1, tipRow = -1;
    juce::uint32 tipSinceMs = 0;
    gridtheory::GridStep dragWas;           // the step when the drag began
    int   dragPitch = 60;                   // and the note grabbed on it
    int   soundingPitch = -1;
    juce::String said;                      // what the drag has set, in the step numbers' row
    juce::uint32 saidMs = 0;
    int   dragStartLengthSteps = 1;
    // Drag modes:
    //   Undetermined — just placed a note, waiting to see which way the drag
    //                  goes. Resolves to Resize on horizontal, Value on vertical.
    //   Grabbed      — clicked an existing note; becomes Value once the mouse
    //                  has clearly moved up or down.
    //   Resize       — grabbed right edge, drag horizontally extends the note.
    //   Value        — up and down changes what the Drag menu says (PatternEdit.h).
    enum class DragMode { Undetermined, Resize, Value, Grabbed };
    DragMode dragMode = DragMode::Value;
    juce::Point<int> dragStartPos;

    static constexpr int kActStepsPerPage = 32;

    // Width of the left-hand row-label column (where C3, kick name, etc. go).
    // Drum mode needs more space to show full lane names; pitched modes get
    // a tighter 44px column.
    int labelColumnWidth() const;

    int rowCount() const;
    // Number of visible step columns on the current page (1..32). Acts
    // longer than 32 steps span multiple pages.
    int colCount() const;
    // Step index (in the full Act) that column 0 of the current page maps to.
    int pageStep0() const { return currentActPage * kActStepsPerPage; }
    // How many pages this Act needs given its length (1..2 in practice).
    int pageCount() const;
    // The rectangle where the sequencer grid lives — getLocalBounds minus the
    // Arp-mode held-chord banner (if the current Act is in Arp mode), and
    // minus the page-tab strip when the Act is paginated.
    juce::Rectangle<int> gridArea() const;
    // The bottom strip used by the page selector when the Act has more than
    // one page. Empty rect when the Act fits on a single page.
    juce::Rectangle<int> pageTabsArea() const;
    // Strip under the grid showing each step's trig condition ("1:4", "50%",
    // "PRE", ...). Click a column to set it. Sits above the page tabs.
    juce::Rectangle<int> conditionStripArea() const;
    juce::Rectangle<int> numbersArea() const;
    void changeLaneNote (int laneIdx, int note);
    void showLaneLengthMenu (juce::PopupMenu& parent, int laneIdx);
    void showLaneRateMenu   (juce::PopupMenu& parent, int laneIdx);
    void showLaneTurnMenu (juce::PopupMenu& parent, int laneIdx);
    void showLaneSwingMenu  (juce::PopupMenu& parent, int laneIdx);
    static void drawOneBitHatch (juce::Graphics&, juce::Rectangle<int>, juce::Colour ink);
    juce::Rectangle<int> cellBounds (int col, int row) const;
    // Rect the playhead column + sweep glow occupy right now (for repaints).
    juce::Rectangle<int> playheadRegion() const;
    int rowAtY (int y) const;
    int colAtX (int x) const;
    juce::String rowLabel (int row) const;
    int pitchAtRow (int row) const;                   // mode-aware row→pitch
    // Unclamped pitched-mode row→semitone (may be outside 0..127) — the
    // chord-assist paths use this to SKIP out-of-range tones instead of
    // stamping them clamped to the rail (pitchAtRow clamps, hiding overflow).
    int rawPitchAtRow (int row) const;
    int findNoteAtRow (const gridtheory::GridStep& s, int row) const;

    // Returns (originStep, noteIdx) for the note that spans `col` on `row`,
    // or (-1, -1) if no note covers that cell. originStep is page-LOCAL and
    // may be NEGATIVE: a note that starts on an earlier page and is long
    // enough to reach `col` covers it, so callers must add pageStep0() before
    // indexing act.steps (the sum is always a valid 0..63 index). A miss is
    // still reported as noteIdx < 0. Callers MUST test isValid() rather than
    // originStep >= 0: the old test doubled as the "found" check, and with a
    // cross-page origin that test would reject a perfectly real note.
    struct NoteRef
    {
        int originStep = -1;
        int noteIdx    = -1;
        bool isValid() const { return noteIdx >= 0; }
    };
    NoteRef findCoveringNote (int col, int row) const;

    void fireAudition (int midiChannel, int pitch, float vel);

    // Single funnel for "the grid content changed". Every mutation path calls
    // this instead of invoking onGridChanged directly, so nothing can forget
    // to invalidate the cached Arp pool below.
    void notifyGridChanged();

    // ---- Cached Arp-banner pool size ----
    // paint() used to rebuild the whole arp note pool on EVERY frame (scan all
    // 64 steps, push_back into an unreserved vector, sort, unique, copy the
    // vector for octave expansion, sort and unique again) purely to render the
    // "pool: N" label. With the 60Hz playhead timer that ran 60 times a
    // second. The numbers only change when the grid content, the focused Act,
    // the mode or the octave range changes, so they are cached here and
    // recomputed only when arpPoolDirty is set or one of the identity fields
    // below no longer matches what paint is about to draw. Mutable because
    // paint() is the only reader and being conservative (recomputing slightly
    // too often) is fine; recomputing every frame is not.
    mutable bool arpPoolDirty     = true;
    mutable int  arpPoolSize      = 0;    // pool size AFTER octave expansion
    mutable int  arpPoolPlaced    = 0;    // pool size BEFORE octave expansion
    mutable int  arpPoolActIndex  = -1;   // Act the cached numbers belong to
    mutable int  arpPoolMode      = -1;   // (int) Mode the cached numbers belong to
    mutable int  arpPoolOctRange  = -1;   // arp.octaveRange the cache assumed
    // Cheap content signature of the notes the pool is built from. The dirty
    // flag alone is not enough: PluginEditor's rail tools, undo/redo and
    // preset loads mutate the Act and then just call actGrid.repaint(), never
    // touching notifyGridChanged(), and a stale "pool: N" would be a wrong
    // number on screen. Computing the signature walks the notes but allocates
    // nothing and sorts nothing, so it costs a small fraction of the rebuild
    // it guards.
    mutable juce::uint64 arpPoolSignature = 0;

    // Held-chord feed for the Arp-mode banner. Editor wires this from the
    // sequencer's snapshot on each timer tick.
    std::vector<int> heldChordPitches;
public:
    void setHeldChordPitches (std::vector<int> pitches)
    {
        // Repaint only on change — the editor feeds this every timer tick,
        // and the banner should update instantly without forcing 60Hz full
        // repaints when nothing moved.
        if (pitches != heldChordPitches)
        {
            heldChordPitches = std::move (pitches);
            // The held chord feeds the Arp banner's note pool, so the cached
            // pool size is stale the moment it changes.
            arpPoolDirty = true;
            repaint();
        }
    }
private:

    // Drum-mode helpers: right-click on a lane label opens this menu for
    // renaming the lane and picking its MIDI note.
    void showDrumLaneMenu (int laneIdx, juce::Point<int> screenPos);
    void promptRenameDrumLane (int laneIdx);
    void promptCustomDrumNote (int laneIdx);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ActGridComponent)
};
