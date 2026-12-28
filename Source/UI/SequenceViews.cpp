// SequenceViews.cpp

#include "SequenceViews.h"
#include "ContextMenus.h"
#include "../Generators.h"
#include "NotePads.h"
#include "Theme.h"

namespace gridtheory
{

namespace
{
    constexpr float kTau = juce::MathConstants<float>::twoPi;

    juce::Colour bg()    { return ui::theme().gridBg; }
    juce::Colour ink()   { return ui::theme().text; }
    juce::Colour dim()   { return ui::theme().gridLine; }
    juce::Colour mid()   { return ui::theme().textDim; }
    juce::Colour go()    { return ui::theme().oneBit ? ui::theme().playheadFill : ui::theme().playheadGlow; }
    juce::Colour sel()   { return ui::theme().selection; }
    juce::Colour faint (float a = 0.09f) { return bg().interpolatedWith (ink(), a); }

    juce::String letter (int act) { return juce::String::charToString ((juce::juce_wchar) ('A' + act)); }

    // Text that is left out rather than squeezed or drawn too small to read.
    void words (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> box, float size, juce::Colour c,
                juce::Justification j = juce::Justification::centredLeft, bool bold = true)
    {
        if (size < 11.0f || box.getWidth() < 8.0f) return;
        size = juce::jmin (size, 60.0f);
        const auto* f = &ui::font (ui::Role::Ui, size, bold);
        while (juce::GlyphArrangement::getStringWidthInt (*f, t) > (int) box.getWidth())
        {
            if ((size -= 4.0f) < 12.0f) return;
            f = &ui::font (ui::Role::Ui, size, bold);
        }
        g.setFont (*f);
        g.setColour (c);
        g.drawText (t, box.toNearestInt(), j, false);
    }

    void frame (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, int line)
    {
        g.setColour (c);
        g.drawRect (r.toNearestInt(), line);
    }

    int beatOf (const Act& a) { return 4 * gridSplitOf (a); }
}

SequenceViews::SequenceViews (Project& p, StateLockType& l, Sequencer& s, ActGridComponent& g)
    : project (p), stateLock (l), seq (s), grid (g)
{
    coming.reserve (1024);
    setOpaque (true);
    setWantsKeyboardFocus (true);
}

void SequenceViews::setView (SeqView v)
{
    view = v;
    grab = {};
    said = {};
    fittedOn.fill (false);
    ringH.fill (0.0f);
    coming.clear();
    forecastAct = -1;
    lastLook = lastPlay = 0;
    if (view == SeqView::Dive) { refreshGroups(); openAtCurrentAct(); moveCamera (true); }
    setVisible (view != SeqView::Grid);
    repaint();
}

void SequenceViews::resized()
{
    ringH.fill (0.0f);
    forecastAct = -1;
    if (view == SeqView::Dive) moveCamera (true);
}

// ---------------------------------------------------------------------------
// Shared
// ---------------------------------------------------------------------------

int SequenceViews::pitchOf (const Act& a, Rows r, int row) const
{
    if (a.mode == Mode::Drum) return row >= 0 && row < (int) a.drum.lanes.size() ? a.drum.lanes[(size_t) row].midiNote : -1;
    const int p = rawSemitoneForRow (a.scale, a.key, r.lo + row, 0);
    return p >= 0 && p <= 127 ? p : -1;
}

int SequenceViews::rowOf (const Act& a, Rows r, int pitch) const
{
    if (a.mode == Mode::Drum) return drumLaneIndexForPitch (a, pitch);
    return rowForPitch (a.scale, a.key, pitch, 0) - r.lo;
}

SequenceViews::Rows SequenceViews::fittedRows (int i)
{
    const auto& a = project.acts[(size_t) i];
    if (a.mode == Mode::Drum) return { 0, juce::jmax (1, (int) a.drum.lanes.size()) };
    int lo = 1000, hi = -1000;
    for (int s = 0; s < actLength (a); ++s)
        for (const auto& n : a.steps[(size_t) s].notes)
        {
            const int r = rowForPitch (a.scale, a.key, n.pitch, 0);
            lo = juce::jmin (lo, r); hi = juce::jmax (hi, r);
        }
    for (int p = 0; p < 128 && a.mode == Mode::Arp; ++p)
        if (a.arp.hasExtraKey (p)) { const int r = rowForPitch (a.scale, a.key, p, 0); lo = juce::jmin (lo, r); hi = juce::jmax (hi, r); }
    const int octave = scaleDegreesPerOctave (a.scale);
    if (lo > hi) lo = hi = 4 * octave + octave / 2;
    lo -= 2; hi += 2;
    if (const int want = 2 * octave + 1, have = hi - lo + 1; have < want) { lo -= (want - have) / 2; hi = lo + want - 1; }
    auto& f = fitted[(size_t) i];
    if (fittedOn[(size_t) i])
    {
        // Two rows of room are plenty: only follow the notes when they get out.
        const int top = f.lo + f.count - 1;
        if (lo + 2 > f.lo && hi - 2 < top) return f;
        if (grab.on) return f;
        lo = juce::jmin (lo, f.lo); hi = juce::jmax (hi, top);
    }
    fittedOn[(size_t) i] = true;
    return f = { lo, hi - lo + 1 };
}

juce::Colour SequenceViews::noteColour (const Act& a, int lane) const
{
    const auto& T = ui::theme();
    switch (a.mode)
    {
        case Mode::Drum: return lane >= 0 && lane < (int) a.drum.lanes.size() ? ui::laneColour (a.drum.lanes[(size_t) lane].colourARGB, lane) : T.noteDrum;
        case Mode::Mono: return T.noteMono;
        case Mode::Arp:  return T.noteArp;
        case Mode::Poly:
        default:         return T.notePoly;
    }
}

int SequenceViews::playStep (int lane) const
{
    if (! playing) return -1;
    return act().mode == Mode::Drum ? grid.playStepOf (lane) : grid.playStepOf (-1);
}

int SequenceViews::selectedLane() const
{
    return juce::jlimit (0, juce::jmax (0, (int) act().drum.lanes.size() - 1), chosenLane);
}

void SequenceViews::select (int actIdx, int step, int pitch)
{
    if (actIdx != actIndex()) return;
    const auto& a = act();
    if (a.mode == Mode::Drum)
        if (const int l = drumLaneIndexForPitch (a, pitch); l >= 0) chosenLane = l;
    grid.setFocus (step, noteIndexAt (a.steps[(size_t) step], pitch));
}

juce::String SequenceViews::rowName (const Act& a, Rows r, int row) const
{
    if (a.mode == Mode::Drum) return row >= 0 && row < (int) a.drum.lanes.size() ? a.drum.lanes[(size_t) row].name : juce::String();
    const int p = pitchOf (a, r, row);
    return p >= 0 ? explain::pitchName (p) : juce::String();
}

// The names down the left, the same as the grid's.
void SequenceViews::paintNames (juce::Graphics& g, juce::Rectangle<int> area, Rows rows, int height)
{
    const auto& a = act();
    const bool drum = a.mode == Mode::Drum;
    const int  octave = scaleDegreesPerOctave (a.scale);
    const float rh = (float) height / (float) rows.count;
    const auto f = grid.getFocus();
    for (int r = 0; r < rows.count; ++r)
    {
        const auto cell = juce::Rectangle<float> ((float) area.getX(), (float) (area.getY() + height) - rh * (float) (r + 1), (float) area.getWidth(), rh);
        const int  p = pitchOf (a, rows, r);
        const bool tonic = ! drum && ((rows.lo + r) % octave + octave) % octave == 0;
        const bool now = a.mode == Mode::Arp && p >= 0 && p == sounding;
        const bool key = a.mode == Mode::Arp && p >= 0 && isArpKey (a, p);
        if (now || key)
        {
            g.setColour (now ? go() : noteColour (a, 0));
            g.fillRect (cell.reduced (2.0f, 1.0f).toNearestInt());
        }
        if (! drum && rh < 13.0f && ! tonic) continue;
        const bool on = drum && f.step >= 0 && r == selectedLane();
        words (g, rowName (a, rows, r), cell.reduced (6.0f, 0.0f), juce::jlimit (12.0f, drum ? 24.0f : 20.0f, rh * (drum ? 0.62f : 0.8f)),
               now || key ? bg() : on ? sel() : drum || tonic ? ink() : mid(), drum ? juce::Justification::centredLeft : juce::Justification::centredRight);
    }
}

void SequenceViews::say (const juce::String& t)
{
    said = t;
    saidMs = juce::Time::getMillisecondCounter();
    repaint();
}

// ---------------------------------------------------------------------------
// Editing: one set of gestures for the three views
// ---------------------------------------------------------------------------

void SequenceViews::beginEdit()
{
    if (grab.snapped) return;
    grab.snapped = true;
    if (onBeginEdit) onBeginEdit();        // takes the state lock itself
}

void SequenceViews::edited()
{
    lastLook = 0;
    repaint();
    if (onChanged) onChanged();
}

void SequenceViews::change (const std::function<void (Act&)>& fn, int actIdx)
{
    ScopedStateLock sl (stateLock);
    fn (project.acts[(size_t) juce::jlimit (0, 15, actIdx)]);
}

void SequenceViews::press (const Hit& h, juce::Point<float> at, bool selectOnly)
{
    const auto& a = project.acts[(size_t) h.act];
    grab = {};
    grab.on = true; grab.hit = h; grab.act = h.act; grab.step = h.step; grab.pitch = h.pitch; grab.from = at;
    grab.what = h.whatFixed ? h.what : dragValueFor (project, a.mode);

    if (h.kind == Hit::Kind::Whole)        // a ring of the Orbit view: every note of the step
    {
        const int from = a.mode == Mode::Arp ? arpTriggerAt (a, h.step) : h.step;
        grab.had = from >= 0 && ! a.steps[(size_t) from].notes.empty();
        if (grab.had) grab.step = from;
        else if (! h.source && ! selectOnly)
        {
            // A new step says what the one before it said.
            std::vector<int> pitches;
            for (int k = 1; k < actLength (a) && pitches.empty(); ++k)
                for (const auto& n : a.steps[(size_t) ((h.step + actLength (a) - k) % actLength (a))].notes) pitches.push_back (n.pitch);
            if (pitches.empty()) pitches = pitchesFor (project, a, rawSemitoneForRow (a.scale, a.key, scaleDegreesPerOctave (a.scale) * 4, 0));
            beginEdit();
            change ([&] (Act& x)
            {
                if (x.mode == Mode::Arp) toggleArpTrigger (x, h.step, pitches.front());
                else for (int p : pitches) addNote (x, h.step, p);
            }, h.act);
        }
        const auto& s = a.steps[(size_t) grab.step];
        if (! s.notes.empty()) grab.pitch = s.notes.front().pitch;
        if (grab.what == DragValue::Pitch && ! h.whatFixed) grab.what = DragValue::Level;
    }
    else if (a.mode == Mode::Arp)
    {
        const int from = arpTriggerAt (a, h.step);
        grab.had = from >= 0;
        if (grab.had) grab.step = from;
        else if (! selectOnly)
        {
            beginEdit();
            change ([&] (Act& x) { toggleArpTrigger (x, h.step, h.pitch); }, h.act);
        }
        const auto& s = a.steps[(size_t) grab.step];
        if (! s.notes.empty() && noteIndexAt (s, h.pitch) < 0) grab.pitch = s.notes.front().pitch;
    }
    else
    {
        const int from = noteCovering (a, h.step, h.pitch);
        grab.had = from >= 0;
        if (grab.had) grab.step = from;
        else if (! selectOnly)
        {
            const auto pitches = pitchesFor (project, a, h.pitch);
            beginEdit();
            change ([&] (Act& x) { for (int p : pitches) addNote (x, h.step, p); }, h.act);
            if (onPreviewNote) for (int p : pitches) onPreviewNote (juce::jlimit (1, 16, a.midiChannel), p, 0.8f);
        }
    }

    grab.was = a.steps[(size_t) juce::jlimit (0, 63, grab.step)];
    if (const int i = noteIndexAt (grab.was, grab.pitch); i >= 0) grab.lengthWas = juce::jmax (1, grab.was.notes[(size_t) i].lengthSteps);
    select (h.act, grab.step, grab.pitch);
    if (selectOnly) grab.on = false;
    say (ui::noteWords (a, grab.step, grab.pitch));
    if (grab.snapped) edited();
}

void SequenceViews::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    grab = {};
    if (onPress && onPress (e)) return;
    const auto h = hitAt (e.position);
    using K = Hit::Kind;

