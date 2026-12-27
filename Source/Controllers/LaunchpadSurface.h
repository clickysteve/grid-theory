// LaunchpadSurface.h
//
// The Launchpad as a sketching surface: the pure half. It turns pad and
// button events into Commands and renders the Project into a Frame of LED
// colours. It never touches devices, locks or the processor, so every
// behaviour here is unit tested (Tests/LaunchpadTests.cpp); ControllerHub
// owns the devices and applies the Commands with undo. The on-screen virtual
// Launchpad drives the very same Surface.
//
// Ten views. Rows are counted from the bottom (row 0) to the top (row 7).
// The three view buttons each hold two views, plus one more with Shift:
//
//            tap        tap again   with Shift
//   ACTS     ACTS       ARRANGE     GEN       (a third tap: PERFORM)
//   STEP     STEP       NOTE        MOD
//   KEYS     KEYS       SCALE       CHORDS
//
// Row 1 of ACTS also launches every view, and the Pro models have direct
// buttons for GEN / MOD / ARRANGE (see LaunchpadProtocol.h).
//
//   STEP     8 steps x 8 rows of the focused Act. Pitched modes show 8 scale
//            rows, Drum shows 8 lanes. Tap to add (pad velocity = note
//            velocity), tap a note to remove it, hold a note and tap further
//            right on its row to set its length. In Poly with chord assist
//            on, a tap stamps the whole chord and a tap on a note clears the
//            step, like the grid. Arrows page and scroll; the page follows
//            the playhead while FOLLOW is lit.
//   NOTE     The same 8 steps as faders. Row 0 picks the parameter:
//            VEL GATE CHANCE NUDGE RATCHET COND SLIDE MUTE. Rows 1-7 set
//            the value (7 levels). Hold one column and tap another to ramp
//            VEL / GATE / CHANCE / NUDGE across the steps between. In Drum
//            the per-note parameters edit one lane (the last one tapped in
//            STEP; Up / Down change it), elsewhere every note on the step.
//   MOD      Row 0 picks the target: LFO 1-4, CC lane 1-4. A CC lane draws
//            per-step values over the STEP page (7 levels, hold + tap ramps
//            at full resolution, tap the top of a bar to clear the step).
//            An LFO shows its settings (shape / rate / depth / destination /
//            reset / smooth, and a live phase meter); tap its target pad
//            again to DRAW a 16-point cycle (switches the shape to Drawn;
//            Left / Right show points 1-8 and 9-16).
//   GEN      The pattern generators on pads. Drum: 11 styles, density /
//            syncopation / ghosts / hats / fills faders. Mono / Poly: role
//            (melody / bass / chords in Poly, acid in Mono), follow the
//            chord track, range, density / change / smooth faders, loop
//            length, octave; ACID has slide / accent / octave-jump faders
//            and three widths of note choice instead, CHORDS its style,
//            what is stacked and how many. Row 1: keep the rhythm, keep the
//            pitches, then the phrase amount. Row 0:
//            DICE (new seed), NEXT (next generation), then thin / thicken or
//            octave down / up, mutate, humanize, rotate left / right. Fader
//            moves re-render with the same seed; Undo / Redo browse takes.
//   KEYS     Play the Act's scale on an in-key grid (rows a fourth apart), or a
//            4x4 drum pad block in Drum mode. Notes go into the plugin like a
//            keyboard, so REC records them and Arp mode arpeggiates them. The
//            pads themselves are handled on the MIDI thread by ControllerHub
//            (keysPitch below) so they play without waiting for the UI.
//   SCALE    Key (a piano octave on rows 6-7, scale tones lit), scale (rows
//            3-4), chord assist voicing + inversion (row 2), chord assist on,
//            chord-track (row 1), how the Act follows the chords (row 5), octave transpose (row 0).
//   CHORDS   Chords in key to play and to write the song's chords with. Columns
//            are the seven degrees and the key chord again; rows 2-6 triad,
//            7th, 9th, sus 2, sus 4; row 7 the triads of the parallel key.
//            Hold on row 0: spread, 1st, 2nd inversion; its last two pads
//            (and Up / Down) are the octave. Row 1 is the song's chords,
//            eight at a time (Left / Right): hold one and press a chord to
//            put it there, hold the pad after the last to add one. While one
//            is held the chords come in the inversion nearest to the one
//            before it. Played on the MIDI thread, like KEYS.
//   ACTS     Top two rows pick the Act (hold one and tap another to copy it),
//            the next two pick the Block, then a row of mode + length pads,
//            SEQ / SONG + START (beat / bass / chords / melody), the view
//            launcher with canon voices 2-4 on its right (Mono / Poly), and
//            the Act's step rate.
//   ARRANGE  The focused Block's cells on rows 4-7 (32 per page, Left /
//            Right), the 16 Acts as brushes on rows 0-1, a BLANK and an
//            ERASE brush plus Block length on row 3, SEQ on row 2. Tap a cell
//            to paint it (tap again to empty it), hold one and tap another to
//            paint the range.
//   PERFORM  Playing the arrangement. Rows 6-7 the Acts (they start when the
//            launch pads say), rows 4-5 the drum mutes, row 3 the held
//            effects (HoldFx, left to right), row 2 the scene fader from A
//            to B. Row 1: launch now / next beat / next bar / end of the
//            pattern, carry on from the same step, and at the right end
//            record what is played into the Song. Row 0, first pad: while it
//            is held, mutes collect; they land together on the bar after.
// The right column is REC, UNDO, CLEAR, DUPLICATE, LENGTH, FOLLOW, HEAR
// (Shift, held: FILL), PLAY (Shift: MUTE) on every model (see LaunchpadProtocol.h for the button map).
//
// Pads without dynamics (Mini MK3, MK2, the older models, the mouse) enter
// notes at the entry velocity. Holding Shift in STEP or KEYS turns the grid
// into a picker for it: column c = kEntryVelocities[c], drawn as a staircase
// with the chosen column bright. Shift + pad means nothing else in those
// views, so the picker costs no gesture.

