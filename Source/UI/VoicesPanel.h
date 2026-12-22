// VoicesPanel.h
//
// The VOICES panel: docked under the grid like GEN (one of the two at a
// time). Top row: the Act's separate loops for rhythm, pitch and velocity.
// Below: three canon voices, extra playheads on the same notes. Only a view:
// it holds a copy of both settings and reports changes.

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../GridTheoryTypes.h"
#include "../Palette.h"
#include "Theme.h"

namespace gridtheory
{

class VoicesPanel : public juce::Component
{
public:
    static constexpr int kHeight = 128;
    using Canon = std::array<CanonVoice, kNumCanonVoices>;

    std::function<void (const ParamLoops&, const Canon&)> onChange;
    std::function<void()> onClose;

    VoicesPanel()
    {
        auto bar = [this] (juce::Slider& s, double lo, double hi, double step)
        {
            s.setSliderStyle (juce::Slider::LinearBar);
            s.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 0, 0);
            s.setVelocityBasedMode (false);
            s.setRange (lo, hi, step);
            s.onValueChange = [this] { pull(); };
            addAndMakeVisible (s);
        };

        for (auto* s : { &rhythm, &pitch, &velocity }) { bar (*s, 0, 64, 1); s->setDoubleClickReturnValue (true, 0.0); }
        rhythm  .setTooltip ("How many steps the rhythm runs over before it starts again. The notes past it "
                             "still feed the pitch loop. All the way left: the whole Act.");
        pitch   .setTooltip ("How many pitches to cycle through. Five pitches over a 16-step rhythm land on "
                             "different steps every time round. All the way left: each step keeps its own.");
        velocity.setTooltip ("The same for velocities: accents that move against the rhythm and the pitches.");
        rhythm  .textFromValueFunction = [] (double v) { return label ("Rhythm", (int) v, "steps"); };
        pitch   .textFromValueFunction = [this] (double v) { return label ("Pitch", (int) v, unit()); };
        velocity.textFromValueFunction = [this] (double v) { return label ("Velocity", (int) v, unit()); };

        addAndMakeVisible (perStep);
        perStep.setTooltip ("What moves the pitch and velocity loops on: every note that plays, or every "
                            "step whether it plays or not.");
        perStep.onClick = [this]
        {
            loops.perStep = ! loops.perStep;
            refresh();
            if (onChange) onChange (loops, canon);
        };

        for (int i = 0; i < kNumCanonVoices; ++i)
        {
            auto& r = rows[(size_t) i];
            for (auto* b : { &r.on, &r.reverse, &r.invert })
            {
                b->setClickingTogglesState (true);
                b->onClick = [this] { pull(); };
                addAndMakeVisible (*b);
            }
            r.on.setButtonText ("Voice " + juce::String (i + 2));   // the lead is voice 1
            r.on     .setTooltip ("Another playhead on the same notes: it enters after the lead, at its own speed.");
            r.reverse.setTooltip ("Plays the Act backwards");
            r.invert .setTooltip ("Turns the tune upside down around the Act's first note, in the scale");

            bar (r.delay, 0, 64, 1);
            bar (r.transpose, -21, 21, 1);
            bar (r.level, 0, 100, 1);
            r.delay.setDoubleClickReturnValue (true, 4.0);
            r.transpose.setDoubleClickReturnValue (true, 0.0);
            r.level.setDoubleClickReturnValue (true, 80.0);
            r.delay.textFromValueFunction = [] (double v)
            {
                const int n = (int) v;
                return n == 0 ? juce::String ("With lead") : "After " + juce::String (n) + (n == 1 ? " step" : " steps");
            };
            r.transpose.textFromValueFunction = [] (double v)
            { return "Move " + juce::String (v > 0 ? "+" : "") + juce::String ((int) v); };
            r.transpose.setTooltip ("Scale steps up or down: +7 is an octave in a seven-note scale, +4 a fifth");
            r.level.textFromValueFunction = [] (double v) { return "Level " + juce::String ((int) v) + "%"; };

            for (int s = 0; s < (int) kSpeeds.size(); ++s) r.speed.addItem (kSpeeds[(size_t) s].label, s + 1);
            r.speed.setTooltip ("Speed against the lead");
            r.channel.addItem ("Act ch", 1);
            for (int c = 1; c <= 16; ++c) r.channel.addItem ("Ch " + juce::String (c), c + 1);
            r.channel.setTooltip ("MIDI channel: the Act's own, or another synth. In Mono, a voice needs its own "
                                  "channel to slide.");
            for (auto* b : { &r.speed, &r.channel }) { b->onChange = [this] { pull(); }; addAndMakeVisible (*b); }
        }

