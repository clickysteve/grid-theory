// StartCard.h
//
// Shown over the grid while the current Act is empty: four ways to start
// (a beat, a bassline, chords, a melody), each of which picks the mode,
// writes a first pattern with the generator and opens the GEN panel. The
// card only covers its own rectangle, so clicking anywhere else on the grid
// still draws notes the usual way. The editor decides what each start does.

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace gridtheory
{

class StartCard : public juce::Component
{
public:
    enum Start { Beat = 0, Bassline, Chords, Melody };
    std::function<void (Start)> onStart;

    StartCard()
    {
        const char* tips[] = {
            "A drum groove in a style of your choice (Drum mode)",
            "A bassline; follows the chords of a Poly Act if you have one (Mono mode)",
            "A four-chord progression in the Act's key (Poly mode)",
            "A Turing Machine melody; follows chords if you have them (Mono mode)",
        };
        for (int i = 0; i < 4; ++i)
        {
            auto& b = buttons[(size_t) i];
            b.setTooltip (tips[i]);
            b.onClick = [this, i] { if (onStart) onStart ((Start) i); };
            addAndMakeVisible (b);
        }
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (juce::Colour (0xF0181818));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (juce::Colour (0xFFFF8A3C).withAlpha (0.8f));
        g.drawRoundedRectangle (r, 8.0f, 1.2f);

        static const juce::Font titleFont (juce::FontOptions (14.0f, juce::Font::bold));
        static const juce::Font subFont   (juce::FontOptions (11.0f));
        g.setFont (titleFont);
        g.setColour (juce::Colour (0xFFE8E8E8));
        g.drawText ("Start this Act from...", titleArea, juce::Justification::centred, false);
        g.setFont (subFont);
        g.setColour (juce::Colour (0xFF9A9A9A));
        g.drawText ("or click the grid to draw notes. Right-click a step for its options.",
                    subArea, juce::Justification::centred, true);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 10);
        titleArea = r.removeFromTop (22);
        r.removeFromTop (8);
        subArea = r.removeFromBottom (16);
        r.removeFromBottom (6);
        const int gap = 8;
        const int w = (r.getWidth() - gap * 3) / 4;
        for (auto& b : buttons)
        {
            b.setBounds (r.removeFromLeft (w));
            r.removeFromLeft (gap);
        }
    }

private:
    std::array<juce::TextButton, 4> buttons { { juce::TextButton ("Beat"), juce::TextButton ("Bassline"),
                                                juce::TextButton ("Chords"), juce::TextButton ("Melody") } };
    juce::Rectangle<int> titleArea, subArea;
};

} // namespace gridtheory