#pragma once

#include <array>
#include <string>
#include <vector>
#include "LaunchpadProtocol.h"
#include "../GridTheoryTypes.h"
#include "../Palette.h"
#include "../Progression.h"

namespace gridtheory::launchpad
{

enum class View { Step, Keys, Acts, Note, Mod, Gen, Scale, Arrange, Chords, Perform };

const char* viewName (View);
// One line on what the view does, for the on-screen Launchpad.
const char* viewHint (View);

// NOTE view parameters (row 0, left to right).
enum class NoteParam { Velocity, Gate, Chance, Nudge, Ratchet, Cond, Slide, Mute };
constexpr int kNumNoteParams = 8;
const char* noteParamName (NoteParam);

// GEN fields a fader or pad sets.
enum class GenField { Role, Density, Change, Smooth, Length, Range, Octave, Follow,
                      Style, Sync, Ghosts, Hats, Fills,
                      Phrase, AcidSlide, AcidAccent, AcidJump, AcidColour,
                      ChordStyle, ChordColour, ChordCount,
                      Keep,     // 0 nothing, 1 the rhythm, 2 the pitches
                      Engine,   // Drum: a DrumEngine
                      ListItem }; // corners / count / fill of item value / 32, set to value % 32 (fill: f)

// GEN one-shot actions (row 0, and START in ACTS).
enum class GenAction { Dice, Next, Thin, Thicken, OctDown, OctUp, Mutate, Humanize, RotLeft, RotRight };

// LFO fields the MOD view sets.
enum class LfoField { Shape, Rate, Synced, Depth, Target, Cc, Reset, Smooth, Point, Draw };

// SCALE view chord-assist fields.
enum class AssistField { On, Voicing, Inversion };

// KEYS: which note is where. Saved as a number, append only.
//   InKey    only the scale; each row starts a fourth up, so notes repeat
//   Octaves  only the scale; each row is the next octave
//   Fourths  every semitone; a row up is a fourth (a bass, a LinnStrument)
//   Wicki    whole tones across, a fourth up, a fifth up and right
//   Thirds   major thirds across, minor thirds up: triads are three pads
//            that touch
//   Piano    white keys with the black keys on the row above
// Fourths, Wicki and Thirds are isomorphic: a shape is the same everywhere.
enum class KeysLayout { InKey, Octaves, Fourths, Wicki, Thirds, Piano };
constexpr int kNumKeysLayouts = 6;
const char* keysLayoutName (KeysLayout);    // on the pads
const char* keysLayoutLabel (KeysLayout);   // in menus

// START pads: what a new idea starts as.
enum class StartKind { Beat, Bass, Chords, Melody };

// The values behind the pads, shared with the hub and the tests.
constexpr std::array<int, 8>   kGenLengths   { 2, 3, 4, 5, 6, 8, 12, 16 };
constexpr std::array<int, 7>   kLfoRates     { 1, 2, 4, 8, 16, 32, 64 };     // rateDivision ids
constexpr std::array<float, 8> kLfoDepths    { -1.0f, -0.5f, -0.25f, 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
constexpr std::array<int, 4>   kLfoCcs       { 1, 11, 71, 74 };              // CC out pads (toggle)
constexpr std::array<int, 6>   kRatchets     { 1, 2, 3, 4, 6, 8 };
constexpr std::array<int, 6>   kActRates     { 4, 8, 16, 32, 12, 24 };       // 1/4 1/8 1/16 1/32 1/8T 1/16T
constexpr std::array<int, 4>   kBlockLengths { 4, 8, 16, 32 };
// Scale pads in musical order (rows 4 then 3).
constexpr std::array<Scale, 13> kScalePads {
    Scale::Major, Scale::NaturalMinor, Scale::Dorian, Scale::Mixolydian,
    Scale::PentatonicMajor, Scale::PentatonicMinor, Scale::Blues, Scale::HarmonicMinor,
    Scale::MelodicMinor, Scale::Phrygian, Scale::Lydian, Scale::Locrian, Scale::Chromatic };

// COND levels (rows 1..7 of the NOTE view's COND page).
TrigCondition condForLevel (int level);   // level 1..7
int           levelForCond (const TrigCondition&);   // 1..7, 0 = something else

// STEP: what a held note offers, three rows of eight, top first. The chance is
// the note's own, a condition is the whole step's.
struct HoldChoice
{
    enum class Kind { None, Always, Chance, Cond };
    Kind          kind = Kind::None;
    float         chance = 1.0f;
    TrigCondition trig;
};
HoldChoice holdChoice (int menuRow, int col);
constexpr double kHoldMenuMs = 350.0;   // held this long, nothing else pressed

// Level (1..7) <-> value for the NOTE view and CC drawing.
float noteLevelValue (NoteParam, int level);
int   noteValueLevel (NoteParam, float value);
int   ccLevelValue (int level);       // 0..127
int   ccValueLevel (int value);       // 1..7 (0 = no value)
float lfoLevelValue (int level);      // -1..1, row 4 = 0
int   lfoValueLevel (float value);    // 1..7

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
        ToggleHear,     // whether a note sounds when it is placed
        TogglePlay,     // the host's transport
        SetFill,        // flag
        Audition,       // pitch, velocity (on the Act's channel)

        StampChord,     // act, step, value = absolute scale row of the root, velocity
        SetStepParam,   // act, step, pitch (-1 = every note), value = (int) NoteParam, f = value, flag = toggle
        SetStepTrig,    // act, step, trig
        SetCc,          // act, value = lane, step, arg = 0..127 or -1 to clear
        ClearCcLane,    // act, value = lane
        SetLfo,         // act, value = slot, arg = (int) LfoField, step = point / int value, f = float value
        SetGen,         // act, arg = (int) GenField, value = int value, f = float value
        Gen,            // act, value = (int) GenAction
        StartFrom,      // act, value = (int) StartKind
        SetKey,         // act, value = 0..11
        SetScale,       // act, value = (int) Scale
        SetAssist,      // arg = (int) AssistField, value
        ToggleCanon,    // act, value = canon voice 0..2
        SetChordFollow, // act, value = ChordFollow
        ToggleChordTrack, // act
        SetOctave,      // act, value = octaveTranspose
        SetActRate,     // act, value = seqRateDivision
        SetBlockCell,   // value = block, step = cell, arg = Act index / kBlockCellEmpty / kBlockCellBlank;
                        // flag = take the Act out, which can shorten the Block (removeBlockCell)
        SetBlockLength, // value = block, arg = cells
        SetEntryVelocity // value = 1..127: what pads without dynamics enter notes at
        , ToggleLaneMute // act, value = drum lane, flag = wait for the others
        , SetSceneFader  // f = 0..1
        , SetLaunch      // value = Project::Launch, flag = carry on
        , RecordSong
        , ToggleArpKey  // act, pitch: a key of the arpeggio, in or out
        , SetSeqView    // value = (int) SeqView: what the screen shows the sequence as
        , PutChord      // value = which of the song's chords (one past the last adds), notes
    };

