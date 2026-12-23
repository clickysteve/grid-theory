// PluginEditorHarmony.cpp
//
// The editor's side of chords, scales and following: the menus behind the key,
// scale and Follow chips, and what the two windows in UI/HarmonyEditors.h do
// to the project. The musical part is in Progression.h and ChordTrack.h.

#include "PluginEditor.h"
#include "ActTools.h"
#include "ScaleNames.h"
#include "UI/HarmonyEditors.h"

using namespace gridtheory;

namespace
{
    juce::String actTitle (int i) { return "Act " + juce::String::charToString ((juce::juce_wchar) ('A' + i)); }
    bool canFollow (const Act& a) { return a.mode == Mode::Mono || a.mode == Mode::Poly || a.mode == Mode::Arp; }
}

// One undoable edit to the open Act that is not about its steps.
void GridTheoryEditor::editAct (const std::function<void (Act&)>& edit)
{
    const int ai = juce::jlimit (0, 15, processor.getCurrentActIndex());
    processor.pushUndoSnapshot();
    {
        ScopedStateLock sl (processor.getStateLock());
        edit (processor.getProject().acts[(size_t) ai]);
    }
    refreshScaleAndKeyButtons();
    refreshFollowButton();
    actGrid.repaint();
    processor.markStateDirty();
}

// ---------------------------------------------------------------------------
// Key and scale
// ---------------------------------------------------------------------------

void GridTheoryEditor::showScaleMenu() { buildScaleMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&scaleBtn)); }
void GridTheoryEditor::showKeyMenu()   { buildKeyMenu()  .showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&keyBtn)); }

void GridTheoryEditor::setKeyAndScale (int key, Scale scale, bool everyAct)
{
    const int open = juce::jlimit (0, 15, processor.getCurrentActIndex());
    const bool move = ui::notesFollowScale();
    processor.editProject ([=] (Project& p)
    {
        for (int i = 0; i < (int) p.acts.size(); ++i)
            if (everyAct || i == open) gridtheory::setKeyAndScale (p.acts[(size_t) i], key, scale, move);
        return true;
    });
    refreshAfterProjectSwap();
    if (everyAct) actGrid.flash ("Every Act is in " + juce::String (keyName (key)) + " " + scaleName (scale) + " now"
                                 + (move ? ", notes included" : ""));
}

// What the key and the scale menu share.
void GridTheoryEditor::addEveryActItems (juce::PopupMenu& menu)
{
    auto safe = juce::Component::SafePointer<GridTheoryEditor> (this);
    const auto& acts = processor.getProject().acts;
    const auto& a = acts[(size_t) processor.getCurrentActIndex()];
    const juce::String name = juce::String (keyName (a.key)) + " " + scaleName (a.scale);
    bool same = true;
    for (const auto& o : acts) same = same && o.key == a.key && o.scale == a.scale;
    menu.addSeparator();
    menu.addItem (same ? "Every Act is in " + name : "Use " + name + " in every Act", ! same, false,
                  [safe, k = a.key, s = a.scale] { if (safe != nullptr) safe->setKeyAndScale (k, s, true); });
    menu.addItem ("Notes move along when I change it", true, ui::notesFollowScale(),
                  [] { ui::setNotesFollowScale (! ui::notesFollowScale()); });
    if (hasNotesOutsideScale (a))
        menu.addItem ("Move the notes outside " + name + " into it", [safe]
        {
            if (safe == nullptr) return;
            const int ai = safe->processor.getCurrentActIndex();
            safe->processor.editProject ([ai] (Project& p)
            {
                auto& act = p.acts[(size_t) ai];
                gridtheory::setKeyAndScale (act, act.key, act.scale, true);
                return true;
            });
            safe->refreshAfterProjectSwap();
        });
}

