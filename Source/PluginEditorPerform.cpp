// PluginEditorPerform.cpp
//
// The editor's side of arranging and performing: the Perform panel, picking
// when an Act starts, mutes that land together, writing what was played into
// the Song, growing a Song from a Block, and instrument profiles.

#include "PluginEditor.h"
#include "InstrumentProfiles.h"
#include "SongTools.h"

using namespace gridtheory;

void GridTheoryEditor::wirePerforming()
{
    addChildComponent (performPanel);
    performPanel.onClose = [this] { togglePerformPanel(); };
    performPanel.onHold  = [this] (juce::uint32 mask) { processor.getSequencer().setHoldFx (mask); };
    performPanel.onScene = [this] (int which, const Scene& s)
    {
        processor.pushUndoSnapshotCoalesced ("scene-" + juce::String (which));
        { ScopedStateLock sl (processor.getStateLock()); processor.getProject().scenes[(size_t) which] = s; }
        processor.markStateDirty();
    };
    performPanel.onFader = [this] (float v)
    { if (auto* p = processor.parameters.getParameter ("scene")) p->setValueNotifyingHost (p->convertTo0to1 (v * 100.0f)); };
    performPanel.onFaderDrag = [this] (bool start)
    { if (auto* p = processor.parameters.getParameter ("scene")) { if (start) p->beginChangeGesture(); else p->endChangeGesture(); } };
    performPanel.onLaunch  = [this] (Project::Launch l, bool carryOn) { setLaunch (l, carryOn); };
    performPanel.onRecord  = [this] { toggleSongRecording(); };
    performPanel.laneNames = [this]
    {
        juce::StringArray names;
        for (const auto& l : processor.getProject().acts[(size_t) processor.getCurrentActIndex()].drum.lanes) names.add (l.name);
        return names;
    };

    actsPanel.onLaunch = [this] (Project::Launch l, bool carryOn) { setLaunch (l, carryOn); };
    songView.onGrow    = [this] (int shape, int bars) { growSongFromBlock (shape, bars); };
    actGrid.onQueueMute = [this] (int lane)
    {
        processor.getSequencer().setMutesWait (true);        // until Shift comes up, see performTick
        {
            ScopedStateLock sl (processor.getStateLock());
            auto& lanes = processor.getProject().acts[(size_t) actGrid.getCurrentActIndex()].drum.lanes;
            if (lane >= 0 && lane < (int) lanes.size()) lanes[(size_t) lane].muteQueued = ! lanes[(size_t) lane].muteQueued;
        }
        processor.markStateDirty();
        actGrid.repaint();
    };
    recButton.onPopup = [this]
    {
        juce::Component::SafePointer<GridTheoryEditor> safe (this);
        const bool on = processor.getSequencer().isBarLogOn();
        juce::PopupMenu m;
        m.addItem (on ? "Stop, and write it into the Song" : "Record what you do into the Song", true, on,
                   [safe] { if (safe != nullptr) safe->toggleSongRecording(); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&recButton));
    };
    makeBtn.onPopup = [this] { showPatternToolsMenu(); };
}

