// PerformPanel.h
//
// The PERFORM panel: playing the pattern rather than editing it. Docked under
// the grid like GEN, Voices and Develop. Top row: effects that last while a
// button is held. Then the fader between two scenes, what the nearer scene
// adds, and when a picked Act starts. Only a view: it holds a copy and reports
// changes.

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../Perform.h"
#include "Theme.h"

namespace gridtheory
{

// A TextButton whose right-click does something else.
class PopupButton : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;
    std::function<void()> onPopup;
    void mouseDown (const juce::MouseEvent& e) override
    {
        popup = onPopup != nullptr && e.mods.isPopupMenu();
        if (popup) onPopup(); else juce::TextButton::mouseDown (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (! popup) juce::TextButton::mouseDrag (e); }
    void mouseUp   (const juce::MouseEvent& e) override { if (! popup) juce::TextButton::mouseUp (e); popup = false; }
private:
    bool popup = false;
};

class PerformPanel : public juce::Component
{
public:
    static constexpr int kHeight = 130;

    struct Data
    {
        std::array<Scene, 2> scenes;
        float fader = 0.0f;                       // 0 = A, 1 = B
        Project::Launch launch = Project::Launch::Now;
        bool  carryOn = false, drums = false;
        int   recordedBars = -1;                  // -1 = not recording
        bool operator== (const Data& o) const
        {
            return scenes == o.scenes && fader == o.fader && launch == o.launch && carryOn == o.carryOn
                && drums == o.drums && recordedBars == o.recordedBars;
        }
    };

    std::function<void (juce::uint32)> onHold;    // HoldFx bits now held
    std::function<void (int which, const Scene&)> onScene;
    std::function<void (float)> onFader;
    std::function<void (bool)>  onFaderDrag;      // true at the start, false at the end
    std::function<void (Project::Launch, bool)> onLaunch;
    std::function<void()> onRecord, onClose;
    std::function<juce::StringArray()> laneNames;

    PerformPanel()
    {
        static const char* const names[kNumHoldFx] = { "Beat loop", "1/2 beat", "Freeze", "Reverse", "Slow", "Fast", "Octave", "Thin" };
        static const char* const tips[kNumHoldFx] =
        {
            "Repeats the beat that is playing", "Repeats half a beat", "Repeats the step that is playing",
            "Plays backwards", "Half speed", "Double speed", "An octave up", "Leaves out the less important notes"
        };
        for (int i = 0; i < kNumHoldFx; ++i)
        {
            auto& b = fx[(size_t) i];
            b.setButtonText (names[i]);
            b.setTooltip (juce::String (tips[i]) + " while you hold the button. Let go and the pattern is where it would "
                          "have been. Right-click: stays on until the next click.");
            b.onStateChange = [this] { holdsChanged(); };
            b.onPopup = [this, i] { latched ^= 1u << i; holdsChanged(); };
            b.onClick = [this, i] { if ((latched & (1u << i)) != 0) { latched &= ~(1u << i); holdsChanged(); } };
            addAndMakeVisible (b);
        }

        auto bar = [this] (juce::Slider& s, double lo, double hi, double rest, const char* tip)
        {
            s.setSliderStyle (juce::Slider::LinearBar);
            s.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 0, 0);
            s.setVelocityBasedMode (false);
            s.setRange (lo, hi, 1);
            s.setDoubleClickReturnValue (true, rest);
            s.setTooltip (juce::String (tip) + " Double-click: as written.");
            s.onValueChange = [this] { pull(); };
            addAndMakeVisible (s);
        };
        bar (density, -100, 100, 0, "Left: fewer notes. Right: more.");
        bar (chance,  0, 100, 100,  "How often steps and notes with a chance play.");
        bar (level,   0, 150, 100,  "How loud.");
        bar (length,  10, 200, 100, "How long the notes are.");
        bar (swing,   0, 80, 0,     "Swing on top of the pattern's own.");
        bar (drift,   0, 100, 0,    "How far the pattern may wander.");
        bar (degrees, -7, 7, 0,     "Up or down, in scale steps.");
        bar (octave,  -2, 2, 0,     "Octaves up or down.");
        auto percent = [] (juce::Slider& s, const char* name)
        { s.textFromValueFunction = [name] (double v) { return juce::String (name) + " " + juce::String ((int) v) + "%"; }; };
        percent (chance, "Chance"); percent (level, "Velocity"); percent (length, "Length"); percent (swing, "Swing"); percent (drift, "Drift");
        auto plus = [] (juce::Slider& s, const char* name, const char* unit)
        { s.textFromValueFunction = [name, unit] (double v) { return juce::String (name) + " " + (v > 0 ? "+" : "") + juce::String ((int) v) + unit; }; };
        plus (density, "Density", "%"); plus (degrees, "Transpose", ""); plus (octave, "Octave", "");