    Type  type = Type::AddNote;
    int   act = 0, step = 0, pitch = 0, value = 0;
    float velocity = 0.8f;
    bool  flag = false;
    int   arg = 0;
    float f = 0.0f;
    juce::uint64 notes = kNoNotes;      // packNotes
    TrigCondition trig {};
};

// The colours the pads (and the LinnStrument) draw with. The default is
// CLASSIC: notes in their mode colour, drum lanes in their lane colour and
// the original guide / playhead colours, so a default Context renders what
// the surfaces always did. `themed` mirrors a 1-bit UI theme instead: every
// note is the theme's ink (velocity as brightness), the grid guides are the
// ink at a few percent, the playhead is a lit column in the activity colour
// and the focused Act is the selection colour. ControllerHub fills it from
// the UI theme each tick; padPaletteFromRoles() picks LED-safe colours.
struct PadPalette
{
    bool         themed   = false;
    juce::uint32 note     = 0xFFF2F2F2;   // notes in every mode, factory drum lanes
    juce::uint32 guide    = 0xFFF2F2F2;   // drawn at a few percent: beat / root guides
    juce::uint32 playhead = 0xFF00E05A;   // the playhead column
    juce::uint32 current  = 0xFFFF3B5C;   // focused Act / Block / cell
    juce::uint32 playing  = 0xFF00E05A;   // the Act / Block that is playing

