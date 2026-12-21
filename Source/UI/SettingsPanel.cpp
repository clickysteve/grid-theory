// SettingsPanel.cpp

#include "SettingsPanel.h"
#include "../PluginEditor.h"
#include "../PluginProcessor.h"
#include "../Controllers/ControllerHub.h"

namespace
{
    constexpr int kCornerRadius = 8;

    const juce::Colour overlayColour { 0x99000000 };       // dim the editor behind
    const juce::Colour panelColour   { 0xFF181818 };
    const juce::Colour panelBorder   { 0xFF2A2A2A };
    const juce::Colour sectionLabel  { 0xFF8C8C8C };
    const juce::Colour textPrimary   { 0xFFE0E0E0 };
    const juce::Colour accentColour  { 0xFFFF5A3C };

    // -----------------------------------------------------------------------
    // Shared "click row" widget used by every tab. A label sits on the left
    // and the (settable) value on the right. Click invokes the optional
    // onClick lambda. The tabs all use this same type — earlier we had
    // duplicate per-tab definitions which made for a lot of repetition.
    // -----------------------------------------------------------------------
    struct ClickRow : public juce::Component
    {
        ClickRow (juce::String l, juce::String v)
            : label (std::move (l)), value (std::move (v)) {}

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds();
            if (isMouseOver())
            {
                g.setColour (juce::Colour (0xFF252525));
                g.fillRoundedRectangle (r.toFloat(), 4.0f);
            }
            g.setColour (textPrimary);
            g.setFont (juce::FontOptions (15.0f));
            g.drawText (label, r.reduced (10, 0), juce::Justification::centredLeft);
            g.setColour (accentColour);
            g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
            g.drawText (value, r.reduced (10, 0), juce::Justification::centredRight);
        }
        void mouseDown  (const juce::MouseEvent&) override { if (onClick) onClick(); }
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit  (const juce::MouseEvent&) override { repaint(); }
        void setValue (juce::String v) { value = std::move (v); repaint(); }

