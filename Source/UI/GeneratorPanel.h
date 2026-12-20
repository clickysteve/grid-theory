// GeneratorPanel.h
//
// The GEN panel: a strip docked under the Act grid with the generator's
// knobs. In Mono / Poly it drives the Turing melody generator (MELODY or
// BASS), in Drum the beat generator. Every knob re-renders the pattern live
// from the same seed (the editor decides how that lands in undo and in the
// keep / revert history); DICE rolls a new seed, NEXT turns the Turing loop
// one more pass, THIN / THICKEN are DOWNBEAT's density moves on the current
// beat, TOOLS opens the older transform menu. This component is only the
// view: it holds a copy of the Act's GenSettings and reports changes.

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../GridTheoryTypes.h"
#include "../Generators.h"

namespace gridtheory
{

class GeneratorPanel : public juce::Component
{
public:
    enum class Kind { Melody, Beat, Unavailable };

    std::function<void (const GenSettings&)> onChange;
    std::function<void()> onDice, onNext, onThin, onFill, onMore, onClose;

    GeneratorPanel()
    {
        for (auto* b : { &diceBtn, &nextBtn, &thinBtn, &fillBtn, &moreBtn, &closeBtn })
            addAndMakeVisible (b);
        addAndMakeVisible (roleBox);
        addAndMakeVisible (followBox);

        diceBtn .setTooltip ("Roll a new seed: a new pattern with the same knobs. "
                             "Use the bar over the grid to step back, keep or revert.");
        nextBtn .setTooltip ("Turn the Turing loop one more pass: with CHANGE above 0 the "
                             "phrase drifts a little each time, at 0 it stays locked. "
                             "For CHORDS, the next progression.");
        thinBtn .setTooltip ("Thin out the beat: removes the weakest hits first (ghosts, "
                             "off-beats), never the downbeat.");
        fillBtn .setTooltip ("Thicken the beat: adds hits where each drum suggests "
                             "(hats on the grid, kick pickups, snare ghosts).");
        moreBtn .setTooltip ("Euclidean, presets, mutate, humanize, reverse, transpose, rotate");
        closeBtn.setTooltip ("Close the generator");
        roleBox .setTooltip ("MELODY writes a lead line; BASS writes roots, fifths and "
                             "octaves low down; CHORDS (Poly) writes a progression.");
        followBox.setTooltip ("Follow the chords in another Poly Act: chord tones land on "
                              "the beats, the bass follows the roots.");

        diceBtn .onClick = [this] { if (onDice)  onDice();  };
        nextBtn .onClick = [this] { if (onNext)  onNext();  };
        thinBtn .onClick = [this] { if (onThin)  onThin();  };
        fillBtn .onClick = [this] { if (onFill)  onFill();  };
        moreBtn .onClick = [this] { if (onMore)  onMore();  };
        closeBtn.onClick = [this] { if (onClose) onClose(); };

        roleBox.onChange = [this]
        {
            if (updating) return;
            if (kind == Kind::Melody)
            {
                current.melRole = roleBox.getSelectedId() - 1;
                {
                    const juce::ScopedValueSetter<bool> svs (updating, true);
                    configureSliders();
                }
                followBox.setVisible (current.melRole != 2);
                resized();
            }
            else current.drumStyle = roleBox.getSelectedId() - 1;
            changed();
        };
        followBox.onChange = [this]
        {
            if (updating) return;
            const int i = followBox.getSelectedId() - 2;   // id 1 = none
            current.melFollowAct = (i >= 0 && i < (int) followActs.size()) ? followActs[(size_t) i] : -1;
            changed();
        };

        for (int i = 0; i < kNumSliders; ++i)
        {
            auto& s = sliders[(size_t) i];
            s.setSliderStyle (juce::Slider::LinearBar);
            s.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 0, 0);
            s.setVelocityBasedMode (false);
            s.onValueChange = [this, i] { sliderMoved (i); };
            addChildComponent (s);
        }
    }