        addAndMakeVisible (closeBtn);
        closeBtn.setTooltip ("Close");
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        refresh();
    }

    // Never fires onChange. Cheap when nothing changed.
    void setData (bool isAvailable, int actLen, const ParamLoops& l, const Canon& c)
    {
        actLen = juce::jlimit (1, 64, actLen);
        if (isAvailable == available && actLen == length && l == loops && c == canon) return;
        available = isAvailable;
        length = actLen;
        loops = l;
        canon = c;
        refresh();
    }

    void lookAndFeelChanged() override { refresh(); }   // sent on a theme change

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
            g.setColour (juce::Colour (0xFFB48CFF).withAlpha (0.5f));
            g.drawRoundedRectangle (r, 6.0f, 1.0f);
        }
        static const auto& titleFont = *new juce::Font (juce::FontOptions (12.0f, juce::Font::bold));
        g.setFont (T.oneBit ? ui::font (ui::Role::Ui, 12.0f, true) : titleFont);
        g.setColour (T.oneBit ? T.text : juce::Colour (0xFFD0B8FF));
        g.drawText (available ? "LOOPS" : "VOICES", titleArea, juce::Justification::centredLeft, false);
        if (! available)
        {
            static const auto& noteFont = *new juce::Font (juce::FontOptions (12.0f));
            g.setFont (T.oneBit ? ui::font (ui::Role::Ui, 11.0f) : noteFont);
            g.setColour (T.oneBit ? T.textMuted : juce::Colour (0xFFAAAAAA));
            g.drawFittedText ("Separate loops and extra voices work in Mono and Poly Acts. In Drum, "
                              "right-click a lane's name for its own length and rate.",
                              getLocalBounds().reduced (12, 34), juce::Justification::topLeft, 2);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        auto top = r.removeFromTop (24);
        closeBtn.setBounds (top.removeFromRight (24));
        top.removeFromRight (6);
        titleArea = top.removeFromLeft (64);
        top.removeFromLeft (6);
        perStep.setBounds (top.removeFromRight (104));
        top.removeFromRight (6);
        const int w = (top.getWidth() - 12) / 3;
        for (auto* s : { &rhythm, &pitch, &velocity }) { s->setBounds (top.removeFromLeft (w)); top.removeFromLeft (6); }
        r.removeFromTop (6);

        for (auto& row : rows)
        {
            auto x = r.removeFromTop (24);
            r.removeFromTop (4);
            row.on.setBounds (x.removeFromLeft (64));         x.removeFromLeft (6);
            row.channel.setBounds (x.removeFromRight (70));   x.removeFromRight (4);
            row.invert .setBounds (x.removeFromRight (50));   x.removeFromRight (4);
            row.reverse.setBounds (x.removeFromRight (60));   x.removeFromRight (6);
            row.speed.setBounds (x.removeFromLeft (76));      x.removeFromLeft (6);
            const int bw = (x.getWidth() - 12) / 3;
            for (auto* s : { &row.delay, &row.transpose, &row.level }) { s->setBounds (x.removeFromLeft (bw)); x.removeFromLeft (6); }
        }
    }

