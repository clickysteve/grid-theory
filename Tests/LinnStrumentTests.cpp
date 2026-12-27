// LinnStrumentTests.cpp: the LinnStrument grid surface's pure parts (User
// Firmware Mode bytes, input decoding, the surface model). No devices.
//
// Byte vectors follow the firmware repository's user_firmware_mode.md and
// midi.md (tag 2.3.4): NRPNs as CC 99 / 98 / 6 / 38 (then 101 / 100 = 127),
// LED writes as CC 20 / 21 / 22, the slide example from the "Examples"
// section of user_firmware_mode.md.

#include <juce_core/juce_core.h>
#include "Controllers/LinnStrumentGrid.h"
#include "ScaleUtil.h"
#include "Palette.h"
#include <iostream>

using namespace gridtheory;
using namespace gridtheory::linnstrument;

static int failures = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { std::cout << "FAIL: " << msg << "\n"; ++failures; } \
} while (0)

namespace
{
    Project freshProject()
    {
        Project p;
        for (auto& a : p.acts) { a.mode = Mode::Poly; a.length = 16; a.scale = Scale::Major; a.key = 0; }
        return p;
    }

    void addDrumLanes (Act& a)
    {
        a.drum.lanes.clear();
        for (int n : { 36, 38, 42, 46, 41, 45, 48, 39, 49, 51 })
        {
            DrumLane l; l.midiNote = n;
            a.drum.lanes.push_back (l);
        }
    }

    bool hasType (const std::vector<Command>& v, Command::Type t)
    {
        for (const auto& c : v) if (c.type == t) return true;
        return false;
    }
    const Command* first (const std::vector<Command>& v, Command::Type t)
    {
        for (const auto& c : v) if (c.type == t) return &c;
        return nullptr;
    }

    // Applies the note commands like ControllerHub does.
    void applyCmds (Project& p, const std::vector<Command>& cmds)
    {
        for (const auto& c : cmds)
        {
            auto& a = p.acts[(size_t) c.act];
            auto& st = a.steps[(size_t) juce::jlimit (0, 63, c.step)];
            switch (c.type)
            {
                case Command::Type::AddNote:
                {
                    if (a.mode == Mode::Mono) st.notes.clear();
                    Note n; n.pitch = c.pitch; n.velocity = c.velocity;
                    st.notes.push_back (n);
                    break;
                }
                case Command::Type::RemoveNote:
                    for (size_t i = 0; i < st.notes.size(); ++i)
                        if (st.notes[i].pitch == c.pitch) { st.notes.erase (st.notes.begin() + (long) i); break; }
                    break;
                case Command::Type::SetNoteLength:
                {
                    bool found = false;
                    for (auto& n : st.notes) if (n.pitch == c.pitch) { n.lengthSteps = c.value; found = true; }
                    if (! found) { Note n; n.pitch = c.pitch; n.lengthSteps = c.value; st.notes.push_back (n); }
                    break;
                }
                case Command::Type::SetActLength: a.length = c.value; break;
                case Command::Type::SelectAct:    break;
                default: break;
            }
        }
    }

    struct Rig
    {
        Project proj = freshProject();
        Context ctx;
        GridSurface s;
        std::vector<Command> cmds;

        void ev (InEvent e) { cmds.clear(); s.sync (proj, ctx); s.handle (proj, ctx, e, cmds); applyCmds (proj, cmds); }
        void press (int col, int row, int vel = 100)
        {
            InEvent e; e.type = InEvent::Type::Press; e.col = col; e.row = row; e.velocity = vel; ev (e);
        }
        void release (int col, int row)
        {
            InEvent e; e.type = InEvent::Type::Release; e.col = col; e.row = row; ev (e);
        }
        void slide (int row, int from, int to, int vel = 100)
        {
            InEvent e; e.type = InEvent::Type::Slide; e.row = row; e.fromCol = from; e.col = to; e.velocity = vel; ev (e);
        }
        void tapSwitch (int row) { press (0, row); release (0, row); }
        LedFrame frame() { LedFrame f; s.sync (proj, ctx); s.render (proj, ctx, f); return f; }
    };

    // The page while the Act plays its second 16 steps.
    int litPageAt (Rig& r, int playStep)
    {
        r.ctx.playing = true; r.ctx.playStep = playStep; r.ctx.playingAct = 0;
        (void) r.frame();
        return r.s.window (r.proj, r.ctx).stepBegin / 16;
    }

    std::vector<Msg> bytes (std::initializer_list<int> b)
    {
        std::vector<Msg> out;
        std::vector<int> v (b);
        for (size_t i = 0; i + 2 < v.size(); i += 3)
            out.push_back ({ (uint8_t) v[i], (uint8_t) v[i + 1], (uint8_t) v[i + 2] });
        return out;
    }

