// GeneratorPanel.h
//
// The GEN panel: a strip docked under the Act grid with the generator's
// knobs. In Mono / Poly it drives the Turing melody generator (MELODY or
// BASS), the ACID 303 line (Mono) and CHORDS (Poly), in Drum the beat generator: BEAT, or BREAKERY (The Breakery's
// break generator, picked from the same style menu, with a DRUMS menu that
// chooses which drums it writes so it never takes over the whole kit). Every knob re-renders the pattern live
// from the same seed (the editor decides how that lands in undo). KEEP locks
// what a re-roll must leave alone: the rhythm, the pitches, or single drum
// lanes; with steps selected in the grid only those change. DICE rolls a new seed, NEXT turns the Turing loop
// one more pass, THIN / THICKEN are DOWNBEAT's density moves on the current
// beat, TOOLS opens the older transform menu. This component is only the
// view: it holds a copy of the Act's GenSettings and reports changes.

#pragma once

#include "Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include "../GridTheoryTypes.h"
#include "../Generators.h"
#include "../Breakery.h"

namespace gridtheory
{

class GeneratorPanel : public juce::Component
{
public:
    enum class Kind { Melody, Beat, Unavailable };

    std::function<void (const GenSettings&)> onChange;
    std::function<void (const GenSettings&)> onLocksChanged;    // stored, nothing re-rendered
    std::function<void (int lane, bool locked)> onLaneLock;
    std::function<void()> onDice, onNext, onThin, onFill, onMore, onClose;