private:
    struct Speed { int num, den; const char* label; };
    static constexpr std::array<Speed, 11> kSpeeds { {
        { 1, 1, "x1" }, { 2, 1, "x2" }, { 1, 2, "x1/2" }, { 3, 2, "x3/2" }, { 2, 3, "x2/3" },
        { 4, 3, "x4/3" }, { 3, 4, "x3/4" }, { 3, 1, "x3" }, { 1, 3, "x1/3" }, { 4, 1, "x4" }, { 1, 4, "x1/4" } } };

    struct Row
    {
        juce::TextButton on, reverse { "Reverse" }, invert { "Invert" };
        juce::Slider delay, transpose, level;
        juce::ComboBox speed, channel;
    };

    static juce::String label (const char* what, int n, const char* unitName)
    {
        juce::String s (what);
        return n <= 0 ? s + ": off" : s + " " + juce::String (n) + " " + unitName;
    }
    const char* unit() const { return loops.perStep ? "steps" : "notes"; }

    void refresh()
    {
        const juce::ScopedValueSetter<bool> svs (updating, true);
        const bool oneBit = ui::theme().oneBit;
        for (auto* s : { &rhythm, &pitch, &velocity }) s->setRange (0, juce::jmax (2, length), 1);
        rhythm  .setValue (loops.rhythmLen, juce::dontSendNotification);
        pitch   .setValue (loops.pitchLen,  juce::dontSendNotification);
        velocity.setValue (loops.velLen,    juce::dontSendNotification);
        for (auto* s : { &rhythm, &pitch, &velocity }) s->updateText();
        perStep.setButtonText (loops.perStep ? "Moves per step" : "Moves per note");

        for (int i = 0; i < kNumCanonVoices; ++i)
        {
            auto& r = rows[(size_t) i];
            const auto& v = canon[(size_t) i];
            r.on     .setToggleState (v.on,      juce::dontSendNotification);
            r.reverse.setToggleState (v.reverse, juce::dontSendNotification);
            r.invert .setToggleState (v.invert,  juce::dontSendNotification);
            r.delay    .setValue (v.delaySteps, juce::dontSendNotification);
            r.transpose.setValue (v.transpose,  juce::dontSendNotification);
            r.level    .setValue (std::round (v.level * 100.0f), juce::dontSendNotification);
            for (auto* s : { &r.delay, &r.transpose, &r.level }) s->updateText();
            int sp = 0;   // 2/4 and 1/2 are the same speed
            for (int k = 0; k < (int) kSpeeds.size(); ++k)
                if (kSpeeds[(size_t) k].num * v.rateDen == kSpeeds[(size_t) k].den * v.rateNum) sp = k;
            r.speed  .setSelectedId (sp + 1, juce::dontSendNotification);
            r.channel.setSelectedId (juce::jlimit (0, 16, v.channel) + 1, juce::dontSendNotification);
            // Each voice's button carries its grid colour, except in 1-bit
            // themes, where on = inverted like every other button.
            if (oneBit)
            {
                r.on.removeColour (juce::TextButton::textColourOnId);
                r.on.removeColour (juce::TextButton::buttonOnColourId);
            }
            else
            {
                r.on.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
                r.on.setColour (juce::TextButton::buttonOnColourId,
                                juce::Colour (palette::canonARGB (i)).withMultipliedBrightness (0.6f));
            }
            // Editable while off, but clearly off (1-bit has no in-between shades).
            const float a = v.on || oneBit ? 1.0f : 0.5f;
            for (auto* c : std::initializer_list<juce::Component*> { &r.reverse, &r.invert, &r.delay, &r.transpose,
                                                                     &r.level, &r.speed, &r.channel })
                c->setAlpha (a);
        }
        for (auto* c : getChildren()) if (c != &closeBtn) c->setVisible (available);
        repaint();
    }

    void pull()
    {
        if (updating) return;
        loops.rhythmLen = (int) rhythm.getValue();
        loops.pitchLen  = (int) pitch.getValue();
        loops.velLen    = (int) velocity.getValue();
        for (int i = 0; i < kNumCanonVoices; ++i)
        {
            auto& r = rows[(size_t) i];
            auto& v = canon[(size_t) i];
            v.on = r.on.getToggleState();
            v.reverse = r.reverse.getToggleState();
            v.invert = r.invert.getToggleState();
            v.delaySteps = (int) r.delay.getValue();
            v.transpose = (int) r.transpose.getValue();
            v.level = (float) r.level.getValue() / 100.0f;
            const auto& sp = kSpeeds[(size_t) juce::jlimit (0, (int) kSpeeds.size() - 1, r.speed.getSelectedId() - 1)];
            v.rateNum = sp.num;
            v.rateDen = sp.den;
            v.channel = juce::jmax (0, r.channel.getSelectedId() - 1);
        }
        refresh();
        if (onChange) onChange (loops, canon);
    }

    bool available = true, updating = false;
    int length = 16;
    ParamLoops loops;
    Canon canon {};
    juce::Slider rhythm, pitch, velocity;
    juce::TextButton perStep, closeBtn { "x" };
    std::array<Row, kNumCanonVoices> rows;
    juce::Rectangle<int> titleArea;
};

} // namespace gridtheory
