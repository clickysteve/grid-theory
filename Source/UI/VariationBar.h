// VariationBar.h
//
// Floating strip shown over the Act grid after a GEN variation tool (Mutate,
// Evolve, Humanize, Randomise). It lets the user browse the versions made in
// this run, roll another one, keep the current one, or revert to the pattern
// as it was before the first variation. The editor owns the version history
// and decides what each button does; this component is only the view.

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"

namespace gridtheory
{

class VariationBar : public juce::Component
{
public:
    std::function<void()> onPrev, onNext, onAgain, onKeep, onRevert;

    VariationBar()
    {
        for (auto* b : { &prevBtn, &nextBtn, &againBtn, &keepBtn, &revertBtn })
            addAndMakeVisible (b);

        prevBtn  .setTooltip ("Previous version");
        nextBtn  .setTooltip ("Next version");
        againBtn .setTooltip ("Roll another variation from the one showing");
        keepBtn  .setTooltip ("Keep this version and close the bar");
        revertBtn.setTooltip ("Go back to the pattern before the first variation");

        prevBtn  .onClick = [this] { if (onPrev)   onPrev();   };
        nextBtn  .onClick = [this] { if (onNext)   onNext();   };
        againBtn .onClick = [this] { if (onAgain)  onAgain();  };
        keepBtn  .onClick = [this] { if (onKeep)   onKeep();   };
        revertBtn.onClick = [this] { if (onRevert) onRevert(); };
    }

    // index 0 is the original pattern; 1..count-1 are the variations.
    void setState (const juce::String& toolLabel, int index, int count)
    {
        if (toolLabel == label && index == curIndex && count == curCount) return;
        label    = toolLabel;
        curIndex = index;
        curCount = count;
        prevBtn.setEnabled (index > 0);
        nextBtn.setEnabled (index < count - 1);
        revertBtn.setEnabled (count > 1);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        const auto& T = gridtheory::ui::theme();
        g.setColour (T.windowBg.withAlpha (0.94f));
        g.fillRoundedRectangle (r, T.panelRadius);
        g.setColour (T.variationLine.withAlpha (0.8f));
        g.drawRoundedRectangle (r, T.panelRadius, 1.0f);

        const auto& labelFont = gridtheory::ui::uiFont (11.0f, true);
        const auto& countFont = gridtheory::ui::font (gridtheory::ui::Role::Mono, 11.0f);
        g.setFont (labelFont);
        g.setColour (T.textStrong);
        g.drawText (label, labelArea, juce::Justification::centredLeft, true);

        g.setFont (countFont);
        g.setColour (T.variationText);
        const juce::String pos = curIndex == 0
            ? juce::String ("original")
            : juce::String (curIndex) + " / " + juce::String (curCount - 1);
        g.drawText (pos, countArea, juce::Justification::centred, false);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (4, 3);
        revertBtn.setBounds (r.removeFromRight (52));
        r.removeFromRight (3);
        keepBtn.setBounds (r.removeFromRight (42));
        r.removeFromRight (3);
        againBtn.setBounds (r.removeFromRight (46));
        r.removeFromRight (6);
        nextBtn.setBounds (r.removeFromRight (20));
        countArea = r.removeFromRight (58);
        prevBtn.setBounds (r.removeFromRight (20));
        r.removeFromRight (4);
        labelArea = r.withTrimmedLeft (6);
    }

private:
    juce::TextButton prevBtn { "<" }, nextBtn { ">" }, againBtn { "Again" },
                     keepBtn { "Keep" }, revertBtn { "Revert" };
    juce::String label;
    int curIndex = 0, curCount = 0;
    juce::Rectangle<int> labelArea, countArea;
};

} // namespace gridtheory
