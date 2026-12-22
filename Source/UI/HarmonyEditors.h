// HarmonyEditors.h
//
// Two small windows: one for making a scale on a keyboard, one for the chords
// of the chord track (type them, pick them, hear them). Both only talk through
// their callbacks; the editor does the writing (PluginEditorHarmony.cpp).

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../Progression.h"
#include "../ScaleNames.h"
#include "Theme.h"

namespace gridtheory
{

// The keys of one octave, C to B, as rectangles. Black keys come last, so
// going backwards finds the one on top.
struct OctaveKeys
{
    struct Key { int pc; bool black; juce::Rectangle<int> r; };
    std::vector<Key> keys;

    explicit OctaveKeys (juce::Rectangle<int> area)
    {
        static const int white[] = { 0, 2, 4, 5, 7, 9, 11 };
        const int w = area.getWidth() / 7;
        for (int i = 0; i < 7; ++i) keys.push_back ({ white[i], false, { area.getX() + i * w, area.getY(), w, area.getHeight() } });
        for (int i : { 0, 1, 3, 4, 5 })
            keys.push_back ({ white[i] + 1, true, { area.getX() + (i + 1) * w - w / 3, area.getY(), 2 * (w / 3), area.getHeight() * 11 / 20 } });
    }
    int pcAt (juce::Point<int> p) const
    {
        for (size_t i = keys.size(); i-- > 0;) if (keys[i].r.contains (p)) return keys[i].pc;
        return -1;
    }
};

class ScaleEditor : public juce::Component, private juce::Timer
{
public:
    std::function<void (Scale)> onChange;              // heard at once
    std::function<void (Scale, juce::String)> onSave;  // keep it in the menu under a name
    std::function<juce::uint32()> heardKeys;           // notes played since the last call, a bit per pitch class
    std::function<void (int pc)> onListen;             // play one note of it

    ScaleEditor (Scale s, int keyOfAct) : key (keyOfAct), mask (scaleMask (s))
    {
        name.setText (isCustomScale (s) && scaleName (s) != "Own scale" ? scaleName (s) : juce::String(), juce::dontSendNotification);
        name.setTextToShowWhenEmpty ("Name", ui::theme().textMuted);
        name.setFont (ui::font (ui::Role::Ui, 14.0f));
        name.onReturnKey = [this] { save(); };
        addAndMakeVisible (name);
        saveBtn.onClick = [this] { save(); };
        addAndMakeVisible (saveBtn);
        learnBtn.setClickingTogglesState (true);
        learnBtn.onClick = [this]
        {
            if (learnBtn.getToggleState())
            {
                if (heardKeys) heardKeys();            // forget what came before
                mask = 1;
                startTimerHz (30);
            }
            else stopTimer();
            repaint();
        };
        addAndMakeVisible (learnBtn);
        setSize (400, 236);
    }

    juce::Point<int> keyCentreForTest (int pc) const
    {
        for (const auto& k : octave().keys)
            if (k.pc == pc) return { k.r.getCentreX(), k.r.getBottom() - 10 };
        return {};
    }

