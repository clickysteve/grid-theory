// BlockComponent.h
//
// Block sequencer row with pages A-D (16 cells each, 64 total). Left-click
// stamps the user-selected Act; right-click opens the per-cell context menu
// (Act stamp submenu, trig condition, retrigger override, clear).

#pragma once

#include <JuceHeader.h>
#include "../GridTheoryTypes.h"

class BlockComponent : public juce::Component,
                       public juce::TooltipClient,
                       public juce::Timer
{
public:
    BlockComponent (gridtheory::Project& p, StateLockType& stateLock);
    ~BlockComponent() override;

    void paint   (juce::Graphics&) override;
    void resized () override;
    void mouseDown (const juce::MouseEvent&) override;
    juce::String getTooltip() override { return tooltipAt (getMouseXYRelative()); }
    juce::String tooltipAt (juce::Point<int> p) const;

    void timerCallback() override;

    void setCurrentBlockIndex (int idx);
    int  getCurrentBlockIndex() const { return currentBlockIndex; }

    void setPlayheadCell (int cell);
    void setActiveAct    (int actIndex);

    // Freeze indicator — set from the editor's timer (param + SEQ state).
    // Paints a FROZEN badge so the feature is visibly doing something.
    void setFrozen (bool f)
    {
        if (frozen != f) { frozen = f; repaint(); }
    }

    // When true, the visible page follows the Block playhead automatically.
    void setPageFollowsPlayhead (bool f) { pageFollowsPlayhead = f; }
    bool getPageFollowsPlayhead() const  { return pageFollowsPlayhead; }

    std::function<void()> onBlockChanged;
    void removeCell (int cell);                    // and what that does to the length
    juce::PopupMenu buildCellMenu (int cell);      // of the Block on show

private:
    bool frozen = false;
public:
    std::function<void()> onBeginEdit;   // see ActGridComponent

    // Copy/paste plumbing — see ActsPanelComponent for rationale. Wired
    // by PluginEditor to the processor's clipboard API.
    std::function<void (int)> onCopyBlock;
    std::function<void (int)> onPasteBlock;
    std::function<bool ()>    hasBlockClipboard;

private:
    gridtheory::Project&   project;
    StateLockType& stateLock;
    int currentBlockIndex = 0;
    void showPageInRange();
    int  currentPage          = 0;    // 0..3
    int  playheadCell         = -1;
    int  activeActIndex       = 0;
    bool pageFollowsPlayhead  = false;

    juce::Rectangle<int> cellBounds   (int cellIndexInPage) const;
    juce::Rectangle<int> pageTabBounds (int page) const;
    juce::Rectangle<int> lengthChipBounds() const;
    juce::Rectangle<int> rateChipBounds()   const;
    int cellAtPoint (juce::Point<int> pos) const;
    int pageTabAt   (juce::Point<int> pos) const;

    void showLengthMenu();
    void showRateMenu();
    void promptRenameBlock();

    // ---- Timer repaint gating ----
    // Snapshot of everything paint() reads that can change without an
    // explicit repaint() call, so timerCallback can compare instead of
    // repainting unconditionally 30 times a second. Deliberately seeded with
    // values the real state can never hold, so the very first tick paints.
    int  lastPaintedPlayheadCell = -2;
    int  lastPaintedPage         = -1;
    bool lastPaintedFrozen       = false;
    int  lastPaintedActiveAct    = -1;
    int  lastPaintedBlockIndex   = -1;
    // Counts down to a full repaint regardless of the comparison above, so a
    // change nothing here tracks cannot leave the strip permanently stale.
    int  safetyRepaintCountdown  = 1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BlockComponent)
};
