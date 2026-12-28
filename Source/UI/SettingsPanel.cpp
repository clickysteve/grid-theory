// SettingsPanel.cpp

#include "SettingsPanel.h"
#include "../PluginEditor.h"
#include "../PluginProcessor.h"
#include "Theme.h"
#include "../Controllers/ControllerHub.h"

namespace
{
    constexpr int kCornerRadius = 8;

    namespace ui = gridtheory::ui;
    const ui::ThemeColour overlayColour { &ui::Theme::overlay };   // dim the editor behind
    const ui::ThemeColour panelColour   { &ui::Theme::panelBg };
    const ui::ThemeColour panelBorder   { &ui::Theme::divider };
    const ui::ThemeColour sectionLabel  { &ui::Theme::textMuted };
    const ui::ThemeColour textPrimary   { &ui::Theme::textStrong };
    const ui::ThemeColour accentColour  { &ui::Theme::accent };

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
                g.setColour (ui::theme().control);
                g.fillRoundedRectangle (r.toFloat(), juce::jmin (4.0f, ui::theme().controlRadius));
            }
            g.setColour (textPrimary);
            r = r.reduced (10, 0);
            const auto& vf = ui::font (ui::Role::Mono, 15.0f, true);
            const int vw = juce::jmin (r.getWidth() * 3 / 5, juce::GlyphArrangement::getStringWidthInt (vf, value) + 4);
            g.setFont (ui::fontToFit (ui::Role::Ui, 15.0f, false, label, r.getWidth() - vw - 8));
            g.drawText (label, r.withTrimmedRight (vw + 8), juce::Justification::centredLeft);
            g.setColour (accentColour);
            g.setFont (vf);
            g.drawText (value, r.removeFromRight (vw), juce::Justification::centredRight);
        }
        void mouseDown  (const juce::MouseEvent&) override { if (onClick) onClick(); }
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit  (const juce::MouseEvent&) override { repaint(); }
        void setValue (juce::String v) { value = std::move (v); repaint(); }

        juce::String label, value;
        std::function<void()> onClick;
    };

    // A row with a slider in place of the value, for things set by ear.
    struct SliderRow : public juce::Component, public juce::SettableTooltipClient
    {
        SliderRow (juce::String l, double lo, double hi, const juce::String& suffix) : label (std::move (l))
        {
            slider.setSliderStyle (juce::Slider::LinearBar);
            slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 0, 0);
            slider.setRange (lo, hi, 1.0);
            slider.setTextValueSuffix (suffix);
            slider.setDoubleClickReturnValue (true, lo);
            slider.onValueChange = [this] { if (onChange) onChange ((int) slider.getValue()); };
            addAndMakeVisible (slider);
        }
        void resized() override { slider.setBounds (getLocalBounds().removeFromRight (juce::jmin (260, getWidth() / 2)).reduced (10, juce::jmax (0, (getHeight() - 26) / 2))); }
        void paint (juce::Graphics& g) override
        {
            const auto r = getLocalBounds().withRight (slider.getX()).reduced (10, 0);
            g.setColour (textPrimary);
            g.setFont (ui::fontToFit (ui::Role::Ui, 15.0f, false, label, r.getWidth()));
            g.drawText (label, r, juce::Justification::centredLeft);
        }
        juce::String label;
        juce::Slider slider;
        std::function<void (int)> onChange;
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
            list.setColour (juce::ListBox::backgroundColourId, ui::theme().inset);
            list.setRowHeight (26);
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
            r.removeFromTop (24);
            list.setBounds (r);
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (sectionLabel);
            g.setFont (ui::uiFont (14.0f));
            g.drawText ("Saved presets", 12, 50, getWidth() - 24, 18,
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
                g.setColour (selected ? ui::theme().onAccent : textPrimary.get());
                g.setFont (ui::uiFont (14.0f));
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
        MidiTab (GridTheoryProcessor& p, GridTheoryEditor& e)
            : processor (p), editor (e),
              outRow    ("MIDI output device",                       "(none)"),
              instrRow  ("Instrument: channel, drum notes, CC names", "None"),
              notesRow  ("Notes from Logic or a keyboard",            "Ignore"),
              inChRow   ("Note input channel",                       "Omni"),
              autoRow   ("Automation in use (click to clear)",       "None"),
              learnRow  (juce::String::fromUTF8 ("Learn next CC \xe2\x86\x92 Act select"),
                         juce::String::fromUTF8 ("\xe2\x80\x94"))
        {
            addAndMakeVisible (outRow);
            addAndMakeVisible (lateRow);
            addAndMakeVisible (instrRow);
            addAndMakeVisible (notesRow);
            addAndMakeVisible (inChRow);
            addAndMakeVisible (autoRow);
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
            lateRow .setBounds (r.removeFromTop (36));
            r.removeFromTop (4);
            instrRow.setBounds (r.removeFromTop (36));
            r.removeFromTop (4);
            notesRow.setBounds (r.removeFromTop (36));
            r.removeFromTop (4);
            inChRow .setBounds (r.removeFromTop (36));
            r.removeFromTop (4);
            learnRow.setBounds (r.removeFromTop (36));
            r.removeFromTop (4);
            autoRow .setBounds (r.removeFromTop (36));
        }

        void visibilityChanged() override { if (isVisible()) refresh(); }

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

            notesRow.onClick = [this]
            {
                using NI = gridtheory::Project::NoteInput;
                juce::PopupMenu menu;
                const auto cur = processor.getProject().noteInput;
                auto add = [&] (NI v, const char* text)
                {
                    menu.addItem (text, true, cur == v, [this, v]
                    {
                        { ScopedStateLock sl (processor.getStateLock());
                          processor.getProject().noteInput = v; }
                        processor.markStateDirty();
                        refresh();
                    });
                };
                add (NI::Ignore,         "Ignore");
                add (NI::PlayThrough,    "Play through: heard beside the pattern");
                menu.addSectionHeader ("Notes control the pattern");
                add (NI::Transpose,      "Transpose: Logic's C3 plays it as written");
                add (NI::TransposeInKey, "Transpose in key: the key note plays it as written");
                add (NI::ChooseAct,      "Choose Act: Logic's C1 to D#2 start Acts A to P");
                add (NI::Restart,        "Restart: each key goes back to step 1");
                add (NI::Step,           "Step: each key plays the next step");
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&notesRow));
            };
            instrRow.onClick = [this] { juce::Component::SafePointer<MidiTab> safe (this); editor.showInstrumentMenu (instrRow, [safe] { if (safe != nullptr) safe->refresh(); }); };
            autoRow.onClick = [this] { processor.resetLiveMods(); refresh(); };

            outRow  .onClick = makeOutAction;
            lateRow.onChange = [this] (int ms) { processor.setMidiOutDelayMs (ms); };
            for (juce::SettableTooltipClient* t : { (juce::SettableTooltipClient*) &lateRow, (juce::SettableTooltipClient*) &lateRow.slider })
                t->setTooltip ("Grid Theory sends to this device itself, so Logic's plug-in delay compensation "
                               "cannot hold those notes back with the rest of the song. If the device plays early, "
                               "turn this up until it sits right. Double-click for none.");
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
            lateRow.slider.setValue (processor.getMidiOutDelayMs(), juce::dontSendNotification);
            lateRow.slider.setEnabled (curId.isNotEmpty());
            const auto instr = processor.getProject().instrument;
            instrRow.setValue (instr.isEmpty() ? juce::String ("None") : instr);

            static const char* const kNoteInputNames[] =
                { "Ignore", "Play through", "Transpose", "Transpose in key", "Choose Act", "Restart", "Step" };
            notesRow.setValue (kNoteInputNames[juce::jlimit (0, 6, (int) processor.getProject().noteInput)]);
            const auto autos = processor.activeLiveMods();
            autoRow.setValue (autos.isEmpty() ? juce::String ("None")
                              : autos.size() <= 2 ? autos.joinIntoString (", ")
                                                  : juce::String (autos.size()) + " controls");

            int curCh = processor.getProject().arpInputChannel;
            inChRow.setValue (curCh == 0 ? "Omni" : "Ch " + juce::String (curCh));

            int cc = processor.getProject().ccForActSelect;
            bool learning = processor.getProject().learnNextCC;
            learnRow.setValue (learning ? juce::String::fromUTF8 ("Listening\xe2\x80\xa6")
                                        : (cc < 0 ? juce::String::fromUTF8 ("\xe2\x80\x94")
                                                  : "CC " + juce::String (cc)));
        }

        GridTheoryProcessor& processor;
        GridTheoryEditor& editor;
        ClickRow outRow, instrRow, notesRow, inChRow, learnRow, autoRow;
        SliderRow lateRow { "Send later, to line up with Logic", 0.0, (double) GridTheoryProcessor::kMaxMidiOutDelayMs, " ms" };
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
    // Custom palette: six role swatches (desktop, paper, ink, dim, activity,
    // selection). Click a swatch to edit it live in a colour picker; "from"
    // copies one of the Slop Factory palettes in as a starting point. Editing
    // switches to the Custom theme. A contrast note follows slopfactory-core's
    // rule of thumb (ink at least 4.5:1 on paper).
    // -----------------------------------------------------------------------
    class RoleColourEditor : public juce::Component, private juce::ChangeListener
    {
    public:
        RoleColourEditor (juce::Colour start, std::function<void (juce::Colour)> cb)
            : onChange (std::move (cb))
        {
            selector.setCurrentColour (start, juce::dontSendNotification);
            selector.addChangeListener (this);
            addAndMakeVisible (selector);
            setSize (260, 280);
        }
        ~RoleColourEditor() override { selector.removeChangeListener (this); }
        void resized() override { selector.setBounds (getLocalBounds()); }

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override
        {
            if (onChange) onChange (selector.getCurrentColour());
        }
        juce::ColourSelector selector { juce::ColourSelector::showColourAtTop
                                      | juce::ColourSelector::showSliders
                                      | juce::ColourSelector::showColourspace };
        std::function<void (juce::Colour)> onChange;
    };

    // Rows of the Custom palette: the six roles, then a colour per mode and
    // per drum sound (both optional: an unset one follows ink / the Drum
    // colour and is drawn as a letter in an empty frame).
    class PaletteRow : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit PaletteRow (GridTheoryEditor& e) : editor (e) {}

        static constexpr int kHeight = 120;

        void paint (juce::Graphics& g) override
        {
            const auto& t = ui::theme();
            auto r = getLocalBounds().reduced (10, 0);
            g.setColour (textPrimary);
            g.setFont (ui::uiFont (15.0f));
            g.drawText ("Custom palette", r.withHeight (36), juce::Justification::centredLeft);

            for (int i = 0; i < ui::kNumPaletteRoles; ++i)
                drawSwatch (g, swatch (kRoles, i), ui::paletteColour (ui::customThemeIndex(), (ui::PaletteRole) i),
                            true, {}, hover == i);
            drawBox (g, fromBox (kRoles), "from", hover == kFromId);

            const auto ink   = ui::paletteColour (ui::customThemeIndex(), ui::PaletteRole::Ink);
            const auto paper = ui::paletteColour (ui::customThemeIndex(), ui::PaletteRole::Paper);
            const float cr = ui::contrastRatio (ink, paper);
            juce::String note = "Ink on paper " + juce::String (cr, 1) + ":1";
            if (cr < 4.5f) note << "  (low: aim for 4.5:1 or more)";
            g.setColour (sectionLabel);
            g.setFont (ui::font (ui::Role::Caption, 13.0f));
            g.drawText (note, r.withTrimmedTop (32).withHeight (18), juce::Justification::centredLeft);

            g.setColour (textPrimary);
            g.setFont (ui::uiFont (14.0f));
            g.drawText ("Mode colours (button + notes)", r.withY (lineY (kModes)).withHeight (22),
                        juce::Justification::centredLeft);
            g.drawText ("Drum sounds", r.withY (lineY (kDrums)).withHeight (22),
                        juce::Justification::centredLeft);
            for (int i = 0; i < ui::kNumModeSlots; ++i)
            {
                const auto v = ui::customModeColour (i);
                drawSwatch (g, swatch (kModes, i), v != 0 ? juce::Colour (v) : ink, v != 0,
                            juce::String (ui::modeSlotName (i)).substring (0, 1), hover == kModeId + i);
            }
            drawBox (g, fromBox (kModes), "set", hover == kSetId);
            for (int i = 0; i < ui::kNumDrumSlots; ++i)
            {
                const auto v = ui::customDrumColour (i);
                drawSwatch (g, swatch (kDrums, i), juce::Colour (drumShown (i)), v != 0,
                            drumAbbrev (i), hover == kDrumId + i);
            }
            juce::ignoreUnused (t);
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            const int h = hitTestId (e.getPosition());
            if (h != hover)
            {
                hover = h;
                juce::String tip;
                if (h >= 0 && h < ui::kNumPaletteRoles) tip = ui::paletteRoleName ((ui::PaletteRole) h);
                else if (h == kFromId) tip = "Start from a palette";
                else if (h == kSetId)  tip = "Fill every mode and drum sound with Classic's colours, or clear them";
                else if (h >= kModeId && h < kModeId + ui::kNumModeSlots)
                    tip = juce::String (ui::modeSlotName (h - kModeId))
                        + ": its rail button, its notes and its pads. Right-click to follow ink.";
                else if (h >= kDrumId && h < kDrumId + ui::kNumDrumSlots)
                    tip = juce::String (ui::drumSlotName (h - kDrumId))
                        + ": that lane's notes, label and pads. Right-click to follow the Drum colour.";
                setTooltip (tip);
                repaint();
            }
        }
        void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            const int h = hitTestId (e.getPosition());
            const bool menu = e.mods.isPopupMenu();
            if (h >= 0 && h < ui::kNumPaletteRoles) { editColour (h); return; }
            if (h == kFromId) { showFromMenu(); return; }
            if (h == kSetId)  { showSetMenu();  return; }
            if (h >= kModeId && h < kModeId + ui::kNumModeSlots)
            {
                if (menu) clearSlot (h); else editColour (h);
                return;
            }
            if (h >= kDrumId && h < kDrumId + ui::kNumDrumSlots)
            {
                if (menu) clearSlot (h); else editColour (h);
            }
        }

        std::function<void()> onChanged;

    private:
        enum Line { kRoles, kModes, kDrums };
        static constexpr int kFromId = 99, kSetId = 98, kModeId = 100, kDrumId = 200;

        static int lineY (Line l) { return l == kRoles ? 7 : l == kModes ? 58 : 88; }
        static int countOf (Line l)
        {
            return l == kRoles ? ui::kNumPaletteRoles : l == kModes ? ui::kNumModeSlots : ui::kNumDrumSlots;
        }
        juce::Rectangle<int> swatch (Line l, int i) const
        {
            const int size = 22, gap = 6;
            // Every line ends where the role swatches end, left of the box column.
            const int right = getWidth() - 10 - 52 - 10;
            const int x0 = right - countOf (l) * (size + gap) + gap;
            return { x0 + i * (size + gap), lineY (l), size, size };
        }
        juce::Rectangle<int> fromBox (Line l) const { return { getWidth() - 10 - 52, lineY (l), 52, 22 }; }

        int hitTestId (juce::Point<int> p) const
        {
            for (int i = 0; i < ui::kNumPaletteRoles; ++i) if (swatch (kRoles, i).contains (p)) return i;
            for (int i = 0; i < ui::kNumModeSlots; ++i)    if (swatch (kModes, i).contains (p)) return kModeId + i;
            for (int i = 0; i < ui::kNumDrumSlots; ++i)    if (swatch (kDrums, i).contains (p)) return kDrumId + i;
            if (fromBox (kRoles).contains (p)) return kFromId;
            if (fromBox (kModes).contains (p)) return kSetId;
            return -1;
        }

        static juce::String drumAbbrev (int i)
        {
            static const char* a[] = { "K", "S", "CH", "OH", "TL", "TR", "FX", "CP", "CR", "RD" };
            return a[juce::jlimit (0, ui::kNumDrumSlots - 1, i)];
        }
        // What a drum swatch shows: its own colour, else the Drum colour, else ink.
        static juce::uint32 drumShown (int i)
        {
            if (const auto v = ui::customDrumColour (i)) return v;
            if (const auto d = ui::customModeColour (2)) return d;
            return ui::paletteColour (ui::customThemeIndex(), ui::PaletteRole::Ink).getARGB();
        }

        static void drawSwatch (juce::Graphics& g, juce::Rectangle<int> sw, juce::Colour c, bool set,
                                const juce::String& text, bool hot)
        {
            // A letter swatch is filled once it has a colour of its own; one
            // that follows another colour is just its letter in a frame.
            const auto& t = ui::theme();
            const bool hollow = ! set && text.isNotEmpty();
            const auto ground = hollow ? t.panelBg : c;
            g.setColour (ground);
            g.fillRect (sw);
            if (text.isNotEmpty())
            {
                const bool dark = ui::contrastRatio (juce::Colours::black, ground) >= ui::contrastRatio (juce::Colours::white, ground);
                g.setColour (hollow ? t.text : dark ? juce::Colours::black : juce::Colours::white);
                g.setFont (ui::font (ui::Role::Ui, 13.0f));
                g.drawText (text, sw, juce::Justification::centred, false);
            }
            g.setColour (t.text);
            g.drawRect (sw, hot ? 2 : 1);
        }
        static void drawBox (juce::Graphics& g, juce::Rectangle<int> b, const juce::String& label, bool hot)
        {
            g.setColour (ui::theme().text);
            g.drawRect (b, hot ? 2 : 1);
            g.setFont (ui::font (ui::Role::Mono, 13.0f));
            g.drawText (label, b, juce::Justification::centred);
        }

        // Editing the palette selects the Custom theme.
        static void applyCustom (GridTheoryEditor& ed)
        {
            if (ui::themeIndex() != ui::customThemeIndex())
                ed.setThemeIndex (ui::customThemeIndex());
            else
                ed.applyLook();
        }

        // id: a role (0..5), a mode (kModeId + i) or a drum sound (kDrumId + i).
        static juce::Colour currentColour (int id)
        {
            if (id >= kDrumId) return juce::Colour (drumShown (id - kDrumId));
            if (id >= kModeId)
            {
                const auto v = ui::customModeColour (id - kModeId);
                return v != 0 ? juce::Colour (v) : ui::paletteColour (ui::customThemeIndex(), ui::PaletteRole::Ink);
            }
            return ui::paletteColour (ui::customThemeIndex(), (ui::PaletteRole) id);
        }
        static void store (int id, juce::Colour c)
        {
            const auto argb = c.withAlpha (1.0f).getARGB();
            if (id >= kDrumId)      ui::setCustomDrumColour (id - kDrumId, argb);
            else if (id >= kModeId) ui::setCustomModeColour (id - kModeId, argb);
            else                    ui::setCustomColour ((ui::PaletteRole) id, c);
        }

        void editColour (int id)
        {
            juce::Component::SafePointer<GridTheoryEditor> ed (&editor);
            juce::Component::SafePointer<PaletteRow> self (this);
            auto content = std::make_unique<RoleColourEditor> (
                currentColour (id),
                [ed, self, id] (juce::Colour c)
                {
                    if (ed == nullptr) return;
                    store (id, c);
                    applyCustom (*ed);
                    if (self != nullptr && self->onChanged) self->onChanged();
                });
            const auto area = id >= kDrumId ? swatch (kDrums, id - kDrumId)
                            : id >= kModeId ? swatch (kModes, id - kModeId)
                                            : swatch (kRoles, id);
            // Parent the call-out to the editor's window, so it closes with
            // the plugin UI instead of outliving it on the desktop.
            auto* top = getTopLevelComponent();
            juce::CallOutBox::launchAsynchronously (std::move (content), top->getLocalArea (this, area), top);
        }

        void clearSlot (int id)
        {
            if (id >= kDrumId) ui::setCustomDrumColour (id - kDrumId, 0);
            else               ui::setCustomModeColour (id - kModeId, 0);
            applyCustom (editor);
            if (onChanged) onChanged();
        }

        void showFromMenu()
        {
            juce::PopupMenu menu;
            juce::Component::SafePointer<GridTheoryEditor> ed (&editor);
            juce::Component::SafePointer<PaletteRow> self (this);
            for (int i = 1; i < ui::customThemeIndex(); ++i)   // palettes + Stage
                menu.addItem (ui::themeName (i), [ed, self, i]
                {
                    if (ed == nullptr) return;
                    ui::copyPaletteToCustom (i);
                    applyCustom (*ed);
                    if (self != nullptr && self->onChanged) self->onChanged();
                });
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
        }

        void showSetMenu()
        {
            juce::PopupMenu menu;
            juce::Component::SafePointer<GridTheoryEditor> ed (&editor);
            juce::Component::SafePointer<PaletteRow> self (this);
            auto run = [ed, self] (void (*fn)())
            {
                return [ed, self, fn]
                {
                    if (ed == nullptr) return;
                    fn();
                    applyCustom (*ed);
                    if (self != nullptr && self->onChanged) self->onChanged();
                };
            };
            menu.addItem ("Classic colours for every mode and drum", run (&ui::setCustomExtrasToClassic));
            menu.addItem ("Clear all (follow ink)", run (&ui::clearCustomExtras));
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
        }

        GridTheoryEditor& editor;
        int hover = -1;
    };

    // -----------------------------------------------------------------------
    class DisplayTab : public juce::Component
    {
    public:
        explicit DisplayTab (GridTheoryEditor& e) : editor (e)
        {
            for (juce::Component* r : { (juce::Component*) &auditionRow, (juce::Component*) &pageRow,
                                        (juce::Component*) &actRow, (juce::Component*) &clickRow, (juce::Component*) &explainRow,
                                        (juce::Component*) &linesRow, (juce::Component*) &gapsRow,
                                        (juce::Component*) &scaleRow, (juce::Component*) &lookRow, (juce::Component*) &themeRow, (juce::Component*) &paletteRow })
                addAndMakeVisible (r);
            paletteRow.onChanged = [this] { refresh(); };
            themeRow.onClick = [this]
            {
                // Per machine, not per project. Stage (default) and Classic, then the Slop
                // Factory palettes, then Custom.
                juce::PopupMenu menu;
                juce::Component::SafePointer<DisplayTab> safe (this);
                auto add = [&] (int i)
                {
                    menu.addItem (ui::themeName (i), true, ui::themeIndex() == i, [safe, i]
                    {
                        if (safe == nullptr) return;
                        auto& ed = safe->editor;
                        ed.setThemeIndex (i);         // may rebuild the panel
                        if (safe != nullptr) safe->refresh();
                    });
                };
                add (ui::stageThemeIndex());
                add (0);
                menu.addSectionHeader ("Slop Factory");
                for (int i = 1; i < ui::stageThemeIndex(); ++i)
                    add (i);
                menu.addSeparator();
                add (ui::customThemeIndex());
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&themeRow));
            };
            lookRow.onClick = [this]
            {
                juce::Component::SafePointer<DisplayTab> safe (this);
                ui::setPixelLook (! ui::pixelLook());
                editor.applyLook();
                if (safe != nullptr) safe->refresh();
            };
            auditionRow.onClick = [this] { editor.toggleAudition(); refresh(); };
            pageRow    .onClick = [this] { editor.toggleBlockPageFollow(); refresh(); };
            actRow     .onClick = [this] { editor.toggleFollowActiveAct(); refresh(); };
            clickRow   .onClick = [this] { ui::setClickSelects (! ui::clickSelects()); refresh(); };
            explainRow .onClick = [this] { ui::setExplainNotes (! ui::explainNotes()); refresh(); };
            linesRow   .onClick = [this]
            {
                juce::PopupMenu menu;
                juce::Component::SafePointer<DisplayTab> safe (this);
                for (int n = 1; n <= 4; ++n)
                    menu.addItem (n == 1 ? juce::String ("Off") : juce::String (n) + " parts", true, juce::jmax (1, ui::stepLines()) == n, [safe, n]
                    {
                        if (safe == nullptr) return;
                        ui::setStepLines (n);
                        safe->editor.repaint();
                        safe->refresh();
                    });
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&linesRow));
            };
            gapsRow    .onClick = [this]
            {
                ui::setShowNoteGaps (! ui::showNoteGaps());
                editor.repaint();
                refresh();
            };
            scaleRow   .onClick = [this]
            {
                // The editor scales its whole content (fonts included) and
                // grows the window.
                juce::PopupMenu menu;
                juce::Component::SafePointer<DisplayTab> safe (this);
                const int now = juce::roundToInt (editor.getUiScale() * 100.0f);
                for (int pc : { 100, 115, 130, 150 })
                    menu.addItem (juce::String (pc) + "%", true, now == pc, [safe, pc]
                    {
                        if (safe == nullptr) return;
                        safe->editor.setUiScale ((float) pc / 100.0f);
                        if (safe != nullptr) safe->refresh();
                    });
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&scaleRow));
            };
            refresh();
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            r.removeFromTop (8);
            // Ten rows + the palette: rows tighten so all of it fits the
            // smallest window.
            const int space = r.getHeight() - PaletteRow::kHeight;
            const int gap   = space < 10 * 26 ? 1 : 4;
            const int rowH  = juce::jlimit (18, 36, space / 10 - gap);
            auditionRow.setBounds (r.removeFromTop (rowH));
            r.removeFromTop (gap);
            pageRow    .setBounds (r.removeFromTop (rowH));
            r.removeFromTop (gap);
            actRow     .setBounds (r.removeFromTop (rowH));
            r.removeFromTop (gap);
            clickRow   .setBounds (r.removeFromTop (rowH));
            r.removeFromTop (gap);
            explainRow .setBounds (r.removeFromTop (rowH));
            r.removeFromTop (gap);
            linesRow   .setBounds (r.removeFromTop (rowH));
            r.removeFromTop (gap);
            gapsRow    .setBounds (r.removeFromTop (rowH));
            r.removeFromTop (gap);
            scaleRow   .setBounds (r.removeFromTop (rowH));
            r.removeFromTop (gap);
            lookRow    .setBounds (r.removeFromTop (rowH));
            r.removeFromTop (gap);
            themeRow   .setBounds (r.removeFromTop (rowH));
            r.removeFromTop (gap);
            paletteRow .setBounds (r.removeFromTop (PaletteRow::kHeight));
        }
        void refresh()
        {
            auditionRow.setValue (editor.isAuditionOn()              ? "On" : "Off");
            pageRow    .setValue (editor.isBlockPageFollowEnabled()  ? "On" : "Off");
            actRow     .setValue (editor.isFollowActiveActEnabled()  ? "On" : "Off");
            clickRow   .setValue (ui::clickSelects() ? "Selects it" : "Removes it");
            explainRow .setValue (ui::explainNotes() ? "On" : "Off");
            linesRow   .setValue (ui::stepLines() < 2 ? juce::String ("Off") : juce::String (ui::stepLines()) + " parts");
            gapsRow    .setValue (ui::showNoteGaps()                 ? "On" : "Off");
            scaleRow   .setValue (juce::String (juce::roundToInt (editor.getUiScale() * 100.0f)) + "%");
            lookRow    .setValue (ui::pixelLook() ? "Pixel" : "Bold");
            themeRow   .setValue (ui::themeName (ui::themeIndex()));
            paletteRow .repaint();
        }

    private:
        GridTheoryEditor& editor;
        ClickRow auditionRow { "Audition on click",          "On"  };
        ClickRow pageRow     { "Block strip: turn to the page that is playing", "Off" };
        ClickRow actRow      { "Grid: show the Act that is playing", "Off" };
        ClickRow clickRow    { "Click on a note",            "Removes it" };
        ClickRow explainRow  { "Explain a note when the mouse rests on it", "On" };
        ClickRow linesRow    { "Lines inside steps (note ends snap)", "Off" };
        ClickRow lookRow     { "Lettering and frames (every theme but Classic)", "Bold" };
        ClickRow gapsRow     { "Mark the silence after short notes", "Off" };
        ClickRow scaleRow    { "UI scale",                   "100%" };
        ClickRow themeRow    { "Theme",                      "Stage" };
        PaletteRow paletteRow { editor };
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
            for (auto* r : { &lpRow, &lpDeviceRow, &ownerRow, &velRow, &keysRow, &scrollRow, &brightRow, &padColRow, &followRow, &linnRow, &linnSizeRow, &linnChordRow })
                addAndMakeVisible (r);
            for (auto* l : { &lpStatus, &linnStatus })
            {
                addAndMakeVisible (l);
                l->setFont (ui::uiFont (14.0f));
                l->setColour (juce::Label::textColourId, sectionLabel);
                l->setJustificationType (juce::Justification::centredLeft);
                l->setMinimumHorizontalScale (1.0f);
            }

            help.setMultiLine (true);
            help.setReadOnly (true);
            help.setCaretVisible (false);
            help.setScrollbarsShown (true);
            help.setFont (ui::uiFont (14.0f));
            help.setColour (juce::TextEditor::backgroundColourId, ui::theme().inset);
            help.setColour (juce::TextEditor::outlineColourId, ui::theme().dividerSoft);
            help.setColour (juce::TextEditor::textColourId, ui::theme().text);
            help.setText (
                "LAUNCHPAD (Pro MK3, X, Mini MK3, Pro 2015, MK2, S, Mini, original)\n\n"
                "STEP: 8 steps x 8 rows of the current Act. Tap = add (pad velocity), tap a note = "
                "remove, hold a note + tap further right on its row = length (turn the page with Right first for a longer one). Keep holding a note and "
                "three rows offer: always and 90 to 10% chance; pass 1-2 of 2, pass 1-3 of 3, FILL, "
                "not FILL; pass 1-4 of 4, first and last of 8, first pass, not first pass. Chance is "
                "that note's, a condition is the whole step's. Arrows page / scroll; Shift + arrows "
                "jump an octave or to the first / last page. Hold LENGTH: a pad ends the Act there, "
                "Left / Right remove or add 8 steps.\n\n"
                "KEYS: play notes. Each octave has its own colour, bright on the key note, so pads of "
                "one colour are in one octave. Hold a pad and every other pad with that note lights "
                "dark green. SCALE's second row from the bottom picks one of six layouts (also here: "
                "KEYS layout). Chord-track tones glow green. REC records it, Arp mode arpeggiates it. "
                "Drum Acts get a 4x4 pad block.\n\n"
                "ACTS: top 2 rows pick Acts (hold one + tap another = copy), next 2 rows Blocks, then"
                " Mono/Poly/Drum/Arp, lengths 8/16/32/64, and SEQ / SONG.\n\n"
                "COLOURS: \"Match theme\" lights the pads like the grid: Stage = white notes, a green"
                " playhead, the current Act in red (Classic always uses the mode colours). Polymeter "
                "lanes show their own playhead and go dark past their end; muted steps dim; notes "
                "with a condition or under 100% chance breathe; the step-record cursor and the "
                "Inspector's note light up too.\n\n"
                "Right column, top to bottom: REC, UNDO (Shift: redo), CLEAR (hold + pad: clear step;"
                " Shift: clear Act), DUPLICATE (Shift: halve), LENGTH (hold + pad), FOLLOW, HEAR "
                "(notes sound when you place them; Shift: FILL while held), PLAY (Shift: mute).\n\n"
                "PLAY starts and stops Logic once you let it: in the project, File > Project Settings > "
                "Synchronization > MIDI, tick Listen to MMC Input. Its MIDI port is called Grid Theory "
                "Transport; leave that one ticked in Settings > MIDI > Inputs.\n\n"
                "Top row on X / Mini MK3 / MK2 / S / Mini / original: the 4 arrows, then ACTS, STEP, "
                "KEYS, Shift (X: Session, Note, Custom, Capture MIDI; MK2 / S: session, user 1, user "
                "2, mixer).\n\n"
                "Pro MK3: Shift, Left/Right (top), Up/Down (left column), Session = ACTS, Note = "
                "KEYS, Sequencer = STEP, Clear, Duplicate, Fixed Length = LENGTH, Record and Record "
                "Arm = REC, Mute; the Track Select row picks Acts A-H (Shift: I-P).\n\n"
                "Pro 2015: arrows on top, Session = ACTS, Note = KEYS, Device = STEP; Shift, Undo, "
                "Delete = CLEAR, Duplicate, Record and Record Arm = REC, Mute.\n\n"
                "Mini MK3, MK2, S, Mini and the original have no velocity (nor do the on-screen "
                "pads): their notes go in at the entry velocity. Hold Shift in STEP or KEYS and the "
                "pads show 8 levels as a staircase; tap a column to pick one (16 32 48 64 80 100 112 "
                "127), or set it here. NOTE > VEL edits notes afterwards. S / Mini / original show "
                "red, amber and green only.\n\n"
                "When the view changes, its name shows on the pads for about a second. Any press ends "
                "it, and Show view names on the pads turns it off.\n\n"
                "X and Mini MK3 take the brightness set here while Grid Theory has them, and get their own setting back when it lets go.\n\n"
                "Grid Theory drives the Launchpad's MIDI port directly. If your DAW also listens to "
                "that port, stop it doing so (in Logic: Settings > MIDI > Inputs) or pad presses "
                "reach the track as notes too. The dashed box on the grid shows what the pads are "
                "showing.\n\n"
                "LINNSTRUMENT\n\n"
                "Scale lights: play it into Grid Theory as usual; its note lights show the current "
                "Act's scale with the root (or the chord track's chord, while playing) as the accent."
                " This replaces the LinnStrument's current note-lights setting.\n\n"
                "Grid surface: Grid Theory puts it in User Firmware Mode and it becomes a 16 x 8 step"
                " grid (a 200 uses its left 16 columns, and all 25 in KEYS). Untick its port in your "
                "DAW (Logic: Settings > MIDI > Inputs) or the grid presses reach the track as notes. "
                "Turning this off, closing the plugin or holding OS Update in Global Settings gives "
                "the LinnStrument back.\n\n"
                "STEP: one bar of 16ths x 8 scale rows (Drum: 8 lanes). Press = add a note at the "
                "strike velocity, press a note = remove, press and SLIDE right = draw its length.\n\n"
                "NOTE: the steps as faders (rows 1-7 = 7 levels); the top row picks VEL GATE CHANCE "
                "NUDGE RATCHET COND SLIDE MUTE. Hold a column + press another = ramp.\n\n"
                "KEYS: chromatic, rows a fourth apart, scale tones blue, the root green, chord-track "
                "tones yellow. REC records it, Arp arpeggiates it. Drum: one lane per row.\n\n"
                "Left switches, bottom to top: Global Settings (unchanged), Split = REC, Switch 2 = "
                "UNDO (hold + cell = redo), Switch 1 = CLEAR (hold + cell), Octave/Transpose = NAV "
                "(hold: top row pages + FOLLOW, rows below scroll up an octave / a row, centre "
                "recentres, then down a row / an octave, bottom row sets the Act length), Volume = "
                "MENU (tap: stays open, hold: only while held), Preset = KEYS, Per-Split Settings = "
                "STEP / NOTE.\n\n"
                "MENU, top row down: Acts A-P (hold one + press another = copy); Blocks; Mono Poly "
                "Drum Arp | 8 16 32 64 | step rates; undo redo | dup halve | SEQ SONG FILL MUTE | "
                "clear Act | START beat bass chords melody; GEN dice next thin/oct-thicken/oct+ "
                "mutate humanize rotate | chord follow off / transpose / snap, chord track, octave "
                "-/+; NOTE parameters | chord assist on, voicing, inversion; key C-B, scale -/+; STEP"
                " NOTE KEYS | FOLLOW.\n\n"
                "Size: firmware 2.3.4 does not report it, so set it here; newer firmware that answers"
                " the model query wins.");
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
            keysRow.onClick = [this]
            {
                juce::PopupMenu menu;
                using namespace gridtheory::launchpad;
                static const char* what[kNumKeysLayouts] = { "only the scale, notes repeat from row to row", "only the scale, each row the next octave",
                                                             "every semitone, a fourth up each row", "whole tones across, fifths on the diagonal",
                                                             "triads are three pads that touch", "white keys with the black keys above" };
                for (int i = 0; i < kNumKeysLayouts; ++i)
                    menu.addItem (juce::String (keysLayoutLabel ((KeysLayout) i)) + ": " + what[i], true, i == (int) ControllerHub::getKeysLayout(),
                                  [this, i] { ControllerHub::setKeysLayout ((KeysLayout) i); refresh(); });
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&keysRow));
            };
            scrollRow.onClick = [this]
            {
                ControllerHub::setScrollNames (! ControllerHub::isScrollNamesOn());
                refresh();
            };
            padColRow.onClick = [this]
            {
                ControllerHub::setPadsMatchTheme (! ControllerHub::isPadsMatchTheme());
                refresh();
            };
            followRow.onClick = [this]
            {
                ControllerHub::setPadsFollow (! ControllerHub::isPadsFollow());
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
            auto left = r.removeFromLeft (juce::jmax (330, r.getWidth() / 2));
            r.removeFromLeft (12);
            help.setBounds (r);

            auto row = [&left] (juce::Component& c, int h) { c.setBounds (left.removeFromTop (h)); left.removeFromTop (3); };
            // Twelve rows + two status notes: rows tighten in the smallest window.
            const int h = juce::jlimit (17, 28, (left.getHeight() - 2 * 45 - 10) / 12 - 3);
            row (lpRow, h);
            row (lpDeviceRow, h);
            row (ownerRow, h);
            row (velRow, h);
            row (keysRow, h);
            row (scrollRow, h);
            row (brightRow, h);
            row (padColRow, h);
            row (followRow, h);
            row (lpStatus, 42);
            left.removeFromTop (10);
            row (linnRow, h);
            row (linnSizeRow, h);
            row (linnChordRow, h);
            row (linnStatus, 42);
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
            keysRow.setValue (gridtheory::launchpad::keysLayoutLabel (ControllerHub::getKeysLayout()));
            scrollRow.setValue (ControllerHub::isScrollNamesOn() ? "On" : "Off");
            const int bl = ControllerHub::getBrightnessLevel();
            brightRow.setValue (bl == 0 ? juce::String ("Device") : juce::String (bl) + " / 8");
            padColRow.setValue (ControllerHub::isPadsMatchTheme() ? "Match theme" : "Mode colours");
            followRow.setValue (ControllerHub::isPadsFollow() ? "On" : "Off");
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
        ClickRow keysRow      { "KEYS layout (Launchpad)", "In key" };
        ClickRow scrollRow    { "Show view names on the pads", "On" };
        ClickRow brightRow    { "Brightness (X, Mini MK3)",      "Device" };
        ClickRow padColRow    { "Controller colours",            "Match theme" };
        ClickRow followRow    { "Pads: turn to the steps that are playing", "On" };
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
    if (ui::themeIndex() != 0)
    {
        tabs.setColour (juce::TabbedButtonBar::tabTextColourId,   ui::theme().textMuted);
        tabs.setColour (juce::TabbedButtonBar::frontTextColourId, ui::theme().textStrong);
    }

    auto tabColour = ui::themeIndex() == 0 ? juce::Colour (0xFF1F1F1F) : ui::theme().inset;
    tabs.addTab ("Presets", tabColour, new PresetsTab (processor),    true);
    tabs.addTab ("MIDI",    tabColour, new MidiTab    (processor, editor),    true);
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
    if (ui::theme().oneBit)
    {
        // 1-bit: no dimmed backdrop (that is a grey). A GEM dialog instead:
        // paper box, 2px ink frame, solid 4px ink drop shadow.
        g.setColour (panelBorder);
        g.fillRect (panelBounds.translated (4, 4));
        g.setColour (panelColour);
        g.fillRect (panelBounds);
        g.setColour (panelBorder);
        g.drawRect (panelBounds, 2);
    }
    else
    {
    // Backdrop — dim the entire editor behind us.
    g.fillAll (overlayColour);

    // Settings panel container.
    g.setColour (panelColour);
    const float corner = juce::jmin ((float) kCornerRadius, ui::theme().panelRadius + 2.0f);
    g.fillRoundedRectangle (panelBounds.toFloat(), corner);
    g.setColour (panelBorder);
    g.drawRoundedRectangle (panelBounds.toFloat().reduced (0.5f), corner, 1.5f);
    }

    // Title — important: don't mutate panelBounds here (resized() owns it).
    auto titleStrip = panelBounds.withHeight (44);
    g.setColour (textPrimary);
    g.setFont (ui::font (ui::Role::Display, 24.0f * ui::theme().displaySize / 26.0f));
    g.drawText (ui::theme().displayUpper ? "SETTINGS" : "Settings",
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
