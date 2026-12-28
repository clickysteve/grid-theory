// BlockComponent.cpp

#include "BlockComponent.h"
#include "../ActTools.h"
#include "../BlockWalk.h"
#include "../Motion.h"
#include "Theme.h"
#include "ContextMenus.h"

using namespace gridtheory;

namespace
{
    constexpr int kCellsPerPage = 16;
    constexpr int kLabelWidth   = 88;
    constexpr int kPageTabW     = 24;
    constexpr int kPageTabH     = 16;
    constexpr int kConfigChipW  = 78;
    constexpr int kConfigChipH  = 20;
    constexpr int kConfigChipGap = 4;

    namespace ui = gridtheory::ui;
    const ui::ThemeColour bgColour      { &ui::Theme::arrangeBg };
    const ui::ThemeColour stampFill     { &ui::Theme::blockStamp };
    const ui::ThemeColour stampText     { &ui::Theme::blockStampText };
    const ui::ThemeColour emptyOutline  { &ui::Theme::cellEmpty };
    const ui::ThemeColour playheadOutln { &ui::Theme::cellPlayhead };
    const ui::ThemeColour labelColour   { &ui::Theme::textMuted };
    const ui::ThemeColour labelMuted    { &ui::Theme::cellNumber };   // step numbers need to be legible
    const ui::ThemeColour trigColour    { &ui::Theme::trigText };
    const ui::ThemeColour chipOutline   { &ui::Theme::chipOutline };
    const ui::ThemeColour chipFill      { &ui::Theme::chipFill };
    const ui::ThemeColour chipLabel     { &ui::Theme::chipLabel };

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


    juce::String rateDivisionLabel (int d)
    {
        // Block rate is measured in "subdivisions per beat" via seqRateDivision.
        // 1 = 1 bar per cell, 2 = 1/2 bar, 4 = 1/4, 8 = 1/8, 16 = 1/16, 32 = 1/32.
        switch (d)
        {
            case 1:  return "1 bar";
            case 2:  return "1/2";
            case 4:  return "1/4";
            case 8:  return "1/8";
            case 16: return "1/16";
            case 32: return "1/32";
            default: return "1/" + juce::String (d);
        }
    }
}

BlockComponent::BlockComponent (gridtheory::Project& p, StateLockType& l)
    : project (p), stateLock (l)
{
    // paint() opens with g.fillAll (bgColour) on every path and bgColour is
    // fully opaque, so this component really does cover its bounds. Marking it
    // opaque lets JUCE cut it out of the parent's clip region and skip one
    // full parent repaint per repaint of this strip.
    setOpaque (true);
    startTimerHz (30);
}

BlockComponent::~BlockComponent() = default;

void BlockComponent::setCurrentBlockIndex (int idx)
{
    currentBlockIndex = juce::jlimit (0, (int) project.blocks.size() - 1, idx);
    repaint();
}

void BlockComponent::setPlayheadCell (int cell)
{
    playheadCell = cell;
    if (pageFollowsPlayhead && cell >= 0)
    {
        int page = cell / kCellsPerPage;
        if (page != currentPage)
            currentPage = juce::jlimit (0, 3, page);
    }
}
void BlockComponent::setActiveAct (int a) { activeActIndex = a; }

void BlockComponent::timerCallback()
{
    // This used to be a bare unconditional repaint() at 30Hz. paint() does
    // roughly forty juce::Font constructions (each one heap-allocates a
    // SharedFontInternal in JUCE 8) plus up to sixteen
    // PathStrokeType::createDashedStroke calls, so with the transport stopped
    // it burned real CPU drawing pixel-identical output thirty times a second.
    // Repaint only when something paint() actually reads has moved.
    //
    // setPlayheadCell / setActiveAct deliberately do not repaint themselves
    // (they are called from the editor's own timer), which is exactly why the
    // comparison lives here rather than in the setters.
    const bool safetyNet = (--safetyRepaintCountdown <= 0);
    const bool changed   = (playheadCell      != lastPaintedPlayheadCell)
                        || (currentPage       != lastPaintedPage)
                        || (frozen            != lastPaintedFrozen)
                        || (activeActIndex    != lastPaintedActiveAct)
                        || (currentBlockIndex != lastPaintedBlockIndex);

    if (! safetyNet && ! changed)
        return;

    if (safetyNet)
        safetyRepaintCountdown = 30;   // ~once a second at 30Hz

    lastPaintedPlayheadCell = playheadCell;
    lastPaintedPage         = currentPage;
    lastPaintedFrozen       = frozen;
    lastPaintedActiveAct    = activeActIndex;
    lastPaintedBlockIndex   = currentBlockIndex;
    repaint();
}

