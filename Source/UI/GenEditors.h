// GenEditors.h
//
// The small windows behind three of the generator's engines: SHAPES (polygons
// in a circle), COUNTERS (what each drum does to the others) and MAP (a square
// of drum styles). Opened from the generator panel; each holds a copy of the
// settings and reports changes, which re-render the pattern at once.

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../Generators.h"
#include "../NewMaterial.h"
#include "Theme.h"

namespace gridtheory
{

// Drum lane names, empty for a pitched Act.
using LaneNames = juce::StringArray;

class ShapesEditor : public juce::Component
{
public:
    std::function<void (const GenSettings&)> onChange;

    ShapesEditor (const GenSettings& g, LaneNames names, int loopLen)
        : gen (g), lanes (std::move (names)), steps (juce::jlimit (1, 64, loopLen))
    {
        for (int i = 0; i < kNumGenShapes; ++i)
        {
            auto& r = rows[(size_t) i];
            r.sides.addItem ("Off", 1);
            r.sides.addItem ("1 hit", 2);
            r.sides.addItem ("2 hits", 3);
            static const char* names3[] = { "Triangle", "Square", "Pentagon", "Hexagon" };
            for (int n = 3; n <= kMaxShapeSides; ++n)
                r.sides.addItem (n <= 6 ? juce::String (names3[n - 3]) : juce::String (n) + " corners", n + 1);
            r.sides.onChange = [this] { pull(); };
            addAndMakeVisible (r.sides);
            for (int l = 0; l < lanes.size(); ++l) r.lane.addItem (lanes[l], l + 1);
            r.lane.onChange = [this] { pull(); };
            addChildComponent (r.lane);
        }
        push();
        setSize (lanes.isEmpty() ? 470 : 560, 320);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& T = ui::theme();
        g.fillAll (T.panelBg);
        const auto c = circle();
        const auto mid = c.getCentre();
        const float rad = c.getWidth() * 0.5f;
        const float line = T.oneBit ? 2.0f : 1.5f;

        g.setColour (T.gridLine);
        g.drawEllipse (c, line);
        for (int s = 0; s < steps; ++s)
        {
            const auto a = point (s, rad + 2.0f), b = point (s, rad + (s % 4 == 0 ? 12.0f : 7.0f));
            g.setColour (s % 4 == 0 ? T.text : T.textMuted);
            g.drawLine ({ a, b }, s % 4 == 0 ? 2.0f : 1.0f);
        }
        for (int i = kNumGenShapes; --i >= 0;)
        {
            const auto corners = shapeCorners (gen.shapes[(size_t) i], steps);
            if (corners.empty()) continue;
            g.setColour (colour (i));
            juce::Path p;
            p.startNewSubPath (point (corners[0], rad));
            for (size_t k = 1; k < corners.size(); ++k) p.lineTo (point (corners[k], rad));
            if (corners.size() == 1) p.lineTo (mid);
            p.closeSubPath();
            g.strokePath (p, juce::PathStrokeType (i == held ? 4.0f : 2.5f));
            for (const double at : corners)
            {
                const auto dot = juce::Rectangle<float> (11.0f, 11.0f).withCentre (point (at, rad));
                g.fillEllipse (dot);
                if (i % 2 == 0) continue;
                // Hollow, because some palettes have one colour for both.
                g.setColour (T.panelBg);
                g.fillEllipse (dot.reduced (2.5f));
                g.setColour (colour (i));
            }
        }
        g.setColour (T.textMuted);
        g.setFont (ui::font (ui::Role::Ui, 13.5f));
        g.drawText ("Once round is one loop. Drag a corner to turn it.",
                    getLocalBounds().reduced (12, 6).removeFromTop (20), juce::Justification::centredLeft, false);
        for (int i = 0; i < kNumGenShapes; ++i)
        {
            g.setColour (colour (i));
            const auto key = rows[(size_t) i].sides.getBounds().withWidth (6).translated (-12, 0);
            if (i % 2 == 0) g.fillRect (key);
            else            g.drawRect (key, 2);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 40).withTrimmedLeft (290);
        for (auto& row : rows)
        {
            auto x = r.removeFromTop (26);
            r.removeFromTop (12);
            row.sides.setBounds (x.removeFromLeft (lanes.isEmpty() ? x.getWidth() : 116));
            x.removeFromLeft (6);
            row.lane.setBounds (x);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        held = -1;
        const float rad = circle().getWidth() * 0.5f;
        float best = 26.0f;
        for (int i = 0; i < kNumGenShapes; ++i)
            for (const double at : shapeCorners (gen.shapes[(size_t) i], steps))
                if (const float d = point (at, rad).getDistanceFrom (e.position); d < best) { best = d; held = i; grab = at - gen.shapes[(size_t) i].turn; }
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (held < 0) return;
        const auto v = e.position - circle().getCentre();
        const double at = std::atan2 ((double) v.x, (double) -v.y) / juce::MathConstants<double>::twoPi * steps;
        const int turn = ((int) std::lround (at - grab) % steps + steps) % steps;
        auto& s = gen.shapes[(size_t) held];
        if (turn == s.turn) return;
        s.turn = (juce::int8) turn;
        changed();
    }
    void mouseUp (const juce::MouseEvent&) override { held = -1; repaint(); }

    juce::Point<int> cornerForTest (int shape, int corner) const
    { return point (shapeCorners (gen.shapes[(size_t) shape], steps)[(size_t) corner], circle().getWidth() * 0.5f).toInt(); }

private:
    juce::Rectangle<float> circle() const { return { 30.0f, 48.0f, 240.0f, 240.0f }; }
    juce::Point<float> point (double step, float radius) const
    { return circle().getCentre().getPointOnCircumference (radius, (float) (step / steps * juce::MathConstants<double>::twoPi)); }

    static juce::Colour colour (int i)
    {
        const auto& T = ui::theme();
        const juce::Colour c[] = { T.text, T.accent, T.ledTransport, T.oneBit ? T.textMuted : T.selection };
        return c[i & 3];
    }

    void push()
    {
        const juce::ScopedValueSetter<bool> svs (updating, true);
        for (int i = 0; i < kNumGenShapes; ++i)
        {
            auto& r = rows[(size_t) i];
            const auto& s = gen.shapes[(size_t) i];
            r.sides.setSelectedId (s.sides + 1, juce::dontSendNotification);
            r.lane.setSelectedId (juce::jlimit (0, juce::jmax (0, lanes.size() - 1), (int) s.lane) + 1, juce::dontSendNotification);
            r.lane.setVisible (! lanes.isEmpty() && s.sides > 0);
        }
    }
    void pull()
    {
        if (updating) return;
        for (int i = 0; i < kNumGenShapes; ++i)
        {
            auto& s = gen.shapes[(size_t) i];
            s.sides = (juce::int8) juce::jmax (0, rows[(size_t) i].sides.getSelectedId() - 1);
            s.lane  = (juce::int8) juce::jmax (0, rows[(size_t) i].lane.getSelectedId() - 1);
        }
        push();
        changed();
    }
    void changed() { repaint(); if (onChange) onChange (gen); }

    struct Row { juce::ComboBox sides, lane; };
    GenSettings gen;
    LaneNames lanes;
    int steps, held = -1;
    double grab = 0.0;
    bool updating = false;
    std::array<Row, kNumGenShapes> rows;
};

// ---------------------------------------------------------------------------

class CountersEditor : public juce::Component
{
public:
    std::function<void (const GenSettings&)> onChange;

