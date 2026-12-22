// ActsPanelComponent.cpp

#include "ActsPanelComponent.h"
#include "Theme.h"

using namespace gridtheory;

namespace
{
    constexpr int kChipCols = 2;         // 2 x 8 grid — 16 Acts total. Keeps chips square-ish in a narrow column.
    constexpr int kChipRows = 8;
    constexpr int kChipGap  = 4;
    constexpr int kHeaderH  = 22;
    constexpr int kChipRadius = 4;

    namespace ui = gridtheory::ui;
    const ui::ThemeColour bgColour        { &ui::Theme::actsBg };
    const ui::ThemeColour accentColour    { &ui::Theme::actCurrent };
    const ui::ThemeColour accentText      { &ui::Theme::actCurrentText };
    const ui::ThemeColour chipFill        { &ui::Theme::control };
    const ui::ThemeColour chipFillInUse   { &ui::Theme::actInUseFill };   // Acts referenced by the current Block
    const ui::ThemeColour outlineInUse    { &ui::Theme::actInUseLine };
    const ui::ThemeColour outlineUnused   { &ui::Theme::divider };
    const ui::ThemeColour labelColour     { &ui::Theme::textMuted };
    const ui::ThemeColour labelMuted      { &ui::Theme::textDim };
    const ui::ThemeColour labelInUse      { &ui::Theme::actInUseText };
}

ActsPanelComponent::ActsPanelComponent (gridtheory::Project& p) : project (p)
{
    // paint() opens with g.fillAll (bgColour) on every path and bgColour is
    // fully opaque, so this component really does cover its bounds. Marking it
    // opaque lets JUCE cut it out of the parent's clip region and skip one
    // full parent repaint per repaint of this panel.
    setOpaque (true);
    startTimerHz (15);
}

ActsPanelComponent::~ActsPanelComponent() = default;

void ActsPanelComponent::setCurrentActIndex (int idx)
{
    currentActIndex = juce::jlimit (0, (int) project.acts.size() - 1, idx);
    repaint();
}

void ActsPanelComponent::timerCallback()
{
    // This used to repaint unconditionally at 15Hz. The only reason the timer
    // exists is that the referenced-Act set changes from outside this
    // component (stamping cells in the Block strip), so compare that set plus
    // the two indices and repaint only when one of them actually moved.
    const bool safetyNet = (--safetyRepaintCountdown <= 0);
    const auto mask      = referencedActMask();
    const bool changed   = (currentActIndex   != lastPaintedActIndex)
                        || (currentBlockIndex != lastPaintedBlockIndex)
                        || (mask              != lastPaintedRefMask)
                        || queuedAct >= 0 || queuedAct != lastPaintedQueued;
    ++blink;

    if (! safetyNet && ! changed)
        return;

    if (safetyNet)
        safetyRepaintCountdown = 30;   // ~every two seconds at 15Hz

    lastPaintedActIndex   = currentActIndex;
    lastPaintedBlockIndex = currentBlockIndex;
    lastPaintedRefMask    = mask;
    lastPaintedQueued     = queuedAct;
    repaint();
}

juce::String ActsPanelComponent::getTooltip()
{
    auto pos = getMouseXYRelative();
    int idx  = chipAt (pos);
    if (idx < 0)
        return "Right-click an Act for copy/paste/rename. Cmd-C / Cmd-V duplicate the focused Act.";
    const auto& a = project.acts[idx];
    char c = (char) ('A' + idx);
    juce::String out = juce::String ("Act ") + juce::String::charToString ((juce_wchar) c);
    if (a.name.isNotEmpty() && a.name != juce::String::charToString ((juce_wchar) c))
        out += ": " + a.name;
    out += juce::String::fromUTF8 ("  \xe2\x80\x94  click to focus, right-click for copy/paste/rename");
    return out;
}

juce::uint32 ActsPanelComponent::referencedActMask() const
{
    // Single pass over the Block's 64 cells producing one bit per Act. This
    // replaces calling actIsReferencedInCurrentBlock() once per chip, which
    // re-walked all 64 cells for every one of the 16 chips.
    juce::uint32 mask = 0;
    const auto& block = project.blocks[(size_t) currentBlockIndex];
    for (const auto& cell : block.cells)
        if (cell.actIndex >= 0 && cell.actIndex < 32)
            mask |= (juce::uint32) 1 << cell.actIndex;
    return mask;
}

