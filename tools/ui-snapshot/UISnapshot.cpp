// UISnapshot.cpp
//
// Headless render of the REAL plugin editor to PNG. Builds the processor,
// fills the project with a demo pattern, opens the editor without putting
// it on screen and asks JUCE to rasterise it. Used to compare UI themes
// with actual JUCE output instead of hand-drawn mockups.
//
//   UISnapshot <out.png> <scene> [theme] [scale]
//     scene: muse | shapes | pins | drumshapes | counters | map | poly | mono (every gate length + slides) | voices | develop | path | stepfx (long, skipped and listening steps) | drum | mod | arp | settings | midi | state (saves and reloads, no picture) | tools (Act, scale and pattern menus, taps, pads; no picture) | clicks (mouse and keys, no picture) | values | drumvalues | gen (GEN + Inspector docks) | pads | padsdrum
//     theme: index into gridtheory::ui::themeName() (default 0)
//     scale: render scale, 1 or 2 (default 2)

#include <JuceHeader.h>
#include "MidiImport.h"
#include "UI/ContextMenus.h"
#include "StepExplain.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "InstrumentProfiles.h"
#include "UI/Theme.h"

using namespace gridtheory;
// GT_NOTE_GAPS=1 turns on "Mark the silence after short notes".
// GT_STEP_LINES=2..4 draws lines inside steps; GT_SPLIT=1 splits the Act's steps.

namespace
{
    void putNote (Act& a, int step, int pitch, float vel, int len = 1, float prob = 1.0f)
    {
        Note n; n.pitch = pitch; n.velocity = vel; n.lengthSteps = len; n.probability = prob;
        a.steps[(size_t) step].notes.push_back (n);
    }

    void fillPoly (Act& a)
    {
        a.mode = Mode::Poly;
        a.name = "Verse";
        a.scale = Scale::NaturalMinor;
        a.key = 9; // A minor
        a.length = 32;
        a.pageCount = 1;
        // A minor: A3=57 C4=60 E4=64 G4=67 ...
        const int chords[4][3] = { { 57, 60, 64 }, { 53, 57, 60 }, { 48, 52, 55 }, { 55, 59, 62 } };
        for (int c = 0; c < 4; ++c)
            for (int t = 0; t < 3; ++t)
                putNote (a, c * 8, chords[c][t], 0.55f + 0.1f * (float) t, 4);
        const int mel[] = { 69, -1, 72, 71, 69, -1, 67, 64, 65, -1, 64, 62, 60, 62, 64, -1,
                            67, -1, 69, 71, 72, -1, 74, 72, 71, -1, 69, 67, 64, 65, 67, -1 };
        for (int s = 0; s < 32; ++s)
            if (mel[s] > 0)
                putNote (a, s, mel[s], 0.45f + 0.5f * (float) ((s * 7) % 5) / 4.0f,
                         1, (s % 11 == 5) ? 0.5f : 1.0f);
        a.steps[6].trig.type = TrigConditionType::Ratio; a.steps[6].trig.ratioN = 1; a.steps[6].trig.ratioM = 2;
        a.steps[13].trig.type = TrigConditionType::Fill;
        a.steps[22].trig.type = TrigConditionType::Percent; a.steps[22].trig.percent = 60.0f;
        a.steps[27].ratchetCount = 3;
    }

    void fillDrum (Act& a)
    {
        a.mode = Mode::Drum;
        a.name = "Groove";
        a.length = 16;
        auto& L = a.drum.lanes;
        auto noteFor = [&] (int lane) { return L[(size_t) lane].midiNote; };
        for (int s = 0; s < 16; ++s)
        {
            if (s % 4 == 0 || s == 10)          putNote (a, s, noteFor (0), s == 10 ? 0.6f : 1.0f);
            if (s % 8 == 4)                     putNote (a, s, noteFor (1), 0.95f);
            if (s == 15)                        putNote (a, s, noteFor (1), 0.4f, 1, 0.5f);
            if (L.size() > 2)                   putNote (a, s, noteFor (2), (s % 2) ? 0.45f : 0.8f);
            if (L.size() > 3 && s % 8 == 6)     putNote (a, s, noteFor (3), 0.7f);
            if (L.size() > 4 && (s == 3 || s == 11 || s == 14)) putNote (a, s, noteFor (4), 0.65f);
            if (L.size() > 6 && s == 7)         putNote (a, s, noteFor (6), 0.8f);
            if (L.size() > 7 && (s == 4 || s == 12)) putNote (a, s, noteFor (7), 0.5f);
        }
        if (L.size() > 4) L[4].length = 12;  // polymetric tom lane
        a.steps[10].trig.type = TrigConditionType::Ratio; a.steps[10].trig.ratioN = 2; a.steps[10].trig.ratioM = 4;
        a.steps[15].trig.type = TrigConditionType::Fill;
        a.steps[7].trig.type  = TrigConditionType::NotFirst;
        a.steps[14].ratchetCount = 2;
    }

    // Every gate length, plus slides, so the short-note look is easy to judge.
    void fillMono (Act& a)
    {
        fillPoly (a);
        a.mode = Mode::Mono;
        const float gates[] = { 0.25f, 0.5f, 0.75f, 1.0f };
        for (int s = 0; s < 32; ++s)
        {
            auto& notes = a.steps[(size_t) s].notes;
            if (notes.size() > 1) notes = { notes.back() };
            for (auto& n : notes)
            {
                n.lengthSteps = 1;
                n.gate = gates[s % 4];
                n.slide = s % 8 == 3;
            }
        }
    }

    void fillArrangement (Project& p)
    {
        // A few populated Acts so the Acts panel and Block strip show content.
        for (int i = 1; i < 6; ++i)
        {
            p.acts[(size_t) i].name = juce::String::charToString ((juce::juce_wchar) ('A' + i));
            putNote (p.acts[(size_t) i], 0, 60, 0.8f);
        }
        auto& b = p.blocks[0];
        const int seq[] = { 0, -1, 1, -1, 0, -1, 2, 3, 0, -1, 1, -1, 4, -1, 5, -2 };
        for (int i = 0; i < 16; ++i) b.cells[(size_t) i].actIndex = seq[i];
        b.cells[6].trig.type = TrigConditionType::Ratio; b.cells[6].trig.ratioN = 1; b.cells[6].trig.ratioM = 2;
        for (int i = 0; i < 8; ++i) p.song.cells[(size_t) i].blockIndex = (i % 3 == 2) ? 1 : (i == 7 ? 2 : 0);
        p.songModeEnabled = true;
        p.blockSequencerEnabled = true;
        p.hasInteracted = true;
    }
}

using MenuPath = juce::Array<int>;
void walkMenu (const juce::PopupMenu& m, MenuPath at, const std::function<void (const juce::PopupMenu::Item&, const MenuPath&)>& f)
{
    int i = 0;
    for (juce::PopupMenu::MenuItemIterator it (m); it.next(); ++i)
    {
        auto here = at; here.add (i);
        const auto& item = it.getItem();
        if (item.subMenu != nullptr) walkMenu (*item.subMenu, here, f);
        else if (item.action && item.isEnabled) f (item, here);
    }
}

// Arranging and performing, driven the same way as runClicks.
int runArrange()
{
    int bad = 0, picked = 0;
    auto check = [&] (bool ok, const juce::String& what) { if (! ok) { ++bad; std::printf ("FAIL: %s\n", what.toRawUTF8()); std::fflush (stdout); } };
    auto proc = std::make_unique<GridTheoryProcessor>();
    auto& p = proc->getProject();
    proc->setActMode (0, Mode::Drum);
    fillDrum (p.acts[0]);
    p.songModeEnabled = true;
    p.blocks[0].length = 4;
    for (int i = 0; i < 4; ++i) p.blocks[0].cells[(size_t) i].actIndex = i == 2 ? 1 : 0;
    std::unique_ptr<GridTheoryEditor> ed (dynamic_cast<GridTheoryEditor*> (proc->createEditor()));
    ed->setSize (1020, 700);
    ed->setSnapshotMode (Mode::Drum);
    auto& grid  = ed->gridForSnapshot();
    auto& song  = ed->songForTest();
    auto& block = ed->blockForTest();
    auto undo   = [&] { ed->keyPressed (juce::KeyPress ('Z', juce::ModifierKeys (juce::ModifierKeys::commandModifier), 0), nullptr); };
    const int L = juce::ModifierKeys::leftButtonModifier, R = juce::ModifierKeys::rightButtonModifier, S = juce::ModifierKeys::shiftModifier;
    auto event = [&] (juce::Component& c, juce::Point<float> at, int mods)
    {
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys (mods), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                 &c, &c, juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(), 1, false);
    };

    // Every item of the cell menus: pick it, and it is the ticked one.
    auto pickAll = [&] (const char* which, std::function<juce::PopupMenu()> build, std::function<void()> reset, const juce::StringArray& plain)
    {
        std::vector<MenuPath> all;
        reset();
        walkMenu (build(), {}, [&] (const juce::PopupMenu::Item&, const MenuPath& at) { all.push_back (at); });
        for (const auto& at : all)
        {
            reset();
            juce::String name;
            bool was = false, is = false;
            walkMenu (build(), {}, [&] (const juce::PopupMenu::Item& item, const MenuPath& x)
            { if (x == at) { name = item.text; was = item.isTicked; const auto f = item.action; f(); } });
            walkMenu (build(), {}, [&] (const juce::PopupMenu::Item& item, const MenuPath& x) { if (x == at) is = item.isTicked; });
            ++picked;
            const bool clears = name.startsWith ("Clear") || name == "(off)" || plain.contains (name) || name.startsWith ("About ");
            check (clears || was || is, juce::String (which) + " menu item takes effect: " + name);
        }
    };
    const std::vector<PLock> some { { plock_id::lanesOff, 1.0f }, { plock_id::density, 0.33f } };
    pickAll ("Block cell", [&] { return block.buildCellMenu (1); }, [&]
    { auto& c = p.blocks[0].cells[1]; c = BlockCell(); c.actIndex = 0; c.pLocks = some; c.follow.plays = 9; },
             { "Leave none out", "Just go on" });
    // The Song's own menu inside the cell menu: growing is tried below.
    const auto growBefore = song.onGrow;
    song.onGrow = nullptr;
    pickAll ("Song cell", [&] { return song.buildCellMenu (1); }, [&]
    { p.song.cells[1] = SongCell(); p.song.cells[1].pLocks = some; p.song.energyOn = true; p.song.loopStart = 0; p.song.loopEnd = 15; },
             { "Leave none out", "Set loop start here", "Set loop end here", "Back to the middle (as written)", "Show the energy line", "Glide from cell to cell" });
    song.onGrow = growBefore;
    p.blocks[0].cells[1] = {}; p.blocks[0].cells[1].actIndex = 0; p.song.cells[1] = {};
    while (proc->canUndo()) undo();

    // What happens next, one undo step.
    walkMenu (block.buildCellMenu (0), {}, [&] (const juce::PopupMenu::Item& i, const MenuPath&) { if (i.text == "3 times") { const auto f = i.action; f(); } });
    check (p.blocks[0].cells[0].follow.plays == 3 && followSummary (p.blocks[0].cells[0].follow) == "x3", "a cell plays three times");
    check (followText ({ 2, 5, kFollowAny, 3 }) == "Plays 2 times, then goes to cell 6, or one time in 3 to any other cell", "and says so");
    {
        bool told = false;
        for (int x = 0; x < block.getWidth(); x += 8) told = told || block.tooltipAt ({ x, block.getHeight() / 2 }).startsWith ("Plays 3 times");
        check (told, "the hover text is on the cell");
    }
    undo();
    check (p.blocks[0].cells[0].follow.plays == 1, "and undo takes it back");

    // The energy line: its room, drawing, one undo step.
    p.song.energyOn = false; ed->tickForTest();
    const int before = song.getHeight(), gridBefore = grid.getHeight();
    check (song.energyArea().isEmpty(), "no energy line until asked");
    p.song.energyOn = true; ed->tickForTest();
    check (song.getHeight() == before + song.extraHeight() && grid.getHeight() < gridBefore && ! song.energyArea().isEmpty(), "it gets room of its own");
    {
        const auto a = song.energyArea().toFloat();
        const juce::Point<float> from (a.getX() + 4, a.getBottom() - 2), to (a.getRight() - 4, a.getY() + 1);
        song.mouseDown (event (song, from, L));
        song.mouseDrag (event (song, to, L));
        song.mouseUp   (event (song, to, L));
        check (p.song.energy[0] <= 5 && p.song.energy[15] >= 95 && std::abs (p.song.energy[8] - 53) < 6 && p.song.energy[16] == 50, "a stroke draws a ramp");
        check (p.song.cells[0].blockIndex < 0, "and stamps no cell");
        song.mouseDown (event (song, to, R)); song.mouseUp (event (song, to, R));
        check (p.song.energy[15] == 50, "right-click puts a cell back");
        undo(); undo();
        check (p.song.energy[0] == 50 && p.song.energy[15] == 50, "a stroke is one undo step");
    }

    // Growing a song.
    ed->growForTest (0, 32);
    int cells = 0;
    for (const auto& c : p.song.cells) cells += c.blockIndex >= 0 ? 1 : 0;
    check (cells > 3 && grid.getMessage().contains ("bars from Block 1"), "a song grows from the Block");
    undo();
    cells = 0;
    for (const auto& c : p.song.cells) cells += c.blockIndex >= 0 ? 1 : 0;
    check (cells == 0, "and one undo takes it back");

    // The Perform panel.
    ed->showPerformForSnapshot();
    auto& panel = ed->performPanelForTest();
    auto& seq = proc->getSequencer();
    auto& hold = panel.holdButtonForTest (3);
    hold.mouseDown (event (hold, { 4, 4 }, R)); hold.mouseUp (event (hold, { 4, 4 }, R));
    check (seq.getHoldFx() == (juce::uint32) kFxReverse, "right-click keeps an effect on");
    ed->showPerformForSnapshot();
    check (seq.getHoldFx() == 0 && ! panel.isVisible(), "closing the panel lets go");
    ed->showPerformForSnapshot();
    panel.densityForTest().setValue (-40.0, juce::sendNotificationSync);
    check (std::abs (p.scenes[0].density + 0.4f) < 0.001f && p.scenes[1] == Scene(), "the sliders set the nearer scene, A");
    panel.faderForTest().setValue (100.0, juce::sendNotificationSync);
    ed->tickForTest();
    check (std::abs (proc->parameters.getRawParameterValue ("scene")->load() - 100.0f) < 0.01f, "the fader is the host's parameter");
    check (std::abs (panel.densityForTest().getValue()) < 0.5, "and the sliders now show B");
    panel.densityForTest().setValue (60.0, juce::sendNotificationSync);
    check (std::abs (p.scenes[1].density - 0.6f) < 0.001f && std::abs (p.scenes[0].density + 0.4f) < 0.001f, "which they set");
    undo();
    check (p.scenes[1] == Scene(), "undoable");

    // Mutes that wait for each other.
    {
        const auto at = juce::Point<float> (20.0f, grid.cellCentre (0, 1).y);
        grid.mouseDown (event (grid, at, L | S)); grid.mouseUp (event (grid, at, L | S));
        check (p.acts[0].drum.lanes[1].muteQueued && ! p.acts[0].drum.lanes[1].muted, "Shift-click queues a mute");
        check (seq.doMutesWait(), "and holds it");
        ed->tickForTest();
        check (! seq.doMutesWait(), "until Shift is let go");
        p.acts[0].drum.lanes[1].muteQueued = false;
    }

    // The same from the pads, through the processor.
    {
        namespace lp = launchpad;
        auto& hub = proc->getControllers();
        hub.setVirtualActive (true);
        const_cast<lp::Surface&> (hub.getSurface()).setView (lp::View::Perform);
        auto pad = [&] (int row, int col, bool down) { hub.virtualPad (lp::padId (row, col), down, down ? 1.0f : 0.0f); hub.renderForSnapshot(); };
        pad (3, 7, true);  check (seq.getHoldFx() == (juce::uint32) kFxThin, "a pad holds an effect");
        pad (3, 7, false); check (seq.getHoldFx() == 0, "and lets go");
        pad (0, 0, true); pad (5, 0, true); pad (5, 0, false); pad (5, 2, true); pad (5, 2, false);
        check (seq.doMutesWait() && p.acts[0].drum.lanes[0].muteQueued && p.acts[0].drum.lanes[2].muteQueued, "two mutes wait on the pads");
        pad (0, 0, false); check (! seq.doMutesWait(), "and are free to land");
        p.acts[0].drum.lanes[0].muteQueued = p.acts[0].drum.lanes[2].muteQueued = false;
        pad (5, 1, true); pad (5, 1, false); check (p.acts[0].drum.lanes[1].muted, "a mute pad mutes");
        undo(); check (! p.acts[0].drum.lanes[1].muted, "and undoes");
        pad (2, 0, true); pad (2, 0, false); check (proc->parameters.getRawParameterValue ("scene")->load() < 0.01f, "the pads move the scene fader");
        pad (1, 3, true); pad (1, 3, false); check (p.launch == Project::Launch::PatternEnd, "and pick when Acts start");
        pad (1, 7, true); pad (1, 7, false); check (seq.isBarLogOn(), "and record into the Song");
        pad (1, 7, true); pad (1, 7, false); check (! seq.isBarLogOn(), "and stop");
        pad (3, 0, true); hub.setVirtualActive (false);
        check (seq.getHoldFx() == 0, "closing the pads lets go");
        p.launch = Project::Launch::Now;
    }

    // Instruments.
    const auto count = [&] { int n = 0; for (const auto& s : p.acts[0].steps) n += (int) s.notes.size(); return n; };
    const int had = count();
    for (const auto& prof : builtInProfiles())
    {
        ed->setInstrumentForTest (prof.name);
        check (p.instrument == prof.name && count() == had, "choosing " + prof.name + " keeps the pattern");
        for (const auto& c : prof.ccs) { check (grid.ccName (c.first).isNotEmpty(), "CC names of " + prof.name); break; }
    }
    ed->setInstrumentForTest ({});
    check (p.instrument.isEmpty() && grid.ccName (74).isEmpty(), "and none again");
    ed->recordSongForTest();
    check (seq.isBarLogOn(), "recording into the Song waits for play");
    ed->recordSongForTest();
    check (! seq.isBarLogOn() && grid.getMessage().contains ("Nothing was played"), "and stopping early changes nothing");

    std::printf ("menu items picked: %d\n", picked);
    std::printf (bad == 0 ? "arrange: all ok\n" : "arrange: %d failed\n", bad);
    return bad == 0 ? 0 : 1;
}