    if (e.mods.isPopupMenu())
    {
        const auto anchor = juce::Rectangle<int> (e.getScreenX(), e.getScreenY(), 1, 1);
        if (h.kind == K::Group && groups[(size_t) h.group].song >= 0 && onSongCellMenu) onSongCellMenu (groups[(size_t) h.group].song, e.getScreenPosition());
        else if (h.kind == K::Cell && h.group >= 0)
        {
            const auto& gr = groups[(size_t) h.group];
            const int c = gr.cells[(size_t) h.cell].cell;
            if (gr.block >= 0 && c >= 0)
            {
                if (onPickBlock) onPickBlock (gr.block);
                if (onBlockCellMenu) onBlockCellMenu (c, e.getScreenPosition());
            }
        }
        else if (h.kind == K::Name && h.lane >= 0 && act().mode == Mode::Drum) grid.openLaneMenu (h.lane, e.getScreenPosition());
        else if (h.kind == K::Note || h.kind == K::Whole)
        {
            if (h.act != actIndex() && onPickAct) onPickAct (h.act);
            const auto& a = act();
            int step = h.step, pitch = h.kind == K::Note ? h.pitch : -1;
            if (h.kind == K::Note)
                if (const int from = a.mode == Mode::Arp ? arpTriggerAt (a, step) : noteCovering (a, step, pitch); from >= 0) step = from;
            if (pitch >= 0 && noteIndexAt (a.steps[(size_t) step], pitch) < 0) pitch = -1;
            if (pitch >= 0) select (actIndex(), step, pitch); else grid.setFocus (step, -1);
            showStepMenu (this, a, step, pitch, grid.stepEditorFor (step), anchor,
                          h.kind == K::Note ? h.pitch : -1);
        }
        return;
    }

    switch (h.kind)
    {
        case K::Note:
        case K::Whole:
            if (h.act != actIndex() && onPickAct) onPickAct (h.act);
            press (h, e.position, e.mods.isShiftDown());
            break;
        case K::Key:
        {
            auto work = std::make_unique<Act>();
            const auto& a = act();
            work->mode = a.mode; work->arp = a.arp; work->steps = a.steps;
            if (! toggleArpKey (*work, h.pitch)) { say ("The arp needs at least one key"); break; }
            beginEdit();
            change ([&] (Act& x) { std::swap (x.arp, work->arp); std::swap (x.steps, work->steps); }, actIndex());
            const bool on = isArpKey (act(), h.pitch);
            say (explain::pitchName (h.pitch) + (on ? ": a key the arp walks through" : ": not in the arp"));
            if (on && onPreviewNote) onPreviewNote (juce::jlimit (1, 16, act().midiChannel), h.pitch, 0.8f);
            edited();
            break;
        }
        case K::Name:
            if (h.ring >= 0) chosenRing = h.ring;
            if (h.lane >= 0) chosenLane = h.lane;
            moving = true;
            repaint();
            break;
        case K::LoopLess:
        case K::LoopMore:
        {
            const int by = h.kind == K::LoopMore ? 1 : -1;
            const auto all = rings();
            if (h.ring < 0 || h.ring >= (int) all.size()) break;
            const auto ring = all[(size_t) h.ring];
            beginEdit();
            change ([&] (Act& x)
            {
                if (ring.kind == Ring::Kind::Drum)        setLaneLength (x, ring.lane, ring.count + by);
                else if (ring.kind == Ring::Kind::Rhythm) setLoopPlaces (x, LoopPart::Rhythm, ring.count + by);
                else if (ring.kind == Ring::Kind::Pitch)  setLoopPlaces (x, LoopPart::Pitch, ring.count + by);
                else if (ring.kind == Ring::Kind::Level)  setLoopPlaces (x, LoopPart::Level, ring.count + by);
            }, actIndex());
            edited();
            break;
        }
        case K::Group: atGroup = h.group; atCell = 0; goTo (1); break;
        case K::Cell:
            atGroup = h.group; atCell = h.cell;
            goTo (2);
            break;
        case K::Crumb: goTo (h.cell); break;
        case K::None:  break;
    }
}

void SequenceViews::mouseDrag (const juce::MouseEvent& e)
{
    if (! grab.on) return;
    const auto by = e.position - grab.from;
    if (! grab.moved && std::abs (grab.hit.end ? by.x : by.y) < 6.0f) return;
    if (grab.was.notes.empty()) return;
    grab.moved = true;
    beginEdit();

    int now = grab.pitch;
    if (grab.hit.end)
    {
        const int len = juce::jlimit (1, juce::jmax (1, actLength (project.acts[(size_t) grab.act]) - grab.step),
                                      grab.lengthWas + juce::roundToInt (by.x / juce::jmax (4.0f, grab.hit.stepW)));
        change ([&] (Act& x)
        {
            if (const int i = noteIndexAt (x.steps[(size_t) grab.step], grab.pitch); i >= 0)
            {
                auto& n = x.steps[(size_t) grab.step].notes[(size_t) i];
                n.lengthSteps = len; n.gate = 0.95f;
            }
        }, grab.act);
    }
    else if (grab.hit.kind == Hit::Kind::Whole)
        change ([&] (Act& x) { dragStep (x, grab.step, grab.was, grab.what, -by.y, grab.hit.span, grab.hit.row); }, grab.act);
    else
    {
        change ([&] (Act& x) { now = dragNote (x, grab.step, grab.was, grab.pitch, grab.what, -by.y, grab.hit.span, grab.hit.row); }, grab.act);
        if (now < 0) return;
    }
    const auto& a = project.acts[(size_t) grab.act];
    if (grab.hit.kind == Hit::Kind::Whole && ! a.steps[(size_t) grab.step].notes.empty()) now = a.steps[(size_t) grab.step].notes.front().pitch;
    const auto f = grid.getFocus();
    const auto& notes = a.steps[(size_t) grab.step].notes;
    const int  was = f.step == grab.step && f.noteIdx >= 0 && f.noteIdx < (int) notes.size() ? notes[(size_t) f.noteIdx].pitch : -1;
    if (was != now)
    {
        select (grab.act, grab.step, now);
        if (grab.what == DragValue::Pitch && ! grab.hit.end && onPreviewNote) onPreviewNote (juce::jlimit (1, 16, a.midiChannel), now, 0.8f);
    }
    say (ui::noteWords (a, grab.step, now));
    edited();
}

void SequenceViews::mouseUp (const juce::MouseEvent&)
{
    if (! grab.on) return;
    const auto g = grab;
    grab.on = false;
    // A click on a note that was there takes it away again, as on the grid.
    if (g.moved || ! g.had || g.hit.source || g.hit.end || ui::clickSelects()) return;
    grab.snapped = false;
    beginEdit();
    change ([&] (Act& x)
    {
        auto& notes = x.steps[(size_t) g.step].notes;
        if (x.mode == Mode::Arp)                                   toggleArpTrigger (x, g.hit.step, g.pitch);
        else if (g.hit.kind == Hit::Kind::Whole)                   notes.clear();
        else if (x.mode == Mode::Poly && project.chordAssistOn)    notes.clear();
        else                                                       removeNote (x, g.step, g.pitch);
    }, g.act);
    grid.clearFocus();
    said = {};
    edited();
}

void SequenceViews::mouseMove (const juce::MouseEvent& e)
{
    const auto h = hitAt (e.position);
    setMouseCursor (h.kind == Hit::Kind::None ? juce::MouseCursor::NormalCursor
                  : h.end ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::PointingHandCursor);
}

juce::String SequenceViews::getTooltip()
{
    if (juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) return {};
    const auto h = hitAt (getMouseXYRelative().toFloat());
    using K = Hit::Kind;
    if (h.kind == K::Key)      return "Click: this key in the arp, or out of it";
    if (h.kind == K::Group)    return "Click to go in. Right-click: this cell of the Song";
    if (h.kind == K::Cell)     return "Click to open this Act. Right-click: this cell of the Block";
    if (h.kind == K::Name && h.lane >= 0) return "Click to make this ring bigger. Right-click: mute, length, swing, note";
    if (h.kind == K::Name)     return "Click to choose this ring";
    if (h.kind == K::LoopLess || h.kind == K::LoopMore) return "How long this ring goes before it starts over";
    if ((h.kind == K::Note || h.kind == K::Whole) && ui::explainNotes())
    {
        const auto& a = project.acts[(size_t) h.act];
        int step = h.step;
        if (h.kind == K::Note)
            if (const int from = a.mode == Mode::Arp ? arpTriggerAt (a, step) : noteCovering (a, step, h.pitch); from >= 0) step = from;
        const auto& s = a.steps[(size_t) step];
        if (s.notes.empty()) return {};
        const int i = h.kind == K::Note ? noteIndexAt (s, h.pitch) : 0;
        return i < 0 && a.mode != Mode::Arp ? juce::String() : describeStep (a, step, juce::jmax (0, i));
    }
    return {};
}

