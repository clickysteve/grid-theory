// PluginEditorMidi.cpp
//
// The editor's MIDI chip and file drops: export as drawn, export as heard,
// the last bars played, and import. The work is in MidiExport, AsHeard,
// MidiTake and MidiImport; this only copies what they need out of the
// processor, asks what to do, and swaps the result in.

#include "PluginEditor.h"
#include "AsHeard.h"
#include "MidiExport.h"
#include "MidiImport.h"

using namespace gridtheory;

namespace
{
    juce::String barsText (int n) { return n == 1 ? juce::String ("1 bar") : juce::String (n) + " bars"; }
    juce::String passesText (int n) { return n == 1 ? juce::String ("1 pass") : juce::String (n) + " passes"; }
    bool isEmptyAct (const Act& a)
    {
        for (const auto& s : a.steps) if (! s.notes.empty()) return false;
        return true;
    }
    bool isMidiFile (const juce::String& f) { return f.endsWithIgnoreCase (".mid") || f.endsWithIgnoreCase (".midi") || f.endsWithIgnoreCase (".smf"); }
}

BarGrid GridTheoryEditor::hostBars() const
{
    const auto& seq = processor.getSequencer();
    return barGridFor (seq.getTimeSigNumerator(), seq.getTimeSigDenominator());
}

// The project is copied under the lock and rendered outside it: the audio
// thread waits on that lock every block.
juce::MidiFile GridTheoryEditor::renderMidi (MidiWhat what, int scope, int count, juce::String& name)
{
    auto& seq = processor.getSequencer();
    if (what == MidiWhat::LastBars)
    {
        const auto take = lastBarsPlayed (count);
        name = take.hasNotes() ? "Last " + barsText (juce::roundToInt (take.length / take.bars.barPpq)) : juce::String();
        return takeToMidiFile (take, "Grid Theory");
    }

    auto snapshot = std::make_unique<Project>();
    AsHeard how;
    {
        ScopedStateLock sl (processor.getStateLock());
        *snapshot = processor.getProject();
        how.mods  = seq.getLiveMods();
        how.fill  = seq.isFillActive();
    }
    const int act = juce::jlimit (0, 15, processor.getCurrentActIndex());
    const int block = juce::jlimit (0, 15, processor.getCurrentBlockIndex());
    name = scope == 0 ? snapshot->acts[(size_t) act].name : scope == 1 ? snapshot->blocks[(size_t) block].name : juce::String ("Song");
    const double bpm = seq.getLastKnownBpm();
    const auto bars = hostBars();
    if (what == MidiWhat::Heard)
    {
        how.scope  = scope == 0 ? AsHeard::Act : scope == 1 ? AsHeard::Block : AsHeard::Song;
        how.index  = scope == 0 ? act : block;
        how.passes = count;
        how.bpm    = bpm;
        how.bars   = bars;
        how.heldKeys = seq.getHeldChordSnapshot();
        const auto take = renderAsHeard (*snapshot, how);
        const auto mf = takeToMidiFile (take, name);
        name << " as heard";
        return mf;
    }
    return scope == 0 ? midiexport::exportAct (*snapshot, act, bpm, bars.num, bars.den)
         : scope == 1 ? midiexport::exportBlock (*snapshot, block, bpm, bars.num, bars.den)
                      : midiexport::exportSong (*snapshot, bpm, bars.num, bars.den);
}

Take GridTheoryEditor::lastBarsPlayed (int bars)
{
    PlayedLog::Raw raw;
    raw.take.events.reserve ((size_t) PlayedLog::kSize);      // no allocation under the lock
    {
        ScopedStateLock sl (processor.getStateLock());
        if (! processor.getSequencer().getPlayedLog().copyLast (bars, raw)) return {};
    }
    return PlayedLog::finish (std::move (raw));
}