// Drives the real editor with mouse and key events and checks what they did.
// Whole Acts, scales, the pattern tools and the controllers on the screen.
int runTools()
{
    int bad = 0, picked = 0;
    auto check = [&] (bool ok, const juce::String& what) { if (! ok) { ++bad; std::printf ("FAIL: %s\n", what.toRawUTF8()); std::fflush (stdout); } };
    auto proc = std::make_unique<GridTheoryProcessor>();
    auto& p = proc->getProject();
    proc->setActMode (0, Mode::Poly);
    ui::setNotesFollowScale (false, false);
    std::unique_ptr<GridTheoryEditor> ed (dynamic_cast<GridTheoryEditor*> (proc->createEditor()));
    ed->setSize (1020, 700);
    ed->setSnapshotMode (Mode::Poly);
    auto& grid = ed->gridForSnapshot();
    auto pick = [&] (juce::PopupMenu m, const juce::String& start)
    {
        std::function<void()> f;
        walkMenu (m, {}, [&] (const juce::PopupMenu::Item& i, const MenuPath&) { if (! f && i.text.startsWith (start)) f = i.action; });
        check (f != nullptr, "there is a menu item " + start);
        if (f) f();
    };
    auto undo = [&] { proc->undo(); ed->refreshForTest(); };
    auto act  = [&] (int i) -> Act& { return p.acts[(size_t) i]; };
    auto notesIn = [&] (int i) { int n = 0; for (const auto& s : act (i).steps) n += (int) s.notes.size(); return n; };

    // --- Copy, cut, paste, duplicate ---
    fillPoly (act (0)); act (0).length = 16;
    ed->refreshForTest();
    const int n0 = notesIn (0);
    pick (ed->actMenuForTest(), "Duplicate to B");
    check (notesIn (1) == n0 && act (1).key == 9 && act (1).length == 16, "an Act is duplicated whole");
    undo(); check (notesIn (1) == 0, "in one undo step");
    pick (ed->actMenuForTest(), "Cut");
    check (notesIn (0) == 0, "cut empties the Act");
    pick (ed->actMenuForTest(), "Paste");
    check (notesIn (0) == n0, "and paste brings it back");
    undo(); undo(); check (notesIn (0) == n0, "both undoable");
    pick (ed->actMenuForTest(), "Empty this Act");
    check (notesIn (0) == 0, "emptied"); undo();

    // --- Shift: a step left or right (round the end), an octave down or up ---
    {
        const auto first = act (0).steps[0].notes.size(), last = act (0).steps[15].notes.size(), second = act (0).steps[1].notes.size();
        ed->nudgeForTest (-1);
        check (act (0).steps[15].notes.size() == first && act (0).steps[0].notes.size() == second && notesIn (0) == n0, "nudged left, round the end");
        ed->nudgeForTest (+1);
        check (act (0).steps[0].notes.size() == first && act (0).steps[15].notes.size() == last, "and back to the right");
        undo();
        ed->octaveForTest (+1); ed->octaveForTest (+1); check (act (0).octaveTranspose == 2, "two octaves up");
        undo(); check (act (0).octaveTranspose == 1, "undoable");
        ed->octaveForTest (-1); check (act (0).octaveTranspose == 0, "and down");
    }

    // --- Drums at half speed: the steps stay, the rate changes ---
    {
        const auto mode = act (0).mode;
        proc->setActMode (0, Mode::Drum); ed->setSnapshotMode (Mode::Drum); ed->refreshForTest();
        ed->showDocksForSnapshot (true, false, false);
        auto& speed = ed->genPanelForTest().speedBoxForTest();
        const int was = act (0).seqRateDivision;
        if (ed->genPanelForTest().onDice) ed->genPanelForTest().onDice();
        const int beat = notesIn (0);
        check (beat > 0, "a beat to slow down");
        check (speed.isVisible() && speed.getSelectedId() == 2, "the drum generator shows the speed");
        speed.setSelectedId (3, juce::sendNotificationSync);
        check (act (0).seqRateDivision == 8 && notesIn (0) == beat, "half speed");
        if (ed->genPanelForTest().onDice) ed->genPanelForTest().onDice();
        check (act (0).seqRateDivision == 8 && notesIn (0) > 0 && speed.getSelectedId() == 3, "a new beat keeps it");
        undo(); undo();
        check (notesIn (0) == beat, "undo keeps the first beat");
        check (act (0).seqRateDivision == was && speed.getSelectedId() == 2, "undoable");
        ed->showDocksForSnapshot (true, false, false);      // toggles: closes it again
        proc->setActMode (0, mode); ed->setSnapshotMode (mode); ed->refreshForTest();
        check (notesIn (0) == n0, "the Poly pattern is still there");
    }

    // --- One scale for every Act ---
    putNote (act (3), 0, 61, 0.8f);
    proc->setActMode (4, Mode::Drum);
    check (! act (4).drum.lanes.empty(), "a Drum Act has drums");
    pick (ed->scaleMenuForTest(), "Use ");
    check (! act (4).drum.lanes.empty(), "and keeps them");
    bool all = true;
    for (int i = 0; i < 16; ++i) all = all && act (i).scale == Scale::NaturalMinor && act (i).key == 9;
    check (all && act (3).steps[0].notes[0].pitch == 61, "every Act has the scale, no note moved");
    undo(); check (act (3).key != 9 || act (3).scale != Scale::NaturalMinor, "one undo step");
    check (! act (4).drum.lanes.empty(), "drums after undo");

    // --- Every pattern tool, in every mode ---
    const auto kit = act (4).drum;          // the undoing below goes back past it
    for (auto mode : { Mode::Mono, Mode::Poly, Mode::Drum, Mode::Arp })
    {
        auto pattern = std::make_unique<Act> (act (0));
        pattern->mode = mode; pattern->length = 16;
        for (auto& s : pattern->steps) s = GridStep{};
        if (mode == Mode::Drum) { pattern->drum = kit; fillDrum (*pattern); }
        else for (int i : { 0, 3, 6, 8, 11, 14 }) putNote (*pattern, i, 57 + (i % 3 == 0 ? i / 3 * 2 % 8 : 3), 0.8f);
        pattern->length = 16;
        std::vector<MenuPath> items;
        auto reset = [&]
        {
            ed->tapForTest (false); grid.onPress (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier),
                0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &grid, &grid, juce::Time(), {}, juce::Time(), 1, false));     // no tap left over
            act (0) = *pattern; ed->setSnapshotMode (mode); ed->refreshForTest();
        };
        reset();
        walkMenu (ed->patternMenuForTest(), {}, [&] (const juce::PopupMenu::Item&, const MenuPath& at) { items.push_back (at); });
        check (items.size() > 20, "the pattern menu has tools");
        for (const auto& at : items)
        {
            reset();
            while (proc->canUndo()) proc->undo();
            act (0) = *pattern;
            std::function<void()> f; juce::String name;
            walkMenu (ed->patternMenuForTest(), {}, [&] (const juce::PopupMenu::Item& i, const MenuPath& x) { if (x == at) { f = i.action; name = i.text; } });
            if (! f || name.startsWith ("Tap ") || name.startsWith ("Play new")) continue;
            const auto before = stepsSignature (act (0).steps);
            f(); ++picked;
            const auto tag = name + " in mode " + juce::String ((int) mode);
            if (stepsSignature (act (0).steps) != before || act (0).length != 16)
            {
                proc->undo();
                check (stepsSignature (act (0).steps) == before && act (0).length == 16, "one undo step: " + tag);
            }
            for (const auto& s : act (0).steps) for (const auto& n : s.notes)
                if (n.pitch < 0 || n.pitch > 127) check (false, "notes on the keyboard: " + tag);
            for (int i = 0; i < 16; ++i) if (mode == Mode::Mono && act (0).steps[(size_t) i].notes.size() > 1) check (false, "one note a step: " + tag);
        }
        reset();
    }

    // --- Tapping a rhythm with the mouse ---
    {
        while (proc->canUndo()) proc->undo();
        proc->setActMode (0, Mode::Mono); ed->setSnapshotMode (Mode::Mono); ed->refreshForTest();
        for (auto& s : act (0).steps) s = GridStep{};
        auto press = [&] (int mods)
        {
            const auto at = grid.cellCentre (3, 3);
            const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys (mods), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                      &grid, &grid, juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(), 1, false);
            grid.mouseDown (e); grid.mouseUp (e);
        };
        ed->tapForTest (false);
        for (int i = 0; i < 4; ++i) { press (juce::ModifierKeys::leftButtonModifier); juce::Thread::sleep (130); }
        check (notesIn (0) == 0, "tapping on the grid places no notes yet");
        press (juce::ModifierKeys::rightButtonModifier);
        check (notesIn (0) == 4, "right-click writes the four taps: " + juce::String (notesIn (0)));
        proc->undo(); check (notesIn (0) == 0, "one undo step");
        ed->tapForTest (false);
        press (juce::ModifierKeys::rightButtonModifier);
        check (! proc->getSequencer().isRecordArmed(), "right-click without a tap just stops");
        press (juce::ModifierKeys::leftButtonModifier);
        check (notesIn (0) == 1, "and the grid is itself again");
        proc->undo();
    }

    // --- Acid and Chords take the Act to their mode ---
    {
        proc->setActMode (0, Mode::Poly); ed->setSnapshotMode (Mode::Poly); ed->refreshForTest();
        ed->showDocksForSnapshot (true, false, false);
        auto& role = ed->genPanelForTest().roleBoxForTest();
        role.setSelectedId (kRoleAcid + 1, juce::sendNotificationSync);
        check (act (0).mode == Mode::Mono && act (0).gen.melRole == kRoleAcid && notesIn (0) > 0, "Acid switches to Mono and makes a line");
        role.setSelectedId (kRoleChords + 1, juce::sendNotificationSync);
        check (act (0).mode == Mode::Poly && act (0).gen.melRole == kRoleChords && notesIn (0) > 0, "Chords switches to Poly and makes some");
        ed->showDocksForSnapshot (true, false, false);
    }

    // --- The grid is painted again only for changes it knows of ---
    {
        const auto rest = grid.look();
        check (grid.look() == rest, "nothing changed, nothing to paint");
        const std::pair<const char*, std::function<void (Act&)>> edits[] = {
            { "a note", [] (Act& a) { putNote (a, 9, 60, 0.5f); } },
            { "velocity", [] (Act& a) { putNote (a, 9, 60, 0.5f); a.steps[9].notes[0].velocity = 0.9f; } },
            { "mute", [] (Act& a) { a.steps[5].muted = ! a.steps[5].muted; } },
            { "condition", [] (Act& a) { a.steps[5].trig.type = TrigConditionType::Fill; } },
            { "ratchet", [] (Act& a) { a.steps[5].ratchetCount = 4; } },
            { "lock", [] (Act& a) { a.steps[5].pLocks = { { plock_id::ticks, 3.0f } }; } },
            { "length", [] (Act& a) { a.length = 23; } },
            { "scale", [] (Act& a) { a.scale = Scale::Phrygian; } },
            { "key", [] (Act& a) { a.key = (a.key + 1) % 12; } },
            { "CC", [] (Act& a) { a.ccLanes[0].cc = 74; a.ccLanes[0].values[2] = 88; } },
            { "loops", [] (Act& a) { a.loops.rhythmLen = 5; } },
            { "chance lock", [] (Act& a) { a.chanceLoop = 4; } },
            { "drum lane", [] (Act& a) { a.drum.lanes.push_back ({}); a.drum.lanes.back().muted = true; } } };
        const auto keep = std::make_unique<Act> (act (0));
        for (const auto& e : edits)
        {
            e.second (act (0));
            check (grid.look() != rest, juce::String ("a change it must show: ") + e.first);
            act (0) = *keep;
        }
        check (grid.look() == rest, "and back");
    }

    // --- Controllers on the screen ---
    {
        namespace li = linnstrument;
        auto& hub = proc->getControllers();
        check (ControllerHub::isPadsFollow(), "pads follow by default");
        hub.setVirtualActive (true);
        check (ControllerHub::isPadsHearNotes(), "placed notes sound by default");
        ControllerHub::setPadsFollow (false); hub.renderForSnapshot();
        check (! hub.getSurface().isFollowing(), "the switch reaches the pads");
        const int f = launchpad::idForButton (hub.getSurfaceModel(), launchpad::Button::Follow);
        hub.virtualPad (f, true, 1.0f); hub.virtualPad (f, false, 0.0f); hub.renderForSnapshot();
        check (hub.getSurface().isFollowing() && ControllerHub::isPadsFollow(), "and the pads' own button sets the switch");
        hub.setVirtualActive (false);

        for (auto& s : act (0).steps) s = GridStep{};
        act (0).length = 32;
        hub.setVirtualLinnActive (true);
        auto ev = [&] (li::InEvent::Type t, int col, int row, int from = -1)
        { li::InEvent e; e.type = t; e.col = col; e.row = row; e.fromCol = from; e.velocity = 100; hub.virtualLinn (e); hub.renderLinnForSnapshot(); };
        using T = li::InEvent::Type;
        ev (T::Press, 3, 2);
        check (act (0).steps[2].notes.size() == 1, "a touch on the LinnStrument places a note");
        ev (T::Slide, 6, 2, 3); ev (T::Release, 6, 2);
        check (act (0).steps[2].notes.size() == 1 && act (0).steps[2].notes[0].lengthSteps == 4, "a slide makes it longer");
        check (hub.getLinnFrame()[(size_t) li::cellIndex (3, 2)] != 0 && hub.getLinnFrame()[(size_t) li::cellIndex (12, 4)] != hub.getLinnFrame()[(size_t) li::cellIndex (3, 2)], "and it lights");
        check (hub.getLaunchpadWindow().valid, "the grid shows where it is");
        proc->undo(); if (notesIn (0) != 0) proc->undo();
        check (notesIn (0) == 0, "undoable");
        ev (T::Press, 0, li::kPresetRow); ev (T::Release, 0, li::kPresetRow);
        check (hub.getLinnSurface().keysLive(), "KEYS");
        auto heard = [&]
        {
            juce::AudioBuffer<float> buf (2, 256); juce::MidiBuffer mb; juce::Array<int> out;
            proc->processBlock (buf, mb);
            for (const auto m : mb) if (m.getMessage().isNoteOn()) out.add (m.getMessage().getNoteNumber()); else if (m.getMessage().isNoteOff()) out.add (-m.getMessage().getNoteNumber());
            return out;
        };
        proc->prepareToPlay (44100.0, 256); heard();
        ev (T::Press, 4, 3); const auto on = heard();
        check (on.size() == 1 && on[0] > 0, "a key sounds");
        ev (T::Slide, 6, 3, 4); const auto slid = heard();
        check (slid.contains (-on[0]) && slid.contains (on[0] + 2), "sliding two cells is two semitones");
        hub.setVirtualLinnActive (false);
        check (heard().contains (-(on[0] + 2)), "closing it leaves nothing sounding");
        check (! hub.getLaunchpadWindow().valid, "or marked");
    }

    std::printf (bad == 0 ? "tools: all ok (%d tools)\n" : "tools: %d failed\n", bad == 0 ? picked : bad);
    return bad == 0 ? 0 : 1;
}

