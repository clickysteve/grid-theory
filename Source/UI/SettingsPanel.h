// SettingsPanel.h
//
// Modal-style settings page that replaces the old "Tools" dropdown menu.
// Covers most of the editor with a tabbed view: Presets, MIDI, Clock,
// Display. The editor instantiates one of these and toggles its visibility
// when the Settings button is clicked. (LFOs used to be a fifth tab here;
// they moved out to the main UI's MOD page on 2026-07-30 — see UI/LfoPanel.h.)
//
// Each tab is a small inline Component built directly in the .cpp — keeping
// the layout simple (vertical button + label rows). Anything more elaborate
// can come in a later pass.

#pragma once

#include <JuceHeader.h>

class GridTheoryProcessor;
class GridTheoryEditor;

class SettingsPanel : public juce::Component
{
public:
    SettingsPanel (GridTheoryProcessor&, GridTheoryEditor&);
    ~SettingsPanel() override;

    void paint   (juce::Graphics&) override;
    void resized () override;
    // Click outside the panel area closes it.
    void mouseDown (const juce::MouseEvent&) override;

    std::function<void()> onClose;
    void showTab (int index) { tabs.setCurrentTabIndex (index); }

private:
    GridTheoryProcessor& processor;
    GridTheoryEditor&    editor;

    // The actual tabbed content sits inside this rectangle; the rest of the
    // component is a darkened overlay we paint over the editor.
    juce::Rectangle<int> panelBounds;

    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
    juce::TextButton      closeBtn { "Close" };
    juce::TextButton      panicBtn { "MIDI Panic" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SettingsPanel)
};