juce::Rectangle<int> BlockComponent::cellBounds (int cellIndexInPage) const
{
    int cellRowTop = 22;
    int cellRowH   = juce::jmax (24, getHeight() - cellRowTop - 34);
    int cw = (getWidth() - kLabelWidth - 20) / kCellsPerPage;
    int x  = kLabelWidth + cellIndexInPage * cw;
    return { x + 2, cellRowTop, cw - 4, cellRowH };
}

juce::Rectangle<int> BlockComponent::pageTabBounds (int page) const
{
    int y = 2;
    int x = getWidth() - 4 * (kPageTabW + 2) - 8 + page * (kPageTabW + 2);
    return { x, y, kPageTabW, kPageTabH };
}

juce::Rectangle<int> BlockComponent::lengthChipBounds() const
{
    // Lives below the "Block N" label, flush left under the header row.
    int x = 8;
    int y = 22 + (juce::jmax (24, getHeight() - 22 - 34)) / 2 - kConfigChipH - 1;
    return { x, y, kConfigChipW, kConfigChipH };
}

juce::Rectangle<int> BlockComponent::rateChipBounds() const
{
    int x = 8;
    int y = 22 + (juce::jmax (24, getHeight() - 22 - 34)) / 2 + 1;
    return { x, y, kConfigChipW, kConfigChipH };
}

juce::String BlockComponent::tooltipAt (juce::Point<int> p) const
{
    const int at = cellAtPoint (p);
    if (at < 0) return {};
    const int cell = currentPage * 16 + at;
    const auto& b = project.blocks[(size_t) currentBlockIndex];
    if (cell >= juce::jlimit (1, 64, b.length) || ! gridtheory::followActive (b.cells[(size_t) cell].follow)) return {};
    return gridtheory::followText (b.cells[(size_t) cell].follow);
}

int BlockComponent::cellAtPoint (juce::Point<int> pos) const
{
    for (int i = 0; i < kCellsPerPage; ++i)
        if (cellBounds (i).contains (pos))
            return i;
    return -1;
}

int BlockComponent::pageTabAt (juce::Point<int> pos) const
{
    // Only the first `pageCount` tabs are clickable; the rest are inert
    // visual placeholders so the strip width stays the same regardless of
    // block length. Mirrors the visual greying-out in paint().
    int active = juce::jlimit (1, 4, project.blocks[currentBlockIndex].pageCount);
    for (int p = 0; p < active; ++p)
        if (pageTabBounds (p).contains (pos))
            return p;
    return -1;
}

