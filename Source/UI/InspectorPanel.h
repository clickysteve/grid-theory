// InspectorPanel.h
//
// The inspector: a column docked to the right of the Act grid showing the
// focused note and its step, every field editable in place. The grid owns
// the focus (place a note, grab its edge, right-click it or Shift-click it);
// the editor reads the values into an InspectorData, pushes them here, and
// applies each edit through onEdit (one coalesced undo step per drag). This
// component is only the view.

#pragma once

#include "Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace gridtheory
{

struct InspectorData
{
    bool hasStep = false;
    bool hasNote = false;
    int  step = -1;              // absolute, 0-based
    int  noteCount = 0;          // notes on the step
    bool pitched = true;         // Mono / Poly / Arp (pitch can move)
    bool mono = false;           // slide applies
    juce::String noteName;       // "C3" or the drum lane name
    float velocity = 0.8f, gate = 0.95f, probability = 1.0f;
    int   lengthSteps = 1, maxLength = 64;
    bool  slide = false;
    int   ratchet = 1;
    int   ratchetCurve = 0, ratchetFade = 0, ratchetPitch = 0;   // GridStep's shape fields
    float nudge = 0.0f, nudgeLimit = 0.5f;   // steps
    bool  muted = false;
    juce::String condition;      // label, empty = none

    bool operator== (const InspectorData& o) const
    {
        return hasStep == o.hasStep && hasNote == o.hasNote && step == o.step
            && noteCount == o.noteCount && pitched == o.pitched && mono == o.mono
            && noteName == o.noteName && velocity == o.velocity && gate == o.gate
            && probability == o.probability && lengthSteps == o.lengthSteps
            && maxLength == o.maxLength && slide == o.slide && ratchet == o.ratchet
            && ratchetCurve == o.ratchetCurve && ratchetFade == o.ratchetFade
            && ratchetPitch == o.ratchetPitch
            && nudge == o.nudge && nudgeLimit == o.nudgeLimit && muted == o.muted && condition == o.condition;
    }
    bool operator!= (const InspectorData& o) const { return ! (*this == o); }
};

class InspectorPanel : public juce::Component
{
public:
    enum class Field { Velocity, Length, Gate, Chance, Slide, Pitch, Ratchet, Nudge, Mute, DeleteNote,
                       RatchetCurve, RatchetFade, RatchetPitch };

    // value: the new value (Pitch: -1 / +1 row; Slide / Mute: 0 or 1).
    std::function<void (Field, double)> onEdit;
    std::function<void (juce::Point<int> screenPos)> onCondition;
    std::function<void()> onClose;

    InspectorPanel()
    {
        auto bar = [this] (juce::Slider& s, Field f)
        {
            s.setSliderStyle (juce::Slider::LinearBar);
            s.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 0, 0);
            s.setVelocityBasedMode (false);
            s.onValueChange = [this, f, &s] { if (! updating && onEdit) onEdit (f, s.getValue()); };
            addChildComponent (s);
        };
        bar (velocity, Field::Velocity);
        bar (length,   Field::Length);
        bar (gate,     Field::Gate);
        bar (chance,   Field::Chance);
        bar (ratchet,  Field::Ratchet);
        bar (nudge,    Field::Nudge);
        bar (rCurve,   Field::RatchetCurve);
        bar (rFade,    Field::RatchetFade);
        bar (rPitch,   Field::RatchetPitch);

        for (auto* s : { &rCurve, &rFade }) { s->setRange (-100, 100, 5); s->setDoubleClickReturnValue (true, 0.0); }
        rPitch.setRange (-7, 7, 1);
        rPitch.setDoubleClickReturnValue (true, 0.0);
        rCurve.textFromValueFunction = [] (double v)
        { return v == 0 ? juce::String ("Even") : (v > 0 ? "Speed up " : "Slow down ") + juce::String (std::abs ((int) v)) + "%"; };
        rFade.textFromValueFunction = [] (double v)
        { return v == 0 ? juce::String ("Level flat") : (v > 0 ? "Build up " : "Fade out ") + juce::String (std::abs ((int) v)) + "%"; };
        rPitch.textFromValueFunction = [] (double v)
        { return v == 0 ? juce::String ("Same pitch") : (v > 0 ? "Climb +" : "Fall ") + juce::String ((int) v) + " each"; };
        rCurve.setTooltip ("Ratchet timing: the repeats bunch up towards the end, or start fast and slow down");
        rFade .setTooltip ("Ratchet level: the repeats get louder, or die away");
        rPitch.setTooltip ("Ratchet pitch: scale steps added with every repeat");

        velocity.setRange (1, 127, 1);
        velocity.textFromValueFunction = [] (double v) { return "Velocity " + juce::String ((int) v); };
        length.setRange (1, 64, 1);
        length.textFromValueFunction = [] (double v) { return "Length " + juce::String ((int) v) + ((int) v == 1 ? " step" : " steps"); };
        gate.setRange (5, 100, 1);
        gate.textFromValueFunction = [] (double v) { return "Gate " + juce::String ((int) v) + "%"; };
        chance.setRange (0, 100, 1);
        chance.textFromValueFunction = [] (double v) { return "Chance " + juce::String ((int) v) + "%"; };
        ratchet.setRange (0, 5, 1);   // index into kRatchets
        ratchet.textFromValueFunction = [] (double v)
        {
            const int n = kRatchets[(size_t) juce::jlimit (0, 5, (int) v)];
            return n == 1 ? juce::String ("Ratchet off") : "Ratchet x" + juce::String (n);
        };
        nudge.setRange (-50, 50, 1);
        nudge.textFromValueFunction = [] (double v)
        {
            const int n = (int) v;
            return n == 0 ? juce::String ("Nudge 0") : "Nudge " + juce::String (n > 0 ? "+" : "") + juce::String (n) + "%";
        };
        for (auto* s : { &velocity, &length, &gate, &chance, &ratchet, &nudge })
            s->setDoubleClickReturnValue (true, s == &velocity ? 102.0 : s == &length ? 1.0
                                              : s == &gate ? 95.0 : s == &chance ? 100.0 : 0.0);

        for (auto* b : { &pitchDown, &pitchUp, &slideBtn, &muteBtn, &condBtn, &deleteBtn })
            addChildComponent (b);
        addAndMakeVisible (closeBtn);
        slideBtn.setClickingTogglesState (true);
        muteBtn .setClickingTogglesState (true);

        pitchDown.setTooltip ("Move the note down a row (Shift-click: an octave in pitched modes)");
        pitchUp  .setTooltip ("Move the note up a row");
        slideBtn .setTooltip ("Mono: glide into the next note");
        muteBtn  .setTooltip ("Mute the whole step");
        condBtn  .setTooltip ("When the step plays: every pass, 1:4, 50%, PRE, FILL...");
        deleteBtn.setTooltip ("Delete this note");
        closeBtn .setTooltip ("Close the inspector");

        pitchDown.onClick = [this] { if (onEdit) onEdit (Field::Pitch, juce::ModifierKeys::currentModifiers.isShiftDown() ? -7.0 : -1.0); };
        pitchUp  .onClick = [this] { if (onEdit) onEdit (Field::Pitch, juce::ModifierKeys::currentModifiers.isShiftDown() ?  7.0 :  1.0); };
        slideBtn .onClick = [this] { if (! updating && onEdit) onEdit (Field::Slide, slideBtn.getToggleState() ? 1.0 : 0.0); };
        muteBtn  .onClick = [this] { if (! updating && onEdit) onEdit (Field::Mute,  muteBtn .getToggleState() ? 1.0 : 0.0); };
        deleteBtn.onClick = [this] { if (onEdit) onEdit (Field::DeleteNote, 0.0); };
        condBtn  .onClick = [this] { if (onCondition) onCondition (condBtn.getScreenBounds().getBottomLeft()); };
        closeBtn .onClick = [this] { if (onClose) onClose(); };
    }

    // Push new values. Repaints / relayouts only when something changed, so
    // the editor can call it from a timer.
    void setData (const InspectorData& d)
    {
        if (d == data && initialised) return;
        initialised = true;
        const juce::ScopedValueSetter<bool> svs (updating, true);
        const bool shapeChanged = d.hasNote != data.hasNote || d.hasStep != data.hasStep
                               || d.pitched != data.pitched || d.mono != data.mono
                               || (d.ratchet > 1) != (data.ratchet > 1);
        data = d;

        velocity.setValue (std::round (d.velocity * 127.0f), juce::dontSendNotification);
        length  .setRange (1, juce::jmax (2, d.maxLength), 1);
        length  .setValue (d.lengthSteps, juce::dontSendNotification);
        gate    .setValue (std::round (d.gate * 100.0f), juce::dontSendNotification);
        chance  .setValue (std::round (d.probability * 100.0f), juce::dontSendNotification);
        int ri = 0;
        for (int i = 0; i < 6; ++i) if (kRatchets[(size_t) i] == d.ratchet) ri = i;
        ratchet .setValue (ri, juce::dontSendNotification);
        rCurve.setValue (d.ratchetCurve, juce::dontSendNotification);
        rFade .setValue (d.ratchetFade,  juce::dontSendNotification);
        rPitch.setValue (d.ratchetPitch, juce::dontSendNotification);
        for (auto* s : { &rCurve, &rFade, &rPitch }) s->updateText();
        nudge   .setRange (-100.0 * d.nudgeLimit, 100.0 * d.nudgeLimit, 1);
        nudge   .setValue (std::round (d.nudge * 100.0f), juce::dontSendNotification);
        slideBtn.setToggleState (d.slide, juce::dontSendNotification);
        muteBtn .setToggleState (d.muted, juce::dontSendNotification);
        muteBtn .setButtonText (d.muted ? "Muted" : "Mute");
        condBtn .setButtonText (d.condition.isEmpty() ? juce::String ("Every pass") : "When: " + d.condition);
        for (auto* s : { &velocity, &length, &gate, &chance, &ratchet, &nudge }) s->updateText();

        for (auto* c : { (juce::Component*) &velocity, (juce::Component*) &length, (juce::Component*) &gate,
                         (juce::Component*) &chance, (juce::Component*) &deleteBtn })
            c->setVisible (d.hasNote);
        pitchDown.setVisible (d.hasNote && d.pitched);
        pitchUp  .setVisible (d.hasNote && d.pitched);
        slideBtn .setVisible (d.hasNote && d.mono);
        for (auto* c : { (juce::Component*) &ratchet, (juce::Component*) &nudge,
                         (juce::Component*) &muteBtn, (juce::Component*) &condBtn })
            c->setVisible (d.hasStep);
        rCurve.setVisible (d.hasStep && d.ratchet > 1);
        rFade .setVisible (d.hasStep && d.ratchet > 1);
        rPitch.setVisible (d.hasStep && d.ratchet > 1 && d.pitched);

        if (shapeChanged) resized();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        namespace gui = gridtheory::ui;
        const auto& T = gui::theme();
        const bool oneBit = T.oneBit;
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        if (oneBit)
        {
            g.setColour (T.panelBg);
            g.fillRect (getLocalBounds());
            g.setColour (T.divider);
            g.drawRect (getLocalBounds(), 2);
        }
        else
        {
            g.setColour (juce::Colour (0xFF161616));
            g.fillRoundedRectangle (r, 6.0f);
            g.setColour (juce::Colour (0xFF5AC8FA).withAlpha (0.45f));
            g.drawRoundedRectangle (r, 6.0f, 1.0f);
        }

        static const auto& titleFontC = *new juce::Font (juce::FontOptions (12.0f, juce::Font::bold));
        static const auto& bigFontC = *new juce::Font (juce::FontOptions (15.0f, juce::Font::bold));
        static const auto& smallFontC = *new juce::Font (juce::FontOptions (11.0f));
        const juce::Font& titleFont = oneBit ? gui::font (gui::Role::Ui, 12.0f, true) : titleFontC;
        const juce::Font& bigFont   = oneBit ? gui::font (gui::Role::Ui, 16.0f, true) : bigFontC;
        const juce::Font& smallFont = oneBit ? gui::font (gui::Role::Ui, 11.0f) : smallFontC;

        g.setFont (titleFont);
        g.setColour (oneBit ? T.text : juce::Colour (0xFF8FD8FF));
        g.drawText ("INSPECT", titleArea, juce::Justification::centredLeft, false);

        if (data.hasNote)
        {
            g.setFont (bigFont);
            g.setColour (oneBit ? T.textStrong : juce::Colour (0xFFEDEDED));
            g.drawText (data.noteName, pitchArea, juce::Justification::centred, true);
        }
        if (data.hasStep)
        {
            g.setFont (titleFont);
            g.setColour (oneBit ? T.textMuted : juce::Colour (0xFF9A9A9A));
            juce::String s = "STEP " + juce::String (data.step + 1);
            if (data.noteCount > 1) s << "  (" << data.noteCount << " notes)";
            g.drawText (s, stepHeader, juce::Justification::centredLeft, false);
        }
        if (! data.hasNote)
        {
            g.setFont (smallFont);
            g.setColour (oneBit ? T.textMuted : juce::Colour (0xFF8A8A8A));
            g.drawFittedText (data.hasStep ? "No note picked on this step.\nShift-click a note to inspect it."
                                           : "Shift-click a note to inspect it.\n\nPlacing a note or right-clicking "
                                             "one also shows it here.",
                              hintArea, juce::Justification::centredTop, 5);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        auto top = r.removeFromTop (22);
        closeBtn.setBounds (top.removeFromRight (22));
        titleArea = top;
        r.removeFromTop (6);

        const int rowH = 24, gap = 5;
        auto row = [&r, rowH, gap] { auto x = r.removeFromTop (rowH); r.removeFromTop (gap); return x; };

        hintArea = {};
        if (data.hasNote)
        {
            auto p = row();
            pitchDown.setBounds (p.removeFromLeft (26));
            pitchUp  .setBounds (p.removeFromRight (26));
            pitchArea = p;
            velocity.setBounds (row());
            length  .setBounds (row());
            gate    .setBounds (row());
            chance  .setBounds (row());
            auto b = row();
            if (data.mono)
            {
                slideBtn.setBounds (b.removeFromLeft ((b.getWidth() - 4) / 2));
                b.removeFromLeft (4);
            }
            deleteBtn.setBounds (b);
            r.removeFromTop (6);
        }
        else
        {
            hintArea = r.removeFromTop (60);
        }

        stepHeader = r.removeFromTop (18);
        r.removeFromTop (3);
        ratchet.setBounds (row());
        if (data.ratchet > 1)
        {
            rCurve.setBounds (row());
            rFade .setBounds (row());
            if (data.pitched) rPitch.setBounds (row());
        }
        nudge  .setBounds (row());
        condBtn.setBounds (row());
        muteBtn.setBounds (row());
    }

private:
    static constexpr std::array<int, 6> kRatchets { 1, 2, 3, 4, 6, 8 };

    InspectorData data;
    bool initialised = false;
    bool updating = false;

    juce::Slider velocity, length, gate, chance, ratchet, nudge, rCurve, rFade, rPitch;
    juce::TextButton pitchDown { "-" }, pitchUp { "+" };
    juce::TextButton slideBtn { "Slide" }, muteBtn { "Mute" }, condBtn { "Every pass" };
    juce::TextButton deleteBtn { "Delete" }, closeBtn { "x" };
    juce::Rectangle<int> titleArea, pitchArea, stepHeader, hintArea;
};

} // namespace gridtheory