void SequenceViews::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (view == SeqView::Ahead)
    {
        if (act().mode != Mode::Drum && std::abs (w.deltaY) > 0.0f)
        {
            grid.mouseWheelMove (e.getEventRelativeTo (&grid), w);
            repaint();
        }
        return;
    }
    if (view != SeqView::Dive || std::abs (w.deltaY) < 0.02f) return;
    // One push of the wheel or trackpad is one level, however long it rolls.
    const auto now = juce::Time::getMillisecondCounter();
    if (now - wheelMs < 420) return;
    wheelMs = now;
    if ((w.isReversed ? -w.deltaY : w.deltaY) < 0.0f) { goOut(); return; }
    if (depth > 2) return;
    const auto h = hitAt (e.position);
    if (h.kind == Hit::Kind::Group) { atGroup = h.group; atCell = 0; goTo (1); }
    else if (h.kind == Hit::Kind::Cell) { atGroup = h.group; atCell = h.cell; goTo (2); }
    else if (h.kind == Hit::Kind::Note)
    {
        atStep = h.step;
        atRow = juce::jmax (0, rowOf (act(), fittedRows (actIndex()), h.pitch));
        select (actIndex(), h.step, h.pitch);
        goTo (3);
    }
}

void SequenceViews::zoomOrScroll (int rows)
{
    if (view == SeqView::Dive || view == SeqView::Orbit)
    {
        auto r = fittedRows (actIndex());
        r.lo = juce::jlimit (0, 80, r.lo + rows);
        fitted[(size_t) actIndex()] = r;
    }
    repaint();
}

SequenceViews::Hit SequenceViews::hitAt (juce::Point<float> p)
{
    auto h = view == SeqView::Orbit ? hitOrbit (p) : view == SeqView::Dive ? hitDive (p) : view == SeqView::Ahead ? hitAhead (p) : Hit();
    if (h.kind == Hit::Kind::Note && h.pitch < 0) h.kind = Hit::Kind::None;
    return h;
}

// ---------------------------------------------------------------------------
// The clock
// ---------------------------------------------------------------------------

void SequenceViews::feedForecast (bool changed)
{
    const int  ai   = actIndex();
    const bool jump = playing != wasPlaying || ai != forecastAct || pos < forecastAtPos - 0.01 || pos > forecastAtPos + 8.0;
    const double want = view == SeqView::Ahead ? juce::jlimit (16.0, 96.0, (double) getWidth() / 26.0) : 4.0;
    ++forecastTicks;
    // Half a second is how long a knob or an LFO elsewhere can go unnoticed.
    if (jump || changed || (playing && (forecastTicks >= 30 || pos + want > forecast.until())))
    {
        const double wasFrom = pos;
        if (jump) coming.clear();
        forecast.run (seq, project, stateLock, ai, want + 6.0);
        const double from = forecast.from();
        coming.erase (std::remove_if (coming.begin(), coming.end(), [&] (const ForecastNote& n) { return n.at >= from - 1.0e-4 || n.at < from - 12.0; }), coming.end());
        coming.insert (coming.end(), forecast.notes().begin(), forecast.notes().end());
        forecastTicks = 0;
        forecastAct   = ai;
        forecastAtPos = wasFrom;
    }
    if (pos > forecastAtPos && pos < forecastAtPos + 8.0 && ! jump) forecastAtPos = pos;
    wasPlaying = playing;

    sounding = -1;
    if (act().mode == Mode::Arp && playing)
        for (const auto& n : coming)
        {
            if (n.at > pos) break;
            if (n.plays && pos < n.at + juce::jmax (0.5f, n.hold)) sounding = n.shown;
        }
}

void SequenceViews::tick()
{
    const int ai = actIndex();
    playing = seq.isPlaying() && seq.getActiveActIndex() == ai;
    pos     = playing ? juce::jmax (0.0, seq.getActStepPos()) : 0.0;
    ++ticks;

    bool changed = false;
    if (ticks % 8 == 0 || lastLook == 0)
    {
        auto look = grid.look();
        auto mix = [&look] (juce::int64 v) { look = (look ^ (juce::uint64) v) * 1099511628211ull; look ^= look >> 29; };
        if (view == SeqView::Dive)
        {
            for (const auto& a : project.acts) { mix ((juce::int64) stepsSignature (a.steps)); mix (a.length); mix ((int) a.mode); mix (a.name.hashCode64()); }
            for (const auto& c : project.song.cells) mix (c.blockIndex);
            for (const auto& b : project.blocks) { mix (b.length); mix (b.name.hashCode64()); for (const auto& c : b.cells) mix (c.actIndex); }
        }
        const auto f = grid.getFocus();
        mix (f.step); mix (f.noteIdx); mix (seq.getTimeSigNumerator()); mix (seq.getTimeSigDenominator());
        if (look != lastLook)
        {
            lastLook = look;
            changed = true;
            if (act().mode == Mode::Arp) refreshWalk();
            if (view == SeqView::Dive && ! grab.on) { refreshGroups(); if (ai != groups[(size_t) atGroup].cells[(size_t) atCell].act && depth >= 2) { openAtCurrentAct(); moving = true; } }
        }
    }
    const bool seen = isVisible();
    if ((seen && view == SeqView::Ahead) || (act().mode == Mode::Arp && playing) || wasPlaying) feedForecast (changed);
    else sounding = -1;
    if (! seen) return;

    if (said.isNotEmpty() && ! grab.on && juce::Time::getMillisecondCounter() - saidMs > 2500) { said = {}; repaint(); }

    if (view == SeqView::Dive && moving) { moveCamera (false); repaint(); }

    // Where everything that plays is: paint only when that moves.
    juce::uint64 at = 1469598103934665603ull;
    auto mix = [&at] (juce::int64 v) { at = (at ^ (juce::uint64) (v + 7)) * 1099511628211ull; };
    mix (playing); mix (sounding); mix (playStep (-1));
    for (int l = 0; l < 16; ++l) mix (playStep (l));
    if (view == SeqView::Orbit) { const auto& m = grid.getVoiceMarks(); mix (m.pitch); mix (m.velocity); }
    if (view == SeqView::Dive)  { mix (seq.isPlaying()); mix (seq.getCurrentSongCell()); mix (seq.getCurrentBlockCell()); mix (seq.getActiveActIndex()); mix (seq.getCurrentActStep()); }
    if (changed || at != lastPlay || (view == SeqView::Orbit && moving) || (view == SeqView::Ahead && playing)) repaint();
    lastPlay = at;
}

void SequenceViews::settle()
{
    playing = seq.isPlaying() && seq.getActiveActIndex() == actIndex();
    lastLook = 0; ticks = 7;
    tick();
    for (int i = 0; i < 200 && moving; ++i) { if (view == SeqView::Orbit) rings(); else break; }
    if (view == SeqView::Dive) moveCamera (true);
    repaint();
}

void SequenceViews::paint (juce::Graphics& g)
{
    g.fillAll (ui::theme().windowBg);
    if (view == SeqView::Orbit) paintOrbit (g);
    else if (view == SeqView::Dive) paintDive (g);
    else if (view == SeqView::Ahead) paintAhead (g);
}

// ---------------------------------------------------------------------------
// Orbit
// ---------------------------------------------------------------------------

SequenceViews::OrbitPlace SequenceViews::orbitPlace() const
{
    OrbitPlace p;
    const float w = (float) getWidth(), h = (float) getHeight();
    p.listW = w >= 480.0f ? (w >= 640.0f ? 230 : 180) : 0;
    p.R  = juce::jmax (40.0f, juce::jmin (h * 0.5f - 6.0f, (w - (float) p.listW) * 0.5f - 8.0f));
    // Beside the names, in the middle of the room that is left.
    p.cx = p.listW > 0 ? (float) p.listW + (w - (float) p.listW) * 0.5f : w * 0.5f;
    p.cy = h * 0.5f;
    return p;
}

// Whole octaves of keys, from the key note at or under the lowest one up to
// the highest the octave setting reaches.
std::vector<int> SequenceViews::keyRows() const
{
    const auto& a = act();
    const int oct = scaleDegreesPerOctave (a.scale);
    int lo = 4 * oct, hi = lo;
    bool any = false;
    for (int p : pool)
    {
        const int r = rowForPitch (a.scale, a.key, p, 0);
        lo = any ? juce::jmin (lo, r) : r; hi = any ? juce::jmax (hi, r) : r; any = true;
    }
    lo = floorDiv (lo, oct) * oct;
    const int n = juce::jlimit (2, juce::jmax (2, 42 / oct), floorDiv (hi - lo, oct) + 1) * oct;
    std::vector<int> v;
    for (int i = 0; i < n; ++i) v.push_back (rawSemitoneForRow (a.scale, a.key, lo + i, 0));
    return v;
}

void SequenceViews::refreshWalk()
{
    const auto& a = act();
    const auto pools = buildArpPools (a, {});
    pool = pools.sortedPool;
    const auto& from = a.arp.pattern == ArpPattern::AsPlaced ? pools.placedPool : pools.sortedPool;
    walk.clear();
    const int n = (int) from.size();
    if (n < 2) return;
    // Once round the pattern; for the random ones, a stretch of what it is like.
    const bool random = a.arp.pattern == ArpPattern::Random || a.arp.pattern == ArpPattern::RandomWalk;
    const int  len = random ? 12 : a.arp.pattern == ArpPattern::UpDown ? 2 * n - 2 : a.arp.pattern == ArpPattern::Pedal ? 2 * n - 2 : n;
    juce::Random rng (9);
    int last = 0;
    for (int i = 0; i <= juce::jmin (64, len); ++i)
    {
        last = juce::jlimit (0, n - 1, arpIndexFor (a.arp.pattern, i, n, last, rng));
        walk.push_back (from[(size_t) last]);
    }
}

