// GeneratorPanel.h
//
// The GEN panel: a strip docked under the Act grid with the generator's
// knobs. In Mono / Poly it drives the Turing melody generator (MELODY or
// BASS), the ACID 303 line (Mono) and CHORDS (Poly), in Drum the beat generator: BEAT, or BREAKERY (The Breakery's
// break generator, picked from the same style menu, with a DRUMS menu that
// chooses which drums it writes so it never takes over the whole kit). Every knob re-renders the pattern live
// from the same seed (the editor decides how that lands in undo). KEEP locks
// what a re-roll must leave alone: the rhythm, the pitches, or single drum
// lanes; with steps selected in the grid only those change. GENERATE rolls a new seed (GenAction::Dice), VARY turns
// the Turing loop one more pass (GenAction::Next), THIN / THICKEN are DOWNBEAT's
// density moves on the current beat, PATTERN opens the pattern tools menu. This component is only the
// view: it holds a copy of the Act's GenSettings and reports changes.

#pragma once

#include "Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include "../ActSpeed.h"
#include "../GridTheoryTypes.h"
#include "../Generators.h"
#include "../Breakery.h"
#include "GenEditors.h"

namespace gridtheory
{

class GeneratorPanel : public juce::Component
{
public:
    enum class Kind { Melody, Beat, Unavailable };

    std::function<void (const GenSettings&)> onChange;
    std::function<void (const GenSettings&)> onLocksChanged;    // stored, nothing re-rendered
    std::function<void (int lane, bool locked)> onLaneLock;
    std::function<void()> onUnpinAll;
    juce::ComboBox& roleBoxForTest() { return roleBox; }
    juce::ComboBox& speedBoxForTest() { return speedBox; }
    std::function<void (int choice)> onSpeed;   // ActSpeed.h: the Act's step rate, not a generator setting
    std::function<void (Mode)> onNeedsMode;     // a role was picked that another mode plays
    std::function<void()> onHeightChanged;
    std::function<void()> onDice, onNext, onThin, onFill, onMore, onClose;

    GeneratorPanel()
    {
        for (auto* b : { &diceBtn, &nextBtn, &thinBtn, &fillBtn, &layersBtn, &keepBtn, &moreBtn, &closeBtn, &extraBtn })
            addAndMakeVisible (b);
        layersBtn.setVisible (false);   // BREAKERY only
        extraBtn .setVisible (false);   // MUSE, SHAPES, COUNTERS, MAP
        addAndMakeVisible (roleBox);
        addChildComponent (speedBox);
        for (int i = 0; i < kNumActSpeeds; ++i) speedBox.addItem (kActSpeeds[i].name, i + 1);
        speedBox.setTooltip ("How fast this beat plays against the song. Half is the one for 170 bpm: "
                             "the same beat, twice as long. Works on the beat that is there and on new ones");
        speedBox.onChange = [this] { if (! updating && speedBox.getSelectedId() > 0 && onSpeed) onSpeed (speedBox.getSelectedId() - 1); };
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
                             "friends, with substitutions. Tonnetz: major and minor chords that share two notes. "
                             "Walk: one note moves at a time.");
        colourBox.setTooltip ("What is stacked on each chord");
        styleBox .onChange = [this] { if (updating) return; current.chordStyle  = styleBox.getSelectedId() - 1;  changed(); };
        colourBox.onChange = [this] { if (updating) return; current.chordColour = colourBox.getSelectedId() - 1; changed(); };

        diceBtn.setToggleState (true, juce::dontSendNotification);      // filled in: the one to press
        diceBtn .setTooltip ("Write a new pattern with these settings. Press again for another. "
                             "Undo brings the last one back. With steps selected in the grid "
                             "(Cmd-drag), only those change.");
        keepBtn .setTooltip ("What Generate, Vary and the knobs leave alone: the rhythm, the pitches, "
                             "or single drums.");
        nextBtn .setTooltip ("Change this pattern a little instead of writing a new one. "
                             "Change sets how much; at 0 it stays as it is. "
                             "For chords, another progression; "
                             "for acid, a couple of steps of the line change.");
        thinBtn .setTooltip ("Thin out the beat: removes the weakest hits first (ghosts, "
                             "off-beats), never the downbeat.");
        fillBtn .setTooltip ("Thicken the beat: adds hits where each drum suggests "
                             "(hats on the grid, kick pickups, snare ghosts).");
        moreBtn .setTooltip ("More ways to make or change the pattern: runs, arpeggios, answers, fills, mutate, humanize, transpose");
        closeBtn.setTooltip ("Close the generator");
        layersBtn.setTooltip ("Which drums BREAKERY writes. A drum switched off is left exactly "
                              "as it is, so you can keep a hand-written kick or hat part and "
                              "let BREAKERY play round it.");
        roleBox .setTooltip ("MELODY writes a lead line; BASS writes roots, fifths and "
                             "octaves low down; ACID writes a 303 line with slides and "
                             "accents; CHORDS writes a progression; MUSE is the 1972 machine, eight "
                              "sliders and a shift register; SHAPES keeps your pitches and draws a new rhythm.");
        followBox.setTooltip ("Follow the chords in another Poly Act: chord tones land on "
                              "the beats, the bass follows the roots.");