    // Point the panel at an Act. Never fires onChange.
    // allowChords: the CHORDS role needs a Poly Act (Mono plays one note).
    void setTarget (Kind k, const GenSettings& g,
                    const juce::StringArray& followNames, const std::vector<int>& followActIdx,
                    bool allowChords = false)
    {
        const juce::ScopedValueSetter<bool> svs (updating, true);
        const bool kindChanged = (k != kind) || (allowChords != chordsAllowed);
        kind = k;
        chordsAllowed = allowChords;
        current = g;
        if (! chordsAllowed && current.melRole == 2) current.melRole = 0;
        followActs = followActIdx;

        roleBox.clear (juce::dontSendNotification);
        if (kind == Kind::Melody)
        {
            roleBox.addItem ("Melody", 1);
            roleBox.addItem ("Bass", 2);
            if (chordsAllowed) roleBox.addItem ("Chords", 3);
            roleBox.setSelectedId (juce::jlimit (0, chordsAllowed ? 2 : 1, current.melRole) + 1,
                                   juce::dontSendNotification);

            followBox.clear (juce::dontSendNotification);
            followBox.addItem ("No chords", 1);
            for (int i = 0; i < followNames.size(); ++i)
                followBox.addItem ("Chords: " + followNames[i], i + 2);
            int sel = 1;
            for (size_t i = 0; i < followActs.size(); ++i)
                if (followActs[i] == g.melFollowAct) sel = (int) i + 2;
            followBox.setSelectedId (sel, juce::dontSendNotification);
            followBox.setEnabled (! followActs.empty());
        }
        else if (kind == Kind::Beat)
        {
            for (int i = 0; i < numDrumStyles(); ++i)
                roleBox.addItem (drumStyleName (i), i + 1);
            roleBox.setSelectedId (juce::jlimit (0, numDrumStyles() - 1, g.drumStyle) + 1,
                                   juce::dontSendNotification);
        }

        configureSliders();
        const bool active = (kind != Kind::Unavailable);
        for (auto* c : std::initializer_list<juce::Component*> { &roleBox, &diceBtn })
            c->setVisible (active);
        followBox.setVisible (kind == Kind::Melody && current.melRole != 2);
        nextBtn  .setVisible (kind == Kind::Melody);
        thinBtn  .setVisible (kind == Kind::Beat);
        fillBtn  .setVisible (kind == Kind::Beat);
        if (kindChanged) resized();
        repaint();
    }

    const GenSettings& settings() const { return current; }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (juce::Colour (0xFF161616));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (juce::Colour (0xFFFF8A3C).withAlpha (0.55f));
        g.drawRoundedRectangle (r, 6.0f, 1.0f);

        static const juce::Font titleFont (juce::FontOptions (12.0f, juce::Font::bold));
        static const juce::Font noteFont  (juce::FontOptions (11.0f));
        g.setFont (titleFont);
        g.setColour (juce::Colour (0xFFFFB27A));
        const char* title = kind == Kind::Beat ? "BEAT"
                          : kind == Kind::Melody ? (current.melRole == 1 ? "BASS"
                                                  : current.melRole == 2 ? "CHORDS" : "MELODY")
                          : "GEN";
        g.drawText (title, titleArea, juce::Justification::centredLeft, false);

        if (kind == Kind::Unavailable)
        {
            g.setFont (noteFont);
            g.setColour (juce::Colour (0xFFAAAAAA));
            g.drawText ("The generator writes Mono, Poly and Drum Acts. Switch mode, "
                        "or use TOOLS for the transforms.",
                        noteArea, juce::Justification::centredLeft, true);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        auto top = r.removeFromTop (24);
        r.removeFromTop (6);

        closeBtn.setBounds (top.removeFromRight (24));
        top.removeFromRight (6);
        moreBtn.setBounds (top.removeFromRight (56));
        top.removeFromRight (10);
        titleArea = top.removeFromLeft (58);
        roleBox.setBounds (top.removeFromLeft (104));
        top.removeFromLeft (6);
        if (kind == Kind::Melody)
        {
            if (followBox.isVisible())
            {
                followBox.setBounds (top.removeFromLeft (132));
                top.removeFromLeft (10);
            }
            diceBtn.setBounds (top.removeFromLeft (52));
            top.removeFromLeft (4);
            nextBtn.setBounds (top.removeFromLeft (52));
        }
        else
        {
            diceBtn.setBounds (top.removeFromLeft (52));
            top.removeFromLeft (10);
            thinBtn.setBounds (top.removeFromLeft (48));
            top.removeFromLeft (4);
            fillBtn.setBounds (top.removeFromLeft (64));
        }
        noteArea = r;

        int shown = 0;
        for (auto& s : sliders) if (s.isVisible()) ++shown;
        if (shown == 0) return;
        const int gap = 6;
        const int w = (r.getWidth() - gap * (shown - 1)) / shown;
        for (auto& s : sliders)
        {
            if (! s.isVisible()) continue;
            s.setBounds (r.removeFromLeft (w).withHeight (juce::jmin (26, r.getHeight())));
            r.removeFromLeft (gap);
        }
    }

private:
    static constexpr int kNumSliders = 6;

