// ContextMenus.cpp

#include "ContextMenus.h"
#include "../BlockWalk.h"
#include "../PatternEdit.h"
#include "../Progression.h"
#include "../ScaleNames.h"
#include "Theme.h"
#include "../SeqHelpers.h"
#include "../StepFx.h"
#include "../StepExplain.h"

namespace gridtheory
{

void addTrigConditionSubmenu (juce::PopupMenu& parent, const TrigCondition& current,
                              std::function<void (TrigCondition)> apply, const Act* act, bool chance)
{
    // The same list on every layer: note, step, Block cell, Song cell.
    juce::PopupMenu sub;
    addTrigConditionItems (sub, current, std::move (apply), act, chance);
    const auto label = trigConditionLabel (current, false);
    parent.addSubMenu (label.isEmpty() ? juce::String ("Conditional") : "Conditional (" + label + ")",
                       sub, true, nullptr, label.isNotEmpty());
}

namespace
{
    // Recurrence editor: a row of length cells (1..8) over a row of pass
    // toggles, living inside the popup menu. Not auto-triggered, so clicks
    // edit in place and the menu stays open; each click applies at once.
    class RecurrenceEditor : public juce::PopupMenu::CustomComponent
    {
    public:
        RecurrenceEditor (const TrigCondition& start, std::function<void (TrigCondition)> applyFn)
            : juce::PopupMenu::CustomComponent (false), apply (std::move (applyFn))
        {
            tc = start;
            if (tc.type != TrigConditionType::Recurrence)
            {
                tc = {};
                tc.type   = TrigConditionType::Recurrence;
                tc.ratioM = 4;
                tc.ratioN = 1 << 3;          // last of 4: a classic turnaround
            }
            tc.ratioM = juce::jlimit (1, kRecurrenceMaxLength, tc.ratioM);
        }

        void getIdealSize (int& w, int& h) override
        {
            w = kLabelW + kRecurrenceMaxLength * kCell + 2 * kPad;
            h = 2 * kCell + 3 * kPad + 4;
        }

        void paint (juce::Graphics& g) override
        {
            const auto text = findColour (juce::PopupMenu::textColourId);
            const auto hi   = juce::Colour (0xFF9B7BE0);
            g.setFont (ui::uiFont (13.0f));
            for (int row = 0; row < 2; ++row)
            {
                const int y = kPad + row * (kCell + kPad);
                g.setColour (text.withAlpha (0.85f));
                g.drawText (row == 0 ? "Length" : "Plays on",
                            juce::Rectangle<int> (kPad, y, kLabelW - 4, kCell),
                            juce::Justification::centredLeft);
                for (int i = 0; i < kRecurrenceMaxLength; ++i)
                {
                    const auto r = cellRect (row, i).toFloat().reduced (1.5f);
                    const bool inCycle = i < tc.ratioM;
                    const bool on = row == 0 ? (i == tc.ratioM - 1)
                                             : (inCycle && ((tc.ratioN >> i) & 1));
                    g.setColour (on ? hi : text.withAlpha (inCycle || row == 0 ? 0.18f : 0.06f));
                    g.fillRoundedRectangle (r, 3.0f);
                    g.setColour (on ? juce::Colours::black : text.withAlpha (inCycle || row == 0 ? 0.9f : 0.3f));
                    g.drawText (juce::String (i + 1), r.toNearestInt(), juce::Justification::centred);
                }
            }
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            for (int row = 0; row < 2; ++row)
                for (int i = 0; i < kRecurrenceMaxLength; ++i)
                    if (cellRect (row, i).contains (e.getPosition()))
                    {
                        if (row == 0)
                        {
                            tc.ratioM = i + 1;
                            tc.ratioN &= (1 << tc.ratioM) - 1;   // drop passes past the end
                        }
                        else if (i < tc.ratioM)
                        {
                            tc.ratioN ^= (1 << i);
                        }
                        else
                        {
                            return;
                        }
                        repaint();
                        if (apply) apply (tc);
                        return;
                    }
        }

    private:
        static constexpr int kCell = 22, kPad = 6, kLabelW = 62;

        juce::Rectangle<int> cellRect (int row, int i) const
        {
            return { kLabelW + kPad + i * kCell, kPad + row * (kCell + kPad), kCell, kCell };
        }

