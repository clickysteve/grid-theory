// PluginEditor.cpp

#include "PluginEditor.h"
#include "Develop.h"
#include "ActVoices.h"
#include "MelodyTools.h"
#include "GridSplit.h"
#include "Palette.h"
#include "MidiExport.h"
#include "UI/ContextMenus.h"
#include "ScaleUtil.h"
#include "ScaleNames.h"
#include "ChordTrack.h"
#include "PatternHelpers.h"
#include "SeqHelpers.h"
#include "UI/Theme.h"
#include "Controllers/ControllerHub.h"

namespace
{
    // Per-Act step rate. Triplet divisions are encoded as multiples of 3 —
    // actStepPpq = 4 / seqRateDivision, so 24 == three-in-the-space-of-two
    // sixteenth notes, i.e. 1/16T. Steve asked specifically for triplets.
    struct RateEntry { int division; const char* label; };
    constexpr RateEntry kActRates[] = {
        {  4, "1/4"   },
        {  6, "1/4T"  },
        {  8, "1/8"   },
        { 12, "1/8T"  },
        { 16, "1/16"  },
        { 24, "1/16T" },
        { 32, "1/32"  },
        { 48, "1/32T" },
    };

    juce::String actRateLabel (int division)
    {
        for (auto& e : kActRates) if (e.division == division) return e.label;
        return "1/" + juce::String (division);
    }
}

namespace
{
    namespace ui = gridtheory::ui;
    const ui::ThemeColour bgColour        { &ui::Theme::windowBg };
    const ui::ThemeColour accentColour    { &ui::Theme::accent };
    const ui::ThemeColour textMutedColour { &ui::Theme::textMuted };

    class SimpleButtonLF : public juce::LookAndFeel_V4
    {
    public:
        SimpleButtonLF() { applyThemeColours(); }

        // Pushes the current theme into the JUCE colour IDs. Called again by
        // GridTheoryEditor::applyTheme after a theme switch.
        void applyThemeColours()
        {
            const auto& t = ui::theme();
            const bool classic = ui::themeIndex() == 0;
            setColour (juce::TextButton::buttonColourId,   t.control);
            setColour (juce::TextButton::buttonOnColourId, t.controlOn);
            setColour (juce::TextButton::textColourOffId,  t.controlText);
            setColour (juce::TextButton::textColourOnId,   t.controlOnText);

            // PopupMenu palette — matches the plugin chrome. Anything that calls
            // showMenuAsync while this LF is registered inherits the theme.
            setColour (juce::PopupMenu::backgroundColourId,              t.menuBg);
            setColour (juce::PopupMenu::textColourId,                    t.menuText);
            setColour (juce::PopupMenu::headerTextColourId,              t.accent);
            setColour (juce::PopupMenu::highlightedBackgroundColourId,   t.controlOn);
            setColour (juce::PopupMenu::highlightedTextColourId,         t.controlOnText);

            // AlertWindow (used for text entry — e.g. "rename drum lane")
            setColour (juce::AlertWindow::backgroundColourId,            t.menuBg);
            setColour (juce::AlertWindow::textColourId,                  t.menuText);
            setColour (juce::AlertWindow::outlineColourId,               t.menuOutline);

            setColour (juce::ComboBox::backgroundColourId,               t.control);
            setColour (juce::ComboBox::textColourId,                     t.menuText);
            setColour (juce::ComboBox::outlineColourId,                  t.controlBorder);
            setColour (juce::ComboBox::arrowColourId,                    classic ? t.accent : t.textMuted);

            setColour (juce::Slider::thumbColourId,                      t.accent);
            setColour (juce::Slider::trackColourId,                      t.sliderTrack);
            setColour (juce::Slider::backgroundColourId,                 t.sliderBg);
            setColour (juce::Slider::textBoxTextColourId,                t.menuText);
            setColour (juce::Slider::textBoxBackgroundColourId,          t.inset);
            setColour (juce::Slider::textBoxOutlineColourId,             t.controlBorder);

            setColour (juce::TextEditor::backgroundColourId,             t.inset);
            setColour (juce::TextEditor::textColourId,                   t.menuText);
            setColour (juce::TextEditor::highlightColourId,              classic ? t.accent : t.accent.withAlpha (0.4f));
            setColour (juce::TextEditor::outlineColourId,                t.menuOutline);
            setColour (juce::TextEditor::focusedOutlineColourId,         t.accent);

            // Colour IDs Classic never set: Classic keeps JUCE's own V4
            // values for them, the other themes take theme colours.
            const std::pair<int, juce::Colour> extras[] = {
                { juce::Label::textColourId, t.text },
                { juce::ListBox::backgroundColourId, t.inset },
                { juce::ToggleButton::textColourId, t.text },
                { juce::ToggleButton::tickColourId, t.accent },
                { juce::ToggleButton::tickDisabledColourId, t.textFaint },
                { juce::TooltipWindow::backgroundColourId, t.menuBg },
                { juce::TooltipWindow::textColourId, t.menuText },
                { juce::TooltipWindow::outlineColourId, t.menuOutline },
                { juce::ScrollBar::thumbColourId, t.sliderTrack },
                { juce::ResizableWindow::backgroundColourId, t.windowBg },
            };
            static const juce::LookAndFeel_V4 reference;
            for (const auto& [id, colour] : extras)
                setColour (id, classic ? reference.findColour (id) : colour);
        }

        // Default-sans text anywhere in the plugin picks up the theme face.
        juce::Typeface::Ptr getTypefaceForFont (const juce::Font& f) override
        {
            if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName())
                if (auto tf = ui::typefaceForDefaultSans (f.isBold()))
                    return tf;
            return LookAndFeel_V4::getTypefaceForFont (f);
        }

        // Tightens the row heights + uses a consistent font for the whole menu.
        // Non-classic themes hand out fonts that carry the theme typeface
        // explicitly: a Font resolved through the default-sans name caches its
        // typeface per Font object, so text could keep the previous theme's
        // face after a live switch.
        static juce::Font themed (float size, bool bold = false)
        {
            if (ui::themeIndex() == 0)
                return bold ? juce::Font (juce::FontOptions (size, juce::Font::bold))
                            : juce::Font (juce::FontOptions (size));
            return ui::uiFont (size, bold);
        }

        juce::Font getPopupMenuFont() override
        {
            return themed (15.0f);
        }

        juce::Font getComboBoxFont (juce::ComboBox&) override
        {
            return themed (15.0f);
        }

        juce::Font getLabelFont (juce::Label& l) override
        {
            // Respect explicitly-set small fonts (grid captions etc.); only
            // lift the default-sized ones.
            auto f = l.getFont();
            if (f.getHeight() < 12.0f)
                return f;
            return themed (14.0f);
        }

        juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override
        {
            return themed (juce::jmin (15.0f, (float) buttonHeight * 0.62f));
        }

        juce::Font getTabButtonFont (juce::TabBarButton&, float) override
        {
            return themed (15.0f);
        }

        // The stock width is measured in a font sized from the bar's depth.
        int getTabButtonBestWidth (juce::TabBarButton& b, int depth) override
        {
            if (! ui::theme().oneBit) return LookAndFeel_V4::getTabButtonBestWidth (b, depth);
            return juce::GlyphArrangement::getStringWidthInt (getTabButtonFont (b, (float) depth), b.getButtonText()) + 26;
        }

        // A mode button's colour (its buttonOnColourId, set from the theme's
        // note tokens); any other button: the theme's "on" ink.
        static juce::Colour modeTint (juce::Button& b)
        {
            return b.getProperties()["gtModeTint"] ? b.findColour (juce::TextButton::buttonOnColourId)
                                                   : ui::theme().controlOn;
        }
        // A dark mode colour as text: lifted towards the ink until it reads.
        static juce::Colour readable (juce::Colour c)
        {
            const auto& t = ui::theme();
            for (int i = 0; i < 12 && ui::contrastRatio (c, t.control) < 4.5f; ++i) c = c.interpolatedWith (t.controlText, 0.15f);
            return c;
        }
        // Text over a filled mode colour: paper when it reads, else black or
        // white, whichever contrasts more.
        static juce::Colour textOn (juce::Colour fill)
        {
            const auto paper = ui::theme().controlOnText;
            if (ui::contrastRatio (paper, fill) >= 3.0f) return paper;
            return ui::contrastRatio (juce::Colours::black, fill) >= ui::contrastRatio (juce::Colours::white, fill)
                       ? juce::Colours::black : juce::Colours::white;
        }

        // Button face per theme style (ui::ButtonStyle). Classic = rounded
        // chip with hover/press feedback.
        void drawButtonBackground (juce::Graphics& g, juce::Button& b,
                                   const juce::Colour& backgroundColour,
                                   bool shouldDrawButtonAsHighlighted,
                                   bool shouldDrawButtonAsDown) override
        {
            const auto& t = ui::theme();
            const float rad = t.controlRadius;
            auto r = b.getLocalBounds().toFloat().reduced (0.5f);
            auto base = backgroundColour;
            const bool on = b.getToggleState();

            // Bold look: a view's name is a word with a line under it.
            if (b.getProperties()["gtViewTab"] && t.bold)
            {
                if (on || shouldDrawButtonAsHighlighted || shouldDrawButtonAsDown)
                {
                    g.setColour (on ? t.accent : t.textDim);
                    g.fillRect (b.getLocalBounds().removeFromBottom (4));
                }
                return;
            }

            switch (t.buttonStyle)
            {
                case ui::ButtonStyle::Chip:
                {
                    if (shouldDrawButtonAsDown)             base = base.brighter (0.18f);
                    else if (shouldDrawButtonAsHighlighted) base = base.brighter (0.08f);
                    g.setColour (base);
                    g.fillRoundedRectangle (r, rad);
                    g.setColour (on ? base.brighter (0.3f) : t.controlBorder);
                    g.drawRoundedRectangle (r, rad, 1.0f);
                    break;
                }
                case ui::ButtonStyle::Outline:
                {
                    // GEM button: 1px ink frame on paper, inverted when on or
                    // held. Disabled = dotted frame (no greys in 1-bit).
                    // A mode button draws in its mode colour (ink unless the
                    // Custom palette gives the mode one).
                    const auto box = b.getLocalBounds();
                    const auto ink = modeTint (b);
                    if (on || shouldDrawButtonAsDown)
                    {
                        g.setColour (ink);
                        g.fillRect (box);
                    }
                    else
                    {
                        g.setColour (t.control);
                        g.fillRect (box);
                        // Disabled = no frame at all: it reads as a plain
                        // label, which is the strongest "not now" in 1-bit.
                        if (b.isEnabled())
                        {
                            g.setColour (b.getProperties()["gtModeTint"] ? ink : t.controlBorder);
                            g.drawRect (box, shouldDrawButtonAsHighlighted ? 3 : 2);
                        }
                    }
                    break;
                }
            }
        }

        void drawButtonText (juce::Graphics& g, juce::TextButton& b,
                             bool highlighted, bool down) override
        {
            if (ui::theme().buttonStyle != ui::ButtonStyle::Outline)
                return LookAndFeel_V4::drawButtonText (g, b, highlighted, down);

            // 1-bit: text is always full ink (disabled shows by losing the frame),
            // inverted while held.
            const bool inverted = b.getToggleState() || down;
            if (b.getProperties()["gtViewTab"] && ui::boldLook())
            {
                g.setFont (ui::uiFont ((bool) b.getProperties()["gtTight"] ? 19.0f : 23.0f, true));
                g.setColour (b.getToggleState() || highlighted ? ui::theme().text : ui::theme().textMuted);
                g.drawText (b.getButtonText(), b.getLocalBounds().withTrimmedBottom (6), juce::Justification::centred, false);
                return;
            }
            g.setFont (ui::fontToFit (ui::Role::Ui, getTextButtonFont (b, b.getHeight()).getHeight(), false,
                                      b.getButtonText(), b.getWidth() - 6));
            if (b.getProperties()["gtModeTint"])
                g.setColour (inverted ? textOn (modeTint (b)) : readable (modeTint (b)));
            else
                g.setColour (inverted ? ui::theme().controlOnText : ui::theme().controlText);
            g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (3, 0),
                              juce::Justification::centred, 1, 0.8f);
        }

        // 1-bit: no greys. A disabled combo keeps full-strength text in the
        // dim role and simply loses its frame.
        void drawComboBox (juce::Graphics& g, int width, int height, bool down,
                           int bx, int by, int bw, int bh, juce::ComboBox& box) override
        {
            const auto& t = ui::theme();
            if (! t.oneBit)
                return LookAndFeel_V4::drawComboBox (g, width, height, down, bx, by, bw, bh, box);

            const juce::Rectangle<int> r (0, 0, width, height);
            g.setColour (t.control);
            g.fillRect (r);
            const auto ink = box.isEnabled() ? t.controlBorder : t.textDim;
            if (box.isEnabled())
            {
                g.setColour (ink);
                g.drawRect (r, 2);
            }
            // Down-pointing pixel triangle.
            const int ax = width - 13, ay = height / 2 - 2;
            g.setColour (ink);
            for (int i = 0; i < 4; ++i)
                g.fillRect (ax + i, ay + i, 7 - 2 * i, 1);
        }

        // 1-bit tabs: flat, 2px frame, the front tab inverted. (V4 draws a
        // gradient, i.e. greys.)
        void drawTabButton (juce::TabBarButton& b, juce::Graphics& g, bool over, bool down) override
        {
            const auto& t = ui::theme();
            if (! t.oneBit)
                return LookAndFeel_V4::drawTabButton (b, g, over, down);
            const auto r = b.getActiveArea();
            const bool front = b.isFrontTab();
            g.setColour (front ? t.controlOn : t.control);
            g.fillRect (r);
            g.setColour (t.controlBorder);
            g.drawRect (r, over && ! front ? 3 : 2);
            g.setColour (front ? t.controlOnText : t.controlText);
            g.setFont (getTabButtonFont (b, (float) r.getHeight()));
            g.drawText (b.getButtonText(), r, juce::Justification::centred, false);
        }

        // 1-bit LinearBar (the GEN faders): a solid ink fill up to the value
        // inside a 2px frame. The value text is drawn by drawLabel below,
        // inverted where it crosses the fill.
        void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h,
                               float sliderPos, float minPos, float maxPos,
                               juce::Slider::SliderStyle style, juce::Slider& s) override
        {
            const auto& t = ui::theme();
            if (! t.oneBit || style != juce::Slider::LinearBar)
                return LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, sliderPos, minPos, maxPos, style, s);

            const juce::Rectangle<int> r (x, y, w, h);
            g.setColour (t.control);
            g.fillRect (r);
            g.setColour (s.isEnabled() ? t.text : t.textDim);
            g.fillRect (r.withRight (juce::jlimit (x, x + w, (int) sliderPos)));
            if (s.isEnabled())
                g.drawRect (s.getLocalBounds(), 2);
        }

        void drawLabel (juce::Graphics& g, juce::Label& label) override
        {
            const auto& t = ui::theme();
            if (t.oneBit && ! label.isBeingEdited())
                if (auto* s = dynamic_cast<juce::Slider*> (label.getParentComponent()))
                    if (s->getSliderStyle() == juce::Slider::LinearBar)
                    {
                        // Text over the LinearBar fill: ink on the ground,
                        // paper on the fill (the label is transparent and
                        // sits on top of the slider).
                        const int fillR = (int) std::lround (s->valueToProportionOfLength (s->getValue())
                                                             * (double) s->getWidth())
                                          - label.getX();
                        g.setFont (getLabelFont (label));
                        const auto area = getLabelBorderSize (label).subtractedFrom (label.getLocalBounds());
                        auto draw = [&] (juce::Colour c)
                        {
                            g.setColour (c);
                            g.drawFittedText (label.getText(), area, juce::Justification::centred, 1,
                                              label.getMinimumHorizontalScale());
                        };
                        draw (s->isEnabled() ? t.text : t.textDim);
                        if (fillR > 0)
                        {
                            juce::Graphics::ScopedSaveState ss (g);
                            g.reduceClipRegion (label.getLocalBounds().withRight (fillR));
                            draw (t.control);
                        }
                        return;
                    }

            if (! t.oneBit || label.isEnabled() || label.isBeingEdited())
                return LookAndFeel_V4::drawLabel (g, label);

            g.fillAll (label.findColour (juce::Label::backgroundColourId));
            g.setColour (t.textDim);
            g.setFont (getLabelFont (label));
            const auto area = getLabelBorderSize (label).subtractedFrom (label.getLocalBounds());
            g.drawFittedText (label.getText(), area, label.getJustificationType(),
                              juce::jmax (1, (int) ((float) area.getHeight() / g.getCurrentFont().getHeight())),
                              label.getMinimumHorizontalScale());
        }

        // Hover text: JUCE's own is a fixed 13 px bold.
        static juce::TextLayout tooltipLayout (const juce::String& text, juce::Colour c)
        {
            juce::AttributedString s;
            s.setJustification (juce::Justification::centredLeft);
            s.append (text, themed (14.5f), c);
            juce::TextLayout tl;
            tl.createLayoutWithBalancedLineLengths (s, 420.0f);
            return tl;
        }
        juce::Rectangle<int> getTooltipBounds (const juce::String& text, juce::Point<int> pos,
                                               juce::Rectangle<int> area) override
        {
            const auto tl = tooltipLayout (text, juce::Colours::black);
            const int w = (int) std::ceil (tl.getWidth()) + 18, h = (int) std::ceil (tl.getHeight()) + 12;
            return juce::Rectangle<int> (pos.x > area.getCentreX() ? pos.x - (w + 12) : pos.x + 24,
                                         pos.y > area.getCentreY() ? pos.y - (h + 6)  : pos.y + 6, w, h)
                       .constrainedWithin (area);
        }
        void drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h) override
        {
            g.fillAll (ui::theme().menuBg);
            g.setColour (ui::theme().menuOutline);
            g.drawRect (0, 0, w, h, ui::theme().oneBit ? 2 : 1);
            tooltipLayout (text, ui::theme().menuText)
                .draw (g, juce::Rectangle<int> (w, h).reduced (9, 6).toFloat());
        }

        void drawPopupMenuBackgroundWithOptions (juce::Graphics& g,
                                                 int width, int height,
                                                 const juce::PopupMenu::Options&) override
        {
            g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
            g.setColour (ui::theme().menuOutline);
            g.drawRect (0, 0, width, height, 1);
        }
    };

    // Every open window uses the same look, which is also JUCE's default one.
    // Only the last window to close may take it away.
    int openEditors = 0;
    // Counts theme and look changes, so that every open window follows one.
    int lookVersion = 0;

    SimpleButtonLF& sharedLF()
    {
        static SimpleButtonLF lf;
        return lf;
    }
}