juce::Rectangle<int> ActsPanelComponent::chipBounds (int idx) const
{
    // Column-major: A..H in column 0, I..P in column 1. Each column runs top-to-bottom.
    int col = idx / kChipRows;
    int row = idx % kChipRows;

    int chipAreaW = getWidth();
    int chipAreaH = getHeight();

    int cw = (chipAreaW - (kChipCols + 1) * kChipGap) / kChipCols;
    if (cw < 12) cw = 12;
    constexpr int chipH = 28;

    // Vertical centring with a top safety margin so the "Acts" label (painted
    // by paint()) has room to sit just above the first chip row.
    int totalGridH = kChipRows * chipH + (kChipRows + 1) * kChipGap;
    int topMargin  = kHeaderH;
    int availH     = juce::jmax (0, chipAreaH - topMargin);
    int topOffset  = topMargin + juce::jmax (0, (availH - totalGridH) / 2);

    int x = kChipGap + col * (cw + kChipGap);
    int y = topOffset + kChipGap + row * (chipH + kChipGap);
    return { x, y, cw, chipH };
}

int ActsPanelComponent::chipAt (juce::Point<int> pos) const
{
    for (int i = 0; i < (int) project.acts.size(); ++i)
        if (chipBounds (i).contains (pos))
            return i;
    return -1;
}

void ActsPanelComponent::paint (juce::Graphics& g)
{
    g.fillAll (bgColour);

    // Acts label sits just above the first chip (vertical centering of the
    // chip grid is computed in chipBounds — derive the same Y offset here so
    // the label stays tucked against the first row no matter how tall the
    // panel is).
    auto firstChip = chipBounds (0);
    int labelY = juce::jmax (0, firstChip.getY() - kHeaderH + 2);
    g.setColour (labelColour);
    g.setFont   (ui::font (ui::Role::Caption, 13.0f));
    g.drawText  (ui::theme().oneBit ? "ACTS" : "Acts", 0, labelY, getWidth(), kHeaderH,
                 juce::Justification::centred);

    // Referenced-Act set computed ONCE for the whole paint. The old code asked
    // actIsReferencedInCurrentBlock() per chip, and each of those calls walked
    // all 64 Block cells, so a single paint did 1024 comparisons.
    bool referenced[16] = {};
    {
        const auto mask = referencedActMask();
        for (int i = 0; i < 16; ++i)
            referenced[i] = ((mask >> i) & 1u) != 0;
    }

    for (int i = 0; i < (int) project.acts.size(); ++i)
    {
        auto r = chipBounds (i);
        bool isCurrent = (i == currentActIndex);
        bool isInUse   = (i >= 0 && i < 16) && referenced[i];

        // Filled body
        if (isCurrent)
        {
            g.setColour (accentColour);
            g.fillRoundedRectangle (r.toFloat(), juce::jmin ((float) kChipRadius, ui::theme().cellRadius + 1.0f));
        }
        else
        {
            g.setColour (isInUse ? chipFillInUse : chipFill);
            g.fillRoundedRectangle (r.toFloat(), juce::jmin ((float) kChipRadius, ui::theme().cellRadius + 1.0f));
            if (isInUse)
            {
                g.setColour (outlineInUse);
                g.drawRoundedRectangle (r.toFloat().reduced (0.5f), juce::jmin ((float) kChipRadius, ui::theme().cellRadius + 1.0f), 1.0f);
            }
            else
            {
                g.setColour (outlineUnused);
                g.drawRoundedRectangle (r.toFloat().reduced (0.5f), juce::jmin ((float) kChipRadius, ui::theme().cellRadius + 1.0f), 1.0f);
            }
        }

        // Waiting for its moment to start: blinks.
        if (i == queuedAct && (blink / 4) % 2 == 0)
        {
            g.setColour (ui::theme().text);
            g.drawRect (r.expanded (1), 3);
        }

        // Label
        g.setColour (isCurrent ? accentText.get() : (isInUse ? labelInUse.get() : labelMuted.get()));
        g.setFont (ui::font (ui::Role::Mono, 15.0f, true));
        char c = (char) ('A' + i);
        g.drawText (juce::String (&c, 1), r, juce::Justification::centred);
    }
}