    GeneratorPanel()
    {
        for (auto* b : { &diceBtn, &nextBtn, &thinBtn, &fillBtn, &layersBtn, &keepBtn, &moreBtn, &closeBtn })
            addAndMakeVisible (b);
        layersBtn.setVisible (false);   // BREAKERY only
        addAndMakeVisible (roleBox);
        addAndMakeVisible (followBox);
        addChildComponent (styleBox);
        addChildComponent (colourBox);
        for (int i = 0; i < numChordStyles(); ++i) styleBox.addItem (chordStyleName (i), i + 1);
        colourBox.addItem ("Triads", 1);
        colourBox.addItem ("7ths", 2);
        colourBox.addItem ("9ths", 3);
        colourBox.addItem ("Sus4", 4);
        styleBox.setTooltip ("Classic: well-worn progressions. Wander: chords in the key, each leading to the "
                             "next. Borrowed: with chords from the parallel major or minor. Jazz: ii-V-I and "
                             "friends, with substitutions. Tonnetz: moves one note at a time, anywhere.");
        colourBox.setTooltip ("What is stacked on each chord");
        styleBox .onChange = [this] { if (updating) return; current.chordStyle  = styleBox.getSelectedId() - 1;  changed(); };
        colourBox.onChange = [this] { if (updating) return; current.chordColour = colourBox.getSelectedId() - 1; changed(); };

        diceBtn .setTooltip ("Roll a new seed: a new pattern with the same knobs. "
                             "Undo brings the last one back. With steps selected in the grid "
                             "(Cmd-drag), only those change.");
        keepBtn .setTooltip ("What Dice, Next and the knobs leave alone: the rhythm, the pitches, "
                             "or single drums.");
        nextBtn .setTooltip ("Turn the Turing loop one more pass: with CHANGE above 0 the "
                             "phrase drifts a little each time, at 0 it stays locked. "
                             "For CHORDS, another progression; "
                             "for ACID, a couple of steps of the line change.");
        thinBtn .setTooltip ("Thin out the beat: removes the weakest hits first (ghosts, "
                             "off-beats), never the downbeat.");
        fillBtn .setTooltip ("Thicken the beat: adds hits where each drum suggests "
                             "(hats on the grid, kick pickups, snare ghosts).");
        moreBtn .setTooltip ("Euclidean, presets, mutate, humanize, reverse, transpose, rotate");
        closeBtn.setTooltip ("Close the generator");
        layersBtn.setTooltip ("Which drums BREAKERY writes. A drum switched off is left exactly "
                              "as it is, so you can keep a hand-written kick or hat part and "
                              "let BREAKERY play round it.");
        roleBox .setTooltip ("MELODY writes a lead line; BASS writes roots, fifths and "
                             "octaves low down; ACID (Mono) writes a 303 line with slides and "
                             "accents; CHORDS (Poly) writes a progression.");
        followBox.setTooltip ("Follow the chords in another Poly Act: chord tones land on "
                              "the beats, the bass follows the roots.");

        diceBtn .onClick = [this] { if (onDice)  onDice();  };
        nextBtn .onClick = [this] { if (onNext)  onNext();  };
        thinBtn .onClick = [this] { if (onThin)  onThin();  };
        fillBtn .onClick = [this] { if (onFill)  onFill();  };
        moreBtn .onClick = [this] { if (onMore)  onMore();  };
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        layersBtn.onClick = [this] { showLayersMenu(); };
        keepBtn  .onClick = [this] { showKeepMenu(); };

        roleBox.onChange = [this]
        {
            if (updating) return;
            if (kind == Kind::Melody)
            {
                const int role = roleBox.getSelectedId() - 1;
                if (role < 0) return;
                // First visit to Acid: a line starts dense and 16 steps long.
                if (role == kRoleAcid && current.melRole != kRoleAcid) applyAcidDefaults (current);
                current.melRole = role;
                {
                    const juce::ScopedValueSetter<bool> svs (updating, true);
                    configureSliders();
                }
                refreshPitchedChrome();
                resized();
            }
            else
            {
                const int id = roleBox.getSelectedId();
                if (id > kBreakeryIdBase)
                {
                    const int recipe = id - kBreakeryIdBase - 1;
                    // Picking a recipe sets its controls (as in The Breakery);
                    // coming back to the same recipe keeps the knobs you set.
                    if (current.drumEngine != 1 || recipe != current.brkRecipe)
                        applyBreakeryRecipeDefaults (current, recipe);
                    current.drumEngine = 1;
                }
                else if (id > 0)
                {
                    current.drumEngine = 0;
                    current.drumStyle  = id - 1;
                }
                {
                    const juce::ScopedValueSetter<bool> svs (updating, true);
                    configureSliders();
                }
                refreshDrumChrome();
            }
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
                    bool allowChords, const std::vector<std::pair<juce::String, bool>>& drumLanes)
    {
        const juce::ScopedValueSetter<bool> svs (updating, true);
        const bool kindChanged = (k != kind) || (allowChords != chordsAllowed);
        kind = k;
        chordsAllowed = allowChords;
        current = g;
        lanes = drumLanes;
        if (current.melRole == (chordsAllowed ? kRoleAcid : kRoleChords)) current.melRole = kRoleMelody;
        followActs = followActIdx;

        roleBox.clear (juce::dontSendNotification);
        if (kind == Kind::Melody)
        {
            roleBox.addItem ("Melody", 1);
            roleBox.addItem ("Bass", 2);
            if (chordsAllowed) roleBox.addItem ("Chords", kRoleChords + 1);
            else               roleBox.addItem ("Acid", kRoleAcid + 1);
            roleBox.setSelectedId (juce::jlimit (0, 3, current.melRole) + 1,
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
            roleBox.addSectionHeading ("Beat");
            for (int i = 0; i < numDrumStyles(); ++i)
                roleBox.addItem (drumStyleName (i), i + 1);
            roleBox.addSeparator();
            roleBox.addSectionHeading ("Breakery");
            for (int i = 0; i < numBreakeryRecipes(); ++i)
                roleBox.addItem (breakeryRecipeName (i), kBreakeryIdBase + i + 1);
            roleBox.setSelectedId (current.drumEngine == 1
                                       ? kBreakeryIdBase + juce::jlimit (0, numBreakeryRecipes() - 1, current.brkRecipe) + 1
                                       : juce::jlimit (0, numDrumStyles() - 1, current.drumStyle) + 1,
                                   juce::dontSendNotification);
        }

        configureSliders();
        const bool active = (kind != Kind::Unavailable);
        for (auto* c : std::initializer_list<juce::Component*> { &roleBox, &diceBtn })
            c->setVisible (active);
        refreshPitchedChrome();
        keepBtn  .setVisible (active);
        refreshKeepText();
        nextBtn  .setVisible (kind == Kind::Melody);
        thinBtn  .setVisible (kind == Kind::Beat);
        fillBtn  .setVisible (kind == Kind::Beat);
        refreshDrumChrome (kindChanged);
        repaint();
    }

    const GenSettings& settings() const { return current; }

    // Steps Dice is limited to ("5-8"), empty = the whole Act.
    void setStepRange (const juce::String& range)
    {
        const auto t = range.isEmpty() ? juce::String ("Dice") : "Dice " + range;
        if (diceBtn.getButtonText() == t) return;
        diceBtn.setButtonText (t);
        resized();
    }

    void paint (juce::Graphics& g) override
    {
        const auto& T = gridtheory::ui::theme();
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
            g.setColour (juce::Colour (0xFFFF8A3C).withAlpha (0.55f));
            g.drawRoundedRectangle (r, 6.0f, 1.0f);
        }

        static const auto& titleFont = *new juce::Font (juce::FontOptions (12.0f, juce::Font::bold));
        static const auto& noteFont = *new juce::Font (juce::FontOptions (11.0f));
        g.setFont (oneBit ? gridtheory::ui::font (gridtheory::ui::Role::Ui, 12.0f, true) : titleFont);
        g.setColour (oneBit ? T.text : juce::Colour (0xFFFFB27A));
        const char* title = kind == Kind::Beat ? (current.drumEngine == 1 ? "BREAKERY" : "BEAT")
                          : kind == Kind::Melody ? (current.melRole == 1 ? "BASS"
                                                  : current.melRole == 2 ? "CHORDS"
                                                  : current.melRole == 3 ? "ACID" : "MELODY")
                          : "GEN";
        g.drawText (title, titleArea, juce::Justification::centredLeft, false);

        if (kind == Kind::Unavailable)
        {
            g.setFont (oneBit ? gridtheory::ui::font (gridtheory::ui::Role::Ui, 11.0f) : noteFont);
            g.setColour (oneBit ? T.textMuted : juce::Colour (0xFFAAAAAA));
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
        titleArea = top.removeFromLeft (kind == Kind::Beat ? 72 : 58);
        roleBox.setBounds (top.removeFromLeft (104));
        top.removeFromLeft (6);
        const int diceW = diceBtn.getButtonText().length() > 4 ? 84 : 52;
        if (kind == Kind::Melody)
        {
            if (followBox.isVisible())
            {
                followBox.setBounds (top.removeFromLeft (120));
                top.removeFromLeft (8);
            }
            if (styleBox.isVisible())
            {
                styleBox.setBounds (top.removeFromLeft (92));
                top.removeFromLeft (4);
                colourBox.setBounds (top.removeFromLeft (76));
                top.removeFromLeft (8);
            }
            diceBtn.setBounds (top.removeFromLeft (diceW));
            top.removeFromLeft (4);
            nextBtn.setBounds (top.removeFromLeft (52));
        }
        else
        {
            diceBtn.setBounds (top.removeFromLeft (diceW));
            top.removeFromLeft (10);
            thinBtn.setBounds (top.removeFromLeft (48));
            top.removeFromLeft (4);
            fillBtn.setBounds (top.removeFromLeft (64));
            if (layersBtn.isVisible())
            {
                top.removeFromLeft (10);
                layersBtn.setBounds (top.removeFromLeft (64));
            }
        }
        top.removeFromLeft (8);
        keepBtn.setBounds (top.removeFromLeft (juce::jmin (98, top.getWidth())));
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
    static constexpr int kNumSliders = 7;
    static constexpr int kBreakeryIdBase = 100;   // roleBox ids above this are Breakery recipes

    bool breakery() const { return kind == Kind::Beat && current.drumEngine == 1; }

    // The Breakery-only chrome: the DRUMS menu and the style box's tooltip.
    void refreshDrumChrome (bool forceLayout = true)
    {
        const bool brk = breakery();
        const bool was = layersBtn.isVisible();
        layersBtn.setVisible (brk);
        if (kind == Kind::Beat)
            roleBox.setTooltip (brk ? juce::String ("BREAKERY: ") + breakeryRecipeBlurb (current.brkRecipe)
                                      + " Picking a recipe sets its controls."
                                    : juce::String ("BEAT styles, or a BREAKERY recipe (The Breakery's break "
                                                    "generator: phrases with an answer bar, chops, fills and toms)."));
        if (forceLayout || was != brk) resized();
        repaint();
    }

    void showLayersMenu()
    {
        struct L { int bit; const char* name; };
        static const L layers[] = { { kBrkKick, "Kick" }, { kBrkSnare, "Snare and ghosts" },
                                    { kBrkCymbals, "Hats, ride and crash" }, { kBrkToms, "Toms" },
                                    { kBrkPerc, "Percussion" } };
        juce::PopupMenu m;
        m.addSectionHeader ("BREAKERY writes");
        for (const auto& l : layers)
            m.addItem (l.bit, l.name, true, (current.brkLayers & l.bit) != 0);
        m.addSeparator();
        m.addItem (1000, "All drums");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&layersBtn),
                         [safe = juce::Component::SafePointer<GeneratorPanel> (this)] (int r)
        {
            if (safe == nullptr || r <= 0 || safe->kind != Kind::Beat) return;
            auto& g = safe->current;
            if (r == 1000) g.brkLayers = kBrkAll;
            else
            {
                const int next = g.brkLayers ^ r;
                if ((next & kBrkAll) == 0) return;   // at least one drum stays on
                g.brkLayers = next;
            }
            safe->changed();
        });
    }

    // One knob: either a 0..1 amount or a whole number in the settings.
    struct Spec
    {
        const char* label = nullptr;
        float GenSettings::* amount = nullptr;
        int   GenSettings::* count  = nullptr;
        int lo = 0, hi = 1;
        const char* suffix = "";
        const char* tip = "";
    };

    const std::vector<Spec>& specs() const
    {
        using G = GenSettings;
        static const Spec length  { "Length",  nullptr, &G::melLength, 2, 16, "", "Steps before the line repeats itself" };
        static const Spec change  { "Change",  &G::melChange, nullptr, 0, 1, "", "How much the loop drifts each time round" };
        static const Spec density { "Density", &G::melDensity };
        static const Spec range   { "Range",   nullptr, &G::melRange, 1, 3, " oct" };
        static const Spec octave  { "Octave",  nullptr, &G::melOctave, 2, 7 };
        static const Spec smooth  { "Smooth",  &G::melSmooth, nullptr, 0, 1, "", "Small steps instead of leaps; for chords, voice leading" };
        static const Spec phrase  { "Phrase",  &G::melPhrase, nullptr, 0, 1, "",
                                    "0: the machine runs free. Up: a motif, an answer, the motif again, and an ending that comes home" };
        static const std::vector<Spec> melody { length, change, density, range, octave, smooth, phrase };
        // BASS is pinned to one octave (root / fifth / octave): no Range.
        static const std::vector<Spec> bass   { length, change, density, octave, smooth, phrase };
        static const std::vector<Spec> chords { { "Changes", nullptr, &G::chordCount, 1, 8, "", "Chords in the Act" },
                                                density, octave, smooth };
        static const std::vector<Spec> acid {
            length, density,
            { "Slides",  &G::acidSlide,  nullptr, 0, 1, "", "Notes that glide into the next one (they overlap it, as a 303 expects)" },
            { "Accents", &G::acidAccent, nullptr, 0, 1, "", "Accented notes play at velocity 121, the rest at 57" },
            { "Jumps",   &G::acidJump,   nullptr, 0, 1, "", "Octave jumps" },
            { "Notes",   &G::acidColour, nullptr, 0, 1, "", "From root and fifth only to the whole scale" },
            octave };
        static const std::vector<Spec> beat {
            { "Density", &G::drumDensity }, { "Syncopation", &G::drumSync }, { "Ghosts", &G::drumGhosts },
            { "Hats", &G::drumHats }, { "Fills", &G::drumFills } };
        static const std::vector<Spec> brk {
            { "Density", &G::brkDensity }, { "Complexity", &G::brkComplexity }, { "Syncopation", &G::brkSync },
            { "Ghosts", &G::brkGhosts }, { "Variation", &G::brkVariation }, { "Fills", &G::brkFills },
            { "Toms", &G::brkToms } };
        static const std::vector<Spec> none;
        if (kind == Kind::Unavailable) return none;
        if (kind == Kind::Beat) return breakery() ? brk : beat;
        switch (current.melRole)
        {
            case kRoleBass:   return bass;
            case kRoleChords: return chords;
            case kRoleAcid:   return acid;
            default:          return melody;
        }
    }

    void configureSliders()
    {
        const auto& sp = specs();
        for (int i = 0; i < kNumSliders; ++i)
        {
            auto& s = sliders[(size_t) i];
            const bool show = i < (int) sp.size();
            s.setVisible (show);
            if (! show) continue;
            const Spec k = sp[(size_t) i];
            s.setTooltip (k.tip);
            if (k.amount != nullptr) s.setRange (0.0, 1.0, 0.01);
            else                     s.setRange (k.lo, k.hi, 1.0);
            s.textFromValueFunction = [k] (double v)
            {
                return juce::String (k.label) + " "
                     + (k.amount != nullptr ? juce::String ((int) std::lround (v * 100.0)) + "%"
                                            : juce::String ((int) v) + k.suffix);
            };
            s.setValue (k.amount != nullptr ? (double) (current.*k.amount) : (double) (current.*k.count),
                        juce::dontSendNotification);
            s.updateText();
        }
        resized();   // the visible set changed with the role: repack the row
    }

    void sliderMoved (int i)
    {
        const auto& sp = specs();
        if (updating || i >= (int) sp.size()) return;
        const double v = sliders[(size_t) i].getValue();
        const auto& k = sp[(size_t) i];
        if (k.amount != nullptr) current.*k.amount = (float) v;
        else                     current.*k.count  = (int) v;
        changed();
    }

    void refreshPitchedChrome()
    {
        const bool chordsRole = kind == Kind::Melody && current.melRole == kRoleChords;
        followBox.setVisible (kind == Kind::Melody && ! chordsRole);
        styleBox .setVisible (chordsRole);
        colourBox.setVisible (chordsRole);
        styleBox .setSelectedId (juce::jlimit (0, numChordStyles() - 1, current.chordStyle) + 1, juce::dontSendNotification);
        colourBox.setSelectedId (juce::jlimit (0, 3, current.chordColour) + 1, juce::dontSendNotification);
    }

    void refreshKeepText()
    {
        juce::String t = "Keep...";
        if (kind == Kind::Beat)
        {
            int n = 0;
            for (const auto& l : lanes) if (l.second) ++n;
            if (n > 0) t = "Keep: " + juce::String (n) + (n == 1 ? " drum" : " drums");
        }
        else if (current.lockRhythm) t = "Keep: rhythm";
        else if (current.lockPitch)  t = "Keep: pitch";
        keepBtn.setButtonText (t);
        keepBtn.setToggleState (t != "Keep...", juce::dontSendNotification);
    }

    void showKeepMenu()
    {
        juce::PopupMenu m;
        if (kind == Kind::Beat)
        {
            m.addSectionHeader ("Leave these drums alone");
            for (int i = 0; i < (int) lanes.size(); ++i)
                m.addItem (i + 1, lanes[(size_t) i].first, true, lanes[(size_t) i].second);
        }
        else
        {
            m.addSectionHeader ("When re-rolling, keep");
            m.addItem (1, "Nothing", true, ! current.lockRhythm && ! current.lockPitch);
            m.addItem (2, "The rhythm (new pitches)", true, current.lockRhythm);
            m.addItem (3, "The pitches (new rhythm)", true, current.lockPitch);
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&keepBtn),
                         [safe = juce::Component::SafePointer<GeneratorPanel> (this), k = kind] (int r)
        {
            if (safe == nullptr || r <= 0 || safe->kind != k) return;
            if (k == Kind::Beat)
            {
                if (r > (int) safe->lanes.size()) return;
                auto& l = safe->lanes[(size_t) (r - 1)];
                l.second = ! l.second;
                safe->refreshKeepText();
                if (safe->onLaneLock) safe->onLaneLock (r - 1, l.second);
                return;
            }
            safe->current.lockRhythm = r == 2;
            safe->current.lockPitch  = r == 3;
            safe->refreshKeepText();
            if (safe->onLocksChanged) safe->onLocksChanged (safe->current);
        });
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
    std::vector<std::pair<juce::String, bool>> lanes;    // drum lanes: name, kept
    bool updating = false;

    juce::TextButton diceBtn { "Dice" }, nextBtn { "Next" }, thinBtn { "Thin" },
                     fillBtn { "Thicken" }, layersBtn { "Drums" }, keepBtn { "Keep..." }, moreBtn { "Tools" }, closeBtn { "x" };
    juce::ComboBox roleBox, followBox, styleBox, colourBox;
    std::array<juce::Slider, kNumSliders> sliders;
    juce::Rectangle<int> titleArea, noteArea;
};

} // namespace gridtheory
