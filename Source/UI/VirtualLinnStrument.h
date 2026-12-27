// VirtualLinnStrument.h
//
// The LinnStrument grid surface on the screen, inside the Pads panel. It draws
// the same frame the hub sends to the instrument and turns the mouse into the
// same events, so it works with nothing plugged in and mirrors one that is.
// Click = touch, drag along a row = slide, right-click = hold until clicked
// again. The left column shows what Grid Theory uses each switch for.

#pragma once

#include "Theme.h"
#include <JuceHeader.h>
#include "../Controllers/ControllerHub.h"

namespace gridtheory
{

class VirtualLinnStrument : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit VirtualLinnStrument (ControllerHub& h) : hub (h) { shown.fill (0); held.fill (false); }
    ~VirtualLinnStrument() override { letGo(); }

    // Ends everything the mouse holds.
    void letGo()
    {
        touchUp();
        for (int i = 0; i < (int) held.size(); ++i)
            if (held[(size_t) i]) { held[(size_t) i] = false; send (linnstrument::InEvent::Type::Release, i % linnstrument::kMaxCols, i / linnstrument::kMaxCols); }
    }

    // Called at 30 Hz while it shows: repaints the cells that changed.
    void refresh()
    {
        const int cols = linnstrument::numCols (hub.getLinnSurface().getSize());
        if (cols != colsShown) { letGo(); colsShown = cols; repaint(); }
        const auto& f = hub.getLinnFrame();
        for (int r = 0; r < linnstrument::kRows; ++r)
            for (int c = 0; c < colsShown; ++c)
            {
                const auto i = (size_t) linnstrument::cellIndex (c, r);
                if (f[i] == shown[i]) continue;
                shown[i] = f[i];
                repaint (cell (c, r));
            }
    }

    // How tall it wants to be at this width.
    static int heightFor (int width, int cols) { return juce::jlimit (12, 40, (width - 12 - kSwitchW) / juce::jmax (1, cols - 1)) * linnstrument::kRows + 12; }

    juce::Rectangle<int> cell (int col, int row) const
    {
        const int cw = juce::jmax (4, (getWidth() - 12 - kSwitchW) / juce::jmax (1, colsShown - 1)), ch = (getHeight() - 12) / linnstrument::kRows;
        const int y = 6 + (linnstrument::kRows - 1 - row) * ch;
        return col == 0 ? juce::Rectangle<int> (6, y, kSwitchW, ch) : juce::Rectangle<int> (6 + kSwitchW + (col - 1) * cw, y, cw, ch);
    }

    void paint (juce::Graphics& g) override
    {
        static const auto& font = *new juce::Font (juce::FontOptions ("Arial", 10.0f, juce::Font::bold));
        g.setColour (juce::Colour (0xFF0C0C0E));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
        g.setFont (font);
        const auto clip = g.getClipBounds();
        for (int r = 0; r < linnstrument::kRows; ++r)
            for (int c = 0; c < colsShown; ++c)
            {
                const auto b = cell (c, r);
                if (! clip.intersects (b)) continue;
                const auto i = (size_t) linnstrument::cellIndex (c, r);
                const auto pad = b.reduced (1).toFloat();
                const bool lit = shown[i] != 0;
                const auto col = lit ? colourOf (shown[i]) : juce::Colour (0xFF2A2A2E);
                g.setColour (col);
                g.fillRoundedRectangle (pad, 2.0f);
                if (held[i] || (touching && touchCol == c && touchRow == r))
                {
                    g.setColour (juce::Colours::white);
                    g.drawRoundedRectangle (pad.reduced (0.5f), 2.0f, held[i] ? 2.0f : 1.0f);
                }
                if (c == 0)
                {
                    static const char* const names[] = { "", "REC", "UNDO", "CLEAR", "NAV", "MENU", "KEYS", "STEP" };
                    g.setColour (lit && col.getPerceivedBrightness() > 0.55f ? juce::Colours::black.withAlpha (0.85f) : juce::Colours::white.withAlpha (0.9f));
                    g.drawText (names[r], b, juce::Justification::centred, false);
                }
            }
    }