std::vector<SequenceViews::Ring> SequenceViews::rings()
{
    const auto& a = act();
    const float R = orbitPlace().R;
    std::vector<Ring> v;
    using K = Ring::Kind;
    if (a.mode == Mode::Drum)
    {
        const int n = juce::jmin (32, (int) a.drum.lanes.size());
        const float r0 = R * 0.22f, u = (R - r0) / ((float) n + 1.6f);
        moving = false;
        for (int i = 0; i < n; ++i)
        {
            Ring q;
            q.kind = K::Drum; q.lane = n - 1 - i; q.name = a.drum.lanes[(size_t) q.lane].name;
            q.count = laneLength (a, a.drum.lanes[(size_t) q.lane]);
            q.now = playStep (q.lane);
            const float want = q.lane == selectedLane() ? u * 2.6f : u;
            auto& h = ringH[(size_t) q.lane];
            if (h <= 0.0f || std::abs (h - want) < 0.4f) h = want;
            else { h += (want - h) * 0.25f; moving = true; }
            q.h = h;
            v.push_back (q);
        }
        float total = 0.0f, r = r0;
        for (auto& q : v) total += q.h;
        for (auto& q : v) { q.h *= (R - r0) / juce::jmax (1.0f, total); q.r = r; r += q.h; }     // always out to the rim
        return v;
    }
    moving = false;
    const auto& marks = grid.getVoiceMarks();
    const int now = playStep (-1);
    // Which place of a loop the playhead is on: the note last begun.
    auto place = [&] (LoopPart part, int marked)
    {
        if (now < 0) return -1;
        const auto from = loopSources (a, part);
        int best = -1;
        for (int i = 0; i < (int) from.size(); ++i)
            if (marked >= 0 ? from[(size_t) i] == marked : from[(size_t) i] <= now) best = i;
        return best;
    };
    if (a.mode == Mode::Arp)
    {
        Ring k; k.kind = K::Keys; k.r = R * 0.48f; k.h = R * 0.28f; k.name = "Keys"; k.count = (int) keyRows().size();
        v.push_back (k);
    }
    else
    {
        Ring l; l.kind = K::Level; l.r = R * 0.18f; l.h = R * 0.17f; l.name = "Level";
        l.count = loopPlaces (a, LoopPart::Level); l.now = place (LoopPart::Level, a.loops.velLen > 0 ? marks.velocity : -1);
        Ring p; p.kind = K::Pitch; p.r = R * 0.37f; p.h = R * 0.41f; p.name = a.mode == Mode::Mono ? "Pitch" : "Chords";
        p.count = loopPlaces (a, LoopPart::Pitch); p.now = place (LoopPart::Pitch, a.loops.pitchLen > 0 ? marks.pitch : -1);
        v.push_back (l);
        v.push_back (p);
    }
    Ring r; r.kind = K::Rhythm; r.r = R * 0.80f; r.h = R * 0.20f; r.name = "Rhythm"; r.count = rhythmLength (a); r.now = now;
    v.push_back (r);
    return v;
}

namespace
{
    // An arc-shaped cell. Angles from 12 o'clock.
    void wedge (juce::Graphics& g, float cx, float cy, float r0, float r1, float a0, float a1, juce::Colour c, float hollow = 0.0f)
    {
        if (a1 <= a0 || r1 <= r0) return;
        juce::Path p;
        p.addCentredArc (cx, cy, r1, r1, 0.0f, a0, a1, true);
        p.addCentredArc (cx, cy, juce::jmax (0.1f, r0), juce::jmax (0.1f, r0), 0.0f, a1, a0, false);
        p.closeSubPath();
        g.setColour (c);
        if (hollow > 0.0f) g.strokePath (p, juce::PathStrokeType (hollow));
        else               g.fillPath (p);
    }
}

juce::Rectangle<int> SequenceViews::listRow (int index, int count) const
{
    const int gap = juce::jmin (count > 4 ? 46 : 70, getHeight() / juce::jmax (1, count));
    return { 0, getHeight() / 2 - gap * count / 2 + gap * index, orbitPlace().listW - 10, gap };
}

void SequenceViews::paintRingList (juce::Graphics& g, const std::vector<Ring>& all)
{
    if (orbitPlace().listW == 0) return;
    const auto& a = act();
    const int n = (int) all.size();
    for (int i = 0; i < n; ++i)
    {
        // Outermost at the bottom, like the grid's rows.
        const auto& q  = all[(size_t) i];
        const auto  r  = listRow (i, n);
        const bool  on = q.kind == Ring::Kind::Drum ? q.lane == selectedLane() : i == juce::jlimit (0, n - 1, chosenRing);
        const float size = juce::jlimit (12.0f, on ? 28.0f : 22.0f, (float) r.getHeight() * 0.8f);
        const bool  muted = q.kind == Ring::Kind::Drum && a.drum.lanes[(size_t) q.lane].muted;
        auto box = r.toFloat().withTrimmedLeft (12.0f);
        auto num = box.removeFromRight (on && q.kind != Ring::Kind::Keys ? 88.0f : 60.0f);
        words (g, q.name, box, size, on ? sel() : muted ? mid() : ink());
        if (on && q.kind != Ring::Kind::Keys)
        {
            // Shorter and longer, either side of the number.
            const auto less = num.removeFromLeft (26.0f), more = num.removeFromRight (26.0f);
            words (g, juce::String::fromUTF8 ("\xe2\x88\x92"), less, 24.0f, sel(), juce::Justification::centred);
            words (g, "+", more, 24.0f, sel(), juce::Justification::centred);
            words (g, juce::String (q.count), num, juce::jmin (22.0f, size), sel(), juce::Justification::centred);
        }
        else
            words (g, juce::String (q.count), num.withTrimmedRight (30.0f), size,
                   q.kind != Ring::Kind::Keys && q.count != actLength (a) ? ink() : mid(), juce::Justification::centredRight);
    }
}

