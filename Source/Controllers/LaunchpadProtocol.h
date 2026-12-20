// LaunchpadProtocol.h
//
// Novation Launchpad MK3-family wire protocol, from the official programmer's
// reference manuals (Launchpad Pro [MK3], Launchpad X, Launchpad Mini [MK3]).
// Pure: bytes in, bytes out, no JUCE MIDI types, so it is unit tested with
// juce_core alone.
//
// What the three devices share (all quoted from the manuals):
//   - SysEx header F0 00 20 29 02 <product>, product 0E Pro MK3, 0C X, 0D Mini.
//   - Programmer / Live switch: header 0E <mode> F7, mode 1 programmer, 0 live.
//   - LED lighting: header 03 then repeated colour specs; type 3 is RGB with
//     three bytes 0..127. Pro takes up to 106 specs per message, X/Mini 81.
//   - Programmer layout: grid pads are NOTES 11..88 (row*10 + col, both
//     1-based, row 1 at the bottom); the top row is CC 91..98, the right
//     column CC 89, 79 .. 19 (top to bottom), the logo LED 99.
//   - Pads send Note On, with velocity 0 for release. Buttons send CC 127/0.
//   - The surface is driven on the "MIDI" port (LPProMK3 MIDI, LPX MIDI,
//     LPMiniMK3 MIDI), NOT the "DAW" port a DAW's own script uses.
// Pro MK3 only: CC 90 (top-left corner), the left column CC 80 .. 10 and two
// bottom rows CC 101..108 and CC 1..8.

#pragma once

#include <array>
#include <cstdint>
#include <vector>
#include <juce_core/juce_core.h>

