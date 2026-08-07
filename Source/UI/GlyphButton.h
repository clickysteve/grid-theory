// GlyphButton.h
//
// Icon button with a vector-drawn glyph (chevrons for scroll, +/- for zoom)
// instead of text — crisper at any UI scale than a font glyph, and it can
// grey itself out properly when disabled. Chip styling matches the shared
// LookAndFeel's rounded buttons.

#pragma once

#include <JuceHeader.h>

class GlyphButton : public juce::Button
{
public:
    enum class Glyph { chevronUp, chevronDown, plus, minus };

    explicit GlyphButton (Glyph g) : juce::Button ({}), glyph (g) {}

    void paintButton (juce::Graphics& g,
                      bool shouldDrawButtonAsHighlighted,
                      bool shouldDrawButtonAsDown) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);

        auto base = juce::Colour (0xFF242424);
        if (! isEnabled())                           base = juce::Colour (0xFF1D1D1D);
        else if (shouldDrawButtonAsDown)             base = base.brighter (0.18f);
        else if (shouldDrawButtonAsHighlighted)      base = base.brighter (0.08f);

        g.setColour (base);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (isEnabled() ? juce::Colour (0xFF383838) : juce::Colour (0xFF2A2A2A));
        g.drawRoundedRectangle (r, 5.0f, 1.0f);

        const auto  c = r.getCentre();
        const float s = juce::jmin (r.getWidth(), r.getHeight()) * 0.20f;

        juce::Path p;
        switch (glyph)
        {
            case Glyph::chevronUp:
                p.startNewSubPath (c.x - s * 1.3f, c.y + s * 0.65f);
                p.lineTo          (c.x,            c.y - s * 0.65f);
                p.lineTo          (c.x + s * 1.3f, c.y + s * 0.65f);
                break;
            case Glyph::chevronDown:
                p.startNewSubPath (c.x - s * 1.3f, c.y - s * 0.65f);
                p.lineTo          (c.x,            c.y + s * 0.65f);
                p.lineTo          (c.x + s * 1.3f, c.y - s * 0.65f);
                break;
            case Glyph::plus:
                p.startNewSubPath (c.x - s, c.y);
                p.lineTo          (c.x + s, c.y);
                p.startNewSubPath (c.x, c.y - s);
                p.lineTo          (c.x, c.y + s);
                break;
            case Glyph::minus:
                p.startNewSubPath (c.x - s, c.y);
                p.lineTo          (c.x + s, c.y);
                break;
        }

        g.setColour (isEnabled() ? juce::Colour (0xFFD8D8D8) : juce::Colour (0xFF555555));
        g.strokePath (p, juce::PathStrokeType (2.0f,
                                               juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
    }

private:
    Glyph glyph;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GlyphButton)
};
