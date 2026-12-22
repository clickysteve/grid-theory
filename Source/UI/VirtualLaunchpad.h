// VirtualLaunchpad.h
//
// On-screen Launchpad, docked right of the grid (rail PADS button). It drives
// the SAME launchpad::Surface as the hardware through ControllerHub, so it
// is a full stand-in when no Launchpad is plugged in (try every view before
// buying one) and a live mirror when one is.
//
// Mouse: click = press, release = release, drag paints across pads. A
// right-click (or Cmd/Ctrl-click) LATCHES a pad down until it is clicked
// again, which is how the hold gestures work with one mouse: latch SHIFT,
// CLEAR, LENGTH, an Act (then tap another to copy), a column (then tap
// another to ramp), and so on.
//
// Paint is a pure function of the hub's last frame; a 30 Hz timer repaints
// only when that frame, the view or the layout changed.

#pragma once

#include "Theme.h"

#include <JuceHeader.h>
#include "../Controllers/ControllerHub.h"

namespace gridtheory
{

class VirtualLaunchpad : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    std::function<void()> onClose;

    explicit VirtualLaunchpad (ControllerHub& h) : hub (h)
    {
        latched.fill (false);
        frameShown.fill ({});

        modelBox.addItem ("Mini MK3", 1);
        modelBox.addItem ("X", 2);
        modelBox.addItem ("Pro MK3", 3);
        modelBox.setTooltip ("Which Launchpad layout to show while none is plugged in. "
                             "The Mini MK3 and X share a layout; the Pro MK3 adds a column "
                             "and two rows of buttons.");
        modelBox.onChange = [this]
        {
            using launchpad::Model;
            const int id = modelBox.getSelectedId();
            ControllerHub::setVirtualModel (id == 3 ? Model::ProMk3 : id == 2 ? Model::X : Model::MiniMk3);
            releaseLatched();
            resized();
            repaint();
        };
        addChildComponent (modelBox);

        closeBtn.setButtonText ("x");
        closeBtn.setTooltip ("Hide the on-screen Launchpad");
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (closeBtn);

        setOpaque (true);
    }

    ~VirtualLaunchpad() override
    {
        releaseLatched();
        if (pressedId >= 0) hub.virtualPad (pressedId, false, 0.0f);
        hub.setVirtualActive (false);
    }

    void visibilityChanged() override
    {
        // JUCE only calls this on the component whose own flag changed,
        // which is exactly this one (the editor toggles it directly).
        const bool on = isVisible();
        if (! on)
        {
            releaseLatched();
            if (pressedId >= 0) { hub.virtualPad (pressedId, false, 0.0f); pressedId = -1; }
        }
        hub.setVirtualActive (on);
        if (on) { syncModelBox(); startTimerHz (30); }
        else    stopTimer();
    }

    // Headless renders: lay out and pick up the hub's frame once.
    void refreshForSnapshot() { laidOutFor = launchpad::Model::None; timerCallback(); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (6);
        auto top = r.removeFromTop (22);
        closeBtn.setBounds (top.removeFromRight (22));
        modelBox.setBounds (top.removeFromRight (92).reduced (0, 1));
        layoutPads();
    }