void GridTheoryEditor::showPlayMenu()
{
    juce::Component::SafePointer<GridTheoryEditor> safe (this);
    juce::PopupMenu m;
    m.addItem ("Pads: a Launchpad or LinnStrument on the screen", true, padsPanel.isVisible(), [safe] { if (safe != nullptr) safe->togglePads(); });
    m.addItem ("Perform: held effects, scenes, launching", true, performPanel.isVisible(), [safe] { if (safe != nullptr) safe->togglePerformPanel(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&playBtn));
}

void GridTheoryEditor::togglePerformPanel()
{
    const bool show = ! performPanel.isVisible();
    if (show) closeDock();
    else      performPanel.letGo();
    performPanel.setVisible (show);
    refreshRailTools();
    performTick();
    layoutContent();
    content.repaint();
}

void GridTheoryEditor::setLaunch (Project::Launch when, bool carryOn)
{
    {
        ScopedStateLock sl (processor.getStateLock());
        processor.getProject().launch        = when;
        processor.getProject().launchCarryOn = carryOn;
    }
    processor.markStateDirty();
}

// 60 Hz.
void GridTheoryEditor::performTick()
{
    auto& seq = processor.getSequencer();
    const auto& p = processor.getProject();
    actsPanel.setQueuedAct (seq.getQueuedAct());

    bool waiting = false;
    for (const auto& l : p.acts[(size_t) actGrid.getCurrentActIndex()].drum.lanes) waiting = waiting || l.muteQueued;
    seq.setMutesWait (waiting && juce::ModifierKeys::getCurrentModifiersRealtime().isShiftDown());

    if (seq.isBarLogOn() && ! seq.isPlaying() && seq.getBarLogCount() > 0) toggleSongRecording();

    if (performPanel.isVisible())
    {
        PerformPanel::Data d;
        d.scenes  = p.scenes;
        d.launch  = p.launch;
        d.carryOn = p.launchCarryOn;
        d.drums   = p.acts[(size_t) processor.getCurrentActIndex()].mode == Mode::Drum;
        d.recordedBars = seq.isBarLogOn() ? seq.getBarLogCount() : -1;
        if (auto* f = processor.parameters.getRawParameterValue ("scene")) d.fader = f->load() / 100.0f;
        performPanel.setData (d);
    }

    // The energy line takes room of its own; so does losing it to an undo.
    if (const int extra = songView.extraHeight(); extra != songExtraNow)
    {
        songExtraNow = extra;
        layoutContent();
        content.repaint();
    }

    if (p.instrument != instrumentShown)
    {
        instrumentShown = p.instrument;
        const auto* prof = instrumentShown.isEmpty() ? nullptr : findProfile (instrumentShown);
        actGrid.setInstrumentNames (prof != nullptr ? prof->ccs : InstrumentProfile::Names(),
                                    prof != nullptr ? prof->drums : InstrumentProfile::Names());
    }
}

// ---------------------------------------------------------------------------
// The Song: written by playing, or grown
// ---------------------------------------------------------------------------

void GridTheoryEditor::toggleSongRecording()
{
    const auto text = processor.toggleSongRecording();
    refreshAfterProjectSwap();
    actGrid.flash (text);
}

void GridTheoryEditor::growSongFromBlock (int shape, int bars)
{
    const int block = processor.getCurrentBlockIndex(), act = processor.getCurrentActIndex();
    const double bar = hostBars().barPpq;
    const auto seed = (juce::uint32) juce::Random::getSystemRandom().nextInt();
    int length = 0;
    processor.editProject ([&] (Project& p)
    {
        length = growSong (p, block, act, shape, bars, seed, bar);
        if (length > 0) p.blockSequencerEnabled = true;       // or the Song would not be heard
        return length > 0;
    });
    refreshAfterProjectSwap();
    actGrid.flash (length > 0 ? juce::String (length) + " bars from Block " + juce::String (block + 1) + ". Cmd+Z takes them back"
                              : juce::String ("There is nothing in this Block to grow from"));
}

// ---------------------------------------------------------------------------
// Instrument
// ---------------------------------------------------------------------------

void GridTheoryEditor::showInstrumentMenu (juce::Component& target, std::function<void()> done)
{
    juce::Component::SafePointer<GridTheoryEditor> safe (this);
    const auto now = processor.getProject().instrument;
    juce::PopupMenu m;
    auto add = [&] (const juce::String& name, const juce::String& text)
    {
        m.addItem (text, true, now == name, [safe, name, done] { if (safe != nullptr) { safe->setInstrument (name); if (done) done(); } });
    };
    add ({}, "None");
    m.addSeparator();
    for (const auto& p : builtInProfiles()) add (p.name, p.name);
    const auto mine = userProfiles();
    if (! mine.empty()) m.addSectionHeader ("Your own");
    for (const auto& p : mine) add (p.name, p.name);
    m.addSeparator();
    m.addItem ("Make your own (opens the folder)...", [] { prepareUserProfileFolder(); userProfileFolder().revealToUser(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target));
}

void GridTheoryEditor::setInstrument (const juce::String& name)
{
    const auto* found = name.isEmpty() ? nullptr : findProfile (name);
    if (name.isNotEmpty() && found == nullptr) return;
    processor.editProject ([&] (Project& p)
    {
        if (found != nullptr) applyProfile (p, *found);
        p.instrument = name;
        return true;
    });
    refreshAfterProjectSwap();
    performTick();
}
