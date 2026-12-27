// LinnStrumentGrid.h
//
// The LinnStrument as a step sequencer surface: the pure half (bytes, input
// decoding and the surface model), unit tested in Tests/LinnStrumentTests.cpp.
// ControllerHub owns the device and applies the Commands with undo, exactly
// like the Launchpad's.
//
// SOURCES. Everything here comes from Roger Linn Design's firmware repository
// (github.com/rogerlinndesign/linnstrument-firmware), read at tag 2.3.4, the
// current release:
//   - user_firmware_mode.md: User Firmware Mode (UFM). NRPN 245 = 1 / 0 on any
//     channel enters / leaves it; rows are MIDI channels 1..8 from the bottom;
//     columns are note numbers, 0 = the switch column; a press is a Note On
//     with the strike velocity; CC 9 / 10 / 11 / 12 with value 1 on a row's
//     channel enable slide / X / Y / Z for that row; CC 20 / 21 / 22 =
//     column, row, colour of one LED. Slides: CC 119 = the column being left,
//     Note On of the new column (first cell's velocity), then Note Off of the
//     old column whose velocity is the NEW column.
//   - midi.md: colour values (1 red, 2 yellow, 3 green, 4 cyan, 5 blue,
//     6 magenta, 7 off, 8 white, 9 orange, 10 lime, 11 pink), NRPN 299 =
//     "query the value of parameter N".
//   - Source (2.3.4), where the docs are thin:
//       ls_settings.ino changeUserFirmwareMode: entering clears the LEDs and
//         turns slide / X / Y / Z off on every row; every change (ours, or
//         the player holding OS Update in Global Settings) sends NRPN 245
//         with the new state on channel 9. Re-sending the current state is a
//         no-op and sends nothing.
//       ls_midi.ino: CC 20 accepts 0..NUMCOLS-1, CC 21 0..7; CC 22 draws on
//         LED_LAYER_CUSTOM2 in UFM (cleared when UFM ends), only while no
//         settings panel is showing; 1..11 light the cell, 0 turns it off.
//         CC 20 / 21 / 22 lose to the player's CC fader assignments when a
//         fader uses one of those numbers (faders default to CC 1..8).
//       ls_handleTouches.ino: in UFM only the Global Settings switch keeps
//         its job; the other seven switches are reported as note 0 on their
//         row's channel. Release = Note Off carrying the strike velocity.
//         Holding Per-Split Settings and Global Settings together still puts
//         the LinnStrument to sleep.
//       linnstrument-firmware.ino: NUMCOLS = 17 on a LinnStrument 128 (16
//         playing columns), 26 on the 200 (25); switch rows bottom to top:
//         0 Global Settings, 1 Split, 2 Switch 2, 3 Switch 1, 4 Octave /
//         Transpose, 5 Volume, 6 Preset, 7 Per-Split Settings.
//   - Tag 2.4.0 (in the repository, its README says not released yet) adds
//     NRPN 272 = model (128 or 200) to the queryable parameters. We ask for
//     it on connect; 2.3.4 does not answer, and the Settings size is used.
//
// THE SURFACE (16 playing columns x 8 rows; on a 200 the step views use the
// left 16 columns and KEYS uses all 25):
//   STEP   16 steps (one bar of 16ths) x 8 rows of the focused Act: 8 scale
//          rows, or 8 drum lanes. Press = add a note at the strike velocity,
//          press a note = remove it. Press and SLIDE right draws the note's
//          length (slide mode is on for every row); holding a note and
//          pressing further right on its row does the same.
//   NOTE   The 16 steps as faders: rows 0-6 = 7 levels, row 7 = parameter
//          (VEL GATE CHANCE NUDGE RATCHET COND SLIDE MUTE; Drum: the lane on
//          the right). Hold a column and press another to ramp.
//   KEYS   A chromatic keyboard with rows a fourth apart (+5 semitones, the
//          LinnStrument's own default row offset), scale tones lit, root
//          accented, chord-track tones while playing. Drum: one lane per row.
//          Played on the MIDI thread, so Rec and Arp hear it like a keyboard.
//          The bottom-left note (C2 + key) is our choice, not the firmware's.
// The switch column (row 0 stays Global Settings):
//   7 Per-Split Settings  STEP / NOTE      3 Switch 1   CLEAR (hold + cell)
//   6 Preset              KEYS             2 Switch 2   UNDO (hold + cell = REDO)
//   5 Volume              MENU (hold = momentary, tap = stays open)
//   4 Octave / Transpose  NAV (hold): pages, scroll, Act length
//   1 Split               REC
// MENU (16 columns): row 7 Acts A-P (hold one, press another = copy), row 6
// Blocks, row 5 mode / length / step rate, row 4 undo / redo / dup / halve /
// SEQ / SONG / FILL / MUTE / clear / START, row 3 GEN, chord follow, chord
// track, octave, row 2 NOTE parameters + chord assist, row 1 key + scale,
// row 0 views + FOLLOW.
//
// LEDs have 10 colours and no brightness, so the palette is chosen per job
// (note start vs tail, guide, playhead) rather than by dimming.

