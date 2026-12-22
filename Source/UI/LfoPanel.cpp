// LfoPanel.cpp
//
// Modeled on Loop Saboteur's MOD page. 16 act-tabs across the top, then four
// horizontal LFO strips (slots 1-4), each with an animated preview, shape /
// rate / sync / depth, an internal target, a MIDI CC output, and a
// reset-on-switch toggle. Cross-mod lives on the strip's right-click menu.
//
// Previously the "LFOs" tab of SettingsPanel. Same widgets, same wiring —
// it just hangs off the left rail's MOD button now instead of being buried
// two levels down in a modal.

#include "LfoPanel.h"
#include "Theme.h"
#include "../PluginProcessor.h"

namespace
{
    namespace ui = gridtheory::ui;
    const ui::ThemeColour accentColour  { &ui::Theme::accent };
    const ui::ThemeColour panelBgColour { &ui::Theme::inset };
    const ui::ThemeColour titleColour   { &ui::Theme::textStrong };
    const ui::ThemeColour captionColour { &ui::Theme::caption };

    void styleCaptionLabel (juce::Label& l)
    {
        l.setColour (juce::Label::textColourId, ui::theme().textMuted);
        l.setFont (ui::font (ui::Role::Caption, 13.0f));
    }

    constexpr const char* kLfoShapeNames[] = {
        "Sine", "Triangle", "Saw", "Square", "S&H", "AHD Env", "Vel Follow", "Drawn"
    };
    constexpr int kLfoShapeCount =
        (int) (sizeof (kLfoShapeNames) / sizeof (kLfoShapeNames[0]));

    // Waveform preview with a live playhead dot. The panel's timer feeds
    // phase/value from the LFOEngine's UI mirrors at ~30fps.
    class LfoMiniPreview : public juce::Component
    {
    public:
        gridtheory::LFOShape shape = gridtheory::LFOShape::Sine;
        float depth     = 1.0f;
        float livePhase = 0.0f;   // 0..1
        float liveValue = 0.0f;   // depth-scaled bipolar
        bool  liveDot   = false;  // draw the playhead dot?

