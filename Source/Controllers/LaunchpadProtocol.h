// LaunchpadProtocol.h
//
// Novation Launchpad wire protocol for every grid Launchpad, from the
// official programmer's reference manuals. Pure: bytes in, bytes out, no
// JUCE MIDI types, so it is unit tested with juce_core alone.
//
// Internally every control is addressed by the MK3 "programmer layout"
// number (grid 11..88 = row*10+col with row 1 at the bottom, right column
// 19..89, top row 91..98, logo 99, Pro extras 90 / 10..80 / 101..108 /
// 1..8). Each family translates that to and from its own wire numbers.
//
// MK3 family (Launchpad Pro [MK3], X, Mini [MK3]; 2019-2020 references):
//   - SysEx header F0 00 20 29 02 <product>, product 0E Pro MK3, 0C X, 0D Mini.
//   - Programmer / Live switch: header 0E <mode> F7, mode 1 programmer, 0 live.
//   - LEDs: header 03 then colour specs; type 3 = RGB, three bytes 0..127.
//     Pro takes up to 106 specs per message, X/Mini 81.
//   - Grid pads are notes 11..88, every button is a CC with its own number.
//   - Driven on the "MIDI" port (LPProMK3 MIDI, LPX MIDI, LPMiniMK3 MIDI),
//     NOT the "DAW" port a DAW's own script uses.
// Launchpad Pro, original 2015 model (Programmer's Reference Guide 1.01):
//   - Header F0 00 20 29 02 10. Select Programmer layout: 2C 03 (00 = Note).
//   - Programmer layout numbers match the MK3 Pro's, minus CC 90 and the
//     101..108 row (one bottom row, CC 1..8); side LED 99.
//   - RGB LEDs: 0B <LED> <R> <G> <B>, each 0..63, up to 78 groups/message.
//   - Three USB port pairs; the SECOND pair (shown by Live as "Launchpad
//     Pro (Standalone Port)") is the one the Programmer layout uses.
// Launchpad MK2 (Programmer's Reference Manual 1.03):
//   - Header F0 00 20 29 02 18. Session layout: 22 00. Clear all: 0E 00.
//   - Session layout: grid notes 11..88, right-column round buttons notes
//     19..89, top row CC 104..111 (left to right). Pads send velocity 127.
//   - RGB LEDs: 0B <LED> <R> <G> <B>, each 0..63, up to 80 groups/message;
//     LED index = Session layout numbers, top row 104..111.
// Launchpad / Launchpad S / Launchpad Mini MK1-MK2 (Launchpad and Launchpad
// S Programmer's Reference Manuals): no SysEx for LEDs.
//   - Reset B0 00 00, X-Y layout B0 00 01.
//   - X-Y layout: note = 16*row + col, row 0 at the TOP, col 8 = the round
//     right-hand button; top row CC 104..111. Pads send velocity 127 / 0.
//   - LED colour = note-on velocity (CC value for the top row):
//     16*green + red + 12, red and green 0..3 (bits 2-3 = "copy" flags).

#pragma once

#include <array>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>
#include <juce_core/juce_core.h>

