// PluginEditorActs.cpp
//
// The editor's side of whole Acts: copy, cut, paste, duplicate and empty. The
// same items are in the menu of an Act's letter and in the Act... menu.

#include "PluginEditor.h"
#include "ActTools.h"

using namespace gridtheory;

namespace
{
    juce::String letter (int i) { return juce::String::charToString ((juce::juce_wchar) ('A' + i)); }
}

// After Acts were replaced, whichever of them is open.
void GridTheoryEditor::actsReplaced()
{
    refreshAfterProjectSwap();
    actsPanel.repaint();
    blockView.repaint();
}

void GridTheoryEditor::duplicateAct (int from, int to)
{
    if (from == to || from < 0 || to < 0 || from >= 16 || to >= 16) return;
    processor.duplicateAct (from, to);
    actsReplaced();
    actGrid.flash ("Act " + letter (from) + " is in " + letter (to) + " too now");
}

void GridTheoryEditor::cutAct (int act)
{
    processor.copyActToClipboard (act);
    emptyActs (act, "Act " + letter (act) + " is cut: paste it on another letter");
}

void GridTheoryEditor::emptyActs (int act, const juce::String& say)
{
    processor.editProject ([act] (Project& p) { emptyAct (p.acts[(size_t) act]); return true; });
    actsReplaced();
    actGrid.flash (say);
}

void GridTheoryEditor::addActItems (juce::PopupMenu& m, int act)
{
    juce::Component::SafePointer<GridTheoryEditor> safe (this);
    const auto& acts = processor.getProject().acts;
    const bool nothing = isEmptyAct (acts[(size_t) act]);
    m.addItem ("Copy", [safe, act]
    {
        if (safe == nullptr) return;
        safe->processor.copyActToClipboard (act);
        safe->actGrid.flash ("Act " + letter (act) + " is copied: paste it on another letter");
    });
    m.addItem ("Cut", ! nothing, false, [safe, act] { if (safe != nullptr) safe->cutAct (act); });
    m.addItem (nothing ? "Paste" : "Paste (replaces this Act)", processor.hasActClipboard(), false, [safe, act]
    {
        if (safe == nullptr) return;
        safe->processor.pasteActFromClipboard (act);
        safe->actsReplaced();
    });

    int free = -1;
    for (int i = 1; i < 16 && free < 0; ++i)
        if (isEmptyAct (acts[(size_t) ((act + i) % 16)])) free = (act + i) % 16;
    if (free >= 0)
        m.addItem ("Duplicate to " + letter (free) + " (empty)", ! nothing, false,
                   [safe, act, free] { if (safe != nullptr) safe->duplicateAct (act, free); });
    juce::PopupMenu to;
    for (int i = 0; i < 16; ++i)
        to.addItem (letter (i) + (i == act ? "   (this one)" : isEmptyAct (acts[(size_t) i]) ? "" : "   (replaces its notes)"), i != act, false,
                    [safe, act, i] { if (safe != nullptr) safe->duplicateAct (act, i); });
    m.addSubMenu ("Duplicate to", to, ! nothing);
    m.addItem ("Empty this Act", ! nothing, false,
               [safe, act] { if (safe != nullptr) safe->emptyActs (act, "Act " + letter (act) + " is empty now"); });
}

// Logic can keep Cmd+Z to itself, so these are on a menu as well.
void GridTheoryEditor::addUndoItems (juce::PopupMenu& m)
{
    juce::Component::SafePointer<GridTheoryEditor> safe (this);
    m.addItem ("Undo", processor.canUndo(), false, [safe] { if (safe != nullptr && safe->processor.undo()) safe->refreshAfterProjectSwap(); });
    m.addItem ("Redo", processor.canRedo(), false, [safe] { if (safe != nullptr && safe->processor.redo()) safe->refreshAfterProjectSwap(); });
}