void BlockComponent::paint (juce::Graphics& g)
{
    g.fillAll (bgColour);

    g.setColour (labelColour);
    g.setFont (ui::font (ui::Role::Caption, 13.0f));
    {
        const auto& blk = project.blocks[currentBlockIndex];
        juce::String hdr = "Block " + juce::String (currentBlockIndex + 1);
        if (blk.name.isNotEmpty()) hdr += ": " + blk.name;
        if (ui::boldLook())
        {
            g.setColour (ui::theme().text);
            g.setFont (ui::uiFont (16.0f, true));
            g.drawText (hdr, 8, 0, kLabelWidth + 220, 20, juce::Justification::centredLeft);
        }
        else if (ui::theme().oneBit)
        {
            ui::drawTitleBar (g, { 0, 0, getWidth(), 19 }, hdr, pageTabBounds (0).getX() - 6);
            g.setColour (ui::theme().text);
            g.drawRect (getLocalBounds(), 2);
        }
        else
            g.drawText (hdr, 8, 2, kLabelWidth + 120, 16, juce::Justification::centredLeft);

        if (frozen)
        {
            // Ice-blue FROZEN badge next to the header — freeze used to be
            // invisible (the playhead just stopped), which read as broken.
            auto badge = juce::Rectangle<int> (kLabelWidth + (ui::boldLook() ? 232 : 132), 2, 62, 16);
            g.setColour (ui::theme().badgeBg);
            g.fillRoundedRectangle (badge.toFloat(), ui::theme().cellRadius);
            g.setColour (ui::theme().badgeText);
            g.setFont (ui::font (ui::Role::Caption, 12.0f, true));
            g.drawText ("FROZEN", badge, juce::Justification::centred);
        }
    }

    // Length + rate chips (left of the cells, below the "Block N" label)
    const auto& blockForChips = project.blocks[currentBlockIndex];
    auto drawChip = [&] (juce::Rectangle<int> r, juce::String label, juce::String value)
    {
        g.setColour (chipFill);
        g.fillRoundedRectangle (r.toFloat(), ui::theme().cellRadius);
        g.setColour (chipOutline);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), ui::theme().cellRadius, 1.0f);

        auto inner = r.reduced (4, 0);
        const auto& labelFont = ui::font (ui::Role::Caption, 12.0f);
        const auto& valueFont = ui::font (ui::Role::Mono, 12.0f);
        // Wide (pixel) faces can't fit "rate" beside "1 bar": fall back to
        // the label's initial rather than letting the two overprint.
        const float need = juce::GlyphArrangement::getStringWidth (labelFont, label)
                         + juce::GlyphArrangement::getStringWidth (valueFont, value) + 4.0f;
        if (need > (float) inner.getWidth())
            label = label.substring (0, 1);
        g.setColour (labelMuted);
        g.setFont (labelFont);
        g.drawText (label, inner, juce::Justification::centredLeft);
        g.setColour (chipLabel);
        g.setFont (valueFont);
        g.drawText (value, inner, juce::Justification::centredRight);
    };
    drawChip (lengthChipBounds(), "acts #", juce::String (blockForChips.length));
    drawChip (rateChipBounds(),   "rate", rateDivisionLabel (blockForChips.seqRateDivision));

    // Page tabs — only the first `pageCount` are clickable. The rest are
    // rendered as faint placeholders (stays-put visually so adjusting block
    // length doesn't shift the layout, but clearly inert).
    {
        int activeTabs = juce::jlimit (1, 4, project.blocks[currentBlockIndex].pageCount);
        for (int p = 0; p < 4; ++p)
        {
            auto r = pageTabBounds (p);
            bool isCurrent = (p == currentPage);
            bool isUsable  = (p < activeTabs);
            const auto& T = ui::theme();
            const bool classic = ui::themeIndex() == 0;
            if (isCurrent)
            {
                g.setColour (classic ? stampFill.get() : T.controlOn);
                g.fillRoundedRectangle (r.toFloat(), T.cellRadius);
                g.setColour (classic ? stampText.get() : T.controlOnText);
            }
            else if (isUsable)
            {
                g.setColour (emptyOutline);
                g.drawRoundedRectangle (r.toFloat(), T.cellRadius, 1.0f);
                g.setColour (labelMuted);
            }
            else if (T.oneBit)
            {
                // Inert tab in 1-bit: no frame, dim text (no alpha greys).
                g.setColour (T.textDim);
            }
            else
            {
                // Inert tab — dimmer outline, dimmer text.
                g.setColour (emptyOutline.withAlpha (0.25f));
                g.drawRoundedRectangle (r.toFloat(), T.cellRadius, 1.0f);
                g.setColour (labelMuted.withAlpha (0.65f));
            }
            char c = (char) ('A' + p);
            g.setFont (ui::font (ui::Role::Mono, 12.0f));
            g.drawText (juce::String::charToString ((juce_wchar) c),
                        r, juce::Justification::centred);
        }
    }

    const auto& block = project.blocks[currentBlockIndex];

    int pageStart = currentPage * kCellsPerPage;

    for (int i = 0; i < kCellsPerPage; ++i)
    {
        int cellGlobalIdx = pageStart + i;
        if (cellGlobalIdx >= (int) block.cells.size()) break;
        const auto& cell = block.cells[cellGlobalIdx];
        auto r = cellBounds (i);

        // Cells beyond block.length are inactive — dim distinctly.
        bool inactive = (cellGlobalIdx >= block.length);
        float inactiveAlpha = 0.28f;   // how much of the normal colour to render when disabled

        if (inactive && ui::theme().oneBit)
        {
            // 1-bit: an inactive cell is a dim frame with its content drawn
            // as an outline in the dim role. No fades, no greys.
            const auto& T = ui::theme();
            g.setColour (T.cellEmpty);
            g.drawRect (r, 1);
            g.setColour (T.textDim);
            if (cell.actIndex >= 0)
            {
                g.setFont (ui::uiFont (22.0f, true));
                g.drawText (juce::String::charToString ((juce_wchar) ('A' + juce::jlimit (0, 15, cell.actIndex))),
                            r, juce::Justification::centred);
            }
            else if (cell.actIndex == gridtheory::kBlockCellBlank)
                g.drawLine ((float) r.getX() + 6, (float) r.getBottom() - 6,
                            (float) r.getRight() - 6, (float) r.getY() + 6, 1.4f);
        }
        else if (cell.actIndex >= 0)
        {
            auto fill = inactive ? stampFill.withAlpha (inactiveAlpha) : stampFill.get();
            drawStampCell (g, r.toFloat(), fill);
            g.setColour (inactive ? ui::theme().textDim : stampText.get());
            // Big, bold letter — was 14pt regular; now 22pt bold so the Act
            // identity jumps out at a glance.
            g.setFont (ui::uiFont (22.0f, true));
            char c = (char) ('A' + juce::jlimit (0, 15, cell.actIndex));
            g.drawText (juce::String::charToString ((juce_wchar) c),
                        r, juce::Justification::centred);
        }
        else if (cell.actIndex == gridtheory::kBlockCellBlank)
        {
            // BLANK / silence — solid dark cell with a diagonal slash. Clearly
            // different from the dashed "empty (carry forward)" state.
            const auto& T = ui::theme();
            g.setColour (T.blankCell.withAlpha (inactive ? inactiveAlpha : 1.0f));
            g.fillRoundedRectangle (r.toFloat(), T.cellRadius);
            g.setColour (T.blankOutline);
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), T.cellRadius, 1.0f);
            // Slash
            g.setColour (T.blankGlyph.withAlpha (inactive ? 0.5f : 0.9f));
            g.drawLine ((float) r.getX() + 6, (float) r.getBottom() - 6,
                        (float) r.getRight() - 6, (float) r.getY() + 6, 1.4f);
        }
        else
        {
            // Empty — carry forward previous Act. Dashed outline + dot.
            drawEmptyCellOutline (g, r.toFloat(),
                                  inactive ? emptyOutline.withAlpha (0.35f) : emptyOutline.get());

            // Dot marker — much dimmer (or absent) for out-of-range cells
            if (! inactive)
            {
                g.setColour (labelMuted);
                g.setFont (ui::uiFont (14.0f));
                g.drawText (juce::String::charToString ((juce_wchar) 0xB7),
                            r, juce::Justification::centred);
            }
        }

        // Inactive cells also get a faint diagonal-hatch overlay so they're
        // unmistakably "off" regardless of their contents.
        if (inactive && ! ui::theme().oneBit)
        {
            g.setColour (ui::theme().cellFade);
            g.fillRoundedRectangle (r.toFloat(), ui::theme().cellRadius);
        }

        // Global playhead highlight (only visible on current page)
        if (cellGlobalIdx == playheadCell)
        {
            g.setColour (playheadOutln);
            g.drawRoundedRectangle (r.toFloat().expanded (1.0f, 1.0f), ui::theme().cellRadius + 1.0f, 1.5f);
        }

        // 1-bit: a stamped cell is solid ink, so marks on it are drawn in paper.
        const bool inkOnStamp = ui::theme().oneBit && ! inactive && cell.actIndex >= 0;

        // Transpose and the other per-cell changes ("+3", "-1o", "*").
        if (! cell.pLocks.empty())
        {
            g.setColour (inkOnStamp ? stampText.get() : ui::theme().cellLock);
            g.setFont (ui::font (ui::Role::Mono, 11.0f, true));
            g.drawText (gridtheory::lockSummary (cell.pLocks), r.reduced (3, 1).removeFromTop (14),
                        juce::Justification::topLeft, false);
        }

        // What happens next: "x2", ">3".
        if (gridtheory::followActive (cell.follow) && ! inactive)
        {
            // Beside a transpose tag there is room for the start of it only;
            // the hover text has it all.
            auto text = gridtheory::followSummary (cell.follow);
            auto top  = r.reduced (3, 1).removeFromTop (14);
            if (! cell.pLocks.empty())
            {
                text = cell.follow.plays > 1 ? "x" + juce::String (cell.follow.plays) : juce::String (">");
                top.removeFromLeft (top.getWidth() / 2);
            }
            g.setColour (cell.actIndex >= 0 ? stampText.get() : ui::theme().text);
            g.setFont (ui::fontToFit (ui::Role::Mono, 12.0f, true, text, top.getWidth()));
            g.drawText (text, top, juce::Justification::topRight, false);
        }

        // Trig condition glyph
        if (cell.trig.type != TrigConditionType::None)
        {
            const juce::String label = gridtheory::trigConditionLabel (cell.trig, true);
            g.setColour (inkOnStamp ? stampText.get() : trigColour.get());
            g.setFont (ui::font (ui::Role::Mono, 11.0f));
            g.drawText (label, r.withTrimmedTop (r.getHeight() - 17),
                        juce::Justification::centredBottom);
        }

        // Step number under cell
        bool hl = (cellGlobalIdx == playheadCell);
        juce::Colour numColour = hl ? playheadOutln.get()
                                    : (inactive ? (ui::theme().oneBit ? ui::theme().textDim
                                                                      : labelMuted.withAlpha (0.75f))
                                                : labelMuted.get());
        g.setColour (numColour);
        g.setFont (ui::font (ui::Role::Mono, 12.0f));
        g.drawText (juce::String (cellGlobalIdx + 1),
                    r.getX(), r.getBottom() + 2, r.getWidth(), 16,
                    juce::Justification::centred);
    }
}