    struct Spec { const char* label; double lo, hi, step; bool percent; };

    void configureSliders()
    {
        static const Spec mel[kNumSliders] = {
            { "Length",  2, 16, 1, false }, { "Change",  0, 1, 0.01, true },
            { "Density", 0, 1, 0.01, true }, { "Range",  1, 3, 1, false },
            { "Octave",  2, 7, 1, false },  { "Smooth",  0, 1, 0.01, true },
        };
        static const Spec beat[kNumSliders] = {
            { "Density", 0, 1, 0.01, true }, { "Syncopation", 0, 1, 0.01, true },
            { "Ghosts",  0, 1, 0.01, true }, { "Hats", 0, 1, 0.01, true },
            { "Fills",   0, 1, 0.01, true }, { nullptr, 0, 1, 1, false },
        };
        const Spec* specs = kind == Kind::Melody ? mel : beat;

        // CHORDS uses only Density (rhythm), Octave and Smooth (voice leading).
        const bool chordsRole = (kind == Kind::Melody && current.melRole == 2);
        for (int i = 0; i < kNumSliders; ++i)
        {
            auto& s = sliders[(size_t) i];
            const Spec& sp = specs[i];
            const bool show = kind != Kind::Unavailable && sp.label != nullptr
                           && ! (chordsRole && (i == 0 || i == 1 || i == 3));
            s.setVisible (show);
            if (! show) continue;
            s.setRange (sp.lo, sp.hi, sp.step);
            const juce::String label (sp.label);
            const bool pct = sp.percent;
            const bool oct = (kind == Kind::Melody && i == 3);
            s.textFromValueFunction = [label, pct, oct] (double v)
            {
                if (pct) return label + " " + juce::String ((int) std::lround (v * 100.0)) + "%";
                if (oct) return label + " " + juce::String ((int) v) + " oct";
                return label + " " + juce::String ((int) v);
            };
            s.setValue (valueFor (i), juce::dontSendNotification);
            s.updateText();
        }
        resized();   // the visible set changed with the role: repack the row
    }

    double valueFor (int i) const
    {
        if (kind == Kind::Melody)
        {
            switch (i)
            {
                case 0: return current.melLength;
                case 1: return current.melChange;
                case 2: return current.melDensity;
                case 3: return current.melRange;
                case 4: return current.melOctave;
                case 5: return current.melSmooth;
                default: return 0;
            }
        }
        switch (i)
        {
            case 0: return current.drumDensity;
            case 1: return current.drumSync;
            case 2: return current.drumGhosts;
            case 3: return current.drumHats;
            case 4: return current.drumFills;
            default: return 0;
        }
    }

    void sliderMoved (int i)
    {
        if (updating) return;
        const double v = sliders[(size_t) i].getValue();
        if (kind == Kind::Melody)
        {
            switch (i)
            {
                case 0: current.melLength  = (int) v;   break;
                case 1: current.melChange  = (float) v; break;
                case 2: current.melDensity = (float) v; break;
                case 3: current.melRange   = (int) v;   break;
                case 4: current.melOctave  = (int) v;   break;
                case 5: current.melSmooth  = (float) v; break;
                default: break;
            }
        }
        else if (kind == Kind::Beat)
        {
            switch (i)
            {
                case 0: current.drumDensity = (float) v; break;
                case 1: current.drumSync    = (float) v; break;
                case 2: current.drumGhosts  = (float) v; break;
                case 3: current.drumHats    = (float) v; break;
                case 4: current.drumFills   = (float) v; break;
                default: break;
            }
        }
        changed();
    }

    void changed()
    {
        repaint (titleArea);
        if (onChange) onChange (current);
    }

    Kind kind = Kind::Unavailable;
    bool chordsAllowed = false;
    GenSettings current;
    std::vector<int> followActs;
    bool updating = false;

    juce::TextButton diceBtn { "Dice" }, nextBtn { "Next" }, thinBtn { "Thin" },
                     fillBtn { "Thicken" }, moreBtn { "Tools" }, closeBtn { "x" };
    juce::ComboBox roleBox, followBox;
    std::array<juce::Slider, kNumSliders> sliders;
    juce::Rectangle<int> titleArea, noteArea;
};

} // namespace gridtheory
