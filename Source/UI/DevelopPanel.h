// DevelopPanel.h
//
// The DEVELOP panel: how a pattern changes from one pass to the next. Docked
// under the grid like GEN and Voices (one of them at a time). Top row: Drift,
// Density and Turn. Below, on the left the way through the steps, on the
// right three rules that act every so many passes. Only a view: it holds a
// copy of the settings and reports changes.

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../Motion.h"
#include "Theme.h"

namespace gridtheory
{

// The playhead's path, drawn by hand: time from left to right, steps from
// bottom to top. A rising diagonal is the normal way through.
class PathEditor : public juce::Component
{
public:
    std::function<void (const std::array<juce::int8, 64>&, bool on)> onChange;

    PathEditor (std::array<juce::int8, 64> p, bool on, int numSteps) : path (p), steps (juce::jlimit (1, 64, numSteps))
    {
        if (! on) path.fill (-1);
        auto add = [this] (juce::TextButton& b, const char* tip, std::function<int (int, int)> f)
        {
            b.setTooltip (tip);
            b.onClick = [this, f]
            {
                for (int i = 0; i < 64; ++i) path[(size_t) i] = (juce::int8) (i < steps ? juce::jlimit (0, steps - 1, f (i, steps)) : -1);
                changed();
            };
            addAndMakeVisible (b);
        };
        add (straight, "Every step in turn: no path", [] (int i, int)   { return i; });
        add (falling,  "From the last step to the first", [] (int i, int n) { return n - 1 - i; });
        add (halves,   "Every step twice, the first half of the Act", [] (int i, int) { return i / 2; });
        add (leaps,    "One from the first half, one from the second", [] (int i, int n) { return i / 2 + (i % 2) * (n / 2); });
        add (stutter,  "The first step of each beat, twice, then on", [] (int i, int) { return i % 4 == 1 ? i - 1 : i; });
        setSize (420, 330);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& T = ui::theme();
        g.fillAll (T.panelBg);
        const auto a = area();
        const float w = a.getWidth() / (float) steps, h = a.getHeight() / (float) steps;
        g.setColour (T.gridLine);
        for (int i = 0; i <= steps; i += 4)
        {
            g.fillRect (a.getX() + i * w, a.getY(), 1.0f, a.getHeight());
            g.fillRect (a.getX(), a.getBottom() - i * h, a.getWidth(), 1.0f);
        }
        g.setColour (T.text);
        g.drawRect (a.expanded (1.0f), T.oneBit ? 2.0f : 1.0f);
        for (int i = 0; i < steps; ++i)
        {
            const int s = at (i);
            g.setColour (s == i ? T.text : T.accent);
            g.fillRect (juce::Rectangle<float> (a.getX() + i * w, a.getBottom() - (s + 1) * h, w, h).reduced (w > 8 ? 1.5f : 0.5f));
        }
        g.setColour (T.textMuted);
        g.setFont (ui::font (ui::Role::Ui, 13.5f));
        g.drawText (readout.isNotEmpty() ? readout : juce::String ("Draw: time goes right, steps go up"),
                    getLocalBounds().reduced (12, 6).removeFromTop (22), juce::Justification::centredLeft, false);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 8).removeFromBottom (24);
        const int w = (r.getWidth() - 4 * 6) / 5;
        for (auto* b : { &straight, &falling, &halves, &leaps, &stutter }) { b->setBounds (r.removeFromLeft (w)); r.removeFromLeft (6); }
    }

    void mouseDown (const juce::MouseEvent& e) override { last = -1; draw (e); }
    void mouseDrag (const juce::MouseEvent& e) override { draw (e); }
    void mouseUp   (const juce::MouseEvent&) override   { readout.clear(); repaint(); }

private:
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (14.0f).withTrimmedTop (20.0f).withTrimmedBottom (28.0f); }
    int at (int i) const { return path[(size_t) i] >= 0 ? juce::jmin (steps - 1, (int) path[(size_t) i]) : i; }

    void draw (const juce::MouseEvent& e)
    {
        const auto a = area();
        if (last < 0 && ! a.contains (e.position)) return;
        const int col = juce::jlimit (0, steps - 1, (int) ((e.position.x - a.getX()) * (float) steps / a.getWidth()));
        const int row = juce::jlimit (0, steps - 1, (int) ((a.getBottom() - e.position.y) * (float) steps / a.getHeight()));
        const bool clear = e.mods.isPopupMenu();
        // Fast strokes skip columns: fill in the line between.
        const int from = last < 0 ? col : last;
        for (int i = juce::jmin (from, col); i <= juce::jmax (from, col); ++i)
        {
            const float t = from == col ? 1.0f : (float) (i - from) / (float) (col - from);
            path[(size_t) i] = clear ? (juce::int8) -1 : (juce::int8) juce::roundToInt ((float) (last < 0 ? row : lastRow) * (1.0f - t) + (float) row * t);
        }
        last = col; lastRow = row;
        readout = "At " + juce::String (col + 1) + ": step " + juce::String (at (col) + 1);
        changed();
    }

    void changed()
    {
        bool on = false;
        for (int i = 0; i < steps; ++i) on = on || at (i) != i;
        if (! on) path.fill (-1);
        repaint();
        if (onChange) onChange (path, on);
    }

    std::array<juce::int8, 64> path;
    int steps, last = -1, lastRow = 0;
    juce::String readout;
    juce::TextButton straight { "Straight" }, falling { "Falling" }, halves { "Halves" }, leaps { "Leaps" }, stutter { "Stutter" };
};

