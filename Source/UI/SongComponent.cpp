// SongComponent.cpp

#include "SongComponent.h"
#include "Theme.h"
#include "ContextMenus.h"

using namespace gridtheory;

namespace
{
    constexpr int kCellsPerPage = 16;
    constexpr int kLabelWidth   = 68;
    constexpr int kPageTabW     = 24;
    constexpr int kPageTabH     = 16;

    namespace ui = gridtheory::ui;
    const ui::ThemeColour bgColour      { &ui::Theme::arrangeBg };
    const ui::ThemeColour stampFill     { &ui::Theme::songStamp };   // Classic: Chord-mode green
    const ui::ThemeColour stampText     { &ui::Theme::songStampText };
    const ui::ThemeColour emptyOutline  { &ui::Theme::cellEmpty };
    const ui::ThemeColour playheadOutln { &ui::Theme::cellPlayhead };
    const ui::ThemeColour labelColour   { &ui::Theme::textMuted };
    const ui::ThemeColour labelMuted    { &ui::Theme::cellNumber };
    const ui::ThemeColour trigColour    { &ui::Theme::trigText };

    // Draws an arrangement cell outline: dashed (Classic, Phosphor) or a
    // plain hairline (the other themes).
    void drawEmptyCellOutline (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c)
    {
        const auto& T = gridtheory::ui::theme();
        juce::Path path;
        path.addRoundedRectangle (r, T.cellRadius);
        g.setColour (c);
        if (T.dashedEmptyCells)
        {
            juce::PathStrokeType stroke (1.0f);
            float dashes[] = { 3.0f, 3.0f };
            juce::Path dashed;
            stroke.createDashedStroke (dashed, path, dashes, 2);
            g.fillPath (dashed);
        }
        else
        {
            g.strokePath (path, juce::PathStrokeType (1.0f));
        }
    }

    // A stamped cell: filled, or (stampsOutlined) a 1.5px outline in the
    // stamp colour with the label drawn in that colour too.
    void drawStampCell (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill)
    {
        const auto& T = gridtheory::ui::theme();
        g.setColour (fill);
        if (T.stampsOutlined)
            g.drawRoundedRectangle (r.reduced (0.75f), T.cellRadius, 1.5f);
        else
            g.fillRoundedRectangle (r, T.cellRadius);
    }

}

SongComponent::SongComponent (gridtheory::Project& p, StateLockType& l)
    : project (p), stateLock (l)
{
    // paint() opens with g.fillAll (bgColour) on every path and bgColour is
    // fully opaque, so this component really does cover its bounds. Marking it
    // opaque lets JUCE cut it out of the parent's clip region and skip one
    // full parent repaint per repaint of this strip.
    setOpaque (true);
    startTimerHz (30);
}

SongComponent::~SongComponent() = default;

void SongComponent::setPlayheadCell (int cell)
{
    playheadCell = cell;
    int page = juce::jlimit (0, 3, cell / kCellsPerPage);
    if (page != currentPage) currentPage = page;
}

void SongComponent::timerCallback()
{
    // This used to be a bare unconditional repaint() at 30Hz. paint() builds a
    // juce::Font per label (each one heap-allocates a SharedFontInternal in
    // JUCE 8) and up to sixteen dashed strokes via
    // PathStrokeType::createDashedStroke, so with the transport stopped it
    // burned real CPU drawing pixel-identical output. Repaint only when
    // something paint() actually reads has moved.
    //
    // setPlayheadCell (which also flips the page) and setActiveBlock
    // deliberately do not repaint themselves, which is why the comparison
    // lives here rather than in the setters.
    const bool safetyNet = (--safetyRepaintCountdown <= 0);
    const bool changed   = (playheadCell     != lastPaintedPlayheadCell)
                        || (currentPage      != lastPaintedPage)
                        || (activeBlockIndex != lastPaintedActiveBlock);

    if (! safetyNet && ! changed)
        return;

    if (safetyNet)
        safetyRepaintCountdown = 30;   // ~once a second at 30Hz

    lastPaintedPlayheadCell = playheadCell;
    lastPaintedPage         = currentPage;
    lastPaintedActiveBlock  = activeBlockIndex;
    repaint();
}

juce::Rectangle<int> SongComponent::cellBounds (int cellIndexInPage) const
{
    int cellRowTop = 22;
    int cellRowH   = juce::jmax (24, getHeight() - cellRowTop - 22);
    int cw = (getWidth() - kLabelWidth - 20) / kCellsPerPage;
    int x  = kLabelWidth + cellIndexInPage * cw;
    return { x + 2, cellRowTop, cw - 4, cellRowH };
}

juce::Rectangle<int> SongComponent::pageTabBounds (int page) const
{
    int y = 2;
    int x = getWidth() - 4 * (kPageTabW + 2) - 8 + page * (kPageTabW + 2);
    return { x, y, kPageTabW, kPageTabH };
}