        TrigCondition tc;
        std::function<void (TrigCondition)> apply;
    };
}

// One flat list, like Probability: every N:M side by side (N:M = the Nth time
// of every M), the ones with names beside them. Only what needs more than one
// click is a submenu.
void addTrigConditionItems (juce::PopupMenu& menu,
                            const TrigCondition& current,
                            std::function<void (TrigCondition)> apply,
                            const Act* act, bool chance)
{
    const auto type = current.type;
    auto add = [&] (const juce::String& text, TrigConditionType t)
    {
        TrigCondition tc;
        tc.type = t;
        menu.addItem (text, true, type == t, [apply, tc] { apply (tc); });
    };

    add ("Always", TrigConditionType::None);
    for (int m = 2; m <= 8; ++m)
    {
        if (m == 5 || m == 7) menu.addColumnBreak();
        else                  menu.addSeparator();
        for (int n = 1; n <= m; ++n)
        {
            TrigCondition tc;
            tc.type = TrigConditionType::Ratio; tc.ratioN = n; tc.ratioM = m;
            menu.addItem (juce::String (n) + ":" + juce::String (m), true,
                          current.ratioM == m && passMask (current) == passMask (tc), [apply, tc] { apply (tc); });
        }
    }
    menu.addColumnBreak();
    add ("First time only", TrigConditionType::First);
    add ("Not the first time", TrigConditionType::NotFirst);
    add ("Once, then never again", TrigConditionType::Once);
    menu.addSeparator();
    add ("If it played last time", TrigConditionType::Prev);
    add ("If it didn't play last time", TrigConditionType::NotPrev);
    menu.addSeparator();
    add ("While Fill is on", TrigConditionType::Fill);
    add ("While Fill is off", TrigConditionType::NotFill);
    menu.addSeparator();

    if (chance || type == TrigConditionType::Percent)
    {
        juce::PopupMenu percents;
        for (int p : { 90, 75, 66, 50, 33, 25, 10 })
        {
            TrigCondition tc;
            tc.type = TrigConditionType::Percent; tc.percent = (float) p;
            percents.addItem (juce::String (p) + "%", true,
                              type == TrigConditionType::Percent && std::abs (current.percent - (float) p) < 0.1f,
                              [apply, tc] { apply (tc); });
        }
        menu.addSubMenu ("Chance", percents, true, nullptr, type == TrigConditionType::Percent);
    }

    juce::PopupMenu passes;
    passes.addCustomItem (1, std::make_unique<RecurrenceEditor> (current, apply), nullptr, "Recurrence editor");
    menu.addSubMenu ("Several times (2 and 4 of 8...)", passes, true, nullptr, type == TrigConditionType::Recurrence);
    if (act != nullptr) addListenItems (menu, *act, current, apply);
}

juce::String trigConditionLabel (const TrigCondition& tc, bool compact)
{
    switch (tc.type)
    {
        case TrigConditionType::None:    return {};
        case TrigConditionType::Ratio:   return juce::String (tc.ratioN) + ":" + juce::String (tc.ratioM);
        case TrigConditionType::Percent:
        {
            const auto pct = juce::String (juce::roundToInt (tc.percent));
            return compact ? pct : pct + "%";
        }
        case TrigConditionType::Prev:    return compact ? "P"  : "PRE";
        case TrigConditionType::NotPrev: return compact ? "!P" : "!PRE";
        case TrigConditionType::Once:     return compact ? "x1"  : "ONCE";
        case TrigConditionType::First:    return compact ? "1st" : "1ST";
        case TrigConditionType::NotFirst: return compact ? "!1"  : "!1ST";
        case TrigConditionType::Fill:     return compact ? "F"   : "FILL";
        case TrigConditionType::NotFill:  return compact ? "!F"  : "!FILL";
        case TrigConditionType::Recurrence:
        {
            // "4/4" = 4th of 4, "1,3/4" = 1st and 3rd of 4. A slash, not
            // Ratio's colon, and a different pill colour.
            if (compact) return "R";
            const int len = juce::jlimit (1, kRecurrenceMaxLength, tc.ratioM);
            juce::String passes;
            for (int i = 0; i < len; ++i)
                if ((tc.ratioN >> i) & 1)
                    passes << (passes.isEmpty() ? "" : ",") << (i + 1);
            return (passes.isEmpty() ? juce::String ("-") : passes) + "/" + juce::String (len);
        }
        case TrigConditionType::Played:    return compact ? "L"  : "IF";
        case TrigConditionType::NotPlayed: return compact ? "!L" : "!IF";
    }
    return {};
}

namespace
{
    std::vector<std::pair<juce::String, float>> strumChoices()
    {
        return { { "Up, tight", 0.1f }, { "Up", 0.25f }, { "Up, slow", 0.5f }, { "Up, a whole step", 1.0f },
                 { "Down, tight", -0.1f }, { "Down", -0.25f }, { "Down, slow", -0.5f }, { "Down, a whole step", -1.0f } };
    }
}

void addLockSubmenu (juce::PopupMenu& parent, const juce::String& title,
                     const std::vector<PLock>& current,
                     std::function<void (std::vector<PLock>)> apply,
                     bool forStep, const juce::StringArray& drums)
{
    // The menu works on a copy and hands the whole new list back, so nothing
    // here points into the Project while it is open, and the vector is built
    // outside the lock.
    auto valueOf = [&current] (const char* id) -> std::optional<float>
    {
        for (const auto& pl : current) if (pl.paramID == id) return pl.value;
        return {};
    };
    auto with = [&current] (const char* id, std::optional<float> v)
    {
        auto out = current;
        out.erase (std::remove_if (out.begin(), out.end(), [id] (const PLock& p) { return p.paramID == id; }), out.end());
        if (v.has_value()) out.push_back (PLock { id, *v });
        return out;
    };
    auto addItems = [&] (const char* name, const char* id, const std::vector<std::pair<juce::String, float>>& values)
    {
        juce::PopupMenu m;
        const auto cur = valueOf (id);
        m.addItem ("(off)", true, ! cur.has_value(), [apply, l = with (id, {})] { apply (l); });
        m.addSeparator();
        juce::String now;
        for (const auto& [text, v] : values)
        {
            const bool on = cur.has_value() && std::abs (*cur - v) < 0.01f;
            if (on) now = text;
            m.addItem (text, true, on, [apply, l = with (id, v)] { apply (l); });
        }
        return std::make_pair (juce::String (name) + (now.isEmpty() ? juce::String() : " (" + now + ")"), m);
    };

    auto signedText = [] (int n) { return (n > 0 ? "+" : "") + juce::String (n); };
    juce::PopupMenu menu;
    auto add = [&] (const char* name, const char* id, std::vector<std::pair<juce::String, float>> values)
    {
        auto item = addItems (name, id, values);
        menu.addSubMenu (item.first, item.second, true, nullptr, valueOf (id).has_value());
    };

    std::vector<std::pair<juce::String, float>> v;
    for (int d : { 7, 5, 4, 3, 2, 1, -1, -2, -3, -4, -5, -7 }) v.push_back ({ signedText (d) + (std::abs (d) == 1 ? " scale step" : " scale steps"), (float) d });
    add ("Transpose in key", plock_id::degree, v);
    v.clear();
    for (int st : { 12, 7, 5, 2, 1, -1, -2, -5, -7, -12 }) v.push_back ({ signedText (st) + " semi", (float) st });
    add ("Transpose in semitones", plock_id::transpose, v);
    v.clear();
    for (int o : { 2, 1, -1, -2 }) v.push_back ({ signedText (o) + " oct", (float) o });
    add ("Octave", plock_id::octave, v);
    v.clear();
    for (int p : { 10, 25, 40, 55, 70, 85, 100 }) v.push_back ({ juce::String (p) + "%", p / 100.0f });
    add ("Velocity", plock_id::velocity, v);
    v.clear();
    for (int p : { 10, 25, 50, 75, 95 }) v.push_back ({ juce::String (p) + "%", p / 100.0f });
    add ("Gate", plock_id::gate, v);
    v.clear();
    for (int r : { 1, 2, 3, 4, 6, 8 }) v.push_back ({ juce::String::fromUTF8 ("\xc3\x97") + juce::String (r), (float) r });
    add ("Ratchet", plock_id::ratchet, v);
    v.clear();
    for (int p : { 0, 10, 25, 33, 50, 66, 75, 90, 100 }) v.push_back ({ juce::String (p) + "%", p / 100.0f });
    add ("Chance", plock_id::chance, v);
    if (! forStep)      // a step has these in menus of their own
    {
        v.clear();
        for (int k = 0; k < 12; ++k) v.push_back ({ keyName (k), (float) k });
        add ("Play in the key of", plock_id::key, v);
        {
            const auto cur = valueOf (plock_id::scale);
            const auto now = cur.has_value() ? scaleFromInt (juce::roundToInt (*cur)) : Scale::Major;
            auto item = [&] (juce::PopupMenu& m, const NamedScale& s)
            { m.addItem (s.name, true, cur.has_value() && s.scale == now, [apply, l = with (plock_id::scale, (float) (int) s.scale)] { apply (l); }); };
            juce::PopupMenu m, more;
            m.addItem ("(off)", true, ! cur.has_value(), [apply, l = with (plock_id::scale, {})] { apply (l); });
            m.addSeparator();
            for (const auto& s : builtInScales()) item (m, s);
            for (const auto& s : moreScales()) item (more, s);
            m.addSubMenu ("More", more);
            const auto mine = userScales();
            if (! mine.empty()) m.addSeparator();
            for (const auto& s : mine) item (m, s);
            menu.addSubMenu ("Play in the scale" + (cur.has_value() ? " (" + scaleName (now) + ")" : juce::String()), m, true, nullptr, cur.has_value());
        }
        v.clear();
        for (int p : { 0, 10, 20, 30, 40, 50, 60, 70, 80 }) v.push_back ({ p == 0 ? juce::String ("Straight") : juce::String (p) + "%", p / 100.0f });
        add ("Swing", plock_id::swing, v);
        add ("Strum (Poly)", plock_id::strum, strumChoices());
        menu.addSeparator();
        if (! drums.isEmpty())
        {
            const int off = juce::roundToInt (valueOf (plock_id::lanesOff).value_or (0.0f));
            juce::PopupMenu m;
            for (int i = 0; i < juce::jmin (16, drums.size()); ++i)
            {
                const int to = off ^ (1 << i);
                m.addItem (drums[i], true, ((off >> i) & 1) != 0,
                           [apply, l = with (plock_id::lanesOff, to == 0 ? std::optional<float>() : (float) to)] { apply (l); });
            }
            m.addSeparator();
            m.addItem ("Leave none out", off != 0, false, [apply, l = with (plock_id::lanesOff, {})] { apply (l); });
            menu.addSubMenu ("Leave out drums", m, true, nullptr, off != 0);
        }
        v.clear();
        for (int p : { -75, -50, -25, 25, 50, 75, 100 }) v.push_back ({ signedText (p) + "%", p / 100.0f });
        add ("Fewer or more notes", plock_id::density, v);
        v.clear();
        for (int p : { 40, 55, 70, 85, 115, 130, 150 }) v.push_back ({ juce::String (p) + "%", p / 100.0f });
        add ("Louder or quieter", plock_id::level, v);
        v.clear();
        v.push_back ({ "Scene A", 0.0f });
        for (int p : { 25, 50, 75 }) v.push_back ({ juce::String (p) + "% to B", p / 100.0f });
        v.push_back ({ "Scene B", 1.0f });
        add ("Scene fader", plock_id::scene, v);
    }
    menu.addSeparator();
    v.clear();
    for (int c = 1; c <= 16; ++c) v.push_back ({ "Channel " + juce::String (c), (float) c });
    add ("MIDI channel", plock_id::channel, v);
    {
        // 128 programs in groups of 16. Numbered from 1, as most synths do.
        const auto cur = valueOf (plock_id::program);
        juce::PopupMenu m;
        m.addItem ("(off)", true, ! cur.has_value(), [apply, l = with (plock_id::program, {})] { apply (l); });
        m.addSeparator();
        for (int g = 0; g < 128; g += 16)
        {
            juce::PopupMenu part;
            for (int n = g; n < g + 16; ++n)
                part.addItem (juce::String (n + 1), true, cur.has_value() && juce::roundToInt (*cur) == n,
                              [apply, l = with (plock_id::program, (float) n)] { apply (l); });
            m.addSubMenu (juce::String (g + 1) + "-" + juce::String (g + 16), part);
        }
        menu.addSubMenu ("Program change" + (cur.has_value() ? " (" + juce::String (juce::roundToInt (*cur) + 1) + ")" : juce::String()),
                         m, true, nullptr, cur.has_value());
    }
    if (forStep)
    {
        menu.addSeparator();
        const bool slides = valueOf (plock_id::glide).has_value();
        menu.addItem ("Velocity slides to the next locked step", valueOf (plock_id::velocity).has_value() || slides, slides,
                      [apply, l = with (plock_id::glide, slides ? std::optional<float>() : 1.0f)] { apply (l); });
    }

    // Only the locks this menu shows: a step's ornament and the like stay.
    std::vector<PLock> rest;
    for (const auto& pl : current)
        if (! isPlainLock (pl.paramID) || (forStep && pl.paramID == plock_id::strum)) rest.push_back (pl);
    const int count = (int) (current.size() - rest.size());
    menu.addSeparator();
    menu.addItem ("Clear all", count > 0, false, [apply, rest] { apply (rest); });

    parent.addSubMenu (title + (count == 0 ? juce::String() : " (" + juce::String (count) + ")"),
                       menu, true, nullptr, count > 0);
}

juce::String lockSummary (const std::vector<PLock>& locks)
{
    if (locks.empty()) return {};
    const auto r = resolvePLocks (locks);
    auto num = [] (int n) { return (n > 0 ? "+" : "") + juce::String (n); };
    if (r.newKey >= 0) return keyName (r.newKey);
    if (r.transposeDegrees != 0) return num (r.transposeDegrees);
    if (r.transposeSemis != 0)
        return r.transposeSemis % 12 == 0 ? num (r.transposeSemis / 12) + "o" : num (r.transposeSemis) + "s";
    return "*";
}

namespace
{
    std::optional<float> lockValue (const GridStep& s, const char* id)
    {
        for (const auto& pl : s.pLocks) if (pl.paramID == id) return pl.value;
        return {};
    }