void SequenceViews::paintOrbit (juce::Graphics& g)
{
    const auto& a = act();
    const auto  P = orbitPlace();
    const auto  all = rings();
    const auto  focus = grid.getFocus();
    const int   rr = (int) all.size() - 1;

    // One ring's cells, and what is in each.
    auto cells = [&] (const Ring& q, bool on, auto&& inside)
    {
        const float st = kTau / (float) juce::jmax (1, q.count);
        const float pad = juce::jmin (st * 0.2f, 2.2f / (q.r + q.h * 0.5f));
        const auto  empty = faint (on ? 0.15f : 0.09f);
        for (int i = 0; i < q.count; ++i)
        {
            const float a0 = st * (float) i + pad * 0.5f, a1 = st * (float) (i + 1) - pad * 0.5f;
            const bool now = i == q.now;
            // The start of a beat is a little lighter, so a ring can be counted.
            const bool beat = q.kind != Ring::Kind::Keys && i % beatOf (a) == 0;
            wedge (g, P.cx, P.cy, q.r + 1.0f, q.r + q.h - 1.0f, a0, a1, now ? go() : beat ? empty.interpolatedWith (ink(), 0.10f) : empty);
            inside (i, a0, a1, now);
        }
    };
    // A step's repeats, each as far out as it is loud.
    auto slices = [&] (const Ring& q, const GridStep& s, const Note& n, int total, float a0, float a1, juce::Colour c, bool flat)
    {
        const float gap = total > 1 ? juce::jmin ((a1 - a0) / (float) total * 0.18f, 2.0f / q.r) : 0.0f;
        for (int i = 0; i < total; ++i)
        {
            const auto  hit = ratchetShapeAt (s, i, total);
            const float amp = flat ? juce::jlimit (0.25f, 1.0f, (float) hit.velScale) : repeatLevel (s, n, i, total);
            const float x0 = a0 + (a1 - a0) * (float) hit.start, x1 = x0 + (a1 - a0) * (float) hit.length - (i + 1 < total ? gap : 0.0f);
            const float in = juce::jmin (3.0f, q.h * 0.14f);
            const bool  chancy = n.probability < 0.995f;
            wedge (g, P.cx, P.cy, q.r + in + (chancy ? 1.0f : 0.0f), q.r + in + (q.h - 2.0f * in) * juce::jmax (0.15f, amp) - (chancy ? 1.0f : 0.0f),
                   x0, x1, c, chancy ? juce::jlimit (1.2f, 2.5f, q.h * 0.09f) : 0.0f);
        }
    };

    for (int i = 0; i < (int) all.size(); ++i)
    {
        const auto& q = all[(size_t) i];
        if (q.kind == Ring::Kind::Drum)
        {
            const bool on = q.lane == selectedLane();
            const auto& lane = a.drum.lanes[(size_t) q.lane];
            cells (q, on, [&] (int s, float a0, float a1, bool now)
            {
                const auto& st = a.steps[(size_t) s];
                const int  ni = noteIndexAt (st, lane.midiNote);
                if (ni < 0) return;
                const auto& n = st.notes[(size_t) ni];
                const bool off = st.muted || lane.muted;
                const bool chosen = focus.step == s && focus.noteIdx == ni;
                slices (q, st, n, noteRepeats (a.mode, st, n), a0, a1, now ? bg() : off ? mid() : chosen ? sel() : noteColour (a, q.lane), false);
            });
        }
        else if (q.kind == Ring::Kind::Rhythm)
        {
            const float st = kTau / (float) q.count;
            cells (q, chosenRing >= rr, [] (int, float, float, bool) {});
            for (int s = 0; s < q.count; ++s)
            {
                const auto& step = a.steps[(size_t) s];
                if (step.notes.empty()) continue;
                Note n = step.notes.front();
                int  len = 1;
                for (const auto& m : step.notes)
                {
                    n.velocity = juce::jmax (n.velocity, m.velocity);
                    n.probability = juce::jmin (n.probability, m.probability);
                    len = juce::jmax (len, m.lengthSteps);
                }
                const int total = noteRepeats (a.mode, step, n);
                const float pad = juce::jmin (st * 0.2f, 2.2f / (q.r + q.h * 0.5f));
                const auto colour = step.muted ? mid() : focus.step == s ? sel() : noteColour (a, 0);
                if (total > 1 || a.mode == Mode::Arp)
                {
                    // Each step under a long Arp note is a trigger of its own.
                    for (int k = 0; k < (a.mode == Mode::Arp ? len : 1) && s + k < q.count; ++k)
                        slices (q, step, n, total, st * (float) (s + k) + pad, st * (float) (s + k + 1) - pad, s + k == q.now ? bg() : colour, a.mode != Mode::Arp);
                }
                else
                {
                    // As long as it sounds.
                    const float to = juce::jmin ((float) q.count, (float) s + (float) len * (n.slide && a.mode == Mode::Mono ? 1.0f : juce::jlimit (0.05f, 1.0f, n.gate)));
                    slices (q, step, n, 1, st * (float) s + pad, juce::jmax (st * (float) s + pad + 0.01f, st * to - pad * 0.5f), colour, true);
                    if (q.now >= s && (float) q.now < to)
                    {
                        juce::Graphics::ScopedSaveState ss (g);
                        juce::Path clip;
                        clip.addPieSegment (P.cx - P.R - 2, P.cy - P.R - 2, 2 * P.R + 4, 2 * P.R + 4, st * (float) q.now + pad * 0.5f, st * (float) (q.now + 1) - pad * 0.5f, 0.0f);
                        g.reduceClipRegion (clip);
                        slices (q, step, n, 1, st * (float) s + pad, juce::jmax (st * (float) s + pad + 0.01f, st * to - pad * 0.5f), bg(), true);
                    }
                }
            }
        }
        else if (q.kind == Ring::Kind::Level || q.kind == Ring::Kind::Pitch)
        {
            const bool pitch = q.kind == Ring::Kind::Pitch;
            const auto from = loopSources (a, pitch ? LoopPart::Pitch : LoopPart::Level);
            const auto rows = fittedRows (actIndex());
            cells (q, chosenRing == i, [&] (int at, float a0, float a1, bool now)
            {
                if (at >= (int) from.size()) return;
                const auto& step = a.steps[(size_t) from[(size_t) at]];
                if (step.notes.empty()) return;
                const auto c = now ? bg() : focus.step == from[(size_t) at] ? sel() : noteColour (a, 0);
                if (! pitch)
                {
                    float vel = 0.0f;
                    for (const auto& n : step.notes) vel = juce::jmax (vel, n.velocity);
                    wedge (g, P.cx, P.cy, q.r + 3.0f, q.r + 3.0f + (q.h - 6.0f) * juce::jmax (0.12f, vel), a0, a1, c);
                    return;
                }
                const float u = (q.h - 6.0f) / (float) rows.count;
                for (const auto& n : step.notes)
                {
                    const int  r  = juce::jlimit (0, rows.count - 1, rowOf (a, rows, n.pitch));
                    const float top = q.r + 3.0f + (float) (r + 1) * u;
                    if (a.mode == Mode::Mono) wedge (g, P.cx, P.cy, q.r + 3.0f, top, a0, a1, c);
                    else                      wedge (g, P.cx, P.cy, juce::jmax (q.r + 2.0f, top - juce::jmax (4.0f, u - 1.0f)), top, a0, a1, c);
                }
                if (a.mode == Mode::Mono && (a1 - a0) * (q.r + q.h * 0.5f) > 26.0f)
                {
                    const int   r   = juce::jlimit (0, rows.count - 1, rowOf (a, rows, step.notes.front().pitch));
                    const bool  in  = (float) (r + 1) * u > 26.0f;
                    const float rad = q.r + 3.0f + (float) (r + 1) * u + (in ? -11.0f : 11.0f), an = (a0 + a1) * 0.5f;
                    words (g, explain::pitchName (step.notes.front().pitch),
                           juce::Rectangle<float> (40.0f, 18.0f).withCentre ({ P.cx + std::sin (an) * rad, P.cy - std::cos (an) * rad }),
                           14.0f, in ? (now ? go() : bg()) : now ? bg() : ink(), juce::Justification::centred);
                }
            });
        }
        else    // the keys and the way through them
        {
            const auto keys = keyRows();
            const int  n = (int) keys.size();
            cells (q, chosenRing == i, [&] (int k, float a0, float a1, bool)
            {
                const int  p = keys[(size_t) k];
                const bool now = p == sounding, own = isArpKey (a, p), copy = std::binary_search (pool.begin(), pool.end(), p);
                if (now || own) wedge (g, P.cx, P.cy, q.r + 1.0f, q.r + q.h - 1.0f, a0, a1, now ? go() : noteColour (a, 0));
                else if (copy)  wedge (g, P.cx, P.cy, q.r + 2.0f, q.r + q.h - 2.0f, a0, a1, noteColour (a, 0), 2.0f);
                const float an = (a0 + a1) * 0.5f, rad = q.r + q.h * 0.5f;
                if ((a1 - a0) * rad > 16.0f)
                    words (g, explain::pitchName (p).retainCharacters ("ABCDEFG#"),
                           juce::Rectangle<float> (30.0f, 22.0f).withCentre ({ P.cx + std::sin (an) * rad, P.cy - std::cos (an) * rad }),
                           juce::jlimit (12.0f, 24.0f, P.R * 0.09f), now || own ? bg() : copy ? ink() : mid(), juce::Justification::centred);
            });
            juce::Path way;
            bool begun = false;
            for (size_t w = 0; w < walk.size(); ++w)
            {
                const auto at = std::find (keys.begin(), keys.end(), walk[w]);
                if (at == keys.end()) continue;
                const float an = kTau * ((float) (at - keys.begin()) + 0.5f) / (float) n, rad = q.r * 0.95f;
                const juce::Point<float> pt { P.cx + std::sin (an) * rad, P.cy - std::cos (an) * rad };
                if (begun) way.lineTo (pt); else way.startNewSubPath (pt);
                begun = true;
            }
            g.setColour (ink());
            g.strokePath (way, juce::PathStrokeType (juce::jlimit (1.5f, 3.0f, P.R * 0.012f), juce::PathStrokeType::mitered));
            g.setColour (ui::theme().windowBg);
            g.fillEllipse (juce::Rectangle<float> (P.R * 0.42f, P.R * 0.42f).withCentre ({ P.cx, P.cy }));
        }
    }

    // The middle: the note sounding, the beat, or the Act.
    juce::String inside = letter (actIndex());
    auto colour = ink();
    if (a.mode == Mode::Arp && sounding >= 0)          { inside = explain::pitchName (sounding); colour = go(); }
    else if (a.mode == Mode::Drum && playing)          { inside = juce::String (juce::jmax (0, playStep (-1)) / beatOf (a) + 1); colour = go(); }
    words (g, inside, juce::Rectangle<float> (P.R * 0.36f, P.R * 0.36f).withCentre ({ P.cx, P.cy }), juce::jlimit (12.0f, 60.0f, P.R * 0.22f), colour, juce::Justification::centred);

    paintRingList (g, all);
    if (said.isNotEmpty())
    {
        auto line = juce::Rectangle<int> (0, getHeight() - 20, getWidth(), 20);
        g.setFont (ui::font (ui::Role::Mono, 14.0f));
        const int w = juce::jmin (line.getWidth(), juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), said) + 16);
        g.setColour (ui::theme().windowBg);
        g.fillRect (line.removeFromLeft (w));
        g.setColour (ink());
        g.drawText (said, juce::Rectangle<int> (8, getHeight() - 20, w, 20), juce::Justification::centredLeft, true);
    }
}

SequenceViews::Hit SequenceViews::hitOrbit (juce::Point<float> p)
{
    Hit h;
    h.act = actIndex();
    const auto& a = act();
    const auto P = orbitPlace();
    const auto all = rings();
    const int  n = (int) all.size();

    if (p.x < (float) P.listW - 10.0f)
    {
        for (int i = 0; i < n; ++i)
        {
            const auto r = listRow (i, n);
            if (! r.contains (p.toInt())) continue;
            const auto& q = all[(size_t) i];
            const bool on = q.kind == Ring::Kind::Drum ? q.lane == selectedLane() : i == juce::jlimit (0, n - 1, chosenRing);
            h.ring = i;
            h.lane = q.kind == Ring::Kind::Drum ? q.lane : -1;
            h.kind = Hit::Kind::Name;
            if (on && q.kind != Ring::Kind::Keys)
            {
                if (p.x >= (float) r.getRight() - 26.0f)      h.kind = Hit::Kind::LoopMore;
                else if (p.x >= (float) r.getRight() - 88.0f && p.x < (float) r.getRight() - 62.0f) h.kind = Hit::Kind::LoopLess;
            }
            return h;
        }
        return h;
    }

    const auto  d = p - juce::Point<float> (P.cx, P.cy);
    const float rad = d.getDistanceFromOrigin();
    float an = std::atan2 (d.x, -d.y);
    if (an < 0.0f) an += kTau;
    for (int i = 0; i < n; ++i)
    {
        const auto& q = all[(size_t) i];
        if (rad < q.r || rad >= q.r + q.h || q.count < 1) continue;
        const int at = juce::jlimit (0, q.count - 1, (int) (an / kTau * (float) q.count));
        h.ring = i;
        h.span = 120.0f;
        h.row  = 14.0f;
        switch (q.kind)
        {
            case Ring::Kind::Drum:
                h.kind = Hit::Kind::Note; h.lane = q.lane; h.step = at; h.pitch = a.drum.lanes[(size_t) q.lane].midiNote; break;
            case Ring::Kind::Rhythm:
                h.kind = Hit::Kind::Whole; h.step = at; break;
            case Ring::Kind::Pitch:
            case Ring::Kind::Level:
            {
                const auto from = loopSources (a, q.kind == Ring::Kind::Pitch ? LoopPart::Pitch : LoopPart::Level);
                if (at >= (int) from.size()) return h;
                h.kind = Hit::Kind::Whole; h.step = from[(size_t) at]; h.source = h.whatFixed = true;
                h.what = q.kind == Ring::Kind::Pitch ? DragValue::Pitch : DragValue::Level;
                break;
            }
            case Ring::Kind::Keys:
                h.kind = Hit::Kind::Key; h.pitch = keyRows()[(size_t) at];
                if (h.pitch < 0 || h.pitch > 127) h.kind = Hit::Kind::None;
                break;
        }
        return h;
    }
    return h;
}

juce::Point<float> SequenceViews::placeOnRing (int ring, int place)
{
    const auto all = rings();
    const auto P = orbitPlace();
    const auto& q = all[(size_t) juce::jlimit (0, (int) all.size() - 1, ring)];
    const float an = kTau * ((float) place + 0.5f) / (float) juce::jmax (1, q.count), rad = q.r + q.h * 0.5f;
    return { P.cx + std::sin (an) * rad, P.cy - std::cos (an) * rad };
}

// ---------------------------------------------------------------------------
// Dive
// ---------------------------------------------------------------------------

