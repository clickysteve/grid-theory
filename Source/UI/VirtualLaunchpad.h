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
#include "VirtualLinnStrument.h"

namespace gridtheory
{

class VirtualLaunchpad : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    std::function<void()> onClose;

    std::function<void()> onWidthChanged;       // a LinnStrument is wider

    explicit VirtualLaunchpad (ControllerHub& h) : hub (h), linn (h)
    {
        latched.fill (false);
        frameShown.fill ({});

        modelBox.setTooltip ("Which controller to show. The Mini MK3 and X share a layout; the Pro MK3 adds a "
                             "column and two rows of buttons. The LinnStrument is shown as Grid Theory's step grid.");
        modelBox.onChange = [this]
        {
            using launchpad::Model;
            const int id = modelBox.getSelectedId();
            if (id <= 0) return;
            releaseLatched();
            linn.letGo();
            if (id >= kLinn128) ControllerHub::setLinnSize (id == kLinn200 ? linnstrument::Size::Linn200 : linnstrument::Size::Linn128);
            else if (id != kMine) ControllerHub::setVirtualModel (id == 3 ? Model::ProMk3 : id == 2 ? Model::X : Model::MiniMk3);
            ControllerHub::setVirtualLinn (id >= kLinn128);
            showChosen();
        };
        addAndMakeVisible (modelBox);
        addChildComponent (linn);

        followBtn.setTooltip ("On: the pads turn to the steps that are playing. Off: they stay where you put them, "
                              "with the arrows or by pressing a page.");
        followBtn.onClick = [this] { ControllerHub::setPadsFollow (! ControllerHub::isPadsFollow()); syncFollow(); };
        addAndMakeVisible (followBtn);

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
        linn.letGo();
        hub.setVirtualActive (false);
        hub.setVirtualLinnActive (false);
    }