#pragma once

#include <array>
#include <cstdint>
#include <vector>
#include "LinnStrumentLights.h"
#include "LaunchpadSurface.h"

namespace gridtheory::linnstrument
{

// ---------------------------------------------------------------------------
// Device geometry and colours
// ---------------------------------------------------------------------------

enum class Size { Linn128 = 0, Linn200 = 1 };

constexpr int kRows    = 8;
constexpr int kMaxCols = 26;         // the 200's NUMCOLS, switch column included
constexpr int kSteps   = 16;         // step views: columns 1..16
inline int numCols  (Size s) { return s == Size::Linn200 ? 26 : 17; }
inline int playCols (Size s) { return numCols (s) - 1; }
inline Size sizeForModel (int model) { return model == 200 ? Size::Linn200 : Size::Linn128; }

// Switch-column rows (firmware constants).
enum SwitchRow { kGlobalSettingsRow = 0, kSplitRow = 1, kSwitch2Row = 2, kSwitch1Row = 3,
                 kOctaveRow = 4, kVolumeRow = 5, kPresetRow = 6, kPerSplitRow = 7 };

// Colour values for CC 22 (midi.md). 0 turns the LED off.
enum Colour : uint8_t { Off = 0, Red = 1, Yellow = 2, Green = 3, Cyan = 4, Blue = 5,
                        Magenta = 6, White = 8, Orange = 9, Lime = 10, Pink = 11 };

// The nearest LinnStrument colour to an ARGB (the grid's palette).
Colour nearestColour (juce::uint32 argb);

using LedFrame = std::array<uint8_t, kRows * kMaxCols>;
inline int cellIndex (int col, int row) { return row * kMaxCols + col; }

// ---------------------------------------------------------------------------
// Messages
// ---------------------------------------------------------------------------

constexpr int kNrpnUserFirmware = 245;
constexpr int kNrpnQuery        = 299;
constexpr int kNrpnModel        = 272;   // 2.4.0 and later
constexpr int kCcSlide = 9, kCcX = 10, kCcY = 11, kCcZ = 12;
constexpr int kCcColumn = 20, kCcRow = 21, kCcColour = 22;
constexpr int kCcSlideFrom = 119;

void appendEnterUserFirmware (std::vector<Msg>&);    // NRPN 245 = 1 on channel 1
void appendLeaveUserFirmware (std::vector<Msg>&);    // NRPN 245 = 0
void appendQuery (std::vector<Msg>&, int param);     // NRPN 299 = param on channel 1
// Per row: slide on or off, X / Y / Z off (a fresh UFM already has them off,
// but a LinnStrument left in UFM by another program may not).
void appendRowSetup (std::vector<Msg>&, bool slide);

// Sends only the LEDs that changed, with the CC 20 / 21 cursor tracked so an
// unchanged column or row is not repeated. The cursor is re-sent at the
// start of every update, in case something else moved it. (0, 0), the
// Global Settings switch, belongs to the firmware and is never written.
class LedWriter
{
public:
    LedWriter() { invalidate(); }
    void invalidate() { sent.fill (0xFF); }
    // Forget one column so the next update re-sends it (a slow rolling
    // refresh repairs LEDs dropped while a settings panel was open).
    void invalidateColumn (int col);
    // At most maxCells cells; returns how many were sent. Cells beyond the
    // device's columns are skipped.
    int update (const LedFrame& next, Size, int maxCells, std::vector<Msg>& out);
    bool isSent (const LedFrame& f, Size s) const;

private:
    LedFrame sent;
};

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

struct InEvent
{
    enum class Type { None, Press, Release, Slide, ModeChanged, ModelReply };
    Type type = Type::None;
    int  col = 0, row = 0;
    int  fromCol = -1;    // Slide: the column left
    int  velocity = 0;    // Press / Slide: strike velocity 1..127
    int  value = 0;       // ModeChanged: 0 / 1, ModelReply: 128 / 200
};

// Turns the LinnStrument's UFM output into events. Allocation-free and
// lock-free: runs on the MIDI input thread.
class InputDecoder
{
public:
    InputDecoder() { reset(); }
    void reset();
    InEvent decode (const uint8_t* data, int size);

private:
    std::array<int, 16> nrpnMsb {}, nrpnLsb {}, dataMsb {};
    std::array<int, kRows> slideFrom {};          // CC 119 seen, waiting for its Note On
    std::array<uint32_t, kRows> slideOffPending {};  // columns whose next Note Off ends a slide
};

// ---------------------------------------------------------------------------
// The surface
// ---------------------------------------------------------------------------

enum class GridView { Step, Note, Keys };
const char* gridViewName (GridView);

using launchpad::Command;
using launchpad::Context;
using launchpad::NoteParam;

class GridSurface
{
public:
    GridSurface() { rowBase.fill (kUnset); keysBase.fill (kUnset); modeSeen.fill (-1); }

