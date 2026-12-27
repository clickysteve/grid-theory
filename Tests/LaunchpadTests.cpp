// LaunchpadTests.cpp: the hardware controller layer's pure parts (Launchpad
// protocol + surface model, LinnStrument note lights). No devices involved.

#include <cmath>
#include <juce_core/juce_core.h>
#include "../Source/StepValues.h"
#include "../Source/Perform.h"
#include "../Source/StepExplain.h"
#include "Controllers/LaunchpadProtocol.h"
#include "Controllers/LaunchpadSurface.h"
#include "Controllers/PadText.h"
#include "Controllers/HeldPads.h"
#include "Progression.h"
#include "Controllers/LinnStrumentLights.h"
#include "ScaleUtil.h"
#include "Palette.h"
#include <iostream>
#include <memory>

using namespace gridtheory;
using namespace gridtheory::launchpad;

static int failures = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { std::cout << "FAIL: " << msg << "\n"; ++failures; } \
} while (0)

namespace
{
    // Heap, not by value: a Project is ~538 KB, and a Debug build gives every
    // local in main() its own stack slot, so the Rigs by value overflowed the
    // 8 MB main-thread stack (Release reuses slots, which is why CI passed).
    std::unique_ptr<Project> freshProject()
    {
        auto p = std::make_unique<Project>();
        for (auto& a : p->acts) { a.mode = Mode::Poly; a.length = 16; a.scale = Scale::Major; a.key = 0; }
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

    // Applies the note commands to the Project the way ControllerHub does,
    // so press/release sequences can be checked end to end.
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
                case Command::Type::SetStepTrig:  st.trig = c.trig; break;
                case Command::Type::SetStepParam: applyNoteParam (st, (NoteParam) c.value, c.pitch, c.f, c.flag); break;
                case Command::Type::ClearStep:    st.notes.clear(); break;
                default: break;
            }
        }
    }

    struct Rig
    {
        std::unique_ptr<Project> projStore = freshProject();
        Project& proj = *projStore;
        Context ctx;
        Surface s { Model::X };
        std::vector<Command> cmds;

        void press (int id, float vel = 0.8f)   { cmds.clear(); s.sync (proj, ctx); s.handle (proj, ctx, id, true, vel, cmds); applyCmds (proj, cmds); }
        void release (int id)                   { cmds.clear(); s.sync (proj, ctx); s.handle (proj, ctx, id, false, 0.0f, cmds); applyCmds (proj, cmds); }
        void tap (int id, float vel = 0.8f)     { press (id, vel); auto keep = cmds; release (id); keep.insert (keep.end(), cmds.begin(), cmds.end()); cmds = keep; }
        bool has (Command::Type t) const        { for (auto& c : cmds) if (c.type == t) return true; return false; }
        const Command* first (Command::Type t) const { for (auto& c : cmds) if (c.type == t) return &c; return nullptr; }
    };
}

