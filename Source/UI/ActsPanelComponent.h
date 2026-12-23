// ActsPanelComponent.h
//
// Acts list (A–P) as a 4×4 chip grid. Currently-edited Act is filled orange;
// Acts referenced anywhere in the current Block are outlined; unused Acts
// show a subtle grey outline. Click a chip to switch the editor's focus.

#pragma once

#include <JuceHeader.h>
#include "../GridTheoryTypes.h"

class ActsPanelComponent : public juce::Component,
                           public juce::Timer,
                           public juce::TooltipClient
{
public:
    explicit ActsPanelComponent (gridtheory::Project& p);
    ~ActsPanelComponent() override;

    void paint    (juce::Graphics&) override;
    void resized  () override;
    void mouseDown(const juce::MouseEvent&) override;
    void timerCallback() override;
    juce::String getTooltip() override;

    void setCurrentActIndex   (int idx);
    void setCurrentBlockIndex (int idx) { currentBlockIndex = idx; repaint(); }
    int  getCurrentActIndex() const { return currentActIndex; }

    std::function<void (int)> onActSelected;
    std::function<void (gridtheory::Project::Launch, bool carryOn)> onLaunch;
    void setQueuedAct (int idx) { queuedAct = idx; }                   // -1 = none
    juce::PopupMenu buildActMenu (int idx);
    int  actAt (juce::Point<int> pos) const { return chipAt (pos); }   // -1 = none

    // Right-click on a chip: UI binds these callbacks to the processor's
    // clipboard API. Kept as std::function rather than direct processor
    // reference so ActsPanelComponent stays decoupled from the processor.
    std::function<void (juce::PopupMenu&, int)> addActItems;           // copy, cut, paste, duplicate, empty

    // Rename + undo-snapshot hook (editor wires these to processor).
    std::function<void (int, juce::String)> onRenameAct;
    std::function<void ()>                   onBeginEdit;

private:
    gridtheory::Project& project;
    int currentActIndex   = 0;
    int currentBlockIndex = 0;

    juce::Rectangle<int> chipBounds (int idx) const;
    int chipAt (juce::Point<int> pos) const;

    // One bit per Act, set when any cell of the current Block stamps it.
    // Built in a SINGLE pass over the Block's 64 cells. paint() used to call
    // actIsReferencedInCurrentBlock() once per chip, so it re-scanned all 64
    // cells for each of the 16 chips (1024 comparisons per paint).
    juce::uint32 referencedActMask() const;

    // ---- Timer repaint gating ----
    // Snapshot of what paint() reads, so the 15Hz timer can compare rather
    // than repainting unconditionally. The timer exists because the referenced
    // set changes from OUTSIDE this component (stamping cells in the Block
    // strip), which is why the mask is part of the comparison. Seeded with
    // values the real state can never hold so the first tick always paints.
    int          lastPaintedActIndex   = -1;
    int          lastPaintedBlockIndex = -1;
    juce::uint32 lastPaintedRefMask    = 0xFFFFFFFFu;
    int          queuedAct = -1, lastPaintedQueued = -1, blink = 0;
    // Counts down to a full repaint regardless, as a safety net for anything
    // the comparison above does not track.
    int          safetyRepaintCountdown = 1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ActsPanelComponent)
};