// Orbit, Dive and Ahead with the mouse, in every mode, next to the grid.
int runViews()
{
    int bad = 0, done = 0;
    auto proc = std::make_unique<GridTheoryProcessor>();
    auto& p = proc->getProject();
    std::unique_ptr<GridTheoryEditor> ed (dynamic_cast<GridTheoryEditor*> (proc->createEditor()));
    ed->setSize (1020, 700);
    auto& grid = ed->gridForSnapshot();
    auto& v = ed->viewsForTest();
    juce::String where;
    auto check = [&] (bool ok, const char* what) { ++done; if (! ok) { ++bad; std::printf ("FAIL: %s: %s\n", where.toRawUTF8(), what); } };
    auto event = [&] (juce::Point<float> at, juce::Point<float> down, juce::ModifierKeys mods, bool dragged)
    { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &v, &v, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1, dragged); };
    const juce::ModifierKeys left (juce::ModifierKeys::leftButtonModifier), shift (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
    auto drag = [&] (juce::Point<float> a, float dx, float dy, juce::ModifierKeys m)
    {
        v.mouseDown (event (a, a, m, false));
        if (dx != 0.0f || dy != 0.0f) for (int i = 1; i <= 8; ++i) v.mouseDrag (event (a.translated (dx * (float) i / 8.0f, dy * (float) i / 8.0f), a, m, true));
        v.mouseUp (event (a.translated (dx, dy), a, m, dx != 0.0f || dy != 0.0f));
        v.settle();
    };
    auto click = [&] (juce::Point<float> a) { drag (a, 0, 0, left); };
    auto undo  = [&] { ed->keyPressed (juce::KeyPress ('Z', juce::ModifierKeys::commandModifier, 0), nullptr); v.settle(); };
    auto shoot = [&] { (void) ed->createComponentSnapshot (ed->getLocalBounds(), true, 0.5f); };
    auto total = [&] { int n = 0; for (const auto& s : p.acts[0].steps) n += (int) s.notes.size(); return n; };

    for (const auto mode : { Mode::Drum, Mode::Mono, Mode::Poly, Mode::Arp })
    {
        proc->setActMode (0, mode);
        ed->setSnapshotMode (mode);
        for (auto& s : p.acts[0].steps) s = {};
        p.acts[0].length = 16; p.acts[0].loops = {}; p.acts[0].arp = {}; p.chordAssistOn = false;
        const bool drum = mode == Mode::Drum, arp = mode == Mode::Arp;
        for (const auto view : { SeqView::Orbit, SeqView::Dive, SeqView::Ahead })
        {
            where = juce::String (seqViewName ((int) view)) + ", mode " + juce::String ((int) mode);
            for (auto& s : p.acts[0].steps) s = {};
            ed->setSeqView (view); ed->timerCallback(); v.settle();
            p.dragDrum = p.dragPitched = (int) DragValue::Level;
            check (v.isVisible() && ! grid.isVisible(), "takes the grid's place");
            const int pitch = drum ? p.acts[0].drum.lanes[1].midiNote : rawSemitoneForRow (p.acts[0].scale, p.acts[0].key, scaleDegreesPerOctave (p.acts[0].scale) * 4 + 3, 0);
            const int lanes = (int) p.acts[0].drum.lanes.size();
            auto at = [&] (int step) { return view == SeqView::Orbit ? v.placeOnRing (drum ? lanes - 2 : arp ? 1 : 2, step) : v.pointFor (step, drum ? 1 : pitch); };
            for (auto& s : p.acts[0].steps) s = {};
            v.settle();
            click (at (4));
            check (total() == 1 && p.acts[0].steps[4].notes.size() == 1, "a click puts a note in");
            if (p.acts[0].steps[4].notes.empty()) continue;
            if (view != SeqView::Orbit || drum) check (p.acts[0].steps[4].notes[0].pitch == pitch, "where it was clicked");
            check (grid.getFocus().step == 4 && grid.getFocus().noteIdx == 0, "and selects it");
            const float vel = p.acts[0].steps[4].notes[0].velocity;
            drag (at (4), 0, 40, left);
            check (total() == 1 && p.acts[0].steps[4].notes[0].velocity < vel - 0.05f, "dragging down makes it quieter");
            undo();
            check (total() == 1 && p.acts[0].steps[4].notes[0].velocity == vel, "one undo step");
            p.dragDrum = p.dragPitched = (int) DragValue::Repeats;
            drag (at (4), 0, -38, left);
            check (noteRepeats (mode, p.acts[0].steps[4], p.acts[0].steps[4].notes[0]) == 3, "repeats");
            shoot(); undo();
            p.dragDrum = p.dragPitched = (int) DragValue::Chance;
            drag (at (4), 0, 70, left);
            check (std::abs (p.acts[0].steps[4].notes[0].probability - 0.5f) < 0.06f, "chance");
            shoot(); undo();
            if (! drum && ! arp)
            {
                p.dragPitched = (int) DragValue::Pitch;
                const int was = p.acts[0].steps[4].notes[0].pitch;
                if (view == SeqView::Orbit) { check (true, ""); drag (v.placeOnRing (1, 0), 0, -40, left); }
                else drag (at (4), 0, -45, left);
                check (total() == 1 && p.acts[0].steps[4].notes[0].pitch > was, "pitch");
                undo();
                check (p.acts[0].steps[4].notes[0].pitch == was, "and back");
            }
            p.dragDrum = p.dragPitched = (int) DragValue::Level;
            drag (at (4), 0, 0, shift);
            check (total() == 1, "Shift-click only selects");
            click (at (4));
            check (total() == 0, "a click takes it out again");
            undo();
            check (total() == 1, "and undo brings it back");
            click (at (9));
            check (total() == 2, "a second one");
            shoot();
        }
    }

    // --- Orbit: loop lengths, the arp's keys ---
    where = "Orbit";
    ed->setSeqView (SeqView::Orbit);
    auto findHit = [&] (int fromX, int toX, const std::function<bool()>& changed)
    {
        for (int y = 4; y < v.getHeight(); y += 8)
            for (int x = fromX; x < toX; x += 8)
            {
                click ({ (float) x, (float) y });
                if (changed()) return true;
            }
        return false;
    };
    {
        for (auto& s : p.acts[0].steps) s = {};
        const int before = (int) p.acts[0].arp.pattern; juce::ignoreUnused (before);
        click (v.placeOnRing (1, 0)); v.settle();
        const int key = p.acts[0].steps[0].notes.empty() ? 60 : p.acts[0].steps[0].notes[0].pitch;
        check (isArpKey (p.acts[0], key), "a trigger's note is a key");
        click (v.placeOnRing (0, 2)); click (v.placeOnRing (0, 4));
        check (arpKeys (p.acts[0]).size() >= 3, "clicking keys puts them in the arp");
        const auto n = arpKeys (p.acts[0]).size();
        click (v.placeOnRing (0, 4));
        check (arpKeys (p.acts[0]).size() == n - 1, "and takes them out");
        click (v.placeOnRing (0, 2)); 
        shoot();
    }
    proc->setActMode (0, Mode::Drum); ed->setSnapshotMode (Mode::Drum); ed->timerCallback(); v.settle();
    {
        auto lengths = [&] { int n = 0; for (const auto& l : p.acts[0].drum.lanes) n += laneLength (p.acts[0], l); return n; };
        const int was = lengths();
        check (findHit (120, 150, [&] { return lengths() != was; }) || findHit (150, 220, [&] { return lengths() != was; }), "the - and + change a drum's length");
        undo();
        check (lengths() == was, "undone");
    }

    // --- Dive: in and out ---
    where = "Dive";
    ed->setSeqView (SeqView::Dive); v.settle();
    check (v.getDepth() == 2, "opens on the Act");
    check (ed->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey), nullptr) && v.getDepth() == 1, "Escape goes out");
    v.settle(); shoot();
    click (v.getLocalBounds().toFloat().getCentre());
    check (v.getDepth() == 2, "a click goes in");
    v.goOut(); v.goOut(); v.settle(); shoot();
    check (v.getDepth() == 0 && ! v.goOut(), "the top is the top");
    click (v.getLocalBounds().toFloat().getCentre());
    check (v.getDepth() == 1, "and in again");
    v.setDepth (3); v.settle(); shoot();

    // --- What the project keeps, and undo leaves alone ---
    where = "views";
    ed->setSeqView (SeqView::Ahead);
    ed->setDragValue (DragValue::Shape);
    juce::MemoryBlock mb; proc->getStateInformation (mb);
    auto other = std::make_unique<GridTheoryProcessor>();
    other->setStateInformation (mb.getData(), (int) mb.getSize());
    check (other->getProject().seqView == (int) SeqView::Ahead && other->getProject().dragDrum == (int) DragValue::Shape, "the view is saved");
    undo();
    check (v.getView() == SeqView::Ahead && ed->buildDragMenu().getNumItems() > 3, "undo leaves the view alone");
    ed->setModPageVisible (true); check (! v.isVisible() && ! grid.isVisible(), "the LFO page covers it");
    ed->setModPageVisible (false); check (v.isVisible() && ! grid.isVisible(), "and gives it back");
    ed->setSeqView (SeqView::Grid); check (grid.isVisible() && ! v.isVisible(), "back to the grid");

    // --- From the pads ---
    where = "pads";
    {
        auto& hub = proc->getControllers();
        auto& surface = const_cast<launchpad::Surface&> (hub.getSurface());
        hub.setVirtualActive (true);
        auto tap = [&] (int row, int col)
        {
            hub.virtualPad (launchpad::padId (row, col), true, 0.8f); hub.virtualPad (launchpad::padId (row, col), false, 0.0f);
            ed->renderPadsForSnapshot(); ed->timerCallback();
        };
        surface.setView (launchpad::View::Acts); ed->renderPadsForSnapshot();
        tap (2, 3);
        check (p.seqView == (int) SeqView::Orbit && v.isVisible() && v.getView() == SeqView::Orbit, "ACTS picks the view");
        tap (2, 2);
        check (p.seqView == 0 && grid.isVisible(), "and goes back");
        proc->setActMode (0, Mode::Arp); ed->setSnapshotMode (Mode::Arp); ed->timerCallback();
        for (auto& s : p.acts[0].steps) s = {};
        p.acts[0].arp.extraKeys = {};
        Note n; n.pitch = 60; p.acts[0].steps[0].notes = { n };
        surface.setView (launchpad::View::Note); ed->renderPadsForSnapshot();
        tap (0, (int) launchpad::NoteParam::Slide);
        tap (4, 2); tap (4, 4);
        check (arpKeys (p.acts[0]).size() == 3, "NOTE > KEYS puts keys in the arp");
        tap (4, 2);
        check (arpKeys (p.acts[0]).size() == 2, "and takes them out");
        undo();
        check (arpKeys (p.acts[0]).size() == 3, "one undo each");
        hub.setVirtualActive (false);
        proc->setActMode (0, Mode::Drum); ed->setSnapshotMode (Mode::Drum);
    }

    // --- No window too small ---
    ed->setSize (820, 560);
    for (int i = 0; i < kNumSeqViews; ++i) for (int d = 0; d < 4; ++d) { ed->setSeqView ((SeqView) i); v.setDepth (d); v.settle(); shoot(); }
    std::printf (bad == 0 ? "views: all ok (%d checks)\n" : "views: %d failed\n", bad == 0 ? done : bad);
    return bad == 0 ? 0 : 1;
}