    void setLock (GridStep& s, const char* id, std::optional<float> v)
    {
        s.pLocks.erase (std::remove_if (s.pLocks.begin(), s.pLocks.end(), [id] (const PLock& p) { return p.paramID == id; }), s.pLocks.end());
        if (v.has_value()) s.pLocks.push_back (PLock { id, *v });
    }

    void clearLocks (GridStep& s, std::initializer_list<const char*> ids) { for (auto* id : ids) setLock (s, id, {}); }

    // One value of a step, as ticked items. `fallback` is what the value is
    // when the step does not store it.
    struct StepMenuBuilder
    {
        const GridStep& step;
        ApplyStep apply;

        void item (juce::PopupMenu& m, const juce::String& text, bool ticked, StepEdit edit, bool enabled = true) const
        {
            m.addItem (text, enabled, ticked, [a = apply, edit] { a (edit); });
        }
        void choices (juce::PopupMenu& m, const char* id, float fallback,
                      const std::vector<std::pair<juce::String, float>>& values, bool enabled = true) const
        {
            const float cur = lockValue (step, id).value_or (fallback);
            for (const auto& [text, v] : values)
                item (m, text, std::abs (cur - v) < 0.01f, [id, v] (GridStep& s) { setLock (s, id, v); }, enabled);
        }
    };