        diceBtn .onClick = [this] { if (onDice)  onDice();  };
        nextBtn .onClick = [this] { if (onNext)  onNext();  };
        thinBtn .onClick = [this] { if (onThin)  onThin();  };
        fillBtn .onClick = [this] { if (onFill)  onFill();  };
        moreBtn .onClick = [this] { if (onMore)  onMore();  };
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        layersBtn.onClick = [this] { showLayersMenu(); };
        extraBtn .onClick = [this] { extraClicked(); };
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
                // Acid is one note at a time, chords are several: go there.
                if (role == (chordsAllowed ? kRoleAcid : kRoleChords))
                {
                    if (onNeedsMode) onNeedsMode (role == kRoleAcid ? Mode::Mono : Mode::Poly);
                    return;
                }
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
                else if (id > kEngineIdBase) current.drumEngine = id - kEngineIdBase;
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
            roleBox.addItem (chordsAllowed ? "Chords" : "Chords (switches to Poly)", kRoleChords + 1);
            roleBox.addItem (chordsAllowed ? "Acid (switches to Mono)" : "Acid", kRoleAcid + 1);
            roleBox.addItem ("Muse", kRoleMuse + 1);
            roleBox.addItem ("Shapes", kRoleShapes + 1);
            roleBox.setSelectedId (juce::jlimit (0, 5, current.melRole) + 1,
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
            roleBox.addSeparator();
            roleBox.addSectionHeading ("Other ways");
            roleBox.addItem ("Style map", kEngineIdBase + kEngineMap);
            roleBox.addItem ("Shapes",    kEngineIdBase + kEngineShapes);
            roleBox.addItem ("Counters",  kEngineIdBase + kEngineCounters);
            roleBox.setSelectedId (current.drumEngine >= kEngineMap ? kEngineIdBase + current.drumEngine
                                 : current.drumEngine == 1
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
        thinBtn  .setVisible (kind == Kind::Beat);
        speedBox .setVisible (kind == Kind::Beat);
        fillBtn  .setVisible (kind == Kind::Beat);
        refreshDrumChrome (kindChanged);
        repaint();
    }

    const GenSettings& settings() const { return current; }
    juce::Component& patternButton() { return moreBtn; }

    // Melody and bass have two rows of sliders.
    int preferredHeight() const { return 78 + (rows() - 1) * kRowStep; }

    // Which speed the Act is at (-1 = none of them) and which it can go to.
    void setSpeed (const Act& act)
    {
        const juce::ScopedValueSetter<bool> svs (updating, true);
        for (int i = 0; i < kNumActSpeeds; ++i) speedBox.setItemEnabled (i + 1, rateForSpeed (act, i) > 0);
        speedBox.setSelectedId (actSpeed (act) + 1, juce::dontSendNotification);
        speedBox.setTextWhenNothingSelected ("Speed");
    }

    // How many notes Generate leaves alone because they are pinned.
    void setPinned (int n)
    {
        if (n == pinned) return;
        pinned = n;
        refreshKeepText();
    }

    // Steps Generate is limited to ("5-8"), empty = the whole Act.
    void setStepRange (const juce::String& range)
    {
        const auto t = range.isEmpty() ? juce::String ("Generate") : "Generate " + range;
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
            gridtheory::ui::drawPanel (g, getLocalBounds(), T.panelBg);
        }
        else
        {
            g.setColour (juce::Colour (0xFF161616));
            g.fillRoundedRectangle (r, 6.0f);
            g.setColour (juce::Colour (0xFFFF8A3C).withAlpha (0.55f));
            g.drawRoundedRectangle (r, 6.0f, 1.0f);
        }

        g.setFont (gridtheory::ui::font (gridtheory::ui::Role::Ui, 14.0f, true));
        g.setColour (oneBit ? T.text : juce::Colour (0xFFFFB27A));
        g.drawText (kind == Kind::Unavailable ? "GEN" : "", titleArea, juce::Justification::centredLeft, false);

        if (kind == Kind::Unavailable)
        {
            g.setFont (gridtheory::ui::font (gridtheory::ui::Role::Ui, 13.5f));
            g.setColour (oneBit ? T.textMuted : juce::Colour (0xFFAAAAAA));
            g.drawText ("The generator writes Mono, Poly and Drum Acts. Switch mode, "
                        "or use Pattern for the other tools.",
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
        moreBtn.setBounds (top.removeFromRight (66));
        top.removeFromRight (10);
        titleArea = top.removeFromLeft (kind == Kind::Unavailable ? 40 : 0);
        roleBox.setBounds (top.removeFromLeft (104));
        top.removeFromLeft (6);
        const int diceW = diceBtn.getButtonText().length() > 8 ? 116 : 80;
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
            if (nextBtn.isVisible()) nextBtn.setBounds (top.removeFromLeft (52));
            placeExtra (top);
        }
        else
        {
            if (speedBox.isVisible())
            {
                speedBox.setBounds (top.removeFromLeft (88));
                top.removeFromLeft (6);
            }
            diceBtn.setBounds (top.removeFromLeft (diceW));
            if (nextBtn.isVisible()) { top.removeFromLeft (4); nextBtn.setBounds (top.removeFromLeft (52)); }
            placeExtra (top);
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
        const int gap = 6, perRow = (shown + rows() - 1) / rows();
        const int w = (r.getWidth() - gap * (perRow - 1)) / perRow;
        for (int i = 0; i < shown; ++i)          // the visible ones come first
            sliders[(size_t) i].setBounds (r.getX() + (i % perRow) * (w + gap), r.getY() + (i / perRow) * kRowStep, w,
                                           juce::jmin (26, r.getHeight()));
    }

private:
    static constexpr int kNumSliders = 13;
    static constexpr int kRowStep = 32;
    int rows() const { return kind == Kind::Melody && current.melRole <= kRoleBass ? 2 : 1; }
    int rowsShown = 1;
    static constexpr int kEngineIdBase = 50;      // roleBox ids 51..99: the other drum engines
    static constexpr int kBreakeryIdBase = 100;   // roleBox ids above this are Breakery recipes

    bool breakery() const { return kind == Kind::Beat && current.drumEngine == 1; }

    // The engines with more to set than sliders can hold.
    enum class Extra { None, Rests, Shapes, Counters, Map };
    Extra extra() const
    {
        if (kind == Kind::Melody) return current.melRole == kRoleMuse ? Extra::Rests : current.melRole == kRoleShapes ? Extra::Shapes : Extra::None;
        if (kind != Kind::Beat) return Extra::None;
        return current.drumEngine == kEngineMap ? Extra::Map : current.drumEngine == kEngineShapes ? Extra::Shapes
             : current.drumEngine == kEngineCounters ? Extra::Counters : Extra::None;
    }

    void refreshExtra()
    {
        const auto x = extra();
        extraBtn.setVisible (x != Extra::None);
        extraBtn.setButtonText (x == Extra::Rests ? "Rests" : x == Extra::Shapes ? "Draw..." : x == Extra::Counters ? "Rules..." : "Map...");
        extraBtn.setToggleState (x == Extra::Rests && current.museRest, juce::dontSendNotification);
        extraBtn.setTooltip (x == Extra::Rests    ? "The machine's lowest note is a silence"
                           : x == Extra::Shapes   ? "The shapes in their circle, to turn by hand"
                           : x == Extra::Counters ? "Every drum's counter, and what it does to the others when it plays"
                                                  : "Drag between the drum styles");
        nextBtn.setVisible ((kind == Kind::Melody && x != Extra::Shapes) || x == Extra::Counters);
    }

    void placeExtra (juce::Rectangle<int>& top)
    {
        if (! extraBtn.isVisible()) return;
        top.removeFromLeft (4);
        extraBtn.setBounds (top.removeFromLeft (64));
    }

    void extraClicked()
    {
        if (extra() == Extra::Rests)
        {
            current.museRest = ! current.museRest;
            refreshExtra();
            changed();
            return;
        }
        openExtra();
    }

public:
    // The picture behind Draw..., Rules... or Map... (also for snapshots).
    void openExtra()
    {
        juce::StringArray names;
        if (kind == Kind::Beat) for (const auto& l : lanes) names.add (l.first);
        auto listen = [safe = juce::Component::SafePointer<GeneratorPanel> (this)] (const GenSettings& g)
        {
            if (safe == nullptr) return;
            // Only what these windows edit: the rest may have moved on.
            safe->current.shapes = g.shapes;  safe->current.counters = g.counters;
            safe->current.mapX = g.mapX;      safe->current.mapY = g.mapY;
            {
                const juce::ScopedValueSetter<bool> svs (safe->updating, true);
                safe->configureSliders();
            }
            safe->changed();
        };
        std::unique_ptr<juce::Component> c;
        auto make = [&] (auto ed) { ed->onChange = listen; c = std::move (ed); };
        switch (extra())
        {
            case Extra::Shapes:   make (std::make_unique<ShapesEditor> (current, names, loopLength)); break;
            case Extra::Counters: make (std::make_unique<CountersEditor> (current, names)); break;
            case Extra::Map:      make (std::make_unique<StyleMapEditor> (current)); break;
            case Extra::Rests: case Extra::None: return;
        }
        auto* top = getTopLevelComponent();
        juce::CallOutBox::launchAsynchronously (std::move (c), top->getLocalArea (this, extraBtn.getBounds()), top);
    }
    void setLoopLength (int steps)
    {
        if (steps == loopLength) return;
        loopLength = steps;
        if (extra() != Extra::Shapes) return;
        const juce::ScopedValueSetter<bool> svs (updating, true);
        configureSliders();
    }

private:
    // The Breakery-only chrome: the DRUMS menu and the style box's tooltip.
    void refreshDrumChrome (bool forceLayout = true)
    {
        refreshExtra();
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
        juce::String label;
        float GenSettings::* amount = nullptr;
        int   GenSettings::* count  = nullptr;
        int lo = 0, hi = 1;
        const char* suffix = "";
        const char* tip = "";
        // For settings that sit in a list: used instead of the two pointers.
        std::function<double (const GenSettings&)>   get;
        std::function<void (GenSettings&, double)>   set;
        std::function<juce::String (double)>         text;
    };

    // The lists: Muse sliders, shapes, counters, map fills.
    std::vector<Spec> listSpecs() const
    {
        std::vector<Spec> out;
        auto add = [&out] (int lo, int hi, const char* tip, auto get, auto set, auto text)
        {
            Spec k; k.lo = lo; k.hi = hi; k.tip = tip; k.get = get; k.set = set; k.text = text;
            out.push_back (std::move (k));
        };
        auto percent = [&add] (juce::String name, const char* tip, auto get, auto set)
        {
            add (0, 100, tip, [get] (const GenSettings& g) { return (double) get (g) * 100.0; },
                 [set] (GenSettings& g, double v) { set (g, (float) v / 100.0f); },
                 [name] (double v) { return name + " " + juce::String ((int) v) + "%"; });
        };
        if (kind == Kind::Melody && current.melRole == kRoleMuse)
        {
            static const char* const tips[] = {
                "Up one step of the scale while this position is on", "Up two steps while this position is on",
                "Up four steps while this position is on", "Up an octave while this position is on",
                "What feeds the register. C positions are counters, B1 to B31 the register itself, a beat later each",
                "What feeds the register", "What feeds the register", "What feeds the register" };
            for (int i = 0; i < 8; ++i)
                add (0, kNumMusePositions - 1, tips[i], [i] (const GenSettings& g) { return (double) g.muse[(size_t) i]; },
                     [i] (GenSettings& g, double v) { g.muse[(size_t) i] = (juce::int8) v; },
                     [i] (double v) { return juce::String::charToString ((juce::juce_wchar) ("ABCDWXYZ"[i])) + " " + musePositionName ((int) v); });
            add (2, 7, "", [] (const GenSettings& g) { return (double) g.melOctave; },
                 [] (GenSettings& g, double v) { g.melOctave = (int) v; }, [] (double v) { return "Oct " + juce::String ((int) v); });
        }
        else if (kind == Kind::Melody || current.drumEngine == kEngineShapes)
        {
            for (int i = 0; i < kNumGenShapes; ++i)
            {
                const auto num = juce::String (i + 1);
                add (0, kMaxShapeSides, "Corners of this shape: each one is a hit", [i] (const GenSettings& g) { return (double) g.shapes[(size_t) i].sides; },
                     [i] (GenSettings& g, double v) { g.shapes[(size_t) i].sides = (juce::int8) v; },
                     [num] (double v) { const int n = (int) v;
                         return num + ": " + (n == 0 ? juce::String ("off") : n == 3 ? juce::String ("Triangle") : n == 4 ? juce::String ("Square")
                                                     : juce::String (n) + (n == 1 ? " hit" : " hits")); });
                add (0, juce::jmax (1, loopLength - 1), "How many steps the shape is turned by", [i] (const GenSettings& g) { return (double) g.shapes[(size_t) i].turn; },
                     [i] (GenSettings& g, double v) { g.shapes[(size_t) i].turn = (juce::int8) v; },
                     [] (double v) { return "Turn " + juce::String ((int) v); });
            }
        }
        else if (current.drumEngine == kEngineCounters)
        {
            for (int i = 0; i < juce::jmin (7, (int) lanes.size()); ++i)
                add (0, kMaxCounter, "Steps between this drum's hits. Rules... has the other drums and what they do to each other",
                     [i] (const GenSettings& g) { return (double) g.counters[(size_t) i].count; },
                     [i] (GenSettings& g, double v) { g.counters[(size_t) i].count = (juce::int8) v; },
                     [n = lanes[(size_t) i].first] (double v) { return n + (v < 0.5 ? juce::String (": off") : " " + juce::String ((int) v)); });
        }
        else
        {
            static const char* const names[] = { "Kick", "Snare", "Hats", "Open", "Perc" };
            for (int i = 0; i < kNumMapDrums; ++i)
                percent (names[i], "How much of this drum: at 0 none, then the hits that matter most, then the rest",
                         [i] (const GenSettings& g) { return g.mapFill[(size_t) i]; }, [i] (GenSettings& g, float v) { g.mapFill[(size_t) i] = v; });
            percent ("Vary", "How much each bar differs from the next", [] (const GenSettings& g) { return g.mapVary; }, [] (GenSettings& g, float v) { g.mapVary = v; });
        }
        return out;
    }

    const std::vector<Spec>& specs() const
    {
        using G = GenSettings;
        if (extra() != Extra::None) { listed = listSpecs(); return listed; }
        static const Spec length  { "Loop",    nullptr, &G::melLength, 2, 16, "", "Steps before the line repeats itself" };
        static const Spec change  { "Change",  &G::melChange, nullptr, 0, 1, "", "How much the loop drifts each time round" };
        static const Spec density { "Density", &G::melDensity };
        static const Spec range   { "Range",   nullptr, &G::melRange, 1, 3, " oct" };
        static const Spec octave  { "Octave",  nullptr, &G::melOctave, 2, 7 };
        static const Spec smooth  { "Smooth",  &G::melSmooth, nullptr, 0, 1, "", "Small steps instead of leaps; for chords, voice leading" };
        static const Spec phrase  { "Phrase",  &G::melPhrase, nullptr, 0, 1, "",
                                    "0: the machine runs free. Up: a motif, an answer, the motif again, and an ending that comes home" };
        static const Spec hold    { "Note length", &G::melLong, nullptr, 0, 1, "", "Short and clipped, up to held until the next note" };
        static const Spec sync    { "Off-beat", &G::melSync, nullptr, 0, 1, "", "0: notes favour the beat. Up: they favour the steps between" };
        static const Spec accent  { "Accents", &G::melAccent, nullptr, 0, 1, "", "0: every note as loud as the next. Up: the strong ones stand out" };
        static const Spec repeats { "Repeats", &G::melRepeat, nullptr, 0, 1, "", "How often a note is played again before the line moves on" };
        static const Spec move    { "Movement", &G::bassMove, nullptr, 0, 1, "", "0: the root and nothing else. Half way: fifths and octaves too. Up: it walks" };
        static const std::vector<Spec> melody = []
        {
            std::vector<Spec> v { length, change, density, range, octave, smooth, phrase, hold, sync, accent, repeats };
            Spec shape; shape.lo = 0; shape.hi = kNumMelodyShapes - 1;
            shape.tip = "Where the line heads over the length of the Act";
            shape.get = [] (const G& g) { return (double) g.melShape; };
            shape.set = [] (G& g, double x) { g.melShape = (int) x; };
            shape.text = [] (double x)
            {
                static const char* const names[] = { "free", "rising", "falling", "arch", "dip" };
                return juce::String ("Shape: ") + names[juce::jlimit (0, kNumMelodyShapes - 1, (int) x)];
            };
            Spec notes; notes.lo = 2; notes.hi = 8;
            notes.tip = "How many different notes of the scale it uses, the steadiest first: key note, fifth, third...";
            notes.get = [] (const G& g) { return (double) g.melNotes; };
            notes.set = [] (G& g, double x) { g.melNotes = (int) x; };
            notes.text = [] (double x) { return "Notes: " + (x > 7.5 ? juce::String ("all") : juce::String ((int) x)); };
            v.push_back (shape); v.push_back (notes);
            return v;
        }();
        // BASS is pinned to one octave (root / fifth / octave): no Range or Smooth.
        static const std::vector<Spec> bass   { length, change, density, octave, phrase, move, hold, sync, accent };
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
            if (k.get != nullptr)
            {
                s.textFromValueFunction = k.text;
                s.setRange (k.lo, k.hi, 1.0);
                s.setValue (k.get (current), juce::dontSendNotification);
                s.updateText();
                continue;
            }
            if (k.amount != nullptr) s.setRange (0.0, 1.0, 0.01);
            else                     s.setRange (k.lo, k.hi, 1.0);
            s.textFromValueFunction = [k] (double v)
            {
                return k.label + " "
                     + (k.amount != nullptr ? juce::String ((int) std::lround (v * 100.0)) + "%"
                                            : juce::String ((int) v) + k.suffix);
            };
            s.setValue (k.amount != nullptr ? (double) (current.*k.amount) : (double) (current.*k.count),
                        juce::dontSendNotification);
            s.updateText();
        }
        resized();   // the visible set changed with the role: repack the row
        if (rows() != rowsShown)
        {
            rowsShown = rows();
            if (onHeightChanged) onHeightChanged();
        }
    }

    void sliderMoved (int i)
    {
        const auto& sp = specs();
        if (updating || i >= (int) sp.size()) return;
        const double v = sliders[(size_t) i].getValue();
        const auto& k = sp[(size_t) i];
        if (k.set != nullptr) k.set (current, v);
        else if (k.amount != nullptr) current.*k.amount = (float) v;
        else                     current.*k.count  = (int) v;
        changed();
    }

    void refreshPitchedChrome()
    {
        refreshExtra();
        const bool chordsRole = kind == Kind::Melody && current.melRole == kRoleChords;
        followBox.setVisible (kind == Kind::Melody && ! chordsRole && current.melRole < kRoleMuse);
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
        if (pinned > 0 && t == "Keep...") t = "Keep: " + juce::String (pinned) + (pinned == 1 ? " note" : " notes");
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
        m.addSeparator();
        if (pinned > 0) m.addItem (1000, "Unpin " + juce::String (pinned) + (pinned == 1 ? " note" : " notes"));
        else            m.addItem (1000, "To keep single notes: right-click one, then Pin", false);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&keepBtn),
                         [safe = juce::Component::SafePointer<GeneratorPanel> (this), k = kind] (int r)
        {
            if (safe == nullptr || r <= 0 || safe->kind != k) return;
            if (r == 1000) { if (safe->onUnpinAll) safe->onUnpinAll(); return; }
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

    mutable std::vector<Spec> listed;      // what specs() made last
    int pinned = 0, loopLength = 16;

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

    juce::TextButton diceBtn { "Generate" }, nextBtn { "Vary" }, thinBtn { "Thin" },
                     fillBtn { "Thicken" }, layersBtn { "Drums" }, keepBtn { "Keep..." }, moreBtn { "Pattern" }, closeBtn { "x" }, extraBtn;
    juce::ComboBox roleBox, speedBox, followBox, styleBox, colourBox;
    std::array<juce::Slider, kNumSliders> sliders;
    juce::Rectangle<int> titleArea, noteArea;
};

} // namespace gridtheory