GridTheoryEditor::GridTheoryEditor (GridTheoryProcessor& p)
    : AudioProcessorEditor (&p),
      processor            (p),
      actGrid              (p.getProject(), p.getStateLock()),
      seqViews             (p.getProject(), p.getStateLock(), p.getSequencer(), actGrid),
      blockView            (p.getProject(), p.getStateLock()),
      actsPanel            (p.getProject()),
      songView             (p.getProject(), p.getStateLock()),
      panicAttach          (p.parameters, "panic",       panicButton),
      muteAttach           (p.parameters, "globalMute",  muteButton),
      freezeAttach         (p.parameters, "blockFreeze", freezeButton)
{
    setSize (1020, 700);

    ui::loadSavedThemeOnce();
    sharedLF().applyThemeColours();

    // Applying the shared LookAndFeel to the editor (and to the global
    // default) ensures every PopupMenu — including submenus and ones opened
    // without an explicit target component — renders with the dark theme.
    setLookAndFeel (&sharedLF());
    ++openEditors;
    seenLookVersion = lookVersion;
    juce::LookAndFeel::setDefaultLookAndFeel (&sharedLF());
    // Member components may already have resolved default-sans fonts
    // against the previous default LookAndFeel; drop those so text picks up
    // the theme typeface (sharedLF().getTypefaceForFont).
    juce::Typeface::clearTypefaceCache();

    // Resizable with a corner grip. Permissive bounds; layout smooths the
    // pixel-jitter that used to plague the grid via cellBounds using integer
    // divisions that snap on resize.
    setResizable (true, true);
    setResizeLimits (820, 560, 2400, 1600);
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio (0.0);                 // no aspect lock
        c->setSizeLimits       (820, 560, 2400, 1600);
    }

    addAndMakeVisible (actGrid);
    addAndMakeVisible (blockView);
    addAndMakeVisible (actsPanel);
    addChildComponent (songView);   // hidden unless song mode is on

    auto stylise = [] (juce::Button& b, bool toggle = true)
    {
        b.setClickingTogglesState (toggle);
        b.setLookAndFeel (&sharedLF());
    };

    for (auto* b : { &panicButton, &muteButton, &freezeButton })
    {
        stylise (*b, true);
        addAndMakeVisible (b);
    }
    for (auto* b : { &toolsButton, &songButton, &blockButton, &seqOnButton,
                     static_cast<juce::TextButton*> (&midiButton),
                     static_cast<juce::TextButton*> (&fillButton) })
    {
        stylise (*b, false);
        addAndMakeVisible (b);
    }

    fillParam = processor.parameters.getParameter ("fill");
    fillButton.isFillOn = [this] { return fillParam != nullptr && fillParam->getValue() > 0.5f; };
    fillButton.setFill  = [this] (bool on)
    {
        if (fillParam == nullptr) return;
        fillParam->beginChangeGesture();
        fillParam->setValueNotifyingHost (on ? 1.0f : 0.0f);
        fillParam->endChangeGesture();
        fillButton.setToggleState (on, juce::dontSendNotification);
    };
    fillButton.setTooltip ("Fill: tap to latch, hold for a momentary fill. "
                           "Steps set to FILL only play while it is on; !FILL steps drop out.");

    // MIDI export: drag the chip into the DAW (drops the current Act as a
    // .mid), or click it for the scope menu incl. Save As.
    midiButton.onClick = [this] { showMidiExportMenu(); };
    midiButton.makeDragFile = [this] { return makeMidiDragFile(); };
    setMidiDrag (MidiWhat::Drawn, 1);
    for (auto* b : { &scrollUpBtn, &scrollDnBtn, &zoomInBtn, &zoomOutBtn, &nudgeLeftBtn, &nudgeRightBtn })
        addAndMakeVisible (b);   // GlyphButtons paint themselves (no LnF)
    for (auto* b : { &monoBtn, &polyBtn, &drumBtn, &arpBtn, &chordBtn })
    {
        stylise (*b, false);
        addAndMakeVisible (b);
    }
    // A selected mode button lights in the colour its notes are drawn in,
    // not the generic accent (applyModeButtonColours, again on theme change).
    for (auto* b : { &monoBtn, &polyBtn, &drumBtn, &arpBtn, &chordBtn })
        b->getProperties().set ("gtModeTint", true);
    applyModeButtonColours();
    for (auto* b : std::initializer_list<juce::TextButton*> { &scaleBtn, &keyBtn, &rateBtn, &feelBtn,
                     &lengthMinusBtn, &lengthBtn, &lengthPlusBtn,
                     &modeConfigBtn, &actMenuBtn, &octDownBtn, &octUpBtn, &makeBtn, &patternBtn, &moveBtn, &playBtn })
    {
        stylise (*b, false);
        addAndMakeVisible (b);
    }
    stylise (recButton, true);
    addAndMakeVisible (recButton);
    recButton.setTooltip ("Record from your MIDI keyboard. Playing: notes land on the "
                          "steps of the Act that is playing (overdub, quantised). "
                          "Stopped: step input, each note or chord fills the red "
                          "column and moves it on. Right-click: record what you do into the Song.");
    recButton.onClick = [this] { setRecordArmed (recButton.getToggleState()); };
    recButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xFFD7372E));

    stylise (followBtn, false);
    addAndMakeVisible (followBtn);
    followBtn.setTooltip ("Chords for the whole song: type them or pick them, "
                          "then let the other Acts follow");
    followBtn.onClick = [this] { showFollowMenu(); };

    stylise (valuesBtn, true);
    addAndMakeVisible (valuesBtn);
    valuesBtn.setTooltip ("Draw velocity, gate, chance, nudge, ratchet, conditions or a CC "
                          "across the steps, in a strip under the grid");
    valuesBtn.onClick = [this] { showValueStrip (valuesBtn.getToggleState()); };
    actGrid.onValueStripChanged = [this]
    {
        valuesBtn.setToggleState (actGrid.isValueStripVisible(), juce::dontSendNotification);
    };

    songButton.setToggleable (true);
    songButton.setClickingTogglesState (true);
    songButton.setToggleState (processor.getProject().songModeEnabled, juce::dontSendNotification);
    songButton.onClick = [this] {
        {
            ScopedStateLock sl (processor.getStateLock());
            processor.getProject().songModeEnabled = songButton.getToggleState();
        }
        showStrips();
        resized();                  // make room for / hide the Song strip
        processor.markStateDirty();
    };

    // Block region collapse/expand — purely visual; doesn't gate the Block
    // sequencer's playback (that's the SEQ button below).
    blockButton.setToggleable (true);
    blockButton.setClickingTogglesState (true);
    blockButton.setToggleState (processor.getProject().blockRegionVisible,
                                juce::dontSendNotification);
    blockButton.onClick = [this] {
        {
            ScopedStateLock sl (processor.getStateLock());
            processor.getProject().blockRegionVisible = blockButton.getToggleState();
        }
        showStrips();
        resized();                  // reclaim or restore the Block strip's row
        processor.markStateDirty();
    };

    // SEQ ON — when off, the Block sequencer is bypassed and only the
    // currently-focused Act loops. Lets the user edit / audition a single
    // Act without Block-driven switching getting in the way.
    seqOnButton.setToggleable (true);
    seqOnButton.setClickingTogglesState (true);
    seqOnButton.setToggleState (processor.getProject().blockSequencerEnabled,
                                juce::dontSendNotification);
    seqOnButton.setButtonText (
        processor.getProject().blockSequencerEnabled ? "SEQ ON" : "SEQ OFF");
    seqOnButton.onClick = [this] {
        bool on = seqOnButton.getToggleState();
        {
            ScopedStateLock sl (processor.getStateLock());
            processor.getProject().blockSequencerEnabled = on;
        }
        seqOnButton.setButtonText (on ? "SEQ ON" : "SEQ OFF");
        // When turning SEQ off, immediately point playback at the user's
        // editing focus — otherwise the engine keeps playing whatever the
        // Block last switched it to until the next user click.
        if (! on)
            processor.setCurrentActIndex (processor.getCurrentActIndex());
        processor.markStateDirty();
    };

    songView.setActiveBlock (processor.getCurrentBlockIndex());
    songView.onSongChanged  = [this] { processor.markStateDirty(); };
    songView.onBeginEdit    = [this] { processor.pushUndoSnapshot(); };
    showStrips();

    // Settings page — full-editor modal page, hidden by default. Clicking the
    // (now renamed) Settings button shows it; the panel calls onClose to hide.
    addChildComponent (settingsPanel);
    settingsPanel.setAlwaysOnTop (true);
    settingsPanel.onClose = [this] {
        settingsPanel.setVisible (false);
        // Refresh anything the user might have changed inside settings.
        refreshModeButtons();
        refreshScaleAndKeyButtons();
        refreshModeConfigButton();
        actGrid.repaint();
        blockView.repaint();
    };
    toolsButton.onClick = [this] {
        settingsPanel.setBounds (content.getLocalBounds());
        settingsPanel.setVisible (true);
        settingsPanel.toFront (true);
    };

    // Scroll buttons — slide the visible row window by a single scale degree
    // (smoother than the old per-octave jump). Hold Shift to jump a full
    // octave at once.
    scrollUpBtn.onClick = [this] {
        if (juce::ModifierKeys::getCurrentModifiers().isShiftDown())
            actGrid.shiftOctave (+1);
        else
            actGrid.shiftRows (+1);
    };
    scrollDnBtn.onClick = [this] {
        if (juce::ModifierKeys::getCurrentModifiers().isShiftDown())
            actGrid.shiftOctave (-1);
        else
            actGrid.shiftRows (-1);
    };

    // The whole Act an octave down or up (Act::octaveTranspose, at play time).
    auto moveOctave = [this] (int by)
    {
        const auto& now = processor.getProject().acts[(size_t) processor.getCurrentActIndex()];
        if (std::abs (now.octaveTranspose + by) > 4) return;
        processor.pushUndoSnapshot();
        {
            ScopedStateLock sl (processor.getStateLock());
            processor.getProject().acts[(size_t) processor.getCurrentActIndex()].octaveTranspose += by;
        }
        refreshScaleAndKeyButtons();
        actGrid.repaint();
        seqViews.repaint();
        processor.markStateDirty();
    };
    nudgeLeftBtn .onClick = [this] { nudgeSteps (-1); };
    nudgeRightBtn.onClick = [this] { nudgeSteps (+1); };
    nudgeLeftBtn .setTooltip ("Move every note one step left. What falls off the start comes back at the end. "
                              "With steps selected, only those move");
    nudgeRightBtn.setTooltip ("Move every note one step right. What falls off the end comes back at the start. "
                              "With steps selected, only those move");
    octDownBtn.onClick = [moveOctave] { moveOctave (-1); };
    octUpBtn  .onClick = [moveOctave] { moveOctave (+1); };
    octDownBtn.setTooltip ("Play this whole Act an octave lower");
    octUpBtn  .setTooltip ("Play this whole Act an octave higher");

    // Vertical zoom for the pitched grids — fewer visible rows = taller
    // cells. Also reachable with Cmd+scroll directly on the grid.
    zoomInBtn .onClick = [this] { actGrid.zoomRows (+1); seqViews.repaint(); };
    zoomOutBtn.onClick = [this] { actGrid.zoomRows (-1); seqViews.repaint(); };

    // ---- Inline ARP bar ----------------------------------------------------
    {
        addChildComponent (arpBarLabel);
        arpBarLabel.setFont (ui::font (ui::Role::Caption, 13.0f, true));
        arpBarLabel.setColour (juce::Label::textColourId, ui::theme().arpAccent);
        arpBarLabel.setJustificationType (juce::Justification::centredLeft);

        addChildComponent (arpPatternBox);
        struct PE { gridtheory::ArpPattern p; const char* label; };
        static constexpr PE patterns[] = {
            { gridtheory::ArpPattern::AsPlaced,   "As placed"    },
            { gridtheory::ArpPattern::Up,         "Up"           },
            { gridtheory::ArpPattern::Down,       "Down"         },
            { gridtheory::ArpPattern::UpDown,     "Up / Down"    },
            { gridtheory::ArpPattern::Random,     "Random"       },
            { gridtheory::ArpPattern::RandomWalk, "Random walk"  },
            { gridtheory::ArpPattern::Pedal,      "Pedal"        },
            { gridtheory::ArpPattern::Converge,   "Converge"     },
            { gridtheory::ArpPattern::Diverge,    "Diverge"      },
        };
        for (const auto& e : patterns)
            arpPatternBox.addItem (e.label, (int) e.p + 1);
        arpPatternBox.setTooltip ("Arp pattern: the order pool notes fire in");
        arpPatternBox.onChange = [this] {
            int id = arpPatternBox.getSelectedId();
            if (id <= 0) return;
            processor.pushUndoSnapshotCoalesced ("arpPattern");
            {
                ScopedStateLock sl (processor.getStateLock());
                processor.getProject().acts[processor.getCurrentActIndex()]
                    .arp.pattern = (gridtheory::ArpPattern) (id - 1);
            }
            actGrid.repaint();
            processor.markStateDirty();
        };

        addChildComponent (arpRateBox);
        struct AR { int division; const char* label; };
        static constexpr AR rates[] = {
            {  2, "1/2"   }, {  3, "1/2T"  }, {  4, "1/4"   }, {  6, "1/4T"  },
            {  8, "1/8"   }, { 12, "1/8T"  }, { 16, "1/16"  }, { 24, "1/16T" },
            { 32, "1/32"  }, { 48, "1/32T" },
        };
        for (const auto& r2 : rates)
            arpRateBox.addItem (r2.label, r2.division);
        arpRateBox.setTooltip ("Arp rate: fires per step derive from this vs the Act's step rate");
        arpRateBox.onChange = [this] {
            int id = arpRateBox.getSelectedId();
            if (id <= 0) return;
            processor.pushUndoSnapshotCoalesced ("arpRate");
            {
                ScopedStateLock sl (processor.getStateLock());
                processor.getProject().acts[processor.getCurrentActIndex()]
                    .arp.rateDivision = id;
            }
            actGrid.repaint();
            processor.markStateDirty();
        };

        addChildComponent (arpOctBox);
        for (int n : { 1, 2, 3, 4 })
            arpOctBox.addItem (juce::String (n) + (n == 1 ? " octave" : " octaves"), n);
        arpOctBox.setTooltip ("Octave range: how far the pool is stretched upward");
        arpOctBox.onChange = [this] {
            int id = arpOctBox.getSelectedId();
            if (id <= 0) return;
            processor.pushUndoSnapshotCoalesced ("arpOct");
            {
                ScopedStateLock sl (processor.getStateLock());
                processor.getProject().acts[processor.getCurrentActIndex()]
                    .arp.octaveRange = id;
            }
            actGrid.repaint();
            processor.markStateDirty();
        };

        addChildComponent (arpLatchBtn);
        arpLatchBtn.setClickingTogglesState (true);
        arpLatchBtn.setLookAndFeel (&sharedLF());
        arpLatchBtn.setTooltip ("Latch: released MIDI notes stay in the held-chord pool until a new press");
        arpLatchBtn.onClick = [this] {
            processor.getSequencer().setArpLatch (arpLatchBtn.getToggleState());
        };
    }

    // ---- Inline CHORD bar (Poly chord assist) -------------------------------
    // Chord mode as a separate grid is retired from the UI (the engine keeps
    // Mode::Chord for old sessions). Chords are now stamped INSIDE Poly:
    // assist on -> a click writes the whole diatonic stack as real notes.
    {
        chordBtn.setVisible (false);   // stays wired for legacy Mode::Chord acts

        addChildComponent (chordBarLabel);
        chordBarLabel.setFont (ui::font (ui::Role::Caption, 13.0f, true));
        chordBarLabel.setColour (juce::Label::textColourId, ui::theme().chordAccent);
        chordBarLabel.setJustificationType (juce::Justification::centredLeft);

        addChildComponent (chordVoicingBox);
        const char* voicings[] = { "Single notes", "Triads", "7th chords", "9th chords", "Sus2 chords", "Sus4 chords" };
        for (int i = 0; i < 6; ++i)
            chordVoicingBox.addItem (voicings[i], i + 1);
        chordVoicingBox.setTooltip ("What a click on the grid adds. A chord goes in as real notes, built up from the one you click "
                                    "and in the scale. Click it again to take it out. For one chord, right-click any note");
        chordVoicingBox.onChange = [this] {
            int id = chordVoicingBox.getSelectedId();
            if (id <= 0) return;
            {
                ScopedStateLock sl (processor.getStateLock());
                auto& pr = processor.getProject();
                pr.chordAssistOn = id > 1;
                if (id > 1) pr.chordAssistVoicing = id - 2;
            }
            refreshChordBar();
            actGrid.repaint();
            processor.markStateDirty();
        };

        addChildComponent (chordInversionBox);
        const char* inversions[] = { "Root", "1st inv", "2nd inv" };
        for (int i = 0; i < 3; ++i)
            chordInversionBox.addItem (inversions[i], i + 1);
        chordInversionBox.setTooltip ("Inversion: rotate the lowest chord tones up an octave");
        chordInversionBox.onChange = [this] {
            int id = chordInversionBox.getSelectedId();
            if (id <= 0) return;
            {
                ScopedStateLock sl (processor.getStateLock());
                processor.getProject().chordAssistInversion = id - 1;
            }
            actGrid.repaint();
            processor.markStateDirty();
        };
    }

    monoBtn .onClick = [this] { setMode (gridtheory::Mode::Mono); };
    polyBtn .onClick = [this] { setMode (gridtheory::Mode::Poly); };
    drumBtn .onClick = [this] { setMode (gridtheory::Mode::Drum); };
    arpBtn  .onClick = [this] { setMode (gridtheory::Mode::Arp); };
    chordBtn.onClick = [this] { setMode (gridtheory::Mode::Chord); };

    scaleBtn  .onClick = [this] { showScaleMenu(); };
    keyBtn    .onClick = [this] { showKeyMenu(); };
    rateBtn   .onClick = [this] { showRateMenu(); };
    feelBtn   .onClick = [this] { showFeelMenu(); };
    // Length stepper. Minus/Plus nudge by 1 each click (held for repeat via
    // setRepeatSpeed). Clicking the center text opens a numeric entry
    // dialog for direct input.
    auto setLength = [this] (int newLen)
    {
        newLen = juce::jlimit (1, 64, newLen);
        // Coalesced: holding the +/- chip repeats ~16x/sec — one snapshot
        // per gesture instead of one per fire, or Cmd-Z becomes a slog and
        // the 64-deep undo stack floods.
        processor.pushUndoSnapshotCoalesced ("actLength");
        {
            ScopedStateLock sl (processor.getStateLock());
            processor.getProject().acts[processor.getCurrentActIndex()].length = newLen;
        }
        refreshScaleAndKeyButtons();
        actGrid.repaint();
        processor.markStateDirty();
    };
    lengthMinusBtn.onClick = [this, setLength] {
        auto& a = processor.getProject().acts[processor.getCurrentActIndex()];
        setLength (a.length - 1);
    };
    lengthPlusBtn.onClick = [this, setLength] {
        auto& a = processor.getProject().acts[processor.getCurrentActIndex()];
        setLength (a.length + 1);
    };
    // Auto-repeat when the user holds down the +/− chips so dragging from
    // 16 → 64 doesn't require 48 clicks.
    lengthMinusBtn.setRepeatSpeed (220, 60);
    lengthPlusBtn .setRepeatSpeed (220, 60);

    lengthBtn.onClick = [this, setLength] { showLengthMenu(); juce::ignoreUnused (setLength); };

    actMenuBtn.onClick = [this] { showActMenu(); };
    modeConfigBtn.onClick = [this] {
        auto mode = processor.getProject().acts[processor.getCurrentActIndex()].mode;
        if      (mode == gridtheory::Mode::Chord) showChordMenu();
        else if (mode == gridtheory::Mode::Arp)   showArpMenu();
    };

    actsPanel.onActSelected = [this] (int idx) { setCurrentAct (idx); };
    actsPanel.addActItems   = [this] (juce::PopupMenu& m, int idx) { addActItems (m, idx); };
    actsPanel.onBeginEdit     = [this] { processor.pushUndoSnapshot(); };
    actsPanel.onRenameAct     = [this] (int idx, juce::String newName)
    {
        {
            ScopedStateLock sl (processor.getStateLock());
            if (idx >= 0 && idx < (int) processor.getProject().acts.size())
                processor.getProject().acts[idx].name = newName;
        }
        actsPanel.repaint();
        processor.markStateDirty();
    };

    for (int i = 0; i < gridtheory::kNumSeqViews; ++i)
    {
        auto& b = viewTabs[(size_t) i];
        static const char* tips[] = { "Grid: every step in columns",
                                      "Orbit: the pattern as rings, each as long as its own loop",
                                      "Dive: the Song, a Block, an Act and one step on one sheet. Scroll to zoom",
                                      "Ahead: what is about to play. Solid will sound, hollow will be skipped" };
        b.setButtonText (gridtheory::seqViewName (i));
        b.getProperties().set ("gtViewTab", true);
        b.setTooltip (tips[i]);
        b.setLookAndFeel (&sharedLF());
        b.onClick = [this, i] { setSeqView ((gridtheory::SeqView) i); };
        addAndMakeVisible (b);
    }
    dragBtn.setLookAndFeel (&sharedLF());
    dragBtn.setTooltip ("What dragging a note up or down changes, in all four views");
    dragBtn.onClick = [this] { buildDragMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&dragBtn)); };
    addAndMakeVisible (dragBtn);
    addChildComponent (seqViews);
    seqViews.onBeginEdit   = [this] { processor.pushUndoSnapshot(); };
    seqViews.onChanged     = [this] { processor.markStateDirty(); refreshInspector(); };
    seqViews.onPickAct     = [this] (int i) { setCurrentAct (i); };
    seqViews.onPickBlock   = [this] (int i)
    {
        if (i == processor.getCurrentBlockIndex()) return;
        processor.setCurrentBlockIndex (i);
        blockView.setCurrentBlockIndex (i);
        actsPanel.setCurrentBlockIndex (i);
    };
    seqViews.onPreviewNote = [this] (int ch, int pitch, float vel) { if (auditionOn) processor.auditionNote (ch, pitch, vel); };
    seqViews.onPress       = [this] (const juce::MouseEvent& e) { return tapMouse (e); };
    seqViews.onSongCellMenu  = [this] (int cell, juce::Point<int> at)
    { songView.buildCellMenu (cell).showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ at.x, at.y, 1, 1 })); };
    seqViews.onBlockCellMenu = [this] (int cell, juce::Point<int> at)
    { blockView.buildCellMenu (cell).showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ at.x, at.y, 1, 1 })); };

    actGrid.onChordStrip = [this] (int n) { openChords (n); };
    actGrid.onGridChanged = [this] { processor.markStateDirty(); refreshInspector(); };
    blockView.onBlockChanged = [this] { processor.markStateDirty(); };
    actGrid.onBeginEdit      = [this] { processor.pushUndoSnapshot(); };
    blockView.onBeginEdit    = [this] { processor.pushUndoSnapshot(); };
    blockView.onCopyBlock       = [this] (int idx) { processor.copyBlockToClipboard (idx); };
    blockView.onPasteBlock      = [this] (int idx) {
        processor.pasteBlockFromClipboard (idx);
        blockView.repaint();
    };
    blockView.hasBlockClipboard = [this] { return processor.hasBlockClipboard(); };

    actGrid.onPreviewNote = [this] (int ch, int pitch, float vel)
    {
        if (auditionOn) processor.auditionNote (ch, pitch, vel);
    };

    actGrid.setCurrentActIndex (processor.getCurrentActIndex());
    blockView.setCurrentBlockIndex (processor.getCurrentBlockIndex());
    actsPanel.setCurrentActIndex (processor.getCurrentActIndex());
    actsPanel.setCurrentBlockIndex (processor.getCurrentBlockIndex());

    // Copy/paste discoverability: ActsPanelComponent and BlockComponent are
    // juce::TooltipClient (per-cell tooltips) so we can't slap a static
    // setTooltip on them. Right-click menus already expose Copy/Paste, and
    // Cmd-C / Cmd-V are wired in keyPressed() — see the keyboard-shortcut
    // block lower down for the full list.
    blockView.setActiveAct (processor.getCurrentActIndex());

    refreshModeButtons();
    refreshScaleAndKeyButtons();
    refreshModeConfigButton();

    // Tooltips — kept short, factual. Hover delay set via TooltipWindow (500ms).
    panicButton   .setTooltip ("Panic: all MIDI notes off");
    muteButton    .setTooltip ("Global mute: suppress sequencer output");
    freezeButton  .setTooltip ("Freeze: hold the Block on its current cell while the playing Act keeps looping. Needs SEQ ON.");
    toolsButton   .setTooltip ("Settings: presets, MIDI, clock, display. LFOs are under Move in the left rail.");
    songButton    .setTooltip ("Song mode: the Song strip arranges Blocks over time. Toggles the strip AND song playback.");
    blockButton   .setTooltip ("Show / hide the Block strip (the Block arranges Acts). View only - playback is unaffected.");
    seqOnButton   .setTooltip ("SEQ ON: the Block strip drives Act switching. SEQ OFF: only the Act you are editing loops.");
    scrollUpBtn   .setTooltip ("Scroll grid up one row (Shift = octave, hold to repeat)");
    scrollDnBtn   .setTooltip ("Scroll grid down one row (Shift = octave, hold to repeat)");
    zoomInBtn     .setTooltip ("Taller rows (Cmd+scroll on the grid)");
    zoomOutBtn    .setTooltip ("More rows visible (Cmd+scroll on the grid)");
    scaleBtn      .setTooltip ("Scale for the current Act");
    keyBtn        .setTooltip ("Key / tonic for the current Act");
    rateBtn       .setTooltip ("Step rate for the current Act");
    feelBtn       .setTooltip ("Feel: velocity curve, jitter, swing, transport direction");
    lengthMinusBtn.setTooltip ("Decrement Act length (hold to repeat)");
    lengthBtn     .setTooltip ("Pick a common step count or enter a custom value (1-64)");
    lengthPlusBtn .setTooltip ("Increment Act length (hold to repeat)");
    modeConfigBtn .setTooltip ("Mode-specific settings (Chord voicing / Arp config)");
    monoBtn       .setTooltip ("Mono: single-note sequence");
    polyBtn       .setTooltip ("Poly: stacks notes per step");
    drumBtn       .setTooltip ("Drum: per-lane with MIDI notes & mute/solo");
    arpBtn        .setTooltip (juce::String::fromUTF8 (
        "Arp: sequences held-chord indices \xe2\x80\x94 play a chord into this track"));
    chordBtn      .setTooltip ("Chord: sequences scale-degree voicings");

    // Pick up keyboard shortcuts (Cmd-Z / Cmd-Shift-Z).
    setWantsKeyboardFocus (true);
    addKeyListener (this);

    // Hold-to-repeat on the step-and-hold controls: first fire after 350ms,
    // then every 80ms while held.
    for (auto* b : { &scrollUpBtn, &scrollDnBtn, &zoomInBtn, &zoomOutBtn, &nudgeLeftBtn, &nudgeRightBtn })
        b->setRepeatSpeed (350, 80);

    // ---- Rail TOOLS group -----------------------------------------------
    makeBtn.setTooltip ("Generator: writes melodies, basslines, acid lines, chords and beats for the open Act");
    makeBtn.onClick = [this] { toggleGenPanel(); };
    patternBtn.setTooltip ("Pattern: runs, arpeggios, answers, fills, mutate, humanize, transpose and more, for the open Act");
    patternBtn.onClick = [this] { showPatternToolsMenu(); };
    moveBtn.setTooltip ("Move: patterns that develop from pass to pass, Voices (separate loops and canons), LFOs and CC lanes");
    moveBtn.onClick = [this]
    {
        if (isModPageVisible())            setModPageVisible (false);
        else if (developPanel.isVisible()) toggleDevelopPanel();
        else                               showMoveMenu();
    };
    playBtn.setTooltip ("Play: a Launchpad on the screen, and Perform: effects you hold, scenes and launching");
    playBtn.onClick = [this]
    {
        if (padsPanel.isVisible())         togglePads();
        else if (performPanel.isVisible()) togglePerformPanel();
        else                               showPlayMenu();
    };

    // Hidden until MOD is pressed. Added before the re-parent block so it
    // scales with everything else.
    addChildComponent (lfoPanel);

    // GEN panel: hidden until Make > Generator opens it.
    addChildComponent (genPanel);
    genPanel.onChange = [this] (const gridtheory::GenSettings&) { runGenerator (GenAction::Tweak); };
    genPanel.onSpeed  = [this] (int choice)
    { setActRate (gridtheory::rateForSpeed (processor.getProject().acts[(size_t) processor.getCurrentActIndex()], choice)); };
    genPanel.onDice   = [this] { runGenerator (GenAction::Dice); };
    genPanel.onNext   = [this] { runGenerator (GenAction::Next); };
    genPanel.onThin   = [this] { runBeatDensity (true); };
    genPanel.onFill   = [this] { runBeatDensity (false); };
    genPanel.onMore   = [this] { showPatternToolsMenu (&genPanel.patternButton()); };
    genPanel.onHeightChanged = [this] { if (genPanel.isVisible()) layoutContent(); };
    genPanel.onNeedsMode = [this] (gridtheory::Mode m)
    {
        const auto g = genPanel.settings();
        setMode (m);
        storeGenSettings (processor.getCurrentActIndex(), g);
        refreshGenPanel();
        runGenerator (GenAction::Tweak);
    };
    genPanel.onClose  = [this] { toggleGenPanel(); };
    actGrid.onPress   = [this] (const juce::MouseEvent& e) { return tapMouse (e); };
    genPanel.onUnpinAll = [this] { unpinAll(); };
    genPanel.onLocksChanged = [this] (const gridtheory::GenSettings& g) { storeGenSettings (processor.getCurrentActIndex(), g); };
    genPanel.onLaneLock = [this] (int lane, bool locked)
    {
        processor.pushUndoSnapshot();
        {
            ScopedStateLock sl (processor.getStateLock());
            auto& ls = processor.getProject().acts[(size_t) processor.getCurrentActIndex()].drum.lanes;
            if (lane >= 0 && lane < (int) ls.size()) ls[(size_t) lane].genLocked = locked;
        }
        processor.markStateDirty();
        actGrid.repaint();
    };

    addChildComponent (voicesPanel);
    voicesPanel.onClose  = [this] { toggleVoicesPanel(); };
    voicesPanel.onChange = [this] (const gridtheory::ParamLoops& l, const gridtheory::VoicesPanel::Canon& c)
    {
        const int ai = processor.getCurrentActIndex();
        processor.pushUndoSnapshotCoalesced ("voices-" + juce::String (ai));
        {
            ScopedStateLock sl (processor.getStateLock());
            auto& a = processor.getProject().acts[(size_t) ai];
            a.loops = l;
            a.canon = c;
        }
        processor.markStateDirty();
        actGrid.repaint();
    };

    addChildComponent (developPanel);
    developPanel.onClose  = [this] { toggleDevelopPanel(); };
    developPanel.onKeep   = [this] { keepDeveloped(); };
    developPanel.onChange = [this] (const gridtheory::ActMotion& m, gridtheory::TransportMode d)
    {
        const int ai = processor.getCurrentActIndex();
        processor.pushUndoSnapshotCoalesced ("motion-" + juce::String (ai));
        {
            ScopedStateLock sl (processor.getStateLock());
            auto& a = processor.getProject().acts[(size_t) ai];
            a.motion = m;
            a.transportMode = d;
        }
        processor.markStateDirty();
        refreshDevelopPanel();
    refreshChordStrip();
        actGrid.repaint();
    };

    wirePerforming();

    addChildComponent (inspector);
    inspector.onEdit      = [this] (gridtheory::InspectorPanel::Field f, double v) { applyInspectorEdit (f, v); };
    inspector.onCondition = [this] (juce::Point<int> pos)
    {
        const auto f = actGrid.getFocus();
        if (f.step >= 0) actGrid.showConditionMenu (f.step, pos);
    };
    inspector.onClose     = [this] { toggleInspector(); };

    addChildComponent (padsPanel);
    padsPanel.onClose = [this] { togglePads(); };
    padsPanel.onWidthChanged = [this] { if (padsPanel.isVisible()) { layoutContent(); content.repaint(); } };
    actGrid.onFocusChanged = [this] { refreshInspector(); };
    actGrid.onInspect      = [this] { if (! inspector.isVisible()) toggleInspector(); };
    // So Return, Delete and the letter keys come here after a click on the
    // grid, rather than to whichever button was pressed last.
    actGrid.setWantsKeyboardFocus (true);

    // ---- UI scale plumbing ----
    // Every child added above is re-parented into `content`, which the
    // editor scales as one unit. Iterating child 0 repeatedly preserves
    // z-order; addChildComponent keeps each child's visibility flag.
    addAndMakeVisible (content);
    content.toBack();
    {
        // Collect-then-move: everything except the content holder and the
        // host-facing resize corner grip (which must stay in PHYSICAL editor
        // coords — JUCE re-attaches it via setResizeLimits, but don't rely
        // on that as the only thing keeping it un-scaled).
        juce::Array<juce::Component*> toMove;
        for (int i = 0; i < getNumChildComponents(); ++i)
        {
            auto* c = getChildComponent (i);
            if (c != &content
                && dynamic_cast<juce::ResizableCornerComponent*> (c) == nullptr)
                toMove.add (c);
        }
        for (auto* c : toMove)
            content.addChildComponent (c);   // preserves visibility + order
        for (int i = 0; i < getNumChildComponents(); ++i)
            if (auto* grip = dynamic_cast<juce::ResizableCornerComponent*> (getChildComponent (i)))
                grip->toFront (false);
    }
    applyUiScale();   // pick up a session-restored scale immediately

    // Resolve the freeze parameter ONCE. refreshNavAndTransportButtons runs on
    // every one of the 60 timer ticks per second and used to do a string-keyed
    // getRawParameterValue("blockFreeze") lookup each time; the returned
    // std::atomic<float>* is owned by the APVTS and stays valid for as long as
    // the processor does, so there is no reason to look it up more than once.
    blockFreezeParam = processor.parameters.getRawParameterValue ("blockFreeze");

    // Seed the project-swap poll. getStateVersion() is a free-running counter
    // that is only ever compared for INEQUALITY, so it must be sampled here
    // rather than assumed to start at zero.
    lastSeenStateVersion = processor.getStateVersion();
    lastSeenControllerEdit = processor.getControllerEditVersion();

    // Opening a window hands the Launchpad / LinnStrument to this instance,
    // so with several Grid Theory instances the hardware follows the one
    // you are looking at.
    processor.getControllers().claim();

    // Children created before setLookAndFeel (slider text boxes in the LFO
    // strips, combo boxes) cached the default LookAndFeel's colours; push the
    // themed ones through the whole tree once everything exists.
    if (ui::themeIndex() != 0)
        applyTheme();

    startTimerHz (60);
}

