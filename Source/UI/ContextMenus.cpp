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
    juce::PopupMenu sub;
    auto currentType = target->type;

    sub.addItem ("None", true, currentType == TrigConditionType::None,
                 [target, lock, onChange] {
                     { ScopedStateLock sl (*lock); target->type = TrigConditionType::None; }
                     onChange();
                 });

    juce::PopupMenu ratios;
    struct RatioPreset { int n, m; const char* label; };
    static constexpr RatioPreset presets[] = {
        { 1, 2, "1:2" }, { 2, 2, "2:2" }, { 1, 3, "1:3" }, { 2, 3, "2:3" }, { 3, 3, "3:3" },
        { 1, 4, "1:4" }, { 3, 4, "3:4" }, { 1, 5, "1:5" }, { 2, 5, "2:5" }, { 4, 5, "4:5" }
    };
    for (const auto& r : presets)
    {
        bool sel = currentType == TrigConditionType::Ratio
                && target->ratioN == r.n && target->ratioM == r.m;
        ratios.addItem (r.label, true, sel, [target, r, lock, onChange] {
            { ScopedStateLock sl (*lock);
              target->type = TrigConditionType::Ratio;
              target->ratioN = r.n; target->ratioM = r.m; }
            onChange();
        });
    }
    sub.addSubMenu ("Ratio", ratios);

    juce::PopupMenu percents;
    int pctValues[] = { 10, 25, 33, 50, 66, 75, 90 };
    for (int p : pctValues)
    {
        bool sel = currentType == TrigConditionType::Percent
                && std::abs (target->percent - (float) p) < 0.1f;
        percents.addItem (juce::String (p) + "%", true, sel, [target, p, lock, onChange] {
            { ScopedStateLock sl (*lock);
              target->type = TrigConditionType::Percent;
              target->percent = (float) p; }
            onChange();
        });
    }
    sub.addSubMenu ("Probability %", percents);

    sub.addItem ("PREV", true, currentType == TrigConditionType::Prev,
                 [target, lock, onChange] {
                     { ScopedStateLock sl (*lock); target->type = TrigConditionType::Prev; }
                     onChange();
                 });
    sub.addItem ("!PREV", true, currentType == TrigConditionType::NotPrev,
                 [target, lock, onChange] {
                     { ScopedStateLock sl (*lock); target->type = TrigConditionType::NotPrev; }
                     onChange();
                 });
    sub.addItem ("ONCE", true, currentType == TrigConditionType::Once,
                 [target, lock, onChange] {
                     { ScopedStateLock sl (*lock); target->type = TrigConditionType::Once; }
                     onChange();
                 });

    parent.addSubMenu ("Trig condition", sub);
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

    juce::PopupMenu ratios;
    struct RatioPreset { int n, m; };
    static constexpr RatioPreset presets[] = {
        { 1, 2 }, { 2, 2 }, { 1, 3 }, { 2, 3 }, { 3, 3 },
        { 1, 4 }, { 2, 4 }, { 3, 4 }, { 4, 4 }, { 1, 5 }, { 2, 5 }, { 4, 5 }
    };
    for (const auto& r : presets)
    {
        const bool sel = type == TrigConditionType::Ratio
                      && current.ratioN == r.n && current.ratioM == r.m;
        ratios.addItem (juce::String (r.n) + ":" + juce::String (r.m)
                          + "   (pass " + juce::String (r.n) + " of every " + juce::String (r.m) + ")",
                        true, sel,
                        [apply, tc = make (TrigConditionType::Ratio, r.n, r.m)] { apply (tc); });
    }
    menu.addSubMenu ("Ratio", ratios, true, nullptr, type == TrigConditionType::Ratio);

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
    menu.addItem ("ONCE  (first pass only)", true, type == TrigConditionType::Once,
                  [apply, tc = make (TrigConditionType::Once)] { apply (tc); });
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
        case TrigConditionType::Once:    return compact ? "1st" : "ONCE";
    }
    return {};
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
                              { ScopedStateLock sl (*lock); step->ratchetCount = r; }
                              onChange();
                          });
    }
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

    // P-lock submenu — per-step parameter overrides. Values beyond the presets
    // can be set by clearing a lock and using the PLock API directly later.
    menu.addSeparator();
    {
        auto setPLock = [step, lock, onChange] (juce::String id, float value) {
            {
                ScopedStateLock sl (*lock);
                // Replace any existing lock with the same paramID, else add.
                bool found = false;
                for (auto& pl : step->pLocks)
                    if (pl.paramID == id) { pl.value = value; found = true; break; }
                if (! found) step->pLocks.push_back (PLock{ id, value });
            }
            onChange();
        };
        auto clearPLock = [step, lock, onChange] (juce::String id) {
            {
                ScopedStateLock sl (*lock);
                step->pLocks.erase (
                    std::remove_if (step->pLocks.begin(), step->pLocks.end(),
                                    [&] (const PLock& pl) { return pl.paramID == id; }),
                    step->pLocks.end());
            }
            onChange();
        };
        auto currentPLock = [step] (const juce::String& id) -> float {
            for (const auto& pl : step->pLocks)
                if (pl.paramID == id) return pl.value;
            return std::numeric_limits<float>::quiet_NaN();   // signal "unset"
        };
        auto pLockIsSet = [currentPLock] (const juce::String& id) {
            return ! std::isnan (currentPLock (id));
        };

        juce::PopupMenu plockMenu;

        juce::PopupMenu vel;
        float curVel = currentPLock (plock_id::velocity);
        vel.addItem ("(unlocked)", true, std::isnan (curVel),
                     [clearPLock] { clearPLock (plock_id::velocity); });
        vel.addSeparator();
        for (int p : { 10, 25, 40, 55, 70, 85, 100 })
        {
            float v = p / 100.0f;
            vel.addItem (juce::String (p) + "%", true,
                         ! std::isnan (curVel) && std::abs (curVel - v) < 0.01f,
                         [setPLock, v] { setPLock (plock_id::velocity, v); });
        }
        plockMenu.addSubMenu ("Velocity", vel);

        juce::PopupMenu gate;
        float curGate = currentPLock (plock_id::gate);
        gate.addItem ("(unlocked)", true, std::isnan (curGate),
                      [clearPLock] { clearPLock (plock_id::gate); });
        gate.addSeparator();
        for (int p : { 10, 25, 50, 75, 95 })
        {
            float v = p / 100.0f;
            gate.addItem (juce::String (p) + "%", true,
                          ! std::isnan (curGate) && std::abs (curGate - v) < 0.01f,
                          [setPLock, v] { setPLock (plock_id::gate, v); });
        }
        plockMenu.addSubMenu ("Gate", gate);

        juce::PopupMenu tr;
        float curTr = currentPLock (plock_id::transpose);
        tr.addItem ("(unlocked)", true, std::isnan (curTr),
                    [clearPLock] { clearPLock (plock_id::transpose); });
        tr.addSeparator();
        for (int s : { -12, -7, -5, -2, -1, 1, 2, 5, 7, 12 })
        {
            juce::String label = (s > 0 ? "+" : "") + juce::String (s) + " semi";
            tr.addItem (label, true,
                        ! std::isnan (curTr) && (int) std::round (curTr) == s,
                        [setPLock, s] { setPLock (plock_id::transpose, (float) s); });
        }
        plockMenu.addSubMenu ("Transpose", tr);

        juce::PopupMenu rat;
        float curRat = currentPLock (plock_id::ratchet);
        rat.addItem ("(unlocked)", true, std::isnan (curRat),
                     [clearPLock] { clearPLock (plock_id::ratchet); });
        rat.addSeparator();
        for (int r : { 1, 2, 3, 4, 6, 8 })
        {
            rat.addItem (juce::String::fromUTF8 ("\xc3\x97") + juce::String (r), true,
                         ! std::isnan (curRat) && (int) std::round (curRat) == r,
                         [setPLock, r] { setPLock (plock_id::ratchet, (float) r); });
        }
        plockMenu.addSubMenu ("Ratchet override", rat);

        plockMenu.addSeparator();
        plockMenu.addItem ("Clear all P-locks", ! step->pLocks.empty(), false,
                           [step, lock, onChange] {
                               { ScopedStateLock sl (*lock); step->pLocks.clear(); }
                               onChange();
                           });

        // Compact summary of the current lock count, so the menu is readable
        // even when the user isn't sure what's set.
        juce::String countSuffix;
        if (! step->pLocks.empty())
            countSuffix = " (" + juce::String ((int) step->pLocks.size()) + ")";
        menu.addSubMenu ("P-locks" + countSuffix, plockMenu);

        juce::ignoreUnused (pLockIsSet);
    }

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
