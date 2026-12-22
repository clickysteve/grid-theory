// ContextMenus.h
//
// Right-click menus for Act grid steps and Block cells. All menu items mutate
// state under a CriticalSection and then invoke an onChange callback so the
// caller can repaint / mark state dirty.

#pragma once

#include <JuceHeader.h>
#include <functional>
#include "../GridTheoryTypes.h"

namespace gridtheory
{

// Transpose / octave / velocity / gate / ratchet overrides as one submenu, the
// same for a step, a Block cell and a Song cell. `apply` gets the whole new
// list; the caller locks and stores it.
void addLockSubmenu (juce::PopupMenu& parent, const juce::String& title,
                     const std::vector<PLock>& current,
                     std::function<void (std::vector<PLock>)> apply);

// What a cell's overrides do, short enough for a corner: "+3" scale steps,
// "-2s" semitones, "+1o" octaves, "*" anything else. Empty = none.
juce::String lockSummary (const std::vector<PLock>& locks);

// Per-step menu. Trig condition, ratchet, mute, clear.
// `anchorScreenArea` controls where the popup appears — pass a rect at the
// click point so the menu opens next to the cursor rather than at the bottom
// left of the parent component.
void showStepMenu (juce::Component* parent,
                   GridStep* step,
                   StateLockType* lock,
                   std::function<void()> onChange,
                   juce::Rectangle<int> anchorScreenArea = {});

// Per-block-cell menu. Act stamp, trig condition, retrigger override, clear.
void showBlockCellMenu (juce::Component* parent,
                        BlockCell* cell,
                        int preferredActIndex,
                        StateLockType* lock,
                        std::function<void()> onChange,
                        juce::Rectangle<int> anchorScreenArea = {});

// Adds the shared "Trig condition" submenu (None / Ratio / Chance / PRE /
// !PRE / ONCE / 1ST / !1ST / FILL / !FILL) to any cell menu. Used by Act steps, Block cells,
// and Song cells so all three layers offer identical trig grammar.
void addTrigConditionSubmenu (juce::PopupMenu& parent,
                              TrigCondition* target,
                              StateLockType* lock,
                              std::function<void()> onChange);

// Value-based form of the same trig grammar: fills `menu` with the items
// directly (no submenu wrapper), ticks the entry matching `current`, and
// calls `apply` with the chosen condition. The caller does its own locking,
// undo snapshot and re-resolution, so nothing here holds a pointer into the
// Project across the async menu (the grid's condition strip uses this).
void addTrigConditionItems (juce::PopupMenu& menu,
                            const TrigCondition& current,
                            std::function<void (TrigCondition)> apply);

// Short label for a trig condition as drawn on the grid ("1:4", "50%",
// "PRE", "!PRE", "ONCE", "1ST", "!1ST", "FILL", "!FILL", Recurrence "1,3/4").
// `compact` gives a narrower form for thin columns ("50", "P", "!P", "x1",
// "1st", "!1", "F", "R").
// Empty for TrigConditionType::None.
juce::String trigConditionLabel (const TrigCondition& tc, bool compact);

// NB: the old "Tools" dropdown is gone. Its contents were split by kind:
// audition / page-follow / MIDI / presets / clock became SettingsPanel tabs,
// LFOs became the rail's MOD page, and the pattern generators + transforms
// became the rail's GEN menu (PluginEditor::showPatternToolsMenu).
// showActToolsMenu and the never-called PluginEditor::showToolsMenu that
// briefly replaced it are both removed.

} // namespace gridtheory
