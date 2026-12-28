// GlyphButton.h
//
// Icon button with a vector-drawn glyph (chevrons for scroll, +/- for zoom)
// instead of text — crisper at any UI scale than a font glyph, and it can
// grey itself out properly when disabled. Chip styling matches the shared
// LookAndFeel's rounded buttons.

#pragma once

#include <JuceHeader.h>
#include "Theme.h"

class GlyphButton : public juce::Button
{
public:
    enum class Glyph { chevronUp, chevronDown, chevronLeft, chevronRight, plus, minus };

    explicit GlyphButton (Glyph g) : juce::Button ({}), glyph (g) {}

    void paintButton (juce::Graphics& g,
                      bool shouldDrawButtonAsHighlighted,
                      bool shouldDrawButtonAsDown) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);

        const auto& T = gridtheory::ui::theme();
        if (gridtheory::ui::themeIndex() == 0)
        {
            auto base = T.control;
            if (! isEnabled())                           base = T.controlDisabled;
            else if (shouldDrawButtonAsDown)             base = base.brighter (0.18f);
            else if (shouldDrawButtonAsHighlighted)      base = base.brighter (0.08f);

            g.setColour (base);
            g.fillRoundedRectangle (r, T.controlRadius);
            g.setColour (isEnabled() ? T.controlBorder : T.divider);
            g.drawRoundedRectangle (r, T.controlRadius, 1.0f);
        }
        else
        {
            // Same face as every other button in the theme.
            getLookAndFeel().drawButtonBackground (g, *this,
                                                   isEnabled() ? T.control : T.controlDisabled,
                                                   isEnabled() && shouldDrawButtonAsHighlighted,
                                                   isEnabled() && shouldDrawButtonAsDown);
        }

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
            case Glyph::chevronLeft:
            case Glyph::chevronRight:
            {
                const float d = glyph == Glyph::chevronLeft ? -s * 0.65f : s * 0.65f;
                p.startNewSubPath (c.x - d, c.y - s * 1.3f);
                p.lineTo          (c.x + d, c.y);
                p.lineTo          (c.x - d, c.y + s * 1.3f);
                break;
            }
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

        g.setColour (isEnabled() ? T.glyph : T.textFaint);
        g.strokePath (p, juce::PathStrokeType (T.controlRadius < 1.0f ? 1.5f : 2.0f,
                                               juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
    }

private:
    Glyph glyph;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GlyphButton)
};