juce::PopupMenu GridTheoryEditor::buildScaleMenu()
{
    auto safe = juce::Component::SafePointer<GridTheoryEditor> (this);
    const auto now = processor.getProject().acts[(size_t) processor.getCurrentActIndex()].scale;
    auto item = [safe, now] (juce::PopupMenu& m, const NamedScale& s)
    {
        m.addItem (s.name, true, s.scale == now, [safe, sc = s.scale]
        {
            if (safe == nullptr) return;
            safe->setKeyAndScale (safe->processor.getProject().acts[(size_t) safe->processor.getCurrentActIndex()].key, sc, false);
        });
    };
    juce::PopupMenu menu, more;
    for (const auto& s : builtInScales()) item (menu, s);
    bool inMore = false;
    for (const auto& s : moreScales()) { item (more, s); inMore = inMore || s.scale == now; }
    menu.addSubMenu ("More", more, true, nullptr, inMore);

    const auto mine = userScales();
    bool saved = false;
    menu.addSeparator();
    for (const auto& s : mine) { item (menu, s); saved = saved || s.scale == now; }
    if (isCustomScale (now) && ! saved && ! inMore) item (menu, { now, "Own scale" });
    menu.addItem ("Make your own...", [safe] { if (safe != nullptr) safe->openScaleEditor(); });
    if (saved)
        menu.addItem ("Remove \"" + scaleName (now) + "\" from this menu", [now] { removeUserScale (now); });
    addEveryActItems (menu);
    return menu;
}

juce::PopupMenu GridTheoryEditor::buildKeyMenu()
{
    auto safe = juce::Component::SafePointer<GridTheoryEditor> (this);
    const int now = processor.getProject().acts[(size_t) processor.getCurrentActIndex()].key;
    juce::PopupMenu menu;
    for (int k = 0; k < 12; ++k)
        menu.addItem (keyName (k), true, k == now, [safe, k]
        {
            if (safe == nullptr) return;
            safe->setKeyAndScale (k, safe->processor.getProject().acts[(size_t) safe->processor.getCurrentActIndex()].scale, false);
        });
    addEveryActItems (menu);
    return menu;
}

std::unique_ptr<ScaleEditor> GridTheoryEditor::makeScaleEditor()
{
    auto safe = juce::Component::SafePointer<GridTheoryEditor> (this);
    const int ai = processor.getCurrentActIndex();
    const auto& a = processor.getProject().acts[(size_t) ai];
    auto ed = std::make_unique<ScaleEditor> (a.scale, juce::jlimit (0, 11, a.key));
    // Clicking about on the keyboard is one undo step per visit.
    auto taken = std::make_shared<bool> (false);
    ed->onChange = [safe, ai, taken] (Scale s)
    {
        if (safe == nullptr) return;
        auto& proc = safe->processor;
        if (! *taken) { proc.pushUndoSnapshot(); *taken = true; }
        {
            ScopedStateLock sl (proc.getStateLock());
            proc.getProject().acts[(size_t) ai].scale = s;
        }
        safe->refreshScaleAndKeyButtons();
        safe->actGrid.repaint();
        proc.markStateDirty();
    };
    ed->onSave = [safe] (Scale s, juce::String name)
    {
        if (! isCustomScale (s)) { if (safe != nullptr) safe->actGrid.flash ("That is " + scaleName (s) + ", which is in the menu already"); return; }
        saveUserScale (s, name);
        if (safe == nullptr) return;
        safe->refreshScaleAndKeyButtons();
        safe->actGrid.flash ("\"" + name + "\" is in the scale menu now");
    };
    ed->heardKeys = [safe] () -> juce::uint32 { return safe != nullptr ? safe->processor.getSequencer().takeKeysHeard() : 0u; };
    ed->onListen  = [safe, ai] (int pc)
    {
        if (safe == nullptr) return;
        const auto& act = safe->processor.getProject().acts[(size_t) ai];
        const int above = ((pc - act.key) % 12 + 12) % 12;
        safe->processor.auditionNote (juce::jlimit (1, 16, act.midiChannel), 60 + act.key + above, 0.7f);
    };
    return ed;
}

void GridTheoryEditor::openScaleEditor()
{
    juce::CallOutBox::launchAsynchronously (makeScaleEditor(), getLocalArea (&scaleBtn, scaleBtn.getLocalBounds()), this);
}

// ---------------------------------------------------------------------------
// Following
// ---------------------------------------------------------------------------

