// LfoPanel.h
//
// The MOD page — four LFO slots for the selected Act, with an Act selector
// strip across the top and live animated waveform previews.
//
// This used to be the "LFOs" tab inside the Settings modal. Modulation isn't
// a setting, it's part of writing the pattern, so it now lives in the main UI:
// the left rail's MOD button swaps this panel in over the Act grid, keeping
// the Block and Song strips visible underneath.
//
// The panel writes straight through to the Project model under the state lock,
// so every change round-trips through session and preset save/load. It runs
// its own 30fps timer for the previews, but only while it's actually showing.

#pragma once

#include <JuceHeader.h>

class GridTheoryProcessor;

class LfoPanel : public juce::Component
{
public:
    // Re-styles the caption labels after a UI theme switch.
    void applyTheme();

    explicit LfoPanel (GridTheoryProcessor&);
    ~LfoPanel() override;

    void paint   (juce::Graphics&) override;
    void resized () override;
    void visibilityChanged() override;

    // Re-point the panel at the editor's current Act. Called when the panel is
    // shown and whenever the Act selection changes underneath it, so the MOD
    // page never edits an Act the user has navigated away from.
    void syncToCurrentAct();

private:
    // Everything (act tabs + the four slot strips) lives in one child
    // component defined in the .cpp — keeps the LFO widget zoo out of this
    // header and out of PluginEditor's translation unit.
    class Body;
    std::unique_ptr<Body> body;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LfoPanel)
};
