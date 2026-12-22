// ContextMenus.cpp

#include "ContextMenus.h"
#include "../SeqHelpers.h"

namespace gridtheory
{

void addTrigConditionSubmenu (juce::PopupMenu& parent,
                              TrigCondition* target,
                              StateLockType* lock,
                              std::function<void()> onChange)
{
    // Same grammar as the grid's condition strip, so every layer (Act step,
    // Block cell, Song cell) offers identical conditions.
    juce::PopupMenu sub;
    addTrigConditionItems (sub, *target, [target, lock, onChange] (TrigCondition tc)
    {
        { ScopedStateLock sl (*lock); *target = tc; }
        onChange();
    });
    parent.addSubMenu ("Trig condition", sub);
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
            g.setFont (juce::FontOptions (11.0f));
            for (int row = 0; row < 2; ++row)
            {
                const int y = kPad + row * (kCell + kPad);
                g.setColour (text.withAlpha (0.7f));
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

    TrigCondition makeRecurrence (int length, int mask)
    {
        TrigCondition tc;
        tc.type = TrigConditionType::Recurrence;
        tc.ratioM = length;
        tc.ratioN = mask;
        return tc;
    }
}

void addTrigConditionItems (juce::PopupMenu& menu,
                            const TrigCondition& current,
                            std::function<void (TrigCondition)> apply)
{
    const auto type = current.type;
    auto make = [] (TrigConditionType t, int n = 1, int m = 1, float pct = 100.0f)
    {
        TrigCondition tc;
        tc.type = t; tc.ratioN = n; tc.ratioM = m; tc.percent = pct;
        return tc;
    };

    menu.addItem ("Always (none)", true, type == TrigConditionType::None,
                  [apply, tc = make (TrigConditionType::None)] { apply (tc); });
    menu.addSeparator();

    // Ratio N:M fires on the first N of every M passes. Every N:M up to 8,
    // one submenu per cycle length, with the common ones up front.
    juce::PopupMenu ratios;
    for (auto [n, m] : { std::pair { 1, 2 }, { 1, 4 }, { 3, 4 }, { 1, 8 } })
        ratios.addItem (juce::String (n) + ":" + juce::String (m), true,
                        type == TrigConditionType::Ratio && current.ratioN == n && current.ratioM == m,
                        [apply, tc = make (TrigConditionType::Ratio, n, m)] { apply (tc); });
    ratios.addSeparator();
    for (int m = 2; m <= 8; ++m)
    {
        juce::PopupMenu ofM;
        for (int n = 1; n <= m; ++n)
            ofM.addItem (juce::String (n) + ":" + juce::String (m)
                           + (n == 1 ? juce::String ("   (pass 1 of every ")
                                     : "   (passes 1-" + juce::String (n) + " of every ")
                           + juce::String (m) + ")",
                         true,
                         type == TrigConditionType::Ratio && current.ratioN == n && current.ratioM == m,
                         [apply, tc = make (TrigConditionType::Ratio, n, m)] { apply (tc); });
        ratios.addSubMenu ("Every " + juce::String (m) + " passes", ofM, true, nullptr,
                           type == TrigConditionType::Ratio && current.ratioM == m);
    }
    menu.addSubMenu ("Ratio", ratios, true, nullptr, type == TrigConditionType::Ratio);

    // Recurrence: tick any passes of a 1..8 pass cycle. Ratio only reaches
    // "the first N of every M"; this reaches "only the last of 4", "2 and 4
    // of 8" and every other shape.
    juce::PopupMenu recur;
    recur.addCustomItem (1, std::make_unique<RecurrenceEditor> (current, apply), nullptr,
                         "Recurrence editor");
    recur.addSeparator();
    struct Preset { const char* name; int len, mask; };
    for (auto pr : { Preset { "Last of 2",       2, 0b10 },
                     Preset { "Last of 4",       4, 0b1000 },
                     Preset { "Last of 8",       8, 0b10000000 },
                     Preset { "2nd of 4",        4, 0b0010 },
                     Preset { "3rd of 4",        4, 0b0100 },
                     Preset { "2nd & 3rd of 4",  4, 0b0110 } })
    {
        const bool sel = type == TrigConditionType::Recurrence
                      && current.ratioM == pr.len && current.ratioN == pr.mask;
        recur.addItem (pr.name, true, sel,
                       [apply, tc = makeRecurrence (pr.len, pr.mask)] { apply (tc); });
    }
    menu.addSubMenu ("Recurrence (pick passes)", recur, true, nullptr,
                     type == TrigConditionType::Recurrence);

    juce::PopupMenu percents;
    for (int p : { 10, 25, 33, 50, 66, 75, 90 })
    {
        const bool sel = type == TrigConditionType::Percent
                      && std::abs (current.percent - (float) p) < 0.1f;
        percents.addItem (juce::String (p) + "%", true, sel,
                          [apply, tc = make (TrigConditionType::Percent, 1, 1, (float) p)] { apply (tc); });
    }
    menu.addSubMenu ("Chance", percents, true, nullptr, type == TrigConditionType::Percent);

    menu.addItem ("PRE   (only if it fired last time)", true, type == TrigConditionType::Prev,
                  [apply, tc = make (TrigConditionType::Prev)] { apply (tc); });
    menu.addItem ("!PRE  (only if it did not fire last time)", true, type == TrigConditionType::NotPrev,
                  [apply, tc = make (TrigConditionType::NotPrev)] { apply (tc); });
    menu.addItem ("ONCE  (once per transport run)", true, type == TrigConditionType::Once,
                  [apply, tc = make (TrigConditionType::Once)] { apply (tc); });
    menu.addSeparator();
    menu.addItem ("1ST   (first pass after the Act starts)", true, type == TrigConditionType::First,
                  [apply, tc = make (TrigConditionType::First)] { apply (tc); });
    menu.addItem ("!1ST  (every pass except the first)", true, type == TrigConditionType::NotFirst,
                  [apply, tc = make (TrigConditionType::NotFirst)] { apply (tc); });
    menu.addSeparator();
    menu.addItem ("FILL  (only while Fill is on)", true, type == TrigConditionType::Fill,
                  [apply, tc = make (TrigConditionType::Fill)] { apply (tc); });
    menu.addItem ("!FILL (only while Fill is off)", true, type == TrigConditionType::NotFill,
                  [apply, tc = make (TrigConditionType::NotFill)] { apply (tc); });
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
    }
    return {};
}

void addLockSubmenu (juce::PopupMenu& parent, const juce::String& title,
                     const std::vector<PLock>& current,
                     std::function<void (std::vector<PLock>)> apply)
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
    menu.addSeparator();
    menu.addItem ("Clear all", ! current.empty(), false, [apply] { apply ({}); });

