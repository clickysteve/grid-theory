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

// Transpose, velocity, gate, ratchet, chance, channel, program and so on as one
// submenu, the same for a step, a Block cell and a Song cell. `apply` gets the whole new
// list; the caller locks and stores it.
void addLockSubmenu (juce::PopupMenu& parent, const juce::String& title,
                     const std::vector<PLock>& current,
                     std::function<void (std::vector<PLock>)> apply,
                     bool forStep = false, const juce::StringArray& drums = {});

// The drums of an Act (none unless it is a Drum Act); -1 = of the first Drum
// Act with something in it.
juce::StringArray drumNames (const Project& p, int act);

// What a cell's overrides do, short enough for a corner: "+3" scale steps,
// "-2s" semitones, "+1o" octaves, "*" anything else. Empty = none.
juce::String lockSummary (const std::vector<PLock>& locks);

// Changes one step. The caller copies the step, runs the edit on the copy,
// takes the undo snapshot and swaps the result in, so an edit may allocate and
// a menu left open never holds a pointer into the Project.
using StepEdit  = std::function<void (GridStep&)>;
using ApplyStep = std::function<void (StepEdit)>;

// "Only if a note played": the conditions that listen to other notes. Steps
// only (a Block cell has nothing to listen to).
void addListenItems (juce::PopupMenu& menu, const Act& act, const TrigCondition& current,
                     std::function<void (TrigCondition)> apply);

// How long a step lasts, when it is left out, and what plays instead when its
// condition fails: the submenus shared by the step menu and the grid's
// condition row.
void addStepTimingItems (juce::PopupMenu& menu, const Act& act, int step, ApplyStep apply);

// Everything a step can do. notePitch: the note the click was on, or -1 (an
// ornament on a drum step can belong to just that drum).
// cellPitch: the pitch the click was on, note or not, to build a chord on; -1 =
// leave the chords out.
juce::PopupMenu buildStepMenu (const Act& act, int step, int notePitch, ApplyStep apply, int cellPitch = -1);
void showStepMenu (juce::Component* parent, const Act& act, int step, int notePitch,
                   ApplyStep apply, juce::Rectangle<int> anchorScreenArea = {}, int cellPitch = -1);

// "Add chord on C4": pick a kind and its notes are there (Poly only; greyed out
// with the reason in Mono).
void addChordSubmenu (juce::PopupMenu& menu, const Act& act, int step, int root, ApplyStep apply);

// Everything a Block cell can do. Edits run on a copy, like ApplyStep.
using ApplyBlockCell = std::function<void (std::function<void (BlockCell&)>)>;
juce::PopupMenu buildBlockCellMenu (const Project& project, int block, int cell, ApplyBlockCell apply,
                                    std::function<void()> remove);

// "x2", ">3", ">3/?": plays twice, goes to cell 3, or sometimes anywhere.
juce::String followSummary (const CellFollow& f);
juce::String followText (const CellFollow& f);         // the same as a sentence

// The shared "Conditional" submenu, the same for notes, steps, Block cells and
// Song cells. act: adds the conditions that listen to its notes (steps only).
// chance: leave it out where the note's own Probability is right beside it.
void addTrigConditionSubmenu (juce::PopupMenu& parent, const TrigCondition& current,
                              std::function<void (TrigCondition)> apply,
                              const Act* act = nullptr, bool chance = true);

// Value-based form of the same trig grammar: fills `menu` with the items
// directly (no submenu wrapper), ticks the entry matching `current`, and
// calls `apply` with the chosen condition. The caller does its own locking,
// undo snapshot and re-resolution, so nothing here holds a pointer into the
// Project across the async menu (the grid's condition strip uses this).
void addTrigConditionItems (juce::PopupMenu& menu,
                            const TrigCondition& current,
                            std::function<void (TrigCondition)> apply,
                            const Act* act = nullptr, bool chance = true);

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
