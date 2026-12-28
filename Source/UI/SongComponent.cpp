// SongComponent.cpp

#include "SongComponent.h"
#include "../Motion.h"
#include "../SongTools.h"
#include "Theme.h"
#include "ContextMenus.h"

using namespace gridtheory;

namespace
{
    constexpr int kCellsPerPage = 16;
    constexpr int kLabelWidth   = 88;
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
    int cellRowH   = juce::jmax (24, getHeight() - extraHeight() - cellRowTop - 22);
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

    if (ui::boldLook())
    {
        g.setColour (ui::theme().text);
        g.setFont (ui::uiFont (16.0f, true));
        g.drawText ("Song", 8, 0, kLabelWidth - 8, 20, juce::Justification::centredLeft);
    }
    else if (ui::theme().oneBit)
    {
        // GEM window: title bar (stripes stop short of the page tabs) + frame.
        ui::drawTitleBar (g, { 0, 0, getWidth(), 19 }, "Song", pageTabBounds (0).getX() - 6);
        g.setColour (ui::theme().text);
        g.drawRect (getLocalBounds(), 2);
    }
    else
    {
        g.setColour (labelColour);
        g.setFont (ui::font (ui::Role::Caption, 13.0f));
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
        g.setFont (ui::font (ui::Role::Mono, 12.0f));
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
            g.setColour (inactive ? ui::theme().textDim : stampText.get());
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
                g.setColour (inactive ? ui::theme().textDim : stampText.get());
                g.setFont (ui::font (ui::Role::Mono, 11.0f, true));
                g.drawText (juce::String (*cell.explicitBars) + "b",
                            r.reduced (2), juce::Justification::bottomRight);
            }
            else if (cell.cycleCount > 1)
            {
                g.setColour (inactive ? ui::theme().textDim : stampText.get());
                g.setFont (ui::font (ui::Role::Mono, 11.0f, true));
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
            g.setFont (ui::font (ui::Role::Mono, 11.0f, true));
            g.drawText (gridtheory::lockSummary (cell.pLocks), r.reduced (3, 1).removeFromTop (14),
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

        g.setColour (inactive ? labelMuted.withAlpha (0.75f) : labelMuted.get());
        g.setFont (ui::font (ui::Role::Mono, 12.0f));
        g.drawText (juce::String (cellGlobalIdx + 1),
                    r.getX(), r.getBottom() + 3, r.getWidth(), 16,
                    juce::Justification::centred);
    }
    paintEnergy (g);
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

    const auto menuAt = juce::PopupMenu::Options().withTargetComponent (this)
                            .withTargetScreenArea ({ e.getScreenX(), e.getScreenY(), 1, 1 });
    if (e.mods.isPopupMenu() && e.y < 20 && e.x < pageTabBounds (0).getX())
    {
        buildSongMenu().showMenuAsync (menuAt);
        return;
    }
    if (energyArea().contains (e.getPosition()))
    {
        drawEnergy (e);
        return;
    }

    int cellInPage = cellAtPoint (e.getPosition());
    if (cellInPage < 0) return;

    int cellGlobal = currentPage * kCellsPerPage + cellInPage;
    auto& song = project.song;
    if (cellGlobal >= (int) song.cells.size()) return;

    if (e.mods.isRightButtonDown())
    {
        buildCellMenu (cellGlobal).showMenuAsync (menuAt);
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

void SongComponent::edit (std::function<void (gridtheory::Song&)> change)
{
    if (onBeginEdit) onBeginEdit();
    { ScopedStateLock sl (stateLock); change (project.song); }
    repaint();
    if (onSongChanged) onSongChanged();
}

juce::PopupMenu SongComponent::buildSongMenu()
{
    juce::Component::SafePointer<SongComponent> safe (this);
    const auto& song = project.song;
    auto change = [safe] (std::function<void (Song&)> f) { return [safe, f] { if (safe != nullptr) safe->edit (f); }; };
    juce::PopupMenu menu;

    juce::PopupMenu grow;
    for (int shape = 0; shape < kNumSongShapes; ++shape)
    {
        juce::PopupMenu bars;
        for (int n : { 16, 32, 64, 96 })
            bars.addItem ("About " + juce::String (n) + " bars", [safe, shape, n] { if (safe != nullptr && safe->onGrow) safe->onGrow (shape, n); });
        grow.addSubMenu (kSongShapeNames[shape], bars);
    }
    menu.addSubMenu ("Grow a song from Block " + juce::String (activeBlockIndex + 1), grow);

    juce::PopupMenu energy;
    energy.addItem ("Show the energy line", true, song.energyOn, change ([] (Song& x) { x.energyOn = ! x.energyOn; }));
    energy.addSeparator();
    energy.addItem ("Glide from cell to cell", song.energyOn, ! song.energySteps, change ([] (Song& x) { x.energySteps = false; }));
    energy.addItem ("Hold each cell's level", song.energyOn, song.energySteps, change ([] (Song& x) { x.energySteps = true; }));
    energy.addItem ("Back to the middle (as written)", song.energyOn, false, change ([] (Song& x) { x.energy.fill (50); }));
    menu.addSubMenu ("Energy", energy, true, nullptr, song.energyOn);

    juce::PopupMenu direction;
    for (const auto& it : kDirections)
        direction.addItem (it.label, true, song.transportMode == it.mode, change ([m = it.mode] (Song& x) { x.transportMode = m; }));
    menu.addSubMenu ("Song direction", direction);
    return menu;
}

juce::PopupMenu SongComponent::buildCellMenu (int globalIdx)
{
    juce::Component::SafePointer<SongComponent> safe (this);
    const auto& cell = project.song.cells[(size_t) globalIdx];
    // On a copy, so nothing allocates under the lock.
    auto apply = [safe, globalIdx] (std::function<void (SongCell&)> f)
    {
        if (safe == nullptr) return;
        auto copy = safe->project.song.cells[(size_t) globalIdx];
        f (copy);
        safe->edit ([&copy, globalIdx] (Song& x) { std::swap (x.cells[(size_t) globalIdx], copy); });
    };
    auto change = [apply] (std::function<void (SongCell&)> f) { return [apply, f] { apply (f); }; };

    juce::PopupMenu menu;
    menu.addSectionHeader ("Song cell " + juce::String (globalIdx + 1));

    juce::PopupMenu blocks;
    blocks.addItem (juce::String::fromUTF8 ("\xe2\x80\x94 (empty / carry)"), true, cell.blockIndex < 0, change ([] (SongCell& c) { c.blockIndex = -1; }));
    blocks.addSeparator();
    for (int b = 0; b < (int) project.blocks.size(); ++b)
        blocks.addItem ("Block " + juce::String (b + 1), true, cell.blockIndex == b, change ([b] (SongCell& c) { c.blockIndex = b; }));
    menu.addSubMenu ("Stamp Block", blocks);

    // How many times the Block plays before the Song moves on.
    juce::PopupMenu cycles;
    for (int n : { 1, 2, 3, 4, 6, 8, 12, 16 })
        cycles.addItem (juce::String (n) + " cycle" + (n == 1 ? "" : "s"), true, cell.cycleCount == n, change ([n] (SongCell& c) { c.cycleCount = n; }));
    menu.addSubMenu ("Cycles", cycles);

    // A length in bars, which wins over cycles.
    juce::PopupMenu bars;
    bars.addItem ("(use cycles)", true, ! cell.explicitBars.has_value(), change ([] (SongCell& c) { c.explicitBars.reset(); }));
    bars.addSeparator();
    for (int b : { 1, 2, 4, 8, 16, 32 })
        bars.addItem (juce::String (b) + " bar" + (b == 1 ? "" : "s"), true, cell.explicitBars.has_value() && *cell.explicitBars == b,
                      change ([b] (SongCell& c) { c.explicitBars = b; }));
    menu.addSubMenu ("Explicit bars", bars);

    // Counted on the stamped Block's own play counter; a cell whose condition
    // fails carries the current Block on, like an empty one.
    addTrigConditionSubmenu (menu, cell.trig, [apply] (TrigCondition tc) { apply ([tc] (SongCell& c) { c.trig = tc; }); });
    addLockSubmenu (menu, "Change while this cell plays", cell.pLocks,
                    [apply] (std::vector<PLock> locks) { apply ([locks] (SongCell& c) { c.pLocks = locks; }); },
                    false, drumNames (project, -1));

    menu.addSeparator();
    menu.addItem ("Set loop start here", [safe, globalIdx]
    { if (safe != nullptr) safe->edit ([globalIdx] (Song& x) { x.loopStart = globalIdx; x.loopEnd = juce::jmax (x.loopEnd, globalIdx); }); });
    menu.addItem ("Set loop end here", [safe, globalIdx]
    { if (safe != nullptr) safe->edit ([globalIdx] (Song& x) { x.loopEnd = globalIdx; x.loopStart = juce::jmin (x.loopStart, globalIdx); }); });
    menu.addSubMenu ("Whole song", buildSongMenu());
    menu.addSeparator();
    menu.addItem ("Clear cell", change ([] (SongCell& c) { c = SongCell{}; }));
    return menu;
}

// ---- Energy line ---------------------------------------------------------

juce::Rectangle<int> SongComponent::energyArea() const
{
    if (! project.song.energyOn) return {};
    const auto first = cellBounds (0), last = cellBounds (kCellsPerPage - 1);
    return { first.getX() - 2, getHeight() - kEnergyH - 4, last.getRight() - first.getX() + 4, kEnergyH };
}

void SongComponent::paintEnergy (juce::Graphics& g)
{
    const auto area = energyArea();
    if (area.isEmpty()) return;
    const auto& T = ui::theme();
    const auto& song = project.song;
    const int cw = area.getWidth() / kCellsPerPage, page = currentPage * kCellsPerPage;
    const auto yFor = [&] (int v) { return (float) area.getBottom() - 1.0f - (float) v / 100.0f * (float) (area.getHeight() - 3); };

    g.setColour (T.text);
    g.setFont (ui::font (ui::Role::Ui, 13.0f));
    g.drawText (energyReadout.isNotEmpty() ? energyReadout : juce::String ("Energy"), 8, area.getY(), kLabelWidth - 10, area.getHeight(),
                juce::Justification::centredLeft, false);
    g.setColour (T.gridLine);
    g.drawRect (area, 1);
    g.fillRect ((float) area.getX(), yFor (50), (float) area.getWidth(), 1.0f);      // as written

    const auto line = T.oneBit ? (juce::Colour) T.text : (juce::Colour) T.accent;
    for (int i = 0; i < kCellsPerPage; ++i)
    {
        const int c = page + i;
        if (c >= juce::jlimit (1, 64, song.length)) break;
        const float x0 = (float) (area.getX() + i * cw), x1 = x0 + (float) cw;
        const int next = c == song.loopEnd ? song.loopStart : juce::jmin (63, c + 1);
        const float y0 = yFor (song.energy[(size_t) c]);
        const float y1 = song.energySteps ? y0 : yFor (song.energy[(size_t) juce::jlimit (0, 63, next)]);
        juce::Path fill;
        fill.startNewSubPath (x0, (float) area.getBottom() - 1.0f);
        fill.lineTo (x0, y0); fill.lineTo (x1, y1); fill.lineTo (x1, (float) area.getBottom() - 1.0f);
        fill.closeSubPath();
        g.setColour (T.oneBit ? line : line.withAlpha (0.35f));
        g.fillPath (fill);
        if (! T.oneBit) { g.setColour (line); g.drawLine (x0, y0, x1, y1, 2.0f); }
        if (c == playheadCell) { g.setColour (playheadOutln); g.fillRect (x0, (float) area.getY(), 2.0f, (float) area.getHeight()); }
    }
}

void SongComponent::drawEnergy (const juce::MouseEvent& e)
{
    const auto area = energyArea();
    if (area.isEmpty()) return;
    const int col  = juce::jlimit (0, kCellsPerPage - 1, (e.x - area.getX()) * kCellsPerPage / juce::jmax (1, area.getWidth()));
    const int v    = e.mods.isPopupMenu() || e.mods.isAltDown() ? 50
                   : juce::jlimit (0, 100, juce::roundToInt (20.0f * (float) (area.getBottom() - 1 - e.y) / (float) (area.getHeight() - 3)) * 5);
    const int from = energyLast < 0 ? col : energyLast;
    if (! energyDrawing) { energyDrawing = true; if (onBeginEdit) onBeginEdit(); }
    {
        ScopedStateLock sl (stateLock);
        for (int i = juce::jmin (from, col); i <= juce::jmax (from, col); ++i)      // a fast stroke skips cells
        {
            const float t = from == col ? 1.0f : (float) (i - from) / (float) (col - from);
            project.song.energy[(size_t) (currentPage * kCellsPerPage + i)]
                = (juce::int8) juce::roundToInt ((float) (energyLast < 0 ? v : energyLastV) * (1.0f - t) + (float) v * t);
        }
    }
    energyLast = col; energyLastV = v;
    energyReadout = juce::String (currentPage * kCellsPerPage + col + 1) + ": " + juce::String (v) + "%";
    repaint();
}

void SongComponent::mouseDrag (const juce::MouseEvent& e) { if (energyDrawing) drawEnergy (e); }

void SongComponent::mouseUp (const juce::MouseEvent&)
{
    if (! energyDrawing) return;
    energyDrawing = false;
    energyLast = -1;
    energyReadout.clear();
    repaint();
    if (onSongChanged) onSongChanged();
}

juce::String SongComponent::getTooltip()
{
    const auto p = getMouseXYRelative();
    if (juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) return {};
    if (energyArea().contains (p))
        return "Draw how busy and loud the Song is. The middle plays as written. Right-click puts a cell back.";
    if (p.y < 20 && p.x < kLabelWidth) return "Right-click: grow a song from a Block, the energy line, direction";
    return {};
}