        // Drawn shape: the table shown, and a callback when the mouse draws
        // into it (index, value, first point of the gesture?).
        std::array<float, gridtheory::kLfoDrawPoints> drawn {};
        bool  smooth    = false;
        std::function<void (int, float, bool)> onDraw;
        std::function<void (const juce::MouseEvent&)> onPopup;

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() || shape != gridtheory::LFOShape::Drawn)
            {
                if (onPopup) onPopup (e);
                return;
            }
            lastDrawIdx = -1;
            drawAt (e.position, true);
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (shape == gridtheory::LFOShape::Drawn && ! e.mods.isPopupMenu())
                drawAt (e.position, false);
        }
        void mouseMove (const juce::MouseEvent&) override
        {
            setMouseCursor (shape == gridtheory::LFOShape::Drawn ? juce::MouseCursor::CrosshairCursor
                                                                  : juce::MouseCursor::NormalCursor);
        }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (2.0f);
            const auto& T = ui::theme();
            g.setColour (T.arrangeBg);
            g.fillRoundedRectangle (r, T.cellRadius);
            g.setColour (T.divider);
            g.drawRoundedRectangle (r, T.cellRadius, 1.0f);

            // Centerline.
            float cy = r.getCentreY();
            g.setColour (T.dividerSoft);
            g.drawLine (r.getX(), cy, r.getRight(), cy, 1.0f);

            float ampScale = juce::jlimit (0.05f, 1.0f, std::abs (depth));
            // A drawn shape is shown full size, so the mouse draws 1:1.
            if (shape == gridtheory::LFOShape::Drawn) ampScale = 1.0f;
            float amp = (r.getHeight() * 0.4f) * ampScale;

            if (shape == gridtheory::LFOShape::Drawn)
            {
                // Point slots, faint, so it reads as something to draw on.
                g.setColour (juce::Colour (0xFF1E1E1E));
                for (int i = 1; i < gridtheory::kLfoDrawPoints; ++i)
                {
                    const float x = r.getX() + r.getWidth() * (float) i / (float) gridtheory::kLfoDrawPoints;
                    g.drawVerticalLine ((int) x, r.getY() + 2.0f, r.getBottom() - 2.0f);
                }
            }

            if (shape == gridtheory::LFOShape::VelocityFollower)
            {
                // No meaningful waveform — draw a level bar from the
                // centerline to the live value instead.
                float y = cy - liveValue * (r.getHeight() * 0.4f);
                g.setColour (accentColour.withAlpha (0.35f));
                g.fillRect (juce::Rectangle<float> (r.getX() + 2.0f, juce::jmin (cy, y),
                                                    r.getWidth() - 4.0f, std::abs (cy - y)));
                g.setColour (accentColour);
                g.drawLine (r.getX() + 2.0f, y, r.getRight() - 2.0f, y, 1.5f);
                return;
            }

            // Curve. Its 65 points depend only on the shape, the depth (via
            // amp) and the component's size; none of those change at the 30Hz
            // preview tick, only the dot below does. The old code rebuilt the
            // whole juce::Path from scratch on every single paint, which was
            // the bulk of the preview's cost for no visual difference, so the
            // path is cached and rebuilt only when one of its actual inputs
            // moves. Note the VelocityFollower branch above returns before
            // getting here, so the cache simply keeps whatever it last held
            // and the shape comparison picks the change up on the way back.
            if (curvePath.isEmpty()
                || curveShape != shape
                || std::abs (curveDepth - depth) > 1.0e-4f
                || curveBounds != r
                || curveDrawn != drawn || curveSmooth != smooth)
            {
                curveShape  = shape;
                curveDepth  = depth;
                curveBounds = r;
                curveDrawn  = drawn;
                curveSmooth = smooth;

                curvePath.clear();
                const int N = shape == gridtheory::LFOShape::Drawn && ! smooth ? 512 : 64;   // crisp steps
                for (int i = 0; i <= N; ++i)
                {
                    float ph = (float) i / (float) N;
                    float v  = shapeValue (ph);
                    float x = r.getX() + ph * r.getWidth();
                    float y = cy - v * amp;
                    if (i == 0) curvePath.startNewSubPath (x, y);
                    else        curvePath.lineTo (x, y);
                }
            }
            g.setColour (accentColour);
            g.strokePath (curvePath, juce::PathStrokeType (1.5f));

            // Live playhead dot.
            if (liveDot)
            {
                float ph = juce::jlimit (0.0f, 1.0f, livePhase);
                float x = r.getX() + ph * r.getWidth();
                float y = cy - shapeValue (ph) * amp;
                g.setColour (ui::theme().textStrong);
                g.fillEllipse (x - 2.5f, y - 2.5f, 5.0f, 5.0f);
            }
        }

    private:
        // Cached curve + the inputs it was built from. curvePath being empty is
        // the "never built" marker, so the initial values of the keys below do
        // not matter.
        juce::Path             curvePath;
        gridtheory::LFOShape   curveShape  = gridtheory::LFOShape::Sine;
        float                  curveDepth  = 0.0f;
        juce::Rectangle<float> curveBounds;
        std::array<float, gridtheory::kLfoDrawPoints> curveDrawn {};
        bool                   curveSmooth = false;
        int                    lastDrawIdx = -1;
        float                  lastDrawVal = 0.0f;

        void drawAt (juce::Point<float> p, bool begin)
        {
            if (! onDraw) return;
            auto r = getLocalBounds().toFloat().reduced (2.0f);
            const int   n   = gridtheory::kLfoDrawPoints;
            const int   idx = juce::jlimit (0, n - 1, (int) ((p.x - r.getX()) / juce::jmax (1.0f, r.getWidth()) * n));
            const float v   = juce::jlimit (-1.0f, 1.0f, (r.getCentreY() - p.y) / juce::jmax (1.0f, r.getHeight() * 0.4f));
            const float q   = std::round (v * 100.0f) / 100.0f;
            // Fill the points skipped by a fast drag, so a swipe leaves no gaps.
            if (lastDrawIdx >= 0 && std::abs (idx - lastDrawIdx) > 1)
            {
                const int dir = idx > lastDrawIdx ? 1 : -1;
                for (int i = lastDrawIdx + dir; i != idx; i += dir)
                {
                    const float t = (float) (i - lastDrawIdx) / (float) (idx - lastDrawIdx);
                    onDraw (i, std::round ((lastDrawVal + (q - lastDrawVal) * t) * 100.0f) / 100.0f, false);
                }
            }
            onDraw (idx, q, begin);
            lastDrawIdx = idx;
            lastDrawVal = q;
        }

        float shapeValue (float ph) const
        {
            using S = gridtheory::LFOShape;
            switch (shape)
            {
                case S::Sine:           return std::sin (ph * juce::MathConstants<float>::twoPi);
                case S::Triangle:       return (ph < 0.5f) ? (4.0f * ph - 1.0f) : (3.0f - 4.0f * ph);
                case S::Saw:            return 2.0f * ph - 1.0f;
                case S::Square:         return (ph < 0.5f) ? 1.0f : -1.0f;
                case S::SampleHold:
                {
                    int cycle = (int) std::floor (ph * 8.0f);
                    uint32_t h = (uint32_t) (cycle * 2654435761u);
                    return ((h & 0xFFFFu) / 32768.0f) - 1.0f;
                }
                case S::AHDEnvelope:
                    if (ph < 0.25f) return ph * 4.0f;
                    if (ph < 0.5f)  return 1.0f;
                    return 1.0f - (ph - 0.5f) * 2.0f;
                case S::VelocityFollower: return 0.0f;
                case S::Drawn:
                {
                    gridtheory::LFOConfig c;
                    c.drawn = drawn;
                    c.drawnSmooth = smooth;
                    return gridtheory::drawnLfoValue (c, ph);
                }
            }
            return 0.0f;
        }
    };

    // A single LFO strip — preview | shape | rate/sync | depth | targets | R.
    class LfoSlotStrip : public juce::Component
    {
    public:
        LfoSlotStrip (GridTheoryProcessor& p, int slotIdx)
            : processor (p), slot (slotIdx)
        {
            addAndMakeVisible (preview);
            // Display-only except for a Drawn shape, which the mouse draws
            // into. Right-clicks over it still open the strip's menu.
            preview.onPopup = [this] (const juce::MouseEvent& e)
            {
                if (e.mods.isPopupMenu()) showCrossModMenu();
            };
            preview.onDraw = [this] (int idx, float v, bool begin)
            {
                if (begin) processor.pushUndoSnapshotCoalesced ("lfo-draw");   // takes the lock itself
                {
                    ScopedStateLock sl (processor.getStateLock());
                    getCfg().drawn[(size_t) idx] = v;
                }
                preview.drawn[(size_t) idx] = v;
                preview.repaint();
                processor.markStateDirty();
            };

            auto initLabel = [this] (juce::Label& l, const char* text)
            {
                addAndMakeVisible (l);
                l.setText (text, juce::dontSendNotification);
                l.setComponentID ("lfoCaption");   // restyled by LfoPanel::applyTheme
                styleCaptionLabel (l);
                l.setInterceptsMouseClicks (false, false);
            };
            initLabel (shapeLbl,  "Shape");
            initLabel (rateLbl,   "Rate");
            initLabel (depthLbl,  "Depth");
            initLabel (targetLbl, "Target");
            initLabel (ccLbl,     "CC out");

            addAndMakeVisible (shapeBox);
            for (int i = 0; i < kLfoShapeCount; ++i)
                shapeBox.addItem (kLfoShapeNames[i], i + 1);
            shapeBox.onChange = [this] {
                int idx = juce::jlimit (0, kLfoShapeCount - 1, shapeBox.getSelectedItemIndex());
                {
                    ScopedStateLock sl (processor.getStateLock());
                    auto& cfg = getCfg();
                    // A slot drawn for the first time starts from the shape it had.
                    if ((gridtheory::LFOShape) idx == gridtheory::LFOShape::Drawn && gridtheory::drawnLfoIsEmpty (cfg))
                        gridtheory::LFOEngine::seedDrawnFrom (cfg, cfg.shape);
                    cfg.shape = (gridtheory::LFOShape) idx;
                    preview.drawn = cfg.drawn;
                }
                preview.shape = (gridtheory::LFOShape) idx;
                preview.repaint();
                processor.markStateDirty();
            };

            // Synced musical divisions. IDs are the rateDivision encoding
            // itself (1 = 1 bar ... 64 = 1/64).
            addAndMakeVisible (rateBox);
            struct Div { int id; const char* label; };
            static constexpr Div divs[] = {
                { 1, "1 bar" }, { 2, "1/2" }, { 4, "1/4" }, { 8, "1/8" },
                { 16, "1/16" }, { 32, "1/32" }, { 64, "1/64" },
            };
            for (const auto& d : divs)
                rateBox.addItem (d.label, d.id);
            rateBox.onChange = [this] {
                int id = rateBox.getSelectedId();
                if (id <= 0) return;
                {
                    ScopedStateLock sl (processor.getStateLock());
                    getCfg().rateDivision = id;
                }
                processor.markStateDirty();
            };

            // Free rate in Hz — shown instead of rateBox when unsynced.
            addChildComponent (rateHzSlider);
            rateHzSlider.setRange (0.05, 20.0, 0.01);
            rateHzSlider.setSkewFactorFromMidPoint (2.0);
            rateHzSlider.setSliderStyle (juce::Slider::LinearHorizontal);
            rateHzSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 18);
            rateHzSlider.setTextValueSuffix (" Hz");
            rateHzSlider.onValueChange = [this] {
                {
                    ScopedStateLock sl (processor.getStateLock());
                    getCfg().rateHz = (float) rateHzSlider.getValue();
                }
                processor.markStateDirty();
            };

            addAndMakeVisible (syncBtn);
            syncBtn.setClickingTogglesState (true);
            syncBtn.setTooltip ("Tempo-synced division, or free-running Hz");
            syncBtn.onClick = [this] {
                bool synced = syncBtn.getToggleState();
                {
                    ScopedStateLock sl (processor.getStateLock());
                    getCfg().synced = synced;
                }
                syncBtn.setButtonText (synced ? "Sync" : "Free");
                rateBox     .setVisible (synced);
                rateHzSlider.setVisible (! synced);
                processor.markStateDirty();
            };

            addAndMakeVisible (depthSlider);
            depthSlider.setRange (-1.0, 1.0, 0.01);
            depthSlider.setDoubleClickReturnValue (true, 0.0);
            depthSlider.setSliderStyle (juce::Slider::LinearHorizontal);
            depthSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, 18);
            depthSlider.onValueChange = [this] {
                float d = (float) depthSlider.getValue();
                {
                    ScopedStateLock sl (processor.getStateLock());
                    getCfg().depth = d;
                }
                preview.depth = d;
                preview.repaint();
                processor.markStateDirty();
            };

            // Internal destination — consumed by the Sequencer at fire time.
            addAndMakeVisible (targetBox);
            targetBox.addItem ("None",        1);
            targetBox.addItem ("Velocity",    2);
            targetBox.addItem ("Gate",        3);
            targetBox.addItem ("Probability", 4);
            targetBox.addItem ("Pitch",       5);     // scale steps
            targetBox.addItem ("Ratchet",     6);
            targetBox.addItem ("Strum",       7);
            targetBox.onChange = [this] {
                int id = targetBox.getSelectedId();
                {
                    ScopedStateLock sl (processor.getStateLock());
                    auto& cfg = getCfg();
                    switch (id)
                    {
                        case 2:  cfg.internalTargetParamID = gridtheory::lfo_target::velocity;    break;
                        case 3:  cfg.internalTargetParamID = gridtheory::lfo_target::gate;        break;
                        case 4:  cfg.internalTargetParamID = gridtheory::lfo_target::probability; break;
                        case 5:  cfg.internalTargetParamID = gridtheory::lfo_target::pitch;       break;
                        case 6:  cfg.internalTargetParamID = gridtheory::lfo_target::ratchet;     break;
                        case 7:  cfg.internalTargetParamID = gridtheory::lfo_target::strum;       break;
                        default: cfg.internalTargetParamID.clear();                               break;
                    }
                }
                processor.markStateDirty();
            };

            // MIDI CC destination — can be active alongside the internal one.
            addAndMakeVisible (ccBox);
            ccBox.addItem ("(off)", 1);
            for (int cc = 1; cc <= 127; ++cc)
            {
                juce::String label = "CC " + juce::String (cc);
                if (cc == 1)  label += " ModWheel";
                if (cc == 7)  label += " Volume";
                if (cc == 10) label += " Pan";
                if (cc == 11) label += " Expression";
                if (cc == 71) label += " Resonance";
                if (cc == 74) label += " Cutoff";
                ccBox.addItem (label, cc + 1);
            }
            ccBox.onChange = [this] {
                int id = ccBox.getSelectedId();
                {
                    ScopedStateLock sl (processor.getStateLock());
                    getCfg().midiCCNumber = (id <= 1) ? -1 : (id - 1);
                }
                processor.markStateDirty();
            };

            addAndMakeVisible (resetBtn);
            resetBtn.setClickingTogglesState (true);
            resetBtn.setTooltip ("Reset phase when this Act becomes active "
                                 "(off = free-run across Act switches)");
            resetBtn.onClick = [this] {
                {
                    ScopedStateLock sl (processor.getStateLock());
                    getCfg().resetOnSwitch = resetBtn.getToggleState();
                }
                processor.markStateDirty();
            };
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (6, 4);

            // Slot number + preview on the left, full strip height.
            r.removeFromLeft (14);                       // painted slot number
            preview.setBounds (r.removeFromLeft (96));
            r.removeFromLeft (6);

            // One label row above one control row, vertically centred.
            const int labelH = 15, ctlH = 22;
            int pad = juce::jmax (0, (r.getHeight() - labelH - ctlH - 2) / 2);
            r.removeFromTop (pad);
            auto labelRow = r.removeFromTop (labelH);
            r.removeFromTop (2);
            auto ctlRow   = r.removeFromTop (ctlH);

            auto take = [&] (int w) {
                auto l = labelRow.removeFromLeft (w);
                auto c = ctlRow  .removeFromLeft (w);
                return std::make_pair (l, c);
            };
            auto gap = [&] (int w) { labelRow.removeFromLeft (w); ctlRow.removeFromLeft (w); };

            // Reset toggle pinned on the right of the control row.
            resetBtn.setBounds (ctlRow.removeFromRight (26));
            labelRow.removeFromRight (26);
            gapRight (labelRow, ctlRow, 4);

            auto [sl1, sc1] = take (82);  shapeLbl.setBounds (sl1);  shapeBox.setBounds (sc1);
            gap (4);
            auto [rl, rc]   = take (118);
            rateLbl.setBounds (rl);
            syncBtn.setBounds (juce::Rectangle<int> (rc).removeFromRight (40));
            auto rateArea = rc.withTrimmedRight (44);
            rateBox     .setBounds (rateArea);
            rateHzSlider.setBounds (rateArea);
            gap (6);
            auto [tl, tc]   = take (92);  targetLbl.setBounds (tl); targetBox.setBounds (tc);
            gap (4);
            auto [cl, cc2]  = take (86);  ccLbl.setBounds (cl);     ccBox.setBounds (cc2);
            gap (6);
            depthLbl   .setBounds (labelRow);
            depthSlider.setBounds (ctlRow);
        }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            const auto& T = ui::theme();
            g.setColour (T.cardBg);
            g.fillRoundedRectangle (r, juce::jmin (5.0f, T.panelRadius));
            g.setColour (T.divider);
            g.drawRoundedRectangle (r, juce::jmin (5.0f, T.panelRadius), 1.0f);

            // Slot number in the left gutter.
            g.setColour (T.textStrong);
            g.setFont (ui::font (ui::Role::Mono, 13.0f, true));
            g.drawText (juce::String (slot + 1),
                        4, 0, 14, getHeight(), juce::Justification::centred);

            // Cross-mod badge under the slot number when routing is active.
            const auto& cfg = processor.getProject().acts[(size_t) currentActIdx].lfos[(size_t) slot];
            if (cfg.crossModTarget >= 0 && std::abs (cfg.crossModAmount) >= 0.001f)
            {
                g.setColour (accentColour);
                g.setFont (ui::font (ui::Role::Mono, 11.0f));
                g.drawText ("X" + juce::String (cfg.crossModTarget + 1),
                            1, getHeight() - 18, 20, 15, juce::Justification::centred);
            }
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu())
                showCrossModMenu();
        }

        // Pull current values out of the project for the given Act and load
        // them into the controls. Called by Body when the Act tab changes.
        void refreshFromProject (int actIdx)
        {
            currentActIdx = actIdx;
            const auto& cfg = processor.getProject().acts[(size_t) actIdx].lfos[(size_t) slot];
            shapeBox.setSelectedItemIndex ((int) cfg.shape, juce::dontSendNotification);
            preview.shape = cfg.shape;
            preview.depth = cfg.depth;
            preview.drawn = cfg.drawn;
            preview.smooth = cfg.drawnSmooth;
            rateBox.setSelectedId (cfg.rateDivision, juce::dontSendNotification);
            if (rateBox.getSelectedId() <= 0)   // stored value not in the list
                rateBox.setSelectedId (16, juce::dontSendNotification);
            rateHzSlider.setValue (cfg.rateHz, juce::dontSendNotification);
            syncBtn.setToggleState (cfg.synced, juce::dontSendNotification);
            syncBtn.setButtonText (cfg.synced ? "Sync" : "Free");
            rateBox     .setVisible (cfg.synced);
            rateHzSlider.setVisible (! cfg.synced);
            depthSlider.setValue (cfg.depth, juce::dontSendNotification);

            int tgtId = 1;
            if      (cfg.internalTargetParamID == gridtheory::lfo_target::velocity)    tgtId = 2;
            else if (cfg.internalTargetParamID == gridtheory::lfo_target::gate)        tgtId = 3;
            else if (cfg.internalTargetParamID == gridtheory::lfo_target::probability) tgtId = 4;
            else if (cfg.internalTargetParamID == gridtheory::lfo_target::pitch)       tgtId = 5;
            else if (cfg.internalTargetParamID == gridtheory::lfo_target::ratchet)     tgtId = 6;
            else if (cfg.internalTargetParamID == gridtheory::lfo_target::strum)       tgtId = 7;
            targetBox.setSelectedId (tgtId, juce::dontSendNotification);

            ccBox.setSelectedId (cfg.midiCCNumber < 1 ? 1 : cfg.midiCCNumber + 1,
                                 juce::dontSendNotification);
            resetBtn.setToggleState (cfg.resetOnSwitch, juce::dontSendNotification);
            preview.repaint();
            repaint();
        }

        // Called by Body's timer — feed live phase/value into the preview.
        void updateLive (float phase, float value, bool actIsActive)
        {
            // Only invalidate when the picture would actually differ. The timer
            // fires at 30Hz whether or not anything moved (a stopped transport,
            // a slot whose LFO is idle, or an Act that isn't the active one all
            // republish the same numbers indefinitely), and the old
            // unconditional repaint() re-stroked a pixel-identical preview each
            // time. Only the playhead dot depends on phase/value, so an
            // unchanged phase, value and dot state means there is nothing to do.
            const bool unchanged = preview.liveDot == actIsActive
                                && std::abs (preview.livePhase - phase) < 1.0e-4f
                                && std::abs (preview.liveValue - value) < 1.0e-4f;

            preview.livePhase = phase;
            preview.liveValue = value;
            preview.liveDot   = actIsActive;

            if (! unchanged)
                preview.repaint();
        }

    private:
        static void gapRight (juce::Rectangle<int>& a, juce::Rectangle<int>& b, int w)
        {
            a.removeFromRight (w);
            b.removeFromRight (w);
        }

        gridtheory::LFOConfig& getCfg()
        {
            return processor.getProject().acts[(size_t) currentActIdx].lfos[(size_t) slot];
        }

        void showCrossModMenu()
        {
            const auto cfg = getCfg();   // copy for menu ticks
            juce::PopupMenu menu;
            menu.addSectionHeader ("LFO " + juce::String (slot + 1) + " cross-mod");

            juce::PopupMenu tgtMenu;
            tgtMenu.addItem ("None", true, cfg.crossModTarget < 0, [this] {
                { ScopedStateLock sl (processor.getStateLock()); getCfg().crossModTarget = -1; }
                processor.markStateDirty(); repaint();
            });
            for (int t = 0; t < 4; ++t)
            {
                if (t == slot) continue;
                tgtMenu.addItem ("LFO " + juce::String (t + 1), true, cfg.crossModTarget == t,
                    [this, t] {
                        { ScopedStateLock sl (processor.getStateLock()); getCfg().crossModTarget = t; }
                        processor.markStateDirty(); repaint();
                    });
            }
            menu.addSubMenu ("Modulate", tgtMenu);

            juce::PopupMenu paramMenu;
            paramMenu.addItem ("Rate (+/- 2 octaves)", true, cfg.crossModParam == 0, [this] {
                { ScopedStateLock sl (processor.getStateLock()); getCfg().crossModParam = 0; }
                processor.markStateDirty();
            });
            paramMenu.addItem ("Depth (additive)", true, cfg.crossModParam == 1, [this] {
                { ScopedStateLock sl (processor.getStateLock()); getCfg().crossModParam = 1; }
                processor.markStateDirty();
            });
            menu.addSubMenu ("Parameter", paramMenu);

            juce::PopupMenu amtMenu;
            for (int pct : { -100, -50, -25, 0, 25, 50, 100 })
            {
                float amt = (float) pct / 100.0f;
                amtMenu.addItem (juce::String (pct) + "%", true,
                                 std::abs (cfg.crossModAmount - amt) < 0.01f,
                    [this, amt] {
                        { ScopedStateLock sl (processor.getStateLock()); getCfg().crossModAmount = amt; }
                        processor.markStateDirty(); repaint();
                    });
            }
            menu.addSubMenu ("Amount", amtMenu);

            menu.addSeparator();
            menu.addSectionHeader ("Drawn shape");
            menu.addItem ("Smooth between points", true, cfg.drawnSmooth, [this] {
                { ScopedStateLock sl (processor.getStateLock()); getCfg().drawnSmooth = ! getCfg().drawnSmooth; }
                refreshFromProject (currentActIdx);
                processor.markStateDirty();
            });
            juce::PopupMenu fromMenu;
            for (int si = 0; si < (int) gridtheory::LFOShape::VelocityFollower; ++si)
                fromMenu.addItem (kLfoShapeNames[si], [this, si] {
                    processor.pushUndoSnapshot();
                    {
                        ScopedStateLock sl (processor.getStateLock());
                        auto& c = getCfg();
                        gridtheory::LFOEngine::seedDrawnFrom (c, (gridtheory::LFOShape) si);
                        c.shape = gridtheory::LFOShape::Drawn;
                    }
                    refreshFromProject (currentActIdx);
                    processor.markStateDirty();
                });
            menu.addSubMenu ("Draw from", fromMenu);
            menu.addItem ("Clear drawing", true, true, [this] {
                processor.pushUndoSnapshot();
                { ScopedStateLock sl (processor.getStateLock()); getCfg().drawn.fill (0.0f); }
                refreshFromProject (currentActIdx);
                processor.markStateDirty();
            });

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
        }

        GridTheoryProcessor& processor;
        int slot          = 0;
        int currentActIdx = 0;

        LfoMiniPreview    preview;
        juce::Label       shapeLbl, rateLbl, depthLbl, targetLbl, ccLbl;
        juce::ComboBox    shapeBox, rateBox, targetBox, ccBox;
        juce::TextButton  syncBtn  { "Sync" };
        juce::TextButton  resetBtn { "R" };
        juce::Slider      rateHzSlider, depthSlider;
    };
}