        fader.setSliderStyle (juce::Slider::LinearBar);
        fader.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 0, 0);
        fader.setVelocityBasedMode (false);
        fader.setRange (0, 100, 1);
        fader.setTooltip ("Glides from scene A to scene B. The row below sets the nearer one. "
                          "Logic can automate it as \"Scene Fader\".");
        fader.textFromValueFunction = [] (double v)
        { return v < 0.5 ? juce::String ("Scene A") : v > 99.5 ? juce::String ("Scene B") : "Scene A to B: " + juce::String ((int) v) + "%"; };
        fader.onDragStart   = [this] { if (onFaderDrag) onFaderDrag (true); };
        fader.onDragEnd     = [this] { if (onFaderDrag) onFaderDrag (false); };
        fader.onValueChange = [this]
        {
            if (updating) return;
            data.fader = (float) fader.getValue() / 100.0f;
            refresh();
            if (onFader) onFader (data.fader);
        };
        addAndMakeVisible (fader);

        drums.setTooltip ("Drums this scene leaves out");
        drums.onClick = [this] { showDrums(); };
        launch.addItem ("Start now", 1); launch.addItem ("Next beat", 2);
        launch.addItem ("Next bar", 3);  launch.addItem ("Pattern end", 4);
        launch.setTooltip ("When an Act you pick starts, while SEQ is off and Logic plays");
        launch.onChange = [this] { if (! updating) sendLaunch(); };
        carry.setTooltip ("On: the Act you pick goes on from the same step. Off: it starts at step 1.");
        carry.onClick = [this] { data.carryOn = ! data.carryOn; refresh(); sendLaunch(); };
        record.setTooltip ("Writes the Acts you pick, the drums you mute and the scene fader into the Song, bar by bar. "
                           "It ends when Logic stops, or when you click again.");
        record.onClick = [this] { if (onRecord) onRecord(); };
        closeBtn.setTooltip ("Close");
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        for (auto* c : std::initializer_list<juce::Component*> { &drums, &launch, &carry, &record, &closeBtn }) addAndMakeVisible (*c);
        refresh();
    }

    // Never reports a change. Cheap when nothing changed.
    void setData (const Data& d)
    {
        if (d == data) return;
        data = d;
        refresh();
    }
    void lookAndFeelChanged() override { refresh(); }
    void letGo() { latched = 0; holdsChanged(); }
    juce::uint32 held() const { return sent; }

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
            g.setColour (juce::Colour (0xFFE0A050).withAlpha (0.5f));
            g.drawRoundedRectangle (r, 6.0f, 1.0f);
        }
        g.setFont (ui::font (ui::Role::Ui, 14.0f, true));
        g.setColour (T.oneBit ? T.text : juce::Colour (0xFFF0CFA0));
        g.drawText ("PERFORM", titleArea, juce::Justification::centredLeft, false);
        g.drawText (nearer() == 0 ? "Scene A" : "Scene B", sceneArea, juce::Justification::centredLeft, false);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 7);
        auto row = [&r] { auto x = r.removeFromTop (24); r.removeFromTop (6); return x; };
        auto spread = [] (juce::Rectangle<int> x, std::initializer_list<juce::Component*> cs)
        {
            int left = (int) cs.size();
            for (auto* c : cs)
            {
                c->setBounds (x.removeFromLeft ((x.getWidth() - 6 * (left - 1)) / left));
                x.removeFromLeft (6);
                --left;
            }
        };
        auto x = row();
        titleArea = x.removeFromLeft (80);
        closeBtn.setBounds (x.removeFromRight (24)); x.removeFromRight (6);
        spread (x, { &fx[0], &fx[1], &fx[2], &fx[3], &fx[4], &fx[5], &fx[6], &fx[7] });
        x = row();
        x.removeFromLeft (80);
        fader.setBounds (x);
        x = row();
        sceneArea = x.removeFromLeft (80);
        spread (x, { &density, &chance, &level, &length, &swing, &drift });
        x = row();
        x.removeFromLeft (80);
        spread (x, { &degrees, &octave, &drums, &launch, &carry, &record });
    }

    PopupButton& holdButtonForTest (int i) { return fx[(size_t) i]; }
    juce::Slider& densityForTest() { return density; }
    juce::Slider& faderForTest()   { return fader; }