    CountersEditor (const GenSettings& g, LaneNames names) : gen (g), lanes (std::move (names))
    {
        shown = juce::jmin (lanes.size(), kNumGenCounters);
        for (int i = 0; i < shown; ++i)
        {
            auto* r = rows.add (new Row());
            r->count.addItem ("Off", 1);
            r->count.addItem ("Every step", 2);
            for (int n = 2; n <= kMaxCounter; ++n) r->count.addItem ("Every " + juce::String (n) + " steps", n + 1);
            int id = 1;
            for (const char* t : { "and that is all", "restarts", "adds one to", "takes one from", "picks a number for" }) r->rule.addItem (t, id++);
            for (int l = 0; l < shown; ++l) r->target.addItem (l == i ? "itself" : lanes[l], l + 1);
            for (auto* c : { &r->count, &r->rule, &r->target }) { c->onChange = [this] { pull(); }; addAndMakeVisible (*c); }
        }
        push();
        setSize (500, 44 + shown * 28);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& T = ui::theme();
        g.fillAll (T.panelBg);
        g.setColour (T.textMuted);
        g.setFont (ui::font (ui::Role::Ui, 13.5f));
        g.drawText ("Each drum counts down and plays at zero. Then it...", getLocalBounds().reduced (12, 6).removeFromTop (20), juce::Justification::centredLeft, false);
        for (int i = 0; i < rows.size(); ++i)
        {
            g.setColour (gen.counters[(size_t) i].count > 0 ? T.text : T.textMuted);
            g.drawText (lanes[i], juce::Rectangle<int> (12, rows[i]->count.getY(), 76, 24), juce::Justification::centredLeft, true);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 8).withTrimmedTop (24).withTrimmedLeft (80);
        for (auto* row : rows)
        {
            auto x = r.removeFromTop (24);
            r.removeFromTop (4);
            row->count.setBounds (x.removeFromLeft (124));  x.removeFromLeft (6);
            row->rule.setBounds (x.removeFromLeft (150));   x.removeFromLeft (6);
            row->target.setBounds (x);
        }
    }

private:
    struct Row { juce::ComboBox count, rule, target; };