        juce::String label, value;
        std::function<void()> onClick;
    };

    // -----------------------------------------------------------------------
    // PresetsTab
    // -----------------------------------------------------------------------
    class PresetsTab : public juce::Component
    {
    public:
        explicit PresetsTab (GridTheoryProcessor& p)
            : processor (p),
              saveBtn  (juce::String::fromUTF8 ("Save preset\xe2\x80\xa6")),
              folderBtn("Reveal folder")
        {
            addAndMakeVisible (saveBtn);
            addAndMakeVisible (folderBtn);
            addAndMakeVisible (list);

            saveBtn.onClick = [this]
            {
                auto* aw = new juce::AlertWindow ("Save preset",
                                                  "Name for this preset:",
                                                  juce::AlertWindow::NoIcon);
                aw->addTextEditor ("name", "");
                aw->addButton ("Save",   1, juce::KeyPress (juce::KeyPress::returnKey));
                aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
                aw->enterModalState (true,
                    juce::ModalCallbackFunction::create (
                        [this, aw] (int r) {
                            if (r == 1) {
                                auto n = aw->getTextEditorContents ("name").trim();
                                if (n.isNotEmpty()) {
                                    processor.savePreset (n);
                                    refreshList();
                                }
                            }
                            delete aw;
                        }),
                    true);
            };
            folderBtn.onClick = [] {
                GridTheoryProcessor::getPresetsDirectory().revealToUser();
            };

            list.setMultipleSelectionEnabled (false);
            list.setColour (juce::ListBox::backgroundColourId, juce::Colour (0xFF141414));
            list.setRowHeight (24);
            list.setModel (&model);
            refreshList();
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            auto top = r.removeFromTop (36);
            saveBtn  .setBounds (top.removeFromLeft (140));
            top.removeFromLeft (8);
            folderBtn.setBounds (top.removeFromLeft (140));
            r.removeFromTop (8);
            list.setBounds (r);
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (sectionLabel);
            g.setFont (juce::FontOptions (12.5f));
            g.drawText ("Saved presets", 12, 56, getWidth() - 24, 14,
                        juce::Justification::centredLeft);
        }

        void refreshList()
        {
            names = processor.listPresets();
            model.names = names;
            list.updateContent();
            list.repaint();
        }

    private:
        struct ListModel : public juce::ListBoxModel
        {
            explicit ListModel (PresetsTab& o) : owner (o) {}
            int getNumRows() override { return names.size(); }
            void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
            {
                if (row < 0 || row >= names.size()) return;
                if (selected) { g.setColour (accentColour); g.fillRect (0, 0, w, h); }
                g.setColour (selected ? juce::Colour (0xFF1A1A1A) : textPrimary);
                g.setFont (juce::FontOptions (12.0f));
                g.drawText (names[row], 8, 0, w - 16, h, juce::Justification::centredLeft);
            }
            void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override
            {
                if (row < 0 || row >= names.size()) return;
                owner.processor.loadPreset (names[row]);
            }
            PresetsTab& owner;
            juce::StringArray names;
        };

        GridTheoryProcessor& processor;
        juce::TextButton     saveBtn, folderBtn;
        juce::ListBox        list;
        juce::StringArray    names;
        ListModel            model { *this };
    };

    // -----------------------------------------------------------------------
    // MidiTab
    // -----------------------------------------------------------------------
    class MidiTab : public juce::Component
    {
    public:
        explicit MidiTab (GridTheoryProcessor& p)
            : processor (p),
              outRow    ("MIDI output device",                       "(none)"),
              inChRow   ("Arp input channel",                        "Omni"),
              learnRow  (juce::String::fromUTF8 ("Learn next CC \xe2\x86\x92 Act select"),
                         juce::String::fromUTF8 ("\xe2\x80\x94"))
        {
            addAndMakeVisible (outRow);
            addAndMakeVisible (inChRow);
            addAndMakeVisible (learnRow);

            wireRowActions();
            refresh();
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            r.removeFromTop (8);
            outRow  .setBounds (r.removeFromTop (36));
            r.removeFromTop (4);
            inChRow .setBounds (r.removeFromTop (36));
            r.removeFromTop (4);
            learnRow.setBounds (r.removeFromTop (36));
        }

    private:
        void wireRowActions()
        {
            // Each row uses an internal SettingsRow that takes a click action.
            // Recreate them with their action lambdas now.
            auto makeOutAction = [this]
            {
                juce::PopupMenu menu;
                auto curId = processor.getSelectedMidiOutputIdentifier();
                menu.addItem ("(none)", true, curId.isEmpty(),
                              [this] { processor.setSelectedMidiOutputIdentifier ({}); refresh(); });
                menu.addSeparator();
                for (const auto& dev : juce::MidiOutput::getAvailableDevices())
                {
                    bool sel = dev.identifier == curId;
                    menu.addItem (dev.name, true, sel,
                                  [this, id = dev.identifier]
                                  { processor.setSelectedMidiOutputIdentifier (id); refresh(); });
                }
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&outRow));
            };
            auto makeChAction = [this]
            {
                juce::PopupMenu menu;
                auto cur = processor.getProject().arpInputChannel;
                menu.addItem ("Omni (all channels)", true, cur == 0,
                              [this] { ScopedStateLock sl (processor.getStateLock());
                                       processor.getProject().arpInputChannel = 0; refresh(); });
                for (int ch = 1; ch <= 16; ++ch)
                    menu.addItem ("Ch " + juce::String (ch), true, cur == ch,
                                  [this, ch] { ScopedStateLock sl (processor.getStateLock());
                                               processor.getProject().arpInputChannel = ch; refresh(); });
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&inChRow));
            };
            auto makeLearnAction = [this]
            {
                ScopedStateLock sl (processor.getStateLock());
                processor.getProject().learnNextCC = ! processor.getProject().learnNextCC;
                refresh();
            };

            outRow  .onClick = makeOutAction;
            inChRow .onClick = makeChAction;
            learnRow.onClick = makeLearnAction;
        }

        void refresh()
        {
            // Output device value
            auto curId = processor.getSelectedMidiOutputIdentifier();
            juce::String outVal = "(none)";
            for (const auto& d : juce::MidiOutput::getAvailableDevices())
                if (d.identifier == curId) { outVal = d.name; break; }
            outRow.setValue (outVal);

            int curCh = processor.getProject().arpInputChannel;
            inChRow.setValue (curCh == 0 ? "Omni" : "Ch " + juce::String (curCh));

            int cc = processor.getProject().ccForActSelect;
            bool learning = processor.getProject().learnNextCC;
            learnRow.setValue (learning ? juce::String::fromUTF8 ("Listening\xe2\x80\xa6")
                                        : (cc < 0 ? juce::String::fromUTF8 ("\xe2\x80\x94")
                                                  : "CC " + juce::String (cc)));
        }

        GridTheoryProcessor& processor;
        ClickRow outRow, inChRow, learnRow;
    };

    // -----------------------------------------------------------------------
    // ClockTab — source + tap tempo (just route through processor.getProject())
    // -----------------------------------------------------------------------
    class ClockTab : public juce::Component
    {
    public:
        explicit ClockTab (GridTheoryProcessor& p, GridTheoryEditor& e)
            : processor (p), editor (e),
              srcRow ("Clock source", "Host sync"),
              tapRow ("Tap tempo (sets internal BPM)", "120 BPM"),
              loopRow ("Host loop: step conditions", "Restart each pass")
        {
            addAndMakeVisible (srcRow);
            addAndMakeVisible (tapRow);
            addAndMakeVisible (loopRow);
            // What a DAW loop does to ratios, PRE, 1ST and ONCE when it
            // wraps (Project::loopRestartsTrigs). Restart: every pass counts
            // from the loop start. Count across: counting carries on, so a
            // 1:8 step in a 4-bar loop plays every other pass.
            loopRow.onClick = [this]
            {
                juce::PopupMenu menu;
                const bool restart = processor.getProject().loopRestartsTrigs;
                menu.addItem ("Restart each pass", true, restart, [this]
                {
                    { ScopedStateLock sl (processor.getStateLock());
                      processor.getProject().loopRestartsTrigs = true; }
                    processor.markStateDirty();
                    refresh();
                });
                menu.addItem ("Count across passes", true, ! restart, [this]
                {
                    { ScopedStateLock sl (processor.getStateLock());
                      processor.getProject().loopRestartsTrigs = false; }
                    processor.markStateDirty();
                    refresh();
                });
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&loopRow));
            };
            srcRow.onClick = [this]
            {
                using CS = gridtheory::Project::ClockSource;
                juce::PopupMenu menu;
                auto cur = processor.getProject().clockSource;
                menu.addItem ("Host sync", true, cur == CS::HostSync,
                              [this] { ScopedStateLock sl (processor.getStateLock());
                                       processor.getProject().clockSource = CS::HostSync; refresh(); });
                menu.addItem ("Internal", true, cur == CS::Internal,
                              [this] { ScopedStateLock sl (processor.getStateLock());
                                       processor.getProject().clockSource = CS::Internal; refresh(); });
                menu.addItem ("MIDI slave", true, cur == CS::MidiSlave,
                              [this] { ScopedStateLock sl (processor.getStateLock());
                                       processor.getProject().clockSource = CS::MidiSlave; refresh(); });
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&srcRow));
            };
            tapRow.onClick = [this] { editor.handleTapTempo(); refresh(); };
            refresh();
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            r.removeFromTop (8);
            srcRow.setBounds (r.removeFromTop (36));
            r.removeFromTop (4);
            tapRow.setBounds (r.removeFromTop (36));
            r.removeFromTop (4);
            loopRow.setBounds (r.removeFromTop (36));
        }

        void refresh()
        {
            using CS = gridtheory::Project::ClockSource;
            auto cs = processor.getProject().clockSource;
            srcRow.setValue (cs == CS::HostSync  ? "Host sync"
                           : cs == CS::Internal  ? "Internal"
                                                 : "MIDI slave");
            tapRow.setValue (juce::String (processor.getProject().internalBPM, 1) + " BPM");
            loopRow.setValue (processor.getProject().loopRestartsTrigs ? "Restart each pass"
                                                                      : "Count across passes");
        }

    private:
        GridTheoryProcessor& processor;
        GridTheoryEditor&    editor;
        ClickRow srcRow, tapRow, loopRow;
    };

    // -----------------------------------------------------------------------
    // DisplayTab — toggles for follow-page / follow-act / audition
    // -----------------------------------------------------------------------
    class DisplayTab : public juce::Component
    {
    public:
        explicit DisplayTab (GridTheoryEditor& e) : editor (e)
        {
            for (auto* r : { &auditionRow, &pageRow, &actRow, &scaleRow })
                addAndMakeVisible (r);
            auditionRow.onClick = [this] { editor.toggleAudition(); refresh(); };
            pageRow    .onClick = [this] { editor.toggleBlockPageFollow(); refresh(); };
            actRow     .onClick = [this] { editor.toggleFollowActiveAct(); refresh(); };
            scaleRow   .onClick = [this]
            {
                // Cycle 100 -> 115 -> 130 -> 150 -> 100. The editor scales
                // its whole content (fonts included) and grows the window.
                float s = editor.getUiScale();
                float next = s < 1.07f ? 1.15f
                           : s < 1.22f ? 1.30f
                           : s < 1.40f ? 1.50f
                                       : 1.00f;
                editor.setUiScale (next);
                refresh();
            };
            refresh();
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            r.removeFromTop (8);
            auditionRow.setBounds (r.removeFromTop (36));
            r.removeFromTop (4);
            pageRow    .setBounds (r.removeFromTop (36));
            r.removeFromTop (4);
            actRow     .setBounds (r.removeFromTop (36));
            r.removeFromTop (4);
            scaleRow   .setBounds (r.removeFromTop (36));
        }
        void refresh()
        {
            auditionRow.setValue (editor.isAuditionOn()              ? "On" : "Off");
            pageRow    .setValue (editor.isBlockPageFollowEnabled()  ? "On" : "Off");
            actRow     .setValue (editor.isFollowActiveActEnabled()  ? "On" : "Off");
            scaleRow   .setValue (juce::String (juce::roundToInt (editor.getUiScale() * 100.0f)) + "%");
        }

    private:
        GridTheoryEditor& editor;
        ClickRow auditionRow { "Audition on click",          "On"  };
        ClickRow pageRow     { "Block page follows playhead","Off" };
        ClickRow actRow      { "Grid follows active Act",    "Off" };
        ClickRow scaleRow    { "UI scale (click to cycle)",  "100%" };
    };

    // -----------------------------------------------------------------------
    // ControllersTab: Launchpad + LinnStrument. These settings are per
    // machine (ControllerHub keeps them in a global settings file), not per
    // song, so they are the same in every project.
    // -----------------------------------------------------------------------
    class ControllersTab : public juce::Component,
                           private juce::Timer
    {
    public:
        explicit ControllersTab (GridTheoryProcessor& p) : processor (p)
        {
            for (auto* r : { &lpRow, &lpDeviceRow, &ownerRow, &velRow, &scrollRow, &brightRow, &linnRow, &linnSizeRow, &linnChordRow })
                addAndMakeVisible (r);
            for (auto* l : { &lpStatus, &linnStatus })
            {
                addAndMakeVisible (l);
                l->setFont (juce::FontOptions (13.0f));
                l->setColour (juce::Label::textColourId, sectionLabel);
                l->setJustificationType (juce::Justification::centredLeft);
                l->setMinimumHorizontalScale (0.7f);
            }

            help.setMultiLine (true);
            help.setReadOnly (true);
            help.setCaretVisible (false);
            help.setScrollbarsShown (true);
            help.setFont (juce::FontOptions (12.5f));
            help.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xFF141414));
            help.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xFF2A2A2A));
            help.setColour (juce::TextEditor::textColourId, juce::Colour (0xFFB8B8B8));
            help.setText (
                "LAUNCHPAD (Pro MK3, X, Mini MK3, Pro 2015, MK2, S, Mini, original)\n"
                "STEP: 8 steps x 8 rows of the current Act. Tap = add (pad\n"
                "velocity), tap a note = remove, hold a note + tap further\n"
                "right on its row = length. Arrows page / scroll; Shift +\n"
                "arrows jump an octave or to the first / last page.\n"
                "KEYS: play the Act's scale (rows a fourth apart, root lit;\n"
                "chord-track tones glow green). REC records it, Arp mode\n"
                "arpeggiates it. Drum Acts get a 4x4 pad block.\n"
                "ACTS: top 2 rows pick Acts (hold one + tap another = copy),\n"
                "next 2 rows Blocks, then Mono/Poly/Drum/Arp, lengths\n"
                "8/16/32/64, and SEQ / SONG.\n"
                "\n"
                "Right column, top to bottom: REC, UNDO (Shift: redo),\n"
                "CLEAR (hold + pad: clear step; Shift: clear Act),\n"
                "DUPLICATE (Shift: halve), LENGTH (hold + pad), FOLLOW,\n"
                "FILL (hold), MUTE.\n"
                "Top row on X / Mini MK3 / MK2 / S / Mini / original: the\n"
                "4 arrows, then ACTS, STEP, KEYS, Shift (X: Session, Note,\n"
                "Custom, Capture MIDI; MK2 / S: session, user 1, user 2,\n"
                "mixer).\n"
                "Pro MK3: Shift, Left/Right (top), Up/Down (left column),\n"
                "Session = ACTS, Note = KEYS, Sequencer = STEP, Clear,\n"
                "Duplicate, Fixed Length = LENGTH, Record and Record Arm =\n"
                "REC, Mute; the Track Select row picks Acts A-H (Shift: I-P).\n"
                "Pro 2015: arrows on top, Session = ACTS, Note = KEYS,\n"
                "Device = STEP; Shift, Undo, Delete = CLEAR, Duplicate,\n"
                "Record and Record Arm = REC, Mute.\n"
                "Mini MK3, MK2, S, Mini and the original have no velocity\n"
                "(nor do the on-screen pads): their notes go in at the\n"
                "entry velocity. Hold Shift in STEP or KEYS and the pads\n"
                "show 8 levels as a staircase; tap a column to pick one\n"
                "(16 32 48 64 80 100 112 127), or set it here. NOTE > VEL\n"
                "edits notes afterwards. S / Mini / original show red,\n"
                "amber and green only.\n"
                "X and Mini MK3 scroll the view's name (and the Act letter)\n"
                "across the pads when it changes; any press stops it. They\n"
                "also take the brightness set here while Grid Theory has\n"
                "them, and get their own setting back when it lets go.\n"
                "\n"
                "Grid Theory drives the Launchpad's MIDI port directly. If\n"
                "your DAW also listens to that port, stop it doing so (in\n"
                "Logic: Settings > MIDI > Inputs) or pad presses reach the\n"
                "track as notes too. The dashed box on the grid shows what\n"
                "the pads are showing.\n"
                "\n"
                "LINNSTRUMENT\n"
                "Scale lights: play it into Grid Theory as usual; its note\n"
                "lights show the current Act's scale with the root (or the\n"
                "chord track's chord, while playing) as the accent. This\n"
                "replaces the LinnStrument's current note-lights setting.\n"
                "\n"
                "Grid surface: Grid Theory puts it in User Firmware Mode and\n"
                "it becomes a 16 x 8 step grid (a 200 uses its left 16\n"
                "columns, and all 25 in KEYS). Untick its port in your DAW\n"
                "(Logic: Settings > MIDI > Inputs) or the grid presses reach\n"
                "the track as notes. Turning this off, closing the plugin or\n"
                "holding OS Update in Global Settings gives the LinnStrument\n"
                "back.\n"
                "STEP: one bar of 16ths x 8 scale rows (Drum: 8 lanes). Press\n"
                "= add a note at the strike velocity, press a note = remove,\n"
                "press and SLIDE right = draw its length.\n"
                "NOTE: the steps as faders (rows 1-7 = 7 levels); the top row\n"
                "picks VEL GATE CHANCE NUDGE RATCHET COND SLIDE MUTE. Hold a\n"
                "column + press another = ramp.\n"
                "KEYS: chromatic, rows a fourth apart, scale tones blue, the\n"
                "root green, chord-track tones yellow. REC records it, Arp\n"
                "arpeggiates it. Drum: one lane per row.\n"
                "Left switches, bottom to top: Global Settings (unchanged),\n"
                "Split = REC, Switch 2 = UNDO (hold + cell = redo), Switch 1\n"
                "= CLEAR (hold + cell), Octave/Transpose = NAV (hold: top\n"
                "row pages + FOLLOW, rows below scroll up an octave / a row,\n"
                "centre recentres, then down a row / an octave, bottom row\n"
                "sets the Act length), Volume = MENU (tap: stays open, hold:\n"
                "only while held), Preset = KEYS, Per-Split Settings =\n"
                "STEP / NOTE.\n"
                "MENU, top row down: Acts A-P (hold one + press another =\n"
                "copy); Blocks; Mono Poly Drum Arp | 8 16 32 64 | step rates;\n"
                "undo redo | dup halve | SEQ SONG FILL MUTE | clear Act |\n"
                "START beat bass chords melody; GEN dice next thin/oct-\n"
                "thicken/oct+ mutate humanize rotate | chord follow off /\n"
                "transpose / snap, chord track, octave -/+; NOTE parameters |\n"
                "chord assist on, voicing, inversion; key C-B, scale -/+;\n"
                "STEP NOTE KEYS | FOLLOW.\n"
                "Size: firmware 2.3.4 does not report it, so set it here;\n"
                "newer firmware that answers the model query wins.");
            addAndMakeVisible (help);

            lpRow.onClick = [this]
            {
                ControllerHub::setLaunchpadEnabled (! ControllerHub::isLaunchpadEnabled());
                refresh();
            };
            lpDeviceRow.onClick = [this]
            {
                juce::PopupMenu menu;
                const auto cur = ControllerHub::getLaunchpadChoice();
                menu.addItem ("Auto (first Launchpad found)", true, cur.isEmpty(),
                              [this] { ControllerHub::setLaunchpadChoice ({}); refresh(); });
                menu.addSeparator();
                for (const auto& d : ControllerHub::findLaunchpadOutputs())
                    menu.addItem (d.name + "  (" + gridtheory::launchpad::modelName (gridtheory::launchpad::modelForPortName (d.name)) + ")",
                                  true, d.identifier == cur,
                                  [this, id = d.identifier] { ControllerHub::setLaunchpadChoice (id); refresh(); });
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&lpDeviceRow));
            };
            ownerRow.onClick = [this] { processor.getControllers().claim(); refresh(); };
            velRow.onClick = [this]
            {
                juce::PopupMenu menu;
                const int cur = ControllerHub::getEntryVelocity();
                for (int v : gridtheory::launchpad::kEntryVelocities)
                    menu.addItem (juce::String (v), true, v == cur,
                                  [this, v] { ControllerHub::setEntryVelocity (v); refresh(); });
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&velRow));
            };
            scrollRow.onClick = [this]
            {
                ControllerHub::setScrollNames (! ControllerHub::isScrollNamesOn());
                refresh();
            };
            brightRow.onClick = [this]
            {
                juce::PopupMenu menu;
                const int cur = ControllerHub::getBrightnessLevel();
                menu.addItem ("Device setting", true, cur == 0,
                              [this] { ControllerHub::setBrightnessLevel (0); refresh(); });
                for (int l = 1; l <= 8; ++l)
                    menu.addItem (juce::String (l) + " / 8", true, cur == l,
                                  [this, l] { ControllerHub::setBrightnessLevel (l); refresh(); });
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&brightRow));
            };
            linnRow.onClick = [this]
            {
                using LM = ControllerHub::LinnMode;
                juce::PopupMenu menu;
                const auto cur = ControllerHub::getLinnMode();
                menu.addItem ("Off", true, cur == LM::Off, [this] { ControllerHub::setLinnMode (LM::Off); refresh(); });
                menu.addItem ("Scale lights", true, cur == LM::ScaleLights,
                              [this] { ControllerHub::setLinnMode (LM::ScaleLights); refresh(); });
                menu.addItem ("Grid surface (step sequencer)", true, cur == LM::Grid,
                              [this] { ControllerHub::setLinnMode (LM::Grid); refresh(); });
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&linnRow));
            };
            linnSizeRow.onClick = [this]
            {
                using S = gridtheory::linnstrument::Size;
                ControllerHub::setLinnSize (ControllerHub::getLinnSize() == S::Linn128 ? S::Linn200 : S::Linn128);
                refresh();
            };
            linnChordRow.onClick = [this]
            {
                ControllerHub::setLinnChordAccent (! ControllerHub::isLinnChordAccent());
                refresh();
            };
            refresh();
            startTimerHz (2);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            r.removeFromTop (6);
            auto left = r.removeFromLeft (juce::jmax (300, r.getWidth() / 2));
            r.removeFromLeft (12);
            help.setBounds (r);

            auto row = [&left] (juce::Component& c, int h) { c.setBounds (left.removeFromTop (h)); left.removeFromTop (3); };
            row (lpRow, 28);
            row (lpDeviceRow, 28);
            row (ownerRow, 28);
            row (velRow, 28);
            row (scrollRow, 28);
            row (brightRow, 28);
            row (lpStatus, 32);
            left.removeFromTop (10);
            row (linnRow, 28);
            row (linnSizeRow, 28);
            row (linnChordRow, 28);
            row (linnStatus, 32);
        }

    private:
        void timerCallback() override { refresh(); }

        void refresh()
        {
            auto& hub = processor.getControllers();
            lpRow.setValue (ControllerHub::isLaunchpadEnabled() ? "On" : "Off");
            juce::String dev = "Auto";
            const auto choice = ControllerHub::getLaunchpadChoice();
            if (choice.isNotEmpty())
            {
                dev = "(not connected)";
                for (const auto& d : ControllerHub::findLaunchpadOutputs())
                    if (d.identifier == choice) dev = d.name;
            }
            lpDeviceRow.setValue (dev);
            ownerRow.setValue (hub.isOwner() ? "This one" : "Use here");
            velRow.setValue (juce::String (ControllerHub::getEntryVelocity()));
            scrollRow.setValue (ControllerHub::isScrollNamesOn() ? "On" : "Off");
            const int bl = ControllerHub::getBrightnessLevel();
            brightRow.setValue (bl == 0 ? juce::String ("Device") : juce::String (bl) + " / 8");
            lpStatus.setText (hub.getLaunchpadStatus(), juce::dontSendNotification);
            using LM = ControllerHub::LinnMode;
            const auto lm = ControllerHub::getLinnMode();
            linnRow.setValue (lm == LM::Off ? "Off" : lm == LM::ScaleLights ? "Scale lights" : "Grid surface");
            linnSizeRow.setValue (ControllerHub::getLinnSize() == gridtheory::linnstrument::Size::Linn200 ? "200" : "128");
            linnChordRow.setValue (ControllerHub::isLinnChordAccent() ? "On" : "Off");
            linnStatus.setText (hub.getLinnStatus(), juce::dontSendNotification);
        }

        GridTheoryProcessor& processor;
        ClickRow lpRow        { "Launchpad",                     "On" };
        ClickRow lpDeviceRow  { "Launchpad device",              "Auto" };
        ClickRow ownerRow     { "Hardware follows this window",  "This one" };
        ClickRow velRow       { "Entry velocity (no-velocity pads)", "100" };
        ClickRow scrollRow    { "Scroll view names (X, Mini MK3)", "On" };
        ClickRow brightRow    { "Brightness (X, Mini MK3)",      "Device" };
        ClickRow linnRow      { "LinnStrument",                  "Off" };
        ClickRow linnSizeRow  { "LinnStrument size",             "128" };
        ClickRow linnChordRow { "Accent the chord track's chord", "On" };
        juce::Label lpStatus, linnStatus;
        juce::TextEditor help;
    };

}