namespace gridtheory::launchpad
{

enum class Model { None, ProMk3, X, MiniMk3, ProMk1, Mk2, Legacy };

inline bool isMk3Family (Model m) { return m == Model::ProMk3 || m == Model::X || m == Model::MiniMk3; }

inline uint8_t productByte (Model m)
{
    switch (m)
    {
        case Model::ProMk3:  return 0x0E;
        case Model::X:       return 0x0C;
        case Model::MiniMk3: return 0x0D;
        case Model::ProMk1:  return 0x10;
        case Model::Mk2:     return 0x18;
        case Model::Legacy:
        case Model::None:    break;
    }
    return 0x00;
}

inline const char* modelName (Model m)
{
    switch (m)
    {
        case Model::ProMk3:  return "Launchpad Pro MK3";
        case Model::X:       return "Launchpad X";
        case Model::MiniMk3: return "Launchpad Mini MK3";
        case Model::ProMk1:  return "Launchpad Pro (2015)";
        case Model::Mk2:     return "Launchpad MK2";
        case Model::Legacy:  return "Launchpad / S / Mini";
        case Model::None:    break;
    }
    return "none";
}

inline int maxSpecsPerMessage (Model m)
{
    switch (m)
    {
        case Model::ProMk3:  return 106;
        case Model::X:
        case Model::MiniMk3: return 81;
        case Model::ProMk1:  return 78;
        case Model::Mk2:     return 80;
        case Model::Legacy:
        case Model::None:    break;
    }
    return 0;
}

// Pads without dynamics. Notes placed from these use the entry velocity the
// user picks (Shift + pad in STEP / KEYS, or Settings > Controllers):
//   - MK2 and Launchpad / S / Mini: their manuals state the pads always send
//     velocity 127.
//   - Mini [MK3]: not velocity sensitive. Novation's Launchpad comparison
//     table (novationmusic.com/launchpad, "Expressive Grid Control") lists
//     the Mini as having none, against "Velocity & Pressure Sensitive" for
//     the X and Pro MK3; its programmer's reference has no velocity-curve or
//     aftertouch command (the X's has both), and its user guide documents
//     no Velocity or Aftertouch settings page (the X's does). None of these
//     says what velocity value a Mini press carries, so it is ignored.
// Everything else passes its velocity through.
inline bool padsSendVelocity (Model m)
{
    return m != Model::Mk2 && m != Model::Legacy && m != Model::MiniMk3;
}
constexpr int kDefaultEntryVelocity = 100;
// The 8 entry velocities the Shift picker offers, left to right.
constexpr std::array<int, 8> kEntryVelocities { 16, 32, 48, 64, 80, 100, 112, 127 };
inline int entryVelocityLevel (int velocity)   // nearest picker column, 0..7
{
    int best = 0;
    for (int i = 1; i < (int) kEntryVelocities.size(); ++i)
        if (std::abs (kEntryVelocities[(size_t) i] - velocity) < std::abs (kEntryVelocities[(size_t) best] - velocity))
            best = i;
    return best;
}

// Port-name detection (case-insensitive substrings; Windows wraps names as
// "MIDIIN2 (LPProMK3 MIDI)", Linux prefixes the client name).
//   MK3: "LPProMK3 MIDI", "LPX MIDI", "LPMiniMK3 MIDI"; the DAW and DIN ports
//        are rejected (the DAW port belongs to the host's own script).
//   Pro (2015): any "Launchpad Pro" port; the hub then prefers the
//        Standalone one (see preferredPortIndex).
//   MK2: "Launchpad MK2" (Live's preferences show it under that name).
//   Anything else called "Launchpad" (Launchpad, Launchpad S, Launchpad
//   Mini MK1/MK2) speaks the original protocol, so they need no telling apart.
inline Model modelForPortName (const juce::String& name)
{
    const auto n = name.toLowerCase();
    const bool mk3 = n.contains ("lppromk3") || n.contains ("lpminimk3") || n.contains ("lpx")
                  || n.contains ("pro mk3") || n.contains ("mini mk3") || n.contains ("launchpad x");
    if (mk3)
    {
        if (n.contains ("daw") || n.contains ("din") || ! n.contains ("midi")) return Model::None;
        if (n.contains ("lppromk3") || n.contains ("pro mk3"))   return Model::ProMk3;
        if (n.contains ("lpminimk3") || n.contains ("mini mk3")) return Model::MiniMk3;
        return Model::X;
    }
    if (! n.contains ("launchpad")) return Model::None;
    if (n.contains ("launchpad pro") || n.contains ("launchpad_pro")) return Model::ProMk1;
    if (n.contains ("mk2") && ! n.contains ("mini"))                  return Model::Mk2;
    return Model::Legacy;
}

// Which of several ports with the same model to drive. The 2015 Pro exposes
// three pairs (Live, Standalone, MIDI jack) and its Programmer layout lives
// on the second: take the one named Standalone, else the second listed.
// Every other model: the first.
inline int preferredPortIndex (Model m, const juce::StringArray& namesOfThatModel)
{
    if (namesOfThatModel.isEmpty()) return -1;
    if (m != Model::ProMk1) return 0;
    for (int i = 0; i < namesOfThatModel.size(); ++i)
        if (namesOfThatModel[i].containsIgnoreCase ("standalone")) return i;
    return namesOfThatModel.size() >= 2 ? 1 : 0;
}

// ---- Surface geometry ------------------------------------------------------
// LED / control ids use the programmer-layout numbering throughout, because
// the device uses one number for a control whether it sends a note or a CC.

inline int padId (int row, int col)  { return (row + 1) * 10 + (col + 1); }   // row 0 = bottom
inline bool isGridPad (int id)       { const int r = id / 10, c = id % 10; return r >= 1 && r <= 8 && c >= 1 && c <= 8; }
inline int padRow (int id)           { return id / 10 - 1; }
inline int padCol (int id)           { return id % 10 - 1; }
inline int rightColumnId (int row)   { return (row + 1) * 10 + 9; }             // row 0 = bottom (CC 19)
inline int topRowId (int col)        { return 91 + col; }
constexpr int kLogoId = 99;
constexpr int kNumIds = 110;   // ids 0..109 cover every LED on every model

// ---- Button map ------------------------------------------------------------
// Every function lives on the top row or the right column, which every model
// has, so the same muscle memory works on each. Models with extra labelled
// buttons get those mapped to the matching function as well.
//
// Labels come from pairing each user guide's hardware photo with the
// programmer's reference layout figure (ids below are internal numbers; the
// MK2 / Launchpad / S / Mini top row is CC 104..111 on the wire):
//   X:            Up Down Left Right Session Note Custom CaptureMIDI
//                 (X programmer's ref p10, X user guide v2 p8)
//   Mini MK3:     Up Down Left Right Session Drums Keys User
//                 (Mini [MK3] programmer's ref p10, user guide p9)
//   MK2:          Up Down Left Right Session User1 User2 Mixer
//                 (MK2 programmer's ref fig 6, MK2 Ableton guide photo)
//   Launchpad/S:  up down left right session user1 user2 mixer
//                 (Launchpad ref: "leftmost (cursor up/learn) is 104";
//                 S getting started guide photo). Mini MK1/MK2 print 1-8.
//   Pro MK3 top:  Shift(90) Left(91) Right(92) Session(93) Note(94)
//                 Chord(95) Custom(96) Sequencer(97) Projects(98)
//   Pro MK3 left: Up(80) Down(70) Clear(60) Duplicate(50) Quantise(40)
//                 Fixed Length(30) Play(20) Record(10)
//   Pro MK3 bottom: Track Select 1-8 = CC 101..108 (the row touching the
//                 grid); below it Record Arm(1) Mute(2) Solo(3) Volume(4)
//                 Pan(5) Sends(6) Device(7) Stop Clip(8)
//                 (LPP3 programmer's ref p19, Launchpad Pro [MK3] guide p11)
//   Pro 2015 top: Up(91) Down(92) Left(93) Right(94) Session(95) Note(96)
//                 Device(97) User(98)
//   Pro 2015 left: Shift(80) Click(70) Undo(60) Delete(50) Quantise(40)
//                 Duplicate(30) Double(20) Record(10)
//   Pro 2015 bottom: Record Arm(1) Track Select(2) Mute(3) Solo(4)
//                 Volume(5) Pan(6) Sends(7) Stop Clip(8)
//                 (Launchpad Pro ref 1.01 fig 14 + "cursor left is CC 93",
//                 Launchpad Pro user guide p2 diagram)
enum class Button
{
    None, Up, Down, Left, Right,
    ViewActs, ViewStep, ViewKeys, Shift,
    Rec, Undo, Clear, Duplicate, Length, Follow, Fill, Mute,
    ActSelect,  // Pro MK3 Track Select row (CC 101..108): arg = column
    // Direct view buttons on the models that have spare labelled buttons
    // (every model reaches these views from the view buttons too).
    ViewGen, ViewMod, ViewArrange
};

struct ButtonHit { Button button = Button::None; int arg = 0; };

// The right column, top to bottom (ids 89 .. 19), on every model.
inline Button rightColumnButton (int rowFromTop)
{
    static const Button col[8] = { Button::Rec, Button::Undo, Button::Clear, Button::Duplicate,
                                   Button::Length, Button::Follow, Button::Fill, Button::Mute };
    return (rowFromTop >= 0 && rowFromTop < 8) ? col[rowFromTop] : Button::None;
}

struct ButtonEntry { int id; Button button; };

// Per-model labelled buttons outside the right column. The first entry for a
// function is where its LED lives when the function is not on the right
// column; later entries are labelled duplicates that light with it.
inline const std::vector<ButtonEntry>& buttonTable (Model m)
{
    // X, Mini MK3, MK2 and Launchpad / S / Mini share one top-row order.
    static const std::vector<ButtonEntry> plainTop {
        { 91, Button::Up }, { 92, Button::Down }, { 93, Button::Left }, { 94, Button::Right },
        { 95, Button::ViewActs },   // Session / session
        { 96, Button::ViewStep },   // Note (X) / Drums (Mini) / User 1 (MK2, S)
        { 97, Button::ViewKeys },   // Custom (X) / Keys (Mini) / User 2 (MK2, S)
        { 98, Button::Shift } };    // Capture MIDI (X) / User (Mini) / Mixer (MK2, S)
    static const std::vector<ButtonEntry> proMk3 {
        { 90, Button::Shift }, { 91, Button::Left }, { 92, Button::Right },
        { 93, Button::ViewActs },   // Session
        { 94, Button::ViewKeys },   // Note
        { 97, Button::ViewStep },   // Sequencer
        { 95, Button::ViewGen },    // Chord
        { 96, Button::ViewMod },    // Custom
        { 98, Button::ViewArrange },// Projects
        { 80, Button::Up }, { 70, Button::Down },
        { 60, Button::Clear }, { 50, Button::Duplicate }, { 30, Button::Length },   // Fixed Length
        { 10, Button::Rec },        // Record
        { 1,  Button::Rec },        // Record Arm
        { 2,  Button::Mute } };     // Mute
    static const std::vector<ButtonEntry> proMk1 {
        { 91, Button::Up }, { 92, Button::Down }, { 93, Button::Left }, { 94, Button::Right },
        { 95, Button::ViewActs },   // Session
        { 96, Button::ViewKeys },   // Note
        { 97, Button::ViewStep },   // Device
        { 98, Button::ViewGen },    // User
        { 80, Button::Shift }, { 60, Button::Undo },
        { 50, Button::Clear },      // Delete
        { 30, Button::Duplicate },
        { 10, Button::Rec },        // Record
        { 1,  Button::Rec },        // Record Arm
        { 3,  Button::Mute } };     // Mute
    static const std::vector<ButtonEntry> none;
    switch (m)
    {
        case Model::ProMk3:  return proMk3;
        case Model::ProMk1:  return proMk1;
        case Model::X:
        case Model::MiniMk3:
        case Model::Mk2:
        case Model::Legacy:  return plainTop;
        case Model::None:    break;
    }
    return none;
}

inline ButtonHit buttonForId (Model m, int id)
{
    // Right column: same on every model.
    if (id % 10 == 9 && id / 10 >= 1 && id / 10 <= 8)
        return { rightColumnButton (8 - id / 10), 0 };
    for (const auto& e : buttonTable (m))
        if (e.id == id) return { e.button, 0 };
    if (m == Model::ProMk3 && id >= 101 && id <= 108)
        return { Button::ActSelect, id - 101 };   // Track Select
    return {};
}

inline bool isRightColumnFunction (Button b)
{
    for (int r = 0; r < 8; ++r)
        if (rightColumnButton (r) == b) return true;
    return false;
}

// Where each function's LED is, for lighting button state. -1 = not on this model.
inline int idForButton (Model m, Button b)
{
    for (int r = 0; r < 8; ++r)
        if (rightColumnButton (r) == b) return rightColumnId (7 - r);   // Rec..Mute live on the right column
    for (const auto& e : buttonTable (m))
        if (e.button == b) return e.id;
    return -1;
}

// A labelled duplicate that should light with its function (first one only).
inline int secondaryIdForButton (Model m, Button b)
{
    const int primary = idForButton (m, b);
    for (const auto& e : buttonTable (m))
        if (e.button == b && e.id != primary) return e.id;
    return -1;
}

// ---- Messages --------------------------------------------------------------

inline std::vector<uint8_t> header (Model m)
{
    return { 0xF0, 0x00, 0x20, 0x29, 0x02, productByte (m) };
}

inline std::vector<uint8_t> programmerModeSysex (Model m, bool programmer)
{
    auto v = header (m);
    v.push_back (0x0E);
    v.push_back (programmer ? 0x01 : 0x00);
    v.push_back (0xF7);
    return v;
}

struct Rgb
{
    uint8_t r = 0, g = 0, b = 0;   // 0..127 each
    bool operator== (const Rgb& o) const { return r == o.r && g == o.g && b == o.b; }
    bool operator!= (const Rgb& o) const { return ! (*this == o); }
};

// 8-bit ARGB to the device's 7-bit channels, scaled by brightness 0..1.
inline Rgb rgbFromARGB (juce::uint32 argb, float brightness = 1.0f)
{
    const float k = juce::jlimit (0.0f, 1.0f, brightness) * (127.0f / 255.0f);
    auto ch = [k] (juce::uint32 v) { return (uint8_t) juce::jlimit (0, 127, (int) std::lround ((float) (v & 0xFF) * k)); };
    return { ch (argb >> 16), ch (argb >> 8), ch (argb) };
}

inline Rgb mix (Rgb a, Rgb b, float t)
{
    auto l = [t] (uint8_t x, uint8_t y) { return (uint8_t) juce::jlimit (0, 127, (int) std::lround (x + (y - x) * t)); };
    return { l (a.r, b.r), l (a.g, b.g), l (a.b, b.b) };
}

using Frame = std::array<Rgb, kNumIds>;

// One or more LED SysEx messages lighting every id whose colour differs
// between `previous` and `next` (all of them when `force`). Split to the
// model's per-message limit. Ids that do not exist on the device are skipped
// by the caller putting black there, which the diff then never sends.
inline std::vector<std::vector<uint8_t>> ledUpdateSysex (Model m, const Frame& previous,
                                                        const Frame& next, bool force)
{
    std::vector<std::vector<uint8_t>> out;
    std::vector<uint8_t> cur;
    int specs = 0;
    const int maxSpecs = maxSpecsPerMessage (m);
    auto flush = [&]
    {
        if (specs == 0) return;
        cur.push_back (0xF7);
        out.push_back (std::move (cur));
        cur.clear();
        specs = 0;
    };
    for (int id = 0; id < kNumIds; ++id)
    {
        if (! force && previous[(size_t) id] == next[(size_t) id]) continue;
        if (specs == 0) { cur = header (m); cur.push_back (0x03); }
        const auto& c = next[(size_t) id];
        cur.insert (cur.end(), { (uint8_t) 0x03, (uint8_t) id, (uint8_t) (c.r & 0x7F),
                                 (uint8_t) (c.g & 0x7F), (uint8_t) (c.b & 0x7F) });
        if (++specs == maxSpecs) flush();
    }
    flush();
    return out;
}

// Which ids physically exist on a model (so a full refresh does not address
// LEDs a smaller device lacks, and the renderer blacks out the rest).
inline bool idExists (Model m, int id)
{
    if (m == Model::None) return false;
    if (isGridPad (id)) return true;
    if (id % 10 == 9 && id / 10 >= 1 && id / 10 <= 8) return true;   // right column
    if (id >= 91 && id <= 98) return true;                            // top row
    const bool leftColumn = id % 10 == 0 && id / 10 >= 1 && id / 10 <= 8;
    switch (m)
    {
        case Model::X:
        case Model::MiniMk3: return id == 99;                                        // logo
        case Model::ProMk3:  return id == 99 || id == 90 || leftColumn
                                    || (id >= 101 && id <= 108) || (id >= 1 && id <= 8);
        case Model::ProMk1:  return id == 99 || leftColumn || (id >= 1 && id <= 8);  // 99 = side LED
        case Model::Mk2:
        case Model::Legacy:
        case Model::None:    break;
    }
    return false;
}

// ---- Wire numbering for the older families ---------------------------------

// Launchpad / S / Mini X-Y layout: row 0 at the TOP, column 8 = round button.
inline int legacyNoteForId (int id)
{
    const int row = id / 10 - 1, col = id % 10 - 1;   // row 0 = bottom here
    if (row < 0 || row > 7) return -1;
    if (col >= 0 && col <= 7) return (7 - row) * 16 + col;
    if (col == 8)             return (7 - row) * 16 + 8;
    return -1;
}

// Internal id for an incoming message, or -1 if it is not a surface control.
inline int idFromWire (Model m, bool isController, int number)
{
    if (number < 0 || number > 127) return -1;
    switch (m)
    {
        case Model::Mk2:
            if (isController) return (number >= 104 && number <= 111) ? 91 + (number - 104) : -1;
            return (number / 10 >= 1 && number / 10 <= 8 && number % 10 >= 1 && number % 10 <= 9) ? number : -1;
        case Model::Legacy:
        {
            if (isController) return (number >= 104 && number <= 111) ? 91 + (number - 104) : -1;
            const int row = number / 16, col = number % 16;   // row 0 = top
            if (row > 7 || col > 8) return -1;
            return (8 - row) * 10 + (col + 1);
        }
        case Model::ProMk3:
        case Model::X:
        case Model::MiniMk3:
        case Model::ProMk1:
            return number < kNumIds ? number : -1;
        case Model::None:
            break;
    }
    return -1;
}

// Launchpad / S colour byte: 16*green + red + 12 (copy flags set, so the
// write is shown at once in the default single-buffer mode). Blue has no
// LED, so it is folded half into each of red and green; the quantiser keeps
// dim tails visible at level 1 while near-black backgrounds stay dark.
inline uint8_t legacyColourByte (Rgb c)
{
    auto level = [] (int v)
    {
        if (v < 12) return 0;
        if (v < 50) return 1;
        if (v < 95) return 2;
        return 3;
    };
    const int r = level (juce::jmin (127, c.r + c.b / 2));
    const int g = level (juce::jmin (127, c.g + c.b / 2));
    return (uint8_t) (16 * g + r + 12);
}

// Messages that take the device over (and give it back). Each entry is one
// raw MIDI message: SysEx including F0 .. F7, or a 3-byte short message.
using RawMessages = std::vector<std::vector<uint8_t>>;

inline RawMessages openMessages (Model m)
{
    switch (m)
    {
        case Model::ProMk3:
        case Model::X:
        case Model::MiniMk3: return { programmerModeSysex (m, true) };
        case Model::ProMk1:  { auto v = header (m); v.insert (v.end(), { 0x2C, 0x03, 0xF7 }); return { v }; }   // Programmer layout
        case Model::Mk2:     { auto v = header (m); v.insert (v.end(), { 0x22, 0x00, 0xF7 }); return { v }; }   // Session layout
        case Model::Legacy:  return { { 0xB0, 0x00, 0x00 }, { 0xB0, 0x00, 0x01 } };                            // reset, X-Y layout
        case Model::None:    break;
    }
    return {};
}

inline RawMessages closeMessages (Model m)
{
    switch (m)
    {
        case Model::ProMk3:
        case Model::X:
        case Model::MiniMk3: return { programmerModeSysex (m, false) };   // Live mode redraws its own LEDs
        case Model::ProMk1:
        {
            auto clear = header (m);  clear.insert (clear.end(), { 0x0E, 0x00, 0xF7 });   // all LEDs off
            auto note  = header (m);  note.insert (note.end(),   { 0x2C, 0x00, 0xF7 });   // Note layout
            return { clear, note };
        }
        case Model::Mk2:     { auto v = header (m); v.insert (v.end(), { 0x0E, 0x00, 0xF7 }); return { v }; }   // all LEDs off
        case Model::Legacy:  return { { 0xB0, 0x00, 0x00 } };                                                  // reset
        case Model::None:    break;
    }
    return {};
}

// ---- Text scrolling and brightness (X and Mini [MK3] only) ----------------
// Both programmer's references document, with the same bytes after their own
// product byte (Mini [MK3] reference "Text scrolling" p.20 and "Brightness
// level" p.22; X reference p.23 and p.25):
//   Text:       header 07 [<loop> [<speed> [<colourspec> [<text>]]]] F7
//               loop 0/1; speed in pads per second, 40h and above = negative
//               (subtract 80h: scrolls left to right); colourspec 00 <palette>
//               or 01 <R> <G> <B> (0..127); text = ASCII. An empty 07 stops
//               a scroll. It covers the pads and the right-hand buttons, not
//               the top row, and the lighting under it comes back after.
//   Brightness: header 08 <0..127>. Readback: header 08 F7, which the device
//               answers as header 08 <brightness> F7 (the references' general
//               readback rule: the reply carries the data as it would be sent).
// The Pro MK3 reference has neither command, and the older models' are
// different messages, so nothing is sent to them.
inline bool supportsTextScroll (Model m) { return m == Model::X || m == Model::MiniMk3; }
inline bool supportsBrightness (Model m) { return m == Model::X || m == Model::MiniMk3; }

inline std::vector<uint8_t> paletteColourSpec (int index) { return { 0x00, (uint8_t) juce::jlimit (0, 127, index) }; }
inline std::vector<uint8_t> rgbColourSpec (Rgb c)        { return { 0x01, (uint8_t) (c.r & 0x7F), (uint8_t) (c.g & 0x7F), (uint8_t) (c.b & 0x7F) }; }

inline std::vector<uint8_t> textScrollSysex (Model m, const std::string& text, bool loop, int padsPerSecond,
                                             const std::vector<uint8_t>& colourSpec)
{
    if (! supportsTextScroll (m)) return {};
    auto v = header (m);
    v.push_back (0x07);
    v.push_back (loop ? 0x01 : 0x00);
    const int speed = juce::jlimit (-64, 63, padsPerSecond);
    v.push_back ((uint8_t) (speed < 0 ? speed + 0x80 : speed));
    v.insert (v.end(), colourSpec.begin(), colourSpec.end());
    for (char ch : text)
        if (ch >= 0x20 && ch <= 0x7E) v.push_back ((uint8_t) ch);   // ASCII only (SysEx data must stay below 80h)
    v.push_back (0xF7);
    return v;
}

inline std::vector<uint8_t> stopTextScrollSysex (Model m)
{
    if (! supportsTextScroll (m)) return {};
    auto v = header (m);
    v.insert (v.end(), { 0x07, 0xF7 });
    return v;
}

inline std::vector<uint8_t> brightnessSysex (Model m, int level)
{
    if (! supportsBrightness (m)) return {};
    auto v = header (m);
    v.insert (v.end(), { 0x08, (uint8_t) juce::jlimit (0, 127, level), 0xF7 });
    return v;
}

inline std::vector<uint8_t> brightnessReadbackSysex (Model m)
{
    if (! supportsBrightness (m)) return {};
    auto v = header (m);
    v.insert (v.end(), { 0x08, 0xF7 });
    return v;
}

// A brightness readback reply (raw bytes, F0 .. F7 included): 0..127, or -1
// when the message is something else.
inline int parseBrightnessReply (Model m, const uint8_t* raw, int size)
{
    if (! supportsBrightness (m) || raw == nullptr || size != 9) return -1;
    const uint8_t h[6] { 0xF0, 0x00, 0x20, 0x29, 0x02, productByte (m) };   // no allocation: MIDI thread
    for (int i = 0; i < 6; ++i)
        if (raw[i] != h[i]) return -1;
    if (raw[6] != 0x08 || raw[8] != 0xF7 || raw[7] > 0x7F) return -1;
    return raw[7];
}

// The Setup menu's LED page offers 8 brightness levels (both references);
// the Settings tab offers the same 8, spread over 0..127.
inline int brightnessForLevel (int level1to8) { return (int) std::lround ((juce::jlimit (1, 8, level1to8) - 1) * 127.0 / 7.0); }

// Pro (2015) and MK2 RGB SysEx: 0B then <LED> <R> <G> <B> groups, 0..63.
inline RawMessages ledUpdateRgb63 (Model m, const Frame& previous, const Frame& next, bool force)
{
    RawMessages out;
    std::vector<uint8_t> cur;
    int groups = 0;
    const int maxGroups = maxSpecsPerMessage (m);
    auto flush = [&]
    {
        if (groups == 0) return;
        cur.push_back (0xF7);
        out.push_back (std::move (cur));
        cur.clear();
        groups = 0;
    };
    auto to63 = [] (uint8_t v) { return (uint8_t) juce::jlimit (0, 63, ((int) (v & 0x7F) * 63 + 63) / 127); };
    for (int id = 0; id < kNumIds; ++id)
    {
        if (! idExists (m, id)) continue;
        if (! force && previous[(size_t) id] == next[(size_t) id]) continue;
        const int led = (m == Model::Mk2 && id >= 91 && id <= 98) ? 104 + (id - 91) : id;
        if (groups == 0) { cur = header (m); cur.push_back (0x0B); }
        const auto& c = next[(size_t) id];
        cur.insert (cur.end(), { (uint8_t) led, to63 (c.r), to63 (c.g), to63 (c.b) });
        if (++groups == maxGroups) flush();
    }
    flush();
    return out;
}

// Launchpad / S / Mini: one note-on (grid, right column) or CC (top row)
// per changed LED, on channel 1.
inline RawMessages ledUpdateLegacy (const Frame& previous, const Frame& next, bool force)
{
    RawMessages out;
    for (int id = 0; id < kNumIds; ++id)
    {
        if (! idExists (Model::Legacy, id)) continue;
        const auto byte = legacyColourByte (next[(size_t) id]);
        if (! force && legacyColourByte (previous[(size_t) id]) == byte) continue;
        if (id >= 91 && id <= 98) out.push_back ({ 0xB0, (uint8_t) (104 + (id - 91)), byte });
        else if (const int note = legacyNoteForId (id); note >= 0) out.push_back ({ 0x90, (uint8_t) note, byte });
    }
    return out;
}

// Everything needed to turn `previous` into `next` on the device.
inline RawMessages ledUpdateMessages (Model m, const Frame& previous, const Frame& next, bool force)
{
    switch (m)
    {
        case Model::ProMk3:
        case Model::X:
        case Model::MiniMk3: return ledUpdateSysex (m, previous, next, force);
        case Model::ProMk1:
        case Model::Mk2:     return ledUpdateRgb63 (m, previous, next, force);
        case Model::Legacy:  return ledUpdateLegacy (previous, next, force);
        case Model::None:    break;
    }
    return {};
}

} // namespace gridtheory::launchpad