    // The theme's own colours where it has them (the Custom palette's mode
    // and drum-sound colours), 0 = the note colour. Indexed by Mode and by
    // factory drum slot (Kick .. Ride, Palette.h order).
    std::array<juce::uint32, 5>  modes {};
    std::array<juce::uint32, 10> lanes {};

    juce::uint32 modeARGB (Mode m) const
    {
        if (! themed) return palette::modeARGB (m);
        const auto v = modes[(size_t) juce::jlimit (0, 4, (int) m)];
        return v != 0 ? v : note;
    }

    // A drum lane, the way the screen picks it (ui::laneColour): a colour
    // the user picked in the lane menu is kept; a factory colour (or none)
    // is the theme's colour for that drum slot, else the Drum colour, else
    // the note colour. Classic: unchanged.
    juce::uint32 laneARGB (const Act& a, int lane) const
    {
        if (! themed) return palette::drumLaneARGB (a, lane);
        int slot = ((lane % 10) + 10) % 10;
        if (lane >= 0 && lane < (int) a.drum.lanes.size())
        {
            const auto argb = a.drum.lanes[(size_t) lane].colourARGB;
            if (argb != 0)
            {
                slot = -1;
                for (int i = 0; i < 10; ++i)
                    if (palette::drumFallbackARGB (i) == argb) slot = i;
                if (slot < 0) return argb;
            }
        }
        if (lanes[(size_t) slot] != 0) return lanes[(size_t) slot];
        return modeARGB (Mode::Drum);
    }
};