int main()
{
    // --- Following the playhead is a switch ---
    {
        Rig r;
        r.proj.acts[0].mode = Mode::Poly;
        r.proj.acts[0].length = 32;
        r.ctx.focusAct = 0; r.ctx.playing = true; r.ctx.playingAct = 0;
        auto from = [&] (int step) { r.ctx.playStep = step; r.s.sync (r.proj, r.ctx); return r.s.window (r.proj, r.ctx).stepBegin; };
        CHECK (r.s.isFollowing() && from (20) == 16 && from (26) == 24, "the pads follow the playhead");
        r.s.setFollowing (false);
        CHECK (from (3) == 24 && from (12) == 24, "switched off, they stay on their page");
        r.s.setFollowing (true);
        CHECK (from (3) == 0, "and catch up again");
    }

    // --- HEAR, and the fill under Shift ---
    {
        Rig r;
        const int shift = idForButton (Model::X, Button::Shift);
        r.tap (29);
        CHECK (r.has (Command::Type::ToggleHear) && ! r.has (Command::Type::SetFill), "seventh button: hear placed notes");
        r.press (shift); r.press (29);
        CHECK (r.first (Command::Type::SetFill) != nullptr && r.first (Command::Type::SetFill)->flag
                && ! r.has (Command::Type::ToggleHear), "with Shift: fill");
        r.release (shift); r.release (29);
        CHECK (r.first (Command::Type::SetFill) != nullptr && ! r.first (Command::Type::SetFill)->flag,
               "letting go ends the fill, even after Shift");
        r.tap (29);
        CHECK (r.has (Command::Type::ToggleHear) && ! r.has (Command::Type::SetFill), "and it is the switch again");
    }

    // --- PLAY, and the mute under Shift ---
    {
        Rig r;
        r.tap (19);
        CHECK (r.has (Command::Type::TogglePlay) && ! r.has (Command::Type::ToggleMute), "bottom right: play / stop");
        r.press (idForButton (Model::X, Button::Shift));
        r.tap (19);
        CHECK (r.has (Command::Type::ToggleMute) && ! r.has (Command::Type::TogglePlay), "with Shift: mute");
    }

    // --- Protocol bytes (quoted from the programmer's reference manuals) ---
    {
        const auto pro = programmerModeSysex (Model::ProMk3, true);
        const std::vector<uint8_t> want { 0xF0, 0x00, 0x20, 0x29, 0x02, 0x0E, 0x0E, 0x01, 0xF7 };
        CHECK (pro == want, "Pro MK3 programmer mode sysex");
        CHECK (programmerModeSysex (Model::X, false)[5] == 0x0C && programmerModeSysex (Model::X, false)[7] == 0x00,
               "X live mode sysex");
        CHECK (programmerModeSysex (Model::MiniMk3, true)[5] == 0x0D, "Mini MK3 product byte");

        CHECK (padId (0, 0) == 11 && padId (7, 7) == 88 && padId (7, 0) == 81, "pad numbering 11..88, row 0 at the bottom");
        CHECK (isGridPad (11) && isGridPad (88) && ! isGridPad (19) && ! isGridPad (91) && ! isGridPad (10),
               "grid pad test excludes the button rows");
        CHECK (rightColumnId (7) == 89 && rightColumnId (0) == 19, "right column CC 89 (top) .. 19 (bottom)");

        Frame a {}, b {};
        b[11] = { 127, 0, 0 };
        auto msgs = ledUpdateSysex (Model::X, a, b, false);
        CHECK (msgs.size() == 1, "one LED message for one change");
        const std::vector<uint8_t> led { 0xF0, 0x00, 0x20, 0x29, 0x02, 0x0C, 0x03, 0x03, 11, 127, 0, 0, 0xF7 };
        CHECK (msgs[0] == led, "RGB colour spec: type 3, index, r, g, b");
        CHECK (ledUpdateSysex (Model::X, b, b, false).empty(), "no change, no message");

        // A full refresh splits at the per-message limit (81 on X, 106 on Pro).
        auto full = ledUpdateSysex (Model::X, a, a, true);
        CHECK (full.size() == 2 && (full[0].size() - 8) / 5 == 81, "X full refresh splits at 81 specs");
        CHECK (ledUpdateSysex (Model::ProMk3, a, a, true).size() == 2, "Pro full refresh splits at 106 specs");

        CHECK (modelForPortName ("LPProMK3 MIDI") == Model::ProMk3, "port name: Pro MIDI port");
        CHECK (modelForPortName ("MIDIIN2 (LPProMK3 MIDI)") == Model::ProMk3, "port name: Windows wrapping");
        CHECK (modelForPortName ("LPProMK3 DAW") == Model::None, "port name: DAW port rejected");
        CHECK (modelForPortName ("LPProMK3 DIN") == Model::None, "port name: DIN port rejected");
        CHECK (modelForPortName ("LPX MIDI") == Model::X && modelForPortName ("LPMiniMK3 MIDI") == Model::MiniMk3,
               "port name: X and Mini");

        CHECK (buttonForId (Model::X, 89).button == Button::Rec && buttonForId (Model::X, 19).button == Button::Play,
               "right column: REC on top, PLAY at the bottom");
        CHECK (buttonForId (Model::ProMk3, 20).button == Button::Play, "Pro MK3: the Play button");
        CHECK ((mmcTransport (true)  == std::vector<uint8_t> { 0xF0, 0x7F, 0x7F, 0x06, 0x02, 0xF7 })
                && (mmcTransport (false) == std::vector<uint8_t> { 0xF0, 0x7F, 0x7F, 0x06, 0x01, 0xF7 }), "MMC play / stop bytes");
        CHECK (buttonForId (Model::X, 91).button == Button::Up && buttonForId (Model::ProMk3, 80).button == Button::Up,
               "Up arrow per model");
        CHECK (buttonForId (Model::ProMk3, 103).button == Button::ActSelect && buttonForId (Model::ProMk3, 103).arg == 2,
               "Pro Track Select row (CC 101..108) picks Acts");
        CHECK (buttonForId (Model::ProMk3, 1).button == Button::Rec && buttonForId (Model::ProMk3, 2).button == Button::Mute
                && buttonForId (Model::ProMk3, 3).button == Button::None,
               "Pro Record Arm (CC 1) = REC, Mute (CC 2) = MUTE, Solo unmapped");
        CHECK (buttonForId (Model::ProMk3, 93).button == Button::ViewActs && buttonForId (Model::ProMk3, 94).button == Button::ViewKeys
                && buttonForId (Model::ProMk3, 97).button == Button::ViewStep && buttonForId (Model::ProMk3, 90).button == Button::Shift
                && buttonForId (Model::ProMk3, 60).button == Button::Clear && buttonForId (Model::ProMk3, 30).button == Button::Length,
               "Pro: Session / Note / Sequencer / Shift / Clear / Fixed Length per the manual");
        for (auto m : { Model::X, Model::MiniMk3, Model::ProMk3 })
            for (auto b2 : { Button::Up, Button::Down, Button::Left, Button::Right, Button::ViewActs, Button::ViewStep,
                             Button::ViewKeys, Button::Shift, Button::Rec, Button::Undo, Button::Clear,
                             Button::Duplicate, Button::Length, Button::Follow, Button::Hear, Button::Play })
            {
                const int id = idForButton (m, b2);
                CHECK (id >= 0 && buttonForId (m, id).button == b2, "button map round trip " << modelName (m) << " " << (int) b2);
            }
    }

    // --- STEP view: add, remove, length ------------------------------------
    {
        Rig r;
        r.press (padId (0, 0), 0.5f);
        const auto* add = r.first (Command::Type::AddNote);
        CHECK (add != nullptr && add->step == 0, "tap an empty pad adds a note");
        CHECK (add != nullptr && std::abs (add->velocity - 0.5f) < 1e-6f, "pad velocity becomes note velocity");
        CHECK (r.has (Command::Type::Audition), "adding auditions the note");
        const int pitch = add != nullptr ? add->pitch : -1;
        CHECK (pitch == r.s.stepRowPitch (r.proj.acts[0], 0, 0), "added at the row's pitch");
        r.release (padId (0, 0));
        CHECK (r.cmds.empty(), "releasing a freshly added note does nothing");
        CHECK (r.proj.acts[0].steps[0].notes.size() == 1, "note is in the Act");

        r.tap (padId (0, 0));
        CHECK (r.proj.acts[0].steps[0].notes.empty(), "tap a note removes it (on release)");

        // Hold step 1, tap step 4 on the same row: length 4, and no removal.
        r.press (padId (2, 1));
        r.press (padId (2, 4));
        const auto* len = r.first (Command::Type::SetNoteLength);
        CHECK (len != nullptr && len->step == 1 && len->value == 4, "hold + tap to the right sets the length");
        r.release (padId (2, 4));
        r.release (padId (2, 1));
        CHECK (r.proj.acts[0].steps[1].notes.size() == 1 && r.proj.acts[0].steps[1].notes[0].lengthSteps == 4,
               "the held note survives with its new length");

        // Holding an EXISTING note to re-length it must not delete it.
        r.press (padId (2, 1));
        r.press (padId (2, 2));
        r.release (padId (2, 2));
        r.release (padId (2, 1));
        CHECK (r.proj.acts[0].steps[1].notes.size() == 1 && r.proj.acts[0].steps[1].notes[0].lengthSteps == 2,
               "re-lengthening an existing note keeps it");

        // Tapping inside a long note's tail removes the whole note.
        r.tap (padId (2, 2));
        CHECK (r.proj.acts[0].steps[1].notes.empty(), "tap a note's tail removes the note");

        CHECK (coveringOrigin (r.proj.acts[0], 5, 60) == -1, "covering: empty cell");
    }

    // --- STEP view: Act length, pages, clear, Mono ---------------------------
    {
        Rig r;
        r.press (rightColumnId (3));   // LENGTH is 5th from the top => row 3 from the bottom
        r.press (padId (4, 5));
        const auto* l = r.first (Command::Type::SetActLength);
        CHECK (l != nullptr && l->value == 6, "hold LENGTH + pad sets the Act length to that step");
        r.release (padId (4, 5));
        r.release (rightColumnId (3));

        // Steps past the Act's length do nothing.
        r.proj.acts[0].length = 4;
        r.press (padId (0, 6));
        CHECK (r.cmds.empty(), "pads past the Act length are inert");
        r.release (padId (0, 6));

        // Pages: 32-step Act => 4 pages of 8.
        r.proj.acts[0].length = 32;
        r.tap (94);   // Right on X
        CHECK (r.s.getPage() == 1, "Right pages forward");
        r.press (padId (0, 0));
        const auto* add = r.first (Command::Type::AddNote);
        CHECK (add != nullptr && add->step == 8, "page 2 starts at step 8");
        r.release (padId (0, 0));
        r.tap (92);   // Down
        r.tap (94); r.tap (94); r.tap (94);
        CHECK (r.s.getPage() == 3, "Right stops at the last page");

        // CLEAR held + pad clears that step.
        r.press (rightColumnId (5));   // CLEAR is 3rd from the top
        r.press (padId (3, 0));
        const auto* c = r.first (Command::Type::ClearStep);
        CHECK (c != nullptr && c->step == 24, "hold CLEAR + pad clears that step");
        r.release (padId (3, 0));
        r.release (rightColumnId (5));

        // Shift + CLEAR clears the Act; Shift + UNDO is redo.
        r.press (98);
        r.press (rightColumnId (5));
        CHECK (r.has (Command::Type::ClearAct), "Shift + CLEAR clears the Act");
        r.release (rightColumnId (5));
        r.press (rightColumnId (6));
        CHECK (r.has (Command::Type::Redo), "Shift + UNDO redoes");
        r.release (rightColumnId (6));
        r.release (98);
        r.tap (rightColumnId (6));
        CHECK (r.has (Command::Type::Undo), "UNDO undoes");
    }

    // --- STEP view follows the playhead --------------------------------------
    {
        Rig r;
        r.proj.acts[0].length = 32;
        r.ctx.playing = true;
        r.ctx.playStep = 19;
        r.s.sync (r.proj, r.ctx);
        CHECK (r.s.getPage() == 2, "follow: page shows the playing step");
        r.tap (rightColumnId (2));   // FOLLOW off (6th from the top)
        r.ctx.playStep = 3;
        r.s.sync (r.proj, r.ctx);
        CHECK (r.s.getPage() == 2, "follow off: page stays put");
    }

    // --- Rows: centring and scrolling ---------------------------------------
    {
        Rig r;
        Note n; n.pitch = 72;   // C5
        r.proj.acts[0].steps[0].notes.push_back (n);
        r.s.sync (r.proj, r.ctx);
        bool visible = false;
        for (int row = 0; row < 8; ++row) visible |= r.s.stepRowPitch (r.proj.acts[0], 0, row) == 72;
        CHECK (visible, "STEP view centres on the Act's notes");

        const int before = r.s.stepRowPitch (r.proj.acts[0], 0, 0);
        r.tap (91);   // Up
        CHECK (r.s.stepRowPitch (r.proj.acts[0], 0, 0) > before, "Up scrolls to higher pitches");
        const int mid = r.s.stepRowPitch (r.proj.acts[0], 0, 0);
        r.press (98); r.tap (92); r.release (98);   // Shift + Down = an octave
        CHECK (r.s.stepRowPitch (r.proj.acts[0], 0, 0) == mid - 12,
               "Shift + Down drops an octave");

        // Never scrolls outside MIDI range.
        for (int i = 0; i < 40; ++i) r.tap (91);
        CHECK (r.s.stepRowPitch (r.proj.acts[0], 0, 7) >= 0 && r.s.stepRowPitch (r.proj.acts[0], 0, 7) <= 127,
               "rows stay inside 0..127 at the top");
    }

    // --- Drum + Mono ---------------------------------------------------------
    {
        Rig r;
        r.proj.acts[0].mode = Mode::Drum;
        addDrumLanes (r.proj.acts[0]);
        r.s.sync (r.proj, r.ctx);
        r.press (padId (1, 0));
        const auto* add = r.first (Command::Type::AddNote);
        CHECK (add != nullptr && add->pitch == 38, "Drum STEP row 1 is the second lane (snare)");
        r.release (padId (1, 0));
        r.tap (91);   // Up scrolls lanes (10 lanes => lanes 2..9 visible max)
        CHECK (r.s.stepRowPitch (r.proj.acts[0], 0, 0) == 38, "Up scrolls drum lanes by one");
        for (int i = 0; i < 5; ++i) r.tap (91);
        CHECK (r.s.stepRowPitch (r.proj.acts[0], 0, 7) == 51, "drum scroll stops at the last lane");

        Rig m;
        m.proj.acts[0].mode = Mode::Mono;
        m.tap (padId (0, 0));
        m.tap (padId (3, 0));
        CHECK (m.proj.acts[0].steps[0].notes.size() == 1, "Mono: a second pad in the column replaces the note");
    }

    // --- LENGTH + arrows: pages of eight ---
    {
        Rig r;
        auto& a = r.proj.acts[0];
        a.length = 16;
        const int len = idForButton (Model::X, Button::Length), left = 93, right = 94;
        r.press (len);
        r.tap (right); CHECK (a.length == 24 && r.s.getPage() == 2, "LENGTH + Right adds a page and shows it");
        for (int i = 0; i < 9; ++i) r.tap (right);
        CHECK (a.length == 64 && r.s.getPage() == 7, "up to 64");
        r.tap (left);  CHECK (a.length == 56 && r.s.getPage() == 6, "LENGTH + Left takes one off");
        r.tap (padId (0, 2)); CHECK (a.length == 51, "a pad still sets the exact end");
        r.tap (right); CHECK (a.length == 56, "Right fills the page first");
        r.tap (left); r.tap (left); CHECK (a.length == 40, "Left goes by pages");
        a.length = 12; r.tap (left); CHECK (a.length == 8 && r.s.getPage() == 0, "from 12 to 8");
        r.tap (left);  CHECK (a.length == 8, "no shorter than a page");
        a.length = 5; r.tap (left); CHECK (a.length == 5, "Left never makes it longer");
        a.length = 16; r.ctx.playing = true; r.ctx.playStep = 1; r.tap (right); r.s.sync (r.proj, r.ctx);
        CHECK (r.s.getPage() == 2, "the playhead does not pull the page away while LENGTH is down");
        r.release (len); r.s.sync (r.proj, r.ctx);
        CHECK (r.s.getPage() == 0, "and does again after");
    }

    // --- STEP: hold a note for its conditions ---
    {
        for (int row : { 1, 6 })
        {
            Rig r;
            auto& a = r.proj.acts[0];
            a.mode = Mode::Poly;
            auto& st = a.steps[2];
            const int top = row < 4 ? 7 : 2;
            auto wait = [&] (double ms) { r.ctx.nowMs += ms; r.s.sync (r.proj, r.ctx); };
            r.press (padId (row, 2)); wait (100);
            r.tap (padId (top, 4));
            CHECK (a.steps[4].notes.size() == 1 && st.trig.type == TrigConditionType::None, "a quick second pad is still a note");
            r.release (padId (row, 2));
            CHECK (st.notes.size() == 1, "the new note stays");

            const int pitch = st.notes[0].pitch;
            r.press (padId (row, 2)); wait (400);
            Frame f {}; r.s.render (r.proj, r.ctx, f);
            CHECK (f[(size_t) padId (top, 0)] == (Rgb { 100, 100, 100 }) && f[(size_t) padId (top - 1, 5)] == Rgb {}, "held: ALWAYS is lit, gaps are dark");
            r.tap (padId (top, 4));     CHECK (std::abs (st.notes[0].probability - 0.5f) < 0.001f, "50% chance");
            r.tap (padId (top - 1, 1)); CHECK (st.trig.type == TrigConditionType::Recurrence && st.trig.ratioN == 2 && st.trig.ratioM == 2, "pass 2 of 2");
            r.tap (padId (top - 2, 0)); CHECK (st.trig.type == TrigConditionType::Ratio && st.trig.ratioM == 4, "pass 1 of 4");
            f = {}; r.s.render (r.proj, r.ctx, f);
            CHECK (f[(size_t) padId (top - 2, 0)] == (Rgb { 80, 0, 127 }) && f[(size_t) padId (top, 4)] == (Rgb { 0, 60, 127 }), "the choices are lit");
            r.tap (padId (top - 2, 0)); CHECK (st.trig.type == TrigConditionType::None, "the same again: off");
            r.tap (padId (top - 1, 6)); CHECK (st.trig.type == TrigConditionType::Fill, "FILL");
            r.tap (padId (top - 2, 5)); CHECK (st.trig.ratioN == 128 && st.trig.ratioM == 8, "last of 8");
            r.tap (padId (row, 5));     CHECK (st.notes[0].lengthSteps == 4 && st.notes.size() == 1, "its own row still sets the length");
            r.tap (padId (top, 0));     CHECK (st.trig.type == TrigConditionType::None && st.notes[0].probability == 1.0f, "ALWAYS clears both");
            r.release (padId (row, 2));
            CHECK (st.notes.size() == 1 && st.notes[0].pitch == pitch, "letting go keeps the note");
            f = {}; r.s.render (r.proj, r.ctx, f);
            CHECK (! (f[(size_t) padId (top, 0)] == (Rgb { 100, 100, 100 })), "and the choices go");
            r.tap (padId (row, 2)); CHECK (st.notes.empty(), "a tap still removes it");
        }

        // A note longer than the pads: hold it, turn the page, tap its end.
        for (bool assist : { false, true })
            for (double wait : { 50.0, 500.0 })
            {
                Rig r;
                auto& a = r.proj.acts[0];
                a.mode = Mode::Poly; a.length = 32;
                r.proj.chordAssistOn = assist;
                Note n; n.pitch = r.s.stepRowPitch (a, 0, 1); r.s.sync (r.proj, r.ctx);
                n.pitch = r.s.stepRowPitch (a, 0, 1); a.steps[0].notes.push_back (n);
                if (assist) { n.pitch += 4; a.steps[0].notes.push_back (n); }
                r.press (padId (1, 0)); r.ctx.nowMs += wait; r.s.sync (r.proj, r.ctx);
                r.tap (94);
                r.ctx.nowMs += 500; r.s.sync (r.proj, r.ctx);
                Frame f {}; r.s.render (r.proj, r.ctx, f);
                CHECK (r.s.getPage() == 1 && ! (f[(size_t) padId (7, 0)] == (Rgb { 100, 100, 100 })), "hold + Right: the next page, not the conditions");
                r.tap (padId (1, 7));
                CHECK (a.steps[0].notes[0].lengthSteps == 16 && a.steps[15].notes.empty(), "one note, 16 steps long");
                if (assist) CHECK (a.steps[0].notes[1].lengthSteps == 16, "the whole chord");
                r.tap (94); r.tap (94); r.tap (padId (1, 7));
                CHECK (a.steps[0].notes[0].lengthSteps == 32, "or 32");
                r.release (padId (1, 0));
                CHECK (! a.steps[0].notes.empty(), "letting go keeps it");
            }

        // Chord assist: the hold is the whole chord's.
        Rig r;
        r.proj.acts[0].mode = Mode::Poly;
        r.proj.chordAssistOn = true;
        auto& st = r.proj.acts[0].steps[0];
        const int p = r.s.stepRowPitch (r.proj.acts[0], 0, 1);
        r.s.sync (r.proj, r.ctx);
        for (int add : { 0, 4, 7 }) { Note n; n.pitch = r.s.stepRowPitch (r.proj.acts[0], 0, 1) + add; st.notes.push_back (n); }
        juce::ignoreUnused (p);
        r.press (padId (1, 0)); r.ctx.nowMs += 400; r.s.sync (r.proj, r.ctx);
        r.tap (padId (7, 6));
        CHECK (st.notes.size() == 3 && st.notes[0].probability == 0.25f && st.notes[2].probability == 0.25f, "chord assist: chance for the whole chord");
        r.release (padId (1, 0)); CHECK (st.notes.size() == 3, "chord kept");
        r.tap (padId (1, 0));     CHECK (st.notes.empty(), "a tap on it clears the step");
    }

    // --- KEYS view -----------------------------------------------------------
    {
        Rig r;
        r.tap (97);   // ViewKeys on X
        CHECK (r.s.getView() == View::Keys, "KEYS view button");
        const int p00 = r.s.keysPitch (r.proj, 0, 0, 0);
        CHECK (p00 == 48, "KEYS: bottom-left is C3 (48) in C major");
        CHECK (r.s.keysPitch (r.proj, 0, 0, 1) == 50, "KEYS: one pad right is the next scale note");
        CHECK (r.s.keysPitch (r.proj, 0, 1, 0) == 53, "KEYS: one row up is a fourth (3 scale steps)");
        r.tap (91);   // Up = octave
        CHECK (r.s.keysPitch (r.proj, 0, 0, 0) == 60, "KEYS: Up is an octave");
        r.proj.acts[0].mode = Mode::Drum;
        addDrumLanes (r.proj.acts[0]);
        CHECK (r.s.keysPitch (r.proj, 0, 0, 0) == 36 && r.s.keysPitch (r.proj, 0, 0, 1) == 38
            && r.s.keysPitch (r.proj, 0, 1, 0) == 41 && r.s.keysPitch (r.proj, 0, 4, 0) == -1,
               "KEYS: drum lanes on a 4x4 block");
        r.press (padId (0, 0));
        CHECK (r.cmds.empty(), "KEYS pads produce no UI commands (the hub plays them)");
        Frame f {};
        r.s.render (r.proj, r.ctx, f);
        CHECK (f[(size_t) padId (0, 0)] == (Rgb { 0, 127, 0 }), "KEYS: a held pad lights green");
    }

    // --- KEYS: octave colours, twins, layouts -------------------------------
    {
        Rig r;
        r.s.setView (View::Keys);
        auto pitch = [&] (int row, int col) { return r.s.keysPitch (r.proj, 0, row, col); };
        Frame f {};
        auto look = [&] { f.fill ({}); r.s.render (r.proj, r.ctx, f); };
        auto at = [&] (int row, int col) { return f[(size_t) padId (row, col)]; };
        for (int key : { 0, 4, 11 })
        {
            r.proj.acts[0].key = key;
            look();
            bool matches = true;
            for (int i = 0; i < 64; ++i) for (int j = 0; j < 64; ++j)
            {
                const int p = pitch (i / 8, i % 8), q = pitch (j / 8, j % 8);
                if (p >= 0 && q >= 0 && p % 12 == key && q % 12 == key) matches &= (p == q) == (at (i / 8, i % 8) == at (j / 8, j % 8));
            }
            CHECK (matches, "KEYS: two key notes look the same only when they are the same note");
        }
        r.proj.acts[0].key = 0;
        CHECK (pitch (0, 3) == 53 && pitch (1, 0) == 53, "KEYS: F3 is on two pads");
        r.press (padId (0, 3)); look();
        CHECK (at (0, 3) == (Rgb { 0, 127, 0 }) && at (1, 0) == (Rgb { 0, 60, 0 }) && at (1, 1).g != 60, "KEYS: a held pad's twin lights, its neighbour does not");
        r.release (padId (0, 3)); look();
        CHECK (at (1, 0).g != 60, "KEYS: and goes back when it comes up");

        // The layouts, in C major from C3.
        auto use = [&] (KeysLayout l) { r.s.setKeysLayout (l); };
        use (KeysLayout::Octaves);
        bool rows = true;
        for (int row = 0; row < 8; ++row) for (int c = 0; c < 8; ++c)
            if (const int p = pitch (row, c); p >= 0) rows &= p == 24 + 12 * row + (c == 7 ? 12 : std::array<int, 7> { 0, 2, 4, 5, 7, 9, 11 }[(size_t) c]);
        CHECK (rows && pitch (0, 0) == 24, "Octaves: a row is an octave of the scale");
        r.proj.acts[0].scale = Scale::Chromatic;
        CHECK (pitch (0, 0) == 36 && pitch (1, 0) == pitch (0, 7) + 1, "Octaves: a 12 note scale runs on without repeats");
        r.proj.acts[0].scale = Scale::Major;
        use (KeysLayout::Fourths);
        CHECK (pitch (0, 0) == 48 && pitch (0, 1) == 49 && pitch (1, 0) == 53, "Fourths: semitones, a fourth up");
        use (KeysLayout::Wicki);
        CHECK (pitch (0, 1) == 50 && pitch (1, 0) == 53 && pitch (1, 1) == 55, "Wicki: tone, fourth, fifth");
        use (KeysLayout::Thirds);
        CHECK (pitch (0, 1) == 52 && pitch (1, 0) == 51 && pitch (1, 1) == 55, "Thirds: a major triad is three pads that touch");
        use (KeysLayout::Piano);
        CHECK (pitch (0, 0) == 48 && pitch (0, 6) == 59 && pitch (0, 7) == 60 && pitch (1, 0) == -1 && pitch (1, 1) == 49
                && pitch (1, 6) == 58 && pitch (2, 0) == 60, "Piano: white keys, black keys above, an octave every two rows");
        r.tap (93 + 1);   // Right
        CHECK (pitch (0, 0) == 60, "Piano: moves by octaves");
        r.tap (93);
        r.proj.acts[0].key = 9;
        CHECK (pitch (0, 0) % 12 == 0, "Piano: starts on C in any key");
        r.proj.acts[0].key = 0;
        for (int l = 0; l < kNumKeysLayouts; ++l)
        {
            use ((KeysLayout) l); look();
            int lit = 0;
            for (int i = 0; i < 64; ++i) lit += pitch (i / 8, i % 8) >= 0 && juce::jmax (at (i / 8, i % 8).r, at (i / 8, i % 8).g, at (i / 8, i % 8).b) >= 12 ? 1 : 0;
            CHECK (lit >= 24, "every layout shows its scale");
        }

        r.s.setView (View::Scale);
        (void) r.s.takeAnnouncement();
        r.tap (padId (1, 2));
        CHECK (r.s.getKeysLayout() == KeysLayout::Octaves && r.s.takeAnnouncement() == "OCTAVES", "SCALE picks the layout and names it");
        CHECK (r.cmds.empty(), "and leaves the project alone");
        r.proj.acts[0].mode = Mode::Poly;
        r.tap (padId (1, 7));
        CHECK (r.has (Command::Type::ToggleChordTrack), "the last pad of that row is the song's chords");
    }

    // --- Notes of held pads ---
    {
        HeldPads h;
        std::string log;
        auto emit = [&] (int, int n, bool on) { log += (on ? "+" : "-") + std::to_string (n) + " "; };
        auto said = [&] { std::string s; s.swap (log); return s; };
        const auto c3 = packNotes ({ 48 });
        h.start (11, 1, c3, emit); CHECK (said() == "+48 ", "a pad starts its note");
        h.start (24, 1, c3, emit); CHECK (said() == "-48 +48 ", "its twin plays it again");
        h.end (11, emit);          CHECK (said().empty(), "the first coming up does not cut it");
        h.end (24, emit);          CHECK (said() == "-48 ", "the last one ends it");
        h.end (24, emit);          CHECK (said().empty(), "once");
        h.start (11, 1, c3, emit); h.start (24, 2, c3, emit); (void) said();
        h.end (11, emit);          CHECK (said() == "-48 ", "channels are apart");
        h.endAll (emit);           CHECK (said() == "-48 ", "nothing is left hanging");
    }

    // --- ACTS view -----------------------------------------------------------
    {
        Rig r;
        r.tap (95);   // Session = ACTS on X
        CHECK (r.s.getView() == View::Acts, "ACTS view button");
        r.press (padId (7, 2));
        const auto* sel = r.first (Command::Type::SelectAct);
        CHECK (sel != nullptr && sel->value == 2, "ACTS: top row picks Act C");
        r.press (padId (6, 1));
        const auto* cp = r.first (Command::Type::CopyAct);
        CHECK (cp != nullptr && cp->act == 2 && cp->value == 9, "ACTS: hold C + tap J copies C to J");
        CHECK (! r.has (Command::Type::SelectAct), "ACTS: the copy target is not selected");
        r.release (padId (6, 1));
        r.release (padId (7, 2));
        r.tap (padId (4, 3));
        CHECK (r.first (Command::Type::SelectBlock) && r.first (Command::Type::SelectBlock)->value == 11,
               "ACTS: block rows pick Block L");
        r.tap (padId (3, 2));
        CHECK (r.first (Command::Type::SetMode) && r.first (Command::Type::SetMode)->value == (int) Mode::Drum,
               "ACTS: mode pads");
        r.tap (padId (3, 6));
        CHECK (r.first (Command::Type::SetActLength) && r.first (Command::Type::SetActLength)->value == 32,
               "ACTS: length pads");
    }

    // --- Rendering -----------------------------------------------------------
    {
        Rig r;
        Note n; n.pitch = r.s.stepRowPitch (r.proj.acts[0], 0, 0); n.velocity = 1.0f;
        r.s.sync (r.proj, r.ctx);
        n.pitch = r.s.stepRowPitch (r.proj.acts[0], 0, 0);
        r.proj.acts[0].steps[2].notes.push_back (n);
        Frame f {};
        r.s.render (r.proj, r.ctx, f);
        CHECK (f[(size_t) padId (0, 2)] == rgbFromARGB (palette::kPoly, 1.0f), "a full-velocity note lights in the mode colour");
        CHECK (f[(size_t) padId (0, 3)] != f[(size_t) padId (0, 2)], "empty cells differ from notes");
        r.ctx.playing = true; r.ctx.playStep = 5;
        r.s.render (r.proj, r.ctx, f);
        CHECK (f[(size_t) padId (4, 5)] == (Rgb { 20, 20, 20 }), "the playhead column lights");
        CHECK (f[90] == Rgb {} && f[101] == Rgb {} && f[10] == Rgb {}, "Pro-only LEDs stay dark on an X");
        r.proj.acts[0].length = 4;
        r.s.render (r.proj, r.ctx, f);
        CHECK (f[(size_t) padId (2, 6)] == Rgb {}, "steps past the Act length are dark");
    }

    // --- Theme palette (Controller colours: Match theme) --------------------
    {
        auto dist = [] (juce::uint32 a, juce::uint32 b)
        {
            const int dr = (int) ((a >> 16) & 0xFF) - (int) ((b >> 16) & 0xFF);
            const int dg = (int) ((a >> 8) & 0xFF) - (int) ((b >> 8) & 0xFF);
            const int db = (int) (a & 0xFF) - (int) (b & 0xFF);
            return std::sqrt ((double) (dr * dr + dg * dg + db * db));
        };
        const auto stage = padPaletteFromRoles (0xFF111111, 0xFFF2F2F2, 0xFF00E05A, 0xFFFF3B5C);
        CHECK (stage.themed && stage.note == 0xFFF2F2F2 && stage.playhead == 0xFF00E05A && stage.current == 0xFFFF3B5C,
               "Stage: white notes, its green playhead and red focus as they are");
        // Atari: black ink on white paper, every role ink. LEDs cannot be dark.
        const auto atari = padPaletteFromRoles (0xFFFFFFFF, 0xFF000000, 0xFF000000, 0xFF000000);
        CHECK (atari.note == 0xFFFFFFFF, "dark ink on light paper: the paper colour lights the notes");
        CHECK (dist (atari.playhead, atari.note) >= 110 && dist (atari.current, atari.note) >= 110
            && dist (atari.current, atari.playhead) >= 110, "all-ink theme: playhead and focus fall back to distinct colours");
        // Green Screen style: the activity colour is the ink colour.
        const auto green = padPaletteFromRoles (0xFF0A1A0A, 0xFF33FF66, 0xFF33FF66, 0xFF33FF66);
        CHECK (green.note == 0xFF33FF66 && dist (green.playhead, green.note) >= 110 && dist (green.current, green.playhead) >= 110,
               "a playhead the same colour as the notes moves to another colour");
        Context def;
        CHECK (! def.palette.themed && def.palette.modeARGB (Mode::Poly) == palette::kPoly,
               "the default palette is Classic (mode colours)");

        Rig r;
        r.ctx.palette = stage;
        r.s.sync (r.proj, r.ctx);
        Note n; n.pitch = r.s.stepRowPitch (r.proj.acts[0], 0, 0); n.velocity = 1.0f;
        r.proj.acts[0].steps[2].notes.push_back (n);
        Frame f {};
        r.s.render (r.proj, r.ctx, f);
        CHECK (f[(size_t) padId (0, 2)] == rgbFromARGB (stage.note), "themed: a note lights in the theme's note colour");
        r.ctx.playing = true; r.ctx.playStep = 5; r.ctx.playRaw = 5;
        r.s.render (r.proj, r.ctx, f);
        CHECK (f[(size_t) padId (4, 5)] == rgbFromARGB (stage.playhead, 0.75f), "themed: the playhead column is the activity colour");
        r.ctx.playStep = 2; r.ctx.playRaw = 2;
        r.s.render (r.proj, r.ctx, f);
        CHECK (f[(size_t) padId (0, 2)] == rgbFromARGB (stage.note), "themed: a note under the playhead stays at full note colour");

        r.tap (95);   // ACTS
        r.s.render (r.proj, r.ctx, f);
        CHECK (f[(size_t) padId (7, 0)] == rgbFromARGB (stage.current), "themed: the focused Act is the selection colour");
    }

    // --- Custom palette: per-mode and per-drum-sound colours ---------------------
    {
        auto pal = padPaletteFromRoles (0xFF111111, 0xFFF2F2F2, 0xFF00E05A, 0xFFFF3B5C);
        pal.modes[(size_t) Mode::Mono] = 0xFFAA00FF;
        pal.modes[(size_t) Mode::Drum] = 0xFFFF8000;
        pal.lanes[1] = 0xFF3C8CFF;   // Snare
        CHECK (pal.modeARGB (Mode::Mono) == 0xFFAA00FF && pal.modeARGB (Mode::Poly) == pal.note,
               "a mode with a colour uses it; one without uses the note colour");

        Rig r;
        r.ctx.palette = pal;
        r.proj.acts[0].mode = Mode::Mono;
        r.s.sync (r.proj, r.ctx);
        Note n; n.pitch = r.s.stepRowPitch (r.proj.acts[0], 0, 0); n.velocity = 1.0f;
        r.proj.acts[0].steps[1].notes.push_back (n);
        Frame f {};
        r.s.render (r.proj, r.ctx, f);
        CHECK (f[(size_t) padId (0, 1)] == rgbFromARGB (0xFFAA00FF), "a Mono note lights in the Mono colour");

        auto& a = r.proj.acts[1];
        a.mode = Mode::Drum;
        addDrumLanes (a);   // lanes with no stored colour: slot = lane index
        CHECK (pal.laneARGB (a, 1) == 0xFF3C8CFF, "the Snare slot's colour");
        CHECK (pal.laneARGB (a, 0) == 0xFFFF8000, "a drum sound without one takes the Drum colour");
        a.drum.lanes[0].colourARGB = palette::drumFallbackARGB (1);   // carries the Snare factory colour
        CHECK (pal.laneARGB (a, 0) == 0xFF3C8CFF, "the slot rides on the lane's factory colour, not its row");
        a.drum.lanes[2].colourARGB = 0xFF123456;
        CHECK (pal.laneARGB (a, 2) == 0xFF123456, "a colour picked in the lane menu is kept");
        PadPalette noDrum = pal; noDrum.modes[(size_t) Mode::Drum] = 0;
        CHECK (noDrum.laneARGB (a, 3) == noDrum.note, "no slot and no Drum colour: the note colour");
        PadPalette classic;
        CHECK (classic.laneARGB (a, 1) == palette::drumFallbackARGB (1) && classic.modeARGB (Mode::Mono) == palette::kMono,
               "Classic ignores the slots");
    }

    // --- Screen state on the pads ----------------------------------------------
    {
        // Polymeter: a 3-step kick under a 16-step Act, a hat at double rate.
        Rig r;
        auto& a = r.proj.acts[0];
        a.mode = Mode::Drum;
        addDrumLanes (a);
        a.drum.lanes[0].length = 3;
        a.drum.lanes[2].rateNum = 2; a.drum.lanes[2].rateDen = 1;
        r.s.sync (r.proj, r.ctx);
        CHECK (r.s.stepRowPitch (a, 0, 0) == 36, "drum rows start at the first lane");
        r.ctx.playing = true; r.ctx.playStep = 2; r.ctx.playRaw = 5; r.ctx.playPos = 2.5;
        CHECK (lanePlayStep (a, 0, r.ctx) == 2,  "a 3-step lane loops on its own (raw 5 -> step 2)");
        CHECK (lanePlayStep (a, 1, r.ctx) == 2,  "a lane that follows the Act uses its step");
        CHECK (lanePlayStep (a, 2, r.ctx) == 5,  "a double-rate lane counts from the continuous position");
        Frame f {};
        r.s.render (r.proj, r.ctx, f);
        const Rgb playEmpty { 20, 20, 20 };
        CHECK (f[(size_t) padId (0, 2)] == playEmpty && f[(size_t) padId (2, 5)] == playEmpty && f[(size_t) padId (1, 2)] == playEmpty,
               "each lane lights its own playhead cell");
        CHECK (f[(size_t) padId (2, 2)] != playEmpty, "the double-rate lane is not on the Act's step");
        CHECK (f[(size_t) padId (0, 5)] == Rgb {} && f[(size_t) padId (0, 3)] == Rgb {}, "pads past a lane's end are dark");
        CHECK (f[(size_t) padId (1, 5)] != Rgb {}, "a full-length lane is lit past the short lane's end");
    }
    {
        Rig r;
        r.s.sync (r.proj, r.ctx);
        const int pitch = r.s.stepRowPitch (r.proj.acts[0], 0, 0);
        Note n; n.pitch = pitch; n.velocity = 1.0f;
        r.proj.acts[0].steps[1].notes.push_back (n);
        r.proj.acts[0].steps[2].notes.push_back (n);
        r.proj.acts[0].steps[2].muted = true;
        Note c = n; c.probability = 0.5f;
        r.proj.acts[0].steps[3].notes.push_back (c);
        Frame f {};
        r.ctx.pulse = 0.75f;   // the pulse wave at its low point
        r.s.render (r.proj, r.ctx, f);
        const Rgb full = f[(size_t) padId (0, 1)];
        CHECK (full == rgbFromARGB (palette::kPoly), "an unconditioned note is not pulsed");
        CHECK (f[(size_t) padId (0, 2)].g < full.g / 4, "a muted step's note is dimmed");
        CHECK (f[(size_t) padId (0, 3)].g < full.g && f[(size_t) padId (0, 3)].g > full.g / 3,
               "a 50% note breathes down at the low point");
        r.ctx.pulse = 0.25f;   // high point
        r.s.render (r.proj, r.ctx, f);
        CHECK (f[(size_t) padId (0, 3)] == full, "and back to full at the high point");

        r.ctx.recCursor = 6;
        r.s.render (r.proj, r.ctx, f);
        CHECK (f[(size_t) padId (0, 6)] == (Rgb { 66, 0, 0 }) && f[(size_t) padId (7, 6)] == (Rgb { 66, 0, 0 }),
               "the step-record cursor lights its column red");
        CHECK (f[(size_t) padId (0, 1)] == full, "the record cursor leaves other notes alone");

        r.ctx.recCursor = -1;
        r.ctx.focusStep = 1; r.ctx.focusPitch = pitch;
        r.s.render (r.proj, r.ctx, f);
        CHECK (f[(size_t) padId (0, 1)] != full, "the Inspector's note pulses");
        r.ctx.focusPitch = pitch + 1;
        r.s.render (r.proj, r.ctx, f);
        CHECK (f[(size_t) padId (0, 1)] == full, "only the Inspector's own note");
    }

    // --- LinnStrument note lights ---------------------------------------------
    {
        using namespace gridtheory::linnstrument;
        std::vector<Msg> out;
        appendNrpn (out, 1, 203, 1);
        CHECK (out.size() == 6, "NRPN is six CCs");
        CHECK (out[0] == (Msg { 0xB0, 99, 1 }) && out[1] == (Msg { 0xB0, 98, 75 }), "NRPN 203 = MSB 1, LSB 75");
        CHECK (out[2] == (Msg { 0xB0, 6, 0 }) && out[3] == (Msg { 0xB0, 38, 1 }), "NRPN value 1");
        CHECK (out[4] == (Msg { 0xB0, 101, 127 }) && out[5] == (Msg { 0xB0, 100, 127 }), "NRPN deselect");

        const auto cMaj = lightsFor (Scale::Major, 0, nullptr);
        CHECK (cMaj.main[0] && cMaj.main[2] && cMaj.main[4] && ! cMaj.main[1] && ! cMaj.main[6], "C major main lights");
        CHECK (cMaj.accent[0] && ! cMaj.accent[7], "root accent");
        const auto aMin = lightsFor (Scale::NaturalMinor, 9, nullptr);
        CHECK (aMin.main == cMaj.main && aMin.accent[9], "A minor shares C major's notes, accents A");

        out.clear();
        diffLights (cMaj, cMaj, false, 1, out);
        CHECK (out.empty(), "unchanged lights send nothing");
        diffLights (cMaj, aMin, false, 1, out);
        CHECK (out.size() == 12, "C->A accent change: two NRPNs");
        out.clear();
        diffLights (cMaj, cMaj, true, 1, out);
        CHECK (out.size() == 24 * 6, "forced refresh sends all 24");
        std::array<bool, 12> g7 {}; g7[7] = g7[11] = g7[2] = g7[5] = true;
        CHECK (lightsFor (Scale::Major, 0, &g7).accent == g7, "chord tones as accent");
        CHECK (isLinnStrumentPort ("LinnStrument MIDI") && ! isLinnStrumentPort ("LPX MIDI"), "LinnStrument port name");
    }

    // ---- Older models: byte vectors from the manuals' own worked examples ----
    {
        // Port names.
        CHECK (modelForPortName ("Launchpad MK2") == Model::Mk2, "port: Launchpad MK2");
        CHECK (modelForPortName ("2- Launchpad MK2") == Model::Mk2, "port: MK2 with a device-id prefix");
        CHECK (modelForPortName ("Launchpad Pro (Standalone Port)") == Model::ProMk1, "port: 2015 Pro");
        CHECK (modelForPortName ("Launchpad S") == Model::Legacy && modelForPortName ("Launchpad Mini") == Model::Legacy
                && modelForPortName ("Launchpad") == Model::Legacy && modelForPortName ("Launchpad Mini MK2") == Model::Legacy,
               "port: Launchpad / S / Mini MK1-2 share the original protocol");
        CHECK (modelForPortName ("Launchpad Pro MK3 LPProMK3 MIDI") == Model::ProMk3, "port: Linux-style MK3 name");
        CHECK (modelForPortName ("Launchpad X LPX DAW In") == Model::None, "port: Linux-style DAW port still rejected");
        CHECK (modelForPortName ("Launchpad Mini MK3 LPMiniMK3 MIDI") == Model::MiniMk3, "port: Linux-style Mini MK3");
        CHECK (modelForPortName ("Keystep") == Model::None, "port: unrelated device");

        // The 2015 Pro's Programmer layout is on the Standalone pair.
        CHECK (preferredPortIndex (Model::ProMk1, { "Launchpad Pro (Live Port)", "Launchpad Pro (Standalone Port)",
                                                    "Launchpad Pro (MIDI Port)" }) == 1, "Pro 2015: Standalone port by name");
        CHECK (preferredPortIndex (Model::ProMk1, { "Launchpad Pro", "MIDIIN2 (Launchpad Pro)", "MIDIIN3 (Launchpad Pro)" }) == 1,
               "Pro 2015: second port when none is named Standalone");
        CHECK (preferredPortIndex (Model::X, { "LPX MIDI" }) == 0, "other models: first port");

        // Launchpad / S (S reference p13): red = 0Fh, green = 3Ch, amber = 3Fh.
        CHECK (legacyColourByte ({ 127, 0, 0 }) == 0x0F && legacyColourByte ({ 0, 127, 0 }) == 0x3C
                && legacyColourByte ({ 127, 127, 0 }) == 0x3F && legacyColourByte ({}) == 0x0C,
               "legacy colours match the manual (off = 0Ch, copy flags set)");
        CHECK (legacyColourByte ({ 3, 3, 3 }) == 0x0C, "legacy: near-black empty pad stays dark");
        // "second-from-bottom left grid LED red: 90h 60h 0Fh"
        CHECK (legacyNoteForId (padId (1, 0)) == 0x60, "legacy X-Y: second row from bottom, left = 60h");
        CHECK (legacyNoteForId (padId (7, 0)) == 0x00 && legacyNoteForId (rightColumnId (0)) == 0x78
                && legacyNoteForId (rightColumnId (7)) == 0x08, "legacy X-Y: top-left 00h, round buttons col 8");
        CHECK (idFromWire (Model::Legacy, false, 0x00) == padId (7, 0) && idFromWire (Model::Legacy, false, 0x78) == 19
                && idFromWire (Model::Legacy, false, 0x60) == 21, "legacy input decodes X-Y notes");
        CHECK (idFromWire (Model::Legacy, true, 104) == 91 && buttonForId (Model::Legacy, idFromWire (Model::Legacy, true, 106)).button
                == Button::Left, "legacy: CC 104 = cursor up (leftmost), CC 106 = cursor left");
        {
            Frame prev {}, next {};
            next[(size_t) padId (1, 0)] = { 127, 0, 0 };
            next[93] = { 0, 127, 0 };
            auto msgs = ledUpdateMessages (Model::Legacy, prev, next, false);
            CHECK (msgs.size() == 2, "legacy diff sends only the two changed LEDs");
            bool sawPad = false, sawCursor = false;
            for (auto& m : msgs)
            {
                sawPad    |= m == std::vector<uint8_t> { 0x90, 0x60, 0x0F };   // manual example, verbatim
                sawCursor |= m == std::vector<uint8_t> { 0xB0, 0x6A, 0x3C };   // "cursor left LED green"
            }
            CHECK (sawPad && sawCursor, "legacy LED bytes are the manual's examples");
            CHECK (ledUpdateMessages (Model::Legacy, prev, next, true).size() == 80, "legacy full refresh = 64 + 8 + 8");
            auto open = openMessages (Model::Legacy);
            CHECK (open.size() == 2 && open[0] == (std::vector<uint8_t> { 0xB0, 0, 0 }) && open[1] == (std::vector<uint8_t> { 0xB0, 0, 1 }),
                   "legacy open: reset then X-Y layout");
        }

        // MK2 (reference 1.03): Session layout select, RGB SysEx 0Bh, top row LEDs 104..111.
        {
            CHECK (openMessages (Model::Mk2)[0] == (std::vector<uint8_t> { 0xF0, 0, 0x20, 0x29, 2, 0x18, 0x22, 0x00, 0xF7 }),
                   "MK2: select Session layout");
            CHECK (idFromWire (Model::Mk2, false, 81) == 81 && idFromWire (Model::Mk2, false, 89) == 89
                    && idFromWire (Model::Mk2, true, 106) == 93 && idFromWire (Model::Mk2, false, 90) == -1,
                   "MK2: Session layout notes map straight through, top row is CC 104..111");
            CHECK (buttonForId (Model::Mk2, 93).button == Button::Left && buttonForId (Model::Mk2, 98).button == Button::Shift,
                   "MK2: cursor left, Mixer = Shift");
            Frame prev {}, next {};
            next[94] = { 127, 0, 127 };
            auto msgs = ledUpdateMessages (Model::Mk2, prev, next, false);
            CHECK (msgs.size() == 1 && msgs[0] == (std::vector<uint8_t> { 0xF0, 0, 0x20, 0x29, 2, 0x18, 0x0B, 107, 63, 0, 63, 0xF7 }),
                   "MK2: RGB 0..63, top-row LED index 107 for cursor right");
            CHECK (ledUpdateMessages (Model::Mk2, prev, next, true).size() == 1, "MK2: 80 LEDs fit one message (limit 80)");
            CHECK (! padsSendVelocity (Model::Mk2) && ! padsSendVelocity (Model::Legacy) && padsSendVelocity (Model::ProMk1),
                   "fixed-velocity families per their manuals");
            CHECK (! padsSendVelocity (Model::MiniMk3) && padsSendVelocity (Model::X) && padsSendVelocity (Model::ProMk3),
                   "Mini MK3 has no velocity (Novation comparison table); X and Pro MK3 do");
        }

        // Launchpad Pro 2015 (reference 1.01).
        {
            CHECK (openMessages (Model::ProMk1)[0] == (std::vector<uint8_t> { 0xF0, 0, 0x20, 0x29, 2, 0x10, 0x2C, 0x03, 0xF7 }),
                   "Pro 2015: select Programmer layout");
            // "light the cursor left LED pink, in Programmer layout: controller 5Dh (93)"
            CHECK (buttonForId (Model::ProMk1, 93).button == Button::Left && buttonForId (Model::ProMk1, 91).button == Button::Up,
                   "Pro 2015: top row is Up Down Left Right (CC 93 = left)");
            CHECK (buttonForId (Model::ProMk1, 80).button == Button::Shift && buttonForId (Model::ProMk1, 60).button == Button::Undo
                    && buttonForId (Model::ProMk1, 50).button == Button::Clear && buttonForId (Model::ProMk1, 1).button == Button::Rec
                    && buttonForId (Model::ProMk1, 3).button == Button::Mute && buttonForId (Model::ProMk1, 2).button == Button::None,
                   "Pro 2015: Shift / Undo / Delete / Record Arm / Mute; Track Select unmapped");
            CHECK (idExists (Model::ProMk1, 99) && ! idExists (Model::ProMk1, 90) && ! idExists (Model::ProMk1, 101)
                    && idExists (Model::ProMk1, 10) && idExists (Model::ProMk1, 8), "Pro 2015 LED set");
            Frame prev {}, next {};
            auto full = ledUpdateMessages (Model::ProMk1, prev, next, true);
            CHECK (full.size() == 2, "Pro 2015 full refresh: 97 LEDs split at 78 per message");
            CHECK (full[0][6] == 0x0B && (full[0].size() - 8) == 78 * 4, "Pro 2015: first message holds 78 RGB groups");
        }

        // Smaller models have no logo LED; the renderer blacks out missing ids.
        CHECK (! idExists (Model::Mk2, 99) && ! idExists (Model::Legacy, 99) && idExists (Model::X, 99), "logo LED per model");
        {
            auto pStore = freshProject();
            auto& p = *pStore;
            Surface lp (Model::Legacy);
            Context ctx;
            Frame f {};
            lp.sync (p, ctx);
            lp.render (p, ctx, f);
            CHECK (f[99] == Rgb {} && f[90] == Rgb {} && f[1] == Rgb {}, "legacy render leaves non-existent LEDs dark");
        }
    }


    // --- v0.11 views: view buttons ---
    {
        Rig r;   // X: 95 ACTS (Session), 96 STEP, 97 KEYS, 98 SHIFT
        CHECK (r.s.getView() == View::Step, "starts in STEP");
        r.tap (96); CHECK (r.s.getView() == View::Note, "STEP again = NOTE");
        r.tap (96); CHECK (r.s.getView() == View::Step, "and back to STEP");
        r.press (98); r.tap (96); r.release (98);
        CHECK (r.s.getView() == View::Mod, "SHIFT + STEP = MOD");
        r.tap (95); CHECK (r.s.getView() == View::Acts, "ACTS");
        r.tap (95); CHECK (r.s.getView() == View::Arrange, "ACTS again = ARRANGE");
        r.tap (95); CHECK (r.s.getView() == View::Perform, "a third time = PERFORM");
        r.tap (95); CHECK (r.s.getView() == View::Acts, "and round again");
        r.press (98); r.tap (95); r.release (98);
        CHECK (r.s.getView() == View::Gen, "SHIFT + ACTS = GEN");
        r.tap (97); r.tap (97);
        CHECK (r.s.getView() == View::Scale, "KEYS again = SCALE");

        Rig pro; pro.s.setModel (Model::ProMk3);
        pro.tap (95); CHECK (pro.s.getView() == View::Gen, "Pro MK3 Chord button = GEN");
        pro.tap (96); CHECK (pro.s.getView() == View::Mod, "Pro MK3 Custom button = MOD");
        pro.tap (98); CHECK (pro.s.getView() == View::Arrange, "Pro MK3 Projects button = ARRANGE");
    }

    // --- NOTE view: per-step levels, per-note targets, ramps ---
    {
        Rig r;
        auto& a = r.proj.acts[0];
        for (int s = 0; s < 5; ++s) { Note n; n.pitch = 60; a.steps[(size_t) s].notes.push_back (n); }
        r.s.setView (View::Note);
        r.tap (padId (7, 2));
        auto* c = r.first (Command::Type::SetStepParam);
        CHECK (c != nullptr && c->step == 2 && c->value == (int) NoteParam::Velocity && std::abs (c->f - 1.0f) < 1e-4f,
               "NOTE: top row = full velocity on that step");
        r.tap (padId (3, 6));
        CHECK (! r.has (Command::Type::SetStepParam), "NOTE: velocity needs a note on the step");

        r.tap (padId (0, 3));   // NUDGE
        CHECK (r.s.getNoteParam() == NoteParam::Nudge, "bottom row picks the parameter");
        r.tap (padId (4, 6));
        c = r.first (Command::Type::SetStepParam);
        CHECK (c != nullptr && c->step == 6 && std::abs (c->f) < 1e-4f, "NUDGE row 4 = centre, no note needed");

        r.tap (padId (0, 0));   // back to VEL, then hold step 0 low and tap step 4 high
        r.press (padId (1, 0));
        r.press (padId (7, 4));
        int n = 0; float lo = 2.0f, hi = -1.0f;
        for (auto& cc : r.cmds)
            if (cc.type == Command::Type::SetStepParam) { ++n; lo = juce::jmin (lo, cc.f); hi = juce::jmax (hi, cc.f); }
        CHECK (n == 5 && std::abs (lo - 1.0f / 7.0f) < 1e-4f && std::abs (hi - 1.0f) < 1e-4f, "hold + tap ramps velocity across the steps");
        r.release (padId (7, 4)); r.release (padId (1, 0));

        r.tap (padId (0, 6));   // SLIDE is Mono only
        CHECK (r.s.getNoteParam() != NoteParam::Slide, "SLIDE cannot be picked outside Mono");
    }

    // --- GEN view ---
    {
        Rig r;
        auto& a = r.proj.acts[0];
        a.mode = Mode::Drum;
        addDrumLanes (a);
        r.s.setView (View::Gen);
        r.tap (padId (0, 0));
        auto* c = r.first (Command::Type::Gen);
        CHECK (c != nullptr && c->value == (int) GenAction::Dice, "GEN: bottom-left = DICE");
        r.tap (padId (0, 2));
        CHECK (r.first (Command::Type::Gen) && r.first (Command::Type::Gen)->value == (int) GenAction::Thin, "Drum: THIN");
        r.tap (padId (5, 7));
        c = r.first (Command::Type::SetGen);
        CHECK (c != nullptr && c->arg == (int) GenField::Density && std::abs (c->f - 1.0f) < 1e-4f, "Drum: density fader");
        r.tap (padId (7, 1));
        c = r.first (Command::Type::SetGen);
        CHECK (c != nullptr && c->arg == (int) GenField::Style && c->value == 1, "Drum: style pads");

        a.mode = Mode::Arp;
        r.tap (padId (0, 0));
        CHECK (! r.has (Command::Type::Gen), "Arp: no generator");
        r.tap (padId (0, 4));
        CHECK (r.first (Command::Type::Gen) && r.first (Command::Type::Gen)->value == (int) GenAction::Mutate, "Arp: transforms still work");

        a.mode = Mode::Mono;
        r.tap (padId (7, 2));
        c = r.first (Command::Type::SetGen);
        CHECK (c != nullptr && c->arg == (int) GenField::Role && c->value == kRoleAcid, "Mono: the third role is ACID");
        r.tap (padId (1, 0));
        c = r.first (Command::Type::SetGen);
        CHECK (c != nullptr && c->arg == (int) GenField::Keep && c->value == 1, "pitched: keep rhythm");
        r.tap (padId (1, 7));
        c = r.first (Command::Type::SetGen);
        CHECK (c != nullptr && c->arg == (int) GenField::Phrase && c->f == 1.0f, "melody: phrase row");
        a.gen.melRole = kRoleAcid;
        for (auto [row, field] : { std::pair { 5, GenField::AcidSlide }, std::pair { 4, GenField::AcidAccent },
                                   std::pair { 3, GenField::AcidJump } })
        {
            r.tap (padId (row, 7));
            c = r.first (Command::Type::SetGen);
            CHECK (c != nullptr && c->arg == (int) field && std::abs (c->f - 1.0f) < 1e-4f, "acid faders");
        }
        a.mode = Mode::Poly;
        r.tap (padId (7, 2));
        c = r.first (Command::Type::SetGen);
        CHECK (c != nullptr && c->value == kRoleChords, "Poly: the third role is CHORDS");
        a.gen.melRole = kRoleChords;
        r.tap (padId (5, 4));
        c = r.first (Command::Type::SetGen);
        CHECK (c != nullptr && c->arg == (int) GenField::ChordStyle && c->value == 4, "chords: style pads");
        r.tap (padId (3, 3));
        c = r.first (Command::Type::SetGen);
        CHECK (c != nullptr && c->arg == (int) GenField::ChordColour && c->value == 3, "chords: colour pads");

        // The newer engines: a pad for MUSE and SHAPES, three among the drum styles.
        r.tap (padId (7, 3));
        c = r.first (Command::Type::SetGen);
        CHECK (c != nullptr && c->arg == (int) GenField::Role && c->value == kRoleMuse, "pitched: MUSE pad");
        a.gen.melRole = kRoleMuse;
        r.tap (padId (7, 3));
        c = r.first (Command::Type::SetGen);
        CHECK (c != nullptr && c->value == kRoleShapes, "again: SHAPES");
        r.tap (padId (6, 7));
        CHECK (! r.has (Command::Type::SetGen), "MUSE: rows it has no use for do nothing");
        a.gen.melRole = kRoleShapes;
        r.tap (padId (5, 3));
        c = r.first (Command::Type::SetGen);
        CHECK (c != nullptr && c->arg == (int) GenField::ListItem && c->value == 32 + 4, "SHAPES: a row per shape");
        r.tap (padId (7, 0));
        c = r.first (Command::Type::SetGen);
        CHECK (c != nullptr && c->arg == (int) GenField::Role && c->value == kRoleMelody, "and back to MELODY");
        a.mode = Mode::Drum;
        r.tap (padId (6, 7));
        c = r.first (Command::Type::SetGen);
        CHECK (c != nullptr && c->arg == (int) GenField::Engine && c->value == kEngineCounters, "Drum: COUNTERS pad");
        a.gen.drumEngine = kEngineCounters;
        r.tap (padId (4, 2));
        c = r.first (Command::Type::SetGen);
        CHECK (c != nullptr && c->arg == (int) GenField::ListItem && c->value == 32 + 3, "COUNTERS: a row per drum");
        a.gen.drumEngine = kEngineMap;
        r.tap (padId (1, 7));
        c = r.first (Command::Type::SetGen);
        CHECK (c != nullptr && c->arg == (int) GenField::ListItem && c->value / 32 == kMapPerc && c->f == 1.0f, "MAP: a fader per drum");
        a.gen.drumEngine = 0; a.gen.melRole = kRoleMelody; a.mode = Mode::Poly;
        r.s.setView (View::Acts);
        r.tap (padId (1, 6));
        c = r.first (Command::Type::ToggleCanon);
        CHECK (c != nullptr && c->value == 1, "ACTS: canon voice pads");
        a.mode = Mode::Drum;
        r.tap (padId (1, 6));
        CHECK (! r.has (Command::Type::ToggleCanon), "ACTS: no canon voices on a Drum Act");
        r.s.setView (View::Gen);
        a.mode = Mode::Mono;
        a.gen.melRole = kRoleMelody;
        r.tap (padId (3, 7));
        c = r.first (Command::Type::SetGen);
        CHECK (c != nullptr && c->arg == (int) GenField::Length && c->value == 16, "pitched: register length row");
    }

    // --- MOD view: CC lane values, LFO settings, drawing ---
    {
        Rig r;
        r.s.setView (View::Mod);
        CHECK (r.s.getModTarget() == 4, "MOD starts on CC lane 1");
        r.tap (padId (7, 2));
        auto* c = r.first (Command::Type::SetCc);
        CHECK (c != nullptr && c->step == 2 && c->value == 0 && c->arg == 127, "CC: top row = 127");

        r.tap (padId (0, 0));
        CHECK (r.s.getModTarget() == 0 && ! r.s.isLfoDrawing(), "LFO 1 settings");
        r.tap (padId (7, 3));
        c = r.first (Command::Type::SetLfo);
        CHECK (c != nullptr && c->value == 0 && c->arg == (int) LfoField::Shape && c->step == 3, "LFO shape row");
        r.tap (padId (4, 1));
        c = r.first (Command::Type::SetLfo);
        CHECK (c != nullptr && c->arg == (int) LfoField::Target && c->step == 1, "LFO target: velocity");

        r.tap (padId (0, 0));   // again: draw
        CHECK (r.s.isLfoDrawing() && r.has (Command::Type::SetLfo), "tap the LFO again to draw (turns the shape to Drawn)");
        r.tap (padId (7, 5));
        c = r.first (Command::Type::SetLfo);
        CHECK (c != nullptr && c->arg == (int) LfoField::Point && c->step == 5 && std::abs (c->f - 1.0f) < 1e-4f,
               "drawing: top row = +1 at that point");
        r.tap (padId (1, 5));
        CHECK (r.first (Command::Type::SetLfo) && std::abs (r.first (Command::Type::SetLfo)->f + 1.0f) < 1e-4f,
               "drawing: bottom row = -1");
        CHECK (std::abs (lfoLevelValue (4)) < 1e-6f, "row 4 is the centre line");
    }

    // --- CHORDS view ---
    {
        Rig r;
        const int shift = idForButton (Model::X, Button::Shift);
        r.press (shift); r.tap (97); r.release (shift);
        CHECK (r.s.getView() == View::Chords, "Shift + KEYS = CHORDS");
        Frame f; auto look = [&] { r.s.sync (r.proj, r.ctx); r.s.render (r.proj, r.ctx, f); };
        auto notes = [&] (int row, int col) { look(); return unpackNotes (r.s.padNotes (r.proj, 0, row, col)); };
        auto is = [&] (int row, int col, const char* name) { return nameChord (notes (row, col), true) == name; };
        CHECK (is (2, 0, "C") && is (2, 5, "Am") && is (3, 4, "G7") && is (5, 0, "Csus2") && is (6, 4, "Gsus4") && is (7, 5, "Ab") && is (7, 3, "Fm"), "CHORDS: in key, and borrowed on top");
        CHECK (notes (2, 7).front() == notes (2, 0).front() + 12, "CHORDS: the last column is the key chord, higher");
        const auto root = notes (2, 0);
        r.press (padId (0, 1)); CHECK (notes (2, 0).front() == root[1], "CHORDS: hold for the first inversion"); r.release (padId (0, 1));
        r.press (padId (0, 0)); CHECK (notes (2, 0).back() - notes (2, 0).front() > 12, "CHORDS: hold for spread"); r.release (padId (0, 0));
        r.tap (padId (0, 7)); CHECK (notes (2, 0).front() == root.front() + 12, "CHORDS: octave up"); r.tap (padId (0, 6));
        CHECK (notes (2, 0) == root, "CHORDS: and back");
        r.tap (padId (2, 3)); CHECK (! r.first (Command::Type::PutChord), "CHORDS: only playing changes nothing");

        // No chords yet: the first pad of row 1 adds one.
        r.press (padId (1, 0)); r.tap (padId (2, 5));
        CHECK (r.first (Command::Type::PutChord) && r.first (Command::Type::PutChord)->value == 0
               && nameChord (unpackNotes (r.first (Command::Type::PutChord)->notes), true) == "Am", "CHORDS: hold and press writes a chord");
        r.release (padId (1, 0));

        r.proj.acts[3].mode = Mode::Poly;
        writeProgression (r.proj.acts[3], readProgression ("C G Am F", 0, Scale::Major), 4.0);
        r.proj.chordTrackAct = 3;
        CHECK (is (1, 2, "Am") && notes (1, 4).empty(), "CHORDS: row 1 is the song's chords");
        r.press (padId (1, 1));
        const auto before = notes (1, 0), now = notes (2, 3);        // F after C: near it
        int far = 0; for (int n : now) { int d = 99; for (int m : before) d = std::min (d, std::abs (n - m)); far = std::max (far, d); }
        CHECK (is (2, 3, "F") && far <= 2, "CHORDS: with one held, chords come in the nearest inversion");
        r.tap (padId (2, 3));
        CHECK (r.first (Command::Type::PutChord) && r.first (Command::Type::PutChord)->value == 1 && unpackNotes (r.first (Command::Type::PutChord)->notes) == now, "CHORDS: what you hear is what is written");
        r.release (padId (1, 1));

        r.ctx.playing = true; r.ctx.chordValid = true; r.ctx.chordIndex = 1; r.ctx.chordPcs = {}; for (int pc : { 7, 11, 2 }) r.ctx.chordPcs[(size_t) pc] = true;
        look();
        CHECK (f[(size_t) padId (1, 1)].g > f[(size_t) padId (1, 1)].r && f[(size_t) padId (2, 4)].g > 2 * f[(size_t) padId (2, 4)].r && f[(size_t) padId (1, 0)].r == f[(size_t) padId (1, 0)].g, "CHORDS: the one playing is lit");

        Act a = r.proj.acts[3];
        CHECK (putChord (a, 1, now, 4.0) && progressionText (a, 4.0) == "C F Am F" && putChord (a, 4, now, 4.0) == (actLength (r.proj.acts[3]) < 64), "CHORDS: replacing and adding");
        std::array<int, 64> at {}; CHECK (chordStarts (a, at) == (int) chordsIn (a).size(), "chord starts");
        CHECK (chordHome (r.proj, 0) == 3, "chord home: the track");
        r.proj.chordTrackAct = -1; for (auto& s : r.proj.acts[0].steps) s.notes.clear();
        r.proj.acts[0].mode = Mode::Mono; CHECK (chordHome (r.proj, 0) == 1, "chord home: the next empty Act");
        r.proj.acts[0].mode = Mode::Poly; CHECK (chordHome (r.proj, 0) == 0, "chord home: an empty Poly Act itself");
    }

    // --- SCALE view ---
    {
        Rig r;
        r.s.setView (View::Scale);
        r.tap (padId (6, 4));
        CHECK (r.first (Command::Type::SetKey) && r.first (Command::Type::SetKey)->value == 7, "white keys: G");
        r.tap (padId (7, 1));
        CHECK (r.first (Command::Type::SetKey) && r.first (Command::Type::SetKey)->value == 1, "black keys: C#");
        r.tap (padId (3, 0));
        CHECK (r.first (Command::Type::SetScale) && r.first (Command::Type::SetScale)->value == (int) kScalePads[8],
               "second scale row");
        r.tap (padId (1, 0));
        auto* c = r.first (Command::Type::SetAssist);
        CHECK (c != nullptr && c->arg == (int) AssistField::On && c->value == 1, "chord assist on");
    }

    // --- STEP with chord assist: a tap stamps a chord and auditions it ---
    {
        Rig r;
        r.proj.chordAssistOn = true;
        r.tap (padId (0, 0));
        int auditions = 0;
        for (auto& c : r.cmds) auditions += c.type == Command::Type::Audition ? 1 : 0;
        CHECK (r.has (Command::Type::StampChord) && auditions == 3, "chord assist stamps a triad");
        CHECK (chordAssistRowOffsets (1, 0, Scale::Major) == std::vector<int> ({ 0, 2, 4, 6 }), "7th offsets");
        CHECK (chordAssistRowOffsets (0, 1, Scale::Major) == std::vector<int> ({ 2, 4, 7 }), "first inversion lifts the root an octave");
    }

    // --- PERFORM ---
    {
        Rig r;
        r.proj.acts[0].mode = Mode::Drum;
        auto& lanes = r.proj.acts[0].drum.lanes;
        lanes.resize (10);
        r.s.setView (View::Perform);
        r.tap (padId (6, 2));
        auto* c = r.first (Command::Type::SelectAct);
        CHECK (c != nullptr && c->value == 10, "PERFORM: the top rows launch Acts");
        r.tap (padId (4, 1));
        c = r.first (Command::Type::ToggleLaneMute);
        CHECK (c != nullptr && c->value == 9 && ! c->flag, "PERFORM: a mute lands at once");
        r.tap (padId (4, 7));
        CHECK (r.cmds.empty(), "PERFORM: no drum there, nothing happens");
        r.press (padId (0, 0));
        CHECK (r.s.holdsMutes(), "PERFORM: the wait pad is held");
        r.tap (padId (5, 0)); c = r.first (Command::Type::ToggleLaneMute);
        CHECK (c != nullptr && c->value == 0 && c->flag, "PERFORM: and mutes wait for each other");
        r.release (padId (0, 0));
        CHECK (! r.s.holdsMutes(), "PERFORM: until it is let go");

        r.press (padId (3, 3)); r.press (padId (3, 6));
        CHECK (r.s.heldFx() == (juce::uint32) (kFxReverse | kFxOctaveUp) && r.cmds.empty(), "PERFORM: effects last while held, two at once");
        r.release (padId (3, 3));
        CHECK (r.s.heldFx() == (juce::uint32) kFxOctaveUp, "PERFORM: each on its own");
        r.s.setView (View::Step);
        CHECK (r.s.heldFx() == 0, "leaving the view lets go");
        r.s.setView (View::Perform);
        r.s.letGo();
        CHECK (r.s.heldFx() == 0 && ! r.s.isPressed (padId (3, 6)), "and so does losing the pads");

        r.tap (padId (2, 7)); c = r.first (Command::Type::SetSceneFader);
        CHECK (c != nullptr && c->f == 1.0f, "PERFORM: the fader reaches scene B");
        r.proj.launch = Project::Launch::Bar;
        r.tap (padId (1, 4)); c = r.first (Command::Type::SetLaunch);
        CHECK (c != nullptr && c->value == (int) Project::Launch::Bar && c->flag, "PERFORM: carry on keeps the launch time");
        r.proj.launchCarryOn = true;
        r.tap (padId (1, 3)); c = r.first (Command::Type::SetLaunch);
        CHECK (c != nullptr && c->value == (int) Project::Launch::PatternEnd && c->flag, "PERFORM: and the other way round");
        r.tap (padId (1, 7));
        CHECK (r.has (Command::Type::RecordSong), "PERFORM: record into the Song");

        Frame f {};
        r.ctx.queuedAct = 5; r.ctx.holdFx = kFxThin; r.ctx.scene = 1.0f; r.ctx.pulse = 0.0f;
        lanes[1].muted = true;
        r.s.render (r.proj, r.ctx, f);
        const auto sum = [&] (int id) { const auto p = f[(size_t) id]; return p.r + p.g + p.b; };
        CHECK (sum (padId (5, 0)) > 4 * sum (padId (5, 1)), "PERFORM: a muted drum is dark");
        CHECK (sum (padId (3, 7)) > sum (padId (3, 6)), "PERFORM: an effect held on the screen is lit");
        CHECK (sum (padId (7, 5)) == 381, "PERFORM: the Act about to start blinks");
        r.ctx.pulse = 0.2f; r.s.render (r.proj, r.ctx, f);
        CHECK (sum (padId (7, 5)) == 0, "PERFORM: on and off");
        CHECK (sum (padId (2, 7)) == 381, "PERFORM: the fader shows where it is");
    }

    // --- ARRANGE: paint Acts into Block cells ---
    {
        Rig r;
        r.ctx.focusAct = 2;
        r.s.setView (View::Arrange);
        r.tap (padId (7, 0));
        auto* c = r.first (Command::Type::SetBlockCell);
        CHECK (c != nullptr && c->step == 0 && c->arg == 2, "the focused Act is the default brush");
        // New Blocks hold one Act, so cell 9 is past the end: painting it
        // grows the sequence to 10 cells.
        CHECK (r.proj.blocks[0].length == 1, "new Blocks start with one cell");
        r.tap (padId (0, 3));   // brush = Act L (row 0 = Acts I..P)
        r.tap (padId (6, 1));
        c = r.first (Command::Type::SetBlockCell);
        CHECK (c != nullptr && c->step == 9 && c->arg == 11, "brush pads pick the Act");
        auto* g = r.first (Command::Type::SetBlockLength);
        CHECK (g != nullptr && g->arg == 10, "painting past the end grows the Block to that cell");
        r.proj.blocks[0].length = 10;
        r.proj.blocks[0].cells[9].actIndex = 11;
        r.tap (padId (6, 1));
        c = r.first (Command::Type::SetBlockCell);
        CHECK (c != nullptr && c->arg == kBlockCellEmpty && c->flag, "tapping the same Act again takes it out, as on the screen");
        CHECK (r.first (Command::Type::SetBlockLength) == nullptr, "a tap inside the Block does not resize it");
        r.tap (padId (3, 0));   // BLANK brush
        r.tap (padId (7, 2));
        c = r.first (Command::Type::SetBlockCell);
        CHECK (c != nullptr && c->arg == kBlockCellBlank, "BLANK brush");
    }

    // --- ACTS: START pads on an empty Act ---
    {
        Rig r;
        r.s.setView (View::Acts);
        r.tap (padId (2, 6));
        auto* c = r.first (Command::Type::StartFrom);
        CHECK (c != nullptr && c->value == (int) StartKind::Chords, "START: Beat / Bass / Chords / Melody");
    }

    // --- Brightness: the manuals' own bytes ---
    {
        // Brightness p.22: header 08 <brightness> F7; readback header 08 F7.
        CHECK (brightnessSysex (Model::MiniMk3, 127) == (std::vector<uint8_t> { 0xF0, 0, 0x20, 0x29, 2, 0x0D, 0x08, 127, 0xF7 }),
               "Mini MK3 brightness");
        CHECK (brightnessReadbackSysex (Model::X) == (std::vector<uint8_t> { 0xF0, 0, 0x20, 0x29, 2, 0x0C, 0x08, 0xF7 }),
               "X brightness readback request");
        const uint8_t reply[] { 0xF0, 0, 0x20, 0x29, 2, 0x0D, 0x08, 0x40, 0xF7 };
        CHECK (parseBrightnessReply (Model::MiniMk3, reply, 9) == 0x40, "readback reply carries the value");
        CHECK (parseBrightnessReply (Model::X, reply, 9) == -1, "a reply from another product is ignored");
        const uint8_t other[] { 0xF0, 0, 0x20, 0x29, 2, 0x0D, 0x0E, 0x01, 0xF7 };
        CHECK (parseBrightnessReply (Model::MiniMk3, other, 9) == -1, "other replies are ignored");
        CHECK (brightnessSysex (Model::ProMk3, 64).empty(), "no brightness message for the Pro MK3");
        CHECK (brightnessForLevel (1) == 0 && brightnessForLevel (8) == 127, "8 levels span 0..127");
    }

    // --- Entry velocity picker (Shift + pad in STEP / KEYS) ---
    {
        Rig r;
        r.s.setModel (Model::MiniMk3);
        r.ctx.velocityPicker = true;
        r.ctx.entryVelocity  = 100;
        CHECK (entryVelocityLevel (100) == 5 && entryVelocityLevel (127) == 7 && entryVelocityLevel (1) == 0,
               "nearest picker column");
        r.press (98);   // User = Shift on the Mini MK3
        CHECK (r.s.velocityPickerShown (r.ctx), "Shift in STEP shows the picker");
        r.tap (padId (3, 2));
        auto* c = r.first (Command::Type::SetEntryVelocity);
        CHECK (c != nullptr && c->value == kEntryVelocities[2], "column picks the level");
        CHECK (! r.has (Command::Type::AddNote) && r.proj.acts[0].steps[2].notes.empty(), "picking places no note");

        Frame f {};
        r.s.render (r.proj, r.ctx, f);
        CHECK (f[(size_t) padId (5, 5)] == (Rgb { 127, 127, 127 }) && f[(size_t) padId (7, 0)] == Rgb(),
               "staircase: chosen column topped white, nothing above column 0");
        r.release (98);
        CHECK (! r.s.velocityPickerShown (r.ctx), "releasing Shift hides it");
        r.tap (padId (3, 2), 100.0f / 127.0f);
        CHECK (r.has (Command::Type::AddNote), "after Shift, pads add notes again");

        Rig x;   // a velocity-sensitive X: no picker, Shift + pad is unchanged
        x.ctx.velocityPicker = false;
        x.press (98);
        x.tap (padId (3, 2));
        CHECK (! x.has (Command::Type::SetEntryVelocity) && ! x.s.velocityPickerShown (x.ctx),
               "no picker on a velocity-sensitive Launchpad");
    }

    // --- Names for the pads ---
    {
        Rig r;
        r.ctx.focusAct = 1;
        r.s.sync (r.proj, r.ctx);
        (void) r.s.takeAnnouncement();
        r.tap (96);   // STEP again: NOTE
        CHECK (r.s.takeAnnouncement() == "NOTE", "view change names the view");
        CHECK (r.s.takeAnnouncement().empty(), "taking it clears it");
        r.tap (padId (0, 1));
        CHECK (r.s.takeAnnouncement() == "GATE", "NOTE parameter change");
        r.tap (95);   // ACTS
        CHECK (r.s.takeAnnouncement() == "ACTS", "back to ACTS");
    }

    // --- Words on the pads ---
    {
        Frame f;
        auto at = [&] (const std::string& t, double ms) { f.fill ({ 9, 9, 9 }); return drawText (f, t, ms, { 127, 127, 127 }); };
        auto lit = [&] (int r, int c) { return f[(size_t) padId (r, c)].r == 127; };
        CHECK (at ("STEP", 0.0) && lit (6, 1) && lit (6, 2) && ! lit (6, 0), "the word is there at once, from its first letter");
        bool edges = false;
        for (int c = 0; c < 8; ++c) edges |= lit (7, c) || lit (1, c) || lit (0, c);
        CHECK (! edges && f[(size_t) padId (0, 0)].r == 0, "five pads high, the rest dark");
        CHECK (f[(size_t) rightColumnId (3)].r == 9 && f[95].r == 9, "the buttons keep their lights");
        CHECK (at ("STEP", textLengthMs ("STEP") - 1.0) && lit (6, 5) && lit (2, 5) && ! lit (2, 7), "it ends on its last letter");
        CHECK (! at ("STEP", textLengthMs ("STEP")) && f[(size_t) padId (0, 0)].r == 9, "then the pads are back");
        bool drawable = true, brief = true;
        auto word = [&] (const std::string& t) { for (char ch : t) drawable &= glyphFor (ch) != nullptr; brief &= textLengthMs (t) < 1250.0; };
        for (auto v : { View::Step, View::Keys, View::Acts, View::Note, View::Mod, View::Gen, View::Scale, View::Arrange, View::Chords, View::Perform }) word (viewName (v));
        for (int i = 0; i < kNumNoteParams; ++i) word (noteParamName ((NoteParam) i));
        for (int i = 0; i < kNumKeysLayouts; ++i) word (keysLayoutName ((KeysLayout) i));
        for (const char* t : { "DRAW", "LFO 1", "LFO 2", "LFO 3", "LFO 4", "CC 1", "CC 2", "CC 3", "CC 4" }) word (t);
        CHECK (drawable, "every name has its letters");
        CHECK (brief, "and is over in 1.25 s");
        for (const char* t : { "STEP", "NOTE", "ARRANGE", "PERFORM", "CHORDS" }) std::cout << t << " " << textLengthMs (t) << " ms\n";
    }

    // --- Step values, shared by the NOTE view and the value strip ---
    {
        GridStep st;
        Note a, b; a.pitch = 36; b.pitch = 38; a.velocity = b.velocity = 0.8f;
        st.notes = { a, b };
        applyNoteParam (st, NoteParam::Velocity, 38, 0.3f);
        CHECK (st.notes[0].velocity == 0.8f && st.notes[1].velocity == 0.3f, "a drum value touches its lane only");
        applyNoteParam (st, NoteParam::Slide, -1, 0.0f, true);
        CHECK (st.notes[0].slide && st.notes[1].slide, "slide toggles as one");
        for (int lvl = 1; lvl <= 7; ++lvl)
        {
            applyNoteParam (st, NoteParam::Cond, -1, (float) lvl);
            CHECK (noteParamValue (st, NoteParam::Cond, -1) == (float) lvl, "every condition level reads back as itself");
        }
        // Level 3 is the second of two passes, not both.
        const auto second = condForLevel (3);
        CHECK (! recurrenceFires (second, 1) && recurrenceFires (second, 2) && ! recurrenceFires (second, 3), "2:2 plays every second pass");
        for (auto p : { NoteParam::Velocity, NoteParam::Gate, NoteParam::Chance, NoteParam::Nudge, NoteParam::Ratchet, NoteParam::Cond })
            for (float h : { 0.0f, 0.2f, 0.5f, 0.8f, 1.0f })
            {
                const float v = noteParamFromHeight (p, h);
                CHECK (std::abs (noteParamFromHeight (p, noteParamHeight (p, v) - 0.001f) - v) < 0.02f
                       || p == NoteParam::Ratchet || p == NoteParam::Cond, "height and value agree");
            }
        CHECK (noteParamFromHeight (NoteParam::Nudge, 0.52f) == 0.0f, "nudge catches at on time");
    }

    // --- Explaining a step ---
    {
        auto act = std::make_unique<Act>();
        act->mode = Mode::Poly;
        act->length = 16;
        Note n; n.pitch = 60; n.velocity = 1.0f; n.gate = 1.0f; n.probability = 1.0f;
        act->steps[0].notes = { n };
        auto says = [&] (const char* t, int step = 0) { return describeStep (*act, step, 0).contains (t); };
        auto& st = act->steps[0];
        CHECK (says ("C4, step 1") && says ("Plays every time.") && says ("Velocity 127, lasts 1 step."), "a plain note");
        st.trig.type = TrigConditionType::Recurrence; st.trig.ratioM = 4; st.trig.ratioN = 0b0101;
        st.notes[0].probability = 0.6f;
        CHECK (says ("Plays on passes 1 and 3 of every 4, and then 60% of the time."), "passes and chance");
        st.trig.ratioN = 0;
        CHECK (says ("Never plays"), "no pass ticked");
        st.trig.type = TrigConditionType::Ratio; st.trig.ratioN = 2; st.trig.ratioM = 4; st.notes[0].probability = 1.0f;
        CHECK (says ("Plays on the first 2 passes of every 4."), "Ratio is the first N of M");
        st.trig = {};
        st.pLocks = { { plock_id::transpose, 12.0f } };
        CHECK (says ("Sounds an octave higher."), "an octave up");
        st.trig.type = TrigConditionType::Played; st.trig.ratioN = 48; st.trig.ratioM = 1;
        st.pLocks = { { plock_id::elseDeg, 2.0f }, { plock_id::elseVel, 0.6f }, { plock_id::ticks, 3.0f }, { plock_id::skip, 4.0f } };
        CHECK (says ("only if C3 played on the step before") && says ("Otherwise it plays 2 scale steps higher, softer.")
               && says ("Every 4th pass this step is left out.") && says ("The step is 3 steps long"), "listening, otherwise, long and skipped");
        st.trig = {};
        st.pLocks = { { plock_id::accDeg, 1.0f }, { plock_id::accLimit, 3.0f }, { plock_id::orn, 1.0f }, { plock_id::shape, 1.0f },
                      { plock_id::channel, 5.0f }, { plock_id::program, 11.0f }, { plock_id::move, 1.0f }, { plock_id::chance, 0.4f } };
        CHECK (says ("Each time it plays: 1 scale step up. After 3 it starts again.") && says ("A soft hit comes just before it.")
               && says ("The pitch bend swells") && says ("MIDI channel 5") && says ("program 12") && says ("Repeats the note before it")
               && says ("40% of the time"), "build-up, ornament, shape, order and locks");
        st.pLocks = { { plock_id::skip, 1.0f } };
        CHECK (says ("Never plays: the step is skipped."), "always skipped");
        st.pLocks.clear();
        st.ratchetCount = 3; st.ratchetFade = -50; st.timingNudge = 0.25f;
        CHECK (says ("Hits 3 times, dying away.") && says ("Plays 25% of a step late."), "ratchet and nudge");
        st.muted = true;
        CHECK (says ("Never plays: the step is muted."), "muted");
        st.muted = false;
        act->loops.rhythmLen = 8;
        act->steps[9].notes = { n };
        CHECK (says ("starts again after step 8", 9), "past the rhythm loop");
        act->loops = {};
        act->chanceSeed = 5; act->chanceLoop = 4; st.notes[0].probability = 0.5f;
        CHECK (says ("repeat every 4 passes"), "locked chance");
        act->mode = Mode::Drum;
        st = {}; n.pitch = act->drum.lanes.empty() ? 36 : act->drum.lanes[0].midiNote; st.notes = { n };
        if (! act->drum.lanes.empty())
        {
            CHECK (describeStep (*act, 0, 0).startsWith (act->drum.lanes[0].name) && ! says ("lasts"), "a drum by name, without a length");
            act->drum.lanes[0].muted = true;
            CHECK (says ("this drum is muted"), "muted drum");
        }
    }

    // --- The screen's view, an arp's keys, and each drum's own repeats ---
    {
        auto r = std::make_unique<Rig>();
        auto& a = r->proj.acts[0];
        auto says = [&] (Command::Type t) -> const Command* { for (const auto& c : r->cmds) if (c.type == t) return &c; return nullptr; };
        r->s.setView (View::Acts);
        r->ctx.seqView = 3;
        r->tap (padId (2, 3));
        const auto* next = says (Command::Type::SetSeqView);
        CHECK (next != nullptr && next->value == 0, "ACTS: the next view, round to the grid");
        CHECK (r->s.takeAnnouncement() == "GRID", "and the pads say which");
        r->ctx.seqView = 0; r->tap (padId (2, 2));
        CHECK (says (Command::Type::SetSeqView) != nullptr && says (Command::Type::SetSeqView)->value == 3, "or the one before");

        a.mode = Mode::Arp;
        r->s.setView (View::Note);
        r->tap (padId (0, (int) NoteParam::Slide));
        CHECK (r->s.getNoteParam() == NoteParam::Slide && r->s.takeAnnouncement() == "KEYS", "NOTE on an Arp Act has KEYS");
        r->tap (padId (3, 4));
        const auto* key = says (Command::Type::ToggleArpKey);
        CHECK (key != nullptr && key->pitch == arpKeyPitch (a, 2, 4, 8), "a pad is a key");
        const int pitch = arpKeyPitch (a, 2, 4, 8);
        CHECK (pitch % 12 == 7 && arpKeyPitch (a, 2, 7, 8) == -1 && arpKeyPitch (a, 3, 0, 8) == arpKeyPitch (a, 2, 0, 8) + 12, "an octave to a row");
        Frame f; f.fill ({}); r->s.render (r->proj, r->ctx, f);
        const auto off = f[(size_t) padId (3, 4)];
        a.arp.setExtraKey (pitch, true);
        f.fill ({}); r->s.render (r->proj, r->ctx, f);
        const auto on = f[(size_t) padId (3, 4)];
        CHECK (on.r + on.g + on.b > 60 && off.r + off.g + off.b < 40, "lit when it is in the arp");
        for (const auto scale : { Scale::Chromatic, scaleForMask (0b000010010001) })
        {
            a.scale = scale;
            for (int row = 0; row < 7; ++row) for (int col = 0; col < 16; ++col)
                CHECK (arpKeyPitch (a, row, col, 16) >= -1 && arpKeyPitch (a, row, col, 16) < 128, "keys in range");
        }

        addDrumLanes (a);
        a.mode = Mode::Drum; a.scale = Scale::Major;
        r->tap (padId (0, (int) NoteParam::Ratchet));
        Note kick, snare; kick.pitch = 36; snare.pitch = 38;
        a.steps[2].notes = { kick, snare };
        setRepeats (a.steps[2], 38, 4);
        CHECK (shownRepeats (a, a.steps[2], 36) == 1 && shownRepeats (a, a.steps[2], 38) == 4 && shownRepeats (a, a.steps[2], 42) == 0, "each drum shows its own repeats");
        r->tap (padId (3, 2));
        const auto* rep = says (Command::Type::SetStepParam);
        CHECK (rep != nullptr && rep->pitch >= 0, "and sets only its own");
    }

    if (failures == 0) { std::cout << "all launchpad tests passed\n"; return 0; }
    std::cout << failures << " failure(s)\n";
    return 1;
}