    juce::String getTooltip() override
    {
        const auto at = cellAt (getMouseXYRelative());
        if (at.x < 0) return {};
        const auto& s = hub.getLinnSurface();
        if (at.x == 0)
        {
            static const char* const what[] = {
                "Global Settings: the LinnStrument keeps this one for itself",
                "Split: arms Rec", "Switch 2: undo. Held with a cell: redo", "Switch 1: hold it and press what to clear",
                "Octave / Transpose: hold it for pages, scrolling, follow and the Act's length",
                "Volume: the menu. Tap to keep it open, or hold it", "Preset: play notes (press again to go back)",
                "Per-Split Settings: the steps, then one value per step" };
            return what[at.y];
        }
        if (s.isMenuShown())
        {
            static const char* const what[] = {
                "Views: steps, values, keys, then what the screen shows (Grid, Orbit, Dive, Ahead). The last cell follows the playhead", "Key, and the scale on the right",
                "What the value view shows, then chord assist",
                "Generate, Vary and other changes, then how the Act follows the chords, and the octave",
                "Undo, redo, double, halve, SEQ, Song, Fill, Mute, clear, and starting a new pattern",
                "Mode, length and step rate", "Blocks", "Acts A to P. Hold one and press another to copy it" };
            return what[at.y];
        }
        return "Click = touch, drag along the row = slide, right-click = hold";
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto at = cellAt (e.getPosition());
        if (at.x < 0 || (at.x == 0 && at.y == linnstrument::kGlobalSettingsRow)) return;
        auto& h = held[(size_t) linnstrument::cellIndex (at.x, at.y)];
        if (h || e.mods.isPopupMenu() || e.mods.isCommandDown())
        {
            h = ! h;
            send (h ? linnstrument::InEvent::Type::Press : linnstrument::InEvent::Type::Release, at.x, at.y);
            repaint (cell (at.x, at.y));
            return;
        }
        touchDown (at);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto at = cellAt (e.getPosition());
        if (! touching || at.x < 1 || touchCol < 1 || (at.x == touchCol && at.y == touchRow) || held[(size_t) linnstrument::cellIndex (at.x, at.y)]) return;
        if (at.y != touchRow) { touchUp(); touchDown (at); return; }
        repaint (cell (touchCol, touchRow));
        send (linnstrument::InEvent::Type::Slide, at.x, at.y, touchCol);
        touchCol = at.x;
        repaint (cell (touchCol, touchRow));
    }

    void mouseUp (const juce::MouseEvent&) override { touchUp(); }

private:
    static constexpr int kSwitchW = 42;

    ControllerHub& hub;
    int colsShown = 17;
    linnstrument::LedFrame shown;
    std::array<bool, linnstrument::kRows * linnstrument::kMaxCols> held;
    bool touching = false;
    int  touchCol = 0, touchRow = 0;

    static juce::Colour colourOf (uint8_t c)
    {
        switch (c)
        {
            case linnstrument::Red:     return juce::Colour (0xFFFF3030);
            case linnstrument::Yellow:  return juce::Colour (0xFFFFE030);
            case linnstrument::Green:   return juce::Colour (0xFF20D040);
            case linnstrument::Cyan:    return juce::Colour (0xFF30E0E0);
            case linnstrument::Blue:    return juce::Colour (0xFF4060FF);
            case linnstrument::Magenta: return juce::Colour (0xFFE040FF);
            case linnstrument::Orange:  return juce::Colour (0xFFFF8A20);
            case linnstrument::Lime:    return juce::Colour (0xFFA8F020);
            case linnstrument::Pink:    return juce::Colour (0xFFFF80B8);
            default:                    return juce::Colour (0xFFF4F4F4);
        }
    }

    juce::Point<int> cellAt (juce::Point<int> p) const
    {
        for (int r = 0; r < linnstrument::kRows; ++r)
            for (int c = 0; c < colsShown; ++c)
                if (cell (c, r).contains (p)) return { c, r };
        return { -1, -1 };
    }

    void send (linnstrument::InEvent::Type t, int col, int row, int from = -1)
    {
        linnstrument::InEvent e;
        e.type = t; e.col = col; e.row = row; e.fromCol = from;
        e.velocity = ControllerHub::getEntryVelocity();
        hub.virtualLinn (e);
    }

    void touchDown (juce::Point<int> at)
    {
        touching = true; touchCol = at.x; touchRow = at.y;
        send (linnstrument::InEvent::Type::Press, at.x, at.y);
        repaint (cell (at.x, at.y));
    }

    void touchUp()
    {
        if (! touching) return;
        touching = false;
        send (linnstrument::InEvent::Type::Release, touchCol, touchRow);
        repaint (cell (touchCol, touchRow));
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VirtualLinnStrument)
};

} // namespace gridtheory