    juce::String noteName (const Act& act, int pitch)
    {
        if (act.mode == Mode::Drum)
            for (const auto& l : act.drum.lanes) if (l.midiNote == pitch) return l.name;
        return explain::pitchName (pitch);
    }

    // What there is to listen to: the drum lanes, or the pitches in use.
    std::vector<int> notesOf (const Act& act)
    {
        std::vector<int> v;
        if (act.mode == Mode::Drum)
            for (const auto& l : act.drum.lanes) v.push_back (l.midiNote);
        else
            for (int s = 0; s < actLength (act); ++s)
                for (const auto& n : act.steps[(size_t) s].notes) v.push_back (n.pitch);
        if (act.mode != Mode::Drum) std::sort (v.begin(), v.end(), std::greater<int>());
        std::vector<int> out;
        for (int n : v) if (std::find (out.begin(), out.end(), n) == out.end()) out.push_back (n);
        return out;
    }

    juce::String signedNumber (int n) { return (n > 0 ? "+" : "") + juce::String (n); }
}

void addListenItems (juce::PopupMenu& menu, const Act& act, const TrigCondition& current,
                     std::function<void (TrigCondition)> apply)
{
    for (const auto type : { TrigConditionType::Played, TrigConditionType::NotPlayed })
    {
        const bool mine = current.type == type;
        juce::PopupMenu sub;
        auto distances = [&] (int note)
        {
            juce::PopupMenu m;
            for (int back : { 1, 2, 3, 4, 8, 16 })
            {
                TrigCondition tc;
                tc.type = type; tc.ratioN = note; tc.ratioM = back;
                m.addItem (back == 1 ? juce::String ("On the step before") : "In the last " + juce::String (back) + " steps",
                           true, mine && current.ratioN == note && current.ratioM == back, [apply, tc] { apply (tc); });
            }
            return m;
        };
        sub.addSubMenu ("Any note", distances (-1), true, nullptr, mine && current.ratioN < 0);
        sub.addSeparator();
        for (int n : notesOf (act))
            sub.addSubMenu (noteName (act, n), distances (n), true, nullptr, mine && current.ratioN == n);
        menu.addSubMenu (type == TrigConditionType::Played ? "Only if a note played" : "Only if a note stayed silent",
                         sub, true, nullptr, mine);
    }
}

void addStepTimingItems (juce::PopupMenu& menu, const Act& act, int step, ApplyStep apply)
{
    const auto& st = act.steps[(size_t) juce::jlimit (0, 63, step)];
    const StepMenuBuilder b { st, apply };

    // Otherwise: what plays when the condition, or a note's own chance, fails.
    {
        const auto fx = readStepFx (st);
        juce::PopupMenu m;
        b.item (m, "Nothing", ! fx.hasElse, [] (GridStep& s) { clearLocks (s, { plock_id::elseVel, plock_id::elseDeg, plock_id::elsePitch }); });
        m.addSeparator();
        m.addSectionHeader ("The same note");
        for (const auto& [text, v] : { std::pair { "Softer", 0.6f }, { "Much softer", 0.3f }, { "Just as loud", 1.0f } })
            b.item (m, text, fx.hasElse && std::abs (fx.elseVel - v) < 0.01f, [v = v] (GridStep& s) { setLock (s, plock_id::elseVel, v); });
        m.addSectionHeader (act.mode == Mode::Drum ? "Another drum" : "Another note");
        if (act.mode == Mode::Drum)
            for (const auto& l : act.drum.lanes)
                b.item (m, l.name, fx.elsePitch == l.midiNote, [n = l.midiNote] (GridStep& s) { setLock (s, plock_id::elsePitch, (float) n); });
        else
            for (int d : { 7, 4, 2, 1, -1, -2, -4, -7 })
                b.item (m, signedNumber (d) + (std::abs (d) == 1 ? " scale step" : " scale steps"), fx.hasElse && fx.elseDeg == d,
                        [d] (GridStep& s) { setLock (s, plock_id::elseDeg, (float) d); });
        menu.addSubMenu ("Otherwise play", m, true, nullptr, fx.hasElse);
    }

    // Length and skipping. "Step" is a column of the grid as it is now.
    {
        juce::PopupMenu m;
        std::vector<std::pair<juce::String, float>> v { { "1 step", 1.0f } };
        for (int n = 2; n <= 8; ++n) v.push_back ({ juce::String (n) + " steps", (float) n });
        const int ticks = juce::roundToInt (lockValue (st, plock_id::ticks).value_or (1.0f));
        const int skip  = juce::roundToInt (lockValue (st, plock_id::skip).value_or (0.0f));
        b.choices (m, plock_id::ticks, 1.0f, v);
        menu.addSubMenu (ticks > 1 ? "This step lasts (" + juce::String (ticks) + " steps)" : juce::String ("This step lasts"), m, true, nullptr, ticks > 1);

        juce::PopupMenu k;
        b.choices (k, plock_id::skip, 0.0f, { { "Never", 0.0f }, { "Always (the loop gets shorter)", 1.0f },
                                              { "Every 2nd pass", 2.0f }, { "Every 3rd pass", 3.0f }, { "Every 4th pass", 4.0f },
                                              { "Every 6th pass", 6.0f }, { "Every 8th pass", 8.0f } });
        menu.addSubMenu ("Skip this step", k, true, nullptr, skip > 0);
    }
}

void addChordSubmenu (juce::PopupMenu& menu, const Act& act, int step, int root, ApplyStep apply)
{
    if (act.mode == Mode::Mono) menu.addItem ("Chord (in Poly mode)", false, false, nullptr);
    if (act.mode != Mode::Poly) return;

    const auto& st = act.steps[(size_t) juce::jlimit (0, 63, step)];
    const bool flats = usesFlats (act.key, act.scale);
    auto holds = [&] (const std::vector<int>& chord)
    { return std::all_of (chord.begin(), chord.end(), [&] (int p) { return noteIndexAt (st, p) >= 0; }); };

    struct Choice { juce::String text; std::vector<int> pitches; };
    std::vector<Choice> choices;
    auto offer = [&] (const juce::String& kind, std::vector<int> pitches)
    {
        for (int p : pitches) if (p < 0 || p > 127) return;
        for (const auto& c : choices) if (c.pitches == pitches) return;
        choices.push_back ({ kind + "  (" + nameChord (pitches, flats) + ")", std::move (pitches) });
    };
    // The chords of the scale, then the usual ones whatever the scale says.
    const int row = rowForPitch (act.scale, act.key, root, 0);
    int kind = 0;
    for (const char* name : { "Triad", "7th", "9th", "Sus2", "Sus4" })
    {
        std::vector<int> v;
        for (int off : chordAssistRowOffsets (kind++, 0, act.scale)) v.push_back (rawSemitoneForRow (act.scale, act.key, row + off, 0));
        if (v.front() == root) offer (name, v);
    }
    const size_t inKey = choices.size();
    struct Shape { const char* name; std::vector<int> tones; };
    for (const auto& sh : { Shape { "Major", { 0, 4, 7 } }, Shape { "Minor", { 0, 3, 7 } }, Shape { "Major 7th", { 0, 4, 7, 11 } },
                            Shape { "Minor 7th", { 0, 3, 7, 10 } }, Shape { "Dominant 7th", { 0, 4, 7, 10 } },
                            Shape { "Diminished", { 0, 3, 6 } }, Shape { "Augmented", { 0, 4, 8 } } })
    {
        std::vector<int> v;
        for (int t : sh.tones) v.push_back (root + t);
        offer (sh.name, v);
    }

    // The chords there now: not the ones that are only part of a bigger one.
    std::vector<bool> on;
    std::vector<int> tones;                       // what another choice replaces
    for (const auto& c : choices)
    {
        bool is = holds (c.pitches);
        for (const auto& o : choices)
            if (is && o.pitches.size() > c.pitches.size() && holds (o.pitches))
                is = ! std::includes (o.pitches.begin(), o.pitches.end(), c.pitches.begin(), c.pitches.end());
        on.push_back (is);
        if (is) for (int p : c.pitches) if (p != root) tones.push_back (p);
    }

    // Other notes on the step (a melody over the chords) stay.
    auto pick = [apply, root, tones] (std::vector<int> pitches)
    {
        return [apply, root, tones, pitches]
        {
            apply ([root, tones, pitches] (GridStep& s)
            {
                for (int p : tones) if (const int i = noteIndexAt (s, p); i >= 0) s.notes.erase (s.notes.begin() + i);
                const int at = noteIndexAt (s, root);
                const auto like = at >= 0 ? s.notes[(size_t) at] : freshNote (root, 0.8f);
                for (int p : pitches)
                    if (noteIndexAt (s, p) < 0) { s.notes.push_back (like); s.notes.back().pitch = p; }
            });
        };
    };
    juce::PopupMenu m;
    const bool any = std::find (on.begin(), on.end(), true) != on.end();
    if (noteIndexAt (st, root) >= 0) { m.addItem ("Just this note", true, ! any, pick ({ root })); m.addSeparator(); }
    m.addSectionHeader ("In the scale");
    for (size_t i = 0; i < choices.size(); ++i)
    {
        if (i == inKey) m.addSectionHeader ("Any");
        m.addItem (choices[i].text, true, on[i], pick (choices[i].pitches));
    }
    menu.addSubMenu ((any ? "Chord on " : "Add chord on ") + explain::pitchName (root), m, true, nullptr, any);
}

juce::PopupMenu buildStepMenu (const Act& act, int step, int notePitch, ApplyStep apply, int cellPitch)
{
    const auto& st = act.steps[(size_t) juce::jlimit (0, 63, step)];
    const StepMenuBuilder b { st, apply };
    const auto fx = readStepFx (st);
    const bool drum = act.mode == Mode::Drum, notes = ! st.notes.empty();
    const bool pitched = act.mode == Mode::Mono || act.mode == Mode::Poly;
    juce::PopupMenu menu;

    if (cellPitch >= 0) addChordSubmenu (menu, act, step, cellPitch, apply);

    // --- When it plays ---
    menu.addSectionHeader ("When");
    addTrigConditionSubmenu (menu, st.trig, [apply] (TrigCondition tc) { apply ([tc] (GridStep& s) { s.trig = tc; }); }, &act);
    addStepTimingItems (menu, act, step, apply);

    // --- How it plays ---
    menu.addSectionHeader ("How");
    {
        juce::PopupMenu m;
        // On a drum's hit: that drum alone. Elsewhere: the whole step.
        const bool own = drum && std::any_of (st.notes.begin(), st.notes.end(), [&] (const Note& n) { return n.pitch == notePitch; });
        int now = mostRepeats (act.mode, st);
        if (own) for (const auto& n : st.notes) if (n.pitch == notePitch) now = noteRepeats (act.mode, st, n);
        const int most = mostRepeats (act.mode, st);
        if (own) m.addSectionHeader (noteName (act, notePitch));
        for (int r : { 1, 2, 3, 4, 6, 8 })
            b.item (m, juce::String::fromUTF8 ("\xc3\x97") + juce::String (r), now == r,      // × = U+00D7
                    [r, p = own ? notePitch : -1] (GridStep& s) { setRepeats (s, p, r); });
        if (own && st.notes.size() > 1)
            b.item (m, "Every drum on this step: " + juce::String::fromUTF8 ("\xc3\x97") + juce::String (now), false,
                    [now] (GridStep& s) { setRepeats (s, -1, now); });
        m.addSeparator();
        m.addSectionHeader ("Shape");
        struct Shape { const char* name; int curve, fade, pitch; };
        for (const auto& sh : { Shape { "Even",                      0,    0,  0 },
                                Shape { "Speed up",                 70,    0,  0 },
                                Shape { "Slow down",               -70,    0,  0 },
                                Shape { "Fade out",                  0,  -80,  0 },
                                Shape { "Build up",                  0,   80,  0 },
                                Shape { "Climb",                     0,    0,  1 },
                                Shape { "Fall",                      0,    0, -1 },
                                Shape { "Bouncing ball (speed up, fade)",  80, -80, 0 },
                                Shape { "Riser (speed up, build, climb)",  70,  70, 1 } })
            b.item (m, sh.name, st.ratchetCurve == sh.curve && st.ratchetFade == sh.fade && st.ratchetPitch == sh.pitch,
                    [sh] (GridStep& s)
                    {
                        s.ratchetCurve = (juce::int8) sh.curve;
                        s.ratchetFade  = (juce::int8) sh.fade;
                        s.ratchetPitch = (juce::int8) sh.pitch;
                    }, most > 1);
        menu.addSubMenu ("Ratchet", m, true, nullptr, most > 1);
    }
    if (pitched || drum)
    {
        juce::PopupMenu m;
        b.item (m, "None", fx.orn == Ornament::None,
                [] (GridStep& s) { clearLocks (s, { plock_id::orn, plock_id::ornSize, plock_id::ornPitch }); });
        m.addSeparator();
        struct Orn { Ornament o; const char* name; bool drums; };
        for (const auto& o : { Orn { Ornament::Flam,  "Flam (a soft hit just before)",  true },
                               Orn { Ornament::Drag,  "Drag (two soft hits before)",    true },
                               Orn { Ornament::RunUp, "Run-up (three notes climbing in)", false },
                               Orn { Ornament::Trill, "Trill (with the note above)",    false },
                               Orn { Ornament::Turn,  "Turn (above, note, below, note)", false },
                               Orn { Ornament::Echo,  "Echo (three fading repeats)",    true },
                               Orn { Ornament::Bounce, "Bounce (a dropped ball, over several steps)", true } })
            if (pitched || o.drums)
                b.item (m, o.name, fx.orn == o.o, [k = o.o, drum, notePitch] (GridStep& s)
                {
                    const bool fresh = ! lockValue (s, plock_id::orn).has_value();
                    setLock (s, plock_id::orn, (float) (int) k);
                    if (fresh && drum && notePitch >= 0) setLock (s, plock_id::ornPitch, (float) notePitch);
                });
        m.addSeparator();
        m.addSectionHeader ("Size");
        if (fx.orn == Ornament::Bounce)
            b.choices (m, plock_id::ornSize, 0.5f, { { "2 steps", 0.0f }, { "4 steps", 0.25f }, { "6 steps", 0.5f }, { "8 steps", 0.75f }, { "16 steps", 1.0f } });
        else
        b.choices (m, plock_id::ornSize, 0.5f, { { "Tight", 0.0f }, { "Close", 0.25f }, { "Medium", 0.5f }, { "Wide", 0.75f }, { "Widest", 1.0f } },
                   fx.orn != Ornament::None);
        if (drum && fx.orn != Ornament::None)
        {
            m.addSeparator();
            if (notePitch >= 0)
                b.item (m, "Only " + noteName (act, notePitch), fx.ornPitch == notePitch,
                        [notePitch] (GridStep& s) { setLock (s, plock_id::ornPitch, (float) notePitch); });
            b.item (m, "Every drum on this step", fx.ornPitch < 0, [] (GridStep& s) { setLock (s, plock_id::ornPitch, {}); });
        }
        menu.addSubMenu ("Ornament", m, notes, nullptr, fx.orn != Ornament::None);
    }
    if (act.mode == Mode::Poly)
    {
        juce::PopupMenu m;
        const auto cur = lockValue (st, plock_id::strum);
        b.item (m, "None", ! cur.has_value(), [] (GridStep& s) { setLock (s, plock_id::strum, {}); });
        m.addSeparator();
        b.choices (m, plock_id::strum, 0.0f, strumChoices());
        menu.addSubMenu ("Strum", m, true, nullptr, cur.has_value());
    }
    if (pitched || drum)
    {
        juce::PopupMenu m, vel;
        const bool on = fx.accumulates();
        b.item (m, "Off", ! on, [] (GridStep& s) { clearLocks (s, { plock_id::accDeg, plock_id::accVel, plock_id::accLimit, plock_id::accMode }); });
        m.addSeparator();
        if (pitched)
        {
            juce::PopupMenu deg;
            std::vector<std::pair<juce::String, float>> v;
            for (int d : { 7, 5, 4, 3, 2, 1, 0, -1, -2, -3, -4, -5, -7 })
                v.push_back ({ d == 0 ? juce::String ("Stays") : signedNumber (d) + (std::abs (d) == 1 ? " scale step" : " scale steps"), (float) d });
            b.choices (deg, plock_id::accDeg, 0.0f, v);
            m.addSubMenu ("Pitch, each time it plays", deg, true, nullptr, fx.accDeg != 0);
        }
        {
            std::vector<std::pair<juce::String, float>> v;
            for (int d : { 30, 20, 10, 5, 0, -5, -10, -20, -30 }) v.push_back ({ d == 0 ? juce::String ("Stays") : signedNumber (d) + "%", d / 100.0f });
            b.choices (vel, plock_id::accVel, 0.0f, v);
            m.addSubMenu ("Velocity, each time it plays", vel, true, nullptr, fx.accVel != 0.0f);
        }
        {
            juce::PopupMenu lim;
            std::vector<std::pair<juce::String, float>> v;
            for (int n : { 1, 2, 3, 4, 5, 6, 7, 8, 12, 16 }) v.push_back ({ n == 1 ? juce::String ("once") : juce::String (n) + " times", (float) n });
            b.choices (lim, plock_id::accLimit, 4.0f, v);
            m.addSubMenu ("Builds up " + (fx.accLimit == 1 ? juce::String ("once") : juce::String (fx.accLimit) + " times"), lim, on);
        }
        m.addSectionHeader ("Then");
        b.choices (m, plock_id::accMode, 0.0f, { { "Starts again", 0.0f }, { "Comes back down", 1.0f }, { "Stays there", 2.0f } }, on);
        menu.addSubMenu ("Build up", m, notes, nullptr, on);
    }
    if (pitched || drum)
    {
        juce::PopupMenu m, dest, amt;
        const bool on = fx.shape != NoteShape::None;
        b.item (m, "None", ! on, [] (GridStep& s) { clearLocks (s, { plock_id::shape, plock_id::shapeDest, plock_id::shapeAmt }); });
        m.addSeparator();
        for (const auto& [k, name] : { std::pair { NoteShape::Swell, "Swell (up and back)" }, { NoteShape::Rise, "Rise" }, { NoteShape::Fall, "Fall" },
                                       { NoteShape::Scoop, "Scoop (slides in from below)" }, { NoteShape::Vibrato, "Vibrato" } })
            b.item (m, name, fx.shape == k, [k = k] (GridStep& s) { setLock (s, plock_id::shape, (float) (int) k); });
        m.addSeparator();
        std::vector<std::pair<juce::String, float>> v { { "Pitch bend", (float) kShapeBend }, { "Aftertouch", (float) kShapePressure } };
        for (const auto& [cc, name] : { std::pair { 1, "Mod wheel" }, { 2, "Breath" }, { 11, "Expression" }, { 71, "Resonance" }, { 74, "Cutoff" } })
            v.push_back ({ juce::String (name) + " (CC " + juce::String (cc) + ")", (float) (kShapeCc + cc) });
        b.choices (dest, plock_id::shapeDest, (float) kShapeBend, v);
        {
            juce::PopupMenu all;
            for (int g = 0; g < 120; g += 20)
            {
                juce::PopupMenu part;
                v.clear();
                for (int cc = g; cc < g + 20; ++cc) v.push_back ({ "CC " + juce::String (cc), (float) (kShapeCc + cc) });
                b.choices (part, plock_id::shapeDest, (float) kShapeBend, v);
                all.addSubMenu (juce::String (g) + "-" + juce::String (g + 19), part);
            }
            dest.addSubMenu ("Any controller", all);
        }
        m.addSubMenu ("Moves", dest, on);
        v.clear();
        for (int p : { 100, 75, 50, 25, 10, -10, -25, -50, -75, -100 }) v.push_back ({ juce::String (p) + "%" + (p == -100 ? " (upside down)" : ""), p / 100.0f });
        b.choices (amt, plock_id::shapeAmt, 1.0f, v);
        m.addSubMenu ("How far", amt, on);
        menu.addSubMenu ("Shape over the note", m, notes, nullptr, on);
    }
    if (pitched)
    {
        // Pitches normally walk along with the rhythm; this step can send them
        // somewhere else, and everything after it follows on from there.
        juce::PopupMenu m;
        const int cur = juce::roundToInt (lockValue (st, plock_id::move).value_or (0.0f));
        b.choices (m, plock_id::move, 0.0f, { { "The next note", (float) (int) PitchMove::Next }, { "The same note again", (float) (int) PitchMove::Repeat },
                                              { "Back one note", (float) (int) PitchMove::Back }, { "Skip two notes", (float) (int) PitchMove::SkipTwo },
                                              { "Back to the first note", (float) (int) PitchMove::Restart } });
        menu.addSubMenu ("Note order: play", m, notes, nullptr, cur != 0);
    }
    if (! drum)
    {
        juce::PopupMenu m;
        const int now = notes ? juce::jmax (1, st.notes.front().lengthSteps) : 1;
        for (int L : { 1, 2, 3, 4, 6, 8, 12, 16 })
            b.item (m, juce::String (L) + (L == 1 ? " step" : " steps"), now == L,
                    [L] (GridStep& s) { for (auto& n : s.notes) n.lengthSteps = L; });
        menu.addSubMenu ("Note length", m, notes);
    }
    if (act.mode == Mode::Mono)
    {
        bool slide = false;
        for (const auto& n : st.notes) slide = slide || n.slide;
        b.item (menu, "Slide into the next note", slide, [slide] (GridStep& s) { for (auto& n : s.notes) n.slide = ! slide; }, notes);
    }
    addLockSubmenu (menu, "Lock a setting", st.pLocks,
                    [apply] (std::vector<PLock> locks) { apply ([locks] (GridStep& s) { s.pLocks = locks; }); }, true);

    menu.addSeparator();
    b.item (menu, "Muted", st.muted, [on = ! st.muted] (GridStep& s) { s.muted = on; });
    b.item (menu, "Clear step", false, [] (GridStep& s) { s = GridStep{}; });
    return menu;
}

void showStepMenu (juce::Component* parent, const Act& act, int step, int notePitch,
                   ApplyStep apply, juce::Rectangle<int> anchorScreenArea, int cellPitch)
{
    auto menu = buildStepMenu (act, step, notePitch, apply, cellPitch);
    auto opts = juce::PopupMenu::Options().withTargetComponent (parent);
    if (! anchorScreenArea.isEmpty()) opts = opts.withTargetScreenArea (anchorScreenArea);
    menu.showMenuAsync (opts);
}

juce::StringArray drumNames (const Project& p, int act)
{
    juce::StringArray names;
    const Act* a = nullptr;
    if (act >= 0 && act < 16) { if (p.acts[(size_t) act].mode == Mode::Drum) a = &p.acts[(size_t) act]; }
    else
        for (const auto& x : p.acts)
        {
            if (a != nullptr || x.mode != Mode::Drum) continue;
            for (const auto& s : x.steps) if (! s.notes.empty()) { a = &x; break; }
        }
    if (a != nullptr) for (const auto& l : a->drum.lanes) names.add (l.name);
    return names;
}

juce::String followText (const CellFollow& f)
{
    auto to = [] (int t) { return t == kFollowAny ? juce::String ("any other cell") : t == kFollowOn ? juce::String ("the next cell")
                                                                                    : "cell " + juce::String (t + 1); };
    juce::String s = f.plays > 1 ? "Plays " + juce::String ((int) f.plays) + " times, then goes to " : juce::String ("Goes to ");
    s << to (f.then);
    if (f.oneIn > 0) s << ", or one time in " << (int) f.oneIn << " to " << to (f.orElse);
    return s;
}

juce::String followSummary (const CellFollow& f)
{
    juce::String s;
    if (f.plays > 1) s << "x" << (int) f.plays;
    auto to = [] (int t) { return t == kFollowAny ? juce::String ("?") : t == kFollowOn ? juce::String ("+") : juce::String (t + 1); };
    if (f.then != kFollowOn || f.oneIn > 0)
    {
        s << ">" << to (f.then);
        if (f.oneIn > 0) s << "/" << to (f.orElse);
    }
    return s;
}

namespace
{
    // Where a Block cell can lead: on, anywhere, or a cell of the Block.
    void addGoTo (juce::PopupMenu& m, const Block& b, int cell, int current, bool ticked, std::function<void (int)> pick)
    {
        m.addItem ("The next cell", true, ticked && current == kFollowOn, [pick] { pick (kFollowOn); });
        m.addItem ("Any other cell", b.length > 1, ticked && current == kFollowAny, [pick] { pick (kFollowAny); });
        m.addSeparator();
        for (int i = 0; i < juce::jlimit (1, 64, b.length); ++i)
        {
            const int a = b.cells[(size_t) i].actIndex;
            juce::String t = "Cell " + juce::String (i + 1);
            if (a >= 0) t << ": Act " << juce::String::charToString ((juce::juce_wchar) ('A' + a));
            if (i == cell) t << " (this one)";
            m.addItem (t, true, ticked && current == i, [pick, i] { pick (i); });
        }
    }
}

juce::PopupMenu buildBlockCellMenu (const Project& project, int block, int cellIndex, ApplyBlockCell apply, std::function<void()> remove)
{
    const auto& b    = project.blocks[(size_t) block];
    const auto& cell = b.cells[(size_t) cellIndex];
    juce::PopupMenu menu;

    juce::PopupMenu stamp;
    auto act = [apply] (int i) { return [apply, i] { apply ([i] (BlockCell& c) { c.actIndex = i; }); }; };
    stamp.addItem (juce::String::fromUTF8 ("\xe2\x80\x94 (carry forward)"), true, cell.actIndex == kBlockCellEmpty, act (kBlockCellEmpty));
    stamp.addItem ("Blank (silence)", true, cell.actIndex == kBlockCellBlank, act (kBlockCellBlank));
    stamp.addSeparator();
    for (int i = 0; i < 16; ++i)
        stamp.addItem (juce::String::charToString ((juce::juce_wchar) ('A' + i)), true, cell.actIndex == i, act (i));
    menu.addSubMenu ("Stamp Act", stamp);

    // What happens next (BlockWalk.h).
    {
        const auto& f = cell.follow;
        juce::PopupMenu next, times, then, instead;
        for (int n : { 1, 2, 3, 4, 5, 6, 7, 8, 12, 16 })
            times.addItem (n == 1 ? juce::String ("Once") : juce::String (n) + " times", true, f.plays == n,
                           [apply, n] { apply ([n] (BlockCell& c) { c.follow.plays = (juce::int8) n; }); });
        next.addSubMenu ("Play it" + (f.plays > 1 ? " (" + juce::String ((int) f.plays) + " times)" : juce::String()), times, true, nullptr, f.plays > 1);
        addGoTo (then, b, cellIndex, f.then, true,
                 [apply] (int to) { apply ([to] (BlockCell& c) { c.follow.then = (juce::int8) to; }); });
        next.addSubMenu ("Then go to", then, true, nullptr, f.then != kFollowOn);
        instead.addItem ("Never", true, f.oneIn == 0, [apply] { apply ([] (BlockCell& c) { c.follow.oneIn = 0; }); });
        for (int n : { 2, 3, 4, 6, 8 })
        {
            juce::PopupMenu to;
            addGoTo (to, b, cellIndex, f.orElse, f.oneIn == n, [apply, n] (int t)
            { apply ([n, t] (BlockCell& c) { c.follow.oneIn = (juce::int8) n; c.follow.orElse = (juce::int8) t; }); });
            instead.addSubMenu ("One time in " + juce::String (n), to, true, nullptr, f.oneIn == n);
        }
        next.addSubMenu ("But sometimes to", instead, true, nullptr, f.oneIn > 0);
        next.addSeparator();
        next.addItem ("Just go on", followActive (f), false, [apply] { apply ([] (BlockCell& c) { c.follow = {}; }); });
        menu.addSubMenu ("What happens next", next, true, nullptr, followActive (f));
    }

    addTrigConditionSubmenu (menu, cell.trig, [apply] (TrigCondition tc) { apply ([tc] (BlockCell& c) { c.trig = tc; }); });

    juce::PopupMenu retrig;
    auto re = [&] (const char* text, std::optional<bool> v)
    { retrig.addItem (text, true, cell.retriggerOverride == v, [apply, v] { apply ([v] (BlockCell& c) { c.retriggerOverride = v; }); }); };
    re ("Default (on)", {}); re ("Force retrigger", true); re ("Free-run (no retrigger)", false);
    menu.addSubMenu ("Retrigger", retrig);

    addLockSubmenu (menu, "Change while this cell plays", cell.pLocks,
                    [apply] (std::vector<PLock> locks) { apply ([locks] (BlockCell& c) { c.pLocks = locks; }); },
                    false, drumNames (project, cell.actIndex));

    menu.addSeparator();
    menu.addItem ("Clear cell", std::move (remove));
    return menu;
}

} // namespace gridtheory