    void setSize (Size s) { size = s; }
    Size getSize() const  { return size; }
    GridView getView() const { return view; }
    void setView (GridView v) { if (v != view) { view = v; holds.clear(); } }
    bool isMenuShown() const  { return menuDown || menuLatched; }
    bool isMenuLatched() const { return menuLatched; }
    bool isNavHeld() const    { return navHeld; }
    bool isFollowing() const  { return follow; }
    void setFollowing (bool on) { follow = on; }
    int  getPage() const      { return page; }
    NoteParam getNoteParam() const { return noteParam; }
    // What NOTE is showing: SLIDE is KEYS on an Arp Act.
    const char* noteTitle() const { return arpShown && noteParam == NoteParam::Slide ? "KEYS" : launchpad::noteParamName (noteParam); }
    int  getNoteLane() const  { return noteLane; }

    // Per tick, before handle / render: recentres on Act changes, follows
    // the playhead, clamps the page and rows.
    void sync (const Project&, const Context&);

    // One decoded event (Press / Release / Slide; others are ignored).
    void handle (const Project&, const Context&, const InEvent&, std::vector<Command>&);

    void render (const Project&, const Context&, LedFrame&) const;

    // KEYS: the pitch a cell plays (col 1..playCols), -1 = none.
    int keysPitch (const Project&, int act, int row, int col) const;
    // KEYS notes play only with no overlay or modifier in the way.
    bool keysLive() const { return view == GridView::Keys && ! isMenuShown() && ! navHeld && ! clearHeld && ! undoHeld; }

    // STEP: the pitch (or drum note) on row r, -1 = none.
    int stepRowPitch (const Act&, int actIdx, int row) const;

    // The editor's outline of what the LinnStrument shows.
    launchpad::Surface::Window window (const Project&, const Context&) const;

private:
    static constexpr int kUnset = -100000;

    struct Hold
    {
        int  cell = -1;          // cellIndex of the finger
        int  step = -1;
        int  pitch = -1;
        int  level = 0;          // NOTE: the level pressed
        bool pendingRemove = false;
        int  removeStep = -1;
        bool used = false;
    };

    Size size = Size::Linn128;
    GridView view = GridView::Step;
    GridView padView = GridView::Step;   // KEYS toggles back to this
    bool follow = true;
    bool clearHeld = false, undoHeld = false, navHeld = false;
    bool menuDown = false, menuLatched = false, menuUsed = false, menuClosingPress = false;
    int  page = 0;                       // 16-step page
    int  lastAct = -1;
    std::array<int, 16> rowBase;         // per Act: absolute scale row / first lane
    std::array<int, 16> keysBase;        // per Act: MIDI note of the bottom-left key
    std::array<int, 16> modeSeen;        // per Act: the mode rowBase was set for
    std::vector<Hold> holds;
    std::array<bool, kRows * kMaxCols> pressed {};
    NoteParam noteParam = NoteParam::Velocity;
    bool arpShown = false;
    int  noteLane = 0;
    int  actHold = -1;                   // MENU: Act held (copy source)

    Hold* findHold (int cell);
    void  dropHold (int cell);
    void  recentre (const Project&, int act);
    void  clampRowBase (const Project&, int act);
    int   defaultKeysBase (const Act&) const;
    int   pageCount (const Act&) const;
    void  scroll (const Project&, const Context&, int rows);

    void  press   (const Project&, const Context&, int col, int row, int vel, std::vector<Command>&);
    void  release (const Project&, const Context&, int col, int row, std::vector<Command>&);
    void  slide   (const Project&, const Context&, int row, int from, int to, int vel, std::vector<Command>&);
    void  pressSwitch   (const Project&, const Context&, int row, bool down, std::vector<Command>&);
    void  pressStep     (const Project&, const Context&, int c, int row, int vel, std::vector<Command>&);
    void  pressNote     (const Project&, const Context&, int c, int row, std::vector<Command>&);
    void  pressMenu     (const Project&, const Context&, int c, int row, std::vector<Command>&);
    void  pressNav      (const Project&, const Context&, int c, int row, std::vector<Command>&);

    void  renderStep (const Project&, const Context&, LedFrame&) const;
    void  renderNote (const Project&, const Context&, LedFrame&) const;
    void  renderKeys (const Project&, const Context&, LedFrame&) const;
    void  renderMenu (const Project&, const Context&, LedFrame&) const;
    void  renderNav  (const Project&, const Context&, LedFrame&) const;
    void  renderSwitches (const Context&, LedFrame&) const;
};

} // namespace gridtheory::linnstrument