juce::File GridTheoryEditor::makeMidiDragFile()
{
    juce::String name;
    const auto mf = renderMidi (midiDragWhat, 0, midiDragCount, name);
    if (name.isEmpty()) { actGrid.flash ("Nothing played yet"); return {}; }
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory)
                 .getChildFile (juce::File::createLegalFileName ("Grid Theory - " + name + ".mid"));
    return midiexport::writeMidiFile (mf, f) ? f : juce::File{};
}

void GridTheoryEditor::setMidiDrag (MidiWhat what, int count)
{
    midiDragWhat  = what;
    midiDragCount = count;
    // The chip says so while it gives anything but the pattern as drawn.
    midiButton.setButtonText (what == MidiWhat::Drawn ? juce::String ("MIDI")
                            : what == MidiWhat::Heard ? "MIDI x" + juce::String (count)
                                                      : "Last " + juce::String (count));
    midiButton.setTooltip (what == MidiWhat::Drawn ? "Drag onto a track: this Act as drawn. Click for more."
                         : what == MidiWhat::Heard ? "Drag onto a track: this Act as heard, " + passesText (count) + ". Click for more."
                                                   : "Drag onto a track: the last " + barsText (count) + " played. Click for more.");
}

void GridTheoryEditor::showMidiExportMenu()
{
    auto safe = juce::Component::SafePointer<GridTheoryEditor> (this);
    const auto& project = processor.getProject();
    const int  act  = juce::jlimit (0, 15, processor.getCurrentActIndex());
    const auto name = project.acts[(size_t) act].name;
    int held = 0;
    {
        ScopedStateLock sl (processor.getStateLock());
        held = processor.getSequencer().getPlayedLog().barsHeld();
    }

    juce::PopupMenu menu, heard, last, save, put;
    auto dragItem = [&] (juce::PopupMenu& m, const juce::String& text, MidiWhat what, int count, bool on = true)
    {
        m.addItem (text, on, midiDragWhat == what && (what == MidiWhat::Drawn || midiDragCount == count),
                   [safe, what, count] { if (safe != nullptr) safe->setMidiDrag (what, count); });
    };
    menu.addSectionHeader ("Drag this button onto a track for");
    dragItem (menu, name + " as drawn", MidiWhat::Drawn, 1);
    for (int n : { 1, 2, 4, 8 }) dragItem (heard, passesText (n), MidiWhat::Heard, n);
    menu.addSubMenu (name + " as heard", heard, true, nullptr, midiDragWhat == MidiWhat::Heard);
    for (int n : { 1, 2, 4, 8, 16 }) dragItem (last, barsText (n), MidiWhat::LastBars, n);
    menu.addSubMenu ("The last bars played", last, true, nullptr, midiDragWhat == MidiWhat::LastBars);

    menu.addSeparator();
    auto saveItem = [&] (const juce::String& text, MidiWhat what, int scope, int count, bool on = true)
    {
        save.addItem (text, on, false, [safe, what, scope, count] { if (safe != nullptr) safe->saveMidi (what, scope, count); });
    };
    save.addSectionHeader ("As drawn");
    saveItem ("Act", MidiWhat::Drawn, 0, 1);
    saveItem ("Block", MidiWhat::Drawn, 1, 1);
    saveItem ("Song", MidiWhat::Drawn, 2, 1, project.songModeEnabled);
    save.addSectionHeader ("As heard: conditions, chance and LFOs included");
    saveItem ("Act, 4 passes", MidiWhat::Heard, 0, 4);
    saveItem ("Block, 1 pass", MidiWhat::Heard, 1, 1);
    saveItem ("Block, 4 passes", MidiWhat::Heard, 1, 4);
    saveItem ("Song", MidiWhat::Heard, 2, 1, project.songModeEnabled);
    save.addSectionHeader ("Just played");
    for (int n : { 4, 8, 16 }) saveItem ("Last " + barsText (n), MidiWhat::LastBars, 0, n, held > 0);
    menu.addSubMenu ("Save as .mid", save);

    // Keeping what just played, as notes. Acts that would lose some say so.
    for (int n : { 1, 2, 4 })
    {
        juce::PopupMenu to;
        for (int i = 0; i < 16; ++i)
        {
            const auto& a = project.acts[(size_t) i];
            to.addItem (a.name + (isEmptyAct (a) ? "" : "   (replaces its notes)"), true, false,
                        [safe, n, i] { if (safe != nullptr) safe->keepLastBars (n, i); });
        }
        put.addSubMenu (barsText (n), to);
    }
    menu.addSubMenu ("Keep the last bars in an Act", put, held > 0);

    menu.addSeparator();
    menu.addItem ("Import a MIDI file into " + name + juce::String::fromUTF8 ("\xe2\x80\xa6"), [safe]
    {
        if (safe == nullptr) return;
        auto chooser = std::make_shared<juce::FileChooser> ("Import MIDI", juce::File(), "*.mid;*.midi;*.smf");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe, chooser] (const juce::FileChooser& fc)
            {
                if (safe != nullptr && fc.getResult() != juce::File())
                    safe->importMidiFile (fc.getResult(), safe->processor.getCurrentActIndex());
            });
    });
    menu.addItem ("or drop one on the grid", false, false, nullptr);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&midiButton));
}