void GridTheoryEditor::handleTapTempo()
{
    // Drop taps older than 3 seconds so pauses reset the estimate.
    double nowMs = juce::Time::getMillisecondCounterHiRes();
    while (! tapTimestamps.empty() && nowMs - tapTimestamps.front() > 3000.0)
        tapTimestamps.erase (tapTimestamps.begin());
    tapTimestamps.push_back (nowMs);
    if (tapTimestamps.size() < 2) return;

    // Average the inter-tap intervals.
    double total = 0.0;
    for (size_t i = 1; i < tapTimestamps.size(); ++i)
        total += tapTimestamps[i] - tapTimestamps[i - 1];
    double avgMs = total / (double) (tapTimestamps.size() - 1);
    if (avgMs < 100.0) return;  // ignore ridiculously fast taps

    float bpm = (float) juce::jlimit (20.0, 300.0, 60000.0 / avgMs);
    {
        ScopedStateLock sl (processor.getStateLock());
        processor.getProject().internalBPM = bpm;
    }
    processor.markStateDirty();
}

bool GridTheoryEditor::keyPressed (const juce::KeyPress& k, juce::Component*)
{
    auto mods = k.getModifiers();
    if (! mods.isCommandDown() && tapKey (k)) return true;

    // Cmd-Z / Ctrl-Z — undo. The snapshot restores the whole Project (incl.
    // Act modes + chord-assist prefs), so refresh everything mode-dependent:
    // rail buttons, chip labels, and the ARP/CHORD strip (whose visibility
    // change also re-layouts the grid via refreshArpBar).
    if (k.getKeyCode() == 'Z' && mods.isCommandDown() && ! mods.isShiftDown())
    {
        if (processor.undo())
        {
            refreshAfterProjectSwap();
        }
        return true;
    }
    // Cmd-Shift-Z — redo
    if (k.getKeyCode() == 'Z' && mods.isCommandDown() && mods.isShiftDown())
    {
        if (processor.redo())
        {
            refreshAfterProjectSwap();
        }
        return true;
    }

    // Digits 1..4 — mode switch. ('5' / Chord mode is retired from the UI —
    // chords now live inside Poly via the assist bar.)
    if (! mods.isCommandDown() && ! mods.isShiftDown())
    {
        switch (k.getKeyCode())
        {
            case '1': setMode (gridtheory::Mode::Mono);  return true;
            case '2': setMode (gridtheory::Mode::Poly);  return true;
            case '3': setMode (gridtheory::Mode::Drum);  return true;
            case '4': setMode (gridtheory::Mode::Arp);   return true;

            // Checkpoint: keep this state / go back to it.
            case 'K': saveCheckpoint();                  return true;
            case 'R': returnToCheckpoint();              return true;

            // Hold to rub notes out; the timer sees the key come up.
            case 'E':
                if (actGrid.isVisible()) { eraseKeyHeld = true; actGrid.setEraserArmed (true); }
                return true;

            // Hold to go round a few steps.
            case 'L': beginHold();                       return true;

            // Tap a new rhythm; pin a note so nothing re-rolls it.
            // (Still down, that T is not a tap yet.)
            case 'T': startTap (Tap::What::Rhythm); tap.keyDown = true; return true;
            case 'P': if (! isModPageVisible()) actGrid.togglePin(); return true;
            default: break;
        }

        // Always ours, selection or not: passed on, the host would delete the
        // region or track instead.
        if (k.isKeyCode (juce::KeyPress::backspaceKey) || k.isKeyCode (juce::KeyPress::deleteKey))
        {
            if (! isModPageVisible()) actGrid.deleteSelected();
            return true;
        }
        if (k.isKeyCode (juce::KeyPress::returnKey) && (inspector.isVisible() || actGrid.getFocus().step >= 0))
        {
            toggleInspector();
            return true;
        }
        if (k.isKeyCode (juce::KeyPress::escapeKey) && seqViews.isVisible() && seqViews.goOut()) return true;
        if (k.isKeyCode (juce::KeyPress::escapeKey) && (actGrid.hasSelection() || actGrid.getFocus().step >= 0))
        {
            actGrid.clearSelection();
            actGrid.clearFocus();
            return true;
        }
    }

    // Shift-A..P — jump to Act.
    if (mods.isShiftDown() && ! mods.isCommandDown())
    {
        int code = k.getKeyCode();
        if (code >= 'A' && code <= 'P')
        {
            setCurrentAct (code - 'A');
            return true;
        }
    }

    // Cmd-C / Cmd-V — copy/paste current Act.
    if (mods.isCommandDown() && ! mods.isShiftDown() && k.getKeyCode() == 'C')
    {
        processor.copyActToClipboard (processor.getCurrentActIndex());
        return true;
    }
    if (mods.isCommandDown() && ! mods.isShiftDown() && k.getKeyCode() == 'V')
    {
        processor.pasteActFromClipboard (processor.getCurrentActIndex());
        actsReplaced();
        return true;
    }
    if (mods.isCommandDown() && ! mods.isShiftDown() && k.getKeyCode() == 'X')
    {
        cutAct (processor.getCurrentActIndex());
        return true;
    }

    // Cmd-Backspace — clear current Act's steps.
    if (mods.isCommandDown() && (k.getKeyCode() == juce::KeyPress::backspaceKey
                                 || k.getKeyCode() == juce::KeyPress::deleteKey))
    {
        processor.pushUndoSnapshot();
        {
            ScopedStateLock sl (processor.getStateLock());
            auto& a = processor.getProject().acts[processor.getCurrentActIndex()];
            for (auto& s : a.steps) s = gridtheory::GridStep{};
        }
        actGrid.repaint();
        processor.markStateDirty();
        return true;
    }

    return false;
}

GridTheoryEditor::~GridTheoryEditor()
{
    cancelTap();
    endHold();
    performPanel.letGo();
    processor.getSequencer().setMutesWait (false);
    processor.getControllers().setScreenState (-1, -1, -1, -1);
    for (auto* b : std::initializer_list<juce::TextButton*> { &panicButton, &muteButton, &freezeButton,
                     static_cast<juce::TextButton*> (&fillButton),
                     &toolsButton, &songButton, &blockButton, &seqOnButton,
                     &monoBtn, &polyBtn, &drumBtn, &arpBtn, &chordBtn,
                     &scaleBtn, &keyBtn, &rateBtn, &feelBtn,
                     &lengthMinusBtn, &lengthBtn, &lengthPlusBtn,
                     &modeConfigBtn, &valuesBtn, &actMenuBtn, &followBtn, &recButton, &arpLatchBtn, &octDownBtn, &octUpBtn,
                     &makeBtn, &patternBtn, &moveBtn, &playBtn, &dragBtn, &viewTabs[0], &viewTabs[1], &viewTabs[2], &viewTabs[3],
                     static_cast<juce::TextButton*> (&midiButton) })
        b->setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
    if (--openEditors == 0) juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    stopTimer();
}

void GridTheoryEditor::setCurrentAct (int idx)
{
    processor.setCurrentActIndex (idx);
    actGrid.setCurrentActIndex (idx);
    blockView.setActiveAct (idx);
    actsPanel.setCurrentActIndex (idx);
    // Keep the MOD page pointed at the Act the rest of the UI is showing —
    // otherwise it silently edits the LFOs of an Act the user left behind.
    if (lfoPanel.isVisible())
        lfoPanel.syncToCurrentAct();
    refreshModeButtons();
    refreshScaleAndKeyButtons();
    refreshModeConfigButton();
}

void GridTheoryEditor::setModPageVisible (bool shouldShow)
{
    if (shouldShow == lfoPanel.isVisible())
    {
        return;
    }

    if (shouldShow)
    {
        eraseKeyHeld = false;
        actGrid.setEraserArmed (false);

        lfoPanel.syncToCurrentAct();
        lfoPanel.setBounds (actGrid.getBounds());
        lfoPanel.setVisible (true);
        lfoPanel.toFront (false);
        // Hide the grid underneath rather than just covering it: the playhead
        // repaints its region at 60fps and there's no point burning that on
        // pixels nobody can see.
        actGrid.setVisible (false);
        seqViews.setVisible (false);
    }
    else
    {
        lfoPanel.setVisible (false);
        actGrid.setVisible (seqViews.getView() == gridtheory::SeqView::Grid);
        seqViews.setVisible (seqViews.getView() != gridtheory::SeqView::Grid);
    }

    refreshViewBar();
    refreshRailTools();
    resized();
}

// ----------------------------------------------------------------------------
// The four views of the sequence
// ----------------------------------------------------------------------------

void GridTheoryEditor::setSeqView (gridtheory::SeqView v)
{
    {
        ScopedStateLock sl (processor.getStateLock());
        processor.getProject().seqView = (int) v;
    }
    if (isModPageVisible()) setModPageVisible (false);
    if (seqViews.getView() != v) showSeqView();
    processor.markStateDirty();
}

void GridTheoryEditor::showSeqView()
{
    using gridtheory::SeqView;
    const auto v = (SeqView) juce::jlimit (0, gridtheory::kNumSeqViews - 1, processor.getProject().seqView);
    eraseKeyHeld = false;
    actGrid.setEraserArmed (false);
    seqViews.setView (v);
    showStrips();
    if (isModPageVisible()) seqViews.setVisible (false);
    else                    actGrid.setVisible (v == SeqView::Grid);
    refreshViewBar();
    layoutContent();
    content.repaint();
}

// Dive has the Song and the Blocks in it, so the strips give it their room.
void GridTheoryEditor::showStrips()
{
    const auto& p = processor.getProject();
    const bool dive = seqViews.getView() == gridtheory::SeqView::Dive;
    songView .setVisible (p.songModeEnabled && ! dive);
    blockView.setVisible (p.blockRegionVisible && ! dive);
}

void GridTheoryEditor::refreshViewBar()
{
    const auto& p = processor.getProject();
    const auto mode = p.acts[(size_t) processor.getCurrentActIndex()].mode;
    for (int i = 0; i < gridtheory::kNumSeqViews; ++i)
        viewTabs[(size_t) i].setToggleState (! isModPageVisible() && i == (int) seqViews.getView(), juce::dontSendNotification);
    dragBtn.setButtonText (juce::String ("Drag: ") + gridtheory::dragValueName (gridtheory::dragValueFor (p, mode)));
}

void GridTheoryEditor::setDragValue (gridtheory::DragValue v)
{
    {
        ScopedStateLock sl (processor.getStateLock());
        auto& p = processor.getProject();
        const auto mode = p.acts[(size_t) processor.getCurrentActIndex()].mode;
        if (mode == gridtheory::Mode::Mono || mode == gridtheory::Mode::Poly) p.dragPitched = (int) v;
        else                                                                 p.dragDrum = (int) v;
    }
    refreshViewBar();
    processor.markStateDirty();
}

juce::PopupMenu GridTheoryEditor::buildDragMenu()
{
    using namespace gridtheory;
    const auto& p = processor.getProject();
    const auto mode = p.acts[(size_t) processor.getCurrentActIndex()].mode;
    const auto now = dragValueFor (p, mode);
    juce::PopupMenu m;
    m.addSectionHeader ("Dragging a note up or down changes its");
    static const char* what[] = { "Pitch", "Level (how loud)", "Repeats inside the step", "Shape of the repeats (building up, dying away)", "Chance of playing" };
    for (int i = 0; i < kNumDragValues; ++i)
        if (dragOffered (mode, (DragValue) i))
            m.addItem (what[i], true, (DragValue) i == now,
                       [safe = juce::Component::SafePointer<GridTheoryEditor> (this), i] { if (safe != nullptr) safe->setDragValue ((DragValue) i); });
    return m;
}

void GridTheoryEditor::refreshScaleAndKeyButtons()
{
    auto& act = processor.getProject().acts[processor.getCurrentActIndex()];
    scaleBtn.setButtonText (gridtheory::scaleName (act.scale));
    int k = juce::jlimit (0, 11, act.key);
    keyBtn.setButtonText (gridtheory::keyName (k));
    rateBtn.setButtonText (actRateLabel (act.seqRateDivision));
    // Length stepper centre chip — show the raw number; "steps" label was
    // crowding the layout once the +/− chips landed beside it.
    lengthBtn .setButtonText (juce::String (juce::jlimit (1, 64, act.length)));

    {
        const int t = juce::jlimit (-4, 4, act.octaveTranspose);
        const auto now = t == 0 ? juce::String() : (t > 0 ? "+" : "") + juce::String (t);
        octDownBtn.setEnabled (t > -4);
        octUpBtn  .setEnabled (t < 4);
        genPanel.setSpeed (act);
        if (std::exchange (octaveText, now) != now) content.repaint (railShiftCapR);
    }
    if (actMenuFlashTicks == 0)
    {
        actMenuBtn.setButtonText ("Act...");
        actMenuBtn.setTooltip ("This Act: MIDI channel (" + juce::String (juce::jlimit (1, 16, act.midiChannel))
                               + "), clear, and the checkpoint");
    }
}

void GridTheoryEditor::showFeelMenu()
{
    using namespace gridtheory;
    auto& act = processor.getProject().acts[processor.getCurrentActIndex()];

    juce::PopupMenu menu;
    menu.addSectionHeader ("Feel");

    // Velocity curve
    juce::PopupMenu curveMenu;
    struct CV { VelocityCurve v; const char* label; };
    static constexpr CV curves[] = {
        { VelocityCurve::Linear,         "Linear"           },
        { VelocityCurve::Soft,           "Soft (lifts quiet)"},
        { VelocityCurve::Hard,           "Hard (drops quiet)"},
        { VelocityCurve::AccentOdd,      "Accent odd steps" },
        { VelocityCurve::AccentEven,     "Accent even steps"},
        { VelocityCurve::AccentDownbeat, "Accent downbeat"  },
    };
    for (auto& c : curves)
    {
        curveMenu.addItem (c.label, true, act.velocityCurve == c.v,
            [this, cv = c.v] {
                processor.pushUndoSnapshot();
                {
                    ScopedStateLock sl (processor.getStateLock());
                    processor.getProject().acts[processor.getCurrentActIndex()].velocityCurve = cv;
                }
                processor.markStateDirty();
            });
    }
    menu.addSubMenu ("Velocity curve", curveMenu);

    juce::PopupMenu jitterMenu;
    jitterMenu.addItem ("Off", true, std::abs (act.velocityJitter) < 0.01f,
        [this] {
            processor.pushUndoSnapshot();
            { ScopedStateLock sl (processor.getStateLock());
              processor.getProject().acts[processor.getCurrentActIndex()].velocityJitter = 0.0f; }
            processor.markStateDirty();
        });
    for (int p : { 10, 25, 50, 75, 100 })
    {
        float v = p / 100.0f;
        jitterMenu.addItem (juce::String (p) + "%", true,
                            std::abs (act.velocityJitter - v) < 0.01f,
                            [this, v] {
                                processor.pushUndoSnapshot();
                                { ScopedStateLock sl (processor.getStateLock());
                                  processor.getProject().acts[processor.getCurrentActIndex()].velocityJitter = v; }
                                processor.markStateDirty();
                            });
    }
    menu.addSubMenu ("Velocity jitter", jitterMenu);

    juce::PopupMenu swingMenu;
    swingMenu.addItem ("Straight", true, std::abs (act.microTiming) < 0.01f,
        [this] {
            processor.pushUndoSnapshot();
            { ScopedStateLock sl (processor.getStateLock());
              processor.getProject().acts[processor.getCurrentActIndex()].microTiming = 0.0f; }
            processor.markStateDirty();
        });
    for (int p : { 10, 25, 50, 66, 80 })
    {
        float v = p / 100.0f;
        swingMenu.addItem (juce::String (p) + "%", true,
                           std::abs (act.microTiming - v) < 0.01f,
                           [this, v] {
                               processor.pushUndoSnapshot();
                               { ScopedStateLock sl (processor.getStateLock());
                                 processor.getProject().acts[processor.getCurrentActIndex()].microTiming = v; }
                               processor.markStateDirty();
                           });
    }
    menu.addSubMenu ("Swing", swingMenu);

    if (act.mode == Mode::Mono)
    {
        juce::PopupMenu slides;
        for (const auto& [style, name] : { std::pair { (int) kSlideBend,   "Overlap + pitch-bend sweep" },
                                           std::pair { (int) kSlideLegato, "Overlap only (303, TD-3, mono synths with glide)" } })
            slides.addItem (name, true, act.slideStyle == style, [this, st = style]
            {
                processor.pushUndoSnapshot();
                { ScopedStateLock sl (processor.getStateLock());
                  processor.getProject().acts[(size_t) processor.getCurrentActIndex()].slideStyle = st; }
                processor.markStateDirty();
            });
        menu.addSubMenu ("Slides", slides);
    }

    menu.addSeparator();
    menu.addSectionHeader ("Direction");
    for (const auto& t : gridtheory::kDirections)
    {
        menu.addItem (t.label, true, ! act.motion.pathOn && act.transportMode == t.mode,
            [this, tm = t.mode] {
                processor.pushUndoSnapshot();
                { ScopedStateLock sl (processor.getStateLock());
                  auto& a = processor.getProject().acts[(size_t) processor.getCurrentActIndex()];
                  a.transportMode = tm;
                  a.motion.pathOn = false; }
                actGrid.repaint();
                processor.markStateDirty();
            });
    }
    menu.addItem ("Drawn path...", true, act.motion.pathOn, [this]
    {
        if (! developPanel.isVisible()) toggleDevelopPanel();
        developPanel.openPath();
    });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&feelBtn));
}