void GridTheoryEditor::refreshFollowButton()
{
    const auto& p = processor.getProject();
    const int ai = juce::jlimit (0, (int) p.acts.size() - 1, processor.getCurrentActIndex());
    const auto& a = p.acts[(size_t) ai];
    const bool track = p.chordTrackAct >= 0;
    const juce::String t = ai == p.chordTrackAct ? juce::String ("Chord track")
                         : ! track               ? juce::String ("Chords...")
                         : "Follow: " + juce::String (kFollowModes[juce::jlimit (0, kNumFollowModes - 1, a.chordFollow)].chip);
    followBtn.setButtonText (t);
    followBtn.setVisible (a.mode != Mode::Drum);
    followBtn.setToggleState (ai == p.chordTrackAct || (track && a.chordFollow != kFollowOff), juce::dontSendNotification);
}

void GridTheoryEditor::showFollowMenu()
{
    const auto& p = processor.getProject();
    const int ai = juce::jlimit (0, (int) p.acts.size() - 1, processor.getCurrentActIndex());
    const auto& a = p.acts[(size_t) ai];

    juce::PopupMenu m;
    m.addItem (50, p.chordTrackAct < 0 ? "Write chords for the song..." : "Chords...");
    juce::PopupMenu acts;
    acts.addItem (100, "None", true, p.chordTrackAct < 0);
    for (int i = 0; i < (int) p.acts.size(); ++i)
        if (const auto& c = p.acts[(size_t) i]; c.mode == Mode::Poly)
            acts.addItem (101 + i, actTitle (i) + (c.name.length() > 1 ? "  " + c.name : juce::String()) + (isEmptyAct (c) ? "  (empty)" : ""), true, p.chordTrackAct == i);
    m.addSubMenu (p.chordTrackAct < 0 ? juce::String ("Take them from an Act")
                                      : "The chords are in " + actTitle (juce::jlimit (0, 15, p.chordTrackAct)), acts);
    if (p.chordTrackAct >= 0 && p.chordTrackAct != ai && canFollow (a))
    {
        m.addSectionHeader ("This Act");
        for (int i = 0; i < kNumFollowModes; ++i) m.addItem (1 + i, kFollowModes[i].menu, true, a.chordFollow == i);
    }

    juce::Component::SafePointer<GridTheoryEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&followBtn), [safe, ai] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 50) { safe->openChords (-1); return; }
        auto& proc = safe->processor;
        proc.pushUndoSnapshot();
        {
            ScopedStateLock sl (proc.getStateLock());
            auto& pr = proc.getProject();
            if (r == 100)                               pr.chordTrackAct = -1;
            else if (r >= 101 && r < 117)               pr.chordTrackAct = r - 101;
            else if (r >= 1 && r <= kNumFollowModes)    pr.acts[(size_t) ai].chordFollow = r - 1;
        }
        proc.markStateDirty();
        safe->refreshFollowButton();
        safe->actGrid.repaint();
    });
}

// ---------------------------------------------------------------------------
// The chords window
// ---------------------------------------------------------------------------

bool GridTheoryEditor::editChordTrack (const std::function<bool (Act&)>& edit)
{
    const int  ai    = processor.getCurrentActIndex();
    const bool fresh = processor.getProject().chordTrackAct < 0;
    if (! processor.editChordTrack (ai, edit)) return false;
    const auto& p = processor.getProject();
    const int home = p.chordTrackAct;
    refreshAfterProjectSwap();
    if (home == ai) actGrid.scrollToShowNotes();
    processor.markStateDirty();
    if (fresh && home != ai)
        actGrid.flash ("The chords are in " + actTitle (home) + (p.acts[(size_t) ai].chordFollow != kFollowOff ? ", and this Act follows them" : ""));
    return true;
}

juce::String GridTheoryEditor::writeChords (const juce::String& text)
{
    const auto& p = processor.getProject();
    if (chordHome (p, processor.getCurrentActIndex()) < 0) return "Every Act is in use: the chords need an empty one";
    const auto& like = p.acts[(size_t) (p.chordTrackAct >= 0 ? p.chordTrackAct : processor.getCurrentActIndex())];
    const auto prog = readProgression (text, like.key, like.scale);
    if (! prog.ok()) return prog.error;
    const double bar = hostBars().barPpq;
    if (! editChordTrack ([&] (Act& a) { return writeProgression (a, prog, bar); }))
        return "Too long for one Act (up to " + juce::String ((int) (64.0 / bar)) + " bars), or cut too fine";
    return {};
}