// ---------------------------------------------------------------------------

class DevelopPanel : public juce::Component
{
public:
    static constexpr int kHeight = 128;

    std::function<void (const ActMotion&, TransportMode)> onChange;
    std::function<void()> onKeep, onClose;

    DevelopPanel()
    {
        auto bar = [this] (juce::Slider& s, double lo, double hi)
        {
            s.setSliderStyle (juce::Slider::LinearBar);
            s.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 0, 0);
            s.setVelocityBasedMode (false);
            s.setRange (lo, hi, 1);
            s.setDoubleClickReturnValue (true, 0.0);
            s.onValueChange = [this] { pull(); };
            addAndMakeVisible (s);
        };
        bar (drift, 0, 100); bar (density, -100, 100); bar (turn, -8, 8);
        drift  .setTooltip ("How far the pattern may wander from what you wrote. It starts as written and moves on "
                            "slowly, pass by pass. Back at 0 the original plays again.");
        density.setTooltip ("Left: thins the pattern out, the least important notes first. Right: fills the gaps. "
                            "The notes in the grid stay as they are. Double-click for 0.");
        turn   .setTooltip ("Moves the whole pattern by this many steps every time round. In Drum, one lane can turn "
                            "on its own: right-click its name.");
        drift  .textFromValueFunction = [] (double v) { return v < 0.5 ? juce::String ("Drift: off") : "Drift " + juce::String ((int) v) + "%"; };
        density.textFromValueFunction = [] (double v)
        { return std::abs (v) < 0.5 ? juce::String ("Density: as written") : "Density " + juce::String (v > 0 ? "+" : "") + juce::String ((int) v) + "%"; };
        turn   .textFromValueFunction = [] (double v)
        { return std::abs (v) < 0.5 ? juce::String ("Turn: off") : "Turn " + juce::String (v > 0 ? "+" : "") + juce::String ((int) v) + " a pass"; };

        int id = 1;
        for (const auto& d : kDirections) way.addItem (d.label, id++);
        way.addSeparator();
        way.addItem ("Drawn path", kPathId);
        way.setTooltip ("The way through the steps");
        way.onChange = [this]
        {
            if (updating) return;
            const int sel = way.getSelectedId();
            motion.pathOn = sel == kPathId;
            if (! motion.pathOn) direction = kDirections[(size_t) juce::jlimit (1, (int) std::size (kDirections), sel) - 1].mode;
            changed();
            if (motion.pathOn) openPath();
        };
        addAndMakeVisible (way);

        drawBtn.setTooltip ("Draw the playhead's path: up is later in the Act, flat repeats a step, down plays backwards");
        drawBtn.onClick = [this] { openPath(); };
        keepBtn.setTooltip ("Writes the pass you hear now into the grid, and sets Drift, Density and Turn back to 0");
        keepBtn.onClick = [this] { if (onKeep) onKeep(); };
        closeBtn.setTooltip ("Close");
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        for (auto* b : { &drawBtn, &keepBtn, &closeBtn }) addAndMakeVisible (*b);