void SequenceViews::refreshGroups()
{
    groups.clear();
    std::array<bool, 16> shown {};
    auto addBlock = [&] (int song, int block)
    {
        const auto& b = project.blocks[(size_t) block];
        DiveGroup gr;
        gr.song = song; gr.block = block;
        gr.name = b.name.isNotEmpty() && ! b.name.startsWith ("Block") ? b.name : "Block " + juce::String (block + 1);
        int carry = -1;
        for (int c = 0; c < juce::jlimit (1, 64, b.length); ++c)
        {
            const int i = b.cells[(size_t) c].actIndex;
            if (i >= 0 && i < 16) carry = i;
            else if (i == kBlockCellBlank) { gr.cells.push_back ({ -1, c, false }); continue; }
            // An empty cell carries on with the Act before it.
            if (carry >= 0) { gr.cells.push_back ({ carry, c, i < 0 }); shown[(size_t) carry] = true; }
        }
        if (gr.cells.empty() && song >= 0) gr.cells.push_back ({ -1, 0, false });      // it takes its time in the Song, silently
        if (! gr.cells.empty()) groups.push_back (std::move (gr));
    };
    const int songLen = juce::jlimit (1, 64, project.song.length);
    for (int c = 0; c < songLen; ++c)
        if (const int b = project.song.cells[(size_t) c].blockIndex; b >= 0 && b < 16) addBlock (c, b);
    if (groups.empty())
        for (int b = 0; b < 16; ++b) addBlock (-1, b);
    // Acts that are in none of them still have to be somewhere.
    DiveGroup rest;
    rest.name = groups.empty() ? "Acts" : "Not in the Song";
    for (int i = 0; i < 16; ++i)
    {
        if (shown[(size_t) i]) continue;
        bool any = i == actIndex();
        for (const auto& s : project.acts[(size_t) i].steps) any = any || ! s.notes.empty();
        if (any) rest.cells.push_back ({ i, -1, false });
    }
    if (! rest.cells.empty()) groups.push_back (std::move (rest));
    atGroup = juce::jlimit (0, (int) groups.size() - 1, atGroup);
    atCell  = juce::jlimit (0, (int) groups[(size_t) atGroup].cells.size() - 1, atCell);
}

void SequenceViews::openAtCurrentAct()
{
    // Where it is, near where we were; the cell playing it, if one is.
    const int ai = actIndex(), song = seq.isPlaying() ? seq.getCurrentSongCell() : -1;
    int bestG = 0, bestC = 0, best = -1;
    for (int gi = 0; gi < (int) groups.size(); ++gi)
        for (int c = 0; c < (int) groups[(size_t) gi].cells.size(); ++c)
        {
            if (groups[(size_t) gi].cells[(size_t) c].act != ai) continue;
            const int score = 1 + (gi == atGroup ? 2 : 0) + (c == atCell ? 1 : 0) + (song >= 0 && groups[(size_t) gi].song == song ? 8 : 0)
                            + (groups[(size_t) gi].cells[(size_t) c].carried ? 0 : 1);
            if (score > best) { best = score; bestG = gi; bestC = c; }
        }
    atGroup = bestG; atCell = bestC;
}

// Tiles as close to the shape of the sheet as they go.
SequenceViews::RectD SequenceViews::tile (RectD r, int i, int n)
{
    int cols = 1;
    double best = 1.0e9;
    for (int c = 1; c <= n; ++c)
    {
        const int rows = (n + c - 1) / c;
        const double shape = (r.getWidth() / c) / (r.getHeight() / rows);
        const double off = std::abs (std::log (shape / 1.7)) + 0.12 * (double) (c * rows - n);
        if (off < best) { best = off; cols = c; }
    }
    const int rows = (n + cols - 1) / cols;
    const double w = r.getWidth() / cols, h = r.getHeight() / rows, in = juce::jmin (w, h) * 0.03;
    return RectD (r.getX() + w * (i % cols), r.getY() + h * (i / cols), w, h).reduced (in);
}

SequenceViews::RectD SequenceViews::groupRect (int gi) const { return tile (sheet(), gi, (int) groups.size()); }

SequenceViews::RectD SequenceViews::cellRect (int gi, int c) const
{
    auto r = groupRect (gi);
    r.removeFromTop (r.getHeight() * 0.13);
    return tile (r, c, (int) groups[(size_t) gi].cells.size());
}

SequenceViews::RectD SequenceViews::stepRect (RectD cell, const Act& a, Rows rows, int row, int step) const
{
    const double lx = cell.getWidth() * 0.13, t = cell.getHeight() * 0.10;
    const double w = (cell.getWidth() - lx) / juce::jmax (1, actLength (a)), h = (cell.getHeight() - t) / juce::jmax (1, rows.count);
    return { cell.getX() + lx + w * step, cell.getY() + t + h * (rows.count - 1 - row), w, h };
}

SequenceViews::Camera SequenceViews::target()
{
    auto r = sheet();
    if (depth > 0) r = groupRect (atGroup);
    if (depth > 1) r = cellRect (atGroup, atCell);
    if (depth > 2)
        if (const int ai = groups[(size_t) atGroup].cells[(size_t) atCell].act; ai >= 0)
            r = stepRect (r, project.acts[(size_t) ai], fittedRows (ai), atRow, atStep);
    const auto s = sheet();
    const double m = depth > 2 ? 0.35 : 0.02;
    return { r.getCentreX(), r.getCentreY(), juce::jmin (s.getWidth()  / (r.getWidth()  * (1.0 + m * (depth > 2 ? 3.0 : 0.0))),
                                                        s.getHeight() / (r.getHeight() * (1.0 + m))) };
}

void SequenceViews::moveCamera (bool atOnce)
{
    if (groups.empty()) refreshGroups();
    const auto T = target();
    const double lz = camera.z > 0.0 ? std::log (T.z / camera.z) : 0.0;
    const bool there = camera.z <= 0.0 || (std::abs (lz) < 0.004 && std::hypot (T.x - camera.x, T.y - camera.y) * T.z < 0.6);
    if (atOnce || there) { camera = T; moving = false; return; }
    // Zoom at a steady rate and keep the place we are heading for on course.
    constexpr double q = 0.2;
    const double z = camera.z * std::exp (lz * q);
    double f = std::abs (T.z - camera.z) > 1.0e-6 ? (1.0 - camera.z / z) / (1.0 - camera.z / T.z) : q;
    f = std::isfinite (f) ? juce::jlimit (0.0, 1.0, f) : q;
    camera = { camera.x + (T.x - camera.x) * f, camera.y + (T.y - camera.y) * f, z };
    moving = true;
}

juce::Rectangle<float> SequenceViews::onScreen (RectD r) const
{
    const auto s = sheet();
    return { (float) ((r.getX() - camera.x) * camera.z + s.getWidth() * 0.5),
             (float) ((r.getY() - camera.y) * camera.z + s.getHeight() * 0.5 + kCrumbH),
             (float) (r.getWidth() * camera.z), (float) (r.getHeight() * camera.z) };
}

void SequenceViews::goTo (int d)
{
    depth = juce::jlimit (0, 3, d);
    if (depth > 1)
    {
        const auto gr = groups[(size_t) atGroup];
        const int ai = gr.cells[(size_t) atCell].act;
        if (ai < 0) depth = 1;                       // a blank cell has nothing in it
        else
        {
            if (gr.block >= 0 && onPickBlock) onPickBlock (gr.block);
            if (ai != actIndex() && onPickAct) onPickAct (ai);
        }
    }
    moving = true;
    repaint();
}

bool SequenceViews::goOut()
{
    if (view != SeqView::Dive || depth == 0) return false;
    goTo (depth - 1);
    return true;
}

std::vector<std::pair<juce::Rectangle<int>, juce::String>> SequenceViews::crumbs() const
{
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> v;
    if (groups.empty()) return v;
    const auto& gr = groups[(size_t) atGroup];
    juce::StringArray names { project.song.cells[0].blockIndex >= 0 || gr.song >= 0 ? "Song" : "All" };
    if (depth > 0) names.add (gr.name);
    if (depth > 1) names.add ("Act " + letter (juce::jmax (0, gr.cells[(size_t) atCell].act)));
    if (depth > 2) names.add ("Step " + juce::String (atStep + 1));
    const auto& f = ui::font (ui::Role::Ui, 18.0f, true);
    int x = 8;
    for (const auto& n : names)
    {
        const int w = juce::GlyphArrangement::getStringWidthInt (f, n) + 14;
        v.push_back ({ { x, 0, w, kCrumbH }, n });
        x += w + 16;
    }
    return v;
}