void GridTheoryEditor::putChord (int slot, const std::vector<int>& pitches)
{
    const double bar = hostBars().barPpq;
    if (! editChordTrack ([&] (Act& a) { return gridtheory::putChord (a, slot, pitches, bar); }))
        actGrid.flash ("No room for another chord");
}

std::unique_ptr<ChordsEditor> GridTheoryEditor::makeChordsEditor (int slot)
{
    auto safe = juce::Component::SafePointer<GridTheoryEditor> (this);
    auto ed = std::make_unique<ChordsEditor> (slot);
    ed->read = [safe]
    {
        ChordsEditor::State s;
        if (safe == nullptr) return s;
        const auto& p = safe->processor.getProject();
        const bool track = p.chordTrackAct >= 0 && p.chordTrackAct < (int) p.acts.size();
        const auto& a = p.acts[(size_t) (track ? p.chordTrackAct : safe->processor.getCurrentActIndex())];
        s.key = juce::jlimit (0, 11, a.key);
        s.scale = a.scale;
        if (! track) return s;
        s.chords = chordsIn (a);
        s.text   = progressionText (a, safe->hostBars().barPpq);
        s.where  = actTitle (p.chordTrackAct);
        const auto& seq = safe->processor.getSequencer();
        if (seq.isPlaying()) s.playing = chordIndexAt (a, seq.getHostPpq());
        return s;
    };
    ed->onType = [safe] (const juce::String& t) { return safe != nullptr ? safe->writeChords (t) : juce::String(); };
    ed->onPut  = [safe] (int n, const std::vector<int>& c) { if (safe != nullptr) safe->putChord (n, c); };
    ed->onPlay = [safe] (const std::vector<int>& c, bool on)
    {
        if (safe == nullptr) return;
        const auto& p = safe->processor.getProject();
        const auto& a = p.acts[(size_t) (p.chordTrackAct >= 0 ? p.chordTrackAct : safe->processor.getCurrentActIndex())];
        for (int n : c) safe->processor.injectLiveNote (juce::jlimit (1, 16, a.midiChannel), n, 0.75f, on);
    };
    ed->start();
    return ed;
}

void GridTheoryEditor::openChords (int slot)
{
    // From the strip: over the chord. From the menu: under the chip.
    const auto over = slot >= 0 || ! followBtn.isVisible() ? getLocalArea (&actGrid, actGrid.chordStripArea())
                                                           : getLocalArea (&followBtn, followBtn.getLocalBounds());
    juce::CallOutBox::launchAsynchronously (makeChordsEditor (slot), over, this);
}

// Tells the strip over the grid what plays now. Called from the 60 Hz timer.
void GridTheoryEditor::refreshChordStrip()
{
    if (! actGrid.chordStripShown()) return;
    const auto& seq = processor.getSequencer();
    ActGridComponent::ChordStripNow now;
    if (seq.isPlaying())
    {
        now.ppq = seq.getHostPpq();
        const auto& a = processor.getProject().acts[(size_t) actGrid.getCurrentActIndex()];
        const double pos = seq.getActiveActIndex() == actGrid.getCurrentActIndex() ? seq.getActStepPos() : -1.0;
        if (pos >= 0.0)
        {
            const int len = juce::jmax (1, actLength (a));
            const double step = 4.0 / juce::jmax (1, a.seqRateDivision);
            now.actStart = std::round ((now.ppq - (pos - std::floor (pos / len) * len) * step) * 24.0) / 24.0;
        }
        // The key a cell asks for only changes with the cell: ten times a
        // second is plenty, and it needs the lock.
        if (--chordKeyTicks <= 0)
        {
            chordKeyTicks = 6;
            ScopedStateLock sl (processor.getStateLock());
            chordKeyNow = processor.getSequencer().keyChangeNow (a);
        }
        now.key = chordKeyNow;
    }
    else { chordKeyTicks = 0; chordKeyNow = {}; }
    actGrid.setChordStripNow (now);
}
