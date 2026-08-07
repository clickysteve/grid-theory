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

// Adds the shared "Trig condition" submenu (None / Ratio / Probability % /
// PREV / !PREV / ONCE) to any cell menu. Used by Act steps, Block cells,
// and Song cells so all three layers offer identical trig grammar.
void addTrigConditionSubmenu (juce::PopupMenu& parent,
                              TrigCondition* target,
                              StateLockType* lock,
                              std::function<void()> onChange);

// NB: the old "Tools" dropdown is gone. Its contents were split by kind:
// audition / page-follow / MIDI / presets / clock became SettingsPanel tabs,
// LFOs became the rail's MOD page, and the pattern generators + transforms
// became the rail's GEN menu (PluginEditor::showPatternToolsMenu).
// showActToolsMenu and the never-called PluginEditor::showToolsMenu that
// briefly replaced it are both removed.

} // namespace gridtheory