void GridTheoryEditor::refreshModeConfigButton()
{
    auto& act = processor.getProject().acts[processor.getCurrentActIndex()];
    switch (act.mode)
    {
        case gridtheory::Mode::Chord:
            modeConfigBtn.setButtonText (juce::String::fromUTF8 ("Chord\xe2\x80\xa6"));  // Chord…
            modeConfigBtn.setVisible (true);
            break;
        // Arp config lives on the inline ARP bar now — no dropdown needed.
        default:
            modeConfigBtn.setVisible (false);
            break;
    }
    refreshChordBar();   // visibility/values only — refreshArpBar re-layouts
    refreshArpBar();
}

void GridTheoryEditor::refreshChordBar()
{
    const auto& proj = processor.getProject();
    const auto& act  = proj.acts[processor.getCurrentActIndex()];
    const bool showChord = act.mode == gridtheory::Mode::Poly;

    for (auto* c : std::initializer_list<juce::Component*> {
             &chordBarLabel, &chordVoicingBox, &chordInversionBox })
        c->setVisible (showChord);

    if (showChord)
    {
        chordVoicingBox  .setSelectedId (proj.chordAssistOn ? juce::jlimit (0, 4, proj.chordAssistVoicing) + 2 : 1,
                                         juce::dontSendNotification);
        chordInversionBox.setSelectedId (juce::jlimit (0, 2, proj.chordAssistInversion) + 1,
                                         juce::dontSendNotification);
        chordInversionBox.setEnabled (proj.chordAssistOn);
    }
}

void GridTheoryEditor::refreshArpBar()
{
    const auto& act = processor.getProject().acts[processor.getCurrentActIndex()];
    const bool showArp = act.mode == gridtheory::Mode::Arp;

    for (auto* c : std::initializer_list<juce::Component*> {
             &arpBarLabel, &arpPatternBox, &arpRateBox, &arpOctBox, &arpLatchBtn })
        c->setVisible (showArp);

    if (showArp)
    {
        arpPatternBox.setSelectedId ((int) act.arp.pattern + 1, juce::dontSendNotification);
        arpRateBox   .setSelectedId (act.arp.rateDivision,      juce::dontSendNotification);
        if (arpRateBox.getSelectedId() <= 0)
            arpRateBox.setSelectedId (16, juce::dontSendNotification);
        arpOctBox    .setSelectedId (juce::jlimit (1, 4, act.arp.octaveRange),
                                     juce::dontSendNotification);
    }

    // The bar occupies a whole strip, so visibility changes shift the grid —
    // re-run layout and repaint the chrome. But ONLY when something that
    // actually affects the layout moved.
    //
    // layoutContent() is about 40 setBounds calls that cascade resized() into
    // every child, and the repaint below is a full-window invalidate. This
    // function is reachable from the 60Hz timerCallback (follow-active-Act ->
    // setCurrentAct -> refreshModeConfigButton -> here), so with "grid follows
    // active Act" on and a Block alternating two Acts at 1/16 the old
    // unconditional pair ran several complete layout passes per second. The
    // strip's geometry is decided entirely by the current Act's mode (see the
    // stripMode branch in layoutContent: Arp gets the ARP bar, Poly gets the
    // CHORD bar, everything else gets no strip at all), so if the mode and the
    // strip's visibility are both what they were last time, the layout is
    // already correct and the widget values set above have repainted
    // themselves. Switching between two Acts that share a mode is now free.
    const int modeNow = (int) act.mode;
    if (modeNow == arpBarLastMode && showArp == arpBarLastVisible)
        return;

    arpBarLastMode    = modeNow;
    arpBarLastVisible = showArp;

    layoutContent();
    content.repaint();
}

void GridTheoryEditor::refreshNavAndTransportButtons()
{
    // Zoom limits — grey the +/- out at the ends of the 8..21 row range.
    const auto& proj = processor.getProject();
    const auto& act  = proj.acts[processor.getCurrentActIndex()];
    const bool pitched = act.mode == gridtheory::Mode::Mono
                      || act.mode == gridtheory::Mode::Poly
                      || act.mode == gridtheory::Mode::Arp;
    const int rows = juce::jlimit (8, 21, proj.pitchedVisibleRows);
    zoomInBtn .setEnabled (pitched && rows > 8);
    zoomOutBtn.setEnabled (pitched && rows < 21);

    // Freeze only means something while the Block sequencer drives playback.
    freezeButton.setEnabled (proj.blockSequencerEnabled);

    // GEN variation run: ends as soon as anything else edits the Act (or
    // focus/mode moves). ~6 Hz is plenty; the signature walks 64 steps.
    if (variation.active && ++variationCheckTick >= 10)
    {
        variationCheckTick = 0;
        checkVariationStillValid();
    }
    drainRecording();

    if (++inspectorCheckTick >= 10)
    {
        inspectorCheckTick = 0;
        refreshInspector();   // catches undo, drags and menu edits; setData is change-gated
    }

    // Fill follows its parameter (host automation or a mapped controller can
    // move it), except while the button itself is held down.
    if (fillParam != nullptr && ! fillButton.isDown())
    {
        const bool on = fillParam->getValue() > 0.5f;
        if (fillButton.getToggleState() != on)
            fillButton.setToggleState (on, juce::dontSendNotification);
    }

    // FROZEN badge on the Block strip when the freeze is actually in effect.
    // Read through the pointer cached in the constructor: this runs 60 times a
    // second, and the old getRawParameterValue("blockFreeze") did a
    // string-keyed map lookup on every one of those ticks to arrive at the same
    // address. The null check is belt-and-braces for a renamed parameter ID.
    const bool frozen = proj.blockSequencerEnabled
        && blockFreezeParam != nullptr
        && blockFreezeParam->load() > 0.5f;
    blockView.setFrozen (frozen);
}

void GridTheoryEditor::showChordMenu()
{
    using namespace gridtheory;
    auto& act = processor.getProject().acts[processor.getCurrentActIndex()];

    juce::PopupMenu menu;
    menu.addSectionHeader ("Chord voicing");

    struct VItem { ChordVoicing v; const char* label; };
    static constexpr VItem voicings[] = {
        { ChordVoicing::Triad,      "Triad"      },
        { ChordVoicing::Seventh,    "7th"        },
        { ChordVoicing::Ninth,      "9th"        },
        { ChordVoicing::Eleventh,   "11th"       },
        { ChordVoicing::Thirteenth, "13th"       },
        { ChordVoicing::Sus2,       "sus2"       },
        { ChordVoicing::Sus4,       "sus4"       },
    };
    juce::PopupMenu voicingMenu;
    for (const auto& v : voicings)
    {
        voicingMenu.addItem (v.label, true, act.chord.voicing == v.v,
            [this, voicing = v.v] {
                {
                    ScopedStateLock sl (processor.getStateLock());
                    processor.getProject().acts[processor.getCurrentActIndex()].chord.voicing = voicing;
                }
                actGrid.repaint();
                processor.markStateDirty();
            });
    }
    menu.addSubMenu ("Voicing", voicingMenu);

    struct IItem { ChordInversion i; const char* label; };
    static constexpr IItem inversions[] = {
        { ChordInversion::Root,   "Root"   },
        { ChordInversion::First,  "1st"    },
        { ChordInversion::Second, "2nd"    },
        { ChordInversion::Third,  "3rd"    },
    };
    juce::PopupMenu invMenu;
    for (const auto& i : inversions)
    {
        invMenu.addItem (i.label, true, act.chord.inversion == i.i,
            [this, inv = i.i] {
                {
                    ScopedStateLock sl (processor.getStateLock());
                    processor.getProject().acts[processor.getCurrentActIndex()].chord.inversion = inv;
                }
                actGrid.repaint();
                processor.markStateDirty();
            });
    }
    menu.addSubMenu ("Inversion", invMenu);

    struct SItem { ChordSpread s; const char* label; };
    static constexpr SItem spreads[] = {
        { ChordSpread::Close, "Close" },
        { ChordSpread::Open,  "Open"  },
        { ChordSpread::Drop2, "Drop 2"},
        { ChordSpread::Drop3, "Drop 3"},
    };
    juce::PopupMenu spreadMenu;
    for (const auto& s : spreads)
    {
        spreadMenu.addItem (s.label, true, act.chord.spread == s.s,
            [this, sp = s.s] {
                {
                    ScopedStateLock sl (processor.getStateLock());
                    processor.getProject().acts[processor.getCurrentActIndex()].chord.spread = sp;
                }
                actGrid.repaint();
                processor.markStateDirty();
            });
    }
    menu.addSubMenu ("Spread", spreadMenu);

    // Root octave for chord progressions — each row's chord is built from
    // this octave upwards. Right-click a placed note to override on a
    // single step.
    juce::PopupMenu octaveMenu;
    int curOct = juce::jlimit (1, 7, act.chord.rootOctave);
    for (int o = 1; o <= 7; ++o)
    {
        octaveMenu.addItem ("Octave " + juce::String (o), true, curOct == o,
            [this, o] {
                {
                    ScopedStateLock sl (processor.getStateLock());
                    processor.getProject().acts[processor.getCurrentActIndex()].chord.rootOctave = o;
                }
                actGrid.repaint();
                processor.markStateDirty();
            });
    }
    menu.addSubMenu ("Root octave", octaveMenu);

    menu.addSeparator();
    menu.addItem ("Include extended degrees (bII/bIII/bVI/bVII)",
                  true, act.chord.includeExtendedDegrees,
                  [this] {
                      {
                          ScopedStateLock sl (processor.getStateLock());
                          auto& a = processor.getProject().acts[processor.getCurrentActIndex()];
                          a.chord.includeExtendedDegrees = ! a.chord.includeExtendedDegrees;
                      }
                      actGrid.repaint();
                      processor.markStateDirty();
                  });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&modeConfigBtn));
}

void GridTheoryEditor::showArpMenu()
{
    using namespace gridtheory;
    auto& act = processor.getProject().acts[processor.getCurrentActIndex()];

    juce::PopupMenu menu;
    menu.addSectionHeader ("Arp pattern");

    struct PE { ArpPattern p; const char* label; };
    static constexpr PE patterns[] = {
        { ArpPattern::AsPlaced,   "As placed (placement order)" },
        { ArpPattern::Up,         "Up"                          },
        { ArpPattern::Down,       "Down"                        },
        { ArpPattern::UpDown,     "Up / Down"                   },
        { ArpPattern::Random,     "Random"                      },
        { ArpPattern::RandomWalk, "Random walk (\xc2\xb1" "1)"  },
        { ArpPattern::Pedal,      "Pedal (root + walk)"         },
        { ArpPattern::Converge,   "Converge (outside-in)"       },
        { ArpPattern::Diverge,    "Diverge (inside-out)"        },
    };
    for (const auto& e : patterns)
    {
        menu.addItem (juce::String::fromUTF8 (e.label), true, act.arp.pattern == e.p,
            [this, p = e.p] {
                processor.pushUndoSnapshot();
                {
                    ScopedStateLock sl (processor.getStateLock());
                    processor.getProject().acts[processor.getCurrentActIndex()].arp.pattern = p;
                }
                actGrid.repaint();
                processor.markStateDirty();
            });
    }

    menu.addSeparator();
    menu.addSectionHeader ("Octave range");
    for (int n : { 1, 2, 3, 4 })
    {
        menu.addItem (juce::String (n) + (n == 1 ? " octave" : " octaves"),
                      true, act.arp.octaveRange == n,
            [this, n] {
                processor.pushUndoSnapshot();
                {
                    ScopedStateLock sl (processor.getStateLock());
                    processor.getProject().acts[processor.getCurrentActIndex()].arp.octaveRange = n;
                }
                actGrid.repaint();
                processor.markStateDirty();
            });
    }

    menu.addSeparator();
    menu.addSectionHeader ("Arp rate");
    {
        // Same encoding the step-rate chip uses — see kActRates at the top
        // of this file. Triplets are the multiples-of-3 entries (6 / 12 / 24
        // / 48). When the arp rate equals the step rate we get one arp note
        // per step; faster ratios sub-divide each step into multiple fires.
        struct AR { int division; const char* label; };
        static constexpr AR rates[] = {
            {  2, "1/2"   },
            {  3, "1/2T"  },
            {  4, "1/4"   },
            {  6, "1/4T"  },
            {  8, "1/8"   },
            { 12, "1/8T"  },
            { 16, "1/16"  },
            { 24, "1/16T" },
            { 32, "1/32"  },
            { 48, "1/32T" },
        };
        for (const auto& e : rates)
        {
            menu.addItem (e.label, true, act.arp.rateDivision == e.division,
                [this, d = e.division] {
                    processor.pushUndoSnapshot();
                    {
                        ScopedStateLock sl (processor.getStateLock());
                        processor.getProject().acts[processor.getCurrentActIndex()].arp.rateDivision = d;
                    }
                    actGrid.repaint();
                    processor.markStateDirty();
                });
        }
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&modeConfigBtn));
}

void GridTheoryEditor::showLengthMenu()
{
    // Hybrid popup: common picks at the top (the everyday step counts) and
    // a "Custom…" item that opens a freeform text dialog for any value 1-64.
    // The +/− chips on either side of the centre still nudge by 1.
    auto& act = processor.getProject().acts[processor.getCurrentActIndex()];

    auto applyLength = [this] (int n)
    {
        n = juce::jlimit (1, 64, n);
        processor.pushUndoSnapshot();
        {
            ScopedStateLock sl (processor.getStateLock());
            processor.getProject().acts[processor.getCurrentActIndex()].length = n;
        }
        refreshScaleAndKeyButtons();
        actGrid.repaint();
        processor.markStateDirty();
    };

    juce::PopupMenu menu;
    menu.addSectionHeader ("Act length");
    for (int n : { 8, 16, 24, 32, 48, 64 })
    {
        menu.addItem (juce::String (n) + " steps", true, act.length == n,
                      [applyLength, n] { applyLength (n); });
    }
    menu.addSeparator();
    menu.addItem (juce::String::fromUTF8 ("Custom\xe2\x80\xa6"),
        [this, applyLength]
        {
            auto current = juce::String (
                processor.getProject().acts[processor.getCurrentActIndex()].length);
            auto* aw = new juce::AlertWindow ("Act length",
                                              "Enter step count (1-64):",
                                              juce::AlertWindow::NoIcon);
            aw->addTextEditor ("len", current);
            aw->addButton ("OK",     1, juce::KeyPress (juce::KeyPress::returnKey));
            aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            aw->enterModalState (true,
                juce::ModalCallbackFunction::create (
                    [aw, applyLength] (int result)
                    {
                        if (result == 1)
                            applyLength (aw->getTextEditorContents ("len").getIntValue());
                        delete aw;
                    }),
                true);
        });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&lengthBtn));
}

// ---------------------------------------------------------------------------
// The Act menu and the checkpoint
// ---------------------------------------------------------------------------

void GridTheoryEditor::showValueStrip (bool show)
{
    // In a small window with Song and Block open there is no room for it: say
    // so, rather than light a button that shows nothing.
    if (show && ! actGrid.isVisible()) setSeqView (gridtheory::SeqView::Grid);     // it belongs to the grid
    if (show && ! actGrid.valueStripFits())
    {
        valuesBtn.setToggleState (false, juce::dontSendNotification);
        juce::PopupMenu m;
        m.addSectionHeader ("No room for the value strip");
        m.addItem ("Hide the Block strip to fit it", blockButton.getToggleState(), false,
                   [safe = juce::Component::SafePointer<GridTheoryEditor> (this)]
        {
            if (safe == nullptr) return;
            safe->blockButton.triggerClick();
            safe->actGrid.setValueStripVisible (true);
        });
        m.addItem ("Or make the window taller", false, false, nullptr);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&valuesBtn));
        return;
    }
    actGrid.setValueStripVisible (show);
}

juce::PopupMenu GridTheoryEditor::buildActMenu()
{
    using namespace gridtheory;
    const auto& act = processor.getProject().acts[(size_t) processor.getCurrentActIndex()];
    juce::Component::SafePointer<GridTheoryEditor> safe (this);

    // Every item acts on the Act that is open when it is chosen.
    auto edit = [safe] (std::function<void (Act&)> fn)
    {
        return [safe, fn]
        {
            if (safe == nullptr) return;
            auto& proc = safe->processor;
            proc.pushUndoSnapshot();
            {
                ScopedStateLock sl (proc.getStateLock());
                fn (proc.getProject().acts[(size_t) proc.getCurrentActIndex()]);
            }
            safe->refreshScaleAndKeyButtons();
            safe->actGrid.repaint();
            proc.markStateDirty();
        };
    };

    juce::PopupMenu m;
    addUndoItems (m);
    m.addSectionHeader ("Act " + juce::String::charToString ((juce::juce_wchar) ('A' + processor.getCurrentActIndex())));
    addActItems (m, processor.getCurrentActIndex());
    juce::PopupMenu channels;
    for (int ch = 1; ch <= 16; ++ch)
        channels.addItem (juce::String (ch), true, act.midiChannel == ch, edit ([ch] (Act& a) { a.midiChannel = ch; }));
    m.addSubMenu ("MIDI channel: " + juce::String (juce::jlimit (1, 16, act.midiChannel)), channels);
    m.addItem ("Clear the notes showing", [safe] { if (safe != nullptr) safe->clearActNotes(); });

    m.addSectionHeader ("Checkpoint (everything, not just this Act)");
    m.addItem ("Save a checkpoint", [safe] { if (safe != nullptr) safe->saveCheckpoint(); });
    m.addItem (processor.hasCheckpoint() ? "Return to " + processor.getCheckpointTime().toString (false, true, false, true)
                                         : juce::String ("Return to checkpoint"),
               processor.hasCheckpoint(), false, [safe] { if (safe != nullptr) safe->returnToCheckpoint(); });

    return m;
}

void GridTheoryEditor::clearActNotes()
{
    processor.pushUndoSnapshot();
    {
        ScopedStateLock sl (processor.getStateLock());
        for (auto& s : processor.getProject().acts[(size_t) processor.getCurrentActIndex()].steps)
        {
            s.notes.clear();
            s.muted     = false;
            s.chordStab = false;
            s.ratchetCount = 1;
            s.ratchetSpan  = 1;
            s.pLocks.clear();
        }
        processor.getProject().acts[(size_t) processor.getCurrentActIndex()].arp.extraKeys = {};
    }
    actGrid.repaint();
    processor.markStateDirty();
}

void GridTheoryEditor::saveCheckpoint()
{
    processor.saveCheckpoint();
    flashActMenu ("Saved");
}

void GridTheoryEditor::returnToCheckpoint()
{
    if (! processor.returnToCheckpoint()) { flashActMenu ("None saved"); return; }
    refreshAfterProjectSwap();
    flashActMenu ("Restored");
}

void GridTheoryEditor::flashActMenu (const juce::String& text)
{
    actMenuFlashTicks = 75;   // 1.25 s of the 60 Hz timer
    actMenuBtn.setButtonText (text);
}

// ---------------------------------------------------------------------------
// Rail: Generator / Pattern / Move / Play
// ---------------------------------------------------------------------------

void GridTheoryEditor::showMoveMenu()
{
    juce::Component::SafePointer<GridTheoryEditor> safe (this);
    const bool ccShown = actGrid.isValueStripVisible() && actGrid.getStripTab() == ActGridComponent::kStripCc;
    juce::PopupMenu m;
    m.addItem ("Develop: drift, density, turns, rules", [safe] { if (safe != nullptr) safe->toggleDevelopPanel(); });
    const auto& act = processor.getProject().acts[(size_t) processor.getCurrentActIndex()];
    m.addItem ("Voices: separate loops and canons", gridtheory::actHasVoices (act), voicesPanel.isVisible(), [safe] { if (safe != nullptr) safe->toggleVoicesPanel(); });
    m.addItem ("LFOs", [safe] { if (safe != nullptr) safe->setModPageVisible (true); });
    m.addItem ("CC lanes", true, ccShown, [safe, ccShown]
    {
        if (safe == nullptr) return;
        safe->actGrid.setStripTab (ActGridComponent::kStripCc);
        safe->showValueStrip (! ccShown);
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&moveBtn));
}

void GridTheoryEditor::refreshRailTools()
{
    makeBtn.setToggleState (genPanel.isVisible(), juce::dontSendNotification);
    moveBtn.setToggleState (isModPageVisible() || voicesPanel.isVisible() || developPanel.isVisible(), juce::dontSendNotification);
    playBtn.setToggleState (padsPanel.isVisible() || performPanel.isVisible(), juce::dontSendNotification);
}

void GridTheoryEditor::setActRate (int division)
{
    using namespace gridtheory;
    auto& project = processor.getProject();
    auto& act = project.acts[(size_t) processor.getCurrentActIndex()];
    if (! isActRate (division) || act.seqRateDivision == division) return;
    const bool slower = division < act.seqRateDivision;
    processor.pushUndoSnapshot();
    {
        ScopedStateLock sl (processor.getStateLock());
        act.seqRateDivision = division;
    }
    refreshScaleAndKeyButtons();
    actGrid.repaint();
    seqViews.repaint();
    processor.markStateDirty();

    // In a Block the next cell cuts it off, which would sound like a bug.
    const double cells = actLength (act) * 4.0 / division
                       / blockCellPpq (project.blocks[(size_t) processor.getCurrentBlockIndex()], hostBars().barPpq);
    if (slower && project.blockSequencerEnabled && cells > 1.0 + 1.0e-6)
        actGrid.flash ("Now " + juce::String ((int) std::ceil (cells - 1.0e-6)) + " Block cells long: leave the cells after it empty");
}