        for (auto& r : rows)
        {
            r.every.addItem ("Rule: off", 1);
            r.every.addItem ("Every pass", 2);
            for (int n : { 2, 3, 4, 5, 6, 7, 8, 12, 16 }) r.every.addItem ("Every " + juce::String (n) + " passes", n + 1);
            r.every.setTooltip ("How often the rule acts: on the last of this many passes");
            int a = 1;
            for (const char* name : { "Backwards", "Stutter", "Shuffle", "Leave out", "Twice as many hits", "Octave up", "Octave down", "Fifth up" })
                r.action.addItem (name, a++);
            r.where.addItem ("All of it", 1); r.where.addItem ("Last half", 2);
            r.where.addItem ("Last quarter", 3); r.where.addItem ("Last eighth", 4);
            for (auto* c : { &r.every, &r.action, &r.where }) { c->onChange = [this] { pull(); }; addAndMakeVisible (*c); }
        }
        refresh();
    }

    // Never fires onChange. Cheap when nothing changed.
    void setData (int numSteps, const ActMotion& m, TransportMode d, bool canKeep)
    {
        if (numSteps == steps && m == motion && d == direction && canKeep == keepable) return;
        steps = numSteps; motion = m; direction = d; keepable = canKeep;
        refresh();
    }

    void lookAndFeelChanged() override { refresh(); }   // sent on a theme change

    void openPath()
    {
        auto* top = getTopLevelComponent();
        auto ed = std::make_unique<PathEditor> (motion.path, motion.pathOn, steps);
        juce::Component::SafePointer<DevelopPanel> safe (this);
        ed->onChange = [safe] (const std::array<juce::int8, 64>& p, bool on)
        {
            if (safe == nullptr) return;
            safe->motion.path = p;
            safe->motion.pathOn = on;
            safe->changed();
        };
        // Parented to the editor's window, so it closes with the plugin UI.
        juce::CallOutBox::launchAsynchronously (std::move (ed), top->getLocalArea (this, drawBtn.getBounds()), top);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& T = ui::theme();
        if (T.oneBit)
        {
            g.setColour (T.panelBg);
            g.fillRect (getLocalBounds());
            g.setColour (T.divider);
            g.drawRect (getLocalBounds(), 2);
        }
        else
        {
            const auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (juce::Colour (0xFF161616));
            g.fillRoundedRectangle (r, 6.0f);
            g.setColour (juce::Colour (0xFF5BC8AF).withAlpha (0.5f));
            g.drawRoundedRectangle (r, 6.0f, 1.0f);
        }
        g.setFont (ui::font (ui::Role::Ui, 14.0f, true));
        g.setColour (T.oneBit ? T.text : juce::Colour (0xFFA8E8D8));
        g.drawText ("DEVELOP", titleArea, juce::Justification::centredLeft, false);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        auto top = r.removeFromTop (24);
        closeBtn.setBounds (top.removeFromRight (24)); top.removeFromRight (6);
        keepBtn .setBounds (top.removeFromRight (60)); top.removeFromRight (6);
        titleArea = top.removeFromLeft (72);           top.removeFromLeft (6);
        const int w = (top.getWidth() - 12) / 3;
        for (auto* s : { &drift, &density, &turn }) { s->setBounds (top.removeFromLeft (w)); top.removeFromLeft (6); }
        r.removeFromTop (6);

        auto left = r.removeFromLeft (juce::jlimit (180, 260, r.getWidth() * 3 / 10));
        way.setBounds (left.removeFromTop (24)); left.removeFromTop (4);
        drawBtn.setBounds (left.removeFromTop (24));
        r.removeFromLeft (14);
        for (auto& row : rows)
        {
            auto x = r.removeFromTop (24);
            r.removeFromTop (4);
            const int cw = (x.getWidth() - 12) / 3;
            for (auto* c : { &row.every, &row.action, &row.where }) { c->setBounds (x.removeFromLeft (cw)); x.removeFromLeft (6); }
        }
    }

private:
    static constexpr int kPathId = 100;
    struct Row { juce::ComboBox every, action, where; };

    void refresh()
    {
        const juce::ScopedValueSetter<bool> svs (updating, true);
        drift  .setValue (std::round (motion.drift * 100.0f),   juce::dontSendNotification);
        density.setValue (std::round (motion.density * 100.0f), juce::dontSendNotification);
        turn   .setValue (motion.turn, juce::dontSendNotification);
        for (auto* s : { &drift, &density, &turn }) s->updateText();
        int id = kPathId;
        for (int i = 0; ! motion.pathOn && i < (int) std::size (kDirections); ++i) if (kDirections[i].mode == direction) id = i + 1;
        way.setSelectedId (id, juce::dontSendNotification);
        keepBtn.setEnabled (keepable);
        for (int i = 0; i < kNumPassRules; ++i)
        {
            auto& r = rows[(size_t) i];
            const auto& rule = motion.rules[(size_t) i];
            // An "every" the menu does not list (from elsewhere) shows as text.
            r.every .setSelectedId (juce::jlimit (0, 16, rule.every) + 1, juce::dontSendNotification);
            if (r.every.getSelectedId() == 0) r.every.setText ("Every " + juce::String (rule.every) + " passes", juce::dontSendNotification);
            r.action.setSelectedId ((int) rule.action + 1, juce::dontSendNotification);
            r.where .setSelectedId ((int) rule.where + 1,  juce::dontSendNotification);
            r.action.setVisible (rule.every > 0);     // an unused rule is one quiet box
            r.where .setVisible (rule.every > 0);
        }
        repaint();
    }

    void pull()
    {
        if (updating) return;
        motion.drift   = (float) drift.getValue() / 100.0f;
        motion.density = (float) density.getValue() / 100.0f;
        motion.turn    = (int) turn.getValue();
        for (int i = 0; i < kNumPassRules; ++i)
        {
            auto& r = rows[(size_t) i];
            auto& rule = motion.rules[(size_t) i];
            if (r.every.getSelectedId() > 0) rule.every = r.every.getSelectedId() - 1;
            rule.action = (PassAction) juce::jmax (0, r.action.getSelectedId() - 1);
            rule.where  = (PassWhere)  juce::jmax (0, r.where.getSelectedId() - 1);
        }
        changed();
    }

    void changed() { refresh(); if (onChange) onChange (motion, direction); }

    bool updating = false, keepable = false;
    int steps = 16;
    ActMotion motion;
    TransportMode direction = TransportMode::Forward;
    juce::Slider drift, density, turn;
    juce::ComboBox way;
    juce::TextButton drawBtn { "Draw path..." }, keepBtn { "Keep" }, closeBtn { "x" };
    std::array<Row, kNumPassRules> rows;
    juce::Rectangle<int> titleArea;
};

} // namespace gridtheory