void BlockComponent::resized() {}

void BlockComponent::mouseDown (const juce::MouseEvent& e)
{
    // Right-click on the "Block N" label area (top-left, above the len/rate
    // chips) — whole-Block menu: copy/paste, rename, transport direction.
    if (e.mods.isRightButtonDown() && e.x < kLabelWidth && e.y < 20)
    {
        juce::PopupMenu menu;
        auto& block = project.blocks[currentBlockIndex];
        menu.addSectionHeader ("Block " + juce::String (currentBlockIndex + 1)
                               + (block.name.isNotEmpty() ? ": " + block.name : ""));
        menu.addItem ("Copy",  [this] { if (onCopyBlock)  onCopyBlock (currentBlockIndex); });
        bool canPaste = hasBlockClipboard ? hasBlockClipboard() : false;
        menu.addItem ("Paste", canPaste, false,
                      [this] { if (onPasteBlock) onPasteBlock (currentBlockIndex); });
        menu.addItem (juce::String::fromUTF8 ("Rename\xe2\x80\xa6"),
                      [this] { promptRenameBlock(); });

        menu.addSeparator();
        menu.addSectionHeader ("Direction");
        for (const auto& t : gridtheory::kDirections)
        {
            menu.addItem (t.label, true, block.transportMode == t.mode,
                [this, tm = t.mode] {
                    if (onBeginEdit) onBeginEdit();
                    { ScopedStateLock sl (stateLock);
                      project.blocks[currentBlockIndex].transportMode = tm; }
                    repaint();
                    if (onBlockChanged) onBlockChanged();
                });
        }

        auto screen = e.getScreenPosition();
        menu.showMenuAsync (juce::PopupMenu::Options()
                              .withTargetComponent (this)
                              .withTargetScreenArea ({ screen.x, screen.y, 1, 1 }));
        return;
    }

    if (lengthChipBounds().contains (e.getPosition()))
    {
        showLengthMenu();
        return;
    }
    if (rateChipBounds().contains (e.getPosition()))
    {
        showRateMenu();
        return;
    }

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
    auto& block = project.blocks[currentBlockIndex];
    if (cellGlobal >= (int) block.cells.size()) return;
    auto& cell = block.cells[cellGlobal];

    if (e.mods.isRightButtonDown())
    {
        const auto at = e.getScreenPosition();
        buildCellMenu (cellGlobal).showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                                                      .withTargetScreenArea ({ at.x, at.y, 1, 1 }));
        return;
    }

    if (onBeginEdit) onBeginEdit();
    {
        ScopedStateLock sl (stateLock);
        // Left-click toggle: empty/blank → stamp active Act; same Act → empty; otherwise stamp.
        // A cell past the end of the Block is outside the sequence: a
        // click there stamps the Act AND grows the Block to include it
        // (length = number of Acts in the sequence, new Blocks start at 1),
        // instead of stamping a cell that silently never plays.
        if (cellGlobal >= block.length)
        {
            cell.actIndex   = activeActIndex;
            block.length    = juce::jlimit (1, 64, cellGlobal + 1);
            block.pageCount = juce::jlimit (1, 4, juce::jmax (block.pageCount, (block.length + 15) / 16));
        }
        else if (cell.actIndex < 0)
            cell.actIndex = activeActIndex;
        else if (cell.actIndex == activeActIndex)
            gridtheory::removeBlockCell (block, cellGlobal);
        else
            cell.actIndex = activeActIndex;
    }

    showPageInRange();
    repaint();
    if (onBlockChanged) onBlockChanged();
}

