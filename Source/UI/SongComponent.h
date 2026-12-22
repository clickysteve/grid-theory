// SongComponent.h
//
// Song sequencer editor. Renders the project's 64 Song cells as a 16-per-page
// strip that mirrors BlockComponent's layout. Each cell stamps a Block
// (0..15) or is empty (carry-forward). Right-click per cell: cycle count,
// trig condition, clear. Visible when Song mode is toggled on.

#pragma once

#include <JuceHeader.h>
#include "../GridTheoryTypes.h"

class SongComponent : public juce::Component,
                      public juce::TooltipClient,
                      public juce::Timer
{
public:
    SongComponent (gridtheory::Project& p, StateLockType& stateLock);
    ~SongComponent() override;

    void paint    (juce::Graphics&) override;
    void resized  () override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp   (const juce::MouseEvent&) override;
    juce::String getTooltip() override;

    void timerCallback() override;

    void setActiveBlock (int b)    { activeBlockIndex = b; }
    void setPlayheadCell (int cell);

    std::function<void()> onSongChanged;
    std::function<void()> onBeginEdit;
    std::function<void (int shape, int bars)> onGrow;      // SongTools.h

    // The energy line (Perform.h) has a strip of its own under the cells while
    // it is on; the editor makes the room.
    static constexpr int kEnergyH = 30;
    int extraHeight() const { return project.song.energyOn ? kEnergyH + 4 : 0; }
    juce::Rectangle<int> energyArea() const;
    juce::PopupMenu buildCellMenu (int globalIdx);
    juce::PopupMenu buildSongMenu();

private:
    gridtheory::Project&   project;
    StateLockType&         stateLock;
    int currentPage       = 0;    // 0..3
    int playheadCell      = -1;
    int activeBlockIndex  = 0;

    juce::Rectangle<int> cellBounds   (int cellIndexInPage) const;
    juce::Rectangle<int> pageTabBounds (int page) const;
    int cellAtPoint (juce::Point<int> pos) const;
    int pageTabAt   (juce::Point<int> pos) const;

    void edit (std::function<void (gridtheory::Song&)> change);
    void paintEnergy (juce::Graphics&);
    void drawEnergy (const juce::MouseEvent&);
    bool energyDrawing = false;
    int  energyLast = -1, energyLastV = 50;
    juce::String energyReadout;

    // ---- Timer repaint gating ----
    // Snapshot of the state paint() reads that can change without an explicit
    // repaint() (setPlayheadCell moves both the playhead and the page from the
    // editor's timer; setActiveBlock is a plain setter). Seeded with values
    // the real state can never hold so the first tick always paints.
    int lastPaintedPlayheadCell = -2;
    int lastPaintedPage         = -1;
    int lastPaintedActiveBlock  = -1;
    // Counts down to a full repaint regardless, so a change nothing here
    // tracks cannot leave the strip permanently stale.
    int safetyRepaintCountdown  = 1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SongComponent)
};