namespace gridtheory::launchpad
{

enum class Model { None, ProMk3, X, MiniMk3 };

inline uint8_t productByte (Model m)
{
    switch (m)
    {
        case Model::ProMk3:  return 0x0E;
        case Model::X:       return 0x0C;
        case Model::MiniMk3: return 0x0D;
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
        case Model::None:    break;
    }
    return "none";
}

inline int maxSpecsPerMessage (Model m) { return m == Model::ProMk3 ? 106 : 81; }

// Port-name detection. macOS names the ports "LPProMK3 MIDI", "LPX MIDI",
// "LPMiniMK3 MIDI"; Windows wraps them ("MIDIIN2 (LPProMK3 MIDI)"), so this
// is a case-insensitive substring test. The DAW and DIN ports are rejected:
// the DAW port belongs to the host's own Launchpad support, and lighting the
// surface in programmer mode only works on the MIDI port.
inline Model modelForPortName (const juce::String& name)
{
    const auto n = name.toLowerCase();
    if (n.contains ("daw") || n.contains ("din")) return Model::None;
    if (! n.contains ("midi")) return Model::None;
    if (n.contains ("lppromk3"))  return Model::ProMk3;
    if (n.contains ("lpminimk3")) return Model::MiniMk3;
    if (n.contains ("lpx"))       return Model::X;
    return Model::None;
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
// Every function lives on the top row or the right column, which all three
// models have, so the same muscle memory works on each. The Pro gets its
// labelled buttons mapped to the matching function as well (Shift, arrows,
// Clear, Duplicate, Fixed Length, Record, and the track-select row for Acts).
//
// X / Mini top row is Up Down Left Right then Session, Note|Drums,
// Custom|Keys, Capture MIDI|User. Pro top row is Shift(90), Left(91),
// Right(92), Session(93), Note(94), Chord(95), Custom(96), Sequencer(97),
// Projects(98); its left column is Up(80), Down(70), Clear(60),
// Duplicate(50), Quantise(40), Fixed Length(30), Play(20), Record(10).
// The Pro labels are from the hardware, not the manual (which only gives
// numbers): if a button does the wrong thing on a Pro, this table is the
// one place to fix it.
enum class Button
{
    None, Up, Down, Left, Right,
    ViewActs, ViewStep, ViewKeys, Shift,
    Rec, Undo, Clear, Duplicate, Length, Follow, Fill, Mute,
    ActSelect   // Pro bottom row 1..8: arg = column
};

struct ButtonHit { Button button = Button::None; int arg = 0; };

// The right column, top to bottom (CC 89 .. 19), on every model.
inline Button rightColumnButton (int rowFromTop)
{
    static const Button col[8] = { Button::Rec, Button::Undo, Button::Clear, Button::Duplicate,
                                   Button::Length, Button::Follow, Button::Fill, Button::Mute };
    return (rowFromTop >= 0 && rowFromTop < 8) ? col[rowFromTop] : Button::None;
}

inline ButtonHit buttonForId (Model m, int id)
{
    // Right column: same on every model.
    if (id % 10 == 9 && id / 10 >= 1 && id / 10 <= 8)
        return { rightColumnButton (8 - id / 10), 0 };

    if (m == Model::ProMk3)
    {
        switch (id)
        {
            case 90: return { Button::Shift, 0 };
            case 91: return { Button::Left, 0 };
            case 92: return { Button::Right, 0 };
            case 93: return { Button::ViewActs, 0 };   // Session
            case 94: return { Button::ViewKeys, 0 };   // Note
            case 97: return { Button::ViewStep, 0 };   // Sequencer
            case 80: return { Button::Up, 0 };
            case 70: return { Button::Down, 0 };
            case 60: return { Button::Clear, 0 };
            case 50: return { Button::Duplicate, 0 };
            case 30: return { Button::Length, 0 };     // Fixed Length
            case 10: return { Button::Rec, 0 };        // Record
            case 101: return { Button::Rec, 0 };       // Record Arm
            case 102: return { Button::Mute, 0 };      // Mute
            default: break;
        }
        if (id >= 1 && id <= 8) return { Button::ActSelect, id - 1 };
        return {};
    }

    switch (id)
    {
        case 91: return { Button::Up, 0 };
        case 92: return { Button::Down, 0 };
        case 93: return { Button::Left, 0 };
        case 94: return { Button::Right, 0 };
        case 95: return { Button::ViewActs, 0 };   // Session
        case 96: return { Button::ViewStep, 0 };   // Note (X) / Drums (Mini)
        case 97: return { Button::ViewKeys, 0 };   // Custom (X) / Keys (Mini)
        case 98: return { Button::Shift, 0 };      // Capture MIDI (X) / User (Mini)
        default: break;
    }
    return {};
}

// Where each function's LED is, for lighting button state. -1 = not on this model.
inline int idForButton (Model m, Button b)
{
    for (int r = 0; r < 8; ++r)
        if (rightColumnButton (r) == b) return rightColumnId (7 - r);   // Rec..Mute live on the right column
    struct Pair { Button b; int id; };
    static const Pair pro[] = { { Button::Shift, 90 }, { Button::Left, 91 }, { Button::Right, 92 },
                                { Button::ViewActs, 93 }, { Button::ViewKeys, 94 }, { Button::ViewStep, 97 },
                                { Button::Up, 80 }, { Button::Down, 70 } };
    static const Pair xMini[] = { { Button::Up, 91 }, { Button::Down, 92 }, { Button::Left, 93 },
                                  { Button::Right, 94 }, { Button::ViewActs, 95 }, { Button::ViewStep, 96 },
                                  { Button::ViewKeys, 97 }, { Button::Shift, 98 } };
    if (m == Model::ProMk3) { for (const auto& p : pro)   if (p.b == b) return p.id; }
    else                    { for (const auto& p : xMini) if (p.b == b) return p.id; }
    return -1;
}

// Pro-only labelled duplicates that should light with their function.
inline int secondaryIdForButton (Model m, Button b)
{
    if (m != Model::ProMk3) return -1;
    struct Pair { Button b; int id; };
    static const Pair dup[] = { { Button::Clear, 60 }, { Button::Duplicate, 50 }, { Button::Length, 30 },
                                { Button::Rec, 10 }, { Button::Mute, 102 } };
    for (const auto& p : dup) if (p.b == b) return p.id;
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
// LEDs a smaller device lacks).
inline bool idExists (Model m, int id)
{
    if (isGridPad (id)) return true;
    if (id % 10 == 9 && id / 10 >= 1 && id / 10 <= 8) return true;   // right column
    if (id >= 91 && id <= 99) return true;                            // top row + logo
    if (m == Model::ProMk3)
    {
        if (id == 90) return true;
        if (id % 10 == 0 && id / 10 >= 1 && id / 10 <= 8) return true;   // left column
        if ((id >= 101 && id <= 108) || (id >= 1 && id <= 8)) return true;
    }
    return false;
}

} // namespace gridtheory::launchpad