int runClicks()
{
    int bad = 0;
    auto check = [&] (bool ok, const char* what) { if (! ok) { ++bad; std::printf ("FAIL: %s\n", what); } };

    auto proc = std::make_unique<GridTheoryProcessor>();
    auto& p = proc->getProject();
    proc->setActMode (0, Mode::Poly);
    p.acts[0].length = 16;
    p.chordAssistOn = false;
    p.dragPitched = (int) DragValue::Level;
    ui::setClickSelects (true, false);
    std::unique_ptr<GridTheoryEditor> ed (dynamic_cast<GridTheoryEditor*> (proc->createEditor()));
    ed->setSize (1020, 700);
    ed->setSnapshotMode (Mode::Poly);
    auto& grid = ed->gridForSnapshot();

    auto event = [&] (juce::Point<float> at, juce::Point<float> down, int clicks, juce::ModifierKeys mods, bool dragged)
    {
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                 &grid, &grid, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), clicks, dragged);
    };
    const juce::ModifierKeys left (juce::ModifierKeys::leftButtonModifier), alt (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier),
                             cmd (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier);
    auto drag = [&] (juce::Point<float> a, juce::Point<float> b, juce::ModifierKeys m, int clicks = 1)
    {
        grid.mouseDown (event (a, a, clicks, m, false));
        if (a != b)
            for (int i = 1; i <= 8; ++i) grid.mouseDrag (event (a + (b - a) * ((float) i / 8.0f), a, clicks, m, true));
        grid.mouseUp (event (b, a, clicks, m, a != b));
    };
    auto click = [&] (int col, int row, int clicks = 1) { const auto c = grid.cellCentre (col, row); drag (c, c, left, clicks); };
    auto key   = [&] (int code, int mods = 0) { return ed->keyPressed (juce::KeyPress (code, juce::ModifierKeys (mods), 0), nullptr); };
    auto notes = [&] (int s) -> std::vector<Note>& { return p.acts[0].steps[(size_t) s].notes; };
    auto undo  = [&] { key ('Z', juce::ModifierKeys::commandModifier); };
    const int del = juce::KeyPress::deleteKey, back = juce::KeyPress::backspaceKey;

    // --- Placing, selecting, deleting ---
    click (2, 4);
    check (notes (2).size() == 1 && grid.getFocus().noteIdx == 0, "a click on an empty cell places a note and selects it");
    click (2, 4, 2);
    check (notes (2).size() == 1, "double-clicking an empty cell leaves one note");
    click (4, 4);
    click (2, 4);
    check (notes (2).size() == 1 && grid.getFocus().step == 2, "a click on a note selects it");
    {
        while (proc->canUndo()) undo();
        check (notes (2).empty(), "undo to the start");
        click (2, 4);
        const auto c = grid.cellCentre (2, 4);
        click (2, 4);
        undo();
        check (notes (2).empty(), "selecting takes no undo step");
        click (2, 4);
        const float v = notes (2)[0].velocity, g = notes (2)[0].gate;
        drag (c, c.translated (0, 40), left);
        check (notes (2)[0].velocity < v - 0.05f && notes (2)[0].gate == g, "dragging a note down lowers its velocity only");
        undo();
        check (notes (2)[0].velocity == v, "a velocity drag is one undo step");
        // What a drag changes is a choice.
        const int was = notes (2)[0].pitch;
        p.dragPitched = (int) DragValue::Pitch;
        drag (c, c.translated (0, -45), left);
        check (notes (2).size() == 1 && notes (2)[0].pitch > was && notes (2)[0].velocity == v, "or its pitch");
        undo();
        p.dragPitched = (int) DragValue::Repeats;
        drag (c, c.translated (0, -38), left);
        check (noteRepeats (Mode::Poly, p.acts[0].steps[2], notes (2)[0]) == 3, "or its repeats");
        undo();
        p.dragPitched = (int) DragValue::Chance;
        drag (c, c.translated (0, 70), left);
        check (std::abs (notes (2)[0].probability - 0.5f) < 0.06f, "or its chance");
        undo();
        p.dragPitched = (int) DragValue::Level;
    }
    click (2, 4);
    click (2, 4, 2);
    check (notes (2).empty(), "double-click deletes");
    undo();
    check (notes (2).size() == 1, "and can be undone");

    click (2, 6);
    check (notes (2).size() == 2, "a second note on the step");
    check (key (back) && notes (2).size() == 1, "Delete removes the selected note only");
    check (key (del) && notes (2).size() == 1, "pressed again it is swallowed and takes nothing more");
    click (2, 4); key (juce::KeyPress::escapeKey); key (del);
    check (notes (2).size() == 1, "Escape deselects");

    click (3, 4); click (5, 4); click (9, 4);
    drag (grid.cellCentre (2, 5), grid.cellCentre (5, 5), cmd);
    key (del);
    check (notes (2).empty() && notes (3).empty() && notes (5).empty() && notes (9).size() == 1, "Delete clears the selected steps");
    undo();
    check (notes (2).size() == 1 && notes (5).size() == 1, "in one undo step");
    grid.setFocus (5, -1); key (back);
    check (notes (5).empty() && notes (3).size() == 1, "Delete on a selected step clears it");
    click (3, 4); undo(); key (del);
    check (notes (9).size() == 1, "nothing is deleted once the selected note has gone");

    // --- Erase, inspector ---
    key ('E');
    check (grid.isEraserArmed(), "E arms the eraser");
    notes (3).clear(); notes (3).push_back ({});
    ed->timerCallback();
    check (! grid.isEraserArmed(), "and it lets go when the key is up");
    click (9, 4); key (juce::KeyPress::returnKey);
    check (ed->isInspectorVisible(), "Return opens the Inspector");
    key (juce::KeyPress::returnKey);
    check (! ed->isInspectorVisible(), "and closes it");

    // --- The old behaviour, as a setting ---
    ui::setClickSelects (false, false);
    click (9, 4);
    check (notes (9).empty(), "by default a click removes the note");
    {
        click (9, 4);
        check (notes (9).size() == 1, "and a click puts one there");
        const auto c = grid.cellCentre (9, 4);
        const float v = notes (9)[0].velocity;
        drag (c, c.translated (0, 40), left);
        check (notes (9).size() == 1 && notes (9)[0].velocity < v - 0.05f && grid.getFocus().step == 9, "dragging it changes and selects it instead");
        drag (c, c.translated (12, 1), left);
        check (notes (9).size() == 1, "a sideways slip leaves it alone");
        const auto end = c.translated (0.5f * (float) grid.columnWidthForTest() - 4.0f, 0);
        drag (end, end.translated (2.0f * (float) grid.columnWidthForTest(), 0), left);
        check (notes (9).size() == 1 && notes (9)[0].lengthSteps == 3, "dragging its end makes it longer");
        click (11, 4);
        check (notes (9).empty() && notes (11).empty(), "a click anywhere on a long note removes it");
        undo();
        check (notes (9).size() == 1 && notes (9)[0].lengthSteps == 3, "and undo brings it back");
        drag (c, c, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier));
        check (notes (9).size() == 1 && grid.getFocus().step == 9, "Shift-click selects");
        p.chordAssistOn = true;
        click (13, 6); check (notes (13).size() >= 3, "a chord goes in");
        click (13, 6); check (notes (13).empty(), "and comes out in one click");
        p.chordAssistOn = false;
        click (9, 4);
    }
    ui::setClickSelects (true, false);

    // --- Chord assist ---
    p.chordAssistOn = true;
    click (12, 6);
    const auto stack = notes (12).size();
    check (stack >= 3, "chord assist stamps a chord");
    click (12, 6);
    check (notes (12).size() == stack, "clicking it again keeps it");
    click (12, 6, 2);
    check (notes (12).empty(), "double-click takes the whole chord");
    p.chordAssistOn = false;

    // --- Every item of the step menu, in every mode ---
    // Pick it, build the menu again, and it must be the ticked one. Items that
    // switch a tick off, or clear things, only have to work.
    int picked = 0;
    for (const auto mode : { Mode::Mono, Mode::Poly, Mode::Drum, Mode::Arp })
    {
        auto act = std::make_unique<Act>();
        act->mode = mode; act->length = 16;
        for (const auto& [name, note] : { std::pair { "Kick", 36 }, { "Snare", 38 }, { "Hat", 42 } })
        { DrumLane l; l.name = name; l.midiNote = note; act->drum.lanes.push_back (l); }
        GridStep start;
        Note a, b; a.pitch = mode == Mode::Drum ? 36 : 60; b.pitch = mode == Mode::Drum ? 38 : 64;
        start.notes = { a, b };
        start.ratchetCount = 2;
        start.trig.type = TrigConditionType::Once;
        // Something in every group, so that no submenu is disabled.
        start.pLocks = { { plock_id::orn, 1.0f }, { plock_id::shape, 1.0f }, { plock_id::accVel, 0.07f }, { plock_id::velocity, 0.33f } };
        using Path = juce::Array<int>;
        auto build = [&] { return buildStepMenu (*act, 2, a.pitch, [&] (StepEdit e) { e (act->steps[2]); }, a.pitch); };
        std::vector<Path> all;
        act->steps[2] = start;
        walkMenu (build(), {}, [&] (const juce::PopupMenu::Item&, const Path& at) { all.push_back (at); });
        for (const auto& at : all)
        {
            act->steps[2] = start;
            juce::String name;
            bool wasTicked = false, isTicked = false;
            walkMenu (build(), {}, [&] (const juce::PopupMenu::Item& item, const Path& x)
            { if (x == at) { name = item.text; wasTicked = item.isTicked; const auto act2 = item.action; act2(); } });
            walkMenu (build(), {}, [&] (const juce::PopupMenu::Item& item, const Path& x) { if (x == at) isTicked = item.isTicked; });
            const bool clears = name.startsWith ("Clear") || name == "Off" || name == "None" || name == "Nothing" || name == "Just this note" || name == "(off)" || name.startsWith ("Every drum on this step:");
            ++picked;
            if (! clears && ! wasTicked && ! isTicked)
                check (false, ("menu item takes effect: mode " + juce::String ((int) mode) + " " + name).toRawUTF8());
            check (describeStep (*act, 2, act->steps[2].notes.empty() ? -1 : 0).isNotEmpty(), "and can be described");
        }
        if (mode == Mode::Poly)     // chords swap for one another; a melody note stays
        {
            Note tune = a; tune.pitch = 81;
            act->steps[2] = GridStep(); act->steps[2].notes = { tune };
            auto choose = [&] (const char* t)
            {
                bool done = false;
                walkMenu (build(), {}, [&] (const juce::PopupMenu::Item& item, const Path&)
                { if (! done && item.text.startsWith (t)) { done = true; const auto f = item.action; f(); } });
                std::vector<int> v; for (const auto& n : act->steps[2].notes) v.push_back (n.pitch);
                std::sort (v.begin(), v.end());
                return v;
            };
            check (choose ("Minor 7th") == std::vector<int> { 60, 63, 67, 70, 81 }, "right-click adds a chord");
            check (choose ("Major  ") == std::vector<int> { 60, 64, 67, 81 } || act->scale == Scale::Major, "another one replaces it");
            check (choose ("Just this note") == std::vector<int> { 60, 81 }, "and back to the note");
        }
        // Clearing the locks keeps the step's other features.
        act->steps[2] = start;
        walkMenu (build(), {}, [&] (const juce::PopupMenu::Item& item, const Path&) { if (item.text == "Clear all") { const auto f = item.action; f(); } });
        check (act->steps[2].pLocks.size() == 3, "clearing the locks keeps ornaments, shapes and build-ups");
    }
    std::printf ("menu items picked: %d\n", picked);

    // --- MIDI out and in ---
    {
        auto noteCount = [&] (int act) { int n = 0; for (const auto& s : p.acts[(size_t) act].steps) n += (int) s.notes.size(); return n; };
        auto put = [&] (int act, int steps)
        {
            auto& a = p.acts[(size_t) act];
            for (auto& s : a.steps) s = GridStep();
            a.length = steps;
            for (int s = 0; s < steps; s += 2) { Note n; n.pitch = 60 + s % 12; n.gate = 0.5f; a.steps[(size_t) s].notes = { n }; }
        };
        while (proc->canUndo()) undo();
        auto before = std::make_unique<Project> (p);
        put (0, 16); put (1, 0); put (2, 0); put (3, 0); p.acts[1].length = p.acts[2].length = p.acts[3].length = 16;
        p.acts[0].steps[2].trig.type = TrigConditionType::Ratio; p.acts[0].steps[2].trig.ratioN = 1; p.acts[0].steps[2].trig.ratioM = 2;
        const auto drawn = ed->dragFileForTest (0, 1);
        Take t;
        check (takeFromMidiFile (drawn, {}, t) && notesOf (t).size() == 8, "dragging gives the Act as drawn");
        const auto heard = ed->dragFileForTest (1, 4);
        check (takeFromMidiFile (heard, {}, t) && notesOf (t).size() == 30 && std::abs (t.length - 16.0) < 0.001, "or as heard, conditions and all");
        check (! ed->dragFileForTest (2, 4).existsAsFile() && grid.getMessage() == "Nothing played yet", "nothing played: it says so");

        // Dropped on the grid: into the open Act, in one undo step.
        const auto mid = ed->getLocalPoint (&grid, grid.getLocalBounds().getCentre());
        check (ed->isInterestedInFileDrag ({ drawn.getFullPathName() }) && ! ed->isInterestedInFileDrag ({ "/x/y.wav" }), "takes MIDI files only");
        ed->fileDragMove ({ drawn.getFullPathName() }, mid.x, mid.y);
        check (grid.getMessage() == "Drop into " + p.acts[0].name, "says where it will go");
        put (0, 4);
        ed->filesDropped ({ drawn.getFullPathName() }, mid.x, mid.y);
        check (noteCount (0) == 8 && p.acts[0].length == 16, "a dropped file fills the open Act");
        check (! grid.getMessage().startsWith ("Drop"), "and the hint goes");
        undo();
        check (noteCount (0) == 2 && p.acts[0].length == 4, "one undo takes it out");
        // On an Act's letter: into that Act.
        juce::Point<int> chip;
        for (int y = 0; y < ed->getHeight() && chip.isOrigin(); y += 4)
            for (int x = 0; x < 120 && chip.isOrigin(); x += 4)
            {
                ed->fileDragMove ({}, x, y);
                if (grid.getMessage() == "Drop into " + p.acts[2].name) chip = { x, y };
            }
        check (! chip.isOrigin(), "Act letters take files");
        ed->filesDropped ({ drawn.getFullPathName() }, chip.x, chip.y);
        check (noteCount (2) == 8 && noteCount (0) == 2, "into the Act it was dropped on");
        ed->importForTest (t, 0, 1);
        check (p.acts[0].length == 64 && noteCount (0) == 30, "four passes as heard, as steps");

        // What just played, kept in another Act.
        put (0, 16);
        juce::AudioBuffer<float> audio (2, 512);
        juce::MidiBuffer midi;
        struct Head : juce::AudioPlayHead
        {
            double ppq = 0; bool playing = true;
            juce::Optional<PositionInfo> getPosition() const override
            { PositionInfo i; i.setIsPlaying (playing); i.setPpqPosition (ppq); i.setBpm (120.0); i.setTimeSignature (TimeSignature { 4, 4 }); return i; }
        } head;
        proc->setPlayHead (&head);
        proc->prepareToPlay (44100.0, 512);
        for (int b = 0; b < 44100 * 9 / 512; ++b) { midi.clear(); proc->processBlock (audio, midi); head.ppq += 512.0 / 22050.0; }
        proc->setPlayHead (nullptr);
        ed->keepLastBarsForTest (2, 3);
        check (noteCount (3) == 16 && p.acts[3].length == 32 && noteCount (0) == 8, "the last two bars, in Act D");
        check (grid.getMessage() == "Last 2 bars kept in " + p.acts[3].name, "and it says so");
        check (takeFromMidiFile (ed->dragFileForTest (2, 4), {}, t) && notesOf (t).size() == 32, "or dragged out");
        head.playing = false;
        proc->setPlayHead (&head);
        midi.clear(); proc->processBlock (audio, midi);       // stopped again
        proc->setPlayHead (nullptr);
        ed->dragFileForTest (0, 1);
        while (proc->canUndo()) undo();
        p = *before;
        ed->refreshForTest();
    }

    // --- Develop: Keep, and holding a few steps ---
    {
        while (proc->canUndo()) undo();
        auto& act = p.acts[0];
        for (auto& st : act.steps) st = {};
        Note n; n.pitch = 60; act.steps[0].notes = { n };
        act.motion.turn = 2; act.passBase = 1;
        ed->showDevelopForSnapshot (false);
        ed->keepForTest();
        check (act.steps[0].notes.empty() && act.steps[2].notes.size() == 1 && act.motion.turn == 0, "Keep writes what is heard and settles");
        undo();
        check (act.steps[0].notes.size() == 1 && act.motion.turn == 2 && ! proc->canUndo(), "in one undo step");
        act.passBase = 0; act.motion = {};
        key ('L');
        check (act.holdFrom == 0 && act.holdLen == 4, "L holds the beat");
        ed->timerCallback();
        check (act.holdLen == 0, "until the key is up");
        drag (grid.cellCentre (2, 5), grid.cellCentre (4, 5), cmd);
        key ('L');
        check (act.holdFrom == 2 && act.holdLen == 3, "or the selected steps");
        ed->timerCallback();
        key (juce::KeyPress::escapeKey);
        act.steps[0].notes.clear();
        ed->showDevelopForSnapshot (false);       // closes it
    }

    // --- Pins, tapping, continuing, and the engines with their own windows ---
    {
        auto& act = p.acts[0];
        auto put = [&] (int s, int pitch) { Note n; n.pitch = pitch; act.steps[(size_t) s].notes = { n }; };
        auto clean = [&] { for (auto& st : act.steps) st = {}; };
        clean(); put (2, 60); put (5, 64);
        while (proc->canUndo()) undo();
        grid.setFocus (2, 0); key ('P');
        check (notes (2)[0].pinned && ! notes (5)[0].pinned, "P pins the selected note");
        undo();
        check (! notes (2)[0].pinned && ! proc->canUndo(), "in one undo step");
        drag (grid.cellCentre (2, 5), grid.cellCentre (5, 5), cmd); key ('P');
        check (notes (2)[0].pinned && notes (5)[0].pinned, "or every note in the selected steps");
        key ('P');
        check (! notes (2)[0].pinned, "and again to let go");
        key (juce::KeyPress::escapeKey);

        while (proc->canUndo()) undo();
        clean(); put (0, 60); put (4, 62); put (8, 64);
        const double step = 240000.0 / proc->getSequencer().getLastKnownBpm() / act.seqRateDivision;
        key ('T');
        check (grid.getMessage().startsWith ("Tap the rhythm") && proc->getSequencer().isRecordArmed(), "T listens for taps");
        key ('T');                                  // still held: not a tap
        ed->timerCallback();
        key ('T'); key ('T');                       // a held key repeats: one tap
        ed->timerCallback();
        juce::Thread::sleep ((int) (3 * step)); key ('T');
        ed->timerCallback();
        key (juce::KeyPress::returnKey);
        check (notes (0).size() == 1 && notes (3).size() == 1 && notes (3)[0].pitch == 62 && notes (4).empty() && notes (8).empty(), "a tapped rhythm with the old pitches");
        check (! proc->getSequencer().isRecordArmed() && grid.getMessage().isEmpty(), "and then it stops listening");
        undo();
        check (notes (8).size() == 1 && ! proc->canUndo(), "one undo step");
        key ('T'); ed->timerCallback(); key ('T'); key (juce::KeyPress::escapeKey);
        check (notes (8).size() == 1 && ! proc->canUndo() && ! proc->getSequencer().isRecordArmed(), "Escape forgets it");
        key ('T'); ed->timerCallback(); key ('T'); key ('1'); ed->timerCallback();
        check (! proc->getSequencer().isRecordArmed(), "changing mode ends it");
        key ('2'); clean(); put (0, 60); put (4, 62); put (8, 64);
        while (proc->canUndo()) proc->undo();
        clean(); put (0, 60); put (4, 62); put (8, 64);

        // New pitches, from MIDI, through the processor.
        proc->setPlayConfigDetails (0, 2, 44100.0, 256);
        proc->prepareToPlay (44100.0, 256);
        juce::AudioBuffer<float> audio (2, 256);
        auto play = [&] (std::initializer_list<int> pitches)
        {
            for (bool on : { true, false })
            {
                juce::MidiBuffer m;
                for (int q : pitches) m.addEvent (on ? juce::MidiMessage::noteOn (1, q, 0.7f) : juce::MidiMessage::noteOff (1, q), 0);
                proc->processBlock (audio, m);
                m.clear(); proc->processBlock (audio, m);
                ed->timerCallback();
            }
        };
        ed->tapForTest (true);
        check (grid.getMessage().startsWith ("Play 3 new"), "how many it wants");
        play ({ 72 }); juce::Thread::sleep (80);
        play ({ 74, 77 }); juce::Thread::sleep (80);
        play ({ 79 }); juce::Thread::sleep (110);
        ed->timerCallback();
        check (notes (0).size() == 1 && notes (0)[0].pitch == 72 && notes (4).size() == 2 && notes (8)[0].pitch == 79 && ! proc->getSequencer().isRecordArmed(), "new pitches over the same rhythm");
        undo();
        check (notes (0)[0].pitch == 60, "undone");

        while (proc->canUndo()) undo();
        ed->continueForTest (4);
        check (act.length == 64 && act.pageCount == 4 && ! notes (48).empty(), "Continue: four times as long");
        undo();
        check (act.length == 16 && ! proc->canUndo(), "one undo step");

        // Shapes: turning one in its window moves the notes, as one take.
        key ('3');
        clean();
        act.gen.drumEngine = kEngineShapes;
        while (proc->canUndo()) proc->undo();
        key ('3'); clean(); act.gen.drumEngine = kEngineShapes;
        ed->showDocksForSnapshot (true, false, false);
        auto g = act.gen;
        ShapesEditor window (g, { "Kick", "Snare", "Hat" }, 16);
        int changes = 0; GenSettings got;
        window.onChange = [&] (const GenSettings& x) { ++changes; got = x; ed->genPanelForTest().onChange (x); };
        const auto a = window.cornerForTest (0, 0).toFloat(), b = window.cornerForTest (0, 1).toFloat();
        auto ev = [&] (juce::Point<float> at, juce::Point<float> down)
        { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, left, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &window, &window, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1, true); };
        window.mouseDown (ev (a, a));
        window.mouseDrag (ev ({ (a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f }, a));
        window.mouseUp (ev (b, a));
        check (changes == 1 && got.shapes[0].turn == 2, "dragging a corner turns its shape");
        ed->showDocksForSnapshot (true, false, false);       // closes it
        clean(); act.gen = {};
        key ('2');
        clean();
        while (proc->canUndo()) proc->undo();
        proc->setActMode (0, Mode::Poly);
        act.length = 16; clean();
        ed->refreshForTest();
        while (proc->canUndo()) proc->undo();
    }

    // --- Making a step longer, and menu edits ---
    {
        auto length = [&] (int s) { for (const auto& l : p.acts[0].steps[(size_t) s].pLocks) if (l.paramID == plock_id::ticks) return (int) l.value; return 1; };
        while (proc->canUndo()) undo();
        const float cw = (float) grid.columnWidthForTest();
        const auto edge = grid.stepEdgePoint (3);
        drag (edge, edge.translated (2.0f * cw, 0), left);
        check (length (3) == 3, "dragging a column's edge two columns right makes the step three long");
        drag (edge, edge.translated (-cw, 0), left);
        check (length (3) == 2, "and back");
        undo();
        check (length (3) == 3, "one drag, one undo");
        undo();
        check (length (3) == 1 && ! proc->canUndo(), "undone completely");
        const auto last = grid.stepEdgePoint (15);
        drag (last, last.translated (20.0f * cw, 0), left);
        check (length (15) == 8, "eight steps at most, on the last column too");
        undo();

        auto edit = grid.stepEditorFor (4);
        edit ([] (GridStep& s) { s.pLocks.push_back ({ plock_id::orn, 1.0f }); });
        check (p.acts[0].steps[4].pLocks.size() == 1, "a menu edit");
        undo();
        check (p.acts[0].steps[4].pLocks.empty(), "can be undone");
        grid.setCurrentActIndex (1);
        edit ([] (GridStep& s) { s.muted = true; });
        check (! p.acts[0].steps[4].muted && ! p.acts[1].steps[4].muted, "a menu left open does nothing once another Act is showing");
        grid.setCurrentActIndex (0);
    }

    // --- Value strip ---
    for (int s = 0; s < 16; ++s) { p.acts[0].steps[(size_t) s] = {}; if (s % 2 == 0) { Note n; n.pitch = 60; notes (s) = { n }; } }
    grid.setValueStripVisible (true);
    auto tab = [&] (NoteParam t) { const auto c = grid.stripTabCentre ((int) t); drag (c, c, left); return grid.getStripTab() == (int) t; };
    check (tab (NoteParam::Velocity), "VEL tab");
    drag (grid.stripPoint (0, 0.1f), grid.stripPoint (14, 0.95f), left);
    check (notes (0)[0].velocity < 0.2f && notes (14)[0].velocity > 0.85f && notes (6)[0].velocity > notes (4)[0].velocity, "drawing a velocity ramp");
    check (notes (1).empty(), "empty steps stay empty");
    undo();
    check (notes (0)[0].velocity == Note{}.velocity && notes (14)[0].velocity == Note{}.velocity, "one stroke, one undo");
    check (tab (NoteParam::Chance), "CHANCE tab");
    drag (grid.stripPoint (2, 0.5f), grid.stripPoint (2, 0.5f), left);
    check (std::abs (notes (2)[0].probability - 0.5f) < 0.03f, "chance at half height is 50%");
    drag (grid.stripPoint (2, 0.5f), grid.stripPoint (2, 0.5f), alt);
    check (notes (2)[0].probability == 1.0f, "Alt puts it back");
    check (tab (NoteParam::Nudge), "NUDGE tab");
    drag (grid.stripPoint (4, 1.0f), grid.stripPoint (4, 1.0f), left);
    check (std::abs (p.acts[0].steps[4].timingNudge - 0.5f) < 0.02f, "nudge late");
    check (tab (NoteParam::Ratchet), "RATCHET tab");
    drag (grid.stripPoint (4, 0.99f), grid.stripPoint (4, 0.99f), left);
    check (p.acts[0].steps[4].ratchetCount == 8, "ratchet 8 at the top");
    check (tab (NoteParam::Mute), "MUTE tab");
    drag (grid.stripPoint (0, 0.5f), grid.stripPoint (6, 0.5f), left);
    check (p.acts[0].steps[0].muted && p.acts[0].steps[6].muted, "mute paints across");
    drag (grid.stripPoint (0, 0.5f), grid.stripPoint (0, 0.5f), left);
    check (! p.acts[0].steps[0].muted && p.acts[0].steps[6].muted, "and a click takes one off");
    { const auto c = grid.stripTabCentre ((int) NoteParam::Slide); drag (c, c, left);
      check (grid.getStripTab() == (int) NoteParam::Mute, "SLIDE is Mono only"); }
    { const auto c = grid.stripTabCentre (ActGridComponent::kStripCc); drag (c, c, left);
      drag (grid.stripPoint (0, 0.0f), grid.stripPoint (15, 1.0f), left);
      const auto& cc = p.acts[0].ccLanes[0];
      check (cc.cc >= 0 && cc.values[0] < 10 && cc.values[15] > 117, "CC still draws"); }

    // Drum: one lane at a time.
    proc->setActMode (0, Mode::Drum);
    ed->setSnapshotMode (Mode::Drum);
    const auto& lanes = p.acts[0].drum.lanes;
    for (int l = 0; l < 2; ++l) { Note n; n.pitch = lanes[(size_t) l].midiNote; notes (0).push_back (n); }
    check (tab (NoteParam::Velocity), "VEL tab in Drum");
    grid.setFocus (0, 1);
    drag (grid.stripPoint (0, 0.2f), grid.stripPoint (0, 0.2f), left);
    check (notes (0)[0].velocity == Note{}.velocity && notes (0)[1].velocity < 0.3f, "the strip edits the selected drum only");

    // --- Chords, following and scales ---
    {
        proc->setCurrentActIndex (0); proc->setActMode (0, Mode::Mono); ed->setSnapshotMode (Mode::Mono);
        for (int s = 0; s < 64; ++s) notes (s).clear();
        for (auto& a : p.acts) a.chordFollow = kFollowOff;
        p.chordTrackAct = -1; p.acts[0].length = 16; p.acts[0].seqRateDivision = 16; p.acts[0].key = 0; p.acts[0].scale = Scale::Major;
        Note n; n.pitch = 60; notes (0).push_back (n);
        for (int s = 0; s < 64; ++s) p.acts[1].steps[(size_t) s].notes.clear();
        ed->refreshForTest();
        check (! grid.chordStripShown(), "no chord strip without chords");
        const auto rowsBefore = grid.cellCentre (0, 0);
        auto w = ed->chordsEditorForTest (0);
        auto press = [&] (juce::Component& c, juce::Point<int> at)
        {
            const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(), left, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                      &c, &c, juce::Time::getCurrentTime(), at.toFloat(), juce::Time::getCurrentTime(), 1, false);
            c.mouseDown (e); c.mouseUp (e);
        };
        w->typeForTest ("Am Q");
        check (w->problemForTest().isNotEmpty() && p.chordTrackAct < 0, "nonsense is refused and changes nothing");
        w->typeForTest ("Am F C G");
        const int track = p.chordTrackAct;
        check (w->problemForTest().isEmpty() && track == 1 && p.acts[1].mode == Mode::Poly && chordsIn (p.acts[1]).size() == 4, "typed chords go into the next empty Act");
        check (p.acts[0].chordFollow == kFollowSmooth && notes (0).size() == 1, "and the open Act follows them, its notes untouched");
        check (grid.chordStripShown() && grid.cellCentre (0, 0) != rowsBefore, "the strip is there");
        check (grid.getMessage().contains ("follows"), "and it says where the chords went");
        press (*w, w->slotCentreForTest (1)); press (*w, w->padCentreForTest (4, false));
        check (progressionText (p.acts[1], 4.0) == "Am G C G", "picking a chord replaces the chosen one");
        undo();
        check (progressionText (p.acts[1], 4.0) == "Am F C G", "one undo step");
        w = ed->chordsEditorForTest (4);
        press (*w, w->padCentreForTest (3, true));
        check (chordsIn (p.acts[1]).size() == 5 || grid.getMessage().contains ("room"), "the last slot adds a chord, or says there is no room");
        w.reset();
        while (p.chordTrackAct >= 0 && proc->canUndo()) undo();
        check (p.chordTrackAct == -1 && p.acts[0].chordFollow == kFollowOff && ! grid.chordStripShown(), "undone all the way, the strip goes");

        // An empty song: the first chord picked makes the track.
        w = ed->chordsEditorForTest (0);
        press (*w, w->padCentreForTest (0, false)); press (*w, w->padCentreForTest (3, false));
        check (p.chordTrackAct == 1 && progressionText (p.acts[1], 4.0) == "C F", "chords picked one after another");
        w.reset();
        int asked = -2;
        const auto keep = grid.onChordStrip;
        grid.onChordStrip = [&] (int i) { asked = i; };
        const auto strip = grid.chordStripArea();
        const juce::Point<float> second ((float) strip.getRight() - 40.0f, (float) strip.getCentreY());
        drag (second, second, left);
        grid.onChordStrip = keep;
        check (asked == 1 && notes (15).empty(), "a click on the strip asks for that chord and places no note");

        auto sc = ed->scaleEditorForTest();
        press (*sc, sc->keyCentreForTest (1)); press (*sc, sc->keyCentreForTest (0)); press (*sc, sc->keyCentreForTest (2));
        check (isCustomScale (p.acts[0].scale) && scaleMask (p.acts[0].scale) == (scaleMask (Scale::Major) ^ 0b110), "a scale made on the keyboard, the key note kept");
        undo();
        check (p.acts[0].scale == Scale::Major, "one undo step per visit");
        sc.reset();
        p.chordTrackAct = -1; p.acts[0].chordFollow = kFollowOff;
        proc->setActMode (0, Mode::Drum); ed->setSnapshotMode (Mode::Drum);
        for (int s = 0; s < 16; ++s) notes (s).clear();
        for (int l = 0; l < 2; ++l) { Note d; d.pitch = p.acts[0].drum.lanes[(size_t) l].midiNote; notes (0).push_back (d); }
        ed->refreshForTest();
    }

    // --- Checkpoint ---
    key ('K');
    check (proc->hasCheckpoint(), "K saves a checkpoint");
    for (int i = 0; i < 40; ++i) { grid.setFocus (0, 0); proc->pushUndoSnapshot(); notes (i % 16).clear(); }
    key ('R');
    check (notes (0).size() == 2, "R returns to it after more edits than undo holds");
    undo();
    check (notes (0).empty(), "and returning can be undone");
    key ('R'); check (notes (0).size() == 2, "and repeated");
    {
        juce::MemoryBlock mb;
        proc->getStateInformation (mb);
        proc->setStateInformation (mb.getData(), (int) mb.getSize());
        check (! proc->hasCheckpoint(), "loading a session drops it");
        check (! proc->returnToCheckpoint(), "and then there is nothing to return to");
    }
    std::printf (bad == 0 ? "clicks: all ok\n" : "clicks: %d failed\n", bad);
    return bad == 0 ? 0 : 1;
}