    void paint (juce::Graphics& g) override
    {
        static const auto& padFont = *new juce::Font (juce::FontOptions ("Arial", 10.0f, juce::Font::bold));

        // 1-bit themes theme the chrome only: the pads below show the real
        // LED colours, because this panel mirrors the hardware.
        const auto& T = gridtheory::ui::theme();
        const bool oneBit = T.oneBit;
        g.fillAll (oneBit ? T.panelBg : juce::Colour (0xFF16161A));
        if (oneBit)
        {
            g.setColour (T.divider);
            g.drawRect (getLocalBounds(), 2);
        }
        auto r = getLocalBounds().reduced (6);

        // Header: model / view.
        {
            auto top = r.removeFromTop (22);
            g.setColour (oneBit ? T.text : juce::Colours::white.withAlpha (0.9f));
            g.setFont (gridtheory::ui::font (gridtheory::ui::Role::Ui, 14.0f, true));
            g.drawText (viewShown, top.withTrimmedRight (120), juce::Justification::centredLeft);
        }
        if (g.getClipBounds().intersects (hintArea))
        {
            g.setColour (oneBit ? T.textMuted : juce::Colours::white.withAlpha (0.75f));
            g.setFont (gridtheory::ui::font (gridtheory::ui::Role::Ui, 13.0f));
            g.drawFittedText (hintShown, hintArea, juce::Justification::topLeft, 5, 1.0f);
        }

        // Body.
        g.setColour (juce::Colour (0xFF0C0C0E));
        g.fillRoundedRectangle (bodyArea.toFloat(), 8.0f);

        g.setFont (padFont);
        const auto clip = g.getClipBounds();
        for (const auto& p : pads)
        {
            if (! clip.intersects (p.bounds)) continue;
            const auto c = frameShown[(size_t) p.id];
            // LED light ADDED to an unlit pad's grey, like the real thing:
            // the dim "available" levels the surface uses stay readable.
            const bool lit = c.r + c.g + c.b > 0;
            const int floor = p.grid ? 0x26 : 0x22;
            auto ch = [floor] (int v) { return (juce::uint8) juce::jmin (255, floor + v * 2); };
            auto col = juce::Colour (ch (c.r), ch (c.g), ch (c.b));
            const auto b = p.bounds.toFloat();
            g.setColour (col);
            if (p.grid) g.fillRoundedRectangle (b, 3.0f);
            else        g.fillRoundedRectangle (b.reduced (b.getWidth() * 0.08f), b.getWidth() * 0.18f);

            if (latched[(size_t) p.id] || p.id == pressedId)
            {
                g.setColour (juce::Colours::white);
                g.drawRoundedRectangle (b.reduced (1.0f), 3.0f, latched[(size_t) p.id] ? 2.0f : 1.0f);
            }
            if (p.label != nullptr)
            {
                const float lum = col.getPerceivedBrightness();
                g.setColour (lit && lum > 0.55f ? juce::Colours::black.withAlpha (0.8f)
                                                : juce::Colours::white.withAlpha (lit ? 0.95f : 0.8f));
                if (const int dir = arrowFor (p.label); dir >= 0)
                {
                    // Up, down, left, right, as on the real buttons.
                    juce::Path a;
                    a.addTriangle (0.0f, -4.0f, 5.0f, 4.0f, -5.0f, 4.0f);
                    static constexpr float turn[] = { 0.0f, 0.5f, 0.75f, 0.25f };
                    g.fillPath (a, juce::AffineTransform::rotation (juce::MathConstants<float>::twoPi * turn[dir])
                                       .translated (b.getCentreX(), b.getCentreY()));
                }
                else
                    g.drawFittedText (p.label, p.bounds, juce::Justification::centred, 1, 0.5f);
            }
        }

        if (g.getClipBounds().intersects (footArea))
        {
            g.setColour (oneBit ? T.textMuted : juce::Colours::white.withAlpha (0.7f));
            g.setFont (gridtheory::ui::font (gridtheory::ui::Role::Ui, 13.0f));
            g.drawFittedText (footShown, footArea, juce::Justification::topLeft, 5, 1.0f);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int id = padAt (e.getPosition());
        if (id < 0) return;
        const bool latch = e.mods.isPopupMenu() || e.mods.isCommandDown() || e.mods.isCtrlDown();
        if (latched[(size_t) id])   // any click on a latched pad releases it
        {
            latched[(size_t) id] = false;
            hub.virtualPad (id, false, 0.0f);
            repaintPad (id);
            return;
        }
        if (latch)
        {
            latched[(size_t) id] = true;
            hub.virtualPad (id, true, kVelocity);
            repaintPad (id);
            return;
        }
        press (id);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (pressedId < 0) return;
        const int id = padAt (e.getPosition());
        // Paint across grid pads only: dragging off a button never re-presses.
        if (id < 0 || id == pressedId || latched[(size_t) id]
            || ! launchpad::isGridPad (id) || ! launchpad::isGridPad (pressedId)) return;
        release();
        press (id);
    }

    void mouseUp (const juce::MouseEvent&) override { release(); }

private:
    static constexpr float kVelocity = 100.0f / 127.0f;   // the hub replaces it with the entry velocity

    struct Pad { int id; juce::Rectangle<int> bounds; bool grid; const char* label; };

    ControllerHub& hub;
    juce::ComboBox modelBox;
    juce::TextButton closeBtn;

    std::vector<Pad> pads;
    launchpad::Model laidOutFor = launchpad::Model::None;
    juce::Rectangle<int> hintArea, bodyArea, footArea;

    launchpad::Frame frameShown;
    std::array<bool, launchpad::kNumIds> latched;
    int pressedId = -1;
    juce::String viewShown, hintShown, footShown;
    int pickShown = -1;   // entry velocity while the Shift picker is up, else -1
    bool hardwareShown = false;

    void press (int id)
    {
        pressedId = id;
        hub.virtualPad (id, true, kVelocity);
        repaintPad (id);
    }

    void release()
    {
        if (pressedId < 0) return;
        const int id = pressedId;
        pressedId = -1;
        hub.virtualPad (id, false, 0.0f);
        repaintPad (id);
    }

    void releaseLatched()
    {
        for (int id = 0; id < launchpad::kNumIds; ++id)
            if (latched[(size_t) id]) { latched[(size_t) id] = false; hub.virtualPad (id, false, 0.0f); }
    }

    void repaintPad (int id)
    {
        for (const auto& p : pads) if (p.id == id) { repaint (p.bounds.expanded (2)); return; }
    }

    int padAt (juce::Point<int> pt) const
    {
        for (const auto& p : pads) if (p.bounds.contains (pt)) return p.id;
        return -1;
    }

    void syncModelBox()
    {
        using launchpad::Model;
        const auto m = ControllerHub::getVirtualModel();
        modelBox.setSelectedId (m == Model::ProMk3 ? 3 : m == Model::X ? 2 : 1, juce::dontSendNotification);
    }

    // Short label for each labelled button on this model (nullptr = none).
    juce::String getTooltip() override
    {
        return hintArea.isEmpty() ? hintShown + "\n" + footShown : footShown;
    }

    static int arrowFor (juce::StringRef label)
    {
        return juce::StringArray { "UP", "DOWN", "LEFT", "RIGHT" }.indexOf (label);
    }

    static const char* labelFor (launchpad::Model m, int id)
    {
        using B = launchpad::Button;
        const auto hit = launchpad::buttonForId (m, id);
        static const char* select[8] = { "A", "B", "C", "D", "E", "F", "G", "H" };
        switch (hit.button)
        {
            case B::None:        return nullptr;
            case B::Up:          return "UP";
            case B::Down:        return "DOWN";
            case B::Left:        return "LEFT";
            case B::Right:       return "RIGHT";
            case B::ViewActs:    return "ACTS";
            case B::ViewStep:    return "STEP";
            case B::ViewKeys:    return "KEYS";
            case B::Shift:       return "SHIFT";
            case B::Rec:         return "REC";
            case B::Undo:        return "UNDO";
            case B::Clear:       return "CLEAR";
            case B::Duplicate:   return "DUP";
            case B::Length:      return "LEN";
            case B::Follow:      return "FLW";
            case B::Fill:        return "FILL";
            case B::Mute:        return "MUTE";
            case B::ActSelect:   return select[juce::jlimit (0, 7, hit.arg)];
            case B::ViewGen:     return "GEN";
            case B::ViewMod:     return "MOD";
            case B::ViewArrange: return "ARR";
        }
        return nullptr;
    }

    // Wire-independent layout: column 0 = left column (ids x0), 1..8 = grid,
    // 9 = right column; row 0 = top row (9x), 1..8 = grid rows 8..1,
    // 9 = the Pro MK3 Track Select row (101..108), 10 = the bottom row (1..8).
    static int idAt (int x, int y)
    {
        if (y == 0)  return 90 + x;
        if (y <= 8)  return (9 - y) * 10 + x;
        if (x < 1 || x > 8) return -1;
        return y == 9 ? 100 + x : x;
    }

    void layoutPads()
    {
        const auto m = hub.getSurfaceModel();
        laidOutFor = m;
        pads.clear();

        auto r = getLocalBounds().reduced (6);
        r.removeFromTop (26);
        // In a short window the pads need the room: the hint is then only in
        // the hover text.
        hintArea = r.getHeight() >= 260 ? r.removeFromTop (58) : juce::Rectangle<int>();

        int x0 = 99, x1 = -1, y0 = 99, y1 = -1;
        for (int y = 0; y <= 10; ++y)
            for (int x = 0; x <= 9; ++x)
                if (const int id = idAt (x, y); id >= 0 && launchpad::idExists (m, id))
                {
                    x0 = juce::jmin (x0, x); x1 = juce::jmax (x1, x);
                    y0 = juce::jmin (y0, y); y1 = juce::jmax (y1, y);
                }
        if (x1 < 0) { bodyArea = {}; return; }

        const int cols = x1 - x0 + 1, rows = y1 - y0 + 1;
        const int cell = juce::jmax (8, juce::jmin ((r.getWidth() - 12) / cols, (r.getHeight() - 12) / rows));
        bodyArea = juce::Rectangle<int> (cell * cols + 12, cell * rows + 12).withCentre (r.getCentre())
                       .withY (r.getY());
        // How to hold a pad: under the pads when there is room, and always in
        // the hover text. The pads get the space first.
        footArea = r.withTop (bodyArea.getBottom() + 8);
        if (footArea.getHeight() < 90) footArea = {};
        const int gap = juce::jmax (1, cell / 12);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
            {
                const int id = idAt (x, y);
                if (id < 0 || ! launchpad::idExists (m, id)) continue;
                const juce::Rectangle<int> b (bodyArea.getX() + 6 + (x - x0) * cell,
                                              bodyArea.getY() + 6 + (y - y0) * cell, cell, cell);
                pads.push_back ({ id, b.reduced (gap), launchpad::isGridPad (id), labelFor (m, id) });
            }
    }

    void timerCallback() override
    {
        bool full = false;
        if (hub.getSurfaceModel() != laidOutFor)
        {
            releaseLatched();
            layoutPads();
            full = true;
        }

        const bool hw = hub.isLaunchpadConnected();
        if (hw != hardwareShown)
        {
            hardwareShown = hw;
            modelBox.setVisible (! hw);
            footShown = hw ? juce::String ("Mirroring your ") + launchpad::modelName (hub.getSurfaceModel())
                               + ". Click a pad to press it; right-click to hold it."
                           : juce::String ("No Launchpad connected: this is a stand-in. Click a pad to press it; "
                                           "right-click (or Cmd-click) to hold it for SHIFT, CLEAR, copy and ramp gestures.");
            full = true;
        }
        if (! hw && ! modelBox.isVisible()) modelBox.setVisible (true);

        const auto& s = hub.getSurface();
        juce::String view = launchpad::viewName (s.getView());
        if (s.getView() == launchpad::View::Note)
            view << ": " << launchpad::noteParamName (s.getNoteParam());
        if (s.getView() == launchpad::View::Mod)
        {
            const int t = s.getModTarget();
            view << (t < 4 ? ": LFO " : ": CC lane ") << juce::String (t % 4 + 1);
            if (t < 4 && s.isLfoDrawing()) view << " (draw)";
        }
        const bool picking = s.isShiftHeld() && ! (hw && launchpad::padsSendVelocity (hub.getSurfaceModel()))
                          && (s.getView() == launchpad::View::Step || s.getView() == launchpad::View::Keys);
        if (s.isShiftHeld()) view << "  (SHIFT)";
        const int pickKey = picking ? ControllerHub::getEntryVelocity() : -1;
        if (view != viewShown || pickKey != pickShown)
        {
            viewShown = view;
            pickShown = pickKey;
            hintShown = picking ? juce::String ("Entry velocity: tap a column (now ")
                                      + juce::String (ControllerHub::getEntryVelocity()) + ")."
                                : juce::String (launchpad::viewHint (s.getView()));
            full = true;
        }

        if (full) { frameShown = hub.getFrame(); repaint(); return; }

        const auto& f = hub.getFrame();
        for (const auto& p : pads)
            if (f[(size_t) p.id] != frameShown[(size_t) p.id])
            {
                frameShown[(size_t) p.id] = f[(size_t) p.id];
                repaint (p.bounds.expanded (2));
            }
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VirtualLaunchpad)
};

} // namespace gridtheory