// ===========================================================================

SettingsPanel::SettingsPanel (GridTheoryProcessor& p, GridTheoryEditor& e)
    : processor (p), editor (e)
{
    addAndMakeVisible (tabs);
    tabs.setOutline (0);
    tabs.setIndent (8);
    tabs.setColour (juce::TabbedComponent::backgroundColourId, panelColour);
    tabs.setColour (juce::TabbedButtonBar::tabOutlineColourId, juce::Colour (0x00000000));

    auto tabColour = juce::Colour (0xFF1F1F1F);
    tabs.addTab ("Presets", tabColour, new PresetsTab (processor),    true);
    tabs.addTab ("MIDI",    tabColour, new MidiTab    (processor),    true);
    tabs.addTab ("Clock",   tabColour, new ClockTab   (processor, editor), true);
    // No "LFOs" tab any more — modulation moved out to the main UI's MOD page
    // (left rail > MOD, Source/UI/LfoPanel.cpp). It isn't a setting, it's part
    // of writing the pattern, and it was too buried in here.
    tabs.addTab ("Display", tabColour, new DisplayTab (editor),       true);
    tabs.addTab ("Controllers", tabColour, new ControllersTab (processor), true);

    addAndMakeVisible (closeBtn);
    closeBtn.onClick = [this] { if (onClose) onClose(); };

    // MIDI Panic — emergency-stop button. Lives on the bottom strip next to
    // Close so it's always reachable without diving into a tab. Bound to the
    // same APVTS parameter the title-bar Panic button used to drive.
    addAndMakeVisible (panicBtn);
    panicBtn.onClick = [this] {
        if (auto* p = processor.parameters.getParameter ("panic"))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (1.0f);
            p->setValueNotifyingHost (0.0f);
            p->endChangeGesture();
        }
    };

    setInterceptsMouseClicks (true, true);
}