// A theme's six palette roles -> LED colours. LEDs cannot be darker than
// off, so the brighter of ink and paper becomes the note colour (Atari and
// Paper draw dark ink on light paper). A role that is too dark to light, or
// too close to the note colour to tell apart (Atari: every role is ink),
// falls back to a distinct colour, so the playhead and the focused Act can
// always be told from a note and from each other.
PadPalette padPaletteFromRoles (juce::uint32 paper, juce::uint32 ink,
                                juce::uint32 activity, juce::uint32 selection);

// Everything the surface reads besides the Project. Filled by the hub each
// tick from the processor and the Sequencer's published atomics.
struct Context
{
    int  focusAct   = 0;
    int  focusBlock = 0;
    bool playing    = false;
    int  playStep   = -1;    // focused Act's current step while it is the one playing, else -1
    int  playRaw    = -1;    // its raw step counter (polymeter lanes loop on their own), else -1
    double playPos  = -1.0;  // its continuous step position (lanes on their own clock), else -1
    int  playingAct = -1;
    int  playingBlock = -1;
    int  playBlockCell = -1; // focused Block's current cell while it is the one playing, else -1
    bool recArmed = false, muted = false, fill = false;
    bool hearNotes = true;               // placed notes sound
    bool canUndo  = false, canRedo = false;
    bool seqOn    = false, songOn = false;
    int  seqView  = 0;                   // the view of the sequence on the screen
    bool chordValid = false;             // chord-track chord at the playhead, for KEYS
    std::array<bool, 12> chordPcs {};
    int  chordIndex = -1;                // which of the song's chords that is
    // The focused Act's LFO slots (UI mirrors), live while it is playing.
    bool lfoLive = false;
    std::array<float, 4> lfoPhase {}, lfoValue {};
    float pulse = 0.0f;                  // 0..1, drives pulsing LEDs
    double nowMs = 0.0;                  // a clock, for how long a pad has been held
    // Pads without dynamics (Mini MK3, MK2, the older models, the mouse):
    // the velocity their notes go in at, and whether Shift + a grid pad in
    // STEP / KEYS picks it (false while a velocity-sensitive Launchpad is
    // connected, where Shift + pad means nothing and the velocity is real).
    int  entryVelocity  = kDefaultEntryVelocity;
    bool velocityPicker = false;
    // Screen state the pads mirror (from the editor; -1 = none, or no editor).
    int  queuedAct  = -1;                // about to start
    juce::uint32 holdFx = 0;             // held here or on the screen
    float scene     = 0.0f;              // the fader, 0..1
    bool songRec    = false;
    int  recCursor  = -1;                // step-record cursor in the focused Act (armed, stopped)
    int  focusStep  = -1, focusPitch = -1;   // the Inspector's note in the focused Act
    PadPalette palette;
};

// NOTE on an Arp Act: SLIDE means nothing there, so that page is KEYS, the
// keys the arp walks through. In key, whole octaves to a row where they fit,
// from C1 up. row counts from the bottom of the seven, -1 = nothing there.
inline bool arpKeysPage (const Act& a, NoteParam p) { return a.mode == Mode::Arp && p == NoteParam::Slide; }
inline bool noteParamAvailable (const Act& a, NoteParam p) { return p != NoteParam::Slide || a.mode == Mode::Mono || a.mode == Mode::Arp; }
int arpKeyPitch (const Act& a, int row, int col, int columns);
// The repeats a step shows: the drum's own when `pitch` names one.
int shownRepeats (const Act& a, const GridStep& st, int pitch);

// The step a row's lane is on in the focused Act: the Act's playStep, or for
// a polymeter / rate lane (Drum) its own step. -1 = not playing.
int lanePlayStep (const Act& a, int lane, const Context& c);

class Surface
{
public:
    explicit Surface (Model m = Model::X) : model (m) { rowBase.fill (kUnset); keysBase.fill (kUnset); }