void GridTheoryEditor::showRateMenu()
{
    juce::PopupMenu menu;
    auto& act = processor.getProject().acts[processor.getCurrentActIndex()];
    for (const auto& [text, rate] : { std::pair { "Half speed", act.seqRateDivision / 2 }, { "Double speed", act.seqRateDivision * 2 } })
        menu.addItem (text, gridtheory::isActRate (rate), false, [this, r = rate] { setActRate (r); });
    menu.addSectionHeader ("Act step rate");
    for (const auto& e : kActRates)
    {
        menu.addItem (e.label, true, act.seqRateDivision == e.division,
                      [this, div = e.division] { setActRate (div); });
    }
    menu.addSeparator();
    const char* why = splitBlocker (act);
    juce::String split ("Split steps");
    if (why != nullptr) split << " (" << why << ")";
    else                split << ": " << 2 * actLength (act) << " steps of " << actRateLabel (2 * act.seqRateDivision)
                              << ", same sound";
    const int actIdx = processor.getCurrentActIndex();
    auto safe = juce::Component::SafePointer<GridTheoryEditor> (this);
    menu.addItem (split, why == nullptr, false, [safe, actIdx]
    {
        if (safe != nullptr && safe->processor.getCurrentActIndex() == actIdx) safe->splitCurrentAct();
    });
    if (gridSplitOf (act) > 1)
        menu.addItem ("Swing and accents follow the original steps", true, true, [safe, actIdx]
        {
            if (safe == nullptr) return;
            safe->processor.pushUndoSnapshot();
            {
                ScopedStateLock sl (safe->processor.getStateLock());
                safe->processor.getProject().acts[(size_t) actIdx].gridSplit = 1;
            }
            safe->actGrid.repaint();
            safe->processor.markStateDirty();
        });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&rateBtn));
}

void GridTheoryEditor::splitCurrentAct()
{
    using namespace gridtheory;
    const auto idx = (size_t) processor.getCurrentActIndex();
    auto& project = processor.getProject();
    if (splitBlocker (project.acts[idx]) != nullptr) return;
    processor.pushUndoSnapshot();

    // Copied and split outside the state lock, then swapped in: the audio
    // thread waits on that lock.
    auto work = std::make_unique<gridtheory::Act>();
    bool cellLocks = false;
    {
        ScopedStateLock sl (processor.getStateLock());
        *work = project.acts[idx];
        cellLocks = cellsLockGate (project);
    }
    splitSteps (*work, cellLocks);
    {
        ScopedStateLock sl (processor.getStateLock());
        std::swap (project.acts[idx].steps,    work->steps);
        std::swap (project.acts[idx].modeStash, work->modeStash);
        std::swap (project.acts[idx].drum,     work->drum);
        project.acts[idx].ccLanes         = work->ccLanes;
        project.acts[idx].loops           = work->loops;
        project.acts[idx].canon           = work->canon;
        project.acts[idx].length          = work->length;
        project.acts[idx].pageCount       = work->pageCount;
        project.acts[idx].seqRateDivision = work->seqRateDivision;
        project.acts[idx].gridSplit       = work->gridSplit;
    }
    actGrid.clearSelection();
    actGrid.clearFocus();
    refreshScaleAndKeyButtons();
    refreshInspector();
    actGrid.repaint();
    processor.markStateDirty();
}

void GridTheoryEditor::setMode (gridtheory::Mode mode)
{
    processor.setActMode (processor.getCurrentActIndex(), mode);
    actGrid.repaint();
    refreshModeButtons();
    refreshModeConfigButton();
}

void GridTheoryEditor::refreshAfterProjectSwap()
{
    // Undo/redo swapped the steps under any variation run: drop it now
    // rather than on the next timer check.
    checkVariationStillValid();

    // Called whenever the WHOLE Project is replaced under the UI: undo, redo,
    // a preset load, or the host pushing state in via setStateInformation (the
    // last two arrive through the getStateVersion() poll in timerCallback).
    // Everything that caches project-derived state has to be re-read, so this
    // has to be safe to call at any moment, from any of those paths, with no
    // assumption about what changed. It only reads the Project and writes to
    // widgets, so it is idempotent and cheap to call spuriously.
    const auto& proj = processor.getProject();

    // The Act index itself can move (a preset stores its own focus Act), so
    // point the view components at whatever the processor now considers
    // current before anything below reads the "current Act". Clamped, because
    // setStateInformation writes currentActIndex straight out of session XML
    // without going through the clamping setter, and every read below indexes
    // the 16-element array unguarded. Deliberately does NOT call setCurrentAct:
    // that would write back into the processor and, with SEQ off, re-aim
    // playback, which is not this function's job.
    const int actIdx = juce::jlimit (0, (int) proj.acts.size() - 1,
                                     processor.getCurrentActIndex());
    actGrid  .setCurrentActIndex (actIdx);
    blockView.setActiveAct       (actIdx);
    actsPanel.setCurrentActIndex (actIdx);

    // SEQ / Song / Block chrome. This used to be left out entirely, so an undo
    // that restored a project with a different blockSequencerEnabled or
    // songModeEnabled silently changed what the engine did while the buttons
    // carried on showing the old state and the Song strip stayed on screen.
    // dontSendNotification throughout: these setters must not re-fire the
    // onClick handlers, which would write the value straight back into the
    // freshly-restored Project and mark it dirty.
    songButton .setToggleState (proj.songModeEnabled,        juce::dontSendNotification);
    blockButton.setToggleState (proj.blockRegionVisible,     juce::dontSendNotification);
    seqOnButton.setToggleState (proj.blockSequencerEnabled,  juce::dontSendNotification);
    seqOnButton.setButtonText  (proj.blockSequencerEnabled ? "SEQ ON" : "SEQ OFF");

    // Strip visibility. Both strips claim a horizontal band out of the main
    // area, so a change here moves the Act grid and needs a fresh layout pass;
    // when nothing moved, skip it (this runs off the 60Hz poll).
    const bool songWas = songView.isVisible(), blockWas = blockView.isVisible();
    showStrips();
    const bool visibilityChanged = songView.isVisible() != songWas || blockView.isVisible() != blockWas;
    // The view is a view: a project brings its own only when it is opened.
    if ((int) seqViews.getView() != proj.seqView) showSeqView();

    refreshModeButtons();
    refreshScaleAndKeyButtons();
    refreshModeConfigButton();   // re-labels the mode chip and re-tenants the strip
    if (lfoPanel.isVisible())
        lfoPanel.syncToCurrentAct();

    if (visibilityChanged)
    {
        layoutContent();
        content.repaint();
    }

    actGrid.repaint(); blockView.repaint(); actsPanel.repaint(); songView.repaint();
}

void GridTheoryEditor::refreshModeButtons()
{
    auto mode = processor.getProject().acts[processor.getCurrentActIndex()].mode;
    monoBtn .setToggleState (mode == gridtheory::Mode::Mono,  juce::dontSendNotification);
    polyBtn .setToggleState (mode == gridtheory::Mode::Poly,  juce::dontSendNotification);
    drumBtn .setToggleState (mode == gridtheory::Mode::Drum,  juce::dontSendNotification);
    arpBtn  .setToggleState (mode == gridtheory::Mode::Arp,   juce::dontSendNotification);
    chordBtn.setToggleState (mode == gridtheory::Mode::Chord, juce::dontSendNotification);
    monoBtn .setClickingTogglesState (true);
    polyBtn .setClickingTogglesState (true);
    drumBtn .setClickingTogglesState (true);
    arpBtn  .setClickingTogglesState (true);
    chordBtn.setClickingTogglesState (true);

    // Oct buttons / scroll arrows only meaningful for pitched modes — hidden
    // entirely in Drum (no octave concept) and in Chord (degree rows). Arp
    // v2 uses pitched rows like Poly, so scroll/transpose are valid there.
    bool pitched = (mode == gridtheory::Mode::Mono
                  || mode == gridtheory::Mode::Poly
                  || mode == gridtheory::Mode::Arp);
    scrollUpBtn   .setVisible (pitched);
    scrollDnBtn   .setVisible (pitched);
    zoomInBtn     .setVisible (pitched);
    zoomOutBtn    .setVisible (pitched);
    octDownBtn    .setVisible (pitched);
    octUpBtn      .setVisible (pitched);

    refreshGenPanel();
    refreshVoicesPanel();
    refreshInspector();
    refreshFollowButton();
    refreshViewBar();
}

// ----------------------------------------------------------------------------
// GEN — the pattern generators and transforms (Euclidean, randomise, mutate,
// humanize, pattern presets, reverse/invert/transpose/rotate).
//
// These were written in the 2026-07-30 creative-tools batch and built into a
// menu inside showToolsMenu(), but showToolsMenu() was never wired to anything
// (the Settings button opens SettingsPanel instead) — so the entire
// PatternHelpers library shipped completely unreachable from the UI. It gets
// its own rail button now, next to Erase and MOD, because generating and
// transforming a pattern is pattern-writing, not a setting.
// ----------------------------------------------------------------------------
bool GridTheoryEditor::transformAct (int actIdx, const std::function<void (gridtheory::Act&)>& fn,
                                     StepsBank* before, StepsBank* after,
                                     const char* coalesceUndoTag)
{
    auto& proc = processor;

    // Every guard runs BEFORE pushUndoSnapshot(), because that call also
    // clears the redo stack: bailing out after it would silently destroy the
    // user's redo history for an action that did nothing.
    //
    // The focus re-check matches the protocol
    // ActGridComponent::showSelectionMenu already uses: with "grid follows
    // active Act" on, the 60Hz timer can move focus while the menu sits open,
    // and applying to the Act that WAS selected would edit a pattern the user
    // can no longer see while the repaint below redraws a different one
    // ("GEN did nothing").
    auto& acts = proc.getProject().acts;
    if (actIdx < 0 || actIdx >= (int) acts.size())      return false;
    if (proc.getCurrentActIndex() != actIdx)            return false;

    // takes the lock itself, must stay outside ours
    if (coalesceUndoTag != nullptr) proc.pushUndoSnapshotCoalesced (coalesceUndoTag);
    else                            proc.pushUndoSnapshot();

    // Copy out, transform UNLOCKED, swap back. The audio thread spins on this
    // same lock in processBlock, so the critical section has to stay bounded:
    // rotateGrid allocates a 64-element vector and deep-copies it twice, and
    // the generators clear/push_back per step, none of which belongs under a
    // spinlock.
    //
    // Only the fields the helpers actually touch are copied: copying a whole
    // Act would drag in modeStash, which is five more full 64-step pattern
    // banks.
    gridtheory::Act work;
    {
        ScopedStateLock sl (proc.getStateLock());
        const auto& src = acts[(size_t) actIdx];
        work.mode   = src.mode;
        work.scale  = src.scale;
        work.key    = src.key;
        work.length = src.length;
        work.drum   = src.drum;
        work.gen    = src.gen;
        work.arp    = src.arp;
        work.steps  = src.steps;
    }

    fn (work);

    if (after != nullptr)
        *after = work.steps;     // copied outside the lock

    {
        ScopedStateLock sl (proc.getStateLock());
        // swap, not assign: a swap is pointer exchanges with no allocation,
        // and it defers freeing the old note vectors until `work` dies after
        // the lock has been released.
        std::swap (acts[(size_t) actIdx].steps, work.steps);
        acts[(size_t) actIdx].arp.extraKeys = work.arp.extraKeys;
        proc.getProject().hasInteracted = true;
    }

    if (before != nullptr)
        *before = std::move (work.steps);   // the swapped-out original

    actGrid.repaint();
    proc.markStateDirty();
    return true;
}

void GridTheoryEditor::applyVariation (int actIdx, const juce::String& label,
                                       std::function<void (gridtheory::Act&)> fn,
                                       const gridtheory::GenSettings* genBefore,
                                       const gridtheory::GenSettings* genAfter)
{
    StepsBank before, after;
    if (! transformAct (actIdx, fn, &before, &after))
        return;

    const auto mode = processor.getProject().acts[(size_t) actIdx].mode;

    // Continue the current run only if the pattern we just transformed is
    // exactly the version the run last showed. Anything else (another Act,
    // another mode, an edit in between) starts a fresh run whose original is
    // the pattern as it stood before this click.
    const bool continuing = variation.active
                         && variation.actIdx == actIdx
                         && variation.mode == mode
                         && stepsSignature (before) == variation.signature;
    if (! continuing)
    {
        variation          = {};
        variation.active   = true;
        variation.actIdx   = actIdx;
        variation.mode     = mode;
        variation.versions.push_back (std::move (before));
        variation.gens.push_back (genBefore != nullptr ? std::optional<gridtheory::GenSettings> (*genBefore)
                                                       : std::nullopt);
        variation.index    = 0;
    }

    // Rolling again from an earlier version branches: the later ones go.
    variation.versions.resize ((size_t) variation.index + 1);
    variation.gens.resize ((size_t) variation.index + 1);
    variation.versions.push_back (std::move (after));
    variation.gens.push_back (genAfter != nullptr ? std::optional<gridtheory::GenSettings> (*genAfter)
                                                  : std::nullopt);
    // Cap the history but always keep the original at [0].
    while ((int) variation.versions.size() > kMaxVariations)
    {
        variation.versions.erase (variation.versions.begin() + 1);
        variation.gens.erase (variation.gens.begin() + 1);
    }
    variation.index     = (int) variation.versions.size() - 1;
    variation.label     = label;
    variation.fn        = std::move (fn);
    variation.signature = stepsSignature (variation.versions.back());
}

void GridTheoryEditor::endVariation()
{
    variation = {};
}

void GridTheoryEditor::checkVariationStillValid()
{
    if (! variation.active) return;
    const auto& acts = processor.getProject().acts;
    // Read without the lock: the message thread is the only writer of steps.
    const bool valid = processor.getCurrentActIndex() == variation.actIdx
                    && variation.actIdx >= 0 && variation.actIdx < (int) acts.size()
                    && acts[(size_t) variation.actIdx].mode == variation.mode
                    && stepsSignature (acts[(size_t) variation.actIdx].steps)
                           == variation.signature;
    if (! valid)
        endVariation();
}

void GridTheoryEditor::toggleGenPanel()
{
    const bool show = ! genPanel.isVisible();
    if (show) closeDock();
    genPanel.setVisible (show);
    refreshRailTools();
    if (show) refreshGenPanel();
    layoutContent();
    content.repaint();
}

void GridTheoryEditor::unpinAll()
{
    processor.pushUndoSnapshot();
    {
        ScopedStateLock sl (processor.getStateLock());
        for (auto& st : processor.getProject().acts[(size_t) processor.getCurrentActIndex()].steps)
            for (auto& n : st.notes) n.pinned = false;
    }
    actGrid.repaint();
    processor.markStateDirty();
}

void GridTheoryEditor::toggleVoicesPanel()
{
    const bool show = ! voicesPanel.isVisible();
    if (show) closeDock();
    voicesPanel.setVisible (show);
    refreshRailTools();
    if (show) refreshVoicesPanel();
    layoutContent();
    content.repaint();
}

void GridTheoryEditor::closeDock()
{
    if (genPanel.isVisible())     toggleGenPanel();
    if (voicesPanel.isVisible())  toggleVoicesPanel();
    if (developPanel.isVisible()) toggleDevelopPanel();
    if (performPanel.isVisible()) togglePerformPanel();
}

void GridTheoryEditor::toggleDevelopPanel()
{
    const bool show = ! developPanel.isVisible();
    if (show) closeDock();
    developPanel.setVisible (show);
    refreshRailTools();
    if (show) refreshDevelopPanel();
    layoutContent();
    content.repaint();
}

void GridTheoryEditor::refreshDevelopPanel()
{
    if (! developPanel.isVisible()) return;
    const auto& acts = processor.getProject().acts;
    const auto& a = acts[(size_t) juce::jlimit (0, (int) acts.size() - 1, processor.getCurrentActIndex())];
    bool canKeep = gridtheory::driftOf (a) > 0.0f || std::abs (a.motion.density) > 0.0f || a.motion.turn != 0;
    if (a.mode == gridtheory::Mode::Drum) for (const auto& l : a.drum.lanes) canKeep = canKeep || l.turn != 0;
    const int len = gridtheory::rhythmLength (a), g = gridtheory::gridSplitOf (a);
    developPanel.setData (len % g == 0 ? len / g : len, a.motion, a.transportMode, canKeep);
}

// Writes the pass being heard into the grid.
void GridTheoryEditor::keepDeveloped()
{
    using namespace gridtheory;
    const int ai = processor.getCurrentActIndex();
    auto& seq = processor.getSequencer();
    // Worked out on a copy, outside the lock: the message thread is the only
    // one that changes steps.
    auto copy = std::make_unique<Act> (processor.getProject().acts[(size_t) ai]);
    const bool live = seq.isPlaying() && seq.getActiveActIndex() == ai;
    auto steps = developedSteps (*copy, live ? juce::jmax (0, seq.getHeardPass()) : copy->passBase);
    processor.pushUndoSnapshot();
    {
        ScopedStateLock sl (processor.getStateLock());
        auto& a = processor.getProject().acts[(size_t) ai];
        std::swap (a.steps, *steps);
        settleMotion (a);
    }
    processor.markStateDirty();
    refreshDevelopPanel();
    actGrid.repaint();
}

void GridTheoryEditor::beginHold()
{
    using namespace gridtheory;
    if (holdKeyAct >= 0 || isModPageVisible()) return;      // the key repeats while it is down
    const int ai = processor.getCurrentActIndex();
    auto& seq = processor.getSequencer();
    ScopedStateLock sl (processor.getStateLock());
    auto& a = processor.getProject().acts[(size_t) ai];
    const int len = rhythmLength (a);
    const int g = len % gridSplitOf (a) == 0 ? gridSplitOf (a) : 1;
    int from = 0, to = 0;
    if (! actGrid.getSelectedSteps (from, to))
    {
        const int beat = juce::jmax (1, a.seqRateDivision / 4);
        const int now  = seq.isPlaying() && seq.getActiveActIndex() == ai ? juce::jmax (0, seq.getCurrentActStep()) : 0;
        from = now / beat * beat;
        to   = from + beat - 1;
    }
    from = juce::jlimit (0, len - 1, from) / g;
    to   = juce::jlimit (0, len - 1, to) / g;
    a.holdFrom = from;
    a.holdLen  = to - from + 1;
    holdKeyAct = ai;
}

void GridTheoryEditor::endHold()
{
    if (holdKeyAct < 0) return;
    ScopedStateLock sl (processor.getStateLock());
    processor.getProject().acts[(size_t) holdKeyAct].holdLen = 0;
    holdKeyAct = -1;
}

void GridTheoryEditor::refreshVoicesPanel()
{
    if (! voicesPanel.isVisible()) return;
    const auto& acts = processor.getProject().acts;
    const auto& a = acts[(size_t) juce::jlimit (0, (int) acts.size() - 1, processor.getCurrentActIndex())];
    voicesPanel.setData (gridtheory::actHasVoices (a), gridtheory::actLength (a), a.loops, a.canon);
}

void GridTheoryEditor::nudgeSteps (int by)
{
    const auto range = selectedRange();
    transformAct (processor.getCurrentActIndex(), [range, by] (gridtheory::Act& a)
    {
        const int last = juce::jmin (range.to, gridtheory::actLength (a) - 1);
        if (range.isAll())            gridtheory::rotateGrid (a, by);
        else if (range.from < last)
        {
            const auto from = a.steps.begin() + range.from, end = a.steps.begin() + last + 1;
            std::rotate (from, by > 0 ? end - 1 : from + 1, end);
        }
    }, nullptr, nullptr, "nudge-steps");
    seqViews.repaint();
}

gridtheory::StepRange GridTheoryEditor::selectedRange() const
{
    gridtheory::StepRange r;
    int from = 0, to = 0;
    if (actGrid.getSelectedSteps (from, to)) r = { juce::jlimit (0, 63, from), juce::jlimit (0, 63, to) };
    return r;
}

std::function<void (gridtheory::Act&)> GridTheoryEditor::guarded (std::function<void (gridtheory::Act&)> fn,
                                                                  bool selectionOnly) const
{
    const auto range = selectionOnly ? selectedRange() : gridtheory::StepRange{};
    return [fn = std::move (fn), range] (gridtheory::Act& a)
    {
        const auto before = a.steps;
        fn (a);
        gridtheory::applyGenLocks (a, before, a.gen, range, false);
    };
}

void GridTheoryEditor::refreshGenPanel()
{
    if (! genPanel.isVisible()) return;
    using namespace gridtheory;
    const auto& acts = processor.getProject().acts;
    const int actIdx = juce::jlimit (0, (int) acts.size() - 1, processor.getCurrentActIndex());
    const auto& act  = acts[(size_t) actIdx];

    const auto kind = act.mode == Mode::Drum ? GeneratorPanel::Kind::Beat
                    : (act.mode == Mode::Mono || act.mode == Mode::Poly) ? GeneratorPanel::Kind::Melody
                    : GeneratorPanel::Kind::Unavailable;

    // Chord sources: other pitched Acts with notes in them.
    juce::StringArray names;
    std::vector<int>  idx;
    for (int i = 0; i < (int) acts.size(); ++i)
    {
        const auto& a = acts[(size_t) i];
        if (i == actIdx || ! (a.mode == Mode::Poly || a.mode == Mode::Mono)) continue;
        bool any = false;
        for (int s = 0; s < juce::jlimit (1, 64, a.length) && ! any; ++s)
            any = ! a.steps[(size_t) s].notes.empty();
        if (! any) continue;
        juce::String n = juce::String::charToString ((juce::juce_wchar) ('A' + i));
        if (a.name.isNotEmpty() && a.name != "Act") n << " " << a.name;
        names.add (n);
        idx.push_back (i);
    }
    std::vector<std::pair<juce::String, bool>> lanes;
    if (act.mode == Mode::Drum)
        for (const auto& l : act.drum.lanes) lanes.push_back ({ l.name, l.genLocked });
    genPanel.setLoopLength (actLength (act));
    genPanel.setTarget (kind, act.gen, names, idx, act.mode == Mode::Poly, lanes);
    genPanel.setSpeed (act);
}

void GridTheoryEditor::storeGenSettings (int actIdx, const gridtheory::GenSettings& g)
{
    auto& acts = processor.getProject().acts;
    if (actIdx < 0 || actIdx >= (int) acts.size()) return;
    {
        ScopedStateLock sl (processor.getStateLock());
        gridtheory::adoptGenSettings (acts[(size_t) actIdx], g);   // small: fine under the lock
    }
    processor.markStateDirty();
}