SettingsPanel::~SettingsPanel() = default;

void SettingsPanel::paint (juce::Graphics& g)
{
    // Backdrop — dim the entire editor behind us.
    g.fillAll (overlayColour);

    // Settings panel container.
    g.setColour (panelColour);
    g.fillRoundedRectangle (panelBounds.toFloat(), (float) kCornerRadius);
    g.setColour (panelBorder);
    g.drawRoundedRectangle (panelBounds.toFloat().reduced (0.5f),
                            (float) kCornerRadius, 1.5f);

    // Title — important: don't mutate panelBounds here (resized() owns it).
    auto titleStrip = panelBounds.withHeight (44);
    g.setColour (textPrimary);
    g.setFont (juce::FontOptions ("Impact", 24.0f, juce::Font::plain));
    g.drawText ("SETTINGS",
                titleStrip.reduced (16, 8),
                juce::Justification::centredLeft);
}

void SettingsPanel::resized()
{
    // Center a fixed-ish panel inside the editor, leaving margin on all sides.
    auto bounds = getLocalBounds();
    int panelW = juce::jmin (780, bounds.getWidth() - 60);
    int panelH = juce::jmin (600, bounds.getHeight() - 60);
    panelBounds = juce::Rectangle<int> (
        (bounds.getWidth()  - panelW) / 2,
        (bounds.getHeight() - panelH) / 2,
        panelW,
        panelH);

    auto inner = panelBounds.reduced (12);
    inner.removeFromTop (44);                        // title strip
    auto bottom = inner.removeFromBottom (40);
    closeBtn.setBounds (bottom.removeFromRight (100).reduced (0, 4));
    bottom.removeFromRight (8);
    panicBtn.setBounds (bottom.removeFromLeft (110).reduced (0, 4));
    tabs.setBounds (inner);
}

void SettingsPanel::mouseDown (const juce::MouseEvent& e)
{
    // Click on the dim backdrop (outside the panel) closes the page.
    if (! panelBounds.contains (e.getPosition()))
        if (onClose) onClose();
}