    InEvent feed (InputDecoder& d, std::initializer_list<int> b)
    {
        std::vector<int> v (b);
        InEvent last;
        for (size_t i = 0; i + 2 < v.size(); i += 3)
        {
            const uint8_t m[3] = { (uint8_t) v[i], (uint8_t) v[i + 1], (uint8_t) v[i + 2] };
            const auto e = d.decode (m, 3);
            if (e.type != InEvent::Type::None) last = e;
        }
        return last;
    }
}

int main()
{
    // --- Following the playhead is a switch ---
    {
        auto r = std::make_unique<Rig>();
        r->proj.acts[0].length = 32;
        CHECK (r->s.isFollowing() && litPageAt (*r, 20) == 1, "it follows to page 2");
        CHECK (litPageAt (*r, 3) == 0, "and back");
        r->s.setFollowing (false);
        CHECK (litPageAt (*r, 20) == 0, "switched off, it stays");
    }

    // --- Messages (user_firmware_mode.md / midi.md) ---
    {
        std::vector<Msg> m;
        appendEnterUserFirmware (m);
        CHECK (m.size() == 6, "enter UFM is one 6-CC NRPN");
        const auto want = bytes ({ 0xB0, 99, 1, 0xB0, 98, 117, 0xB0, 6, 0, 0xB0, 38, 1, 0xB0, 101, 127, 0xB0, 100, 127 });
        CHECK (m == want, "NRPN 245 = 1: CC 99 1, CC 98 117, CC 6 0, CC 38 1, then deselect");

        m.clear();
        appendLeaveUserFirmware (m);
        CHECK (m.size() == 6 && m[3] == (Msg { 0xB0, 38, 0 }), "NRPN 245 = 0 leaves UFM");

        m.clear();
        appendQuery (m, kNrpnModel);
        // 299 = 2 * 128 + 43, 272 = 2 * 128 + 16
        const auto q = bytes ({ 0xB0, 99, 2, 0xB0, 98, 43, 0xB0, 6, 2, 0xB0, 38, 16 });
        CHECK (std::equal (q.begin(), q.end(), m.begin()), "query NRPN 299 with value 272 (model)");

        m.clear();
        appendRowSetup (m, true);
        CHECK (m.size() == 32, "row setup: 4 CCs per row");
        CHECK (m[0] == (Msg { 0xB0, 9, 1 }) && m[28] == (Msg { 0xB7, 9, 1 }), "CC 9 = 1 on channels 1..8 turns slide on per row");
        CHECK (m[1] == (Msg { 0xB0, 10, 0 }) && m[2] == (Msg { 0xB0, 11, 0 }) && m[3] == (Msg { 0xB0, 12, 0 }),
               "X / Y / Z off on every row");
    }

    // --- LED writer ---
    {
        LedWriter w;
        LedFrame f; f.fill (Off);
        std::vector<Msg> out;
        // A fresh writer sends every cell but (0, 0).
        const int n = w.update (f, Size::Linn128, 1000, out);
        CHECK (n == 17 * 8 - 1, "first update covers every LED of a 128 but Global Settings");
        for (size_t i = 0; i + 2 < out.size(); ++i)
            if (out[i][1] == kCcColumn && out[i][2] == 0 && out[i + 1][1] == kCcRow && out[i + 1][2] == 0)
                CHECK (false, "never writes column 0 row 0");

        out.clear();
        CHECK (w.update (f, Size::Linn128, 1000, out) == 0 && out.empty(), "an unchanged frame sends nothing");

        f[(size_t) cellIndex (5, 3)] = Green;
        w.update (f, Size::Linn128, 1000, out);
        CHECK (out == bytes ({ 0xB0, 20, 5, 0xB0, 21, 3, 0xB0, 22, 3 }), "column 5 row 3 green: CC 20 5, CC 21 3, CC 22 3");

        out.clear();
        f[(size_t) cellIndex (5, 4)] = Red;
        f[(size_t) cellIndex (5, 5)] = Blue;
        w.update (f, Size::Linn128, 1000, out);
        CHECK (out.size() == 5, "same column: one CC 20, then CC 21 + CC 22 per cell");

        out.clear();
        f[(size_t) cellIndex (20, 2)] = White;
        CHECK (w.update (f, Size::Linn128, 1000, out) == 0, "columns past 16 are not sent to a 128");
        CHECK (w.update (f, Size::Linn200, 1000, out) == 9 * 8, "a 200 gets its 9 extra columns");

        LedWriter w2;
        LedFrame g; g.fill (Off);
        out.clear();
        CHECK (w2.update (g, Size::Linn200, 10, out) == 10, "update honours the cell cap");
        CHECK (! w2.isSent (g, Size::Linn200), "capped update leaves the rest for later");
        while (w2.update (g, Size::Linn200, 50, out) > 0) {}
        CHECK (w2.isSent (g, Size::Linn200), "repeated updates finish the frame");
        w2.invalidateColumn (3);
        out.clear();
        CHECK (w2.update (g, Size::Linn200, 1000, out) == 8, "invalidateColumn re-sends that column");
    }

    // --- Input decoding ---
    {
        InputDecoder d;
        auto e = feed (d, { 0x93, 0x05, 0x64 });
        CHECK (e.type == InEvent::Type::Press && e.col == 5 && e.row == 3 && e.velocity == 100,
               "Note On ch4 note 5 vel 100 = press column 5, row 3");
        e = feed (d, { 0x83, 0x05, 0x64 });
        CHECK (e.type == InEvent::Type::Release && e.col == 5 && e.row == 3, "Note Off (strike velocity) = release");
        e = feed (d, { 0x93, 0x05, 0x00 });
        CHECK (e.type == InEvent::Type::Release, "Note On velocity 0 = release");

        // user_firmware_mode.md, Examples: Ch3 CC 119 = 12, Note On 13 vel
        // 120, Note Off 12 vel 13. Then the finger lifts from 13.
        e = feed (d, { 0x92, 12, 120 });
        CHECK (e.type == InEvent::Type::Press && e.col == 12 && e.row == 2, "slide example starts with a press on 12");
        e = feed (d, { 0xB2, 119, 12, 0x92, 13, 120 });
        CHECK (e.type == InEvent::Type::Slide && e.fromCol == 12 && e.col == 13 && e.row == 2 && e.velocity == 120,
               "CC 119 then Note On = slide 12 -> 13 at the first cell's velocity");
        e = feed (d, { 0x82, 12, 13 });
        CHECK (e.type == InEvent::Type::None, "the slide's Note Off (velocity = new column) is not a release");
        e = feed (d, { 0x82, 13, 120 });
        CHECK (e.type == InEvent::Type::Release && e.col == 13, "lifting after the slide releases column 13");
        e = feed (d, { 0x92, 12, 90, 0x82, 12, 90 });
        CHECK (e.type == InEvent::Type::Release && e.col == 12, "a later plain press / release on 12 is normal");

        // ls_settings.ino: every UFM change is announced as NRPN 245 on channel 9.
        e = feed (d, { 0xB8, 99, 1, 0xB8, 98, 117, 0xB8, 6, 0, 0xB8, 38, 0, 0xB8, 101, 127, 0xB8, 100, 127 });
        CHECK (e.type == InEvent::Type::ModeChanged && e.value == 0, "NRPN 245 = 0 on channel 9: the player left UFM");
        e = feed (d, { 0xB8, 99, 1, 0xB8, 98, 117, 0xB8, 6, 0, 0xB8, 38, 1 });
        CHECK (e.type == InEvent::Type::ModeChanged && e.value == 1, "NRPN 245 = 1: back in UFM");
        e = feed (d, { 0xB0, 99, 2, 0xB0, 98, 16, 0xB0, 6, 1, 0xB0, 38, 72 });
        CHECK (e.type == InEvent::Type::ModelReply && e.value == 200, "NRPN 272 reply = 200 (2.4.0 model query)");
        e = feed (d, { 0xB0, 101, 127, 0xB0, 100, 127, 0xB0, 38, 5 });
        CHECK (e.type == InEvent::Type::None, "a lone CC 38 after deselect is ignored");
        e = feed (d, { 0x98, 3, 100 });
        CHECK (e.type == InEvent::Type::None, "channels above 8 are not rows");
        e = feed (d, { 0x90, 0, 100 });
        CHECK (e.type == InEvent::Type::Press && e.col == 0 && e.row == 0, "switch column = note 0");
    }

    // --- Colours ---
    {
        CHECK (nearestColour (palette::kMono) == Cyan, "Mono cyan -> Cyan");
        CHECK (nearestColour (palette::kPoly) == Yellow, "Poly yellow -> Yellow");
        CHECK (nearestColour (palette::kArp) == Orange, "Arp orange -> Orange");
        CHECK (nearestColour (palette::kDrum) == Red, "kick red -> Red");
        CHECK (nearestColour (0xFF9E9E9E) == White, "grey -> White");
        CHECK (nearestColour (0xFF1E3A8A) == Blue, "dark blue -> Blue");
        CHECK (nearestColour (0xFF8E24AA) == Magenta, "purple -> Magenta");
        CHECK (nearestColour (0xFF43A047) == Green, "snare green -> Green");
    }

    // --- STEP: add, remove, slide-to-length ---
    {
        Rig r;
        r.frame();   // first sync centres the rows
        const int pitch0 = r.s.stepRowPitch (r.proj.acts[0], 0, 0);
        CHECK (pitch0 >= 0, "row 0 has a pitch");
        r.press (1, 0, 100);
        const auto* add = first (r.cmds, Command::Type::AddNote);
        CHECK (add != nullptr && add->step == 0 && add->pitch == pitch0, "press column 1 adds a note on step 0");
        CHECK (add != nullptr && std::abs (add->velocity - 100.0f / 127.0f) < 0.001f, "note velocity = strike velocity");
        CHECK (hasType (r.cmds, Command::Type::Audition), "a new note is auditioned");
        r.slide (0, 1, 2);
        r.slide (0, 2, 4);
        const auto* len = first (r.cmds, Command::Type::SetNoteLength);
        CHECK (len != nullptr && len->step == 0 && len->value == 4, "slide to column 4 = length 4");
        r.release (4, 0);
        CHECK (! hasType (r.cmds, Command::Type::RemoveNote) && r.proj.acts[0].steps[0].notes.size() == 1,
               "releasing after a slide keeps the note");
        CHECK (r.proj.acts[0].steps[0].notes[0].lengthSteps == 4, "the note is 4 steps long");

        // Slide back shortens.
        r.press (1, 0);
        r.slide (0, 1, 2);
        CHECK (first (r.cmds, Command::Type::SetNoteLength) != nullptr && first (r.cmds, Command::Type::SetNoteLength)->value == 2,
               "pressing the note and sliding to column 2 = length 2");
        r.release (2, 0);
        CHECK (r.proj.acts[0].steps[0].notes.size() == 1, "kept");

        // Tap the note's tail: removes it.
        r.press (2, 0);
        CHECK (r.cmds.empty(), "pressing a note does nothing until release");
        r.release (2, 0);
        const auto* rem = first (r.cmds, Command::Type::RemoveNote);
        CHECK (rem != nullptr && rem->step == 0 && rem->pitch == pitch0, "tap on the tail removes the note at its origin");

        // Hold a note and press further right on its row.
        r.press (3, 1);
        r.press (8, 1);
        const auto* tie = first (r.cmds, Command::Type::SetNoteLength);
        CHECK (tie != nullptr && tie->step == 2 && tie->value == 6, "hold + press further right = length");
        r.release (3, 1);
        CHECK (! hasType (r.cmds, Command::Type::RemoveNote), "the held note stays");

        // Past the Act's end: nothing.
        r.proj.acts[0].length = 8;
        r.press (12, 2);
        CHECK (r.cmds.empty(), "steps past the Act length are inert");
    }

    // --- Switches: CLEAR, UNDO / REDO, REC ---
    {
        Rig r;
        r.press (0, kSwitch1Row);
        r.press (5, 0);
        CHECK (first (r.cmds, Command::Type::ClearStep) != nullptr && first (r.cmds, Command::Type::ClearStep)->step == 4,
               "CLEAR + cell clears that step");
        r.release (0, kSwitch1Row);

        r.press (0, kSwitch2Row);
        CHECK (hasType (r.cmds, Command::Type::Undo), "Switch 2 = UNDO");
        r.press (6, 3);
        CHECK (hasType (r.cmds, Command::Type::Redo) && ! hasType (r.cmds, Command::Type::AddNote), "UNDO held + cell = REDO");
        r.release (0, kSwitch2Row);

        r.press (0, kSplitRow);
        CHECK (hasType (r.cmds, Command::Type::ToggleRec), "Split = REC");
        r.release (0, kSplitRow);

        r.press (0, kGlobalSettingsRow);
        CHECK (r.cmds.empty(), "row 0 (Global Settings) is the firmware's");
    }

    // --- NAV: pages, follow, scroll, length ---
    {
        Rig r;
        r.proj.acts[0].length = 48;
        r.press (0, kOctaveRow);
        CHECK (r.s.isNavHeld(), "Octave / Transpose held = NAV");
        r.press (3, 7);
        r.release (3, 7);
        CHECK (r.s.getPage() == 2 && ! r.s.isFollowing(), "NAV row 7 column 3 = page 3, follow off");
        const int before = r.s.stepRowPitch (r.proj.acts[0], 0, 0);
        r.press (1, 5);
        r.release (1, 5);
        CHECK (r.s.stepRowPitch (r.proj.acts[0], 0, 0) > before, "NAV row 5 scrolls up a row");
        r.press (1, 3);
        r.release (1, 3);
        CHECK (r.s.stepRowPitch (r.proj.acts[0], 0, 0) == before, "NAV row 3 scrolls back down");
        r.press (16, 7);
        r.release (16, 7);
        CHECK (r.s.isFollowing(), "NAV row 7 column 16 = FOLLOW");
        r.press (4, 0);
        const auto* l = first (r.cmds, Command::Type::SetActLength);
        CHECK (l != nullptr && l->value == 36, "NAV row 0 on page 3 column 4 = length 36");
        r.release (4, 0);
        r.release (0, kOctaveRow);
        CHECK (! r.s.isNavHeld(), "NAV released");
        r.press (1, 0);
        CHECK (first (r.cmds, Command::Type::AddNote) != nullptr && first (r.cmds, Command::Type::AddNote)->step == 32,
               "STEP on page 3 starts at step 32");
    }

    // --- Follow pages with the playhead ---
    {
        Rig r;
        r.proj.acts[0].length = 64;
        r.ctx.playing = true;
        r.ctx.playStep = 37;
        r.frame();
        CHECK (r.s.getPage() == 2, "follow: step 37 is on page 3");
    }

    // --- MENU: tap = stays open, hold = momentary, copy, views ---
    {
        Rig r;
        r.tapSwitch (kVolumeRow);
        CHECK (r.s.isMenuShown() && r.s.isMenuLatched(), "a tap on Volume opens the MENU and it stays");
        r.press (4, 7);
        const auto* sel = first (r.cmds, Command::Type::SelectAct);
        CHECK (sel != nullptr && sel->value == 3, "MENU row 7 column 4 = Act D");
        r.release (4, 7);
        CHECK (r.s.isMenuShown(), "still open after picking");
        r.tapSwitch (kVolumeRow);
        CHECK (! r.s.isMenuShown(), "tap Volume again closes it");

        r.press (0, kVolumeRow);
        r.press (2, 7);
        r.press (5, 7);
        const auto* cp = first (r.cmds, Command::Type::CopyAct);
        CHECK (cp != nullptr && cp->act == 1 && cp->value == 4, "hold Act B, press Act E = copy B to E");
        r.release (5, 7);
        r.release (2, 7);
        r.release (0, kVolumeRow);
        CHECK (! r.s.isMenuShown(), "a hold that was used is momentary");

        r.tapSwitch (kVolumeRow);
        r.press (3, 5);
        CHECK (first (r.cmds, Command::Type::SetMode) != nullptr && first (r.cmds, Command::Type::SetMode)->value == (int) Mode::Drum,
               "MENU row 5 column 3 = Drum");
        r.press (7, 5);
        CHECK (first (r.cmds, Command::Type::SetActLength) != nullptr && first (r.cmds, Command::Type::SetActLength)->value == 16,
               "MENU row 5 column 7 = length 16");
        r.press (1, 3);
        CHECK (first (r.cmds, Command::Type::Gen) != nullptr && first (r.cmds, Command::Type::Gen)->value == (int) launchpad::GenAction::Dice,
               "MENU row 3 column 1 = DICE");
        r.press (13, 4);
        CHECK (first (r.cmds, Command::Type::StartFrom) != nullptr && first (r.cmds, Command::Type::StartFrom)->value == (int) launchpad::StartKind::Beat,
               "MENU row 4 column 13 = START beat");
        r.press (8, 1);
        CHECK (first (r.cmds, Command::Type::SetKey) != nullptr && first (r.cmds, Command::Type::SetKey)->value == 7, "MENU row 1 column 8 = key G");
        r.press (2, 2);
        CHECK (r.s.getView() == GridView::Note && r.s.getNoteParam() == NoteParam::Gate && ! r.s.isMenuShown(),
               "MENU row 2 column 2 = NOTE view on GATE, menu closes");
        r.tapSwitch (kVolumeRow);
        r.press (3, 0);
        CHECK (r.s.getView() == GridView::Keys && ! r.s.isMenuShown(), "MENU row 0 column 3 = KEYS");
    }

    // --- View switches ---
    {
        Rig r;
        r.tapSwitch (kPerSplitRow);
        CHECK (r.s.getView() == GridView::Note, "Per-Split Settings: STEP -> NOTE");
        r.tapSwitch (kPresetRow);
        CHECK (r.s.getView() == GridView::Keys, "Preset = KEYS");
        r.tapSwitch (kPresetRow);
        CHECK (r.s.getView() == GridView::Note, "Preset again goes back to NOTE");
        r.tapSwitch (kPerSplitRow);
        CHECK (r.s.getView() == GridView::Step, "Per-Split Settings: NOTE -> STEP");
    }

    // --- NOTE view ---
    {
        Rig r;
        Note n; n.pitch = 60; n.velocity = 0.5f;
        r.proj.acts[0].steps[2].notes.push_back (n);
        r.tapSwitch (kPerSplitRow);
        r.press (2, 7);
        CHECK (r.s.getNoteParam() == NoteParam::Gate, "NOTE row 7 column 2 = GATE");
        r.release (2, 7);
        r.press (1, 7);
        r.release (1, 7);
        r.press (3, 6);
        const auto* sp = first (r.cmds, Command::Type::SetStepParam);
        CHECK (sp != nullptr && sp->step == 2 && sp->value == (int) NoteParam::Velocity
               && std::abs (sp->f - launchpad::noteLevelValue (NoteParam::Velocity, 7)) < 0.001f,
               "NOTE row 6 = level 7 on step 2");
        r.release (3, 6);
        r.press (4, 6);
        CHECK (r.cmds.empty(), "VEL on a step with no note does nothing");
        r.release (4, 6);
        r.press (7, 7);
        CHECK (r.s.getNoteParam() == NoteParam::Velocity, "SLIDE is Mono only");
        r.press (8, 7);
        CHECK (r.s.getNoteParam() == NoteParam::Mute, "MUTE");
    }

    // --- KEYS ---
    {
        Rig r;
        r.proj.acts[0].key = 2;   // D
        r.tapSwitch (kPresetRow);
        CHECK (r.s.keysLive(), "KEYS is live");
        CHECK (r.s.keysPitch (r.proj, 0, 0, 1) == 38, "bottom-left = C2 + key (D2 = 38)");
        CHECK (r.s.keysPitch (r.proj, 0, 0, 2) == 39, "columns are semitones");
        CHECK (r.s.keysPitch (r.proj, 0, 1, 1) == 43, "rows are a fourth apart");
        CHECK (r.s.keysPitch (r.proj, 0, 0, 17) == -1, "a 128 has 16 playing columns");
        CHECK (r.s.keysPitch (r.proj, 0, 0, 0) == -1, "the switch column plays nothing");
        r.s.setSize (Size::Linn200);
        CHECK (r.s.keysPitch (r.proj, 0, 7, 25) == 38 + 35 + 24, "a 200 plays all 25 columns");
        r.s.setSize (Size::Linn128);
        r.press (0, kOctaveRow);
        CHECK (! r.s.keysLive(), "NAV held mutes the keys");
        r.press (1, 6);
        r.release (1, 6);
        r.release (0, kOctaveRow);
        CHECK (r.s.keysPitch (r.proj, 0, 0, 1) == 50, "NAV row 6 in KEYS = up an octave");
        r.tapSwitch (kVolumeRow);
        CHECK (! r.s.keysLive(), "MENU open mutes the keys");
        r.tapSwitch (kVolumeRow);

        // Lit: root green, scale tones blue, pressed white, chord tones yellow.
        r.press (1, 0);
        auto f = r.frame();
        CHECK (f[(size_t) cellIndex (1, 0)] == White, "a pressed key is white");
        r.release (1, 0);
        f = r.frame();
        CHECK (f[(size_t) cellIndex (1, 0)] == Green, "the root is green");
        CHECK (f[(size_t) cellIndex (3, 0)] == Blue, "a scale tone (E) is blue");
        CHECK (f[(size_t) cellIndex (2, 0)] == Off, "out of scale is dark");
        r.ctx.chordValid = true;
        r.ctx.chordPcs[4] = true;
        f = r.frame();
        CHECK (f[(size_t) cellIndex (3, 0)] == Yellow, "chord-track tones are yellow");

        // Drum: one lane per row.
        addDrumLanes (r.proj.acts[0]);
        r.proj.acts[0].mode = Mode::Drum;
        r.frame();
        CHECK (r.s.keysPitch (r.proj, 0, 0, 5) == 36 && r.s.keysPitch (r.proj, 0, 1, 9) == 38, "Drum KEYS: a row per lane");
    }

    // --- Rendering ---
    {
        Rig r;
        r.frame();
        const int p0 = r.s.stepRowPitch (r.proj.acts[0], 0, 0);
        Note n; n.pitch = p0; n.lengthSteps = 3;
        r.proj.acts[0].steps[4].notes.push_back (n);
        r.ctx.playing = true;
        r.ctx.playStep = 1;
        auto f = r.frame();
        CHECK (f[(size_t) cellIndex (5, 0)] == Yellow, "Poly note start = Poly yellow");
        CHECK (f[(size_t) cellIndex (6, 0)] == Orange && f[(size_t) cellIndex (7, 0)] == Orange, "its tail is orange");
        CHECK (f[(size_t) cellIndex (8, 0)] != Orange, "the tail ends after 3 steps");
        CHECK (f[(size_t) cellIndex (2, 3)] == White, "playhead over empty cells is white");
        CHECK (f[(size_t) cellIndex (0, 0)] == Off, "Global Settings is left alone");
        CHECK (f[(size_t) cellIndex (0, kPerSplitRow)] == Green, "STEP lights Per-Split Settings green");
        for (int c = 17; c < kMaxCols; ++c)
            for (int row = 0; row < kRows; ++row)
                CHECK (f[(size_t) cellIndex (c, row)] == Off, "nothing past column 16 in STEP");
        // Root guide: the row holding C on beat columns.
        int rootRow = -1;
        for (int row = 0; row < kRows; ++row)
            if (r.s.stepRowPitch (r.proj.acts[0], 0, row) % 12 == 0) { rootRow = row; break; }
        if (rootRow > 0)
            CHECK (f[(size_t) cellIndex (9, rootRow)] == Blue, "root rows show a blue beat guide");

        r.ctx.recArmed = true;
        f = r.frame();
        CHECK (f[(size_t) cellIndex (0, kSplitRow)] == Red, "REC armed = red");

        // Drum rows take their lane colours.
        addDrumLanes (r.proj.acts[1]);
        r.proj.acts[1].mode = Mode::Drum;
        Note k; k.pitch = 36;
        r.proj.acts[1].steps[0].notes.push_back (k);
        r.ctx.focusAct = 1;
        r.ctx.playStep = -1;
        f = r.frame();
        CHECK (f[(size_t) cellIndex (1, 0)] == Red, "a kick lights red on the kick row");
        CHECK (r.s.stepRowPitch (r.proj.acts[1], 1, 1) == 38, "STEP Drum row 1 = lane 2");

        // MENU frame.
        r.tapSwitch (kVolumeRow);
        f = r.frame();
        CHECK (f[(size_t) cellIndex (2, 7)] == White, "MENU: the focused Act is white");
        CHECK (f[(size_t) cellIndex (1, 7)] == Yellow, "MENU: Act A (Poly, has notes) is yellow");
        CHECK (f[(size_t) cellIndex (3, 7)] == Off, "MENU: an empty Act is dark");
        CHECK (f[(size_t) cellIndex (3, 5)] == White, "MENU: the current mode (Drum) is white");
        CHECK (f[(size_t) cellIndex (0, kVolumeRow)] == White, "MENU open: Volume switch white");
    }

    // --- Editor outline ---
    {
        Rig r;
        r.proj.acts[0].length = 40;
        r.press (0, kOctaveRow);
        r.press (3, 7); r.release (3, 7);
        r.release (0, kOctaveRow);
        const auto w = r.s.window (r.proj, r.ctx);
        CHECK (w.valid && w.stepBegin == 32 && w.stepCount == 8 && w.rowCount == 8, "window = page 3, 8 steps left");
        r.tapSwitch (kPresetRow);
        CHECK (! r.s.window (r.proj, r.ctx).valid, "KEYS has no grid window");
    }

    // --- Theme palette + screen state on the LinnStrument ------------------------
    {
        auto r = std::make_unique<Rig>();
        r->ctx.palette = launchpad::padPaletteFromRoles (0xFF111111, 0xFFF2F2F2, 0xFF00E05A, 0xFFFF3B5C);
        r->s.sync (r->proj, r->ctx);
        const int pitch = r->s.stepRowPitch (r->proj.acts[0], 0, 0);
        Note n; n.pitch = pitch; n.velocity = 1.0f;
        r->proj.acts[0].steps[1].notes.push_back (n);
        r->ctx.playing = true; r->ctx.playStep = 4; r->ctx.playRaw = 4;
        auto f = r->frame();
        CHECK (f[(size_t) cellIndex (2, 0)] == White, "Stage: notes are white");
        CHECK (f[(size_t) cellIndex (5, 0)] == Green, "Stage: the playhead is green");

        r->proj.acts[0].steps[1].muted = true;
        f = r->frame();
        CHECK (f[(size_t) cellIndex (2, 0)] == Cyan, "a muted note shows in its tail colour");

        r->proj.acts[0].steps[1].muted = false;
        r->ctx.playing = false; r->ctx.playStep = -1; r->ctx.playRaw = -1;
        r->ctx.recCursor = 7;
        f = r->frame();
        CHECK (f[(size_t) cellIndex (8, 0)] == Pink, "Stage: the step-record cursor is the selection colour (FF3B5C snaps to Pink)");

        // Polymeter: the kick lane is 3 steps long.
        auto d = std::make_unique<Rig>();
        auto& a = d->proj.acts[0];
        a.mode = Mode::Drum;
        a.drum.lanes.clear();
        for (int m : { 36, 38, 42 }) { DrumLane l; l.midiNote = m; a.drum.lanes.push_back (l); }
        a.drum.lanes[0].length = 3;
        d->s.sync (d->proj, d->ctx);
        d->ctx.playing = true; d->ctx.playStep = 5; d->ctx.playRaw = 5;
        f = d->frame();
        int kickRow = -1;
        for (int row = 0; row < kRows; ++row) if (d->s.stepRowPitch (a, 0, row) == 36) kickRow = row;
        CHECK (kickRow >= 0, "the kick lane has a row");
        if (kickRow >= 0)
        {
            CHECK (f[(size_t) cellIndex (3, kickRow)] == White, "the short lane shows its own playhead (raw 5 -> step 2)");
            CHECK (f[(size_t) cellIndex (6, kickRow)] == Off, "cells past the lane's end stay dark");
        }
    }

    // --- Custom mode colours reach the LinnStrument --------------------------------
    {
        auto r = std::make_unique<Rig>();
        r->ctx.palette = launchpad::padPaletteFromRoles (0xFF111111, 0xFFF2F2F2, 0xFF00E05A, 0xFFFF3B5C);
        r->ctx.palette.modes[(size_t) Mode::Poly] = 0xFFFFDC00;   // a yellow Poly
        r->s.sync (r->proj, r->ctx);
        Note n; n.pitch = r->s.stepRowPitch (r->proj.acts[0], 0, 0); n.velocity = 1.0f;
        r->proj.acts[0].steps[1].notes.push_back (n);
        const auto f = r->frame();
        CHECK (r->proj.acts[0].mode == Mode::Poly && f[(size_t) cellIndex (2, 0)] == Yellow,
               "a Poly note snaps to the Yellow LED");
    }

    // --- The screen's view, an arp's keys, and each drum's own repeats ---
    {
        auto r = std::make_unique<Rig>();
        auto& a = r->proj.acts[0];
        auto cell = [&] (int col, int row)
        {
            InEvent e; e.type = InEvent::Type::Press; e.col = col; e.row = row; e.velocity = 100;
            std::vector<Command> out;
            r->s.handle (r->proj, r->ctx, e, out);
            e.type = InEvent::Type::Release; r->s.handle (r->proj, r->ctx, e, out);
            return out;
        };
        cell (0, kVolumeRow);
        CHECK (r->s.isMenuShown(), "MENU");
        r->ctx.seqView = 1;
        CHECK (r->frame()[(size_t) cellIndex (7, 0)] == White, "MENU shows the view on the screen");
        const auto v = cell (8, 0);
        CHECK (first (v, Command::Type::SetSeqView) != nullptr && first (v, Command::Type::SetSeqView)->value == 2, "and picks another");
        a.mode = Mode::Arp;
        cell (1 + (int) NoteParam::Slide, 2);
        CHECK (r->s.getView() == GridView::Note && r->s.getNoteParam() == NoteParam::Slide, "an Arp Act's KEYS page");
        const int pitch = launchpad::arpKeyPitch (a, 1, 3, kSteps);
        const auto k = cell (4, 1);
        CHECK (first (k, Command::Type::ToggleArpKey) != nullptr && first (k, Command::Type::ToggleArpKey)->pitch == pitch, "a cell is a key");
        const auto dark = r->frame()[(size_t) cellIndex (4, 1)];
        a.arp.setExtraKey (pitch, true);
        CHECK (dark == Off && r->frame()[(size_t) cellIndex (4, 1)] != Off, "lit when it is in the arp");

        addDrumLanes (a);
        a.mode = Mode::Drum;
        cell (1 + (int) NoteParam::Ratchet, kRows - 1);
        Note kick, snare; kick.pitch = 36; snare.pitch = 38;
        a.steps[2].notes = { kick, snare };
        setRepeats (a.steps[2], 38, 8);
        CHECK (r->frame()[(size_t) cellIndex (3, 3)] == Off, "the kick shows its own repeats, not the snare's");
    }

    if (failures == 0) std::cout << "all LinnStrument tests passed\n";
    return failures == 0 ? 0 : 1;
}