    void paint (juce::Graphics& g) override
    {
        const auto& T = ui::theme();
        g.fillAll (T.panelBg);
        const int notes = count();
        g.setFont (ui::font (ui::Role::Ui, 14.0f));
        g.setColour (T.text);
        const auto top = getLocalBounds().reduced (12, 6).removeFromTop (20);
        const juce::String text = learnBtn.getToggleState() ? "Play the notes you want..."
                                : notes < kMinScaleNotes    ? "Pick at least three notes"
                                                            : juce::String (notes) + " notes" + known();
        g.drawText (text, top, juce::Justification::centredLeft, true);

        for (const auto& k : octave().keys)
        {
            const bool root = k.pc == key, in = ((mask >> rel (k.pc)) & 1) != 0;
            g.setColour (root ? T.accent : in ? T.text : k.black ? T.inset : T.panelBg);
            g.fillRect (k.r);
            g.setColour (in || root ? T.panelBg : T.text);      // filled keys need a gap between them
            g.drawRect (k.r, k.black ? 2 : 1);
            const auto on = root ? T.accent : in ? T.text : T.panelBg;
            g.setColour (on.getPerceivedBrightness() > 0.5f ? juce::Colours::black : juce::Colours::white);
            g.setFont (ui::font (ui::Role::Ui, 12.0f));
            g.drawText (keyName (k.pc), k.r.withTrimmedTop (k.r.getHeight() - 20).translated (0, -3), juce::Justification::centred, false);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 10);
        auto bottom = r.removeFromBottom (26);
        learnBtn.setBounds (bottom.removeFromLeft (128)); bottom.removeFromLeft (10);
        saveBtn.setBounds (bottom.removeFromRight (62));  bottom.removeFromRight (6);
        name.setBounds (bottom);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int pc = octave().pcAt (e.getPosition());
        if (pc < 0) return;
        if (pc != key) { mask ^= 1 << rel (pc); changed(); }
        if (onListen && ((mask >> rel (pc)) & 1) != 0) onListen (pc);
    }

private:
    OctaveKeys octave() const { return OctaveKeys (getLocalBounds().reduced (12, 0).withTrimmedTop (32).withTrimmedBottom (48)); }
    int rel (int pc) const { return ((pc - key) % 12 + 12) % 12; }
    int count() const { int n = 0; for (int m = mask; m != 0; m &= m - 1) ++n; return n; }
    juce::String known() const
    {
        const auto n = scaleName (scaleForMask (mask));
        return n == "Own scale" ? juce::String() : ": " + n;
    }
    void changed()
    {
        repaint();
        if (count() >= kMinScaleNotes && onChange) onChange (scaleForMask (mask));
    }
    void save()
    {
        if (count() >= kMinScaleNotes && name.getText().trim().isNotEmpty() && onSave) onSave (scaleForMask (mask), name.getText().trim());
        repaint();
    }
    void timerCallback() override
    {
        const int was = mask;
        if (heardKeys)
            for (juce::uint32 h = heardKeys(), pc = 0; pc < 12; ++pc)
                if ((h >> pc) & 1u) mask |= 1 << rel ((int) pc);
        if (mask != was) changed();
    }

    int key, mask;
    juce::TextEditor name;
    juce::TextButton saveBtn { "Save" }, learnBtn { "Learn from keys" };
};

// ---------------------------------------------------------------------------

class ChordsEditor : public juce::Component, private juce::Timer
{
public:
    struct State
    {
        std::vector<ActChord> chords;
        int   key = 0;
        Scale scale = Scale::Major;
        int   playing = -1;            // which one sounds now
        juce::String text;             // the progression, to type over
        juce::String where;            // "Act C", or empty when there is none yet
        bool operator== (const State& o) const
        {
            if (key != o.key || scale != o.scale || playing != o.playing || text != o.text || where != o.where || chords.size() != o.chords.size()) return false;
            for (size_t i = 0; i < chords.size(); ++i) if (chords[i].step != o.chords[i].step || chords[i].pitches != o.chords[i].pitches) return false;
            return true;
        }
    };
    std::function<State()> read;
    std::function<juce::String (const juce::String&)> onType;       // returns what is wrong, or empty
    std::function<void (const std::vector<int>&, bool on)> onPlay;
    // Puts a chord in slot n, or adds one when n is the number of chords.
    std::function<void (int slot, const std::vector<int>&)> onPut;

    explicit ChordsEditor (int slot) : selected (slot)
    {
        line.setFont (ui::font (ui::Role::Ui, 15.0f));
        line.setTextToShowWhenEmpty ("Am F C G     or     i VI III VII     or     C | Dm G", ui::theme().textMuted);
        line.onReturnKey = [this] { type(); };
        line.onTextChange = [this] { problem = {}; repaint(); };
        addAndMakeVisible (line);
        writeBtn.onClick = [this] { type(); };
        addAndMakeVisible (writeBtn);
        for (int i = 0; i < kNumChordKinds; ++i)
        {
            auto* b = kinds.add (new juce::TextButton (chordKindName ((ChordKind) i)));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (71);
            b->setToggleState (i == 0, juce::dontSendNotification);
            b->onClick = [this, i] { shape.kind = (ChordKind) i; repaint(); };
            addAndMakeVisible (b);
        }
        int id = 1;
        for (const char* t : { "Nearest", "Root below", "1st inversion", "2nd inversion" }) turn.addItem (t, id++);
        turn.setSelectedId (1, juce::dontSendNotification);
        turn.setTooltip ("Which note is at the bottom. Nearest: whichever moves least from the chord before.");
        turn.onChange = [this] { repaint(); };
        addAndMakeVisible (turn);
        spread.setClickingTogglesState (true);
        spread.onClick = [this] { shape.spread = spread.getToggleState(); };
        addAndMakeVisible (spread);
        setSize (580, 336);
    }
    ~ChordsEditor() override { stopChord(); }

