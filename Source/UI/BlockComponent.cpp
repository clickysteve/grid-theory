// BlockComponent.cpp

#include "BlockComponent.h"
#include "ContextMenus.h"

using namespace gridtheory;

namespace
{
    constexpr int kCellsPerPage = 16;
    constexpr int kLabelWidth   = 68;
    constexpr int kPageTabW     = 24;
    constexpr int kPageTabH     = 16;
    constexpr int kConfigChipW  = 56;
    constexpr int kConfigChipH  = 16;
    constexpr int kConfigChipGap = 4;

    const juce::Colour bgColour      { 0xFF111111 };
    const juce::Colour stampFill     { 0xFFFF5A3C };
    const juce::Colour stampText     { 0xFF1A1A1A };
    const juce::Colour emptyOutline  { 0xFF3E3E3E };   // was 0xFF2A2A2A — brighter so steps are clearly separated
    const juce::Colour playheadOutln { 0xFFF5CB3A };
    const juce::Colour labelColour   { 0xFF888888 };
    const juce::Colour labelMuted    { 0xFF777777 };   // was 0xFF555555 — step numbers need to be legible
    const juce::Colour trigColour    { 0xFF85B7EB };
    const juce::Colour chipOutline   { 0xFF4A4A4A };
    const juce::Colour chipFill      { 0xFF242424 };
    const juce::Colour chipLabel     { 0xFFBBBBBB };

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
    g.setFont (juce::FontOptions (11.0f));
    {
        const auto& blk = project.blocks[currentBlockIndex];
        juce::String hdr = "Block " + juce::String (currentBlockIndex + 1);
        if (blk.name.isNotEmpty()) hdr += ": " + blk.name;
        g.drawText (hdr, 8, 2, kLabelWidth + 120, 16, juce::Justification::centredLeft);

        if (frozen)
        {
            // Ice-blue FROZEN badge next to the header — freeze used to be
            // invisible (the playhead just stopped), which read as broken.
            auto badge = juce::Rectangle<int> (kLabelWidth + 132, 2, 62, 16);
            g.setColour (juce::Colour (0xFF23404F));
            g.fillRoundedRectangle (badge.toFloat(), 3.0f);
            g.setColour (juce::Colour (0xFF7FD4FF));
            g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
            g.drawText ("FROZEN", badge, juce::Justification::centred);
        }
    }

    // Length + rate chips (left of the cells, below the "Block N" label)
    const auto& blockForChips = project.blocks[currentBlockIndex];
    auto drawChip = [&] (juce::Rectangle<int> r, juce::String label, juce::String value)
    {
        g.setColour (chipFill);
        g.fillRoundedRectangle (r.toFloat(), 3.0f);
        g.setColour (chipOutline);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 3.0f, 1.0f);

        auto inner = r.reduced (5, 0);
        g.setColour (labelMuted);
        g.setFont (juce::FontOptions (9.0f));
        g.drawText (label, inner, juce::Justification::centredLeft);
        g.setColour (chipLabel);
        g.setFont (juce::FontOptions (10.0f));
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
            if (isCurrent)
            {
                g.setColour (stampFill);
                g.fillRoundedRectangle (r.toFloat(), 3.0f);
                g.setColour (stampText);
            }
            else if (isUsable)
            {
                g.setColour (emptyOutline);
                g.drawRoundedRectangle (r.toFloat(), 3.0f, 1.0f);
                g.setColour (labelMuted);
            }
            else
            {
                // Inert tab — dimmer outline, dimmer text.
                g.setColour (emptyOutline.withAlpha (0.25f));
                g.drawRoundedRectangle (r.toFloat(), 3.0f, 1.0f);
                g.setColour (labelMuted.withAlpha (0.35f));
            }
            char c = (char) ('A' + p);
            g.setFont (juce::FontOptions (10.0f));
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