void SequenceViews::paintDiveAct (juce::Graphics& g, int gi, int c, bool live)
{
    const auto dc = groups[(size_t) gi].cells[(size_t) c];
    const auto world = cellRect (gi, c);
    const auto q = onScreen (world);
    const auto all = getLocalBounds().toFloat();
    if (! q.intersects (all)) return;
    g.setColour (bg());
    g.fillRect (q);
    const bool here = gi == atGroup && c == atCell;
    if (live && depth < 2)      frame (g, q, go(), depth == 1 ? 4 : 2);
    else if (here && depth == 1) frame (g, q, sel(), 3);
    if (dc.act < 0) { words (g, "Silence", q.reduced (6.0f), juce::jmin (24.0f, q.getHeight() * 0.3f), mid(), juce::Justification::centred); return; }

    const auto& a = project.acts[(size_t) dc.act];
    const auto  rows = fittedRows (dc.act);
    const bool  drum = a.mode == Mode::Drum;
    const int   len = actLength (a), octave = scaleDegreesPerOctave (a.scale), beat = beatOf (a);
    {
        juce::String title = letter (dc.act);
        if (a.name.isNotEmpty() && a.name != title && ! a.name.startsWith ("Act")) title << "  " << a.name;
        // The letter gives way when there is no room for both.
        const auto head = q.withHeight (q.getHeight() * 0.10f).withTrimmedLeft (q.getWidth() * 0.02f);
        if (q.getWidth() > 60.0f)
            words (g, title, head.withHeight (juce::jmax (15.0f, head.getHeight())), juce::jlimit (12.0f, 28.0f, q.getHeight() * 0.09f), live ? go() : dc.carried ? mid() : ink());
        else { words (g, letter (dc.act), q, juce::jlimit (12.0f, 40.0f, q.getHeight() * 0.5f), live ? go() : ink(), juce::Justification::centred); return; }
    }

    const auto  first = onScreen (stepRect (world, a, rows, 0, 0));
    const float cw = first.getWidth(), ch = first.getHeight();
    const bool  near_ = cw > 130.0f && depth == 3;
    const auto  focus = grid.getFocus();
    const bool  open = here && dc.act == actIndex();
    const auto  laneLen = [&] (int r) { return drum ? laneLength (a, a.drum.lanes[(size_t) r]) : rhythmLength (a); };
    const auto  nowAt = [&] (int r) { return ! live || ! seq.isPlaying() ? -1 : dc.act == actIndex() ? playStep (drum ? r : -1) : seq.getCurrentActStep(); };

    for (int r = 0; r < rows.count; ++r)
    {
        const auto row0 = onScreen (stepRect (world, a, rows, r, 0));
        if (row0.getBottom() < (float) kCrumbH || row0.getY() > all.getBottom()) continue;
        const bool tonic = ! drum && ((rows.lo + r) % octave + octave) % octave == 0;
        // Names, once there is room for them.
        if (depth >= 2 && q.getWidth() > 380.0f && ! near_)
        {
            const auto nameBox = juce::Rectangle<float> (q.getX(), row0.getY(), row0.getX() - q.getX(), ch);
            const int  p = pitchOf (a, rows, r);
            const bool key = a.mode == Mode::Arp && p >= 0 && isArpKey (a, p), now = open && a.mode == Mode::Arp && p >= 0 && p == sounding;
            if (key || now) { g.setColour (now ? go() : noteColour (a, 0)); g.fillRect (nameBox.reduced (3.0f, juce::jmin (1.0f, ch * 0.1f)).toNearestInt()); }
            if (drum || ch >= 13.0f || tonic)
                words (g, rowName (a, rows, r), nameBox.reduced (6.0f, 0.0f).expanded (0.0f, juce::jmax (0.0f, (14.0f - ch) * 0.5f)),
                       juce::jlimit (12.0f, drum ? 24.0f : 20.0f, ch * (drum ? 0.6f : 0.8f)),
                       key || now ? bg() : drum && open && r == selectedLane() ? sel() : drum || tonic ? ink() : mid());
        }
        const int ln = laneLen (r), now = nowAt (r);
        for (int s = 0; s < ln; ++s)
        {
            const float x = row0.getX() + cw * (float) s;
            if (x + cw < 0.0f || x > all.getRight()) continue;
            if (s == now && cw > 3.0f) { g.setColour (go()); g.fillRect (juce::Rectangle<float> (x, row0.getY(), cw, ch).toNearestInt()); }
            else if (cw > 9.0f && (drum || ch > 6.0f))
            {
                // A foot for every step, brighter on the beat.
                g.setColour (s % beat == 0 ? mid() : dim());
                g.fillRect (juce::Rectangle<float> (x + 1.0f, row0.getBottom() - juce::jmax (1.0f, ch * 0.03f), cw - 2.0f, juce::jmax (1.0f, ch * 0.02f)).toNearestInt());
            }
        }
        if (ln < len && cw > 5.0f && depth >= 2)
        {
            g.setColour (sel());
            g.fillRect (juce::Rectangle<float> (row0.getX() + cw * (float) ln - 1.5f, row0.getY() + 1.0f, 3.0f, ch - 2.0f).toNearestInt());
        }
    }

    for (int s = 0; s < len; ++s)
    {
        const auto& st = a.steps[(size_t) s];
        for (int i = 0; i < (int) st.notes.size(); ++i)
        {
            const auto& n = st.notes[(size_t) i];
            const int r = rowOf (a, rows, n.pitch);
            if (r < 0 || r >= rows.count || s >= laneLen (r)) continue;
            auto box = onScreen (stepRect (world, a, rows, r, s));
            const int total = noteRepeats (a.mode, st, n);
            const bool chosen = open && focus.step == s && focus.noteIdx == i;
            if (! drum && total < 2) box.setWidth (cw * juce::jmin ((float) (len - s), a.mode == Mode::Arp ? (float) juce::jmax (1, n.lengthSteps)
                                                                       : (float) juce::jmax (1, n.lengthSteps) * juce::jlimit (0.05f, 1.0f, n.gate)));
            if (! box.intersects (all)) continue;
            const int  now = nowAt (r);
            const auto colour = st.muted ? mid() : chosen && ! near_ ? sel() : noteColour (a, r);
            if (cw < 6.0f || ch < 5.0f)
            {
                // From afar a note is a mark.
                g.setColour (s == now ? bg() : colour);
                g.fillRect (box.withTrimmedRight (cw * 0.15f).withHeight (juce::jmax (1.0f, ch * 0.8f)));
                continue;
            }
            const float in = juce::jmin (8.0f, cw * 0.06f);
            auto pad = box.withTrimmedTop (near_ ? ch * 0.2f : juce::jmin (3.0f, ch * 0.1f)).withTrimmedBottom (juce::jmax (1.0f, ch * 0.06f)).withTrimmedLeft (in).withTrimmedRight (in);
            ui::PadLook look { colour, n.probability < 0.995f, drum || near_, ui::theme().oneBit ? 0.0f : ui::theme().noteRadius };
            ui::drawPads (g, pad, st, n, total, look);
            if (now >= s && (float) (now - s) * cw < box.getWidth())
            {
                juce::Graphics::ScopedSaveState ss (g);
                const auto lit = juce::Rectangle<float> (box.getX() + cw * (float) (now - s), box.getY(), cw, ch).toNearestInt();
                g.reduceClipRegion (lit);
                g.setColour (go());
                g.fillRect (lit);
                look.colour = bg();
                ui::drawPads (g, pad, st, n, total, look);
            }
        }
    }

    if (! near_) return;
    // One step fills the window: say what it is, and what it does.
    for (int r = 0; r < rows.count; ++r)
        for (int s = 0; s < laneLen (r); ++s)
        {
            const auto box = onScreen (stepRect (world, a, rows, r, s));
            if (! box.intersects (all)) continue;
            const float size = juce::jlimit (14.0f, 32.0f, ch * 0.10f);
            auto head = box.withHeight (ch * 0.2f).reduced (juce::jmin (12.0f, cw * 0.05f), 0.0f);
            const int i = noteIndexAt (a.steps[(size_t) s], pitchOf (a, rows, r));
            juce::StringArray tags;
            if (i >= 0)
            {
                const auto& n = a.steps[(size_t) s].notes[(size_t) i];
                if (const int k = noteRepeats (a.mode, a.steps[(size_t) s], n); k > 1) tags.add ("x" + juce::String (k));
                if (n.probability < 0.995f) tags.add (juce::String (juce::roundToInt (n.probability * 100.0f)) + "%");
                if (a.steps[(size_t) s].trig.type != TrigConditionType::None) tags.add (trigConditionLabel (a.steps[(size_t) s].trig, false));
            }
            words (g, tags.joinIntoString ("  "), head.removeFromRight (head.getWidth() * 0.45f), size, mid(), juce::Justification::centredRight);
            words (g, rowName (a, rows, r) + "  " + juce::String (s + 1), head, size, ink());
            if (open && r == atRow && s == atStep) frame (g, box.reduced (2.0f), sel(), 5);
        }
}

void SequenceViews::paintDive (juce::Graphics& g)
{
    if (groups.empty()) return;
    const bool run = seq.isPlaying();
    const int  songNow = seq.getCurrentSongCell(), cellNow = seq.getCurrentBlockCell(), blockNow = seq.getActiveBlockIndex(), actNow = seq.getActiveActIndex();
    const bool blocks = project.blockSequencerEnabled || project.songModeEnabled;
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (getLocalBounds().withTrimmedTop (kCrumbH));
        for (int gi = 0; gi < (int) groups.size(); ++gi)
        {
            const auto& gr = groups[(size_t) gi];
            const auto R = onScreen (groupRect (gi));
            if (! R.intersects (getLocalBounds().toFloat())) continue;
            const bool live = run && blocks && gr.block == blockNow && gr.block >= 0 && (! project.songModeEnabled || gr.song < 0 || gr.song == songNow);
            g.setColour (faint());
            g.fillRect (R);
            if (live && depth == 0)               frame (g, R, go(), 4);
            else if (gi == atGroup && depth == 0) frame (g, R, sel(), 3);
            if (depth < 2)
                words (g, gr.name, R.withHeight (R.getHeight() * 0.13f).withTrimmedLeft (R.getWidth() * 0.03f), juce::jlimit (12.0f, 32.0f, R.getHeight() * 0.10f), live ? go() : ink());
            for (int c = 0; c < (int) gr.cells.size(); ++c)
            {
                const auto& dc = gr.cells[(size_t) c];
                // With the Block sequencer off, the open Act plays wherever it is shown.
                paintDiveAct (g, gi, c, run && dc.act == actNow && (blocks ? live && dc.cell == cellNow : gi == atGroup && c == atCell));
            }
        }
    }
    g.setColour (ui::theme().windowBg);
    g.fillRect (0, 0, getWidth(), kCrumbH);
    const auto way = crumbs();
    g.setFont (ui::font (ui::Role::Ui, 18.0f, true));
    int right = 0;
    for (size_t i = 0; i < way.size(); ++i)
    {
        const bool last = i + 1 == way.size();
        g.setColour (last ? ink() : mid());
        g.drawText (way[i].second, way[i].first, juce::Justification::centred, false);
        if (! last) g.drawText (">", way[i].first.getRight(), 0, 16, kCrumbH, juce::Justification::centred, false);
        right = way[i].first.getRight();
    }
    if (said.isNotEmpty())
    {
        g.setColour (ink());
        g.setFont (ui::font (ui::Role::Mono, 14.0f));
        g.drawText (said, getLocalBounds().withHeight (kCrumbH).withTrimmedLeft (right + 16).withTrimmedRight (8), juce::Justification::centredRight, true);
    }
}

