// SettingsPanel.cpp

#include "SettingsPanel.h"
#include "../PluginEditor.h"
#include "../PluginProcessor.h"
#include "Theme.h"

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
            g.setFont (juce::FontOptions (15.0f));
            g.drawText (label, r.reduced (10, 0), juce::Justification::centredLeft);
            g.setColour (accentColour);
            g.setFont (ui::font (ui::Role::Mono, 14.0f, true));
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
            list.setColour (juce::ListBox::backgroundColourId, ui::theme().inset);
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
                g.setColour (selected ? ui::theme().onAccent : textPrimary.get());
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
            for (auto* r : { &auditionRow, &pageRow, &actRow, &scaleRow, &themeRow })
                addAndMakeVisible (r);
            themeRow.onClick = [this]
            {
                // Per machine, not per project. Classic first, then the Slop
                // Factory palettes (all share the 1-bit look).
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
                add (0);
                menu.addSectionHeader ("Slop Factory");
                for (int i = 1; i < ui::numThemes(); ++i)
                    add (i);
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&themeRow));
            };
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
            r.removeFromTop (4);
            themeRow   .setBounds (r.removeFromTop (36));
        }
        void refresh()
        {
            auditionRow.setValue (editor.isAuditionOn()              ? "On" : "Off");
            pageRow    .setValue (editor.isBlockPageFollowEnabled()  ? "On" : "Off");
            actRow     .setValue (editor.isFollowActiveActEnabled()  ? "On" : "Off");
            scaleRow   .setValue (juce::String (juce::roundToInt (editor.getUiScale() * 100.0f)) + "%");
            themeRow   .setValue (ui::themeName (ui::themeIndex()));
        }

    private:
        GridTheoryEditor& editor;
        ClickRow auditionRow { "Audition on click",          "On"  };
        ClickRow pageRow     { "Block page follows playhead","Off" };
        ClickRow actRow      { "Grid follows active Act",    "Off" };
        ClickRow scaleRow    { "UI scale (click to cycle)",  "100%" };
        ClickRow themeRow    { "Theme",                      "Classic" };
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
    tabs.addTab ("MIDI",    tabColour, new MidiTab    (processor),    true);
    tabs.addTab ("Clock",   tabColour, new ClockTab   (processor, editor), true);
    // No "LFOs" tab any more — modulation moved out to the main UI's MOD page
    // (left rail > MOD, Source/UI/LfoPanel.cpp). It isn't a setting, it's part
    // of writing the pattern, and it was too buried in here.
    tabs.addTab ("Display", tabColour, new DisplayTab (editor),       true);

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
    const float corner = juce::jmin ((float) kCornerRadius, ui::theme().panelRadius + 2.0f);
    g.fillRoundedRectangle (panelBounds.toFloat(), corner);
    g.setColour (panelBorder);
    g.drawRoundedRectangle (panelBounds.toFloat().reduced (0.5f), corner, 1.5f);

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