void ActsPanelComponent::resized() {}

void ActsPanelComponent::mouseDown (const juce::MouseEvent& e)
{
    int idx = chipAt (e.getPosition());
    if (idx < 0) return;

    // Right-click — copy/paste/rename menu for this Act.
    if (e.mods.isRightButtonDown())
    {
        juce::PopupMenu menu;
        const auto& act = project.acts[idx];
        char c = (char) ('A' + idx);
        juce::String hdr = juce::String ("Act ") + juce::String::charToString ((juce_wchar) c);
        if (act.name.isNotEmpty() && act.name != juce::String::charToString ((juce_wchar) c))
            hdr += ": " + act.name;
        menu.addSectionHeader (hdr);
        menu.addItem ("Copy",  [this, idx] { if (onCopyAct)  onCopyAct (idx); });
        bool canPaste = hasActClipboard ? hasActClipboard() : false;
        menu.addItem ("Paste", canPaste, false,
                      [this, idx] { if (onPasteAct) onPasteAct (idx); });
        menu.addItem (juce::String::fromUTF8 ("Rename\xe2\x80\xa6"),
                      [this, idx]
                      {
                          // Named first: MSVC reads `this` inside a nested
                          // lambda's init-capture as the outer lambda (C2440).
                          ActsPanelComponent* self = this;
                          auto* aw = new juce::AlertWindow (
                              "Rename Act",
                              "Enter a new name for this Act:",
                              juce::AlertWindow::NoIcon);
                          aw->addTextEditor ("name", project.acts[idx].name);
                          aw->addButton ("OK",     1, juce::KeyPress (juce::KeyPress::returnKey));
                          aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
                          aw->enterModalState (true,
                              juce::ModalCallbackFunction::create (
                                  [safe = juce::Component::SafePointer<ActsPanelComponent> (self),
                                   aw, idx] (int result)
                                  {
                                      // A DAW can close the plugin editor while
                                      // this modal is still open, destroying the
                                      // component; the old raw `this` capture
                                      // then called the onRenameAct / onBeginEdit
                                      // std::functions on freed memory.
                                      // `delete aw` still runs on every path.
                                      if (safe == nullptr) { delete aw; return; }

                                      if (result == 1 && safe->onRenameAct)
                                      {
                                          auto n = aw->getTextEditorContents ("name").trim();
                                          if (safe->onBeginEdit) safe->onBeginEdit();
                                          safe->onRenameAct (idx, n);
                                      }
                                      delete aw;
                                  }),
                              true);
                      });

        if (onLaunch)
        {
            juce::PopupMenu when;
            auto add = [&] (const char* text, gridtheory::Project::Launch l)
            { when.addItem (text, true, project.launch == l, [this, l] { onLaunch (l, project.launchCarryOn); }); };
            add ("At once", gridtheory::Project::Launch::Now);
            add ("On the next beat", gridtheory::Project::Launch::Beat);
            add ("On the next bar", gridtheory::Project::Launch::Bar);
            add ("When the pattern ends", gridtheory::Project::Launch::PatternEnd);
            when.addSeparator();
            when.addItem ("Go on from the same step", project.launch != gridtheory::Project::Launch::Now, project.launchCarryOn,
                          [this] { onLaunch (project.launch, ! project.launchCarryOn); });
            menu.addSeparator();
            menu.addSubMenu ("While playing, an Act you pick starts", when);
        }

        auto screen = e.getScreenPosition();
        menu.showMenuAsync (juce::PopupMenu::Options()
                              .withTargetComponent (this)
                              .withTargetScreenArea ({ screen.x, screen.y, 1, 1 }));
        return;
    }

    setCurrentActIndex (idx);
    if (onActSelected) onActSelected (idx);
}