void GridTheoryEditor::saveMidi (MidiWhat what, int scope, int count)
{
    juce::String name;
    auto mf = renderMidi (what, scope, count, name);
    if (name.isEmpty()) { actGrid.flash ("Nothing played yet"); return; }
    auto chooser = std::make_shared<juce::FileChooser> (
        "Save MIDI file",
        juce::File::getSpecialLocation (juce::File::userDesktopDirectory)
            .getChildFile (juce::File::createLegalFileName ("Grid Theory - " + name + ".mid")),
        "*.mid");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [chooser, mf = std::move (mf)] (const juce::FileChooser& fc)
        {
            if (fc.getResult() != juce::File()) midiexport::writeMidiFile (mf, fc.getResult().withFileExtension ("mid"));
        });
}

// ---------------------------------------------------------------------------
// In

// Writes `parts` Acts' worth of a take from Act `first` on. `like` >= 0: start
// from a copy of that Act (its channel, key and kit) with its LFOs off, since
// their effect is in the notes already.
void GridTheoryEditor::putTakeInActs (const Take& take, int first, int parts, int like)
{
    const auto& acts = processor.getProject().acts;
    first = juce::jlimit (0, (int) acts.size() - 1, first);
    parts = juce::jmin (parts, (int) acts.size() - first);

    std::vector<std::unique_ptr<Act>> made;
    ImportResult total;
    ImportPlan plan;
    for (int i = 0; i < parts; ++i)
    {
        auto work = std::make_unique<Act>();
        juce::String name;
        {
            ScopedStateLock sl (processor.getStateLock());
            *work = acts[(size_t) (like >= 0 ? like : first + i)];
            name  = acts[(size_t) (first + i)].name;
        }
        work->name = name;
        if (like >= 0)
        {
            for (auto& l : work->lfos) l = LFOConfig();
            for (auto& l : work->ccLanes) l = CcLane();
            for (auto& st : work->modeStash) for (auto& s : st) s = GridStep();
        }
        if (i == 0) plan = planImport (take, *work);
        if (plan.mode == Mode::Drum) GridTheoryProcessor::ensureDrumLanes (*work);
        const auto r = importTake (*work, take, plan, i);
        total.notes += r.notes; total.leftOut += r.leftOut;
        made.push_back (std::move (work));
    }

    processor.pushUndoSnapshot();
    {
        ScopedStateLock sl (processor.getStateLock());
        for (int i = 0; i < parts; ++i)
        {
            made[(size_t) i]->playCount = acts[(size_t) (first + i)].playCount;
            std::swap (processor.getProject().acts[(size_t) (first + i)], *made[(size_t) i]);
        }
    }
    actGrid.clearSelection();
    actGrid.clearFocus();
    refreshAfterProjectSwap();
    actGrid.scrollToShowNotes();
    refreshInspector();
    processor.markStateDirty();

    juce::String text;
    if (like >= 0) text << "Last " << barsText (juce::jmin (plan.bars, parts * plan.barsPerAct())) << " kept in " << acts[(size_t) first].name;
    if (total.leftOut > 0)
        text << (text.isEmpty() ? "" : ". ") << total.leftOut << (total.leftOut == 1 ? " note" : " notes") << " did not fit and "
             << (total.leftOut == 1 ? "was" : "were") << " left out";
    if (text.isNotEmpty()) actGrid.flash (text);
}

