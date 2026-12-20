// LaunchpadSurface.h
//
// The Launchpad as a sketching surface: the pure half. It turns pad and
// button events into Commands and renders the Project into a Frame of LED
// colours. It never touches devices, locks or the processor, so every
// behaviour here is unit tested (Tests/LaunchpadTests.cpp); ControllerHub
// owns the devices and applies the Commands with undo.
//
// Three views, picked with the view buttons:
//   STEP  8 steps x 8 rows of the focused Act. Pitched modes show 8 scale
//         rows, Drum shows 8 lanes. Tap to add (pad velocity = note
//         velocity), tap a note to remove it, hold a note and tap further
//         right on its row to set its length. Arrows page and scroll; the
//         page follows the playhead while FOLLOW is lit.
//   KEYS  Play the Act's scale on an in-key grid (rows a fourth apart), or a
//         4x4 drum pad block in Drum mode. Notes go into the plugin like a
//         keyboard, so REC records them and Arp mode arpeggiates them. The
//         pads themselves are handled on the MIDI thread by ControllerHub
//         (keysPitch below) so they play without waiting for the UI.
//   ACTS  Top two rows pick the Act (hold one and tap another to copy it),
//         the next two pick the Block, then a row of mode + length pads and
//         SEQ / SONG toggles.
// The right column is REC, UNDO, CLEAR, DUPLICATE, LENGTH, FOLLOW, FILL,
// MUTE on every model (see LaunchpadProtocol.h for the button map).

#pragma once

#include <array>
#include <vector>
#include "LaunchpadProtocol.h"
#include "../GridTheoryTypes.h"

namespace gridtheory::launchpad
{

enum class View { Step, Keys, Acts };

struct Command
{
    enum class Type
    {
        AddNote,        // act, step, pitch, velocity (Mono replaces the step)
        RemoveNote,     // act, step (origin), pitch
        SetNoteLength,  // act, step (origin), pitch, value = length; adds the note if missing
        ClearStep,      // act, step
        ClearAct,       // act
        SetActLength,   // act, value
        DuplicateAct,   // act: copy steps 0..L-1 to L..2L-1, length doubles (max 64)
        HalveAct,       // act: length halves (notes beyond stay stored, like the editor)
        SelectAct,      // value
        SelectBlock,    // value
        SetMode,        // act, value = (int) Mode
        CopyAct,        // act = source, value = destination
        ToggleSeq,
        ToggleSong,
        Undo,
        Redo,
        ToggleRec,
        ToggleMute,
        SetFill,        // flag
        Audition        // pitch, velocity (on the Act's channel)
    };

    Type  type = Type::AddNote;
    int   act = 0, step = 0, pitch = 0, value = 0;
    float velocity = 0.8f;
    bool  flag = false;
};

// Everything the surface reads besides the Project. Filled by the hub each
// tick from the processor and the Sequencer's published atomics.
struct Context
{
    int  focusAct   = 0;
    int  focusBlock = 0;
    bool playing    = false;
    int  playStep   = -1;    // focused Act's current step while it is the one playing, else -1
    int  playingAct = -1;
    int  playingBlock = -1;
    bool recArmed = false, muted = false, fill = false;
    bool canUndo  = false, canRedo = false;
    bool seqOn    = false, songOn = false;
    bool chordValid = false;             // chord-track chord at the playhead, for KEYS
    std::array<bool, 12> chordPcs {};
    float pulse = 0.0f;                  // 0..1, drives pulsing LEDs
};

class Surface
{
public:
    explicit Surface (Model m = Model::X) : model (m) { rowBase.fill (kUnset); keysBase.fill (kUnset); }

    void  setModel (Model m) { model = m; }
    Model getModel() const   { return model; }
    View  getView() const    { return view; }
    void  setView (View v)   { view = v; holds.clear(); }
    bool  isFollowing() const { return follow; }

    // Per tick, before handle/render: recentres on Act changes, applies
    // playhead follow, clamps the page.
    void sync (const Project&, const Context&);

    // One pad or button event. id is the programmer-layout number; velocity
    // 0..1 (pads only). Appends what should happen to `out`.
    void handle (const Project&, const Context&, int id, bool pressed, float velocity,
                 std::vector<Command>& out);

    void render (const Project&, const Context&, Frame& out) const;

    // KEYS view: the pitch a grid pad plays for the focused Act, -1 = none.
    int keysPitch (const Project&, int act, int row, int col) const;

    // The STEP view's window, so the editor can outline it on the grid.
    struct Window
    {
        bool valid = false;
        int  act = 0;
        int  stepBegin = 0, stepCount = 8;
        int  rowLo = 0, rowCount = 8;   // absolute scale rows (base octave 0), or drum lanes
        bool drum = false;
    };
    Window window (const Project&, const Context&) const;

    // Pitch (or drum note / Chord degree) shown on STEP row r, -1 = none.
    int stepRowPitch (const Act&, int actIdx, int row) const;

    int getPage() const { return page; }

private:
    static constexpr int kUnset = -100000;

    struct Hold
    {
        int  id = -1;
        int  step = -1;          // absolute step (STEP) or Act index (ACTS)
        int  pitch = -1;
        bool pendingRemove = false;
        int  removeStep = -1;    // origin of the note a release would remove
        bool used = false;       // consumed by a tie / copy: the release does nothing
    };

    Model model;
    View  view = View::Step;
    bool  follow = true;
    bool  shiftHeld = false, clearHeld = false, lengthHeld = false;
    int   page = 0;              // 8-step page of the focused Act
    int   lastAct = -1;
    std::array<int, 16> rowBase;   // per Act: absolute scale row (pitched) / first lane (Drum)
    std::array<int, 16> keysBase;  // per Act: absolute scale row of the KEYS bottom-left pad
    std::vector<Hold> holds;
    std::array<bool, kNumIds> pressed {};   // lit while held (KEYS pads, buttons)

    Hold* findHold (int id);
    void  dropHold (int id);
    void  recentre (const Project&, int act);
    void  clampRowBase (const Project&, int act);
    void  handleStep (const Project&, const Context&, int id, bool pressed, float vel, std::vector<Command>&);
    void  handleActs (const Project&, const Context&, int id, bool pressed, std::vector<Command>&);
    void  handleButton (const Project&, const Context&, ButtonHit, bool pressed, std::vector<Command>&);
    void  scroll (const Project&, const Context&, int rows);
    int   pageCount (const Act&) const;
    int   rowsPerScroll (const Act&) const;
};

// A note's origin step covering (step, pitch): the note itself when it starts
// there, else the nearest earlier note of that pitch long enough to reach it.
// Returns -1 when the cell is empty.
int coveringOrigin (const Act&, int step, int pitch);

} // namespace gridtheory::launchpad