    parent.addSubMenu (title + (current.empty() ? juce::String() : " (" + juce::String ((int) current.size()) + ")"),
                       menu, true, nullptr, ! current.empty());
}

juce::String lockSummary (const std::vector<PLock>& locks)
{
    if (locks.empty()) return {};
    const auto r = resolvePLocks (locks);
    auto num = [] (int n) { return (n > 0 ? "+" : "") + juce::String (n); };
    if (r.transposeDegrees != 0) return num (r.transposeDegrees);
    if (r.transposeSemis != 0)
        return r.transposeSemis % 12 == 0 ? num (r.transposeSemis / 12) + "o" : num (r.transposeSemis) + "s";
    return "*";
}

void showStepMenu (juce::Component* parent,
                   GridStep* step,
                   StateLockType* lock,
                   std::function<void()> onChange,
                   juce::Rectangle<int> anchorScreenArea)
{
    juce::PopupMenu menu;

    addTrigConditionSubmenu (menu, &step->trig, lock, onChange);

    juce::PopupMenu ratchets;
    int ratchetVals[] = { 1, 2, 3, 4, 6, 8 };
    for (int r : ratchetVals)
    {
        ratchets.addItem (juce::String::fromUTF8 ("\xc3\x97") + juce::String (r), true,  // × = U+00D7
                          step->ratchetCount == r,
                          [step, r, lock, onChange] {
                              { ScopedStateLock sl (*lock); step->ratchetCount = r; if (r == 1) step->ratchetSpan = 1; }
                              onChange();
                          });
    }
    ratchets.addSeparator();
    ratchets.addSectionHeader ("Shape");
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
        ratchets.addItem (sh.name, step->ratchetCount > 1,
                          step->ratchetCurve == sh.curve && step->ratchetFade == sh.fade
                              && step->ratchetPitch == sh.pitch,
                          [step, sh, lock, onChange]
                          {
                              {
                                  ScopedStateLock sl (*lock);
                                  step->ratchetCurve = (juce::int8) sh.curve;
                                  step->ratchetFade  = (juce::int8) sh.fade;
                                  step->ratchetPitch = (juce::int8) sh.pitch;
                              }
                              onChange();
                          });
    menu.addSubMenu ("Ratchet", ratchets);

    // Note length — sets lengthSteps on ALL notes on this step. A step can
    // contain multiple simultaneous notes (Poly/Chord/Drum), and the common
    // case is treating them as a single polyphonic voice, so one length
    // applies to all of them.
    juce::PopupMenu lengths;
    // Which length values to show? Reflect the current state of the first note
    // if any, so the checked item actually matches what's in the step.
    int currentLen = step->notes.empty() ? 1 : juce::jmax (1, step->notes.front().lengthSteps);
    for (int L : { 1, 2, 3, 4, 6, 8, 12, 16 })
    {
        lengths.addItem (juce::String (L) + " step" + (L == 1 ? "" : "s"),
                         ! step->notes.empty(),
                         currentLen == L,
                         [step, L, lock, onChange]
                         {
                             {
                                 ScopedStateLock sl (*lock);
                                 for (auto& n : step->notes)
                                     n.lengthSteps = L;
                             }
                             onChange();
                         });
    }
    menu.addSubMenu ("Note length", lengths, ! step->notes.empty());

    menu.addItem ("Muted", true, step->muted, [step, lock, onChange] {
        { ScopedStateLock sl (*lock); step->muted = ! step->muted; }
        onChange();
    });

    // Slide / legato — only relevant in Mono mode, but we expose it here
    // because the step menu has no mode context. If a synth isn't in mono/
    // legato it just hears overlapping notes; harmless.
    bool anySlide = false;
    for (const auto& n : step->notes)
        if (n.slide) { anySlide = true; break; }
    menu.addItem ("Slide (Mono legato)", ! step->notes.empty(), anySlide,
        [step, lock, onChange, anySlide] {
            {
                ScopedStateLock sl (*lock);
                for (auto& n : step->notes) n.slide = ! anySlide;
            }
            onChange();
        });

    // P-lock submenu: per-step parameter overrides.
    menu.addSeparator();
    addLockSubmenu (menu, "P-locks", step->pLocks,
                    [step, lock, onChange] (std::vector<PLock> locks)
                    {
                        { ScopedStateLock sl (*lock); std::swap (step->pLocks, locks); }
                        onChange();
                    });

    menu.addSeparator();

    menu.addItem ("Clear step", [step, lock, onChange] {
        { ScopedStateLock sl (*lock); *step = GridStep{}; }
        onChange();
    });

    auto opts = juce::PopupMenu::Options().withTargetComponent (parent);
    if (! anchorScreenArea.isEmpty())
        opts = opts.withTargetScreenArea (anchorScreenArea);
    menu.showMenuAsync (opts);
}