int runCpu (int copies);   // Cpu.cpp
int runInstances (double seconds);   // Instances.cpp

int main (int argc, char* argv[])
{
    if (argc < 3)
    {
        std::fprintf (stderr, "usage: UISnapshot <out.png> <poly|drum|mod|arp|settings|gen|pads|padsdrum> [theme] [scale]\n");
        return 1;
    }
    const juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    const juce::String scene (argv[2]);
    int         themeIdx = argc > 3 ? juce::String (argv[3]).getIntValue() : 0;
    const float scale    = argc > 4 ? juce::String (argv[4]).getFloatValue() : 2.0f;

    juce::ScopedJuceInitialiser_GUI juceInit;
    ControllerHub::keepSettingsInMemory();
    ui::setTheme (themeIdx);
    ui::setPixelLook (std::getenv ("GT_PIXEL") != nullptr, false);
    ui::setShowNoteGaps (std::getenv ("GT_NOTE_GAPS") != nullptr, false);
    if (const char* n = std::getenv ("GT_STEP_LINES")) ui::setStepLines (juce::String (n).getIntValue(), false);

    if (scene == "clicks") return runClicks();
    if (scene == "views") return runViews();
    if (scene == "arrange") return runArrange();
    if (scene == "tools") return runTools();
    if (scene == "instances") return runInstances (argc > 4 ? juce::String (argv[4]).getDoubleValue() : 8.0);
    if (scene == "cpu") return runCpu (argc > 4 ? juce::String (argv[4]).getIntValue() : 8);

    // Scene "state": no picture. Saves the settings that only the processor
    // knows how to save, loads them into a second instance and compares.
    if (scene == "state")
    {
        auto from = std::make_unique<GridTheoryProcessor>();
        auto to   = std::make_unique<GridTheoryProcessor>();
        from->getProject().noteInput = Project::NoteInput::ChooseAct;
        auto set = [&] (const char* id, float v)
        { auto* q = from->parameters.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
        set ("density", 60.0f); set ("transpose", -5.0f); set ("playAct", 3.0f);
        auto& fa = from->getProject().acts[2];
        fa.ccLanes[1].cc = 74; fa.ccLanes[1].glide = true; fa.ccLanes[1].values[3] = 9;
        fa.steps[5].pLocks = { { plock_id::ticks, 3.0f }, { plock_id::orn, 2.0f }, { plock_id::accVel, -0.1f }, { plock_id::shapeDest, 174.0f } };
        fa.steps[5].trig.type = TrigConditionType::NotPlayed; fa.steps[5].trig.ratioN = -1; fa.steps[5].trig.ratioM = 4;
        fa.motion.drift = 0.4f; fa.motion.driftSeed = 4000000000u; fa.motion.density = -0.25f; fa.motion.turn = -3;
        fa.motion.pathOn = true; fa.motion.path[0] = 7; fa.motion.path[9] = 2;
        fa.motion.rules[2] = { 8, PassAction::FifthUp, PassWhere::Eighth };
        while (fa.drum.lanes.size() < 2) fa.drum.lanes.push_back ({});
        fa.transportMode = TransportMode::RandomPages; fa.drum.lanes[1].turn = 2;
        for (int i = 0; i < 8; ++i) fa.gen.muse[(size_t) i] = (juce::int8) (39 - i);
        fa.gen.museRest = false; fa.gen.melRole = kRoleShapes; fa.gen.drumEngine = kEngineCounters;
        fa.gen.shapes[3] = { 7, 5, 4 }; fa.gen.counters[11] = { 16, 4, 11 }; fa.gen.mapX = 0.25f; fa.gen.mapFill[4] = 0.75f; fa.gen.mapVary = 0.5f;
        fa.scale = scaleForMask (0b000010010011); fa.chordFollow = kFollowPedal;
        from->getProject().blocks[0].cells[1].pLocks = { { plock_id::key, 7.0f }, { plock_id::scale, (float) (int) fa.scale } };
        fa.arp.setExtraKey (3, true); fa.arp.setExtraKey (127, true);
        Note rolls; rolls.pitch = 38; rolls.repeats = 5; fa.steps[9].notes = { Note(), rolls };
        Note pinned; pinned.pinned = true; fa.steps[7].notes = { pinned, Note() };
        auto& fp = from->getProject();
        fp.blocks[1].cells[2].follow = { 3, 5, kFollowAny, 4 };
        fp.song.energyOn = true; fp.song.energySteps = true; fp.song.energy[7] = 85; fp.song.energy[63] = 5;
        fp.scenes[1] = { -0.25f, 0.5f, 0.75f, 1.5f, 0.25f, 0.5f, -2, 1, 5 };
        fp.launch = Project::Launch::PatternEnd; fp.launchCarryOn = true; fp.instrument = "TR-8S";
        set ("scene", 40.0f);
        from->setMidiOutDelayMs (37);
        fa.gen.melLong = 0.25f; fa.gen.melSync = 0.75f; fa.gen.melAccent = 0.125f; fa.gen.melRepeat = 0.375f; fa.gen.melShape = kShapeArch; fa.gen.melNotes = 5; fa.gen.bassMove = 0.875f;
        fa.reverseLive = true; fa.drum.lanes[0].muteQueued = true;
        fa.passBase = 9; fa.holdLen = 3; fa.driftLive = 0.5f;            // of the moment: never saved
        juce::MemoryBlock mb;
        from->getStateInformation (mb);
        to->setStateInformation (mb.getData(), (int) mb.getSize());
        const auto got = to->activeLiveMods().joinIntoString (", ");
        const auto& ta = to->getProject().acts[2];
        const bool motion = ta.motion == fa.motion && ta.transportMode == fa.transportMode && ta.drum.lanes.size() == fa.drum.lanes.size() && ta.drum.lanes[1].turn == 2
                         && ta.passBase == 0 && ta.holdLen == 0 && ta.driftLive == 0.0f && to->getProject().acts[1].motion == ActMotion();
        if (! motion) std::printf ("FAIL: how the Act develops is not saved\n");
        if (ta.arp.extraKeys != fa.arp.extraKeys || to->getProject().acts[1].arp.extraKeys != ArpSettings().extraKeys)
            std::printf ("FAIL: the arp's keys are not saved\n");
        if (ta.steps[9].notes.size() != 2 || ta.steps[9].notes[0].repeats != 0 || ta.steps[9].notes[1].repeats != 5)
            std::printf ("FAIL: a drum's own repeats are not saved\n");
        const auto cell = resolvePLocks (to->getProject().blocks[0].cells[1].pLocks);
        const bool harmony = ta.scale == fa.scale && ta.chordFollow == kFollowPedal && cell.newKey == 7 && (Scale) cell.newScale == fa.scale;
        if (! harmony) std::printf ("FAIL: a scale of your own, following or a key change is not saved\n");
        const auto& tg = ta.gen;
        const bool gen = tg.muse == fa.gen.muse && ! tg.museRest && tg.melRole == kRoleShapes && tg.drumEngine == kEngineCounters
                      && tg.shapes[3].sides == 7 && tg.shapes[3].turn == 5 && tg.shapes[3].lane == 4 && tg.counters[11].count == 16 && tg.counters[11].rule == 4
                      && tg.counters[11].target == 11 && tg.mapX == 0.25f && tg.mapFill[4] == 0.75f && tg.mapVary == 0.5f
                      && ta.steps[7].notes.size() == 2 && ta.steps[7].notes[0].pinned && ! ta.steps[7].notes[1].pinned;
        if (! gen) std::printf ("FAIL: the generator's settings or a pin are not saved\n");
        const auto& tp = to->getProject();
        const auto& tf = tp.blocks[1].cells[2].follow;
        const bool arrange = tf.plays == 3 && tf.then == 5 && tf.orElse == kFollowAny && tf.oneIn == 4 && ! followActive (tp.blocks[1].cells[3].follow)
                          && tp.song.energyOn && tp.song.energySteps && tp.song.energy == fp.song.energy && tp.scenes == fp.scenes
                          && tp.launch == fp.launch && tp.launchCarryOn && tp.instrument == fp.instrument
                          && ! ta.reverseLive && ! ta.drum.lanes[0].muteQueued;
        const bool melody = to->getMidiOutDelayMs() == 37 && tg.melLong == 0.25f && tg.melSync == 0.75f && tg.melAccent == 0.125f && tg.melRepeat == 0.375f
                         && tg.melShape == kShapeArch && tg.melNotes == 5 && tg.bassMove == 0.875f;
        if (! melody) std::printf ("FAIL: the melody sliders or the MIDI delay are not saved\n");
        if (! arrange) std::printf ("FAIL: arranging and performing is not saved\n");
        const bool saved = melody && arrange && motion && gen && harmony && to->getProject().noteInput == Project::NoteInput::ChooseAct && to->getProject().acts[2].ccLanes[1].glide && ! to->getProject().acts[2].ccLanes[0].glide
                        && [&] { const auto& x = fa.steps[5]; const auto& y = to->getProject().acts[2].steps[5];
                                 bool same = x.pLocks.size() == y.pLocks.size() && x.trig.type == y.trig.type && x.trig.ratioN == y.trig.ratioN && x.trig.ratioM == y.trig.ratioM;
                                 for (size_t i = 0; same && i < x.pLocks.size(); ++i)
                                     same = x.pLocks[i].paramID == y.pLocks[i].paramID && std::abs (x.pLocks[i].value - y.pLocks[i].value) < 1.0e-4f;
                                 return same; }()
                        && got == from->activeLiveMods().joinIntoString (", ") && to->activeLiveMods().size() == 4;
        to->resetLiveMods();
        const bool cleared = to->activeLiveMods().isEmpty();
        std::printf ("state: %s | saved %s, cleared %s\n", got.toRawUTF8(), saved ? "ok" : "FAIL", cleared ? "ok" : "FAIL");
        return saved && cleared ? 0 : 1;
    }

    auto proc = std::make_unique<GridTheoryProcessor>();
    {
        auto& p = proc->getProject();
        fillArrangement (p);
        auto& a = p.acts[0];
        if (scene == "drum" || scene == "padsdrum" || scene == "drumvalues" || scene == "performdrum") { proc->setActMode (0, Mode::Drum); fillDrum (a); p.instanceMode = Mode::Drum; }
        else if (scene == "arp")   { fillPoly (a); a.mode = Mode::Arp; p.instanceMode = Mode::Arp; }
        else if (scene == "drumshapes" || scene == "counters" || scene == "map")
        {
            proc->setActMode (0, Mode::Drum); a.length = 16; p.instanceMode = Mode::Drum;
            a.gen.seed = 4;
            a.gen.drumEngine = scene == "map" ? kEngineMap : scene == "counters" ? kEngineCounters : kEngineShapes;
            rollGenSettings (a.gen, a);
            generateAct (a, a.gen, nullptr);
        }
        else if (scene == "muse" || scene == "shapes" || scene == "pins")
        {
            proc->setActMode (0, Mode::Mono); a.length = 16; p.instanceMode = Mode::Mono;
            a.gen.melRole = kRoleMuse; a.gen.melOctave = 5;
            generateAct (a, a.gen, nullptr);
            a.steps[7].notes[0].pinned = a.steps[8].notes[0].pinned = true;
            if (scene == "shapes") { a.gen.melRole = kRoleShapes; a.gen.shapes[2] = { 5, 3, 0 }; a.gen.shapes[3] = { 2, 5, 0 }; generateAct (a, a.gen, nullptr); }
            else if (scene == "pins") a.gen.melRole = kRoleMelody;
        }
        else if (scene == "mono" || scene == "voices" || scene == "stepfx")
        {
            fillMono (a);
            p.instanceMode = Mode::Mono;
            if (scene == "stepfx")
            {
                auto L = [&] (int s, const char* id, float v) { a.steps[(size_t) s].pLocks.push_back ({ id, v }); };
                L (1, plock_id::ticks, 3.0f); L (3, plock_id::skip, 1.0f); L (5, plock_id::skip, 4.0f); L (6, plock_id::orn, 1.0f);
                L (8, plock_id::ticks, 2.0f); a.steps[8].trig.type = TrigConditionType::Played;
                a.steps[10].trig.type = TrigConditionType::NotPlayed; L (12, plock_id::ticks, 2.0f); L (12, plock_id::skip, 2.0f);
            }
            if (scene == "voices")
            {
                a.loops.rhythmLen = 24; a.loops.pitchLen = 5;
                a.canon[0].on = true; a.canon[0].delaySteps = 3; a.canon[0].transpose = 2;
                p.blocks[0].cells[0].pLocks = { { plock_id::degree, 3.0f } };
                p.song.cells[1].pLocks = { { plock_id::degree, 4.0f } };
            }
        }
        else                       { fillPoly (a); p.instanceMode = Mode::Poly; }
    }

    std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
    if (auto* gte = dynamic_cast<GridTheoryEditor*> (ed.get()))
    {
        gte->setSnapshotMode (proc->getProject().acts[0].mode);
        if (std::getenv ("GT_SPLIT") != nullptr) gte->splitCurrentAct();
        if (scene == "mod") gte->setModPageVisible (true);
        if (scene == "settings") gte->showSettingsForSnapshot (3);
        if (scene == "midi")     gte->showSettingsForSnapshot (1);
        if (scene == "presets")  gte->showSettingsForSnapshot (0);
        if (scene == "clock")    gte->showSettingsForSnapshot (2);
        if (scene == "ctrl")     gte->showSettingsForSnapshot (4);
        if (scene == "gen")      gte->showDocksForSnapshot (true, true, false);
        if (scene == "muse" || scene == "shapes" || scene == "pins" || scene == "drumshapes" || scene == "counters" || scene == "map")
        {
            ed->setSize (std::getenv ("GT_SMALL") != nullptr ? 820 : 1020, std::getenv ("GT_SMALL") != nullptr ? 560 : 700);
            gte->showDocksForSnapshot (true, false, false);
            if (scene != "muse" && std::getenv ("GT_CLOSED") == nullptr) gte->genPanelForTest().openExtra();
            if (scene == "pins") gte->timerCallback();
        }
        if (scene.startsWith ("padslinn"))
        {
            ControllerHub::setLinnSize (std::getenv ("GT_LINN200") ? linnstrument::Size::Linn200 : linnstrument::Size::Linn128);
            ControllerHub::setVirtualLinn (true);
        }
        if (scene.startsWith ("pads")) gte->showDocksForSnapshot (false, false, true);
        if (scene.endsWith ("values"))
        {
            // One bar per kind of value: GT_TAB picks the tab.
            auto& grid = gte->gridForSnapshot();
            const char* t = std::getenv ("GT_TAB");
            grid.setStripTab (t != nullptr ? juce::String (t).getIntValue() : 0);
            grid.setValueStripVisible (true);
            grid.setFocus (scene == "values" ? 8 : 4, 0);
        }
        if (scene == "chords" || scene == "chordstrip" || scene == "chordtrack" || scene == "scale")
        {
            // A bassline over typed chords. "chordstrip" has cells in another key.
            ed->setSize (std::getenv ("GT_SMALL") != nullptr ? 820 : 1020, std::getenv ("GT_SMALL") != nullptr ? 560 : 700);
            auto& pr = proc->getProject();
            auto& a = pr.acts[0];
            a.key = 9; a.scale = Scale::NaturalMinor;
            if (scene == "scale") { a.scale = scaleForMask (0b010110011011); gte->refreshForTest(); gte->openScaleForTest(); }
            else
            {
                auto w = gte->chordsEditorForTest (-1);
                w->typeForTest (scene == "chordtrack" ? "Am7 | F G | C/E | Bm7b5 E7 | Am7 | F G | C/E | Bbmaj7" : "Am F C G");
                if (w->problemForTest().isNotEmpty()) std::printf ("FAIL: %s\n", w->problemForTest().toRawUTF8());
                w.reset();
                if (scene != "chordtrack") gte->setFollowForTest (kFollowSmooth);
                if (scene == "chords") gte->gridForSnapshot().onChordStrip (1);
                if (scene == "chordstrip")
                {
                    ActGridComponent::ChordStripNow now; now.ppq = 5.0; now.key.on = true; now.key.fromKey = 9; now.key.toKey = 0;
                    now.key.fromScale = now.key.toScale = Scale::NaturalMinor;
                    gte->gridForSnapshot().setChordStripNow (now);
                }
                if (scene == "chordtrack") { proc->setCurrentActIndex (pr.chordTrackAct); gte->gridForSnapshot().setCurrentActIndex (pr.chordTrackAct); gte->refreshForTest(); }
            }
        }
        if (scene == "voices")   gte->showVoicesForSnapshot();
        if (scene == "performdrum" || scene == "energy")
        {
            auto& pr = proc->getProject();
            pr.scenes[1].density = 0.4f; pr.scenes[1].lanesOff = 5; pr.scenes[1].octave = 1;
            pr.launch = Project::Launch::Bar;
            if (auto* f = proc->parameters.getParameter ("scene")) f->setValueNotifyingHost (scene == "energy" ? 0.0f : 0.7f);
            pr.blocks[0].cells[0].follow = { 2, kFollowOn, kFollowAny, 0 };
            pr.blocks[0].cells[2].follow = { 1, 5, kFollowAny, 3 };
            pr.blocks[0].cells[4].pLocks = { { plock_id::degree, 3.0f } }; pr.blocks[0].cells[4].follow = { 4, kFollowAny, kFollowAny, 0 };
            if (scene == "performdrum") { gte->showPerformForSnapshot(); pr.acts[0].drum.lanes[0].muteQueued = true; }
            else
            {
                pr.song.energyOn = true;
                const int e[] = { 20, 35, 50, 80, 15, 95, 100, 60, 40, 30, 20, 10, 5, 50, 50, 50 };
                for (int i = 0; i < 16; ++i) pr.song.energy[(size_t) i] = (juce::int8) e[i];
            }
            pr.blocks[0].length = 16;
            gte->tickForTest();
        }
        if (scene == "develop" || scene == "path")
        {
            auto& a = proc->getProject().acts[0];
            a.motion.drift = 0.35f; a.motion.density = -0.2f; a.motion.turn = 1;
            a.motion.rules[0] = { 4, PassAction::Backwards, PassWhere::Quarter };
            a.motion.rules[1] = { 8, PassAction::DoubleHits, PassWhere::Eighth };
            if (scene == "path") { a.motion.pathOn = true; for (int i = 0; i < 16; ++i) a.motion.path[(size_t) i] = (juce::int8) (i < 8 ? i : i < 12 ? 8 : 23 - i); }
            gte->showDevelopForSnapshot (scene == "path");
        }
        if (scene == "condmenu" || scene == "chordmenu")   // the list itself, opened over the window
        {
            juce::PopupMenu m;
            if (scene == "chordmenu")
            {
                addChordSubmenu (m, proc->getProject().acts[0], 1, 60, [] (StepEdit) {});
                juce::PopupMenu::MenuItemIterator it (m); it.next();
                m = juce::PopupMenu (*it.getItem().subMenu);
            }
            else { TrigCondition tc; tc.type = TrigConditionType::Ratio; tc.ratioN = tc.ratioM = 2; addTrigConditionItems (m, tc, [] (TrigCondition) {}, &proc->getProject().acts[0], false); }
            m.showMenuAsync (juce::PopupMenu::Options().withParentComponent (ed.get()).withTargetScreenArea (ed->localAreaToGlobal (juce::Rectangle<int> (300, 60, 1, 1))));
        }
        if (scene == "drop")     { gte->dragFileForTest (1, 4); gte->fileDragMove ({}, 400, 400); }
        if (scene == "message")  { gte->dragFileForTest (2, 4); }
        gte->setSnapshotPlayhead (scene.contains ("drum") ? 6 : 9);
    }
    const bool small = std::getenv ("GT_SMALL") != nullptr;   // the smallest window
    ed->setSize (small ? 820 : 1020, small ? 560 : 700);
    // GT_VIEW=<0..3>: Grid, Orbit, Dive, Ahead. GT_DEPTH=<0..3>: how far into
    // Dive. GT_PLAY=<steps>: the transport has run this far.
    if (auto* gte = dynamic_cast<GridTheoryEditor*> (ed.get()))
    {
        auto number = [] (const char* name, double other) { const char* t = std::getenv (name); return t != nullptr ? juce::String (t).getDoubleValue() : other; };
        if (std::getenv ("GT_RICH") != nullptr)
        {
            // Repeats, chance, conditions and a short loop, to see them drawn.
            auto& a = proc->getProject().acts[0];
            int k = 0;
            for (auto& st : a.steps)
                if (! st.notes.empty())
                {
                    if (++k % 5 == 2) { setRepeats (st, st.notes[0].pitch, 3); st.ratchetFade = 60; }
                    if (k % 7 == 3) st.notes[0].probability = 0.5f;
                    if (k % 6 == 4) st.notes[0].velocity = 0.35f;
                }
            if (a.mode == Mode::Drum) { a.drum.lanes[2].length = 12; a.drum.lanes[1].rateNum = 3; a.drum.lanes[1].rateDen = 4; }
            else if (a.mode != Mode::Arp) { a.loops.pitchLen = 5; a.loops.velLen = 3; a.loops.rhythmLen = 0; }
        }
        auto& views = gte->viewsForTest();
        gte->setSeqView ((SeqView) (int) number ("GT_VIEW", 0));
        views.setDepth ((int) number ("GT_DEPTH", 2));
        if (const double steps = number ("GT_PLAY", 0.0); steps > 0.0)
        {
            struct Head : juce::AudioPlayHead
            {
                double ppq = 0;
                juce::Optional<PositionInfo> getPosition() const override
                { PositionInfo i; i.setIsPlaying (true); i.setPpqPosition (ppq); i.setBpm (120.0); i.setTimeSignature (TimeSignature { 4, 4 }); return i; }
            } head;
            juce::AudioBuffer<float> audio (2, 128);
            juce::MidiBuffer midi;
            proc->setPlayHead (&head);
            proc->prepareToPlay (44100.0, 128);
            const double to = steps * 4.0 / proc->getProject().acts[0].seqRateDivision;
            for (int n = 0; head.ppq < to; ++n) { midi.clear(); proc->processBlock (audio, midi); head.ppq += 128.0 / 22050.0; if (n % 6 == 0) gte->timerCallback(); }
            proc->setPlayHead (nullptr);
            gte->timerCallback();
        }
        if (views.getView() != SeqView::Grid) views.settle();
    }
    if (scene.startsWith ("pads"))
        if (auto* gte = dynamic_cast<GridTheoryEditor*> (ed.get()))
        {
            if (scene == "padschords")
            {
                auto w = gte->chordsEditorForTest (-1);
                w->typeForTest ("Am F C G");
                w.reset();
                gte->renderPadsForSnapshot();
                auto& hub = proc->getControllers();
                const int shift = launchpad::idForButton (launchpad::Model::X, launchpad::Button::Shift), keys = launchpad::idForButton (launchpad::Model::X, launchpad::Button::ViewKeys);
                hub.virtualPad (shift, true, 1.0f); hub.virtualPad (keys, true, 1.0f); hub.virtualPad (keys, false, 0.0f); hub.virtualPad (shift, false, 0.0f);
            }
            if (scene == "padslinnmenu")
            {
                linnstrument::InEvent e; e.type = linnstrument::InEvent::Type::Press; e.col = 0; e.row = linnstrument::kVolumeRow;
                proc->getControllers().virtualLinn (e);
            }
            if (scene == "padsperform")
            {
                auto& pr = proc->getProject();
                proc->setActMode (0, Mode::Drum); fillDrum (pr.acts[0]);
                pr.acts[0].drum.lanes[2].muted = true; pr.launch = Project::Launch::Bar;
                if (auto* f = proc->parameters.getParameter ("scene")) f->setValueNotifyingHost (0.6f);
                const_cast<launchpad::Surface&> (proc->getControllers().getSurface()).setView (launchpad::View::Perform);
                proc->getControllers().virtualPad (launchpad::padId (3, 3), true, 1.0f);
                gte->renderPadsForSnapshot();
            }
            gte->renderPadsForSnapshot();
        }

    // GT_SWITCH_TO=<n>: render once on the start theme, then switch live the
    // way Settings > Display does, to prove the runtime switch leaves no
    // stale colours or cached typefaces behind.
    if (auto* to = std::getenv ("GT_SWITCH_TO"))
        if (auto* gte = dynamic_cast<GridTheoryEditor*> (ed.get()))
        {
            (void) ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            ui::setTheme (juce::String (to).getIntValue());
            gte->applyLook();
            themeIdx = ui::themeIndex();
        }

    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, scale);
    if (scene == "tip")     // hover text, drawn over the picture
    {
        auto& lf = ed->getLookAndFeel();
        const juce::String text ("C4, step 5\nPlays on pass 2 of 2, at velocity 100, for half a step. "
                                 "Ratchet x3, getting faster. 60% chance.");
        const auto b = lf.getTooltipBounds (text, { 300, 200 }, ed->getLocalBounds());
        juce::Graphics g (img);
        g.addTransform (juce::AffineTransform::scale (scale));
        g.reduceClipRegion (b);
        g.setOrigin (b.getPosition());
        lf.drawTooltip (g, text, b.getWidth(), b.getHeight());
    }
    out.deleteFile();
    juce::FileOutputStream os (out);
    juce::PNGImageFormat png;
    if (! png.writeImageToStream (img, os)) { std::fprintf (stderr, "write failed\n"); return 2; }
    std::printf ("wrote %s (%dx%d) theme=%s\n", out.getFullPathName().toRawUTF8(),
                 img.getWidth(), img.getHeight(), ui::themeName (themeIdx));
    ed.reset();
    proc.reset();
    return 0;
}