void GridTheoryEditor::keepLastBars (int bars, int act)
{
    const auto take = lastBarsPlayed (bars);
    if (! take.hasNotes()) { actGrid.flash ("Nothing played yet"); return; }
    putTakeInActs (take, act, 1, processor.getCurrentActIndex());
}

void GridTheoryEditor::importMidiFile (const juce::File& file, int act)
{
    auto take = std::make_shared<Take>();
    if (! takeFromMidiFile (file, hostBars(), *take)) { actGrid.flash ("No notes in " + file.getFileName()); return; }

    act = juce::jlimit (0, 15, act);
    const auto& acts = processor.getProject().acts;
    const auto plan  = planImport (*take, acts[(size_t) act]);
    const int  parts = juce::jmin (plan.acts(), 16 - act);
    if (parts <= 1) { putTakeInActs (*take, act, 1, -1); return; }

    // Longer than an Act: ask. Any Act that would lose notes is named.
    juce::PopupMenu menu;
    auto safe = juce::Component::SafePointer<GridTheoryEditor> (this);
    juce::StringArray replaced;
    for (int i = 1; i < parts; ++i) if (! isEmptyAct (acts[(size_t) (act + i)])) replaced.add (acts[(size_t) (act + i)].name);
    const int fits = juce::jmin (plan.bars, parts * plan.barsPerAct());
    menu.addSectionHeader (barsText (plan.bars) + ", and an Act holds " + juce::String (plan.barsPerAct()));
    menu.addItem ("The first " + barsText (plan.barsPerAct()) + ", in " + acts[(size_t) act].name,
                  [safe, take, act] { if (safe != nullptr) safe->putTakeInActs (*take, act, 1, -1); });
    menu.addItem ((fits < plan.bars ? "The first " + barsText (fits) : "All " + barsText (fits)) + ", in " + acts[(size_t) act].name
                      + (parts == 2 ? " and " : " to ") + acts[(size_t) (act + parts - 1)].name
                      + (replaced.isEmpty() ? juce::String() : "   (replaces " + replaced.joinIntoString (", ") + ")"),
                  [safe, take, act, parts] { if (safe != nullptr) safe->putTakeInActs (*take, act, parts, -1); });
    menu.showMenuAsync (juce::PopupMenu::Options().withParentComponent (this));
}

// Over an Act's letter it goes there, anywhere else into the open Act.
int GridTheoryEditor::actForDrop (int x, int y) const
{
    const int over = actsPanel.isShowing() || actsPanel.isVisible() ? actsPanel.actAt (actsPanel.getLocalPoint (this, juce::Point<int> (x, y))) : -1;
    return over >= 0 ? over : processor.getCurrentActIndex();
}

bool GridTheoryEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files) if (isMidiFile (f)) return true;
    return false;
}

void GridTheoryEditor::fileDragMove (const juce::StringArray&, int x, int y)
{
    actGrid.setDropHint ("Drop into " + processor.getProject().acts[(size_t) juce::jlimit (0, 15, actForDrop (x, y))].name);
}

void GridTheoryEditor::filesDropped (const juce::StringArray& files, int x, int y)
{
    actGrid.setDropHint ({});
    for (const auto& f : files)
        if (isMidiFile (f)) { importMidiFile (juce::File (f), actForDrop (x, y)); return; }
}