    int preferredWidth (int available) const
    {
        return ! ControllerHub::isVirtualLinn() ? 250 : juce::jlimit (250, 470, available * 45 / 100);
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
            linn.letGo();
        }
        activate (on);
        if (on) { fillModelBox(); showChosen(); syncFollow(); startTimerHz (30); }
        else    stopTimer();
    }

    // Headless renders: lay out and pick up the hub's frame once.
    void refreshForSnapshot() { laidOutFor = launchpad::Model::None; timerCallback(); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (6);
        auto top = r.removeFromTop (22);
        closeBtn.setBounds (top.removeFromRight (22));
        titleArea = top.withTrimmedRight (6);
        // A short panel gives the height to the pads: everything on one row,
        // without the view's name (its button is lit).
        auto second = titleArea;
        if (isShort()) titleArea = {};
        else { r.removeFromTop (4); second = r.removeFromTop (22); }
        followBtn.setBounds (second.removeFromRight (66));
        modelBox.setBounds (second.removeFromLeft (juce::jmin (142, second.getWidth() - 6)));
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
        // Header: the view.
        {
            g.setColour (oneBit ? T.text : juce::Colours::white.withAlpha (0.9f));
            g.setFont (gridtheory::ui::font (gridtheory::ui::Role::Ui, 14.0f, true));
            g.drawText (viewShown, titleArea, juce::Justification::centredLeft);
        }
        if (g.getClipBounds().intersects (hintArea))
        {
            g.setColour (oneBit ? T.textMuted : juce::Colours::white.withAlpha (0.75f));
            g.setFont (gridtheory::ui::font (gridtheory::ui::Role::Ui, 13.0f));
            g.drawFittedText (hintShown, hintArea, juce::Justification::topLeft, 5, 1.0f);
        }

        // Body (the LinnStrument draws its own).
        if (! linn.isVisible())
        {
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
    juce::TextButton closeBtn, followBtn { "Follow" };
    VirtualLinnStrument linn;
    juce::Rectangle<int> titleArea;
    bool isShort() const { return getHeight() < 240; }

    // modelBox ids: 1..3 the Launchpad layouts, or
    static constexpr int kMine = 4;         // the Launchpad that is plugged in
    static constexpr int kLinn128 = 5, kLinn200 = 6;

    void activate (bool on)
    {
        const bool l = ControllerHub::isVirtualLinn();
        hub.setVirtualActive (on && ! l);
        hub.setVirtualLinnActive (on && l);
    }

    void showChosen()
    {
        activate (isVisible());
        linn.setVisible (ControllerHub::isVirtualLinn());
        viewShown = {};
        if (onWidthChanged) onWidthChanged();
        resized();
        repaint();
    }

    void syncFollow() { followBtn.setToggleState (ControllerHub::isPadsFollow(), juce::dontSendNotification); }

    void fillModelBox()
    {
        modelBox.clear (juce::dontSendNotification);
        if (hardwareShown) modelBox.addItem ("My Launchpad", kMine);
        else { modelBox.addItem ("Mini MK3", 1); modelBox.addItem ("Launchpad X", 2); modelBox.addItem ("Pro MK3", 3); }
        modelBox.addItem ("LinnStrument 128", kLinn128);
        modelBox.addItem ("LinnStrument 200", kLinn200);
        using launchpad::Model;
        const auto m = ControllerHub::getVirtualModel();
        modelBox.setSelectedId (ControllerHub::isVirtualLinn() ? (ControllerHub::getLinnSize() == linnstrument::Size::Linn200 ? kLinn200 : kLinn128)
                                : hardwareShown ? kMine : m == Model::ProMk3 ? 3 : m == Model::X ? 2 : 1, juce::dontSendNotification);
    }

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
            case B::Hear:        return "HEAR";
            case B::Fill:        return "FILL";
            case B::Play:        return "PLAY";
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
        r.removeFromTop (isShort() ? 26 : 52);
        // In a short window the pads need the room: the hint is then only in
        // the hover text.
        hintArea = r.getHeight() >= 260 ? r.removeFromTop (58) : juce::Rectangle<int>();

        if (ControllerHub::isVirtualLinn())
        {
            const int h = juce::jmin (r.getHeight(), VirtualLinnStrument::heightFor (r.getWidth(), linnstrument::numCols (hub.getLinnSurface().getSize())));
            linn.setBounds (r.removeFromTop (h));
            bodyArea = {};
            footArea = r.withTrimmedTop (8);
            if (footArea.getHeight() < 60) footArea = {};
            return;
        }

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
        if (followBtn.getToggleState() != ControllerHub::isPadsFollow()) syncFollow();
        if (linn.isVisible())
        {
            if (hub.isLaunchpadConnected() != hardwareShown) { hardwareShown = ! hardwareShown; fillModelBox(); }
            linn.refresh();
            const auto& s = hub.getLinnSurface();
            juce::String view = s.isMenuShown() ? "MENU" : s.isNavHeld() ? "NAV" : s.getView() == linnstrument::GridView::Step ? "STEP"
                              : s.getView() == linnstrument::GridView::Keys ? "KEYS" : "NOTE: " + juce::String (launchpad::noteParamName (s.getNoteParam()));
            if (view == viewShown) return;
            viewShown = view;
            hintShown = s.isMenuShown() ? "From the top: Acts, Blocks, mode and length, commands, generator, values, key, views. Hover a row for more."
                      : s.isNavHeld()   ? "Pages, scrolling, follow and the length of the Act."
                      : s.getView() == linnstrument::GridView::Step ? "16 steps across, pitches or drums up. Press adds or removes a note; slide along the row for its length."
                      : s.getView() == linnstrument::GridView::Keys ? "Play notes: semitones across, fourths up. A Drum Act has one drum per row."
                                                                    : "One value per step. Press STEP to go back, MENU for the other values.";
            footShown = juce::String (hub.isLinnGridConnected() ? "Mirroring your LinnStrument. " : "No LinnStrument is in use: this is a stand-in. ")
                      + "Click to touch; right-click to hold a switch or a cell.";
            repaint();
            return;
        }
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
            fillModelBox();
            footShown = hw ? juce::String ("Mirroring your ") + launchpad::modelName (hub.getSurfaceModel())
                               + ". Click a pad to press it; right-click to hold it."
                           : juce::String ("No Launchpad connected: this is a stand-in. Click a pad to press it; "
                                           "right-click (or Cmd-click) to hold it for SHIFT, CLEAR, copy and ramp gestures.");
            full = true;
        }

        const auto& s = hub.getSurface();
        juce::String view = launchpad::viewName (s.getView());
        if (s.getView() == launchpad::View::Note)
            view << ": " << launchpad::noteParamName (s.getNoteParam());
        if (s.getView() == launchpad::View::Keys)
            view << ": " << launchpad::keysLayoutLabel (s.getKeysLayout());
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