    void  setModel (Model m) { model = m; }
    Model getModel() const   { return model; }
    View  getView() const    { return view; }
    void  setView (View v);
    // A short name for what just changed (view, NOTE parameter, MOD target),
    // to show on the pads (PadText.h). Taking it clears it; empty = nothing.
    std::string takeAnnouncement() { std::string s; s.swap (announcement); return s; }
    // Shift + grid pad in STEP / KEYS is picking the entry velocity.
    bool velocityPickerShown (const Context& c) const
    {
        return shiftHeld && c.velocityPicker && (view == View::Step || view == View::Keys || view == View::Chords);
    }
    bool  isFollowing() const { return follow; }
    void  setFollowing (bool on) { follow = on; }
    KeysLayout getKeysLayout() const { return keysLayout; }
    void  setKeysLayout (KeysLayout l) { keysLayout = l; }
    bool  isShiftHeld() const { return shiftHeld; }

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
    // What a grid pad plays in the views that play (KEYS, CHORDS), packNotes.
    juce::uint64 padNotes (const Project&, int act, int row, int col) const;
    bool playsNotes() const { return view == View::Keys || view == View::Chords; }

    // The STEP-page window, so the editor can outline it on the grid (STEP,
    // NOTE and the CC lanes of MOD).
    struct Window
    {
        bool valid = false;
        int  act = 0;
        int  stepBegin = 0, stepCount = 8;
        int  rowLo = 0, rowCount = 8;   // absolute scale rows (base octave 0), or drum lanes
        bool drum = false;
        bool columnsOnly = false;       // NOTE / MOD: outline the steps, not the rows
    };
    Window window (const Project&, const Context&) const;

    // Pitch (or drum note / Chord degree) shown on STEP row r, -1 = none.
    int stepRowPitch (const Act&, int actIdx, int row) const;

    int getPage() const { return page; }
    NoteParam getNoteParam() const { return noteParam; }
    // What NOTE is showing: SLIDE is KEYS on an Arp Act.
    const char* noteTitle() const { return arpShown && noteParam == NoteParam::Slide ? "KEYS" : noteParamName (noteParam); }
    int  getModTarget() const { return modTarget; }
    bool isLfoDrawing() const { return lfoDraw; }
    int  getNoteLane() const { return noteLane; }
    // The ARRANGE brush: an Act index, kBlockCellBlank or kBlockCellEmpty (erase).
    int  brushFor (const Context&) const;

    // Hold a button or pad without a second finger (the virtual Launchpad's
    // right-click). Latched ids stay pressed until latched again.
    // PERFORM: effects held (HoldFx), and whether mutes are being collected.
    juce::uint32 heldFx() const;
    bool holdsMutes() const { return view == View::Perform && pressed[(size_t) padId (0, 0)]; }
    // The device or panel has gone: nothing is held any more.
    void letGo() { pressed.fill (false); holds.clear(); shiftHeld = clearHeld = lengthHeld = fillHeld = false; }
    bool isPressed (int id) const { return id >= 0 && id < kNumIds && pressed[(size_t) id]; }

private:
    static constexpr int kUnset = -100000;
    static constexpr int kBrushFocus = -100;   // brush = whatever Act is focused

    struct Hold
    {
        int  id = -1;
        int  step = -1;          // absolute step (STEP / NOTE / MOD), Act index (ACTS), cell (ARRANGE)
        int  pitch = -1;
        int  level = 0;          // NOTE / MOD: the level pressed
        bool pendingRemove = false;
        int  removeStep = -1;    // origin of the note a release would remove
        bool used = false;       // consumed by a tie / copy / ramp: the release does nothing
        bool clears = false;     // STEP with chord assist: a release empties the step
        double since = 0.0;      // STEP: when it went down
        bool menu = false;       // STEP: held long enough, the pads offer conditions
        int  origin() const { return pendingRemove ? removeStep : step; }
    };

    Model model;
    View  view = View::Step;
    bool  follow = true;
    KeysLayout keysLayout = KeysLayout::InKey;
    bool  shiftHeld = false, clearHeld = false, lengthHeld = false, fillHeld = false;
    int   page = 0;              // 8-step page of the focused Act
    int   lastAct = -1;
    std::array<int, 16> rowBase;   // per Act: absolute scale row (pitched) / first lane (Drum)
    std::array<int, 16> keysBase;  // per Act: absolute scale row of the KEYS bottom-left pad
    std::vector<Hold> holds;
    std::array<bool, kNumIds> pressed {};   // lit while held (KEYS pads, buttons)