void GridTheoryEditor::runGenerator (GenAction how)
{
    using namespace gridtheory;
    auto& acts = processor.getProject().acts;
    const int actIdx = juce::jlimit (0, (int) acts.size() - 1, processor.getCurrentActIndex());
    const Mode mode = acts[(size_t) actIdx].mode;
    if (! (mode == Mode::Drum || mode == Mode::Mono || mode == Mode::Poly)) return;

    const GenSettings before = acts[(size_t) actIdx].gen;
    GenSettings g = genPanel.settings();
    if (how == GenAction::Dice)
    {
        g.seed = (juce::uint32) juce::Random::getSystemRandom().nextInt() | 1u;
        g.generation = 0;
        rollGenSettings (g, acts[(size_t) actIdx]);     // engines whose settings are the pattern
    }
    else if (how == GenAction::Next)
    {
        g.generation = juce::jmin (100000, g.generation + 1);
    }

    // Chords to follow, read now (bounded, allocation-free work: fine under
    // the lock) so the generator never touches another Act.
    std::shared_ptr<ChordMap> chords;
    if (mode != Mode::Drum && g.melFollowAct >= 0 && g.melFollowAct < (int) acts.size()
        && g.melFollowAct != actIdx)
    {
        chords = std::make_shared<ChordMap>();
        ScopedStateLock sl (processor.getStateLock());
        *chords = chordMapFromAct (acts[(size_t) g.melFollowAct],
                                   acts[(size_t) actIdx].seqRateDivision);
    }

    // A knob turn on a version the generator made re-renders that version in
    // place; anything else (DICE, NEXT, a first knob turn on a hand-written
    // pattern) adds a version. Changing what is locked or selected in between
    // starts over from the pattern as it stands.
    checkVariationStillValid();
    const auto range = selectedRange();
    const auto lockKey = genLockKey (acts[(size_t) actIdx], g, range);
    if (variation.active && variation.lockKey != lockKey) endVariation();
    const bool inPlace = how == GenAction::Tweak
                      && variation.active && variation.actIdx == actIdx && variation.mode == mode
                      && (size_t) variation.index < variation.gens.size()
                      && variation.gens[(size_t) variation.index].has_value();

    // What the locks protect: the pattern before this take, so sweeping a
    // knob down and up again cannot wear away the pitches or rhythm it keeps.
    std::shared_ptr<StepsBank> base;
    std::optional<GenSettings> baseGen;
    if (inPlace && variation.index > 0)
    {
        base    = std::make_shared<StepsBank> (variation.versions[(size_t) variation.index - 1]);
        baseGen = variation.gens[(size_t) variation.index - 1];
    }

    auto fn = [g, chords, range, base, baseGen] (Act& a)
    {
        const auto before = base != nullptr ? *base : a.steps;
        // Engines that write over part of what is there start from it again,
        // or a shape turned by hand would leave its old hits behind.
        if (base != nullptr && generatorNeedsBase (a, g))
        {
            a.steps = before;
            if (baseGen.has_value()) a.gen = *baseGen;
        }
        generateAct (a, g, chords.get());
        applyGenLocks (a, before, g, range);
    };

    const juce::String label = mode == Mode::Drum
        ? (g.drumEngine >= kEngineMap ? juce::String (g.drumEngine == kEngineMap ? "Style map" : g.drumEngine == kEngineShapes ? "Shapes" : "Counters")
         : g.drumEngine == 1 ? "Breakery: " + juce::String (breakeryRecipeName (g.brkRecipe))
                             : "Beat: " + juce::String (drumStyleName (g.drumStyle)))
        : juce::String (g.melRole == kRoleMuse ? "Muse" : g.melRole == kRoleShapes ? "Shapes" : g.melRole == kRoleAcid ? "Acid" : g.melRole == 1 ? "Bass" : g.melRole == 2 && mode == Mode::Poly ? "Chords" : "Melody");

    if (inPlace)
    {
        StepsBank after;
        if (! transformAct (actIdx, fn, nullptr, &after, "gen-tweak")) return;
        variation.signature = stepsSignature (after);
        variation.versions[(size_t) variation.index] = std::move (after);
        variation.gens[(size_t) variation.index] = g;
        variation.label = label;
    }
    else
    {
        applyVariation (actIdx, label, fn, &before, &g);
        if (! variation.active || variation.actIdx != actIdx) return;   // a guard bailed
    }
    variation.lockKey = lockKey;

    // A new line can sit outside the rows in view: bring it on screen.
    actGrid.scrollToShowNotes();

    // After the transform, so its undo snapshot holds the old knobs too.
    storeGenSettings (actIdx, g);
    if (how != GenAction::Tweak) refreshGenPanel();
}

void GridTheoryEditor::runBeatDensity (bool thin)
{
    using namespace gridtheory;
    const int actIdx = juce::jlimit (0, (int) processor.getProject().acts.size() - 1,
                                     processor.getCurrentActIndex());
    if (processor.getProject().acts[(size_t) actIdx].mode != Mode::Drum) return;
    applyVariation (actIdx, thin ? "Thin" : "Thicken", guarded ([thin] (Act& a)
    {
        // A fresh seed each run (message thread), so AGAIN thins or fills further.
        const auto seed = (juce::uint32) juce::Random::getSystemRandom().nextInt();
        if (thin) thinDrums (a, 0.35f, seed);
        else      fillDrums (a, 0.35f, seed);
    }, true));
}

void GridTheoryEditor::setRecordArmed (bool armed)
{
    cancelTap();
    recButton.setToggleState (armed, juce::dontSendNotification);
    processor.getSequencer().setRecordArmed (armed);
    recSnapshotTaken = false;
    recOpenAct.fill (-1);
    stepRecHeld = 0;
    if (armed)
    {
        // Step input starts at the inspected step when there is one.
        const auto f = actGrid.getFocus();
        stepRecCursor = f.step >= 0 ? f.step : 0;
    }
    actGrid.setRecordCursor (armed && ! processor.getSequencer().isPlaying() ? stepRecCursor : -1);
}

void GridTheoryEditor::drainRecording()
{
    using namespace gridtheory;
    if (tap.what != Tap::What::Off) { drainTaps(); return; }
    auto& seq = processor.getSequencer();
    const bool armed = seq.isRecordArmed();
    actGrid.setRecordCursor (armed && ! seq.isPlaying() ? stepRecCursor : -1);

    Sequencer::RecordEvent evs[128];
    const int n = seq.popRecordEvents (evs, 128);
    if (n == 0) return;

    // One undo step per take: a take restarts when the transport starts or
    // stops, so a stopped step-input session and a live pass undo apart.
    bool needSnapshot = false;
    for (int i = 0; i < n; ++i)
    {
        if (evs[i].playing != recLastPlaying) { recSnapshotTaken = false; recLastPlaying = evs[i].playing; }
        if (evs[i].noteOn && ! recSnapshotTaken) { needSnapshot = true; recSnapshotTaken = true; }
    }
    if (needSnapshot) processor.pushUndoSnapshot();   // outside the lock

    auto& acts = processor.getProject().acts;
    const int focusAct = juce::jlimit (0, (int) acts.size() - 1, processor.getCurrentActIndex());

    // Adds (or, in Mono, replaces with) a recorded note. Chord-mode pitches
    // are scale degrees, not MIDI notes, so nothing is recorded there; a
    // Drum Act takes only notes that match one of its lanes.
    auto writeNote = [] (Act& a, int idx, int pitch, float vel) -> bool
    {
        if (a.mode == Mode::Chord) return false;
        if (a.mode == Mode::Drum)
        {
            bool lane = false;
            for (const auto& l : a.drum.lanes) if (l.midiNote == pitch) lane = true;
            if (! lane) return false;
        }
        auto& st = a.steps[(size_t) idx];
        if (a.mode == Mode::Mono) st.notes.clear();
        for (auto& nn : st.notes)
            if (nn.pitch == pitch) { nn.velocity = vel; return true; }
        Note nn;
        nn.pitch = pitch;
        nn.velocity = juce::jlimit (0.05f, 1.0f, vel);
        nn.gate = 0.95f;
        nn.lengthSteps = 1;
        st.notes.push_back (nn);
        return true;
    };

    {
        ScopedStateLock sl (processor.getStateLock());
        for (int i = 0; i < n; ++i)
        {
            const auto& e = evs[i];
            const int pitch = juce::jlimit (0, 127, e.pitch);
            if (e.playing)
            {
                const int ai = juce::jlimit (0, (int) acts.size() - 1, e.act);
                auto& a = acts[(size_t) ai];
                const int len = actLength (a);
                if (e.noteOn)
                {
                    const int raw = (int) std::floor (e.stepPos + 0.5);
                    const int idx = juce::jlimit (0, len - 1, rhythmStepAt (a, raw));   // where the playhead is
                    if (writeNote (a, idx, pitch, e.velocity))
                    {
                        recOpenAct[(size_t) pitch]  = ai;
                        recOpenStep[(size_t) pitch] = idx;
                        recOpenPos[(size_t) pitch]  = e.stepPos;
                    }
                }
                else if (recOpenAct[(size_t) pitch] == ai)
                {
                    // Held length, rounded to whole steps (Drum hits stay one step).
                    const int steps = juce::jlimit (1, len, (int) std::lround (e.stepPos - recOpenPos[(size_t) pitch]));
                    if (a.mode != Mode::Drum)
                        for (auto& nn : a.steps[(size_t) recOpenStep[(size_t) pitch]].notes)
                            if (nn.pitch == pitch) nn.lengthSteps = steps;
                    recOpenAct[(size_t) pitch] = -1;
                }
            }
            else
            {
                auto& a = acts[(size_t) focusAct];
                const int len = actLength (a);
                if (e.noteOn)
                {
                    writeNote (a, juce::jlimit (0, len - 1, stepRecCursor % len), pitch, e.velocity);
                    ++stepRecHeld;
                }
                else if (stepRecHeld > 0 && --stepRecHeld == 0)
                {
                    stepRecCursor = (stepRecCursor + 1) % len;   // chord released: next step
                }
            }
        }
    }
    actGrid.setRecordCursor (armed && ! seq.isPlaying() ? stepRecCursor : -1);
    actGrid.scrollToShowNotes();   // no-op while everything is already in view
    actGrid.repaint();
    processor.markStateDirty();
    refreshInspector();
}

void GridTheoryEditor::togglePads()
{
    const bool show = ! padsPanel.isVisible();
    if (show && inspector.isVisible()) toggleInspector();
    padsPanel.setVisible (show);
    refreshRailTools();
    layoutContent();
    content.repaint();
}

void GridTheoryEditor::toggleInspector()
{
    const bool show = ! inspector.isVisible();
    if (show && padsPanel.isVisible())
    {
        padsPanel.setVisible (false);
        refreshRailTools();
    }
    inspector.setVisible (show);
    if (show) refreshInspector();
    layoutContent();
    content.repaint();
}

void GridTheoryEditor::refreshInspector()
{
    using namespace gridtheory;
    if (! inspector.isVisible()) return;
    const auto& acts = processor.getProject().acts;
    const int actIdx = juce::jlimit (0, (int) acts.size() - 1, processor.getCurrentActIndex());
    const auto& act = acts[(size_t) actIdx];
    const auto f = actGrid.getFocus();

    InspectorData d;
    d.pitched = (act.mode == Mode::Mono || act.mode == Mode::Poly || act.mode == Mode::Arp);
    d.mono    = (act.mode == Mode::Mono);
    if (f.step >= 0)
    {
        const auto& st = act.steps[(size_t) f.step];
        d.hasStep   = true;
        d.step      = f.step;
        d.noteCount = (int) st.notes.size();
        d.ratchet   = f.noteIdx >= 0 && f.noteIdx < (int) st.notes.size() ? gridtheory::noteRepeats (act.mode, st, st.notes[(size_t) f.noteIdx]) : st.ratchetCount;
        d.ratchetCurve = st.ratchetCurve;
        d.ratchetFade  = st.ratchetFade;
        d.ratchetPitch = st.ratchetPitch;
        d.nudge     = st.timingNudge;
        d.nudgeLimit = 0.5f * (float) gridSplitOf (act);
        d.muted     = st.muted;
        d.condition = trigConditionLabel (st.trig, false);
        if (f.noteIdx >= 0 && f.noteIdx < (int) st.notes.size())
        {
            const auto& n = st.notes[(size_t) f.noteIdx];
            d.hasNote     = true;
            d.velocity    = n.velocity;
            d.gate        = n.gate;
            d.probability = n.probability;
            d.lengthSteps = juce::jmax (1, n.lengthSteps);
            d.maxLength   = juce::jlimit (1, 64, act.length);
            d.slide       = n.slide;
            if (act.mode == Mode::Drum)
            {
                d.noteName = "Note " + juce::String (n.pitch);
                for (const auto& l : act.drum.lanes)
                    if (l.midiNote == n.pitch) { d.noteName = l.name; break; }
            }
            else if (act.mode == Mode::Chord)
                d.noteName = "Degree " + juce::String (n.pitch);
            else
                d.noteName = juce::MidiMessage::getMidiNoteName (n.pitch, true, true, 4);   // C4 = 60, as the grid labels
        }
    }
    inspector.setData (d);
}

void GridTheoryEditor::applyInspectorEdit (gridtheory::InspectorPanel::Field field, double v)
{
    using namespace gridtheory;
    using F = InspectorPanel::Field;
    const auto f = actGrid.getFocus();
    if (f.step < 0) return;
    const bool noteField = ! (field == F::Ratchet || field == F::Nudge || field == F::Mute
                              || field == F::RatchetCurve || field == F::RatchetFade || field == F::RatchetPitch);
    if (noteField && f.noteIdx < 0) return;

    const int actIdx = juce::jlimit (0, (int) processor.getProject().acts.size() - 1,
                                     processor.getCurrentActIndex());
    // One undo step per drag: the tag names the field and the note, and the
    // coalescer keeps one snapshot while the same tag keeps arriving.
    const bool discrete = (field == F::Pitch || field == F::Slide || field == F::Mute || field == F::DeleteNote);
    if (discrete) processor.pushUndoSnapshot();
    else          processor.pushUndoSnapshotCoalesced ("insp-" + juce::String ((int) field) + "-"
                                                       + juce::String (actIdx) + "-" + juce::String (f.step)
                                                       + "-" + juce::String (f.noteIdx));
    int newPitch = -1;
    bool deleted = false;
    {
        ScopedStateLock sl (processor.getStateLock());
        auto& act = processor.getProject().acts[(size_t) actIdx];
        auto& st  = act.steps[(size_t) f.step];
        Note* n = (f.noteIdx >= 0 && f.noteIdx < (int) st.notes.size()) ? &st.notes[(size_t) f.noteIdx] : nullptr;
        switch (field)
        {
            case F::Velocity: if (n) n->velocity    = (float) juce::jlimit (1.0, 127.0, v) / 127.0f; break;
            case F::Length:   if (n) n->lengthSteps = juce::jlimit (1, 64, (int) v); break;
            case F::Gate:     if (n) n->gate        = (float) juce::jlimit (5.0, 100.0, v) / 100.0f; break;
            case F::Chance:   if (n) n->probability = (float) juce::jlimit (0.0, 100.0, v) / 100.0f; break;
            case F::Slide:    if (n) n->slide       = v > 0.5; break;
            case F::Pitch:
                if (n)
                {
                    const int dpo  = scaleDegreesPerOctave (act.scale);
                    const int rows = std::abs (v) > 1.5 ? (v > 0 ? dpo : -dpo) : (v > 0 ? 1 : -1);
                    const int row  = rowForPitch (act.scale, act.key, n->pitch, 0) + rows;
                    const int p    = rawSemitoneForRow (act.scale, act.key, row, 0);
                    bool clash = false;
                    for (const auto& o : st.notes) if (&o != n && o.pitch == p) clash = true;
                    if (p >= 0 && p <= 127 && ! clash) { n->pitch = p; newPitch = p; }
                }
                break;
            case F::DeleteNote:
                if (n) { st.notes.erase (st.notes.begin() + f.noteIdx); deleted = true; }
                break;
            case F::Ratchet:
            {
                static const int kR[] = { 1, 2, 3, 4, 6, 8 };
                setRepeats (st, act.mode == Mode::Drum && n != nullptr ? n->pitch : -1, kR[juce::jlimit (0, 5, (int) v)]);
                break;
            }
            case F::RatchetCurve: st.ratchetCurve = (juce::int8) juce::jlimit (-100.0, 100.0, v); break;
            case F::RatchetFade:  st.ratchetFade  = (juce::int8) juce::jlimit (-100.0, 100.0, v); break;
            case F::RatchetPitch: st.ratchetPitch = (juce::int8) juce::jlimit (-7.0, 7.0, v); break;
            case F::Nudge: { const double lim = 50.0 * gridSplitOf (act); st.timingNudge = (float) (juce::jlimit (-lim, lim, v) / 100.0); break; }
            case F::Mute:  st.muted = v > 0.5; break;
        }
    }
    if (newPitch >= 0) actGrid.setFocus (f.step, f.noteIdx);   // re-reads the pitch
    if (deleted)       actGrid.clearFocus();
    actGrid.repaint();
    processor.markStateDirty();
    refreshInspector();
}

void GridTheoryEditor::showPatternToolsMenu (juce::Component* from)
{
    buildPatternMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (from != nullptr ? from : &patternBtn));
}