// The Block can have got shorter than the page showing.
void BlockComponent::showPageInRange()
{
    currentPage = juce::jlimit (0, juce::jmax (0, project.blocks[(size_t) currentBlockIndex].pageCount - 1), currentPage);
}

void BlockComponent::removeCell (int cell)
{
    if (onBeginEdit) onBeginEdit();
    {
        ScopedStateLock sl (stateLock);
        gridtheory::removeBlockCell (project.blocks[(size_t) currentBlockIndex], cell);
    }
    showPageInRange();
    repaint();
    if (onBlockChanged) onBlockChanged();
}

juce::PopupMenu BlockComponent::buildCellMenu (int cell)
{
    juce::Component::SafePointer<BlockComponent> safe (this);
    const int block = currentBlockIndex;
    return gridtheory::buildBlockCellMenu (project, block, cell, [safe, block, cell] (std::function<void (BlockCell&)> edit)
    {
        if (safe == nullptr) return;
        auto& target = safe->project.blocks[(size_t) block].cells[(size_t) cell];
        auto copy = target;
        edit (copy);
        if (safe->onBeginEdit) safe->onBeginEdit();
        { ScopedStateLock sl (safe->stateLock); std::swap (target, copy); }
        safe->repaint();
        if (safe->onBlockChanged) safe->onBlockChanged();
    }, [safe, block, cell] { if (safe != nullptr && safe->currentBlockIndex == block) safe->removeCell (cell); });
}