private:
    int nearer() const { return data.fader < 0.5f ? 0 : 1; }

    void holdsChanged()
    {
        juce::uint32 m = latched;
        for (int i = 0; i < kNumHoldFx; ++i)
        {
            if (fx[(size_t) i].isDown()) m |= 1u << i;
            fx[(size_t) i].setToggleState ((latched & (1u << i)) != 0, juce::dontSendNotification);
        }
        if (m == sent) return;
        sent = m;
        if (onHold) onHold (m);
    }

    void refresh()
    {
        const juce::ScopedValueSetter<bool> svs (updating, true);
        const auto& s = data.scenes[(size_t) nearer()];
        auto put = [] (juce::Slider& sl, double v) { sl.setValue (v, juce::dontSendNotification); sl.updateText(); };
        put (density, std::round (s.density * 100.0f)); put (chance, std::round (s.chance * 100.0f));
        put (level, std::round (s.velocity * 100.0f));  put (length, std::round (s.length * 100.0f));
        put (swing, std::round (s.swing * 100.0f));     put (drift, std::round (s.drift * 100.0f));
        put (degrees, s.degrees);                       put (octave, s.octave);
        put (fader, std::round (data.fader * 100.0f));
        int off = 0;
        for (int i = 0; i < 16; ++i) off += (s.lanesOff >> i) & 1;
        drums.setButtonText (off == 0 ? juce::String ("Drums: all") : "Drums: " + juce::String (off) + " off");
        drums.setEnabled (data.drums);
        launch.setSelectedId ((int) data.launch + 1, juce::dontSendNotification);
        carry.setButtonText (data.carryOn ? "Carries on" : "From step 1");
        carry.setEnabled (data.launch != Project::Launch::Now);
        record.setButtonText (data.recordedBars < 0 ? juce::String ("To Song") : "Bar " + juce::String (data.recordedBars + 1));
        record.setToggleState (data.recordedBars >= 0, juce::dontSendNotification);
        repaint();
    }

    void pull()
    {
        if (updating) return;
        auto& s = data.scenes[(size_t) nearer()];
        s.density = (float) density.getValue() / 100.0f; s.chance = (float) chance.getValue() / 100.0f;
        s.velocity = (float) level.getValue() / 100.0f;  s.length = (float) length.getValue() / 100.0f;
        s.swing = (float) swing.getValue() / 100.0f;     s.drift = (float) drift.getValue() / 100.0f;
        s.degrees = (int) degrees.getValue();            s.octave = (int) octave.getValue();
        if (onScene) onScene (nearer(), s);
    }

    void sendLaunch() { if (onLaunch) onLaunch ((Project::Launch) (launch.getSelectedId() - 1), data.carryOn); }

    void showDrums()
    {
        const int which = nearer();
        const auto names = laneNames ? laneNames() : juce::StringArray();
        juce::PopupMenu m;
        m.addSectionHeader (which == 0 ? "Scene A leaves out" : "Scene B leaves out");
        juce::Component::SafePointer<PerformPanel> safe (this);
        for (int i = 0; i < juce::jmin (16, names.size()); ++i)
            m.addItem (names[i], true, ((data.scenes[(size_t) which].lanesOff >> i) & 1) != 0, [safe, which, i]
            {
                if (safe == nullptr) return;
                auto& s = safe->data.scenes[(size_t) which];
                s.lanesOff ^= 1 << i;
                safe->refresh();
                if (safe->onScene) safe->onScene (which, s);
            });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&drums));
    }

    Data data;
    bool updating = false;
    juce::uint32 latched = 0, sent = 0;
    std::array<PopupButton, kNumHoldFx> fx;
    juce::Slider density, chance, level, length, swing, drift, degrees, octave, fader;
    juce::TextButton drums, carry, record, closeBtn { "x" };
    juce::ComboBox launch;
    juce::Rectangle<int> titleArea, sceneArea;
};

} // namespace gridtheory