    void push()
    {
        const juce::ScopedValueSetter<bool> svs (updating, true);
        for (int i = 0; i < rows.size(); ++i)
        {
            const auto& c = gen.counters[(size_t) i];
            rows[i]->count .setSelectedId (c.count + 1,  juce::dontSendNotification);
            rows[i]->rule  .setSelectedId (c.rule + 1,   juce::dontSendNotification);
            rows[i]->target.setSelectedId (juce::jmin ((int) c.target, juce::jmax (0, shown - 1)) + 1, juce::dontSendNotification);
            rows[i]->rule  .setVisible (c.count > 0);
            rows[i]->target.setVisible (c.count > 0 && c.rule != 0);
        }
    }
    void pull()
    {
        if (updating) return;
        for (int i = 0; i < rows.size(); ++i)
        {
            auto& c = gen.counters[(size_t) i];
            c.count  = (juce::int8) juce::jmax (0, rows[i]->count .getSelectedId() - 1);
            c.rule   = (juce::int8) juce::jmax (0, rows[i]->rule  .getSelectedId() - 1);
            c.target = (juce::int8) juce::jmax (0, rows[i]->target.getSelectedId() - 1);
        }
        push();
        repaint();
        if (onChange) onChange (gen);
    }

    GenSettings gen;
    LaneNames lanes;
    int shown = 0;
    bool updating = false;
    juce::OwnedArray<Row> rows;
};

// ---------------------------------------------------------------------------

class StyleMapEditor : public juce::Component
{
public:
    std::function<void (const GenSettings&)> onChange;

    explicit StyleMapEditor (const GenSettings& g) : gen (g) { setSize (440, 330); }

    void paint (juce::Graphics& g) override
    {
        const auto& T = ui::theme();
        g.fillAll (T.panelBg);
        const auto a = area();
        g.setColour (T.text);
        g.drawRect (a.expanded (1.0f), T.oneBit ? 2.0f : 1.0f);

        g.setFont (ui::font (ui::Role::Ui, 13.5f));
        for (int i = 0; i < numDrumStyles(); ++i)
        {
            const auto [x, y] = stylePosition (i);
            const auto p = at (x, y);
            const float dx = x - gen.mapX, dy = y - gen.mapY;
            g.setColour (dx * dx + dy * dy < 0.02f ? T.text : T.textMuted);
            g.fillRect (juce::Rectangle<float> (4.0f, 4.0f).withCentre (p));
            g.drawText (drumStyleName (i), juce::Rectangle<float> (90.0f, 16.0f).withCentre (p.translated (0.0f, 12.0f)).constrainedWithin (a.reduced (2.0f)),
                        juce::Justification::centred, false);
        }
        const auto p = at (gen.mapX, gen.mapY);
        g.setColour (T.accent);
        g.drawEllipse (juce::Rectangle<float> (18.0f, 18.0f).withCentre (p), 3.0f);

        g.setColour (T.textMuted);
        g.drawText ("Drag between the styles, or let Generate pick a spot.",
                    getLocalBounds().reduced (12, 6).removeFromTop (20), juce::Justification::centredLeft, false);
    }

    void mouseDown (const juce::MouseEvent& e) override { mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto a = area();
        const float x = juce::jlimit (0.0f, 1.0f, (e.position.x - a.getX()) / a.getWidth());
        const float y = juce::jlimit (0.0f, 1.0f, (a.getBottom() - e.position.y) / a.getHeight());
        gen.mapX = std::round (x * 100.0f) / 100.0f;
        gen.mapY = std::round (y * 100.0f) / 100.0f;
        repaint();
        if (onChange) onChange (gen);
    }

private:
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (14.0f).withTrimmedTop (18.0f); }
    juce::Point<float> at (float x, float y) const
    { const auto a = area(); return { a.getX() + x * a.getWidth(), a.getBottom() - y * a.getHeight() }; }

    GenSettings gen;
};

} // namespace gridtheory