void showBlockCellMenu (juce::Component* parent,
                        BlockCell* cell,
                        int preferredActIndex,
                        StateLockType* lock,
                        std::function<void()> onChange,
                        juce::Rectangle<int> anchorScreenArea)
{
    juce::PopupMenu menu;

    juce::PopupMenu stamp;
    stamp.addItem (juce::String::fromUTF8 ("\xe2\x80\x94 (carry forward)"), true,  // — = U+2014
                   cell->actIndex == kBlockCellEmpty,
                   [cell, lock, onChange] {
                       { ScopedStateLock sl (*lock); cell->actIndex = kBlockCellEmpty; }
                       onChange();
                   });
    stamp.addItem ("Blank (silence)", true,
                   cell->actIndex == kBlockCellBlank,
                   [cell, lock, onChange] {
                       { ScopedStateLock sl (*lock); cell->actIndex = kBlockCellBlank; }
                       onChange();
                   });
    stamp.addSeparator();
    for (int i = 0; i < 16; ++i)
    {
        char c = (char) ('A' + i);
        stamp.addItem (juce::String::charToString ((juce_wchar) c), true,
                       cell->actIndex == i,
                       [cell, i, lock, onChange] {
                           { ScopedStateLock sl (*lock); cell->actIndex = i; }
                           onChange();
                       });
    }
    juce::ignoreUnused (preferredActIndex);
    menu.addSubMenu ("Stamp Act", stamp);

    addTrigConditionSubmenu (menu, &cell->trig, lock, onChange);

    juce::PopupMenu retrig;
    retrig.addItem ("Default (on)", true, ! cell->retriggerOverride.has_value(),
                    [cell, lock, onChange] {
                        { ScopedStateLock sl (*lock); cell->retriggerOverride.reset(); }
                        onChange();
                    });
    retrig.addItem ("Force retrigger", true,
                    cell->retriggerOverride.has_value() && *cell->retriggerOverride,
                    [cell, lock, onChange] {
                        { ScopedStateLock sl (*lock); cell->retriggerOverride = true; }
                        onChange();
                    });
    retrig.addItem ("Free-run (no retrigger)", true,
                    cell->retriggerOverride.has_value() && ! *cell->retriggerOverride,
                    [cell, lock, onChange] {
                        { ScopedStateLock sl (*lock); cell->retriggerOverride = false; }
                        onChange();
                    });
    menu.addSubMenu ("Retrigger", retrig);

    addLockSubmenu (menu, "Change while this cell plays", cell->pLocks,
                    [cell, lock, onChange] (std::vector<PLock> locks)
                    {
                        { ScopedStateLock sl (*lock); std::swap (cell->pLocks, locks); }
                        onChange();
                    });

    menu.addSeparator();

    menu.addItem ("Clear cell", [cell, lock, onChange] {
        { ScopedStateLock sl (*lock); *cell = BlockCell{}; }
        onChange();
    });

    auto opts = juce::PopupMenu::Options().withTargetComponent (parent);
    if (! anchorScreenArea.isEmpty())
        opts = opts.withTargetScreenArea (anchorScreenArea);
    menu.showMenuAsync (opts);
}

} // namespace gridtheory