juce::PopupMenu GridTheoryEditor::buildPatternMenu()
{
    using namespace gridtheory;

    // Capture the Act INDEX, never an Act*. The menu is async: undo() swaps
    // the whole Project (the acts vector reallocates) and the
    // follow-active-act timer can move the selection out from under an open
    // menu, either of which would leave a captured pointer dangling. The old
    // dead version captured a raw Act* and had exactly that bug latent in it.
    //
    // Clamped, not just read: setStateInformation writes currentActIndex
    // straight out of session XML without going through the clamping setter,
    // so a hand-edited or corrupt session can hand us an index past the end
    // of the 16-element array, and the menu-build read below is unguarded.
    const auto& projActs = processor.getProject().acts;
    const int   actIdx   = juce::jlimit (0, (int) projActs.size() - 1,
                                         processor.getCurrentActIndex());

    // Explicit return type, deliberately. MSVC cannot deduce it here: the
    // returned lambda's early-out guards are bare `return;` statements, and
    // MSVC collapses the OUTER lambda's deduced type to void, so every
    // `addItem (String, withAct (...))` below fails to resolve with
    // "cannot convert argument 2 from 'void'". Clang and GCC deduce it
    // correctly, so this only ever broke the Windows CI build. Do not
    // "tidy" the arrow away.
    // selectionOnly: with steps selected, only they change. Off for the tools
    // that move steps along the Act.
    auto withAct = [this, actIdx] (std::function<void (Act&)> fn, bool selectionOnly = true)
                       -> std::function<void()>
    {
        // MSVC reads `this` inside a nested lambda's init-capture as the
        // enclosing lambda's own pointer (C2440), so name the editor first.
        GridTheoryEditor* self = this;
        return [safe = juce::Component::SafePointer<GridTheoryEditor> (self),
                actIdx, selectionOnly, fn = std::move (fn)]
        {
            if (safe != nullptr)
                safe->transformAct (actIdx, safe->guarded (fn, selectionOnly), nullptr, nullptr);
        };
    };

    // Variation tools (random, worth rolling more than once) go through the
    // keep / revert / browse history instead. Same explicit return type as
    // withAct, for the same MSVC reason.
    auto withVariation = [this, actIdx] (juce::String label, std::function<void (Act&)> fn)
                             -> std::function<void()>
    {
        GridTheoryEditor* self = this;   // see withAct: MSVC init-capture bug
        return [safe = juce::Component::SafePointer<GridTheoryEditor> (self),
                actIdx, label, fn = std::move (fn)]
        {
            if (safe != nullptr)
                safe->applyVariation (actIdx, label, safe->guarded (fn, true));
        };
    };

    // Snapshot the bits we need to BUILD the menu. Safe to read unlocked here:
    // this runs on the message thread and the audio thread never resizes acts.
    const auto& act    = projActs[(size_t) actIdx];
    const int   actLen = juce::jlimit (1, 64, act.length);

    // Mode decides which half of the library is even meaningful.
    //
    // In Drum mode a note's pitch IS the lane's MIDI note, and the grid only
    // draws a note if some lane matches it exactly. So the pitched generators
    // (which write scale-root pitches) would clear the kit, render an empty
    // grid, and still fire phantom notes at the drum instrument that no click
    // or eraser stroke could reach. Same class of silent corruption in the
    // retired Chord mode, where pitch is a scale DEGREE, not a MIDI note.
    const bool isDrum  = (act.mode == Mode::Drum);
    const bool isChord = (act.mode == Mode::Chord);

    juce::PopupMenu menu;

    if (isChord)
    {
        // Legacy Chord acts can still be loaded from old sessions, and none
        // of these tools speak scale-degrees. Say so rather than corrupting.
        menu.addItem (1, "Not available in legacy Chord mode", false, false);
        return menu;
    }

    // Lines: what a Mono or Poly Act is made of. (An Arp Act's notes are the
    // chord to walk over, so the order of a run would not be heard there.)
    const bool isLine = act.mode == Mode::Mono || act.mode == Mode::Poly;
    if (isLine)
    {
        // The chords it follows, read when the tool runs.
        auto withChords = [this, actIdx, &withAct] (std::function<void (Act&, const ChordMap*)> fn) -> std::function<void()>
        {
            GridTheoryEditor* self = this;
            return withAct ([safe = juce::Component::SafePointer<GridTheoryEditor> (self), actIdx, fn = std::move (fn)] (Act& a)
            {
                if (safe == nullptr) return;
                const auto& acts = safe->processor.getProject().acts;
                const int src = acts[(size_t) actIdx].gen.melFollowAct >= 0 ? acts[(size_t) actIdx].gen.melFollowAct
                              : acts[(size_t) actIdx].chordFollow != 0       ? safe->processor.getProject().chordTrackAct : -1;
                const ChordMap map = src >= 0 && src < (int) acts.size() && src != actIdx
                                   ? chordMapFromAct (acts[(size_t) src], acts[(size_t) actIdx].seqRateDivision) : ChordMap{};
                fn (a, &map);
            });
        };
        auto seeded = [&withVariation] (const char* name, void (*fn) (Act&, juce::uint32)) -> std::function<void()>
        { return withVariation (name, [fn] (Act& a) { fn (a, (juce::uint32) juce::Random::getSystemRandom().nextInt()); }); };
        const bool any = ! stepsWithNotes (act).empty();
        static const std::pair<const char*, Contour> ways[] = { { "Up", Contour::Up }, { "Down", Contour::Down }, { "Up and down", Contour::UpDown } };

        menu.addSectionHeader (any ? "New pitches on this rhythm" : "New line");
        juce::PopupMenu runs, arps, climb;
        for (const auto& w : ways)
        {
            runs.addItem (w.first, withAct ([c = w.second] (Act& a) { scaleRun (a, c); }));
            arps.addItem (w.first, withChords ([c = w.second] (Act& a, const ChordMap* m) { arpeggiate (a, c, m); }));
        }
        menu.addSubMenu ("Scale run", runs);
        menu.addSubMenu ("Arpeggio", arps);

        menu.addSectionHeader ("Phrase");
        for (int d : { 1, 2, -1, -2 })
            climb.addItem (juce::String (std::abs (d)) + (std::abs (d) == 1 ? " step " : " steps ") + (d > 0 ? "higher" : "lower") + " each time",
                           withAct ([d] (Act& a) { climbMotif (a, d); }));
        menu.addSubMenu ("Repeat the first quarter, moving", climb, any && actLen >= 4);
        menu.addItem ("Answer the first half", any && actLen >= 4, false, seeded ("Answer", answerFirstHalf));

        menu.addSectionHeader ("Change the line");
        menu.addItem ("Thin out", any, false, seeded ("Thin", thinLine));
        menu.addItem ("Fill the gaps", any, false, seeded ("Fill", fillLine));
        menu.addItem ("Octave jumps", any, false, seeded ("Octaves", octaveJumps));
        menu.addItem ("Chord notes only", any, false, withChords ([] (Act& a, const ChordMap* m) { chordTonesOnly (a, m); }));
    }

    menu.addSectionHeader ("Generate");

    // Euclidean. Each pulse count gets a rotation submenu: rotating the
    // pattern phase is the classic use (a rotated tresillo is a different
    // groove, not a shifted one), and it is a different operation from
    // "Nudge / rotate" below, which moves whole GridSteps including trigs,
    // ratchets, mutes and p-locks.
    auto rotationsFor = [&withAct] (auto applyFn) -> juce::PopupMenu
    {
        juce::PopupMenu rots;
        for (int r : { 0, 1, 2, 3 })
            rots.addItem (r == 0 ? juce::String ("On the beat")
                                 : "Rotate +" + juce::String (r),
                          withAct ([r, applyFn] (Act& a) { applyFn (a, r); }));
        return rots;
    };

    juce::PopupMenu euclid;
    if (! isDrum)
    {
        for (int n : { 3, 4, 5, 7, 9, 11 })
        {
            if (n > actLen) continue;
            // `n` is captured, the LENGTH is re-read inside the lambda: the
            // menu is async, so an undo between opening it and clicking can
            // shorten the Act, and generating against the stale length would
            // rewrite steps that are no longer active.
            euclid.addSubMenu (juce::String (n) + " notes / " + juce::String (actLen),
                rotationsFor ([n] (Act& a, int rot) {
                    applyEuclidean (a, n, juce::jlimit (1, 64, a.length), rot); }));
        }
    }
    if (isDrum && ! act.drum.lanes.empty())
    {
        // Per-lane Euclidean — fills ONE lane's hits, leaves the rest alone.
        // This is the only Euclidean offered in Drum mode, deliberately.
        for (const auto& lane : act.drum.lanes)
        {
            juce::PopupMenu laneMenu;
            const int laneLen = laneLength (act, lane);
            for (int n : { 2, 3, 4, 5, 7 })
            {
                if (n > laneLen) continue;
                laneMenu.addSubMenu (juce::String (n) + " hits",
                    rotationsFor ([ln = lane.midiNote, n] (Act& a, int rot) {
                        applyEuclideanLane (a, ln, n, rot); }));
            }
            euclid.addSubMenu (lane.name + " only"
                                 + (laneLen != actLen ? " (" + juce::String (laneLen) + " steps)"
                                                      : juce::String()),
                               laneMenu);
        }
    }
    menu.addSubMenu ("Spread evenly (Euclidean)", euclid, euclid.containsAnyActiveItems());

    if (! isDrum)
        menu.addItem ("Randomise (in scale)",
            withVariation ("Randomise", [] (Act& a) { applyRandomiseInScale (a); }));

    // Presets are drum-aware: in Drum mode they resolve to real lane notes
    // rather than scale roots, so "four on the floor" actually lands on the
    // kick lane. They tile across the whole active length and preserve the
    // inactive tail (see PatternHelpers.h).
    if (isDrum)
    {
    juce::PopupMenu presets;
    presets.addItem ("Four on the floor", withAct ([] (Act& a) { applyFourOnTheFloor (a); }));
    presets.addItem ("Offbeat eighths",   withAct ([] (Act& a) { applyOffbeatEighths (a); }));
    presets.addItem ("Basic backbeat",    withAct ([] (Act& a) { applyBackbeat (a); }));
    menu.addSubMenu ("Pattern presets", presets);
    }

    if (act.mode != Mode::Arp)
    {
        menu.addSeparator();
        menu.addSectionHeader ("By hand");
        auto call = [this, actIdx] (void (*what) (GridTheoryEditor&, int)) -> std::function<void()>
        {
            GridTheoryEditor* self = this;   // see withAct: MSVC init-capture bug
            return [safe = juce::Component::SafePointer<GridTheoryEditor> (self), actIdx, what]
            {
                if (safe != nullptr && safe->processor.getCurrentActIndex() == actIdx) what (*safe, actIdx);
            };
        };
        menu.addItem (isDrum ? "Tap a drum's rhythm" : "Tap a new rhythm, keep the pitches",
                      call ([] (GridTheoryEditor& e, int) { e.startTap (Tap::What::Rhythm); }));
        if (! isDrum)
            menu.addItem ("Play new pitches, keep the rhythm", ! stepsWithNotes (act).empty(), false,
                          call ([] (GridTheoryEditor& e, int) { e.startTap (Tap::What::Pitches); }));
    }
    {
        // Named by what comes out: "16 steps -> 64" reads better than "x4".
        juce::PopupMenu more;
        auto grow = [this, actIdx] (int times) -> std::function<void()>
        {
            GridTheoryEditor* self = this;
            return [safe = juce::Component::SafePointer<GridTheoryEditor> (self), actIdx, times]
            { if (safe != nullptr) safe->continueAct (actIdx, times); };
        };
        more.addItem ("Add an ending: "  + juce::String (actLen * 2) + " steps", canContinue (act, 2), false, grow (2));
        more.addItem ("Add three parts (an answer, the start again, an ending): " + juce::String (actLen * 4) + " steps",
                      canContinue (act, 4), false, grow (4));
        menu.addSubMenu (actLen * 2 > 64 ? "Continue this (the Act is too long already)" : "Continue this",
                         more, canContinue (act, 2));
    }

    menu.addSeparator();
    menu.addSectionHeader ("Evolve");

    // Mutate / evolve — bounded random tweaks; click repeatedly to drift the
    // pattern. Undo steps back one pass at a time. getSystemRandom() rather
    // than a millisecond seed: two clicks in the same millisecond used to
    // produce identical results, so the second press looked like a no-op.
    juce::PopupMenu mutate;
    struct MutOpt { const char* label; float amount; };
    static constexpr MutOpt mutOpts[] = {
        { "Evolve (tiny drift)", 0.15f },
        { "Mutate (subtle)",     0.35f },
        { "Mutate (wild)",       0.75f },
    };
    for (const auto& mo : mutOpts)
        mutate.addItem (mo.label, withVariation (mo.label, [amt = mo.amount] (Act& a) {
            mutateGrid (a, amt, juce::Random::getSystemRandom());
        }));
    menu.addSubMenu ("Mutate", mutate);

    // Humanize — bakes feel into the notes (velocity) and per-step timing
    // nudges (visible in export, undoable, cleared from the same menu).
    juce::PopupMenu humanize;
    struct HumOpt { const char* label; float t, v; };
    static constexpr HumOpt humOpts[] = {
        { "Timing (subtle)",   0.4f, 0.0f },
        { "Timing (loose)",    1.0f, 0.0f },
        { "Velocity",          0.0f, 0.8f },
        { "Timing + velocity", 0.6f, 0.6f },
    };
    for (const auto& ho : humOpts)
        humanize.addItem (ho.label, withVariation ("Humanize: " + juce::String (ho.label),
                                                   [t = ho.t, v = ho.v] (Act& a) {
            humanizeGrid (a, t, v, juce::Random::getSystemRandom());
        }));
    humanize.addSeparator();
    humanize.addItem ("Reset timing nudges", withAct ([] (Act& a) { clearTimingNudge (a); }));
    menu.addSubMenu ("Humanize", humanize);

    menu.addSeparator();
    menu.addSectionHeader ("Transform");

    // Reverse and rotate move whole GridSteps, so they are pitch-agnostic and
    // safe in every mode. Invert and Transpose do semitone arithmetic, which
    // in Drum mode would push notes off every configured lane.
    menu.addItem ("Play backwards",
        withAct ([] (Act& a) { reverseGrid (a); }, false));

    if (! isDrum)
    {
        menu.addItem ("Turn upside down (in the scale)",
            withAct ([] (Act& a) { mirrorInScale (a); }));

        juce::PopupMenu transpose;
        const int octave = scaleDegreesPerOctave (act.scale);
        for (int d : { octave, 4, 3, 2, 1, -1, -2, -3, -4, -octave })
            transpose.addItem (std::abs (d) == octave ? juce::String (d > 0 ? "Up an octave" : "Down an octave")
                                                      : (d > 0 ? "+" : "") + juce::String (d) + (std::abs (d) == 1 ? " scale step" : " scale steps"),
                               withAct ([d] (Act& a) { moveInScale (a, d); }));
        transpose.addSeparator();
        for (int s : { 7, 5, 2, 1, -1, -2, -5, -7 })
            transpose.addItem ((s > 0 ? "+" : "") + juce::String (s) + (std::abs (s) == 1 ? " semitone" : " semitones"),
                withAct ([s] (Act& a) { transposeGrid (a, s); }));
        menu.addSubMenu ("Transpose", transpose);
    }

    juce::PopupMenu rotate;
    for (int d : { -4, -2, -1, 1, 2, 4 })
        rotate.addItem ((d > 0 ? "+" : "") + juce::String (d)
                          + " step" + (std::abs (d) == 1 ? "" : "s"),
            withAct ([d] (Act& a) { rotateGrid (a, d); }, false));
    menu.addSubMenu ("Nudge / rotate", rotate);

    return menu;
}

// The pads mirror two things only the editor knows: the step-record cursor
// and the Inspector's note (ControllerHub::setScreenState). Message thread,
// like every edit to the notes, so reading them here needs no lock.
void GridTheoryEditor::publishScreenStateToPads()
{
    auto& seq = processor.getSequencer();
    const int act = actGrid.getCurrentActIndex();
    const auto& acts = processor.getProject().acts;
    int focusStep = -1, focusPitch = -1;
    if (inspector.isVisible() && act >= 0 && act < (int) acts.size())
    {
        const auto f = actGrid.getFocus();
        if (f.step >= 0 && f.step < (int) acts[(size_t) act].steps.size())
        {
            const auto& notes = acts[(size_t) act].steps[(size_t) f.step].notes;
            if (f.noteIdx >= 0 && f.noteIdx < (int) notes.size())
            {
                focusStep  = f.step;
                focusPitch = notes[(size_t) f.noteIdx].pitch;
            }
        }
    }
    const int recCursor = seq.isRecordArmed() && ! seq.isPlaying() && tap.what == Tap::What::Off ? stepRecCursor : -1;
    processor.getControllers().setScreenState (act, recCursor, focusStep, focusPitch);
}