    void start()
    {
        state = read();
        line.setText (state.text, juce::dontSendNotification);
        if (selected > (int) state.chords.size()) selected = -1;
        startTimerHz (15);
    }
    juce::Point<int> padCentreForTest (int degree, bool borrowed) const { return pad (degree, borrowed).getCentre(); }
    juce::Point<int> slotCentreForTest (int i) const { return slot (i).getCentre(); }
    void typeForTest (const juce::String& t) { line.setText (t, false); type(); }
    juce::String problemForTest() const { return problem; }

    void paint (juce::Graphics& g) override
    {
        const auto& T = ui::theme();
        g.fillAll (T.panelBg);
        const bool flats = usesFlats (state.key, state.scale);

        g.setFont (ui::font (ui::Role::Ui, 13.5f));
        g.setColour (problem.isNotEmpty() ? T.accent : T.textMuted);
        const auto chordCount = (int) state.chords.size();
        g.drawText (problem.isNotEmpty() ? problem
                    : chordCount == 0 ? juce::String ("One chord a bar. Put | between bars to fit more in one.")
                    : selected == chordCount ? juce::String ("Click a chord below to add it")
                    : selected >= 0 ? juce::String ("Click a chord below to put it here")
                                    : state.where + ", in " + noteName (state.key, flats) + " " + scaleName (state.scale) + ". Click one to change it.",
                    messageArea(), juce::Justification::centredLeft, true);

        for (int i = 0; i <= chordCount; ++i)
        {
            const auto r = slot (i);
            if (r.isEmpty()) continue;
            const bool on = i == selected, now = i == state.playing;
            if (on)       { g.setColour (T.accent); g.fillRect (r); }
            else if (now) { g.setColour (T.playheadFill.withAlpha (1.0f)); g.fillRect (r); }
            g.setColour (T.text);
            g.drawRect (r, 1);
            const auto name = i == chordCount ? juce::String ("+") : nameChord (state.chords[(size_t) i].pitches, flats);
            const auto ground = on ? T.accent : now ? T.playheadFill.withAlpha (1.0f) : T.panelBg;
            g.setColour (ground.getPerceivedBrightness() > 0.5f ? juce::Colours::black : on || now ? juce::Colours::white : T.text);
            g.setFont (ui::fontToFit (ui::Role::Ui, 15.0f, false, name, r.getWidth() - 4));
            g.drawText (name, r, juce::Justification::centred, false);
        }

        for (int row = 0; row < 2; ++row)
        {
            g.setColour (T.textMuted);
            g.setFont (ui::font (ui::Role::Ui, 13.0f));
            const auto first = pad (0, row == 1);
            g.drawText (row == 0 ? "In key" : "Outside", juce::Rectangle<int> (12, first.getY(), 60, first.getHeight()), juce::Justification::centredLeft, false);
            for (int d = 0; d < 7; ++d)
            {
                const auto r = pad (d, row == 1);
                const bool down = held && heldDegree == d && heldBorrowed == (row == 1);
                g.setColour (down ? T.text : T.inset);
                g.fillRect (r);
                g.setColour (T.text);
                g.drawRect (r, T.oneBit ? 2 : 1);
                auto s = shape; s.inversion = 0; s.spread = false;
                const bool parallelFlats = usesFlats (state.key, (scaleMask (state.scale) >> 4) & 1 ? Scale::NaturalMinor : Scale::Major);
                const auto name = nameChord (paletteChord (state.key, state.scale, d, row == 1, s), row == 1 ? parallelFlats : flats);
                g.setColour (down ? T.panelBg : T.text);
                g.setFont (ui::fontToFit (ui::Role::Ui, 15.0f, false, name, r.getWidth() - 6));
                g.drawText (name, r, juce::Justification::centred, false);
            }
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 10);
        auto top = r.removeFromTop (28);
        writeBtn.setBounds (top.removeFromRight (64)); top.removeFromRight (6);
        line.setBounds (top);
        auto bottom = r.removeFromBottom (26);
        spread.setBounds (bottom.removeFromRight (74)); bottom.removeFromRight (6);
        turn.setBounds (bottom.removeFromRight (128)); bottom.removeFromRight (10);
        const int w = (bottom.getWidth() - 4 * (kinds.size() - 1)) / kinds.size();
        for (auto* b : kinds) { b->setBounds (bottom.removeFromLeft (w)); bottom.removeFromLeft (4); }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i <= (int) state.chords.size(); ++i)
            if (slot (i).contains (e.getPosition()))
            {
                selected = selected == i ? -1 : i;
                if (selected == i && i < (int) state.chords.size()) startChord (state.chords[(size_t) i].pitches);
                repaint();
                return;
            }
        for (int b = 0; b < 2; ++b)
            for (int d = 0; d < 7; ++d)
                if (pad (d, b == 1).contains (e.getPosition()))
                {
                    held = true; heldDegree = d; heldBorrowed = b == 1;
                    auto s = shape;
                    s.inversion = juce::jmax (0, turn.getSelectedId() - 2);
                    auto chord = paletteChord (state.key, state.scale, d, b == 1, s);
                    if (turn.getSelectedId() == 1) chord = nearestVoicing (chord, before());
                    startChord (chord);
                    if (selected >= 0 && onPut)
                    {
                        const bool adding = selected == (int) state.chords.size();
                        onPut (selected, chord);
                        refresh();
                        if (adding) selected = (int) state.chords.size();
                    }
                    repaint();
                    return;
                }
    }
    void mouseUp (const juce::MouseEvent&) override { held = false; stopChord(); repaint(); }

private:
    juce::Rectangle<int> messageArea() const { return { 12, 42, getWidth() - 24, 22 }; }
    juce::Rectangle<int> slot (int i) const
    {
        // Two rows of eight; the + is one of them.
        const int n = (int) state.chords.size() + 1, perRow = n > 8 ? (n + 1) / 2 : 8;
        const int w = (getWidth() - 24) / perRow;
        if (i >= perRow * 2) return {};
        const int h = n > perRow ? 28 : 40;
        return juce::Rectangle<int> (12 + (i % perRow) * w, 70 + (i / perRow) * (h + 4), w - 4, h);
    }
    juce::Rectangle<int> pad (int degree, bool borrowed) const
    {
        const int w = (getWidth() - 24 - 62) / 7;
        return { 12 + 62 + degree * w, borrowed ? 214 : 144, w - 6, 62 };
    }
    // What the chosen slot follows.
    std::vector<int> before() const
    {
        const int n = (int) state.chords.size();
        if (n == 0) return {};
        if (selected < 0) return lastPlayed;
        return state.chords[(size_t) ((selected - 1 + n) % n)].pitches;
    }
    void startChord (const std::vector<int>& p)
    {
        stopChord();
        sounding = lastPlayed = p;
        if (onPlay) onPlay (sounding, true);
    }
    void stopChord()
    {
        if (! sounding.empty() && onPlay) onPlay (sounding, false);
        sounding.clear();
    }
    void type()
    {
        problem = onType ? onType (line.getText()) : juce::String();
        if (problem.isEmpty()) selected = -1;
        refresh();
        repaint();
    }
    void refresh()
    {
        auto now = read();
        if (now == state) return;
        const bool textMoved = now.text != state.text;
        state = std::move (now);
        // Keep what is being typed; otherwise show the chords as they are.
        if (textMoved && problem.isEmpty() && ! line.hasKeyboardFocus (true)) line.setText (state.text, juce::dontSendNotification);
        if (selected > (int) state.chords.size()) selected = -1;
        repaint();
    }
    void timerCallback() override { refresh(); }

    State state;
    PaletteShape shape;
    int selected = -1;
    bool held = false, heldBorrowed = false;
    int  heldDegree = 0;
    std::vector<int> sounding, lastPlayed;
    juce::String problem;
    juce::TextEditor line;
    juce::TextButton writeBtn { "Write" }, spread { "Spread" };
    juce::OwnedArray<juce::TextButton> kinds;
    juce::ComboBox turn;
};

} // namespace gridtheory