SequenceViews::Hit SequenceViews::hitDive (juce::Point<float> p)
{
    Hit h;
    h.act = actIndex();
    if (groups.empty()) return h;
    if (p.y < (float) kCrumbH)
    {
        const auto way = crumbs();
        for (size_t i = 0; i + 1 < way.size(); ++i)
            if (way[i].first.contains (p.toInt())) { h.kind = Hit::Kind::Crumb; h.cell = (int) i; }
        return h;
    }
    for (int gi = 0; gi < (int) groups.size(); ++gi)
    {
        if (depth > 0 && gi != atGroup && depth > 1) continue;
        if (! onScreen (groupRect (gi)).contains (p)) continue;
        h.group = gi;
        if (depth == 0 || gi != atGroup) { h.kind = Hit::Kind::Group; return h; }
        for (int c = 0; c < (int) groups[(size_t) gi].cells.size(); ++c)
        {
            const auto world = cellRect (gi, c);
            const auto q = onScreen (world);
            if (! q.contains (p)) continue;
            h.cell = c;
            if (depth == 1 || c != atCell) { h.kind = Hit::Kind::Cell; return h; }
            const int ai = groups[(size_t) gi].cells[(size_t) c].act;
            if (ai < 0) return h;
            const auto& a = project.acts[(size_t) ai];
            const auto rows = fittedRows (ai);
            const auto first = onScreen (stepRect (world, a, rows, 0, 0));
            const int  row  = (int) std::floor ((first.getBottom() - p.y) / first.getHeight());
            const int  step = (int) std::floor ((p.x - first.getX()) / first.getWidth());
            if (row < 0 || row >= rows.count) return h;
            h.act = ai; h.lane = a.mode == Mode::Drum ? row : -1; h.pitch = pitchOf (a, rows, row);
            if (step < 0)
            {
                h.kind = a.mode == Mode::Arp && h.pitch >= 0 ? Hit::Kind::Key : a.mode == Mode::Drum ? Hit::Kind::Name : Hit::Kind::None;
                return h;
            }
            if (step >= (a.mode == Mode::Drum ? laneLength (a, a.drum.lanes[(size_t) row]) : rhythmLength (a))) return h;
            h.kind  = Hit::Kind::Note; h.step = step;
            h.span  = juce::jmax (110.0f, first.getHeight() * 0.8f);
            h.row   = juce::jmax (14.0f, first.getHeight());
            h.stepW = first.getWidth();
            if ((a.mode == Mode::Mono || a.mode == Mode::Poly) && h.pitch >= 0)
                if (const int from = noteCovering (a, step, h.pitch); from >= 0)
                {
                    const auto& n = a.steps[(size_t) from].notes[(size_t) noteIndexAt (a.steps[(size_t) from], h.pitch)];
                    const float to = first.getX() + h.stepW * (float) (from + juce::jmax (1, n.lengthSteps));
                    h.end = noteRepeats (a.mode, a.steps[(size_t) from], n) < 2 && p.x > to - juce::jmin (12.0f, h.stepW * 0.3f);
                }
            return h;
        }
        return h;
    }
    return h;
}

// ---------------------------------------------------------------------------
// Ahead
// ---------------------------------------------------------------------------

SequenceViews::AheadPlace SequenceViews::aheadPlace()
{
    AheadPlace p;
    const auto& a = act();
    const bool drum = a.mode == Mode::Drum, wide = getWidth() >= 700;
    p.lab  = drum ? (wide ? 124 : 92) : wide ? 68 : 46;
    p.rows = drum ? fittedRows (actIndex()) : Rows { rowForPitch (a.scale, a.key, grid.lowestPitch(), 0), grid.rowsShown() };
    p.cw   = juce::jmax (26.0f, (float) (getWidth() - p.lab) / 36.0f);
    p.line = (float) p.lab + p.cw * 4.0f;
    p.rh   = (float) (getHeight() - p.footer) / (float) juce::jmax (1, p.rows.count);
    return p;
}

// The step a drum (or, -1, the Act) is on `column` steps from the top.
int SequenceViews::stepAhead (int lane, int column) const
{
    const auto& a = act();
    if (column < 0) return -1;
    if (a.mode != Mode::Drum || lane < 0 || lane >= (int) a.drum.lanes.size()) return rhythmPosAt (a, column).step;
    const auto& l = a.drum.lanes[(size_t) lane];
    const auto clk = laneRate (l);
    return laneStepAt (a, l, (int) std::floor ((double) column * clk.num / clk.den + 1.0e-6));
}

void SequenceViews::paintAhead (juce::Graphics& g)
{
    const auto& a = act();
    const auto  P = aheadPlace();
    const bool  drum = a.mode == Mode::Drum;
    const int   H = getHeight() - P.footer, W = getWidth();
    const int   octave = scaleDegreesPerOctave (a.scale);
    g.setColour (bg());
    g.fillRect (P.lab, 0, W - P.lab, H);
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (P.lab, 0, W - P.lab, getHeight());
        for (int r = 0; r < P.rows.count; ++r)
        {
            const bool tonic = ! drum && ((P.rows.lo + r) % octave + octave) % octave == 0;
            g.setColour (tonic ? ui::theme().octaveLine : ui::theme().gridLine);
            g.fillRect (P.lab, juce::roundToInt ((float) H - P.rh * (float) r) - 1, W - P.lab, 1);
        }
        const double barSteps = juce::jmax (1.0, 4.0 * seq.getTimeSigNumerator() / juce::jmax (1, seq.getTimeSigDenominator()) * a.seqRateDivision / 4.0);
        const double beat = juce::jmax (1.0, (double) a.seqRateDivision / 4.0);
        const double leftEdge = pos - 4.0, rightEdge = pos + (double) ((float) W - P.line) / P.cw;
        auto x = [&] (double at) { return P.line + (float) ((at - pos) * P.cw); };
        g.setColour (dim());
        for (double k = juce::jmax (0.0, std::ceil (leftEdge / beat) * beat); k <= rightEdge; k += beat)
            g.fillRect (juce::roundToInt (x (k)), 0, 1, H);
        for (int b = juce::jmax (0, (int) std::ceil (leftEdge / barSteps)); b * barSteps <= rightEdge; ++b)
        {
            const int bx = juce::roundToInt (x (b * barSteps));
            g.setColour (ui::theme().beatLine);
            g.fillRect (bx - 1, 0, 3, H);
            if (said.isEmpty())
                words (g, "Bar " + juce::String (b + 1), { (float) bx + 6.0f, (float) H, 100.0f, (float) P.footer }, 17.0f, ink());
        }
        const auto focus = grid.getFocus();
        const int  focusPitch = focus.step >= 0 && focus.noteIdx >= 0 ? a.steps[(size_t) focus.step].notes[(size_t) focus.noteIdx].pitch : -1;
        for (const auto& n : coming)
        {
            if (n.at < leftEdge - 8.0 || n.at > rightEdge) continue;
            const int r = rowOf (a, P.rows, n.shown);
            if (r < 0 || r >= P.rows.count) continue;
            const float each = 1.0f / (float) juce::jmax (1, n.repeats);
            const float wide = drum ? P.cw * each : P.cw * juce::jmin (n.hold, n.repeats > 1 ? each : 64.0f);
            const double ends = n.at + (drum ? each : (double) wide / P.cw);
            const bool past = playing && ends < pos - 0.02, now = playing && n.at <= pos && ends > pos - 0.02;
            const float y0 = (float) H - P.rh * (float) (r + 1), x0 = x (n.at);
            const float in = P.rh > 24.0f ? 4.0f : P.rh > 12.0f ? 2.0f : 1.0f;
            const float hh = juce::jmax (3.0f, (P.rh - 2.0f * in) * (drum ? n.velocity : 0.4f + 0.6f * n.velocity));
            const auto  box = juce::Rectangle<float> (x0 + 1.0f, y0 + P.rh - in - hh, juce::jmax (2.0f, wide - 2.0f), hh).toNearestInt();
            const bool chosen = n.step == focus.step && n.written == focusPitch;
            g.setColour (! n.plays ? mid() : past ? dim() : now ? go() : chosen ? sel() : noteColour (a, r));
            if (n.plays) g.fillRect (box); else g.drawRect (box, 2);
        }
    }
    g.setColour (go());
    g.fillRect (juce::roundToInt (P.line) - 2, 0, 4, H);
    paintNames (g, { 0, 0, P.lab - 4, H }, P.rows, H);
    if (said.isNotEmpty())
    {
        g.setColour (ink());
        g.setFont (ui::font (ui::Role::Mono, 14.0f));
        g.drawText (said, P.lab + 6, H, W - P.lab - 12, P.footer, juce::Justification::centredLeft, true);
    }
}

SequenceViews::Hit SequenceViews::hitAhead (juce::Point<float> p)
{
    Hit h;
    h.act = actIndex();
    const auto& a = act();
    const auto P = aheadPlace();
    const float H = (float) (getHeight() - P.footer);
    if (p.y >= H) return h;
    const int row = juce::jlimit (0, P.rows.count - 1, (int) ((H - p.y) / P.rh));
    h.pitch = pitchOf (a, P.rows, row);
    if (h.pitch < 0) return h;
    h.lane = a.mode == Mode::Drum ? row : -1;
    if (p.x < (float) P.lab)
    {
        h.kind = a.mode == Mode::Arp ? Hit::Kind::Key : a.mode == Mode::Drum ? Hit::Kind::Name : Hit::Kind::None;
        return h;
    }
    const double at = pos + (double) ((p.x - P.line) / P.cw);
    if (at < 0.0) return h;
    h.span = juce::jmax (60.0f, P.rh * (a.mode == Mode::Drum ? 1.4f : 6.0f));
    h.row = P.rh; h.stepW = P.cw;
    // A note under the mouse: the step it is written on, wherever it sounds.
    for (const auto& n : coming)
    {
        if (rowOf (a, P.rows, n.shown) != row) continue;
        const double each = 1.0 / juce::jmax (1, n.repeats), long_ = a.mode == Mode::Drum ? each : juce::jmax (0.3, (double) n.hold);
        if (at < n.at || at >= n.at + long_) continue;
        h.kind = Hit::Kind::Note; h.step = n.step; h.pitch = n.written;
        h.end = (a.mode == Mode::Mono || a.mode == Mode::Poly) && n.repeats < 2 && at > n.at + long_ - juce::jmin (0.35, long_ * 0.35);
        return h;
    }
    const int step = stepAhead (h.lane, (int) std::floor (at));
    if (step < 0) return h;
    h.kind = Hit::Kind::Note; h.step = step;
    return h;
}

juce::Point<float> SequenceViews::pointFor (int step, int pitchOrLane)
{
    const auto& a = act();
    if (view == SeqView::Ahead)
    {
        const auto P = aheadPlace();
        const int row = a.mode == Mode::Drum ? pitchOrLane : rowOf (a, P.rows, pitchOrLane);
        return { P.line + P.cw * ((float) step - (float) pos + 0.4f), (float) (getHeight() - P.footer) - P.rh * ((float) row + 0.5f) };
    }
    const auto rows = fittedRows (actIndex());
    const int row = a.mode == Mode::Drum ? pitchOrLane : rowOf (a, rows, pitchOrLane);
    const auto r = onScreen (stepRect (cellRect (atGroup, atCell), a, rows, row, step));
    return { r.getX() + r.getWidth() * 0.4f, r.getCentreY() };
}

} // namespace gridtheory