void GridTheoryEditor::timerCallback()
{
    // E released: stop erasing, once the stroke in progress has ended.
    if (eraseKeyHeld && ! juce::KeyPress::isKeyCurrentlyDown ('E')
        && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
    {
        eraseKeyHeld = false;
        actGrid.setEraserArmed (false);
    }
    if (holdKeyAct >= 0 && ! juce::KeyPress::isKeyCurrentlyDown ('L')) endHold();
    if (actMenuFlashTicks > 0 && --actMenuFlashTicks == 0) refreshScaleAndKeyButtons();

    auto& seq = processor.getSequencer();
    int actStep   = seq.getCurrentActStep();
    int blockCell = seq.getCurrentBlockCell();

    // Only draw the playhead on the Act that is actually playing. With SEQ
    // running A-B-C and Act A open, B's position on A's grid means nothing.
    const bool showsPlayingAct = seq.getActiveActIndex() == actGrid.getCurrentActIndex();
    actGrid.setPlayheadStep (showsPlayingAct ? actStep : -1);
    actGrid.setPlayheadRaw  (showsPlayingAct ? seq.getCurrentActRaw() : -1,
                             showsPlayingAct ? seq.getActStepPos() : -1.0);
    actGrid.setPlayheadPhase (seq.getActStepPhase(), seq.isPlaying());
    {
        ActGridComponent::VoiceMarks m;
        const auto& a = processor.getProject().acts[(size_t) actGrid.getCurrentActIndex()];
        if (showsPlayingAct && seq.isPlaying() && gridtheory::actHasVoices (a))
        {
            if (gridtheory::loopsActive (a))
            {
                m.rhythm   = seq.getLoopRhythmStep();
                m.pitch    = a.loops.pitchLen > 0 ? seq.getLoopPitchStep()    : -1;
                m.velocity = a.loops.velLen > 0   ? seq.getLoopVelocityStep() : -1;
            }
            for (int i = 0; i < gridtheory::kNumCanonVoices; ++i)
                if (a.canon[(size_t) i].on) m.canon[(size_t) i] = seq.getCanonStep (i);
        }
        actGrid.setVoiceMarks (m);
    }
    seqViews.tick();
    actGrid.setSoundingPitch (seqViews.soundingPitch());
    if (const auto m = actGrid.getMessage(); m != lastGridMessage)
    {
        lastGridMessage = m;
        if (seqViews.isVisible() && m.isNotEmpty()) seqViews.say (m);
    }
    refreshDevelopPanel();
    performTick();
    refreshVoicesPanel();   // a no-op unless the Act, its length or a pad changed it
    if (genPanel.isVisible())
    {
        const auto& a = processor.getProject().acts[(size_t) actGrid.getCurrentActIndex()];
        int pins = 0;
        for (int s = 0; s < gridtheory::actLength (a); ++s)
            for (const auto& n : a.steps[(size_t) s].notes) pins += n.pinned ? 1 : 0;
        genPanel.setPinned (pins);
        genPanel.setLoopLength (gridtheory::actLength (a));
        const auto range = selectedRange();
        genPanel.setStepRange (range.isAll() ? juce::String()
                                             : juce::String (range.from + 1) + "-" + juce::String (range.to + 1));
    }
    publishScreenStateToPads();
    blockView.setPlayheadCell (blockCell);
    songView.setPlayheadCell (seq.getCurrentSongCell());
    songView.setActiveBlock (seq.getActiveBlockIndex());

    // A wholesale Project replacement (preset load, host setStateInformation,
    // undo, redo) bumps the processor's state version. Poll it here: undo and
    // redo call refreshAfterProjectSwap themselves, but a preset load or a
    // host state push had no path into the editor at all, so the whole UI
    // simply carried on showing the previous project until something else
    // happened to refresh it.
    if (seenLookVersion != lookVersion)      // changed from another copy's window
    {
        seenLookVersion = lookVersion;
        applyTheme();
        layoutContent();
    }
    const int stateVersionNow = processor.getStateVersion();
    if (stateVersionNow != lastSeenStateVersion)
    {
        lastSeenStateVersion = stateVersionNow;
        refreshAfterProjectSwap();
    }

    // Edits made on a Launchpad (notes, Act / Block / mode picks, undo) go
    // through the processor; the same idempotent refresh brings the UI up to
    // date, plus the Block selection, which a project swap never changes.
    const int controllerEditNow = processor.getControllerEditVersion();
    if (controllerEditNow != lastSeenControllerEdit)
    {
        lastSeenControllerEdit = controllerEditNow;
        refreshAfterProjectSwap();
        blockView.setCurrentBlockIndex (processor.getCurrentBlockIndex());
        actsPanel.setCurrentBlockIndex (processor.getCurrentBlockIndex());
    }
    // REC can be toggled from the Launchpad: adopt it (setRecordArmed also
    // resets the take, exactly as a click on the button does).
    if (tap.what == Tap::What::Off && seq.isRecordArmed() != recButton.getToggleState())
        setRecordArmed (seq.isRecordArmed());

    // Outline what the pads show on the grid.
    {
        auto& hub = processor.getControllers();
        ActGridComponent::ControllerWindow w;
        if (const auto lw = hub.getLaunchpadWindow(); lw.valid)
        {
            w.valid = lw.valid;
            w.act = lw.act;
            w.stepBegin = lw.stepBegin;
            w.stepCount = lw.stepCount;
            w.rowLo = lw.rowLo;
            w.rowCount = lw.rowCount;
            w.drum = lw.drum;
            w.columnsOnly = lw.columnsOnly;
        }
        actGrid.setControllerWindow (w);
    }

    // Feed the live held-chord snapshot into the grid so the Arp banner
    // reflects current MIDI input, but ONLY in Arp mode: the held chord means
    // nothing in any other mode, and pulling it is not remotely free. The old
    // comment here claimed "a single atomic copy" and was simply wrong;
    // getHeldChordSnapshot() bottoms out in HeldChord::snapshot(), which locks
    // a std::mutex and returns a std::vector<int> BY VALUE. The audio thread
    // locks that same mutex in absorbInputMidi and while building the arp pool,
    // so doing this every tick had the UI thread contending with the audio
    // thread 60 times a second for a value nobody was looking at, and any
    // preemption of the UI thread inside that critical section blocks the audio
    // callback in the kernel. Outside Arp mode the grid's display is cleared
    // once, on the transition, rather than being handed an empty vector on
    // every frame.
    {
        const auto& acts   = processor.getProject().acts;
        const int   actIdx = juce::jlimit (0, (int) acts.size() - 1,
                                           processor.getCurrentActIndex());
        const bool  arpMode = acts[(size_t) actIdx].mode == gridtheory::Mode::Arp;

        if (arpMode)
            actGrid.setHeldChordPitches (seq.getHeldChordSnapshot());
        else if (heldChordDisplayed)
            actGrid.setHeldChordPitches ({});

        heldChordDisplayed = arpMode;
    }

    // A session restore can change the stored UI scale while the editor is
    // open — pick it up here (no-op when unchanged).
    applyUiScale();
    refreshNavAndTransportButtons();   // zoom limits, freeze enable, FROZEN badge

    // Transport LED
    bool wasActive = transportActive;
    transportActive = seq.isPlaying();
    if (transportActive != wasActive)
        content.repaint (transportLedBounds().getUnion (midiLedBounds()).expanded (4));     // LED strip — cheap partial invalidate.

    // MIDI activity LED — read-and-clear the processor's flag, then keep the
    // LED lit for ~250ms (= ~15 ticks at 60Hz) so brief notes are still seen.
    if (processor.midiActivityFlag)
    {
        processor.midiActivityFlag = false;
        midiActivityFramesLeft = 15;
    }
    if (midiActivityFramesLeft > 0)
        --midiActivityFramesLeft;

    // Repaint only on the LED's actual on/off TRANSITION. The old code
    // invalidated whenever the counter was non-zero, and since every incoming
    // note re-arms the counter to 15 well before it can decay, that meant an
    // invalidate on all 60 frames per second for as long as anything was
    // playing. `content` is not opaque, so each one dragged a full
    // paintContent() pass behind it (roughly six juce::Font constructions,
    // including a FontOptions("Impact", 26.0f) family lookup) to redraw a
    // 7-pixel dot that was already the right colour.
    const bool midiLedOn = midiActivityFramesLeft > 0;
    if (midiLedOn != midiActivityLedShown)
    {
        midiActivityLedShown = midiLedOn;
        content.repaint (midiLedBounds().expanded (4));     // just the orange LED.
    }

    // Follow-active-Act: when enabled, switch the Act grid to the Act that's
    // currently being played. Don't clobber the user's selection while they're
    // actively clicking, so we only swap when the active Act changes.
    if (followActiveAct && seq.getQueuedAct() < 0)      // a picked Act is about to start
    {
        int playingIdx = seq.getActiveActIndex();
        if (playingIdx >= 0 && playingIdx != actGrid.getCurrentActIndex())
        {
            // Route through setCurrentAct so all panels stay in sync.
            setCurrentAct (playingIdx);
        }
    }
}

void GridTheoryEditor::paint (juce::Graphics& g)
{
    // Everything visible lives inside `content` (scaled). Just clear behind.
    g.fillAll (bgColour);
}

void GridTheoryEditor::paintContent (juce::Graphics& g)
{
    const auto& T = ui::theme();

    if (T.oneBit)
        paintOneBitDesktop (g);
    else
        g.fillAll (bgColour);

    // Wordmark. Classic matches Loop Saboteur's heavy display font (Impact,
    // falling back gracefully if it isn't installed); other themes use their
    // own display face. Kept inside x < 196 so the version tag and LEDs (and
    // their hardcoded repaint rects in timerCallback) stay where they are.
    {
        int x = 20;
        if (T.displayMark)
        {
            g.setColour (T.accent);
            g.fillRect (20, 20, 8, 8);
            x = 34;
        }
        g.setColour (T.displayColour);
        g.setFont   (ui::font (ui::Role::Display, T.displaySize));
        if (T.bold)
            g.drawText ("Grid Theory", 12, 4, 134, 25, juce::Justification::centredLeft, false);
        else
            g.drawFittedText (T.displayUpper ? "GRID THEORY" : "Grid Theory",
                          x, 13, 188 - x, 34, juce::Justification::centredLeft, 1, 0.8f);
    }

    // Version tag — read straight off the build so it can never drift from
    // CMakeLists (which is the single source of truth; see the VERSION block
    // at the top of that file). If a non-plugin target ever compiles this
    // file, JucePlugin_VersionString won't exist, hence the guard.
   #if defined (JucePlugin_VersionString)
    const juce::String versionText = juce::String ("v") + JucePlugin_VersionString;
   #else
    const juce::String versionText = "v?";
   #endif
    g.setColour (textMutedColour);
    g.setFont   (ui::fontToFit (ui::Role::Mono, 11.0f, false, versionText, 50));
    if (T.bold) g.drawText (versionText, 12, 28, 52, 14, juce::Justification::centredLeft);
    else        g.drawText (versionText, 190, 20, 50, 20, juce::Justification::centredRight);

    // Transport LED (green) and MIDI-output activity LED (orange) — placed
    // AFTER the version tag (which ends at x≈244) so the dots never overlap
    // the version text. The title-strip reservation in resized() keeps the
    // mode-button row clear of this cluster.
    {
        const auto ledTransport = transportLedBounds().toFloat();
        g.setColour (transportActive ? T.ledTransport : T.ledOff);
        g.fillEllipse (ledTransport);

        // Paint from midiActivityLedShown, not from the raw counter: the timer
        // only invalidates this dot when that flag transitions, so reading the
        // counter here could render a state the timer never asked for (and
        // never scheduled a repaint to correct).
        const auto ledMidi = midiLedBounds().toFloat();
        g.setColour (midiActivityLedShown ? T.ledMidi : T.ledOff);
        g.fillEllipse (ledMidi);

        if (T.oneBit)
        {
            g.setColour (T.text);
            g.drawEllipse (ledTransport.reduced (0.5f), 1.0f);
            g.drawEllipse (ledMidi.reduced (0.5f), 1.0f);
        }
    }

    // Group captions + dividers — gives the top bar an information hierarchy
    // (MODE vs ARRANGE vs global actions) instead of one undifferentiated
    // row of chips.
    {
        auto caption = [&g, &T] (juce::Rectangle<int> r, const char* text)
        {
            if (r.isEmpty()) return;
            g.setColour (T.caption);
            g.setFont (ui::font (ui::Role::Caption, 12.0f, true));
            g.drawText (text, r.getX() + 1, r.getY() - 15, r.getWidth(), 14,
                        juce::Justification::centredLeft);
        };
        caption (modeClusterR,    "MODE");
        if (! T.bold)
        {
            caption (arrangeClusterR, "ARRANGE");
            caption (globalClusterR,  "GLOBAL");
        }

        auto divider = [&g, &T] (int x, int y0, int y1)
        {
            g.setColour (T.dividerSoft);
            g.drawLine ((float) x, (float) y0, (float) x, (float) y1, 1.0f);
        };
        if (! modeClusterR.isEmpty())
            divider (arrangeClusterR.getX() - 7, modeClusterR.getY() + 2,
                     modeClusterR.getBottom() - 2);
        if (! T.oneBit)
            for (int x : chipRowDividers)
                divider (x, chipRowR.getY() + 3, chipRowR.getBottom() - 3);
    }

    if (! T.oneBit)
    {
        g.setColour (T.divider);
        g.drawLine (0.0f, 48.0f, (float) content.getWidth(), 48.0f, 1.0f);
    }

    // Left rail chrome — darker column with captioned groups and a divider
    // separating it from the grid area.
    if (! leftRailR.isEmpty())
    {
        if (! T.oneBit)
        {
            g.setColour (T.railBg);
            g.fillRect (leftRailR);
            g.setColour (T.divider);
            g.drawLine ((float) leftRailR.getRight(), (float) leftRailR.getY(),
                        (float) leftRailR.getRight(), (float) leftRailR.getBottom(), 1.0f);
        }

        auto railCaption = [&g, &T] (juce::Rectangle<int> r, const char* text)
        {
            if (r.isEmpty()) return;
            g.setColour (T.caption);
            g.setFont (ui::font (ui::Role::Caption, 12.0f, true));
            g.drawText (text, r.withTrimmedLeft (1),
                        juce::Justification::bottomLeft);
        };
        railCaption (railModeCapR, T.bold ? "Mode" : "MODE");
        // Scroll/zoom hide in Drum (and legacy Chord) mode — drop the caption
        // with them so the rail doesn't advertise an empty group.
        if (scrollUpBtn.isVisible())
            railCaption (railViewCapR, T.bold ? "Rows" : "VIEW");
        railCaption (railShiftCapR, ((T.bold ? "Shift" : "SHIFT")
                                     + (octaveText.isEmpty() || ! octUpBtn.isVisible() ? juce::String() : "  " + octaveText + " oct")).toRawUTF8());
        railCaption (railToolsCapR, T.bold ? "Tools" : "TOOLS");
    }

    // Settings row background (below the top bar, right of the rail).
    const int railW = leftRailR.getWidth();
    if (T.bold) {}
    else if (T.oneBit)
    {
        // Toolbar separator inside the Act window.
        g.setColour (T.divider);
        g.fillRect (actWindowR.getX(), 80, actWindowR.getWidth(), 1);
    }
    else
    {
        g.setColour (T.toolbarBg);
        g.fillRect (railW, 48, content.getWidth() - railW, 32);
        g.setColour (T.divider);
        g.drawLine ((float) railW, 80.0f, (float) content.getWidth(), 80.0f, 1.0f);
    }

    // ARP bar backdrop (Arp mode only) — accent-tabbed strip so the inline
    // arp controls read as one labelled unit.
    if (! arpBarBounds.isEmpty() && ! T.bold)
    {
        juce::Graphics::ScopedSaveState arpClip (g);
        if (T.oneBit) g.reduceClipRegion (actWindowR.reduced (1));
        g.setColour (T.arpBarBg);
        g.fillRect (arpBarBounds);
        g.setColour (T.arpAccent.withAlpha (0.8f));
        g.fillRect (arpBarBounds.getX(), arpBarBounds.getY(), 3, arpBarBounds.getHeight());
        g.setColour (T.divider);
        g.drawLine ((float) arpBarBounds.getX(), (float) arpBarBounds.getBottom(),
                    (float) arpBarBounds.getRight(), (float) arpBarBounds.getBottom(), 1.0f);
    }

    // CHORD bar backdrop (Poly mode) — same treatment, yellow accent tab.
    if (! chordBarBounds.isEmpty() && ! T.bold)
    {
        juce::Graphics::ScopedSaveState chordClip (g);
        if (T.oneBit) g.reduceClipRegion (actWindowR.reduced (1));
        g.setColour (T.chordBarBg);
        g.fillRect (chordBarBounds);
        g.setColour (T.chordAccent.withAlpha (0.8f));
        g.fillRect (chordBarBounds.getX(), chordBarBounds.getY(), 3, chordBarBounds.getHeight());
        g.setColour (T.divider);
        g.drawLine ((float) chordBarBounds.getX(), (float) chordBarBounds.getBottom(),
                    (float) chordBarBounds.getRight(), (float) chordBarBounds.getBottom(), 1.0f);
    }
}

// 1-bit themes (ui::Theme::oneBit): a desktop colour behind framed paper
// windows, GEM style. The top bar is the menu bar; the rail and the Act area
// (toolbar + grid) are windows. Song / Block frame themselves (they own their
// title bars). Nothing moves: the windows use the gaps the layout already has.
void GridTheoryEditor::paintOneBitDesktop (juce::Graphics& g)
{
    const auto& T = ui::theme();
    const auto paper = T.windowBg, ink = T.divider;
    const int w = content.getWidth();

    g.fillAll (T.desktop);
    if (T.bold) return;         // no windows: the grid's own ground marks it

    // Menu bar.
    g.setColour (paper);
    g.fillRect (0, 0, w, 47);
    g.setColour (ink);
    g.fillRect (0, 47, w, 1);

    // Windows: paper with a 2px ink frame and a 1px paper halo on the desktop.
    auto window = [&] (juce::Rectangle<int> r)
    {
        if (r.isEmpty()) return;
        g.setColour (paper);
        g.fillRect (r.expanded (1));
        g.setColour (ink);
        g.drawRect (r, 2);
    };
    if (! leftRailR.isEmpty())
        window (leftRailR.withTrimmedTop (3).withTrimmedBottom (3).reduced (3, 0));
    window (actWindowR);
}

void GridTheoryEditor::resized()
{
    // UI scale: the editor's physical size divided by the scale factor gives
    // the logical layout size. The transform blows everything up — fonts,
    // cells, menus — which is the actual fix for "text too small".
    const float s = getUiScale();
    content.setTransform (juce::AffineTransform::scale (s));
    content.setBounds (0, 0,
                       juce::jmax (1, juce::roundToInt ((float) getWidth()  / s)),
                       juce::jmax (1, juce::roundToInt ((float) getHeight() / s)));
    layoutContent();
}

// Bold look: the name, the four views as big words, then the switches, joined
// up in groups. It all has to fit the smallest window (820).
void GridTheoryEditor::layoutBoldTopBar (juce::Rectangle<int> bar)
{
    modeClusterR = arrangeClusterR = globalClusterR = {};
    panicButton.setVisible (false);
    const bool tight = bar.getWidth() < 1015;
    auto row = bar.withTrimmedLeft (tight ? 148 : 164).withTrimmedRight (12);

    const int viewW[] = { 58, 66, 58, 80 }, viewTight[] = { 44, 54, 46, 64 };
    for (int i = 0; i < gridtheory::kNumSeqViews; ++i)
    {
        viewTabs[(size_t) i].setBounds (row.removeFromLeft (tight ? viewTight[i] : viewW[i]).withTrimmedTop (5).withTrimmedBottom (4));
        viewTabs[(size_t) i].getProperties().set ("gtTight", tight);
        row.removeFromLeft (tight ? 4 : 8);
    }

    row = row.withSizeKeepingCentre (row.getWidth(), 26);
    // Joined: each button covers its neighbour's edge.
    auto joined = [] (juce::Rectangle<int> r, std::initializer_list<std::pair<juce::Component*, int>> parts)
    {
        for (const auto& [c, w] : parts)
        {
            c->setBounds (r.removeFromLeft (w));
            r = r.withLeft (r.getX() - 2);
        }
    };
    joined (row.removeFromRight (tight ? 162 : 196), { { &toolsButton, tight ? 66 : 76 }, { &midiButton, tight ? 52 : 64 }, { &muteButton, tight ? 48 : 60 } });
    row.removeFromRight (tight ? 6 : 14);
    // On and off one by one, so they stay apart: two lit ones must not merge.
    auto on = row.removeFromRight (tight ? 268 : 335);
    const std::pair<juce::Component*, int> switches[] = { { &songButton, tight ? 43 : 54 }, { &blockButton, tight ? 45 : 56 }, { &seqOnButton, tight ? 54 : 68 },
                                                          { &freezeButton, tight ? 52 : 62 }, { &fillButton, tight ? 32 : 42 }, { &recButton, tight ? 37 : 48 } };
    for (const auto& [c, w] : switches)
    {
        c->setBounds (on.removeFromLeft (w));
        on.removeFromLeft (1);
    }
}

void GridTheoryEditor::layoutContent()
{
    auto bounds = content.getLocalBounds();

    // Top bar: title + version + transport LED on the left, then the ARRANGE
    // cluster (Song / Block / SEQ / Freeze / Fill), then Settings / Mute on the
    // right. Mode selection moved to the left rail.
    const bool bold = ui::boldLook();
    auto topBar = bounds.removeFromTop (48);
    if (bold)
        layoutBoldTopBar (topBar);
    else
    {
        auto row = topBar.reduced (8, 0).withTrimmedTop (17).withTrimmedBottom (5);
        // Title area reserved by paint() — "GRID THEORY  v0.2.0  ●●".
        row.removeFromLeft (272);

        modeClusterR = {};   // modes live on the left rail now
        const int clusterTop = row.getY();
        const int arrX0 = row.getX();
        songButton .setBounds (row.removeFromLeft (50));
        row.removeFromLeft (3);
        blockButton.setBounds (row.removeFromLeft (50));
        row.removeFromLeft (3);
        seqOnButton.setBounds (row.removeFromLeft (62));
        row.removeFromLeft (3);
        freezeButton.setBounds (row.removeFromLeft (60));
        row.removeFromLeft (3);
        fillButton  .setBounds (row.removeFromLeft (44));
        row.removeFromLeft (3);
        recButton   .setBounds (row.removeFromLeft (44));
        arrangeClusterR = { arrX0, clusterTop, row.getX() - arrX0, row.getHeight() };

        // Right-hand cluster: Settings / Mute. Panic moved into the Settings
        // page (under MIDI Panic on the bottom strip). The actual panicButton
        // is still wired (kept invisible) so the APVTS attachment stays valid
        // for any external automation.
        panicButton.setVisible (false);
        // Narrower at the minimum window width, where 240 would run under Rec.
        auto right = topBar.removeFromRight (juce::jmin (240, topBar.getRight() - row.getX())).reduced (8, 0).withTrimmedTop (17).withTrimmedBottom (5);
        globalClusterR = right;
        int bw = (right.getWidth() - 16) / 3;
        toolsButton.setBounds (right.removeFromLeft (juce::jmax (66, bw))); right.removeFromLeft (8);
        midiButton .setBounds (right.removeFromLeft ((right.getWidth() - 8) / 2)); right.removeFromLeft (8);
        muteButton .setBounds (right);
    }

    // Left rail — MODE stack at the top, ACTS panel filling the middle,
    // VIEW cluster (scroll / zoom) pinned to the bottom. Chrome (background,
    // captions, divider) is painted in paintContent from these rects.
    {
        auto rail = bounds.removeFromLeft (96);
        leftRailR = rail;
        auto r = rail.reduced (8, 0);

        railModeCapR = r.removeFromTop (23);
        for (auto* b : { &monoBtn, &polyBtn, &drumBtn, &arpBtn })
        {
            b->setBounds (r.removeFromTop (24));
            r.removeFromTop (4);
        }
        chordBtn.setBounds ({});   // retired from the UI; engine keeps the mode

        // TOOLS pins to the very bottom of the rail, VIEW sits directly above
        // it (carve order matters: both come off the bottom, so the first one
        // carved ends up lowest). TOOLS is always visible, VIEW hides in Drum
        // mode, so keeping TOOLS anchored means the two buttons the user
        // reaches for don't move when the mode changes.
        // 16 caption + 4 x (24 + 4), plus slack so the last button clears the
        // rail's bottom frame in the 1-bit themes.
        auto tools = r.removeFromBottom (134);
        {
            auto t = tools;
            railToolsCapR = t.removeFromTop (16);
            for (auto* b : std::initializer_list<juce::TextButton*> { &makeBtn, &patternBtn, &moveBtn, &playBtn })
            {
                b->setBounds (t.removeFromTop (24));
                t.removeFromTop (4);
            }
        }

        // SHIFT: the whole Act a step left or right, an octave down or up.
        // Drum keeps the first row.
        auto shift = r.removeFromBottom (70);
        railShiftCapR = shift.removeFromTop (16);
        auto nudgeRow = shift.removeFromTop (26).reduced (0, 1);
        nudgeLeftBtn .setBounds (nudgeRow.removeFromLeft (nudgeRow.getWidth() / 2).reduced (1, 0));
        nudgeRightBtn.setBounds (nudgeRow.reduced (1, 0));
        auto octRow = shift.removeFromTop (26).reduced (0, 1);
        octDownBtn.setBounds (octRow.removeFromLeft (octRow.getWidth() / 2).reduced (1, 0));
        octUpBtn  .setBounds (octRow.reduced (1, 0));

        // VIEW row, sitting directly above SHIFT: scroll and zoom.
        auto view = r.removeFromBottom (46);
        railViewCapR = view.removeFromTop (16);
        auto row1 = view.removeFromTop (26).reduced (0, 1);
        const int quarter = row1.getWidth() / 4;
        scrollUpBtn.setBounds (row1.removeFromLeft (quarter).reduced (1, 0));
        scrollDnBtn.setBounds (row1.removeFromLeft (quarter).reduced (1, 0));
        zoomOutBtn .setBounds (row1.removeFromLeft (quarter).reduced (1, 0));
        zoomInBtn  .setBounds (row1.reduced (1, 0));

        // ActsPanel paints its own "Acts" header — no rail caption needed
        // (avoids ACTS-over-Acts duplication in the tightest rail region).
        r.removeFromTop (8);
        r.removeFromBottom (8);
        actsPanel.setBounds (r);
    }

    // Settings row — per-Act config chips. Layout left-to-right:
    //   Scale | Key | Rate | Feel | Length stepper | <gap> | Values | Act |
    //   Follow chords (not in Drum) | Mode-config (old Chord Acts only)
    // All Act-specific controls live on the left half of this row so the
    // user's eyes don't have to bounce between corners.
    auto modeRow = bounds.removeFromTop (32).reduced (12, 4);
    chipRowR = modeRow;
    chipRowDividers.clear();
    {
        // Bold look: the chips of a group share an edge.
        const int in = bold ? -2 : 4, between = bold ? 10 : 4;
        auto space = [&modeRow] (int n) { modeRow = modeRow.withLeft (modeRow.getX() + n); };
        const bool narrow = bold && modeRow.getWidth() < 760;
        if (bold) dragBtn.setBounds (modeRow.removeFromRight (narrow ? 104 : 118));
        scaleBtn  .setBounds (modeRow.removeFromLeft (100));
        space (in);
        keyBtn    .setBounds (modeRow.removeFromLeft (40));
        space (between);
        chipRowDividers.push_back (modeRow.getX() - 2);   // key & scale | timing
        rateBtn   .setBounds (modeRow.removeFromLeft (52));
        space (in);
        feelBtn   .setBounds (modeRow.removeFromLeft (48));
        space (between);
        chipRowDividers.push_back (modeRow.getX() - 2);   // timing | length
        // Length stepper: [−] [16] [+] — three contiguous chips totalling 80px.
        lengthMinusBtn.setBounds (modeRow.removeFromLeft (bold ? 26 : 22));
        if (bold) space (-2);
        lengthBtn     .setBounds (modeRow.removeFromLeft (40));
        if (bold) space (-2);
        lengthPlusBtn .setBounds (modeRow.removeFromLeft (bold ? 26 : 22));
        modeRow.removeFromLeft (12);    // visual gap before the action chips
        chipRowDividers.push_back (modeRow.getX() - 6);   // config | actions

        valuesBtn    .setBounds (modeRow.removeFromLeft (64));
        space (in);
        actMenuBtn   .setBounds (modeRow.removeFromLeft (narrow ? 74 : 84));
        space (in);
        followBtn    .setBounds (modeRow.removeFromLeft (narrow ? 98 : 112));
        space (in);
        modeConfigBtn.setBounds (modeRow.removeFromLeft (84));
    }

    // Mode strip below the chip row — inline ARP bar in Arp mode, inline
    // CHORD (assist) bar in Poly mode. One strip, mode decides the tenant.
    arpBarBounds = {};
    chordBarBounds = {};
    // Bold look: the views are in the top bar, so the row is only there for the
    // modes that have something to put in it.
    {
        const auto m = processor.getProject().acts[(size_t) processor.getCurrentActIndex()].mode;
        viewBarBounds = bounds.removeFromTop (! bold || m == gridtheory::Mode::Arp || m == gridtheory::Mode::Poly ? 30 : 0);
    }
    const bool tight = viewBarBounds.getWidth() < 820;
    auto stripLeft = viewBarBounds.reduced (12, 3);
    if (! bold)
    {
        auto tabs = stripLeft.removeFromRight (4 * (tight ? 54 : 62) + 3 * 3);
        for (int i = 0; i < gridtheory::kNumSeqViews; ++i)
        {
            viewTabs[(size_t) i].setBounds (tabs.removeFromLeft (tight ? 54 : 62));
            tabs.removeFromLeft (3);
        }
        stripLeft.removeFromRight (8);
        dragBtn.setBounds (stripLeft.removeFromRight (tight ? 108 : 118));
        stripLeft.removeFromRight (6);
        stripLeft = stripLeft.reduced (0, 1);
    }
    const auto stripMode = processor.getProject()
                               .acts[processor.getCurrentActIndex()].mode;
    if (stripMode == gridtheory::Mode::Arp)
    {
        arpBarBounds = viewBarBounds;
        auto r2 = stripLeft;
        arpBarLabel  .setBounds (r2.removeFromLeft (tight ? 0 : 36));
        const int gap = tight ? 3 : 6;
        arpPatternBox.setBounds (r2.removeFromLeft (tight ? 106 : 140)); r2.removeFromLeft (gap);
        arpRateBox   .setBounds (r2.removeFromLeft (70));  r2.removeFromLeft (gap);
        arpOctBox    .setBounds (r2.removeFromLeft (92));  r2.removeFromLeft (gap);
        arpLatchBtn  .setBounds (r2.removeFromLeft (52));
    }
    else if (stripMode == gridtheory::Mode::Poly)
    {
        chordBarBounds = viewBarBounds;
        auto r2 = stripLeft;
        chordBarLabel    .setBounds (r2.removeFromLeft (84));
        chordVoicingBox  .setBounds (r2.removeFromLeft (128)); r2.removeFromLeft (6);
        chordInversionBox.setBounds (r2.removeFromLeft (96));
    }

    // Main area: Block sequencer on bottom, Song strip above it (when on),
    // Act grid fills the rest. The Acts panel lives on the left rail now.
    auto mainArea = bounds;

    if (blockView.isVisible())
    {
        auto blockArea = mainArea.removeFromBottom (130);
        blockView.setBounds (blockArea.reduced (6, 6));
    }

    // Song strip takes another 120px below the grid (above the Block row) —
    // only when Song mode is on.
    if (songView.isVisible())
    {
        auto songArea = mainArea.removeFromBottom (120 + songView.extraHeight());
        songView.setBounds (songArea.reduced (6, 6));
    }

    // 1-bit themes frame everything above the Song/Block strips (grid plus
    // the GEN / Inspector / Pads docks) as one window.
    actWindowR = juce::Rectangle<int>::leftTopRightBottom (leftRailR.getRight() + 3, 51,
                                                          content.getWidth() - 3,
                                                          mainArea.getBottom() - 3);

    // GEN panel docks under the grid when open.
    if (genPanel.isVisible())
        genPanel.setBounds (mainArea.removeFromBottom (genPanel.preferredHeight()).reduced (6, 2));

    if (voicesPanel.isVisible())
        voicesPanel.setBounds (mainArea.removeFromBottom (gridtheory::VoicesPanel::kHeight).reduced (6, 2));

    if (developPanel.isVisible())
        developPanel.setBounds (mainArea.removeFromBottom (gridtheory::DevelopPanel::kHeight).reduced (6, 2));

    if (performPanel.isVisible())
        performPanel.setBounds (mainArea.removeFromBottom (gridtheory::PerformPanel::kHeight).reduced (6, 2));

    // Inspector docks to the right of the grid when open.
    if (inspector.isVisible())
        inspector.setBounds (mainArea.removeFromRight (190).reduced (0, 6).withTrimmedRight (6));
    if (padsPanel.isVisible())
        padsPanel.setBounds (mainArea.removeFromRight (padsPanel.preferredWidth (mainArea.getWidth())).reduced (0, 6).withTrimmedRight (6));

    actGrid.setBounds (mainArea.reduced (6, 6));

    // MOD page occupies exactly the grid's slot (Block/Song strips stay put),
    // so toggling it swaps one pane for the other with no reflow. Bounds are
    // kept in sync even while hidden so a resize behind it lands correctly.
    lfoPanel.setBounds (actGrid.getBounds());
    seqViews.setBounds (actGrid.getBounds());

    // Settings page covers the whole editor — keep it sized in lockstep with
    // the editor so it tracks live resizes.
    if (settingsPanel.isVisible())
        settingsPanel.setBounds (content.getLocalBounds());
}

void GridTheoryEditor::applyLook()
{
    seenLookVersion = ++lookVersion;
    applyTheme();
    layoutContent();
}

void GridTheoryEditor::setThemeIndex (int index)
{
    ui::setTheme (index);
    ui::saveThemeChoice (ui::themeIndex());
    applyLook();        // Classic has the older top bar
}

// Classic's note tokens are Palette.h's mode colours, so Classic looks as it
// always did; a 1-bit theme's are ink unless the Custom palette sets a mode.
void GridTheoryEditor::applyModeButtonColours()
{
    const auto& t = ui::theme();
    const std::pair<juce::TextButton*, juce::Colour> modeColours[] = {
        { &monoBtn, t.noteMono }, { &polyBtn, t.notePoly }, { &drumBtn, t.noteDrum },
        { &arpBtn, t.noteArp }, { &chordBtn, t.noteChord } };
    for (auto& [b, c] : modeColours)
        b->setColour (juce::TextButton::buttonOnColourId, c);
}

void GridTheoryEditor::applyTheme()
{
    sharedLF().applyThemeColours();
    applyModeButtonColours();
    arpBarLabel.setFont (ui::font (ui::Role::Caption, 13.0f, true));
    arpBarLabel.setColour (juce::Label::textColourId, ui::theme().arpAccent);
    chordBarLabel.setFont (ui::font (ui::Role::Caption, 13.0f, true));
    chordBarLabel.setColour (juce::Label::textColourId, ui::theme().chordAccent);
    lfoPanel.applyTheme();
    sendLookAndFeelChange();
    content.repaint();
    repaint();
}

void GridTheoryEditor::setSnapshotPlayhead (int step)
{
    actGrid.setPlayheadStep (step);
    blockView.repaint();
}

void GridTheoryEditor::setUiScale (float s)
{
    s = juce::jlimit (1.0f, 1.5f, s);
    {
        ScopedStateLock sl (processor.getStateLock());
        processor.getProject().uiScale = s;
    }
    processor.markStateDirty();
    applyUiScale();
}

void GridTheoryEditor::applyUiScale()
{
    const float s = getUiScale();
    if (std::abs (s - lastAppliedUiScale) < 0.001f) return;
    const float ratio = s / lastAppliedUiScale;
    lastAppliedUiScale = s;

    // Scale the window limits AND the current window size with the factor so
    // the logical layout keeps its designed space (150% on an unchanged
    // window would otherwise cramp the top bar below its 820px minimum).
    // NB: capture the size FIRST — setResizeLimits() calls
    // setBoundsConstrained() internally, so reading getWidth() after it
    // would double-scale whenever the old size gets clamped into the new
    // limits (e.g. going to 150% from the minimum window size).
    const int prevW = getWidth(), prevH = getHeight();
    setResizeLimits (juce::roundToInt (820.0f * s), juce::roundToInt (560.0f * s),
                     juce::roundToInt (2400.0f * s), juce::roundToInt (1600.0f * s));
    if (auto* c = getConstrainer())
        c->setSizeLimits (juce::roundToInt (820.0f * s), juce::roundToInt (560.0f * s),
                          juce::roundToInt (2400.0f * s), juce::roundToInt (1600.0f * s));
    setSize (juce::roundToInt ((float) prevW * ratio),
             juce::roundToInt ((float) prevH * ratio));
    resized();
}

void GridTheoryEditor::toggleBlockPageFollow()
{
    blockView.setPageFollowsPlayhead (! blockView.getPageFollowsPlayhead());
}

bool GridTheoryEditor::isBlockPageFollowEnabled() const
{
    return blockView.getPageFollowsPlayhead();
}