        if (cell.actIndex >= 0)
        {
            auto fill = inactive ? stampFill.withAlpha (inactiveAlpha) : stampFill;
            g.setColour (fill);
            g.fillRoundedRectangle (r.toFloat(), 3.0f);
            g.setColour (inactive ? stampText.withAlpha (0.5f) : stampText);
            // Big, bold letter — was 14pt regular; now 22pt bold so the Act
            // identity jumps out at a glance.
            g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
            char c = (char) ('A' + juce::jlimit (0, 15, cell.actIndex));
            g.drawText (juce::String::charToString ((juce_wchar) c),
                        r, juce::Justification::centred);
        }
        else if (cell.actIndex == gridtheory::kBlockCellBlank)
        {
            // BLANK / silence — solid dark cell with a diagonal slash. Clearly
            // different from the dashed "empty (carry forward)" state.
            g.setColour (juce::Colour (0xFF181818).withAlpha (inactive ? inactiveAlpha : 1.0f));
            g.fillRoundedRectangle (r.toFloat(), 3.0f);
            g.setColour (juce::Colour (0xFF3A3A3A));
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 3.0f, 1.0f);
            // Slash
            g.setColour (juce::Colour (0xFF555555).withAlpha (inactive ? 0.5f : 0.9f));
            g.drawLine ((float) r.getX() + 6, (float) r.getBottom() - 6,
                        (float) r.getRight() - 6, (float) r.getY() + 6, 1.4f);
        }
        else
        {
            // Empty — carry forward previous Act. Dashed outline + dot.
            juce::Path path;
            path.addRoundedRectangle (r.toFloat(), 3.0f);
            juce::PathStrokeType stroke (1.0f);
            float dashes[] = { 3.0f, 3.0f };
            juce::Path dashed;
            stroke.createDashedStroke (dashed, path, dashes, 2);
            g.setColour (inactive ? emptyOutline.withAlpha (0.35f) : emptyOutline);
            g.fillPath (dashed);

            // Dot marker — much dimmer (or absent) for out-of-range cells
            if (! inactive)
            {
                g.setColour (labelMuted);
                g.setFont (juce::FontOptions (14.0f));
                g.drawText (juce::String::charToString ((juce_wchar) 0xB7),
                            r, juce::Justification::centred);
            }
        }

        // Inactive cells also get a faint diagonal-hatch overlay so they're
        // unmistakably "off" regardless of their contents.
        if (inactive)
        {
            g.setColour (juce::Colour (0xFF0A0A0A).withAlpha (0.55f));
            g.fillRoundedRectangle (r.toFloat(), 3.0f);
        }

        // Global playhead highlight (only visible on current page)
        if (cellGlobalIdx == playheadCell)
        {
            g.setColour (playheadOutln);
            g.drawRoundedRectangle (r.toFloat().expanded (1.0f, 1.0f), 4.0f, 1.5f);
        }

        // Transpose and the other per-cell changes ("+3", "-1o", "*").
        if (! cell.pLocks.empty())
        {
            static const juce::Font lockFont (juce::FontOptions (9.0f, juce::Font::bold));
            g.setColour (juce::Colour (0xFFFFC46B));
            g.setFont (lockFont);
            g.drawText (gridtheory::lockSummary (cell.pLocks), r.reduced (3, 1).removeFromTop (11),
                        juce::Justification::topLeft, false);
        }

        // Trig condition glyph
        if (cell.trig.type != TrigConditionType::None)
        {
            const juce::String label = gridtheory::trigConditionLabel (cell.trig, true);
            g.setColour (trigColour);
            g.setFont (juce::FontOptions (9.0f));
            g.drawText (label, r.withTrimmedTop (r.getHeight() - 14),
                        juce::Justification::centredBottom);
        }

        // Step number under cell
        bool hl = (cellGlobalIdx == playheadCell);
        juce::Colour numColour = hl ? playheadOutln
                                    : (inactive ? labelMuted.withAlpha (0.4f) : labelMuted);
        g.setColour (numColour);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText (juce::String (cellGlobalIdx + 1),
                    r.getX(), r.getBottom() + 2, r.getWidth(), 14,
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
        menu.addSectionHeader ("Transport");
        struct TM { gridtheory::TransportMode m; const char* label; };
        static constexpr TM trs[] = {
            { gridtheory::TransportMode::Forward,  "Forward"  },
            { gridtheory::TransportMode::Reverse,  "Reverse"  },
            { gridtheory::TransportMode::PingPong, "Ping-pong"},
            { gridtheory::TransportMode::Random,   "Random"   },
        };
        for (const auto& t : trs)
        {
            menu.addItem (t.label, true, block.transportMode == t.m,
                [this, tm = t.m] {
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
        auto screenPos = e.getScreenPosition();
        juce::Rectangle<int> anchor (screenPos.x, screenPos.y, 1, 1);
        gridtheory::showBlockCellMenu (this, &cell, activeActIndex, &stateLock, [this]() {
            repaint();
            if (onBlockChanged) onBlockChanged();
        }, anchor);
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
            cell.actIndex = gridtheory::kBlockCellEmpty;
        else
            cell.actIndex = activeActIndex;
    }

    repaint();
    if (onBlockChanged) onBlockChanged();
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