int SongComponent::cellAtPoint (juce::Point<int> pos) const
{
    for (int i = 0; i < kCellsPerPage; ++i)
        if (cellBounds (i).contains (pos)) return i;
    return -1;
}

int SongComponent::pageTabAt (juce::Point<int> pos) const
{
    for (int p = 0; p < 4; ++p)
        if (pageTabBounds (p).contains (pos)) return p;
    return -1;
}

void SongComponent::paint (juce::Graphics& g)
{
    g.fillAll (bgColour);

    if (ui::theme().oneBit)
    {
        // GEM window: title bar (stripes stop short of the page tabs) + frame.
        ui::drawTitleBar (g, { 0, 0, getWidth(), 19 }, "Song", pageTabBounds (0).getX() - 6);
        g.setColour (ui::theme().text);
        g.drawRect (getLocalBounds(), 2);
    }
    else
    {
        g.setColour (labelColour);
        g.setFont (ui::font (ui::Role::Caption, 11.0f));
        g.drawText ("Song", 8, 2, kLabelWidth - 8, 16, juce::Justification::centredLeft);
    }

    // Page tabs (A-D; 4 pages of 16 cells each = 64)
    for (int p = 0; p < 4; ++p)
    {
        auto r = pageTabBounds (p);
        bool active = (p == currentPage);
        const auto& T = ui::theme();
        const bool classic = ui::themeIndex() == 0;
        if (active)
        {
            g.setColour (classic ? stampFill.get() : T.controlOn);
            g.fillRoundedRectangle (r.toFloat(), T.cellRadius);
            g.setColour (classic ? stampText.get() : T.controlOnText);
        }
        else
        {
            g.setColour (emptyOutline);
            g.drawRoundedRectangle (r.toFloat(), T.cellRadius, 1.0f);
            g.setColour (labelMuted);
        }
        char c = (char) ('A' + p);
        g.setFont (ui::font (ui::Role::Mono, 10.0f));
        g.drawText (juce::String::charToString ((juce_wchar) c), r, juce::Justification::centred);
    }

    const auto& song = project.song;
    int pageStart = currentPage * kCellsPerPage;

    for (int i = 0; i < kCellsPerPage; ++i)
    {
        int cellGlobalIdx = pageStart + i;
        if (cellGlobalIdx >= (int) song.cells.size()) break;
        const auto& cell = song.cells[cellGlobalIdx];
        auto r = cellBounds (i);

        bool inactive = (cellGlobalIdx >= song.length);
        float inactiveAlpha = 0.28f;

        if (cell.blockIndex >= 0)
        {
            auto fill = inactive ? stampFill.withAlpha (inactiveAlpha) : stampFill.get();
            drawStampCell (g, r.toFloat(), fill);
            g.setColour (inactive ? stampText.withAlpha (0.5f) : stampText.get());
            g.setFont (ui::font (ui::Role::Mono, 20.0f, true));
            // Song cells stamp a Block number (1-16). Show as "1"..."G" (hex)
            // when block.size > 9, or just the 1-based integer for <=9. We use
            // 1-based because that matches the BlockComponent "Block N" label.
            int blk = juce::jlimit (0, 15, cell.blockIndex) + 1;
            juce::String lbl = juce::String (blk);
            g.drawText (lbl, r, juce::Justification::centred);

            // Duration (small label in the bottom-right): explicit bars win
            // over cycle count, mirroring the engine's precedence.
            if (cell.explicitBars.has_value())
            {
                g.setColour (inactive ? stampText.withAlpha (0.5f) : stampText.get());
                g.setFont (ui::font (ui::Role::Mono, 9.0f, true));
                g.drawText (juce::String (*cell.explicitBars) + "b",
                            r.reduced (2), juce::Justification::bottomRight);
            }
            else if (cell.cycleCount > 1)
            {
                g.setColour (inactive ? stampText.withAlpha (0.5f) : stampText.get());
                g.setFont (ui::font (ui::Role::Mono, 9.0f, true));
                g.drawText (juce::String::fromUTF8 ("\xc3\x97") + juce::String (cell.cycleCount),
                            r.reduced (2), juce::Justification::bottomRight);
            }
        }
        else
        {
            drawEmptyCellOutline (g, r.toFloat(),
                                  inactive ? emptyOutline.withAlpha (0.35f) : emptyOutline.get());
            if (! inactive)
            {
                g.setColour (labelMuted);
                g.setFont (ui::uiFont (14.0f));
                g.drawText (juce::String::charToString ((juce_wchar) 0xB7),
                            r, juce::Justification::centred);
            }
        }

        if (inactive)
        {
            g.setColour (ui::theme().cellFade);
            g.fillRoundedRectangle (r.toFloat(), ui::theme().cellRadius);
        }

        // 1-bit: a stamped cell is solid ink, so marks on it are drawn in paper.
        const bool inkOnStamp = ui::theme().oneBit && ! inactive && cell.blockIndex >= 0;

        // Trig-condition glyph — small dot in the top-right, same blue the
        // Block strip uses, so conditional Song cells are visible at a glance.
        if (cell.trig.type != gridtheory::TrigConditionType::None)
        {
            g.setColour (inkOnStamp ? stampText.get()
                                    : inactive ? trigColour.withAlpha (0.4f) : trigColour.get());
            g.fillEllipse ((float) r.getRight() - 8.0f, (float) r.getY() + 3.0f, 5.0f, 5.0f);
        }

        // Transpose and the other per-cell changes ("+3", "-1o", "*").
        if (! cell.pLocks.empty())
        {
            g.setColour (inkOnStamp ? stampText.get()
                                    : ui::theme().cellLock.withAlpha (inactive ? 0.4f : 1.0f));
            g.setFont (ui::font (ui::Role::Mono, 9.0f, true));
            g.drawText (gridtheory::lockSummary (cell.pLocks), r.reduced (3, 1).removeFromTop (11),
                        juce::Justification::topLeft, false);
        }

        if (cellGlobalIdx == playheadCell)
        {
            g.setColour (playheadOutln);
            g.drawRoundedRectangle (r.toFloat().expanded (1.0f, 1.0f), ui::theme().cellRadius + 1.0f, 1.5f);
        }

        // Loop region markers: Song has loopStart/loopEnd; draw a brighter
        // underline on cells inside the loop so the user can see the region.
        if (cellGlobalIdx >= song.loopStart && cellGlobalIdx <= song.loopEnd && ! inactive)
        {
            g.setColour (ui::theme().accent);
            g.drawLine ((float) r.getX(), (float) (r.getBottom() + 2),
                        (float) r.getRight(), (float) (r.getBottom() + 2), 1.5f);
        }

        g.setColour (inactive ? labelMuted.withAlpha (0.4f) : labelMuted.get());
        g.setFont (ui::font (ui::Role::Mono, 10.0f));
        g.drawText (juce::String (cellGlobalIdx + 1),
                    r.getX(), r.getBottom() + 4, r.getWidth(), 12,
                    juce::Justification::centred);
    }
}