// ===========================================================================
// LfoPanel::Body — Act selector strip + four LFO strips. A 30fps timer
// animates the previews from the engine's lock-free UI mirrors.
// ===========================================================================

class LfoPanel::Body : public juce::Component,
                       private juce::Timer
{
public:
    explicit Body (GridTheoryProcessor& p)
        : processor (p)
    {
        int n = (int) processor.getProject().acts.size();
        for (int i = 0; i < juce::jmin (16, n); ++i)
        {
            auto* b = new juce::TextButton (juce::String::charToString ((juce::juce_wchar) ('A' + i)));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (4242);
            b->onClick = [this, i] { setActiveAct (i); };
            actTabs.add (b);
            addAndMakeVisible (*b);
        }

        for (int s = 0; s < 4; ++s)
        {
            auto* sp = new LfoSlotStrip (processor, s);
            holder.strips.add (sp);
            holder.addAndMakeVisible (*sp);
        }

        stripView.setViewedComponent (&holder, false);
        stripView.setScrollBarsShown (true, false);
        addAndMakeVisible (stripView);

        // Land on the Act the user is editing, not always A.
        setActiveAct (processor.getCurrentActIndex());
    }

    void resized() override
    {
        auto r = getLocalBounds();

        // Act tab strip
        auto tabRow = r.removeFromTop (24);
        int n = actTabs.size();
        int tabW = (n > 0) ? tabRow.getWidth() / n : 0;
        for (int i = 0; i < n; ++i)
            actTabs[i]->setBounds (tabRow.removeFromLeft (tabW).reduced (1));

        r.removeFromTop (6);

        stripView.setBounds (r);

        // Each strip wants 96px but squeezes to a 56px floor before the
        // viewport starts scrolling. That floor matters: at the 820x560
        // minimum window with the Song strip showing, the MOD page only gets
        // ~170px, which is short of 4 x 56 — without the viewport slots 3 and
        // 4 were silently clipped off the bottom with no way to reach them.
        const int slots = juce::jmax (1, holder.strips.size());
        const int avail = juce::jmax (0, r.getHeight());
        holder.stripH   = juce::jlimit (58, 96, avail / slots);

        const int wanted = holder.stripH * slots;
        const int sbW    = (wanted > avail) ? stripView.getScrollBarThickness() : 0;
        holder.setSize (juce::jmax (0, r.getWidth() - sbW), wanted);
    }

    void syncToCurrentAct() { setActiveAct (processor.getCurrentActIndex()); }

    // Preview animation is driven by LfoPanel::visibilityChanged — JUCE only
    // notifies the component whose own visible flag changed, and the thing the
    // editor shows/hides is the parent LfoPanel, not this Body.
    void startAnim() { setActiveAct (processor.getCurrentActIndex()); startTimerHz (30); }
    void stopAnim()  { stopTimer(); }

private:
    // Scroll host for the four slot strips.
    struct StripHolder : public juce::Component
    {
        juce::OwnedArray<LfoSlotStrip> strips;
        int stripH = 96;

        void resized() override
        {
            auto r = getLocalBounds();
            for (auto* sp : strips)
                sp->setBounds (r.removeFromTop (stripH).reduced (0, 2));
        }
    };

    void timerCallback() override
    {
        if (! isShowing()) return;
        const auto& seq    = processor.getSequencer();
        const auto& engine = seq.getLFOEngine();
        const bool  active = seq.getActiveActIndex() == currentAct && seq.isPlaying();
        for (int s = 0; s < holder.strips.size(); ++s)
            holder.strips[s]->updateLive (engine.displayPhase (currentAct, s),
                                          engine.displayValue (currentAct, s),
                                          active);
    }

    void setActiveAct (int idx)
    {
        currentAct = juce::jlimit (0, (int) processor.getProject().acts.size() - 1, idx);
        for (int i = 0; i < actTabs.size(); ++i)
            actTabs[i]->setToggleState (i == currentAct, juce::dontSendNotification);
        for (auto* sp : holder.strips) sp->refreshFromProject (currentAct);
    }

    GridTheoryProcessor& processor;
    juce::OwnedArray<juce::TextButton> actTabs;
    StripHolder    holder;
    juce::Viewport stripView;
    int currentAct = 0;
};