void BlockComponent::showLengthMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Number of Acts");
    auto& block = project.blocks[currentBlockIndex];
    for (int n : { 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64 })
    {
        menu.addItem (juce::String (n), true, block.length == n,
                      [this, n]
                      {
                          if (onBeginEdit) onBeginEdit();
                          {
                              ScopedStateLock sl (stateLock);
                              auto& b = project.blocks[currentBlockIndex];
                              b.length    = n;
                              b.pageCount = juce::jmax (1, (n + 15) / 16);
                              if (currentPage >= b.pageCount) currentPage = b.pageCount - 1;
                          }
                          repaint();
                          if (onBlockChanged) onBlockChanged();
                      });
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
}

void BlockComponent::promptRenameBlock()
{
    auto currentName = project.blocks[currentBlockIndex].name;
    auto* aw = new juce::AlertWindow ("Rename Block",
                                      "Enter a new name for this Block:",
                                      juce::AlertWindow::NoIcon);
    aw->addTextEditor ("name", currentName);
    aw->addButton ("OK",     1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    aw->enterModalState (true,
        juce::ModalCallbackFunction::create (
            [safe = juce::Component::SafePointer<BlockComponent> (this), aw] (int result)
            {
                // A DAW can close the plugin editor while this modal is still
                // open, which destroys this component. The old callback held a
                // raw `this` and would then touch the stateLock reference
                // member, repaint() and the onBlockChanged std::function on
                // freed memory. `delete aw` still runs on every path, exactly
                // as it did before, so the bail-out cannot leak the window.
                if (safe == nullptr) { delete aw; return; }

                if (result == 1)
                {
                    auto n = aw->getTextEditorContents ("name").trim();
                    if (safe->onBeginEdit) safe->onBeginEdit();
                    {
                        ScopedStateLock sl (safe->stateLock);
                        safe->project.blocks[safe->currentBlockIndex].name = n;
                    }
                    safe->repaint();
                    if (safe->onBlockChanged) safe->onBlockChanged();
                }
                delete aw;
            }),
        true);
}

void BlockComponent::showRateMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Block cell rate");
    auto& block = project.blocks[currentBlockIndex];
    for (int d : { 1, 2, 4, 8, 16, 32 })
    {
        menu.addItem (rateDivisionLabel (d) + " per cell", true, block.seqRateDivision == d,
                      [this, d]
                      {
                          if (onBeginEdit) onBeginEdit();
                          {
                              ScopedStateLock sl (stateLock);
                              project.blocks[currentBlockIndex].seqRateDivision = d;
                          }
                          repaint();
                          if (onBlockChanged) onBlockChanged();
                      });
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
}