void SongComponent::resized() {}

void SongComponent::mouseDown (const juce::MouseEvent& e)
{
    int page = pageTabAt (e.getPosition());
    if (page >= 0)
    {
        currentPage = page;
        repaint();
        return;
    }

    int cellInPage = cellAtPoint (e.getPosition());
    if (cellInPage < 0) return;

    int cellGlobal = currentPage * kCellsPerPage + cellInPage;
    auto& song = project.song;
    if (cellGlobal >= (int) song.cells.size()) return;

    if (e.mods.isRightButtonDown())
    {
        showCellMenu (cellGlobal, e.getScreenPosition());
        return;
    }

    // Left-click cycles: empty -> active block -> next block -> ... -> empty
    auto& cell = song.cells[cellGlobal];
    if (onBeginEdit) onBeginEdit();
    {
        ScopedStateLock sl (stateLock);
        if (cell.blockIndex < 0)
            cell.blockIndex = activeBlockIndex;
        else if (cell.blockIndex == activeBlockIndex)
            cell.blockIndex = -1;
        else
            cell.blockIndex = activeBlockIndex;
    }
    repaint();
    if (onSongChanged) onSongChanged();
}

void SongComponent::showCellMenu (int globalIdx, juce::Point<int> screenPos)
{
    auto& cell = project.song.cells[globalIdx];

    juce::PopupMenu menu;
    menu.addSectionHeader ("Song cell " + juce::String (globalIdx + 1));

    // Stamp Block submenu
    juce::PopupMenu blocks;
    blocks.addItem (juce::String::fromUTF8 ("\xe2\x80\x94 (empty / carry)"),
                    true, cell.blockIndex < 0,
                    [this, globalIdx]
                    {
                        if (onBeginEdit) onBeginEdit();
                        { ScopedStateLock sl (stateLock); project.song.cells[globalIdx].blockIndex = -1; }
                        repaint(); if (onSongChanged) onSongChanged();
                    });
    blocks.addSeparator();
    for (int b = 0; b < (int) project.blocks.size(); ++b)
    {
        blocks.addItem ("Block " + juce::String (b + 1), true, cell.blockIndex == b,
                        [this, globalIdx, b]
                        {
                            if (onBeginEdit) onBeginEdit();
                            { ScopedStateLock sl (stateLock); project.song.cells[globalIdx].blockIndex = b; }
                            repaint(); if (onSongChanged) onSongChanged();
                        });
    }
    menu.addSubMenu ("Stamp Block", blocks);

    // Cycle count — how many Block cycles this Song cell holds before advancing.
    juce::PopupMenu cycles;
    for (int c : { 1, 2, 3, 4, 6, 8, 12, 16 })
    {
        cycles.addItem (juce::String (c) + " cycle" + (c == 1 ? "" : "s"),
                        true, cell.cycleCount == c,
                        [this, globalIdx, c]
                        {
                            if (onBeginEdit) onBeginEdit();
                            { ScopedStateLock sl (stateLock); project.song.cells[globalIdx].cycleCount = c; }
                            repaint(); if (onSongChanged) onSongChanged();
                        });
    }
    menu.addSubMenu ("Cycles", cycles);

    // Explicit bar count — alternative duration that overrides cycles.
    juce::PopupMenu bars;
    bars.addItem ("(use cycles)", true, ! cell.explicitBars.has_value(),
                  [this, globalIdx]
                  {
                      if (onBeginEdit) onBeginEdit();
                      { ScopedStateLock sl (stateLock); project.song.cells[globalIdx].explicitBars.reset(); }
                      repaint(); if (onSongChanged) onSongChanged();
                  });
    bars.addSeparator();
    for (int b : { 1, 2, 4, 8, 16, 32 })
    {
        bars.addItem (juce::String (b) + " bar" + (b == 1 ? "" : "s"),
                      true, cell.explicitBars.has_value() && *cell.explicitBars == b,
                      [this, globalIdx, b]
                      {
                          if (onBeginEdit) onBeginEdit();
                          { ScopedStateLock sl (stateLock); project.song.cells[globalIdx].explicitBars = b; }
                          repaint(); if (onSongChanged) onSongChanged();
                      });
    }
    menu.addSubMenu ("Explicit bars", bars);

    // Trig condition — same grammar as Act steps and Block cells. Evaluated
    // against the stamped Block's play counter; a failed roll carries the
    // current Block forward like an empty cell.
    gridtheory::addTrigConditionSubmenu (menu, &project.song.cells[globalIdx].trig, &stateLock,
                                         [this] { repaint(); if (onSongChanged) onSongChanged(); });

    gridtheory::addLockSubmenu (menu, "Change while this cell plays", project.song.cells[globalIdx].pLocks,
        [this, globalIdx] (std::vector<gridtheory::PLock> locks)
        {
            if (onBeginEdit) onBeginEdit();
            { ScopedStateLock sl (stateLock); std::swap (project.song.cells[globalIdx].pLocks, locks); }
            repaint(); if (onSongChanged) onSongChanged();
        });

    // Song-wide transport mode (not per-cell, but this is the Song's only menu).
    {
        using TM = gridtheory::TransportMode;
        juce::PopupMenu transport;
        struct TMItem { TM m; const char* label; };
        static constexpr TMItem items[] = {
            { TM::Forward,  "Forward"   },
            { TM::Reverse,  "Reverse"   },
            { TM::PingPong, "Ping-pong" },
            { TM::Random,   "Random"    },
        };
        for (const auto& it : items)
        {
            transport.addItem (it.label, true, project.song.transportMode == it.m,
                               [this, m = it.m]
                               {
                                   if (onBeginEdit) onBeginEdit();
                                   { ScopedStateLock sl (stateLock); project.song.transportMode = m; }
                                   repaint(); if (onSongChanged) onSongChanged();
                               });
        }
        menu.addSubMenu ("Song transport", transport);
    }

    // Loop region controls — set loopStart / loopEnd from this cell.
    menu.addSeparator();
    menu.addItem ("Set loop start here",
                  [this, globalIdx]
                  {
                      if (onBeginEdit) onBeginEdit();
                      {
                          ScopedStateLock sl (stateLock);
                          project.song.loopStart = globalIdx;
                          if (project.song.loopEnd < globalIdx)
                              project.song.loopEnd = globalIdx;
                      }
                      repaint(); if (onSongChanged) onSongChanged();
                  });
    menu.addItem ("Set loop end here",
                  [this, globalIdx]
                  {
                      if (onBeginEdit) onBeginEdit();
                      {
                          ScopedStateLock sl (stateLock);
                          project.song.loopEnd = globalIdx;
                          if (project.song.loopStart > globalIdx)
                              project.song.loopStart = globalIdx;
                      }
                      repaint(); if (onSongChanged) onSongChanged();
                  });

    menu.addSeparator();
    menu.addItem ("Clear cell",
                  [this, globalIdx]
                  {
                      if (onBeginEdit) onBeginEdit();
                      { ScopedStateLock sl (stateLock); project.song.cells[globalIdx] = gridtheory::SongCell{}; }
                      repaint(); if (onSongChanged) onSongChanged();
                  });

    menu.showMenuAsync (juce::PopupMenu::Options()
                          .withTargetComponent (this)
                          .withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }));
}