// ===========================================================================

LfoPanel::LfoPanel (GridTheoryProcessor& p)
    : body (std::make_unique<Body> (p))
{
    addAndMakeVisible (*body);
}

LfoPanel::~LfoPanel() = default;

void LfoPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    const auto& T = ui::theme();
    g.setColour (panelBgColour);
    g.fillRoundedRectangle (r, T.panelRadius);
    g.setColour (T.divider);
    g.drawRoundedRectangle (r.reduced (0.5f), T.panelRadius, 1.0f);

    // Title strip — "MOD" in the display face, with a one-line reminder of
    // what the Act tabs below it are for.
    g.setColour (titleColour);
    g.setFont (ui::font (ui::Role::Display, 20.0f * T.displaySize / 26.0f));
    g.drawText ("MOD", 14, 8, 80, 22, juce::Justification::centredLeft);

    g.setColour (captionColour);
    g.setFont (ui::font (ui::Role::Caption, 13.0f));
    g.drawText ("4 LFOs per Act - right-click a strip for cross-mod",
                72, 10, juce::jmax (0, getWidth() - 86), 18,
                juce::Justification::centredLeft);
}

void LfoPanel::resized()
{
    auto r = getLocalBounds().reduced (10);
    r.removeFromTop (26);            // title strip painted above
    body->setBounds (r);
}

void LfoPanel::syncToCurrentAct()
{
    body->syncToCurrentAct();
}

void LfoPanel::visibilityChanged()
{
    // This has to live here rather than on Body: JUCE only calls
    // visibilityChanged on the component whose own flag was toggled, and the
    // editor shows/hides LfoPanel. Body's copy never fired, which is why the
    // 30fps preview timer used to run for the whole life of the editor.
    if (isVisible())
        body->startAnim();
    else
        body->stopAnim();
}

void LfoPanel::applyTheme()
{
    std::function<void (juce::Component&)> walk = [&walk] (juce::Component& c)
    {
        for (auto* child : c.getChildren())
        {
            if (auto* l = dynamic_cast<juce::Label*> (child))
                if (l->getComponentID() == "lfoCaption")
                    styleCaptionLabel (*l);
            walk (*child);
        }
    };
    walk (*this);
    repaint();
}