    NoteParam noteParam = NoteParam::Velocity;
    bool arpShown = false;
    int   noteLane  = 0;         // Drum: lane the NOTE view's per-note params edit
    int   modTarget = 4;         // 0..3 LFO slots, 4..7 CC lanes
    bool  lfoDraw   = false;     // LFO target: drawing page (else settings)
    int   lfoHalf   = 0;         // drawing page: points 0-7 or 8-15
    // CHORDS: refreshed when something it depends on changes.
    int   chordOctave = 5, chordPage = 0, chordCount = 0;
    std::array<juce::uint64, 64> chordSlots {};
    std::array<std::array<juce::uint64, 8>, 8> chordPads {};
    juce::uint64 chordSig = 0;
    void refreshChords (const Project&, const Context&);
    int  heldChordSlot() const;
    void handleChords (const Project&, const Context&, int id, bool isDown, std::vector<Command>& out);
    void renderChords (const Project&, const Context&, Frame& f) const;
    int   arrPage   = 0;         // ARRANGE: cells 0-31 or 32-63
    int   brush     = kBrushFocus;
    std::string announcement;


    Hold* findHold (int id);
    const Hold* menuHold() const;                      // the held note that offers conditions
    static int menuTopRow (int heldRow) { return heldRow < 4 ? 7 : 2; }   // clear of its own row
    void  renderHoldMenu (const Project&, const Context&, Frame&) const;
    void  dropHold (int id);
    void  recentre (const Project&, int act);
    void  clampRowBase (const Project&, int act);
    void  handleStep    (const Project&, const Context&, int id, bool pressed, float vel, std::vector<Command>&);
    void  handleNote    (const Project&, const Context&, int id, bool pressed, std::vector<Command>&);
    void  handleMod     (const Project&, const Context&, int id, bool pressed, std::vector<Command>&);
    void  handleGen     (const Project&, const Context&, int id, bool pressed, std::vector<Command>&);
    void  handleScale   (const Project&, const Context&, int id, bool pressed, std::vector<Command>&);
    void  handleActs    (const Project&, const Context&, int id, bool pressed, std::vector<Command>&);
    void  handleArrange (const Project&, const Context&, int id, bool pressed, std::vector<Command>&);
    void  handlePerform (const Project&, const Context&, int id, bool pressed, std::vector<Command>&);
    void  handleButton  (const Project&, const Context&, ButtonHit, bool pressed, std::vector<Command>&);
    void  pressViewButton (View primary, View again, View shifted);
    void  scroll (const Project&, const Context&, int rows);
    int   pageCount (const Act&) const;
    int   rowsPerScroll (const Act&) const;
    int   notePitchFilter (const Act&) const;   // NOTE: lane note in Drum, -1 elsewhere

    void  renderStep    (const Project&, const Context&, Frame&) const;
    void  renderNote    (const Project&, const Context&, Frame&) const;
    void  renderMod     (const Project&, const Context&, Frame&) const;
    void  renderGen     (const Project&, const Context&, Frame&) const;
    void  renderKeys    (const Project&, const Context&, Frame&) const;
    void  renderScale   (const Project&, const Context&, Frame&) const;
    void  renderActs    (const Project&, const Context&, Frame&) const;
    void  renderArrange (const Project&, const Context&, Frame&) const;
    void  renderPerform (const Project&, const Context&, Frame&) const;
};

// A note's origin step covering (step, pitch): the note itself when it starts
// there, else the nearest earlier note of that pitch long enough to reach it.
// Returns -1 when the cell is empty.
int coveringOrigin (const Act&, int step, int pitch);

// The Act a Block cell plays (stamped, or carried forward from an earlier
// cell, wrapping round), -1 = nothing / BLANK.
int blockCellAct (const Block&, int cell);

} // namespace gridtheory::launchpad
