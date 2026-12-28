// ActGridComponent.cpp

#include "ActGridComponent.h"
#include "../InstrumentProfiles.h"
#include "ContextMenus.h"
#include "../ScaleUtil.h"
#include "../ChordUtil.h"
#include "../SeqHelpers.h"
#include "../ActVoices.h"
#include "Theme.h"
#include "NotePads.h"
#include "../Palette.h"
#include "../ChanceHash.h"
#include "../StepExplain.h"
#include "../Generators.h"

using namespace gridtheory;

namespace
{
    constexpr int    kPitchedLabelW   = 46;   // pitched modes (Mono/Poly/Arp/Chord)
    constexpr int    kDrumLabelWidth  = 92;   // wide enough for ~8 char lane names
    constexpr int    kNumbersH        = 20;   // step numbers under the grid
    constexpr int    kGridPadX        = 2;
    constexpr int    kGridPadY        = 2;
    constexpr int    kMaxCols         = 64;   // hard upper limit per-Act length
    constexpr int    kPageTabsH       = 18;   // page-tab strip height when paged
    constexpr int    kCondStripH      = 18;   // trig-condition strip under the grid
    constexpr int    kStripTabsH      = 18;   // value strip: its tabs...
    constexpr int    kStripH          = 80;   // ...and all of it (when shown)

    namespace ui = gridtheory::ui;
    const ui::ThemeColour bgColour       { &ui::Theme::windowBg };
    const ui::ThemeColour gridBgColour   { &ui::Theme::gridBg };
    const ui::ThemeColour gridAltColour  { &ui::Theme::gridAlt };
    const ui::ThemeColour gridLine       { &ui::Theme::gridLine };   // step/row divisions
    const ui::ThemeColour beatLine       { &ui::Theme::beatLine };   // beat boundary — brighter than step lines
    const ui::ThemeColour octaveDivider  { &ui::Theme::octaveLine };
    const ui::ThemeColour playheadColour { &ui::Theme::playheadFill };
    const ui::ThemeColour rowLabelColour { &ui::Theme::rowLabel };

    // Mode-specific note colours. Drum uses a per-lane palette (see drumLaneColour).
    const ui::ThemeColour modeMonoColour  { &ui::Theme::noteMono };   // Classic: cyan
    const ui::ThemeColour modePolyColour  { &ui::Theme::notePoly };   // Classic: yellow
    const ui::ThemeColour modeArpColour   { &ui::Theme::noteArp };    // Classic: orange
    const ui::ThemeColour modeChordColour { &ui::Theme::noteChord };  // Classic: green

    // Lane colour: a factory default (or 0) follows the theme's lane
    // palette; a colour the user picked in the lane menu is kept as is.
    juce::Colour drumLaneColourFor (const gridtheory::Act& act, int row)
    {
        juce::uint32 argb = 0;
        if (row >= 0 && row < (int) act.drum.lanes.size())
            argb = act.drum.lanes[(size_t) row].colourARGB;
        return ui::laneColour (argb, row);
    }

    juce::Colour noteColourForMode (const gridtheory::Act& act, int row = 0)
    {
        switch (act.mode)
        {
            case gridtheory::Mode::Mono:  return modeMonoColour;
            case gridtheory::Mode::Poly:  return modePolyColour;
            case gridtheory::Mode::Arp:   return modeArpColour;
            case gridtheory::Mode::Chord: return modeChordColour;
            case gridtheory::Mode::Drum:  return drumLaneColourFor (act, row);
        }
        return modePolyColour;
    }
    const ui::ThemeColour rowLabelStrong { &ui::Theme::rowLabelStrong };
    const ui::ThemeColour kChanceLockColour { &ui::Theme::chanceLock };
}

ActGridComponent::ActGridComponent (gridtheory::Project& p, StateLockType& l)
    : project (p), stateLock (l)
{
    // paint() begins with g.fillAll (bgColour) on every code path and bgColour
    // is fully opaque, so the component genuinely covers its own bounds. Saying
    // so lets JUCE exclude this child from the parent's clip region, which
    // removes one full parent repaint for every grid repaint (and the playhead
    // timer asks for one 60 times a second).
    setOpaque (true);
    lanePlayheadStep.fill (-1);
    startTimerHz (60);   // playhead sweep repaints region-only; full paints are ~7.5Hz
}

ActGridComponent::~ActGridComponent() = default;

void ActGridComponent::notifyGridChanged()
{
    // Every grid mutation lands here rather than calling onGridChanged
    // directly. Routing them through one funnel is what lets the Arp banner's
    // note-pool size be cached: previously paint() rebuilt the whole pool on
    // every frame because there was no single point that could say "the grid
    // content moved". Being conservative here (a view-pref change also marks
    // the pool dirty) costs one extra recompute, not sixty a second.
    arpPoolDirty = true;
    if (onGridChanged) onGridChanged();
}

int ActGridComponent::colCount() const
{
    int total = juce::jlimit (1, kMaxCols, project.acts[(size_t) currentActIndex].length);
    int onPage = total - currentActPage * kActStepsPerPage;
    return juce::jlimit (1, kActStepsPerPage, onPage);
}

int ActGridComponent::pageCount() const
{
    int total = juce::jlimit (1, kMaxCols, project.acts[(size_t) currentActIndex].length);
    return (total + kActStepsPerPage - 1) / kActStepsPerPage;
}

int ActGridComponent::labelColumnWidth() const
{
    // Big names where there is room for them.
    const bool wide = getWidth() >= 700;
    return (project.acts[(size_t) currentActIndex].mode == Mode::Drum)
        ? kDrumLabelWidth + (wide ? 32 : 0) : kPitchedLabelW + (wide ? 22 : 0);
}

int ActGridComponent::rowCount() const
{
    const auto& act = project.acts[(size_t) currentActIndex];
    switch (act.mode)
    {
        case Mode::Mono:
        case Mode::Poly:
            // Vertical zoom: fewer visible rows = taller cells (8..21).
            return juce::jlimit (8, 21, project.pitchedVisibleRows);
        case Mode::Drum:
            return juce::jmax (10, (int) act.drum.lanes.size());
        case Mode::Arp:
            // Arp v2: grid is identical to Poly's piano-roll. Pitches placed
            // here form the arp pool. Same vertical zoom as Mono/Poly.
            return juce::jlimit (8, 21, project.pitchedVisibleRows);
        case Mode::Chord:
            return act.chord.includeExtendedDegrees ? 11 : 7;
    }
    return 21;
}

int ActGridComponent::pitchAtRow (int row) const
{
    const auto& act = project.acts[(size_t) currentActIndex];
    switch (act.mode)
    {
        case Mode::Mono:
        case Mode::Poly:
            return pitchForRow (act.scale, act.key, row + rowScrollOffset, baseOctave);
        case Mode::Drum:
            if (row >= 0 && row < (int) act.drum.lanes.size())
                return act.drum.lanes[(size_t) row].midiNote;
            return 36;
        case Mode::Arp:
            // Arp v2: rows are scale degrees (same as Poly).
            return pitchForRow (act.scale, act.key, row + rowScrollOffset, baseOctave);
        case Mode::Chord:
            return row;  // scale-degree; resolved at playback time
    }
    return 60;
}

int ActGridComponent::rawPitchAtRow (int row) const
{
    const auto& act = project.acts[(size_t) currentActIndex];
    return rawSemitoneForRow (act.scale, act.key, row + rowScrollOffset, baseOctave);
}

void ActGridComponent::setCurrentActIndex (int idx)
{
    const int prev = currentActIndex;
    currentActIndex = juce::jlimit (0, (int) project.acts.size() - 1, idx);
    // Selection indices are per-Act — moving focus drops them (the clipboard
    // survives, so copy in Act A / paste in Act B works). Any in-flight mouse
    // gesture is abandoned for the same reason: with "Grid follows active Act"
    // on, the 60Hz timer can switch Acts mid-drag, and an eraser rub or a
    // note-resize that carried on would be editing steps in an Act the user
    // isn't even looking at any more.
    if (currentActIndex != prev)
    {
        clearSelection();
        eraseGestureActive = false;
        eraseDidSnapshot   = false;
        dragStep           = -1;
        dragNoteIdx        = -1;
        laneDragIdx        = -1;
        tickDragStep       = -1;
        laneHandleHover    = -1;
        stripDrawing       = false;
        focusStep = focusNoteIdx = focusPitch = -1;
        if (onFocusChanged) onFocusChanged();
    }
    // Re-clamp the page index when switching Acts — different Acts can have
    // different lengths (1..64), so what was "page 1" on a 64-step Act is
    // out of range on a 16-step Act.
    currentActPage = juce::jlimit (0, juce::jmax (0, pageCount() - 1), currentActPage);
    // A different Act has a different note pool (and possibly a different
    // mode), so the cached Arp banner numbers no longer describe what is on
    // screen. paint() also re-checks the Act/mode identity, but marking it
    // here keeps the invalidation where the change actually happens.
    arpPoolDirty = true;
    repaint();
}

void ActGridComponent::setPlayheadStep (int step)
{
    playheadStep = step;

    // Never flip pages out from under a live mouse gesture. The user is
    // holding the button down over specific cells; swapping the page beneath
    // the cursor would make an eraser rub, a marquee or a note drag silently
    // continue on a completely different set of steps.
    // dragNoteIdx is the sentinel, not dragStep: dragStep is a page-LOCAL
    // origin and is legitimately negative for a note grabbed on an earlier
    // page, which would have made this read "no gesture" and let the page
    // flip out from under a live drag.
    const bool gestureInFlight = eraseGestureActive || selDragging || dragNoteIdx >= 0
                              || laneDragIdx >= 0 || tickDragStep >= 0 || stripDrawing;

    // Auto-flip to the page that contains the live playhead, so a 64-step
    // Act visibly switches to page 2 when the cursor crosses step 32.
    if (step >= 0 && pageCount() > 1 && ! gestureInFlight)
    {
        int targetPage = juce::jlimit (0, pageCount() - 1, step / kActStepsPerPage);
        if (targetPage != currentActPage)
        {
            currentActPage = targetPage;
            // Every visible cell changes on a page flip — the region-only
            // playhead repaints must not be the only thing that redraws.
            repaint();
        }
    }
}

void ActGridComponent::setPlayheadRaw (int raw, double actStepPos)
{
    playheadRaw = raw;
    const auto& act = project.acts[(size_t) currentActIndex];
    const bool poly = actIsPolymetric (act);
    const int  al   = actLength (act);
    const int  nLanes = juce::jmin (16, (int) act.drum.lanes.size());

    for (int i = 0; i < 16; ++i)
    {
        int step = -1;
        if (poly && i < nLanes && raw >= 0)
        {
            const auto& lane = act.drum.lanes[(size_t) i];
            const int  len   = laneLength (act, lane);
            const auto clk   = laneRate (lane);
            if (! clk.isUnity())
            {
                // Lane on its own clock: count its steps from the continuous
                // Act position rather than the Act's raw step.
                if (actStepPos >= 0.0)
                {
                    const int laneRaw = (int) std::floor (actStepPos * clk.num / clk.den + 1.0e-6);
                    step = laneStepAt (act, lane, laneRaw);
                }
            }
            else if (len != al || lane.turn != 0)
                step = laneStepAt (act, lane, raw);
        }
        const int old = lanePlayheadStep[(size_t) i];
        if (step == old) continue;
        lanePlayheadStep[(size_t) i] = step;

        // Repaint just the two lane cells involved (plus their outline).
        for (int s2 : { old, step })
        {
            const int local = s2 - pageStep0();
            if (s2 >= 0 && local >= 0 && local < colCount() && i < rowCount())
                repaint (cellBounds (local, i).expanded (kGridPadX + 1, kGridPadY + 1));
        }
    }
}

void ActGridComponent::setSoundingPitch (int pitch)
{
    if (pitch == soundingPitch) return;
    soundingPitch = pitch;
    if (project.acts[(size_t) currentActIndex].mode == Mode::Arp)
        repaint (gridArea().withWidth (labelColumnWidth()));
}

void ActGridComponent::setVoiceMarks (const VoiceMarks& m)
{
    if (m == voiceMarks) return;
    const VoiceMarks old = voiceMarks;
    voiceMarks = m;
    auto column = [this] (int step)
    {
        const int local = step - pageStep0();
        if (step >= 0 && local >= 0 && local < colCount())
            repaint (cellBounds (local, 0).getUnion (cellBounds (local, rowCount() - 1)).expanded (3, 5));
    };
    auto moved = [&column] (int a, int b) { if (a != b) { column (a); column (b); } };
    moved (old.rhythm, m.rhythm);
    moved (old.pitch, m.pitch);
    moved (old.velocity, m.velocity);
    for (size_t i = 0; i < m.canon.size(); ++i) moved (old.canon[i], m.canon[i]);
}

// Separate loops: steps past the rhythm's end are dimmed, and the step each
// loop is on gets a cap (rhythm orange and pitch yellow at the top, velocity
// blue at the bottom). Canon voices: a tinted column with a cap in the
// voice's colour.
void ActGridComponent::paintVoiceMarks (juce::Graphics& g)
{
    const auto& act = project.acts[(size_t) currentActIndex];
    if (! actHasVoices (act)) return;
    const auto clip = g.getClipBounds();
    auto column = [this] (int step) -> juce::Rectangle<int>
    {
        const int local = step - pageStep0();
        if (step < 0 || local < 0 || local >= colCount()) return {};
        return cellBounds (local, 0).getUnion (cellBounds (local, rowCount() - 1)).expanded (1, 1);
    };

    // 1-bit themes have no tints: steps past the rhythm loop are hatched, a
    // canon voice is an outlined column and every mark is the activity colour.
    const auto& T = ui::theme();
    const int al = actLength (act), rl = rhythmLength (act);
    for (int s = juce::jmax (rl, pageStep0()); s < al; ++s)
        if (const auto c = column (s); clip.intersects (c))
        {
            if (T.oneBit) break;   // hatched under the notes, in paint()
            g.setColour (juce::Colours::black.withAlpha (0.42f));
            g.fillRect (c);
        }

    for (int i = 0; i < 3; ++i)
        if (const auto c = column (voiceMarks.canon[(size_t) i]); ! c.isEmpty() && clip.intersects (c))
        {
            if (T.oneBit)
            {
                g.setColour (T.lanePlayhead);
                g.drawRect (c, 2);
                continue;
            }
            const juce::Colour col (palette::canonARGB (i));
            g.setColour (col.withAlpha (0.10f));
            g.fillRect (c);
            g.setColour (col);
            g.fillRect (c.getX(), c.getY() + i * 4, c.getWidth(), 3);
        }

    auto cap = [&] (int step, juce::Colour col, bool top)
    {
        const auto c = column (step);
        if (c.isEmpty() || ! clip.intersects (c)) return;
        g.setColour (T.oneBit ? T.lanePlayhead : col);
        g.fillRect (c.getX() + 2, top ? c.getY() : c.getBottom() - 3, c.getWidth() - 4, 3);
    };
    if (rl != al) cap (voiceMarks.rhythm, juce::Colour (0xFFFF5A3C), true);
    cap (voiceMarks.pitch,    juce::Colour (0xFFFFD34D), true);
    cap (voiceMarks.velocity, juce::Colour (0xFF5AC8FA), false);
}

// Where the sweep line is, or a constant while there is none.
int ActGridComponent::sweepX() const
{
    const int local = playheadStep - pageStep0();
    if (! transportActive || ui::theme().oneBit || local < 0 || local >= colCount()) return -1;
    const int cw = (gridArea().getWidth() - labelColumnWidth()) / colCount();
    return labelColumnWidth() + local * cw + (int) (playheadPhase * (float) cw);
}

// Something on the grid blinks for as long as this is true.
bool ActGridComponent::blinks() const
{
    for (const auto& l : project.acts[(size_t) currentActIndex].drum.lanes)
        if (l.muteQueued) return true;
    return false;
}

// Changes whenever the grid would be drawn differently (FNV-1a).
juce::uint64 ActGridComponent::lookSignature() const
{
    const auto& a = project.acts[(size_t) currentActIndex];
    juce::uint64 h = stepsSignature (a.steps);
    auto mix = [&h] (juce::int64 v) { h = (h ^ (juce::uint64) v) * 1099511628211ull; h ^= h >> 29; };
    auto mixF = [&mix] (float f) { mix (juce::roundToInt (f * 10000.0f)); };

    for (int v : { currentActIndex, currentActPage, (int) a.mode, (int) a.scale, a.key, a.octaveTranspose, a.length,
                   a.gridSplit, a.seqRateDivision, (int) a.transportMode, a.chordFollow, a.chanceLoop, (int) a.chanceSeed,
                   a.arp.octaveRange, (int) a.arp.pattern, a.arp.rateDivision, (int) a.chord.voicing, a.chord.rootOctave,
                   project.pitchedVisibleRows, project.chordTrackAct, project.chordAssistOn ? 1 : 0,
                   project.chordAssistVoicing, project.chordAssistInversion,
                   ui::themeIndex(), ui::stepLines(), ui::showNoteGaps() ? 1 : 0 })
        mix (v);
    for (int p : heldChordPitches) mix (p);
    for (auto w : a.arp.extraKeys) mix ((juce::int64) w);
    for (const auto& l : a.drum.lanes)
    {
        mix (l.name.hashCode64());
        for (int v : { l.midiNote, (int) l.colourARGB, l.length, l.rateNum, l.rateDen, l.turn,
                       (l.muted ? 1 : 0) | (l.soloed ? 2 : 0) | (l.genLocked ? 4 : 0) | (l.muteQueued ? 8 : 0) }) mix (v);
        mixF (l.swing);
        mixF (l.velocityScale);
    }
    for (const auto& c : a.ccLanes)
    {
        mix (c.cc * 2 + (c.glide ? 1 : 0));
        for (auto v : c.values) mix (v);
    }
    for (int v : { a.loops.rhythmLen, a.loops.pitchLen, a.loops.velLen, a.loops.perStep ? 1 : 0 }) mix (v);
    for (const auto& c : a.canon)
        for (int v : { c.on ? 1 : 0, c.delaySteps, c.rateNum, c.rateDen, c.reverse ? 1 : 0, c.invert ? 1 : 0, c.transpose }) mix (v);
    mixF (a.motion.drift); mixF (a.motion.density); mix (a.motion.turn); mix (a.motion.pathOn ? 1 : 0);
    for (auto v : a.motion.path) mix (v);
    for (const auto& r : a.motion.rules) { mix (r.every); mix ((int) r.action); mix ((int) r.where); }
    mixF (a.microTiming);
    if (const int t = project.chordTrackAct; t >= 0 && t < (int) project.acts.size() && t != currentActIndex)
    {
        const auto& track = project.acts[(size_t) t];
        mix ((juce::int64) stepsSignature (track.steps));
        for (int v : { track.length, track.key, (int) track.scale, track.seqRateDivision }) mix (v);
    }
    return h;
}

juce::Rectangle<int> ActGridComponent::playheadRegion() const
{
    int local = playheadStep - pageStep0();
    if (local < 0 || local >= colCount()) return {};
    auto top = cellBounds (local, 0);
    auto bot = cellBounds (local, rowCount() - 1);
    // Expanded sideways to cover the sweep glow.
    return top.getUnion (bot).expanded (10, 2);
}

void ActGridComponent::timerCallback()
{
    // A whole-grid paint is by far the most expensive thing this plugin does,
    // and every open window pays for its own. So the grid is only painted
    // again when something it shows has changed. Edits from menus, the host
    // or a controller do not all call repaint(): a signature of the Act,
    // looked at 7.5 times a second, notices those. Every two seconds it is
    // painted regardless, in case something is missing from the signature.
    if (said.isNotEmpty() && dragNoteIdx < 0 && juce::Time::getMillisecondCounter() - saidMs > 1500)
    {
        said = {};
        repaint (numbersArea());
    }
    ++timerTicks;
    if (timerTicks % 8 == 0)
    {
        const auto look = lookSignature();
        if (look != lastLook || blinks() || timerTicks >= 120)
        {
            lastLook   = look;
            timerTicks = 0;
            lastPlayheadRepaint = playheadRegion();
            lastSweepX = sweepX();
            repaint();
            return;
        }
    }

    const auto now = playheadRegion();
    const int  x   = sweepX();
    if (now != lastPlayheadRepaint)
    {
        repaint (lastPlayheadRepaint.getUnion (now));
        lastPlayheadRepaint = now;
    }
    else if (transportActive && ! now.isEmpty() && x != lastSweepX)
    {
        // Within the column only the sweep line moves. The 1-bit themes have
        // none: their column is lit as a whole and stays as it is.
        repaint (juce::Rectangle<int>::leftTopRightBottom (juce::jmin (x, lastSweepX) - 6, now.getY(),
                                                           juce::jmax (x, lastSweepX) + 6, now.getBottom()));
    }
    lastSweepX = x;
}

juce::Rectangle<int> ActGridComponent::gridArea() const
{
    auto r = getLocalBounds();
    constexpr int kArpBannerH = 22;
    auto mode = project.acts[(size_t) currentActIndex].mode;
    bool hasBanner = (mode == Mode::Arp || mode == Mode::Chord);
    if (hasBanner && r.getHeight() > kArpBannerH)
        r.removeFromTop (kArpBannerH);
    r.removeFromTop (chordStripArea().getHeight());
    // Reserve a strip at the bottom for page tabs when the Act needs more
    // than one page (length > 32). The strip is hit-tested by mouseDown
    // separately, so we just remove it from the playable grid area.
    if (pageCount() > 1 && r.getHeight() > kPageTabsH)
        r.removeFromBottom (kPageTabsH);
    // Value strip, then the trig-condition strip above it. Both are
    // removed here so every geometry helper (cells, rows, playhead region)
    // agrees the grid stops above them.
    r.removeFromBottom (stripHeight());
    if (r.getHeight() > kCondStripH * 4)
        r.removeFromBottom (kCondStripH);
    if (r.getHeight() > 200)
        r.removeFromBottom (kNumbersH);
    return r;
}

// The step numbers: between the grid and the condition row, when there is room.
juce::Rectangle<int> ActGridComponent::numbersArea() const
{
    const auto g = gridArea();
    const auto c = conditionStripArea();
    const int  h = c.isEmpty() ? 0 : c.getY() - g.getBottom();
    return { g.getX(), g.getBottom(), g.getWidth(), h };
}

juce::Rectangle<int> ActGridComponent::pageTabsArea() const
{
    auto r = getLocalBounds();
    if (pageCount() <= 1) return {};
    return r.removeFromBottom (kPageTabsH);
}

bool ActGridComponent::chordStripShown() const
{
    const auto& act = project.acts[(size_t) currentActIndex];
    const int track = project.chordTrackAct;
    if (track < 0 || track >= (int) project.acts.size()) return false;
    if (track == currentActIndex) return act.mode == Mode::Poly;
    return act.chordFollow != kFollowOff && (act.mode == Mode::Mono || act.mode == Mode::Poly || act.mode == Mode::Arp);
}

juce::Rectangle<int> ActGridComponent::chordStripArea() const
{
    auto r = getLocalBounds();
    if (! chordStripShown() || r.getHeight() < 150) return {};
    const auto mode = project.acts[(size_t) currentActIndex].mode;
    if (mode == Mode::Arp || mode == Mode::Chord) r.removeFromTop (22);
    return r.removeFromTop (22);
}

// Where each chord goes. When the chords line up with this Act's columns they
// stand over them; otherwise the whole progression shares the width.
std::vector<ActGridComponent::ChordSpan> ActGridComponent::chordSpans (const std::vector<ActChord>& chords) const
{
    std::vector<ChordSpan> out;
    const auto& act = project.acts[(size_t) currentActIndex];
    const auto& track = project.acts[(size_t) project.chordTrackAct];
    const int x0 = labelColumnWidth(), cw = columnWidth(), cols = colCount(), len = actLength (act);
    const auto own = stepTimes (act, len), theirs = stepTimes (track, actLength (track));
    const bool isTrack = project.chordTrackAct == currentActIndex;
    const double step  = 4.0 / juce::jmax (1, act.seqRateDivision);
    const double round = 4.0 / juce::jmax (1, track.seqRateDivision) * (theirs.any ? theirs.total : actLength (track));
    const double times = len * step / round;
    if (isTrack || (! own.any && ! movesSteps (act) && times > 0.99 && std::abs (times - std::round (times)) < 1.0e-6))
    {
        for (int c = 0; c < cols; ++c)
        {
            const int s = c + pageStep0();
            if (s >= len) break;
            int n = -1;
            if (isTrack)
            {
                n = (int) chords.size() - 1;
                for (int i = 0; i < (int) chords.size(); ++i) if (chords[(size_t) i].step <= s) n = i;
            }
            else n = chordIndexAt (track, chordNow.actStart + s * step);
            if (! out.empty() && out.back().chord == n) out.back().x1 = x0 + (c + 1) * cw;
            else out.push_back ({ x0 + c * cw, x0 + (c + 1) * cw, n });
        }
        return out;
    }
    const int all = actLength (track), w = cw * cols;
    for (int i = 0; i < (int) chords.size(); ++i)
    {
        const int from = i == 0 ? 0 : chords[(size_t) i].step;
        const int to   = i + 1 < (int) chords.size() ? chords[(size_t) i + 1].step : all;
        out.push_back ({ x0 + from * w / all, x0 + to * w / all, i });
    }
    return out;
}

void ActGridComponent::setChordStripNow (const ChordStripNow& now)
{
    const bool wasOn = chordNow.ppq >= 0.0, on = now.ppq >= 0.0;
    const bool other = wasOn != on || now.key.on != chordNow.key.on || now.key.toKey != chordNow.key.toKey || now.key.toScale != chordNow.key.toScale
                    || std::abs (now.actStart - chordNow.actStart) > 0.01;
    // A look at the chords is needed when a new step may have begun.
    if (! other && (! on || std::floor (now.ppq * 24.0) == std::floor (chordNow.ppq * 24.0))) { chordNow = now; return; }
    chordNow = now;
    int index = -1;
    if (on && chordStripShown())
    {
        const auto& track = project.acts[(size_t) project.chordTrackAct];
        index = chordIndexAt (track, now.ppq);
    }
    if (other || index != chordNowIndex) { chordNowIndex = index; repaint (chordStripArea()); }
}

void ActGridComponent::paintChordStrip (juce::Graphics& g)
{
    const auto& T = ui::theme();
    const auto area = chordStripArea();
    const auto& track = project.acts[(size_t) project.chordTrackAct];
    const auto chords = chordsIn (track);
    const bool flats = chordNow.key.on ? usesFlats (chordNow.key.toKey, chordNow.key.toScale) : usesFlats (track.key, track.scale);
    g.setColour (T.panelBg);
    g.fillRect (area);
    g.setColour (T.textMuted);
    g.setFont (ui::fontToFit (ui::Role::Ui, 12.0f, false, "Chords", labelColumnWidth() - 6));
    g.drawText ("Chords", area.withWidth (labelColumnWidth()).withTrimmedLeft (4), juce::Justification::centredLeft, false);
    if (chords.empty())
    {
        g.setFont (ui::font (ui::Role::Ui, 13.0f));
        g.drawText (juce::String ("No chords yet. Click here to write some."), area.withTrimmedLeft (labelColumnWidth() + 6), juce::Justification::centredLeft, true);
    }
    for (const auto& s : chordSpans (chords))
    {
        if (s.chord < 0) continue;
        const juce::Rectangle<int> r (s.x0, area.getY(), s.x1 - s.x0, area.getHeight());
        const bool now = s.chord == chordNowIndex;
        const auto ground = now ? T.playheadFill.withAlpha (1.0f) : T.panelBg;
        g.setColour (ground);
        g.fillRect (r.reduced (1, 1));
        g.setColour (T.text.withAlpha (T.oneBit ? 1.0f : 0.5f));
        g.fillRect (r.getX(), r.getY(), T.oneBit ? 2 : 1, r.getHeight());
        auto p = chords[(size_t) s.chord].pitches;
        for (auto& n : p) n = chordNow.key.apply (n);
        const auto name = nameChord (p, flats);
        g.setColour (! now ? T.text : ground.getPerceivedBrightness() > 0.5f ? juce::Colours::black : juce::Colours::white);
        const auto& f = ui::fontToFit (ui::Role::Ui, 14.0f, false, name, r.getWidth() - 8);
        g.setFont (f);
        if (juce::GlyphArrangement::getStringWidth (f, name) <= (float) (r.getWidth() - 4))
            g.drawText (name, r.withTrimmedLeft (5), juce::Justification::centredLeft, false);
    }
    g.setColour (T.text.withAlpha (T.oneBit ? 1.0f : 0.5f));
    g.fillRect (area.getX(), area.getBottom() - 1, area.getWidth(), 1);
}

int ActGridComponent::stripHeight() const
{
    if (! stripVisible) return 0;
    // Same carve order as gridArea(): banner off the top, page tabs off the
    // bottom, then the strip only if the grid keeps a sensible height.
    auto r = getLocalBounds();
    const auto mode = project.acts[(size_t) currentActIndex].mode;
    if ((mode == Mode::Arp || mode == Mode::Chord) && r.getHeight() > 22) r.removeFromTop (22);
    r.removeFromTop (chordStripArea().getHeight());
    if (pageCount() > 1 && r.getHeight() > kPageTabsH) r.removeFromBottom (kPageTabsH);
    return r.getHeight() > kStripH * 3 ? kStripH : 0;
}

bool ActGridComponent::valueStripFits()
{
    const juce::ScopedValueSetter<bool> asIfShown (stripVisible, true);
    return stripHeight() > 0;
}

juce::Rectangle<int> ActGridComponent::stripArea() const
{
    auto r = getLocalBounds();
    if (pageCount() > 1 && r.getHeight() > kPageTabsH)
        r.removeFromBottom (kPageTabsH);
    return r.removeFromBottom (stripHeight());
}

juce::Rectangle<int> ActGridComponent::conditionStripArea() const
{
    const auto g = gridArea();
    auto r = getLocalBounds();
    if (pageCount() > 1 && r.getHeight() > kPageTabsH)
        r.removeFromBottom (kPageTabsH);
    r.removeFromBottom (stripHeight());
    // Whatever gridArea() gave up at the bottom is the strip, under the step
    // numbers (empty when the component is too short to afford one).
    if (r.getBottom() - g.getBottom() < kCondStripH) return {};
    return r.removeFromBottom (kCondStripH);
}

// 1-bit "never plays" marker (muted steps, steps past a lane end): solid
// 45-degree rules every 6px, clipped to the cell. Solid strokes rather than a
// dither so it stays a bold mark.
void ActGridComponent::drawOneBitHatch (juce::Graphics& g, juce::Rectangle<int> r, juce::Colour ink)
{
    if (r.isEmpty()) return;
    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (r);
    g.setColour (ink);
    const float x0 = (float) r.getX(), y0 = (float) r.getY(), h = (float) r.getHeight();
    for (float k = -h; k < (float) r.getWidth(); k += 6.0f)
        g.drawLine (x0 + k, y0 + h, x0 + k + h, y0, 1.5f);
}

juce::Rectangle<int> ActGridComponent::cellBounds (int col, int row) const
{
    auto full = gridArea();
    auto area = full.withTrimmedLeft (labelColumnWidth());
    int rc = rowCount();
    int cw = area.getWidth()  / colCount();
    int rh = area.getHeight() / juce::jmax (1, rc);
    int y = full.getY() + (rc - 1 - row) * rh;
    int x = col * cw + labelColumnWidth();
    return { x + kGridPadX, y + kGridPadY, cw - 2 * kGridPadX, rh - 2 * kGridPadY };
}

int ActGridComponent::columnWidth() const
{
    return juce::jmax (1, (gridArea().getWidth() - labelColumnWidth()) / juce::jmax (1, colCount()));
}

bool ActGridComponent::endsWhereDrawn (const Act& act, const Note& n)
{
    return (act.mode == Mode::Mono && ! n.slide) || act.mode == Mode::Poly;
}

int ActGridComponent::endSnapParts (const Act& act, const Note& n)
{
    return endsWhereDrawn (act, n) ? ui::stepLines() : 1;
}

bool ActGridComponent::onNoteEnd (int x, const Act& act, const Note& n, int originCol, int row) const
{
    const int span = juce::jlimit (1, colCount() - originCol, juce::jmax (1, n.lengthSteps));
    if (std::abs (x - cellBounds (originCol + span - 1, row).getRight()) <= 6) return true;
    if (endSnapParts (act, n) < 2) return false;
    // With lines inside steps a note can also be grabbed where it stops
    // sounding. A narrower zone, so the rest of the step still clicks.
    const float ends = (float) juce::jmax (1, n.lengthSteps) * juce::jlimit (0.05f, 1.0f, n.gate);
    const float endX = (float) labelColumnWidth() + ((float) originCol + ends) * (float) columnWidth();
    return std::abs ((float) x - endX) <= (float) juce::jlimit (2, 6, columnWidth() / 6);
}

int ActGridComponent::rowAtY (int y) const
{
    auto full = gridArea();
    auto area = full.withTrimmedLeft (labelColumnWidth());
    int rc = rowCount();
    int rh = area.getHeight() / juce::jmax (1, rc);
    if (rh <= 0) return -1;
    int fromTop = (y - full.getY()) / rh;
    int row = (rc - 1) - fromTop;
    return juce::jlimit (0, rc - 1, row);
}

int ActGridComponent::colAtX (int x) const
{
    auto area = gridArea().withTrimmedLeft (labelColumnWidth());
    int cw = area.getWidth() / colCount();
    if (cw <= 0) return -1;
    int col = (x - labelColumnWidth()) / cw;
    if (col < 0 || col >= colCount()) return -1;
    return col;
}

int ActGridComponent::laneEndHandleAt (juce::Point<int> p) const
{
    using namespace gridtheory;
    const auto& act = project.acts[(size_t) currentActIndex];
    if (act.mode != Mode::Drum || eraserArmed) return -1;
    if (! gridArea().contains (p)) return -1;

    const int cc = colCount();
    const int cw = gridArea().withTrimmedLeft (labelColumnWidth()).getWidth() / juce::jmax (1, cc);
    if (cw <= 0) return -1;

    const int nLanes = juce::jmin (juce::jmin (16, rowCount()), (int) act.drum.lanes.size());
    const int row    = rowAtY (p.y);
    if (row < 0 || row >= nLanes) return -1;

    // The handle is the boundary AFTER the lane's last step, so it is only
    // on this page when that boundary is (local 1..cc).
    const int len   = laneLength (act, act.drum.lanes[(size_t) row]);
    const int local = len - pageStep0();
    if (local < 1 || local > cc) return -1;

    const int edgeX = labelColumnWidth() + local * cw;
    const int slop  = juce::jlimit (3, 5, cw / 5);
    return std::abs (p.x - edgeX) <= slop ? row : -1;
}

int ActGridComponent::laneLengthForX (int x) const
{
    using namespace gridtheory;
    const auto& act = project.acts[(size_t) currentActIndex];
    const int cc = colCount();
    const int cw = gridArea().withTrimmedLeft (labelColumnWidth()).getWidth() / juce::jmax (1, cc);
    const int al = actLength (act);
    if (cw <= 0) return al;
    const int n = (int) std::lround ((x - labelColumnWidth()) / (double) cw) + pageStep0();
    return juce::jlimit (1, al, n);
}

juce::String ActGridComponent::rowLabel (int row) const
{
    const auto& act = project.acts[(size_t) currentActIndex];
    switch (act.mode)
    {
        case Mode::Mono:
        case Mode::Poly:
        {
            int pitch = pitchForRow (act.scale, act.key, row + rowScrollOffset, baseOctave);
            static const char* names[] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
            int octave = pitch / 12 - 1;
            return juce::String (names[pitch % 12]) + juce::String (octave);
        }
        case Mode::Drum:
            if (row >= 0 && row < (int) act.drum.lanes.size())
            {
                // Truncate long names with an ellipsis so the row label area
                // never overflows. The drum label column is wider than the
                // pitched-mode pitch column (86px vs 44px), so we can fit ~12
                // characters before truncation kicks in.
                const auto& l = act.drum.lanes[(size_t) row];
                constexpr int kMaxLabelChars = 12;
                juce::String lbl = l.name;
                if (lbl.length() > kMaxLabelChars)
                    lbl = lbl.substring (0, kMaxLabelChars - 1)
                        + juce::String::fromUTF8 ("\xe2\x80\xa6");   // ellipsis
                return lbl;
            }
            return juce::String (row);
        case Mode::Arp:
        {
            // v2: Arp uses scale-pitch rows (same labels as Mono/Poly).
            int pitch = pitchForRow (act.scale, act.key, row + rowScrollOffset, baseOctave);
            static const char* names[] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
            int octave = pitch / 12 - 1;
            return juce::String (names[pitch % 12]) + juce::String (octave);
        }
        case Mode::Chord:
        {
            // Explicit UTF-8 literals — keeps non-ASCII glyphs (vii°) rendering correctly
            // regardless of compiler codepage assumptions.
            static const juce::String degrees[] = {
                juce::String::fromUTF8 ("I"),
                juce::String::fromUTF8 ("ii"),
                juce::String::fromUTF8 ("iii"),
                juce::String::fromUTF8 ("IV"),
                juce::String::fromUTF8 ("V"),
                juce::String::fromUTF8 ("vi"),
                juce::String::fromUTF8 ("vii\xc2\xb0"),  // ° = U+00B0
                juce::String::fromUTF8 ("bII"),
                juce::String::fromUTF8 ("bIII"),
                juce::String::fromUTF8 ("bVI"),
                juce::String::fromUTF8 ("bVII"),
            };
            if (row < 0 || row >= 11) return {};
            // Surface the actual chord name beside the roman numeral so the
            // user can see at a glance which chord each degree resolves to
            // for the current key/voicing (e.g. "V — Gmaj7").
            auto name = chordNameFor (act, row);
            if (name.isEmpty()) return degrees[row];
            return degrees[row] + juce::String::fromUTF8 ("  \xc2\xb7  ") + name;
        }
    }
    return {};
}

int ActGridComponent::findNoteAtRow (const GridStep& s, int row) const
{
    int target = pitchAtRow (row);
    for (int i = 0; i < (int) s.notes.size(); ++i)
        if (s.notes[(size_t) i].pitch == target)
            return i;
    return -1;
}

ActGridComponent::NoteRef ActGridComponent::findCoveringNote (int col, int row) const
{
    // Scan backwards: any note that starts at col' <= col with length spanning to col covers it.
    // Both `col` and the returned NoteRef.originStep are LOCAL to the visible
    // page; act.steps lookups add pageStep0() to get the absolute index.
    if (col < 0 || col >= colCount()) return {};
    const auto& act = project.acts[(size_t) currentActIndex];
    const int p0 = pageStep0();
    // The scan walks back past the start of the page. Stopping at local column
    // 0 (as it used to) meant a note that began on the previous page and was
    // long enough to reach this cell was not considered to cover it, so it
    // could not be clicked, erased, dragged or length-resized even though
    // paint now draws it and playback honours its full length. 63 is the
    // longest span a 64-step Act can hold; the clamp keeps the scan from
    // reading before absolute step 0. The returned originStep is still a
    // page-LOCAL index, so it can now be negative, and every caller adds
    // pageStep0() back before indexing act.steps.
    const int firstOrigin = -juce::jmin (kMaxCols - 1, p0);
    for (int origin = col; origin >= firstOrigin; --origin)
    {
        const auto& s = act.steps[(size_t) (origin + p0)];
        for (int i = 0; i < (int) s.notes.size(); ++i)
        {
            const auto& n = s.notes[(size_t) i];
            int span = juce::jmax (1, n.lengthSteps);
            if (origin + span - 1 < col) continue;
            // Check row match according to mode.
            bool rowMatches = false;
            switch (act.mode)
            {
                case Mode::Mono:
                case Mode::Poly:
                case Mode::Arp:                              // v2: Arp uses pitch rows
                    // Map pitch -> row EXACTLY the way paint() does at the
                    // "row = rowForPitch(...)" line, rather than asking whether
                    // the pitch equals pitchAtRow(row). Those two are not
                    // inverses: rowForPitch SNAPS an off-scale pitch onto the
                    // nearest row, pitchAtRow only ever returns in-scale
                    // pitches. So an off-scale note (chromatic Transpose,
                    // Invert, a p-lock, an imported session) would paint on a
                    // row that hit-testing then refused to match, leaving a
                    // visible note that could not be clicked, erased, dragged
                    // or length-resized. Comparing rows makes paint and
                    // hit-test share one mapping by construction.
                    rowMatches = (rowForPitch (act.scale, act.key, n.pitch, baseOctave)
                                    - rowScrollOffset == row);
                    break;
                case Mode::Drum:
                    if (row >= 0 && row < (int) act.drum.lanes.size())
                        rowMatches = (n.pitch == act.drum.lanes[(size_t) row].midiNote);
                    break;
                case Mode::Chord:
                    rowMatches = (n.pitch == row);
                    break;
            }
            if (rowMatches)
                return { origin, i };
        }
    }
    return {};
}

// ---------------------------------------------------------------------------
// Eraser
// ---------------------------------------------------------------------------

void ActGridComponent::setEraserArmed (bool shouldBeArmed)
{
    if (shouldBeArmed == eraserArmed) return;
    eraserArmed = shouldBeArmed;

    // Any in-flight gesture dies with the tool change.
    eraseGestureActive = false;
    eraseDidSnapshot   = false;

    // Crosshair reads as "this click targets a thing and removes it" without
    // needing a custom cursor image.
    setMouseCursor (eraserArmed ? juce::MouseCursor::CrosshairCursor
                                : juce::MouseCursor::NormalCursor);

    // The chord-assist ghost is suppressed while armed (see paint), and the
    // hover state that drives it goes stale, so clear it out.
    hoverCol = -1;
    hoverRow = -1;
    repaint();
}

bool ActGridComponent::eraseAt (int col, int row)
{
    if (col < 0 || col >= colCount() || row < 0 || row >= rowCount())
        return false;

    // Probe under the lock before committing to anything. The snapshot itself
    // can NOT be taken inside our own ScopedStateLock: onBeginEdit() lands in
    // pushUndoSnapshot(), which takes the same non-recursive lock and would
    // deadlock. So it goes probe -> snapshot -> re-find -> mutate, and the
    // mutation trusts the second find rather than the probe's index, so a note
    // that shifted in between can't be erased by mistake.
    {
        ScopedStateLock sl (stateLock);
        auto probe = findCoveringNote (col, row);
        if (! probe.isValid())
            return false;
    }

    // One undo snapshot per gesture: a rub across twelve notes should be a
    // single Cmd-Z, not twelve. Taken lazily so a stroke that never hits a
    // note doesn't push an empty snapshot.
    const bool tookSnapshotHere = ! eraseDidSnapshot;
    if (tookSnapshotHere && onBeginEdit)
        onBeginEdit();

    {
        ScopedStateLock sl (stateLock);
        auto covering = findCoveringNote (col, row);
        if (! covering.isValid())
            return false;

        auto& act  = project.acts[(size_t) currentActIndex];
        auto& step = act.steps[(size_t) (covering.originStep + pageStep0())];
        if (covering.noteIdx >= (int) step.notes.size())
            return false;
        step.notes.erase (step.notes.begin() + covering.noteIdx);
    }

    // Only latch the flag once something was actually removed. Latching it
    // before the mutation would mean a snapshot that erased nothing still
    // counted as "this gesture is covered", leaving a no-op Cmd-Z step.
    if (tookSnapshotHere)
        eraseDidSnapshot = true;

    project.hasInteracted = true;
    repaint();
    notifyGridChanged();
    return true;
}

void ActGridComponent::fireAudition (int midiChannel, int pitch, float vel)
{
    if (onPreviewNote)
        onPreviewNote (midiChannel, pitch, vel);
}

void ActGridComponent::paint (juce::Graphics& g)
{
    g.fillAll (bgColour);

    auto bounds = getLocalBounds();
    const auto& act = project.acts[(size_t) currentActIndex];

    // The clip region for THIS paint. repaint(region) narrows the clip but
    // JUCE still runs the entire paint body, and fillRect / fillRoundedRectangle
    // / drawLine do not clip-test before handing work to the platform context.
    // The 60Hz playhead repaint clips to one narrow column inside the grid, so
    // whole sections (banner, page tabs, row labels) can be skipped outright
    // rather than drawn and thrown away. The playhead and the note cells are
    // never skipped.
    const auto clip = g.getClipBounds();

    // Mode-specific banner at the top of the grid: Arp shows the held chord;
    // Chord shows the scale/key and reminds the user the rows are scale
    // degrees. Both take the same strip of space so the grid math is uniform.
    constexpr int kArpBannerH = 22;
    juce::Rectangle<int> arpBanner;
    // The strip is carved off `bounds` unconditionally so the geometry the
    // rest of the function derives from `bounds` stays identical whether or
    // not the banner is actually drawn this pass.
    const bool hasBanner = (act.mode == Mode::Arp || act.mode == Mode::Chord);
    if (hasBanner)
        arpBanner = bounds.removeFromTop (kArpBannerH);
    const bool paintBanner = hasBanner && clip.intersects (arpBanner);

    if (act.mode == Mode::Arp && paintBanner)
    {
        g.setColour (ui::theme().inset);
        g.fillRect (arpBanner);
        g.setColour (modeArpColour.withAlpha (0.5f));
        g.drawLine ((float) arpBanner.getX(), (float) arpBanner.getBottom(),
                    (float) arpBanner.getRight(), (float) arpBanner.getBottom(), 1.0f);

        g.setColour (modeArpColour);
        g.setFont (ui::font (ui::Role::Caption, 12.0f));
        g.drawText ("HELD", arpBanner.removeFromLeft (juce::jmax (54, labelColumnWidth())).withTrimmedLeft (6),
                    juce::Justification::centredLeft);

        // Arp v2: pool comes from the grid. Show the current pattern + pool size.
        //
        // This used to be rebuilt from scratch on every single frame, which
        // the 60Hz playhead timer turned into sixty full 64-step scans, sorts
        // and uniques per second for the sake of one label. It is cached now
        // and recomputed only when a mutation marked it dirty, or when the
        // Act / mode / octave range differ from whatever the cache was last
        // computed for.
        const int octRange = juce::jlimit (1, 4, act.arp.octaveRange);

        // Content signature: a rolling combination of every pitch the pool is
        // built from. This is the safety net for edits made outside this
        // component (the rail's GEN tools, undo/redo, preset loads all mutate
        // the Act and then simply call actGrid.repaint()), which never reach
        // notifyGridChanged() and would otherwise leave a wrong number on
        // screen. No allocation, no sorting; a reordering that leaves the same
        // multiset just triggers one extra rebuild, which is harmless.
        juce::uint64 signature = (juce::uint64) heldChordPitches.size();
        for (int hp : heldChordPitches)
            signature = signature * 1000003ULL + (juce::uint64) (hp + 1);
        for (const auto& s : act.steps)
            for (const auto& nn : s.notes)
                signature = signature * 1000003ULL + (juce::uint64) (nn.pitch + 1);
        for (auto keys : act.arp.extraKeys) signature = signature * 1000003ULL + keys;

        if (arpPoolDirty
            || arpPoolSignature != signature
            || arpPoolActIndex  != currentActIndex
            || arpPoolMode      != (int) act.mode
            || arpPoolOctRange  != octRange)
        {
            std::vector<int> pool;
            pool.reserve (act.steps.size() + heldChordPitches.size());
            for (const auto& s : act.steps)
                for (const auto& nn : s.notes)
                    pool.push_back (nn.pitch);
            for (int k = 0; k < 128; ++k) if (act.arp.hasExtraKey (k)) pool.push_back (k);
            for (int hp : heldChordPitches) pool.push_back (hp);
            std::sort (pool.begin(), pool.end());
            pool.erase (std::unique (pool.begin(), pool.end()), pool.end());

            // Mirror the sequencer's octave expansion so the banner's pool
            // count matches what the user actually hears when the arp walks.
            arpPoolPlaced = (int) pool.size();
            if (octRange > 1 && ! pool.empty())
            {
                std::vector<int> base = pool;
                pool.reserve (base.size() * (size_t) octRange);
                for (int o = 1; o < octRange; ++o)
                    for (int p : base)
                        pool.push_back (juce::jlimit (0, 127, p + 12 * o));
                std::sort (pool.begin(), pool.end());
                pool.erase (std::unique (pool.begin(), pool.end()), pool.end());
            }
            arpPoolSize      = (int) pool.size();
            arpPoolActIndex  = currentActIndex;
            arpPoolMode      = (int) act.mode;
            arpPoolOctRange  = octRange;
            arpPoolSignature = signature;
            arpPoolDirty     = false;
        }

        const int placed   = arpPoolPlaced;
        const int poolSize = arpPoolSize;

        const char* patternName = "As placed";
        switch (act.arp.pattern)
        {
            case ArpPattern::AsPlaced:   patternName = "As placed";    break;
            case ArpPattern::Up:         patternName = "Up";           break;
            case ArpPattern::Down:       patternName = "Down";         break;
            case ArpPattern::UpDown:     patternName = "Up / Down";    break;
            case ArpPattern::Random:     patternName = "Random";       break;
            case ArpPattern::RandomWalk: patternName = "Random walk";  break;
            case ArpPattern::Pedal:      patternName = "Pedal";        break;
            case ArpPattern::Converge:   patternName = "Converge";     break;
            case ArpPattern::Diverge:    patternName = "Diverge";      break;
        }

        // Format the arp rate division as a musical label (1/16, 1/8T, ...).
        // Falls back to "1/N" for any non-standard division a saved state
        // might have if we add custom rates later.
        auto rateLabel = [] (int d) -> juce::String {
            switch (d) {
                case  2: return "1/2";
                case  3: return "1/2T";
                case  4: return "1/4";
                case  6: return "1/4T";
                case  8: return "1/8";
                case 12: return "1/8T";
                case 16: return "1/16";
                case 24: return "1/16T";
                case 32: return "1/32";
                case 48: return "1/32T";
                default: return "1/" + juce::String (d);
            }
        };

        juce::String summary = juce::String (patternName)
            + juce::String::fromUTF8 ("  \xe2\x80\xa2  ")
            + rateLabel (act.arp.rateDivision)
            + juce::String::fromUTF8 ("  \xe2\x80\xa2  pool: ") + juce::String (poolSize);
        if (octRange > 1 && placed > 0)
            summary += "  (" + juce::String (placed)
                       + juce::String::fromUTF8 ("\xc3\x97")
                       + juce::String (octRange) + " oct)";
        if (poolSize == 0)
            summary += "  (place notes in the grid)";

        g.setColour (poolSize == 0 ? ui::theme().cellNumber : ui::theme().bannerText);
        g.setFont (ui::uiFont (13.0f, true));
        g.drawText (summary, arpBanner.reduced (8, 0), juce::Justification::centredLeft);
    }
    else if (act.mode == Mode::Chord && paintBanner)
    {
        g.setColour (ui::theme().inset);
        g.fillRect (arpBanner);
        g.setColour (modeChordColour.withAlpha (0.5f));
        g.drawLine ((float) arpBanner.getX(), (float) arpBanner.getBottom(),
                    (float) arpBanner.getRight(), (float) arpBanner.getBottom(), 1.0f);

        g.setColour (modeChordColour);
        g.setFont (ui::font (ui::Role::Caption, 12.0f));
        g.drawText ("CHORD", arpBanner.removeFromLeft (labelColumnWidth()).reduced (6, 0),
                    juce::Justification::centredLeft);

        // Human-readable hint: each row shows roman numeral + actual chord
        // name (e.g. "V — Gmaj7"). The progression of chords within an Act
        // = the columns. Voicing/inversion come from the 'Chord…' chip.
        static const char* keyNames[] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
        juce::String hint = "Each row is a chord (degree of the scale). Place across columns to make a progression. Key: ";
        hint += keyNames[juce::jlimit (0, 11, act.key)];
        hint += juce::String::fromUTF8 ("  \xe2\x80\x94  voicing chip changes triad / 7th / 9th / sus.");
        g.setColour (modeChordColour.get().interpolatedWith (ui::theme().text, 0.6f));
        g.setFont (ui::uiFont (13.0f));
        g.drawText (juce::String::fromUTF8 (hint.toRawUTF8()),
                    arpBanner.reduced (8, 0), juce::Justification::centredLeft);
    }

    if (const auto cs = chordStripArea(); ! cs.isEmpty())
    {
        bounds.removeFromTop (cs.getHeight());
        if (clip.intersects (cs)) paintChordStrip (g);
    }

    // Grid geometry comes from gridArea() — the same source cellBounds()
    // and rowAtY() use. Recomputing it here from `bounds` (as before) missed
    // the page-tab strip, so paint and hit-testing disagreed on row height
    // on paginated Acts and the playhead repaint region under-covered.
    const auto gridRect = gridArea();
    int rc = rowCount();
    int rh = gridRect.getHeight() / juce::jmax (1, rc);
    int cw = (gridRect.getWidth() - labelColumnWidth()) / colCount();
    const int gridTop = gridRect.getY();   // 0 normally, kArpBannerH in Arp mode.

    // Row labels — Drum mode gets a richer treatment: a colour tag matching
    // the lane's note colour, the (truncated) name, and a small M/S glyph if
    // the lane is muted or soloed.
    //
    // The whole loop is skipped when the clip region does not reach the label
    // column. The 60Hz playhead repaint clips to a narrow column inside the
    // grid that never touches the labels, and the loop is expensive: one
    // juce::String per row from rowLabel(), plus (in legacy Chord mode) a
    // chordNameFor() call per row that does two vector allocations and two
    // sorts. The fonts are function-local statics because in JUCE 8
    // juce::Font (FontOptions) heap-allocates a SharedFontInternal on EVERY
    // construction, and the old code built one per row on every grid paint.
    // They are immutable and only ever touched on the message thread, so a
    // single lazily-initialised instance is safe.
    const auto labelColumn = juce::Rectangle<int> (0, gridTop, labelColumnWidth(),
                                                   juce::jmax (1, rc * rh));
    if (clip.intersects (labelColumn))
    {
        // Theme font cache: built once per theme, a reference is free.
        const float big          = juce::jlimit (13.0f, 24.0f, (float) rh * 0.62f);
        const auto& drumLaneFont = ui::uiFont (rh < 14 ? 9.5f : 13.0f, true);
        const auto& rowLabelFont = ui::font (ui::Role::Mono, rh < 14 ? 9.5f : juce::jmin (20.0f, big));

        for (int r = 0; r < rc; ++r)
        {
            auto label = rowLabel (r);
            int  y     = gridTop + (rc - 1 - r) * rh;

            if (act.mode == Mode::Drum && r >= 0 && r < (int) act.drum.lanes.size())
            {
                const auto& lane = act.drum.lanes[(size_t) r];
                const auto laneCol = drumLaneColourFor (act, r);
                // Colour tag (4px stripe at the left edge of the row).
                g.setColour (laneCol.withAlpha (lane.muted ? 0.35f : 1.0f));
                g.fillRect (0, y + 2, 4, rh - 4);

                // Status glyph: solo = filled circle in lane colour, mute = dim square.
                int glyphX = 6;
                int glyphY = y + (rh - 8) / 2;
                if (lane.muteQueued)
                {
                    // Changes over on the next bar: blinks.
                    g.setColour (ui::theme().text);
                    if ((juce::Time::getMillisecondCounter() / 270) % 2 == 0) g.fillRect (glyphX, glyphY, 9, 9);
                    else                                                     g.drawRect (glyphX, glyphY, 9, 9, 2);
                }
                else if (lane.soloed)
                {
                    g.setColour (laneCol);
                    g.fillEllipse ((float) glyphX, (float) glyphY, 8.0f, 8.0f);
                }
                else if (lane.muted)
                {
                    g.setColour (ui::theme().textFaint);
                    g.fillRect (glyphX, glyphY, 8, 8);
                }

                // Polymeter: a lane with its own loop length shows it at the
                // right of the label, in the lane colour.
                // A lane at its own rate shows that too ("x2", "x3/4"), and
                // its own swing as "S" + percent.
                int nameRight = labelColumnWidth() - 4;
                const int  laneLen = laneLength (act, lane);
                const auto laneClk = laneRate (lane);
                const bool ownSwing = laneHasOwnSwing (act, lane);
                if (laneLen != actLength (act) || ! laneClk.isUnity() || ownSwing || lane.genLocked || lane.turn != 0)
                {
                    const auto& laneLenFont = ui::font (ui::Role::Mono, rh < 14 ? 9.5f : 12.0f);
                    juce::String tag;
                    if (laneLen != actLength (act)) tag << laneLen;
                    if (! laneClk.isUnity())
                        tag << (tag.isEmpty() ? "" : " ") << laneRateLabel (laneClk);
                    if (lane.genLocked) tag << (tag.isEmpty() ? "" : " ") << "K";
                    if (lane.turn != 0) tag << (tag.isEmpty() ? "" : " ") << "T" << (lane.turn > 0 ? "+" : "") << lane.turn;
                    if (ownSwing)
                        tag << (tag.isEmpty() ? "" : " ") << "S"
                            << juce::roundToInt (laneSwing (act, lane) * 100.0f);
                    const int tw = juce::GlyphArrangement::getStringWidthInt (laneLenFont, tag) + 4;
                    // Lane colours can be very dark: lift one that would not read.
                    auto tagCol = laneCol;
                    for (int i = 0; i < 8 && ui::contrastRatio (tagCol, ui::theme().gridBg) < 4.5f; ++i)
                        tagCol = tagCol.interpolatedWith (ui::theme().text, 0.25f);
                    g.setColour (lane.muted ? (juce::Colour) ui::theme().textDim : tagCol);
                    g.setFont (laneLenFont);
                    g.drawText (tag, nameRight - tw, y, tw, rh,
                                juce::Justification::centredRight);
                    nameRight -= tw + 2;
                }

                // The lane name itself, dimmer when muted.
                // 1-bit: a lane given its own colour (Custom palette or the
                // lane menu) names itself in it too.
                const bool tintName = ui::theme().oneBit && laneCol != ui::theme().laneName;
                g.setColour (lane.muted ? ui::theme().textDim : tintName ? laneCol : ui::theme().laneName);
                int nameX = 18;
                const juce::Font* nameFont = &drumLaneFont;
                if (rh >= 14)
                    for (float size = big; ; size -= 3.0f)
                    {
                        nameFont = size > 13.0f ? &ui::uiFont (size, true) : &ui::fontToFit (ui::Role::Ui, 13.0f, true, label, nameRight - nameX);
                        if (size <= 13.0f || juce::GlyphArrangement::getStringWidthInt (*nameFont, label) <= nameRight - nameX) break;
                    }
                g.setFont (*nameFont);
                if (rh >= 10 || r % 2 == 0)      // thinner rows than letters: every other name
                    g.drawText (label, nameX, y, nameRight - nameX, rh,
                            juce::Justification::centredLeft);
                continue;
            }

            // Other modes — original simple label.
            bool strong = false;
            if (act.mode == Mode::Poly || act.mode == Mode::Mono)
                strong = label.startsWith ("C") && ! label.startsWith ("C#");
            else if (act.mode == Mode::Chord)
                strong = (r == 0 || r == 3 || r == 4);

            // Arp: the keys it walks through are plates, the one sounding lit.
            bool plate = false;
            if (act.mode == Mode::Arp)
            {
                const int  p   = rawPitchAtRow (r);
                const bool now = p >= 0 && p == soundingPitch;
                if (now || isArpKey (act, p))
                {
                    plate = true;
                    g.setColour (now ? (ui::theme().oneBit ? ui::theme().playheadFill : ui::theme().playheadGlow) : modeArpColour.get());
                    g.fillRect (2, y + 1, labelColumnWidth() - 6, rh - 2);
                }
            }

            // Rows thinner than the letters (GEN or Voices open in the smallest
            // window): name the Cs only, or every few rows if there are none.
            constexpr int kLabelH = 10;
            if (rh < kLabelH)
            {
                bool anyC = false;
                for (int i = 0; i < rc && ! anyC; ++i)
                {
                    const auto l = rowLabel (i);
                    anyC = l.startsWith ("C") && ! l.startsWith ("C#");
                }
                const bool isC = label.startsWith ("C") && ! label.startsWith ("C#");
                if (anyC ? ! isC : r % (kLabelH / juce::jmax (1, rh) + 1) != 0) continue;
            }

            const int lh = juce::jmax (rh, kLabelH + 2);
            g.setColour (plate ? ui::theme().gridBg : strong ? rowLabelStrong.get() : rowLabelColour.get());
            g.setFont (rowLabelFont);
            if (ui::boldLook())
                g.drawText (label, 9, y + (rh - lh) / 2, labelColumnWidth() - 12, lh, juce::Justification::centredLeft);
            else
                g.drawText (label, 0, y + (rh - lh) / 2, labelColumnWidth() - (plate ? 9 : 5), lh,
                            juce::Justification::centredRight);
        }
    }

    // Beat rules every four of the steps the pattern was written in, so
    // splitting the steps does not move them.
    const int beat = 4 * gridSplitOf (act);

    // Lines inside steps (Settings > Display). Only where a note has an end
    // to line up with them, and only while there is room.
    const int  parts     = act.mode == Mode::Drum ? 1 : ui::stepLines();
    const auto stepClip  = g.getClipBounds();
    auto drawStepLines = [&] (bool ticks)
    {
        if (parts < 2 || cw / parts < 4) return;
        const int tick = juce::jmax (2, rh / 4);
        for (int c = 0; c < colCount(); ++c)
        {
            const int x0 = labelColumnWidth() + c * cw;
            if (x0 + cw < stepClip.getX() || x0 > stepClip.getRight()) continue;
            for (int i = 1; i < parts; ++i)
            {
                const int x = x0 + juce::roundToInt ((float) (cw * i) / (float) parts);
                if (! ticks) { g.fillRect (x, gridTop, 1, rc * rh); continue; }
                // Ruler ticks on the row rules: a full line would read as
                // another step.
                for (int r = 0; r < rc; ++r)
                    g.fillRect (x, gridTop + (r + 1) * rh - tick, 1, tick);
            }
        }
    };

    // How many of this page's columns a row plays before it starts over.
    const auto loopCols = [&] (int row)
    {
        int len = actLength (act);
        if (act.mode == Mode::Drum && row < (int) act.drum.lanes.size()) len = laneLength (act, act.drum.lanes[(size_t) row]);
        else if (actHasVoices (act)) len = rhythmLength (act);
        return juce::jlimit (0, colCount(), len - pageStep0());
    };
    // Drums that keep their own time have their own playhead.
    const auto ownTime = [&] (int row)
    {
        if (act.mode != Mode::Drum || row >= juce::jmin (16, (int) act.drum.lanes.size()) || ! actIsPolymetric (act)) return false;
        const auto& lane = act.drum.lanes[(size_t) row];
        return laneLength (act, lane) != actLength (act) || ! laneRate (lane).isUnity() || lane.turn != 0;
    };

    if (ui::theme().oneBit)
    {
        // A bold ruled sheet: step and row rules in the dim role, beat rules
        // and key-note rules in ink. A row is ruled as far as it loops and
        // ends in a bar in the selection colour, so its length can be read
        // from across the room.
        const auto& T = ui::theme();
        const int gx0 = labelColumnWidth();
        g.setColour (T.gridBg);
        g.fillRect (gx0, gridTop, colCount() * cw, rc * rh);

        // Rows of the same length are ruled in one go: this runs for every
        // playhead repaint.
        for (int r = 0; r < rc;)
        {
            const int n = loopCols (r);
            int to = r + 1;
            while (to < rc && loopCols (to) == n) ++to;
            const int y0 = gridTop + (rc - to) * rh, h = (to - r) * rh, w = n * cw;
            if (n > 0)
            {
                g.setColour (T.gridLine);
                for (int c = 1; c < n; ++c)
                    if (c % beat != 0) g.fillRect (gx0 + c * cw, y0, 1, h);
                for (int i = r; i < to; ++i)
                    g.fillRect (gx0, gridTop + (rc - i) * rh - 1, w, 1);
                g.fillRect (gx0, y0 - 1, w, 1);
            }
            r = to;
        }
        drawStepLines (true);
        for (int r = 0; r < rc;)
        {
            const int n = loopCols (r);
            int to = r + 1;
            while (to < rc && loopCols (to) == n) ++to;
            const int y0 = gridTop + (rc - to) * rh, h = (to - r) * rh;
            g.setColour (T.beatLine);
            for (int c = 0; c <= n; c += beat) g.fillRect (gx0 + c * cw - 1, y0, 3, h);
            r = to;
        }

        if (act.mode == Mode::Poly || act.mode == Mode::Mono || act.mode == Mode::Arp)
        {
            const auto scaleDef = scaleDefinition (act.scale);
            g.setColour (T.octaveLine);
            for (int row = 0; row < rc; ++row)
                if ((((row + rowScrollOffset) % scaleDef.count) + scaleDef.count) % scaleDef.count == 0)
                    g.fillRect (gx0, gridTop + (rc - row) * rh - 2, loopCols (row) * cw, 2);
        }
    }
    else
    {
        // Beat-group backgrounds
        for (int c = 0; c < colCount(); ++c)
        {
            int beatGroup = c / beat;
            auto x = labelColumnWidth() + c * cw;
            g.setColour ((beatGroup % 2 == 0) ? gridAltColour : gridBgColour);
            g.fillRect (x, gridTop, cw, rc * rh);
        }

        g.setColour (ui::theme().gridLine.withMultipliedAlpha (0.35f));
        drawStepLines (false);

        // Beat lines
        g.setColour (beatLine);
        for (int c = beat; c < colCount(); c += beat)
        {
            int x = labelColumnWidth() + c * cw;
            g.drawLine ((float) x, (float) gridTop, (float) x, (float) (gridTop + rc * rh), 1.0f);
        }

        // Octave dividers — drawn ABOVE every visible row whose effective scale
        // degree is 0 (i.e. that row is a tonic / "C" in the active scale).
        // Since the grid scrolls per-row via rowScrollOffset, the dividers must
        // be computed on the EFFECTIVE row (visibleRow + rowScrollOffset), not
        // on the local row index — otherwise the bright lines stay frozen at
        // fixed local positions while the pitches under them shift, which is
        // exactly the disorienting effect Steve flagged.
        if (act.mode == Mode::Poly || act.mode == Mode::Mono || act.mode == Mode::Arp)
        {
            auto scaleDef = scaleDefinition (act.scale);
            for (int visibleRow = 0; visibleRow < rc; ++visibleRow)
            {
                int effective = visibleRow + rowScrollOffset;
                // Floor-style mod so negative offsets (scrolled below the base
                // octave) still land on the correct degree-0 rows.
                int degree = ((effective % scaleDef.count) + scaleDef.count) % scaleDef.count;
                if (degree != 0) continue;

                // Line goes at the top edge of the row, i.e. between this row
                // and the one above it on screen.
                int y = gridTop + (rc - 1 - visibleRow) * rh;
                g.setColour (octaveDivider);
                g.drawLine ((float) labelColumnWidth(), (float) y,
                            (float) bounds.getRight(), (float) y, 1.0f);
            }
        }

        // Grid lines
        g.setColour (gridLine);
        for (int c = 0; c <= colCount(); ++c)
        {
            int x = labelColumnWidth() + c * cw;
            g.drawLine ((float) x, (float) gridTop, (float) x, (float) (gridTop + rc * rh), 0.5f);
        }
        for (int r = 0; r <= rc; ++r)
        {
            int y = gridTop + r * rh;
            g.drawLine ((float) labelColumnWidth(), (float) y,
                        (float) bounds.getRight(), (float) y, 0.5f);
        }
    }

    // Playhead — translate the global act-step into local-page-step so it
    // only renders on the visible page.
    // The cell a row's playhead is on (1-bit themes): lit whole, its note
    // drawn dark on it.
    const auto litCell = [&] (int row) -> juce::Rectangle<int>
    {
        if (! ui::theme().oneBit) return {};
        int c = playheadStep - pageStep0();
        if (ownTime (row))
        {
            c = lanePlayheadStep[(size_t) row];
            if (c < 0) return {};
            c -= pageStep0();
        }
        if (c < 0 || c >= loopCols (row)) return {};
        return { labelColumnWidth() + c * cw + (c % beat == 0 ? 2 : 1), gridTop + (rc - 1 - row) * rh,
                 cw - (c % beat == 0 ? 2 : 1) - ((c + 1) % beat == 0 ? 1 : 0), rh - 1 };
    };
    if (ui::theme().oneBit)
    {
        g.setColour (ui::theme().playheadFill);
        for (int r = 0; r < rc; ++r)
            if (const auto lit = litCell (r); ! lit.isEmpty() && clip.intersects (lit)) g.fillRect (lit);
    }
    {
        int localPlayhead = playheadStep - pageStep0();
        if (localPlayhead >= 0 && localPlayhead < colCount())
        {
            int x = labelColumnWidth() + localPlayhead * cw;
            if (ui::theme().oneBit) {}
            else
            {
                g.setColour (playheadColour);
                g.fillRect (x, gridTop, cw, rc * rh);
            }

            // Smooth sweep — a glowing line gliding through the column,
            // driven by the sequencer's fractional step phase.
            if (transportActive && ! ui::theme().oneBit)
            {
                float sx = (float) x + playheadPhase * (float) cw;
                float y0 = (float) gridTop;
                float hh = (float) (rc * rh);
                const auto& T = ui::theme();
                g.setColour (T.playheadGlow.withAlpha (0.10f));
                g.fillRect (sx - 4.0f, y0, 8.0f, hh);
                g.setColour (T.playheadGlow.withAlpha (0.30f));
                g.fillRect (sx - 1.5f, y0, 3.0f, hh);
                g.setColour (T.playheadCore);
                g.fillRect (sx - 0.5f, y0, 1.0f, hh);
            }
        }
    }

    // Step-record cursor: a red column where the next recorded note lands.
    if (recCursor >= pageStep0() && recCursor < pageStep0() + colCount())
    {
        const auto top = cellBounds (recCursor - pageStep0(), rc - 1);
        const auto bot = cellBounds (recCursor - pageStep0(), 0);
        const auto colR = top.getUnion (bot);
        if (ui::theme().oneBit)
        {
            g.setColour (ui::theme().selection);   // no tint: a solid 2px frame
            g.drawRect (colR.expanded (1), 2);
        }
        else
        {
            g.setColour (juce::Colour (0xFFFF3B30).withAlpha (0.14f));
            g.fillRect (colR);
            g.setColour (juce::Colour (0xFFFF3B30).withAlpha (0.8f));
            g.drawRect (colR, 1);
        }
    }

    // Notes — `step` is the LOCAL column index on the current page. The
    // backing data lives at act.steps[step + pageStep0()].
    //
    // `step` deliberately starts NEGATIVE on pages after the first: a note
    // whose length carries it across the 32-step page boundary used to be
    // invisible (and therefore un-clickable, un-erasable and un-resizable) on
    // the page it spills onto, even though playback honoured its full length.
    // The scan origin walks back up to 63 steps (the longest span a 64-step
    // Act can hold) before the page's first step, clamped so it never reads
    // before absolute step 0. Everything that is per-STEP rather than
    // per-NOTE stays guarded by `onPage`, because those off-page origins are
    // only being visited for the notes that reach into this page.
    const int nSteps = colCount();
    const int p0     = pageStep0();
    const int firstOrigin = -juce::jmin (kMaxCols - 1, p0);
    const auto times = stepTimes (act, actLength (act));
    for (int step = firstOrigin; step < nSteps; ++step)
    {
        const auto& s = act.steps[(size_t) (step + p0)];
        const bool onPage = (step >= 0);
        const bool leftOut = onPage && step + p0 < 64 && times.every[(size_t) (step + p0)] == 1;

        if (onPage && (s.muted || leftOut))
        {
            // Subtle muted marker, also on steps that are always skipped
            auto r = juce::Rectangle<int> (labelColumnWidth() + step * cw, gridTop, cw, rc * rh);
            if (ui::theme().oneBit)
                drawOneBitHatch (g, r, ui::theme().shade);
            else
            {
                g.setColour (ui::theme().shade.withAlpha (0.35f));
                g.fillRect (r);
            }
        }

        // (Probability column-tint removed — probability is per-NOTE now,
        // and a column-wide tint was misleading the user.)

        for (const auto& n : s.notes)
        {
            int row = -1;
            switch (act.mode)
            {
                case Mode::Mono:
                case Mode::Poly:
                case Mode::Arp:                              // v2: Arp uses pitch rows
                    row = rowForPitch (act.scale, act.key, n.pitch, baseOctave) - rowScrollOffset;
                    break;
                case Mode::Drum:
                    for (int i = 0; i < (int) act.drum.lanes.size(); ++i)
                        if (act.drum.lanes[(size_t) i].midiNote == n.pitch) row = i;
                    break;
                case Mode::Chord:
                    row = n.pitch;
                    break;
            }
            if (row < 0 || row >= rc) continue;

            // Span covers lengthSteps columns, clipped to the visible page at
            // BOTH ends. Clipping the left end is what makes a note carried
            // over from the previous page render as a continuous bar starting
            // at the page's first column instead of not rendering at all.
            const int noteSpan = juce::jmax (1, n.lengthSteps);
            const int visFrom  = juce::jmax (0, step);
            const int visTo    = juce::jmin (nSteps - 1, step + noteSpan - 1);
            if (visTo < visFrom) continue;   // note ends before this page starts

            int spanSteps = visTo - visFrom + 1;
            auto startRect = cellBounds (visFrom, row);
            auto endRect   = cellBounds (visTo, row);
            auto rect = startRect.getUnion (endRect);
            if (! clip.intersects (rect.expanded (3))) continue;

            // Colour varies by mode; Drum further varies per lane (with
            // per-lane overrides from DrumLane.colourARGB).
            juce::Colour base = noteColourForMode (act, row);

            // Per-step customization tint: any step with a ratchet > 1,
            // P-locks, slide, or chord stab gets shifted towards a
            // complementary hue so the user sees at a glance which steps have
            // been touched. Trig conditions are NOT in this list any more:
            // they have their own labelled strip under the grid, and tinting
            // them too turned every conditioned kick orange instead of red.
            const auto& T = ui::theme();
            bool customised = std::any_of (s.pLocks.begin(), s.pLocks.end(), [] (const PLock& pl)
                                           { return pl.paramID != plock_id::ticks && pl.paramID != plock_id::skip; })
                           || s.chordStab
                           || (! s.notes.empty() && s.notes.front().slide);
            if (customised && T.customHueShift)
            {
                // Shift hue by ~30deg, keep saturation. Reads as "different
                // but related" — cyan becomes teal, yellow becomes chartreuse, etc.
                base = base.withRotatedHue (0.08f).withMultipliedSaturation (1.1f);
            }

            // Gate: the note sounds for its gate's share of ALL the steps it
            // covers (that is what the engine plays), and the pad ends there.
            // Drums are triggers: most drum sounds ignore the note length, so
            // a Drum note is always one full pad. A Mono slide holds until the
            // next note whatever its gate, so it is full too.
            const bool drum  = act.mode == Mode::Drum;
            const int  total = noteRepeats (act.mode, s, n);
            int tailW = 0;
            if (total > 1)
            {
                // Repeats fill the step (more of them on a split step), not
                // the whole length of the note.
                const int cols = juce::jlimit (1, 8, (int) s.ratchetSpan);
                if (step + cols <= visFrom) continue;
                spanSteps = juce::jmin (visTo, step + cols - 1) - visFrom + 1;
                if (step + cols - 1 > visTo) spanSteps = juce::jmin (nSteps - 1, step + cols - 1) - visFrom + 1;
                endRect = cellBounds (visFrom + spanSteps - 1, row);
                rect    = startRect.getUnion (endRect);
            }
            else if (! drum && ! (n.slide && act.mode == Mode::Mono))
            {
                // The end can fall before the last visible column, or before
                // this page altogether.
                // (Each column of an Arp note is a trigger with its own gate.)
                const float gate   = juce::jlimit (0.05f, 1.0f, n.gate);
                const float sounds = act.mode == Mode::Arp ? (float) (noteSpan - 1) + gate : (float) noteSpan * gate;
                if ((float) step + sounds <= (float) visFrom) continue;
                const float silent = (float) (visTo + 1) - ((float) step + sounds);
                if (silent > 0.055f)   // the default gate counts as full
                    tailW = juce::jlimit (0, juce::jmax (0, rect.getWidth() - 4), (int) (silent * (float) cw));
            }
            const bool showGap = tailW > 0 && ui::showNoteGaps();

            // A pad: as tall as the note is loud, one slice per repeat, hollow
            // when it may not play. Past the end of its loop it is a dim
            // outline: it never sounds there (its pitch may still be used).
            const bool past    = step + p0 >= p0 + loopCols (row);
            const bool chosen  = step + p0 == focusStep && (int) (&n - s.notes.data()) == getFocus().noteIdx;
            const bool chancy  = n.probability < 0.995f;
            auto padBox = rect.withTrimmedRight (tailW).toFloat();
            if (T.oneBit)
            {
                const float in = rh >= 26 && cw >= 24 ? 2.0f : rh >= 16 ? 1.0f : 0.0f;
                padBox = padBox.reduced (in, in * 0.5f).withTrimmedBottom (rh >= 16 ? 1.0f : 0.0f);
            }
            ui::PadLook look { past ? (juce::Colour) T.textDim : chosen && T.oneBit ? (juce::Colour) T.selection : base,
                               chancy || past, drum, T.oneBit ? 0.0f : T.noteRadius };
            if (showGap)
            {
                g.setColour (base.withMultipliedAlpha (T.oneBit ? 1.0f : 0.38f));
                g.fillRect (rect.getRight() - tailW, padBox.toNearestInt().getBottom() - 2, tailW - 1, 2);
            }
            ui::drawPads (g, padBox, s, n, total, look);
            if (const auto lit = litCell (row); ! past && ! lit.isEmpty() && lit.intersects (padBox.toNearestInt()))
            {
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (lit);
                g.setColour (T.playheadFill);
                g.fillRect (lit);
                look.colour = T.gridBg;
                ui::drawPads (g, padBox, s, n, total, look);
            }
            if (chosen && ! T.oneBit)
            {
                g.setColour (juce::Colours::white.withAlpha (0.9f));
                g.drawRoundedRectangle (rect.withTrimmedRight (tailW).toFloat().reduced (0.5f), 2.0f, 1.5f);
            }

            // Slide indicator: a small arrow on the right of the note.
            const bool dark = ! chancy && ! past;       // is there a solid pad to draw on?
            if (n.slide && act.mode == Mode::Mono)
            {
                juce::Path arrow;
                const float ax = (float) (rect.getRight() - 10);
                const float ay = padBox.getBottom() - juce::jmin (6.0f, padBox.getHeight() * 0.35f);
                arrow.addTriangle (ax, ay - 3, ax, ay + 3, ax + 5, ay);
                g.setColour (dark ? T.noteInk.withAlpha (0.9f) : base);
                g.fillPath (arrow);
            }

            // Pinned: a pin in the note's lower left, on its first column.
            if (n.pinned && visFrom == juce::jmax (0, step))
            {
                const auto first = startRect.getIntersection (rect.withTrimmedRight (tailW)).toFloat();
                const bool hollow = ! dark;
                const float d = juce::jlimit (4.0f, 7.0f, first.getHeight() * 0.4f);
                const auto dot = juce::Rectangle<float> (d, d).withPosition (first.getX() + 3.0f, first.getBottom() - d - 3.0f);
                g.setColour (hollow ? ui::theme().text : ui::theme().noteInk);
                g.fillEllipse (dot);
            }

            // How likely, inside the hollow pad, when it fits.
            if (chancy && total == 1 && visFrom == juce::jmax (0, step))
            {
                const auto txt = juce::String (juce::roundToInt (n.probability * 100.0f)) + "%";
                const float h  = padBox.getHeight() * (drum ? n.velocity : 0.35f + 0.65f * n.velocity);
                const auto in  = padBox.withTop (padBox.getBottom() - h).toNearestInt().reduced (4, 2);
                const auto& f  = ui::fontToFit (ui::Role::Mono, 13.0f, false, txt, in.getWidth());
                if (in.getHeight() >= 11 && juce::GlyphArrangement::getStringWidthInt (f, txt) <= in.getWidth())
                {
                    const bool lit = litCell (row).intersects (padBox.toNearestInt());
                    g.setColour (lit ? T.gridBg : T.text);
                    g.setFont (f);
                    g.drawText (txt, in, juce::Justification::centred, false);
                }
            }
        }

        // P-lock indicator — a small cyan dot in the bottom-left of the column
        // when ANY P-lock is set on the step. Hover the step for lock details
        // (tooltips would require per-cell Component sub-hitboxes; for now the
        // dot alone is enough to show presence at a glance).
        // Guarded by onPage: an off-page origin is only visited for the notes
        // that spill onto this page, and its own step markers belong on the
        // page it actually lives on.
        if (onPage && std::any_of (s.pLocks.begin(), s.pLocks.end(), [] (const PLock& pl)      // the condition row shows those two
                                   { return pl.paramID != plock_id::ticks && pl.paramID != plock_id::skip; }))
        {
            int cx = labelColumnWidth() + step * cw + 6;
            int cy = gridTop + rc * rh - 10;
            g.setColour (ui::theme().plock);
            g.fillEllipse ((float) cx, (float) cy, 6.0f, 6.0f);
            g.setColour (ui::theme().plockRing);
            g.drawEllipse ((float) cx + 0.5f, (float) cy + 0.5f, 5.0f, 5.0f, 1.0f);
        }

        // Trig conditions are drawn in the condition strip under the grid
        // (see conditionStripArea), not on the cells.
    }

    paintVoiceMarks (g);

    // Polymeter overlay (Drum Acts whose lanes loop over their own length).
    // Cells past a lane's end are dimmed (they never play), the lane's last
    // step gets an end bar in the lane colour, and each such lane gets its
    // own playhead outline. Clip-tested per cell: the 60Hz playhead repaint
    // only covers a narrow column.
    if (act.mode == Mode::Drum && actIsPolymetric (act))
    {
        const int al = actLength (act);
        const int nLanes = juce::jmin (juce::jmin (16, rc), (int) act.drum.lanes.size());
        for (int li = 0; li < nLanes; ++li)
        {
            const int len = laneLength (act, act.drum.lanes[(size_t) li]);
            if (len == al && laneRate (act.drum.lanes[(size_t) li]).isUnity()) continue;
            const int y = gridTop + (rc - 1 - li) * rh;

            for (int c = 0; c < nSteps; ++c)
            {
                const int absStep = c + p0;
                const auto cell = juce::Rectangle<int> (labelColumnWidth() + c * cw, y, cw, rh);
                if (! clip.intersects (cell)) continue;
                if (ui::theme().oneBit) continue;       // the ruling says it
                if (absStep >= len)
                {
                    g.setColour (ui::theme().shade.withAlpha (0.55f));
                    g.fillRect (cell);
                }
                else if (absStep == len - 1 && len != al)
                {
                    g.setColour (drumLaneColourFor (act, li).withAlpha (0.9f));
                    g.fillRect (cell.getRight() - 2, cell.getY() + 1, 2, cell.getHeight() - 2);
                }
            }

            const int lp = lanePlayheadStep[(size_t) li] - p0;
            if (lanePlayheadStep[(size_t) li] >= 0 && lp >= 0 && lp < nSteps)
            {
                if (ui::theme().oneBit) continue;       // lit under its note
                const auto r = cellBounds (lp, li).toFloat().expanded (1.0f);
                const float pr = juce::jmin (2.5f, ui::theme().noteRadius + 0.5f);
                g.setColour (ui::theme().playheadGlow.withAlpha (0.18f));
                g.fillRoundedRectangle (r, pr);
                g.setColour (ui::theme().lanePlayhead.withAlpha (0.95f));
                g.drawRoundedRectangle (r.reduced (0.5f), pr, 1.5f);
            }
        }
    }

    // Where a loop ends before the Act does.
    if (ui::theme().oneBit)
    {
        g.setColour (ui::theme().selection);
        for (int r = 0; r < rc; ++r)
        {
            const int c = loopCols (r);
            if (c > 0 && (act.mode == Mode::Drum && r < (int) act.drum.lanes.size() ? laneLength (act, act.drum.lanes[(size_t) r])
                          : actHasVoices (act) ? rhythmLength (act) : actLength (act)) < actLength (act) && c + p0 < actLength (act) && c < colCount() + 1
                && c + p0 == (act.mode == Mode::Drum && r < (int) act.drum.lanes.size() ? laneLength (act, act.drum.lanes[(size_t) r]) : rhythmLength (act)))
                g.fillRect (labelColumnWidth() + c * cw - 2, gridTop + (rc - 1 - r) * rh + 1, 5, rh - 3);
        }
    }

    // Step numbers, every fourth one bright.
    if (const auto nums = numbersArea(); ! nums.isEmpty() && clip.intersects (nums))
    {
        g.setFont (ui::font (ui::Role::Mono, 14.0f));
        if (said.isNotEmpty())
        {
            // While a note is dragged: what it is now.
            g.setColour (ui::theme().text);
            g.drawText (said, nums.withTrimmedLeft (labelColumnWidth()), juce::Justification::centredLeft, true);
        }
        else for (int c = 0; c < nSteps; ++c)
        {
            const bool on = c % beat == 0;
            if (! on && cw < 20) continue;
            g.setColour (on ? ui::theme().text : ui::theme().textDim);
            g.drawText (juce::String (c + p0 + 1), labelColumnWidth() + c * cw - (cw < 20 ? 10 : 0), nums.getY(), cw + (cw < 20 ? 20 : 0), nums.getHeight(),
                        juce::Justification::centred, false);
        }
    }

    // Lane end handle (hovered or being dragged): a solid bar on the lane's
    // end boundary, plus a length tag while dragging. Drawn for follow-Act
    // lanes too, which have no end bar of their own until they are shortened.
    if (const int hl = laneDragIdx >= 0 ? laneDragIdx : laneHandleHover;
        act.mode == Mode::Drum && hl >= 0
        && hl < juce::jmin (rc, (int) act.drum.lanes.size()))
    {
        const int len   = laneLength (act, act.drum.lanes[(size_t) hl]);
        const int local = len - p0;
        if (local >= 1 && local <= nSteps)
        {
            const int x = labelColumnWidth() + local * cw;
            const int y = gridTop + (rc - 1 - hl) * rh;
            g.setColour (drumLaneColourFor (act, hl).brighter (0.3f));
            g.fillRect (x - 2, y, 4, rh);

            if (laneDragIdx >= 0)
            {
                const auto& tagFont = ui::font (ui::Role::Mono, 12.0f);
                const juce::String txt (len);
                const int tw = 22, th = juce::jmin (14, rh - 2);
                const int tx = (local >= nSteps) ? x - tw - 4 : x + 4;
                const auto tr = juce::Rectangle<int> (tx, y + (rh - th) / 2, tw, th);
                g.setColour (ui::theme().tagBg);
                g.fillRoundedRectangle (tr.toFloat(), ui::theme().cellRadius);
                g.setColour (ui::theme().tagText);
                g.setFont (tagFont);
                g.drawText (txt, tr, juce::Justification::centred);
            }
        }
    }

    if (const auto cs = stripArea(); ! cs.isEmpty() && clip.intersects (cs))
        paintStrip (g);

    // Trig-condition strip. Each column with a condition gets a small pill
    // ("1:4", "50%", "PRE", "!PRE", "ONCE"), coloured by kind, so the
    // pattern's hidden variation is readable at a glance. Click to edit.
    if (const auto strip = conditionStripArea(); ! strip.isEmpty() && clip.intersects (strip))
    {
        const auto& T = ui::theme();
        const auto& stripFont    = ui::font (ui::Role::Mono, 12.0f);
        const auto& stripCapFont = ui::font (ui::Role::Caption, 12.0f);
        g.setColour (T.inset);
        g.fillRect (strip);
        g.setColour (gridLine);
        g.drawLine ((float) strip.getX(), (float) strip.getY() + 0.5f,
                    (float) strip.getRight(), (float) strip.getY() + 0.5f, 1.0f);

        // The label doubles as the Act's chance-lock button (click it):
        // "COND" while rolls are free, "LOCK n" in the lock colour when the
        // Act's chance repeats every n passes.
        g.setFont (stripCapFont);
        if (act.chanceLoop > 0)
        {
            const auto lock = "LOCK " + juce::String (act.chanceLoop);
            g.setFont (ui::fontToFit (ui::Role::Caption, 12.0f, false, lock, labelColumnWidth() - 6));
            g.setColour (kChanceLockColour);
            g.drawText (lock, strip.withWidth (labelColumnWidth() - 4),
                        juce::Justification::centredRight);
        }
        else
        {
            g.setColour (rowLabelColour);
            if (ui::boldLook()) g.drawText ("Cond", strip.withWidth (labelColumnWidth()).withTrimmedLeft (9), juce::Justification::centredLeft);
            else                g.drawText ("COND", strip.withWidth (labelColumnWidth() - 4), juce::Justification::centredRight);
        }

        const bool compact = cw < 26;
        for (int c = 0; c < nSteps; ++c)
        {
            const auto& st = act.steps[(size_t) (c + p0)];
            const int ticks = juce::jmax (1, (int) times.ticks[(size_t) juce::jmin (63, c + p0)]);
            const int every = times.every[(size_t) juce::jmin (63, c + p0)];
            const auto whole = juce::Rectangle<int> (labelColumnWidth() + c * cw, strip.getY(), cw, strip.getHeight());
            if (ticks > 1 || every > 0)
            {
                // A step that lasts longer or is left out: its own text, or a
                // bar along the top when a condition needs the room.
                g.setColour (T.condFirst);
                if (st.trig.type == TrigConditionType::None)
                {
                    const bool roomy = cw >= 38;
                    juce::String t;
                    if (every == 1)      t = roomy ? "skip" : "-";
                    else if (every > 1)  t = (roomy ? "skip " : "-") + juce::String (every);
                    if (ticks > 1 && every != 1) t = (t.isEmpty() ? juce::String() : t + " ") + (roomy && t.isEmpty() ? juce::String (ticks) + " long" : juce::String (ticks) + "L");
                    const bool both = ticks > 1 && every > 1 && cw < 60;
                    if (both) t = juce::String (ticks) + "L";
                    g.setFont (ui::fontToFit (ui::Role::Mono, 12.0f, false, t, cw - 2));
                    g.drawText (t, whole, juce::Justification::centred, false);
                    if (both) g.fillRect (whole.reduced (1, 0).withHeight (2));     // the hover text has the rest
                }
                else
                    g.fillRect (whole.reduced (1, 0).withHeight (2));
            }
            if (st.trig.type == TrigConditionType::None) continue;

            juce::Colour pill;
            switch (st.trig.type)
            {
                case TrigConditionType::Ratio:   pill = T.condRatio;   break;
                case TrigConditionType::Percent: pill = T.condPercent; break;
                case TrigConditionType::Prev:    pill = T.condPrev;    break;
                case TrigConditionType::NotPrev: pill = T.condNotPrev; break;
                case TrigConditionType::Once:    pill = T.condOnce;    break;
                case TrigConditionType::First:
                case TrigConditionType::NotFirst: pill = T.condFirst;  break;
                case TrigConditionType::Fill:     pill = T.condFill;   break;
                case TrigConditionType::NotFill:  pill = T.condNotFill; break;
                case TrigConditionType::Recurrence: pill = T.condRecurrence; break;
                case TrigConditionType::Played:
                case TrigConditionType::NotPlayed:  pill = T.condPrev; break;
                case TrigConditionType::None:    break;
            }

            auto r = juce::Rectangle<int> (labelColumnWidth() + c * cw, strip.getY(),
                                           cw, strip.getHeight()).reduced (1, 2).toFloat();
            // A condition on an empty column does nothing: show it, but faint.
            const bool live = ! st.notes.empty() && ! st.muted;
            g.setColour (pill.withAlpha (live ? 0.9f : 0.3f));
            if (T.condOutlined)
            {
                // Outline + coloured label: the strip reads as annotation,
                // not as a second row of notes.
                g.drawRoundedRectangle (r.reduced (0.5f), T.cellRadius, 1.0f);
            }
            else
            {
                g.fillRoundedRectangle (r, T.cellRadius);
                g.setColour (T.condText);
            }

            // Recurrence draws its cycle as dots (filled = plays) when they
            // fit, which reads faster than any text in a 20-odd px pill.
            if (st.trig.type == TrigConditionType::Recurrence)
            {
                const int len = juce::jlimit (1, kRecurrenceMaxLength, st.trig.ratioM);
                const float pitch = juce::jmin (5.0f, (r.getWidth() - 2.0f) / (float) len);
                if (pitch >= 2.5f)
                {
                    const float d  = juce::jmax (1.5f, pitch - 1.0f);
                    const float x0 = r.getCentreX() - pitch * (float) len * 0.5f + (pitch - d) * 0.5f;
                    const float y0 = r.getCentreY() - d * 0.5f;
                    for (int i = 0; i < len; ++i)
                    {
                        const juce::Rectangle<float> dot (x0 + (float) i * pitch, y0, d, d);
                        if ((st.trig.ratioN >> i) & 1) g.fillEllipse (dot);
                        else                           g.drawEllipse (dot.reduced (0.3f), 0.8f);
                    }
                    continue;
                }
            }
            // The full name if it fits, else the short one, else that smaller.
            const int room = r.toNearestInt().getWidth() - 2;
            auto text = trigConditionLabel (st.trig, compact);
            if (! compact && juce::GlyphArrangement::getStringWidthInt (stripFont, text) > room)
                text = trigConditionLabel (st.trig, true);
            const auto& pillFont = ui::fontToFit (ui::Role::Mono, 12.0f, false, text, room);
            // Not even the small cut fits: the pill alone says "a condition",
            // and hovering spells it out. Half a word would mislead.
            if (juce::GlyphArrangement::getStringWidth (pillFont, text) > (float) room + 2.0f) continue;
            g.setFont (pillFont);
            g.drawText (text, r.toNearestInt(),
                        juce::Justification::centred, false);
        }
    }

    // (The old first-run hint banner lived here. The editor's StartCard now
    // covers empty Acts, with the same "click the grid" advice.)

    // Page-tab strip — shown only when the Act spans more than one page
    // (length > 32). Each tab covers an equal share of the strip width and
    // lights up in the accent colour for the active page.
    // Like the banner above, the strip lives outside the grid proper, so the
    // narrow playhead-column repaint never needs any of this drawn.
    if (pageCount() > 1 && clip.intersects (pageTabsArea()))
    {
        auto strip = pageTabsArea();
        g.setColour (ui::theme().inset);
        g.fillRect (strip);

        int n = pageCount();
        int tabW = strip.getWidth() / juce::jmax (1, n);
        for (int p = 0; p < n; ++p)
        {
            auto tab = juce::Rectangle<int> (strip.getX() + p * tabW,
                                             strip.getY(), tabW, strip.getHeight());
            bool active = (p == currentActPage);
            const auto& T = ui::theme();
            g.setColour (active ? T.controlOn : T.control);
            g.fillRoundedRectangle (tab.reduced (3, 3).toFloat(), T.cellRadius);
            g.setColour (active ? T.controlOnText : T.controlText);
            g.setFont (ui::uiFont (13.0f, active));
            int firstStep = p * kActStepsPerPage + 1;
            int lastStep  = juce::jmin (project.acts[(size_t) currentActIndex].length,
                                        (p + 1) * kActStepsPerPage);
            g.drawText ("Steps " + juce::String (firstStep) + juce::String::fromUTF8 ("\xe2\x80\x93")
                        + juce::String (lastStep),
                        tab, juce::Justification::centred);
        }
    }

    // Selection overlay + chord-assist hover ghost go on top of everything
    // (incl. the playhead).
    paintSelectionOverlay (g);
    if (const auto f = getFocus(); f.step >= p0 && f.step < p0 + nSteps && f.noteIdx < 0 && ! hasSelection())
    {
        g.setColour (ui::theme().selection.withAlpha (0.75f));
        g.drawRect (cellBounds (f.step - p0, 0).getUnion (cellBounds (f.step - p0, rowCount() - 1)), 1);
    }
    paintChordAssistGhost (g);
    paintControllerWindow (g);
    paintMessage (g);
}

void ActGridComponent::paintControllerWindow (juce::Graphics& g)
{
    const auto& w = controllerWindow;
    if (! w.valid || w.act != currentActIndex) return;
    const auto& act = project.acts[(size_t) currentActIndex];
    if ((act.mode == Mode::Drum) != w.drum) return;   // mode just changed: wait for the next update

    // Steps -> this page's columns.
    const int c0 = juce::jmax (0, w.stepBegin - pageStep0());
    const int c1 = juce::jmin (colCount() - 1, w.stepBegin + w.stepCount - 1 - pageStep0());
    if (c1 < c0) return;

    // Window rows -> grid rows. Pitched grid row r shows absolute scale row
    // r + rowScrollOffset + baseOctave * (notes per octave).
    int r0 = w.rowLo, r1 = w.rowLo + w.rowCount - 1;
    if (w.columnsOnly) { r0 = 0; r1 = rowCount() - 1; }
    else if (! w.drum)
    {
        const int shift = rowScrollOffset + baseOctave * scaleDefinition (act.scale).count;
        r0 -= shift;
        r1 -= shift;
    }
    const bool clippedLow = r0 < 0, clippedHigh = r1 > rowCount() - 1;
    r0 = juce::jmax (0, r0);
    r1 = juce::jmin (rowCount() - 1, r1);
    if (r1 < r0) return;

    const auto box = cellBounds (c0, r1).getUnion (cellBounds (c1, r0)).expanded (2).toFloat();
    g.setColour (juce::Colours::white.withAlpha (0.55f));
    const float dash[] = { 5.0f, 3.0f };
    juce::Path outline;
    outline.addRoundedRectangle (box, 3.0f);
    juce::PathStrokeType stroke (1.5f);
    if (clippedLow || clippedHigh)
    {
        juce::Path dashed;
        stroke.createDashedStroke (dashed, outline, dash, 2);   // part of the window is scrolled off-screen
        g.fillPath (dashed);
    }
    else
        g.strokePath (outline, stroke);
}

void ActGridComponent::paintChordAssistGhost (juce::Graphics& g)
{
    // No "here's the chord I'd stamp" preview while the eraser is armed —
    // the click is going to remove, not add, and showing both would lie.
    if (eraserArmed) return;
    if (hoverCol < 0 || hoverRow < 0) return;
    const auto& act = project.acts[(size_t) currentActIndex];
    if (act.mode != Mode::Poly || ! project.chordAssistOn) return;

    const int rc = rowCount();
    const auto offsets = chordAssistRowOffsets();
    if (offsets.empty()) return;
    for (int off : offsets)
    {
        const int r2 = hoverRow + off;
        if (r2 < 0 || r2 >= rc) continue;
        const int p = rawPitchAtRow (r2);
        if (p < 0 || p > 127) continue;

        auto cell = cellBounds (hoverCol, r2).toFloat().reduced (2.0f, 3.0f);
        juce::Path outline;
        outline.addRoundedRectangle (cell, ui::theme().noteRadius);
        juce::Path dashed;
        const float dashes[] = { 3.0f, 3.0f };
        juce::PathStrokeType (1.5f).createDashedStroke (dashed, outline, dashes, 2);
        g.setColour (modePolyColour.withAlpha (off == offsets.front() ? 0.9f : 0.55f));
        g.fillPath (dashed);
    }
}

void ActGridComponent::resized() {}

void ActGridComponent::mouseMove (const juce::MouseEvent& e)
{
    // Hovering the right-edge grab zone of a note -> horizontal resize cursor.
    int col = colAtX (e.x);
    int row = rowAtY (e.y);
    if (col != tipCol || row != tipRow)
    {
        tipCol = col;
        tipRow = row;
        tipSinceMs = juce::Time::getMillisecondCounter();
    }
    // The strip's label shows the value under the mouse.
    if (stripVisible)
    {
        juce::String t;
        if (col >= 0 && stripBody().contains (e.getPosition()))
        {
            const auto& a = project.acts[(size_t) currentActIndex];
            const int abs = col + pageStep0(), tab = getStripTab();
            if (tab == kStripCc) t = stripValueText (tab, a.ccLanes[(size_t) juce::jlimit (0, kNumCcLanes - 1, ccLaneShown)].values[(size_t) abs]);
            else if (tab == (int) NoteParam::Cond) { t = trigConditionLabel (a.steps[(size_t) abs].trig, false); if (t.isEmpty()) t = "Always"; }
            else if (const auto v = noteParamValue (a.steps[(size_t) abs], (NoteParam) tab, stripPitchFilter())) t = stripValueText (tab, *v);
        }
        setStripReadout (t);
    }

    // Chord-assist ghost preview tracks the hovered cell (Poly + assist on).
    {
        const bool assist = project.acts[(size_t) currentActIndex].mode == Mode::Poly
                         && project.chordAssistOn
                         && ! eraserArmed;
        const int hc = assist ? col : -1;
        const int hr = assist ? row : -1;
        if (hc != hoverCol || hr != hoverRow)
        {
            // Repaint only the cells that changed. A bare repaint() here
            // redrew the ENTIRE grid for every cell the pointer crossed, so
            // simply moving the mouse across the grid cost one full paint per
            // column. The dirty region is the union of the cell being left
            // and the cell being entered; with chord assist on the ghost
            // spans several rows above the hovered one, so each affected
            // column is expanded to the grid's full height (the simplest
            // choice that cannot under-cover the ghost).
            const bool ghostSpansColumn = project.chordAssistOn;
            const int  rc               = rowCount();
            juce::Rectangle<int> dirty;

            auto addCell = [this, ghostSpansColumn, rc, &dirty] (int c, int r)
            {
                if (c < 0 || r < 0 || rc <= 0) return;
                const int rr = juce::jlimit (0, rc - 1, r);
                dirty = dirty.getUnion (ghostSpansColumn
                                            ? cellBounds (c, 0).getUnion (cellBounds (c, rc - 1))
                                            : cellBounds (c, rr));
            };

            addCell (hoverCol, hoverRow);
            addCell (hc, hr);

            hoverCol = hc;
            hoverRow = hr;

            // Fall back to a full repaint only when there is nothing to
            // describe (both cells invalid), which cannot actually leave a
            // stale ghost behind.
            if (dirty.isEmpty())
                repaint();
            else
                repaint (dirty.expanded (3, 3));
        }
    }

    // Drum lane end handle: resize cursor + highlight. laneEndHandleAt
    // already declines while the eraser is armed.
    {
        const int h = laneEndHandleAt (e.getPosition());
        if (h != laneHandleHover)
        {
            laneHandleHover = h;
            repaint();
        }
        if (h >= 0)
        {
            setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
            return;
        }
    }

    if (stepEdgeAt (e.getPosition()) >= 0)
    {
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        return;
    }

    // While the eraser is armed the crosshair is the whole point of the
    // feedback — don't let the resize-grab hover swap it out, and don't offer
    // a resize affordance for a gesture that can't resize anything.
    if (eraserArmed)
    {
        setMouseCursor (juce::MouseCursor::CrosshairCursor);
        return;
    }

    // rowAtY CLAMPS to 0..rowCount-1 instead of reporting out-of-range, so
    // `row < 0` alone never catches a pointer sitting on the Arp/Chord banner
    // or the page-tab strip; the covering-note scan below would then run (and
    // show a resize cursor) for a cell the pointer is not actually over. The
    // rect test is the same guard mouseDown and mouseDrag already use.
    if (col < 0 || row < 0 || ! gridArea().contains (e.getPosition()))
    { setMouseCursor (juce::MouseCursor::NormalCursor); return; }

    auto covering = findCoveringNote (col, row);
    if (covering.isValid())
    {
        const auto& act = project.acts[(size_t) currentActIndex];
        const auto& s = act.steps[(size_t) (covering.originStep + pageStep0())];
        if (covering.noteIdx < (int) s.notes.size())
        {
            const auto& n = s.notes[(size_t) covering.noteIdx];
            if (onNoteEnd (e.x, act, n, covering.originStep, row))
            {
                setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
                return;
            }
        }
    }
    setMouseCursor (e.mods.isAltDown() ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
}

void ActGridComponent::setBaseOctave (int newBase)
{
    baseOctave = juce::jlimit (0, 7, newBase);   // MIDI octave range clamp: C0 (0) .. C7 (7)
    repaint();
}

void ActGridComponent::shiftRows (int delta)
{
    // Clamp so the bottom-most visible pitch (row 0 + offset) stays in the
    // MIDI 0..127 range and there's still some musical headroom on top. The
    // visible window is `rowCount()` rows tall; `degreesPerOctave` × 8 ≈ 56
    // is a comfortably wide bound for any scale.
    using namespace gridtheory;
    const auto& act = project.acts[(size_t) currentActIndex];
    int dpo  = scaleDegreesPerOctave (act.scale);
    int low  = -baseOctave * dpo;             // can't push row 0 below MIDI 0
    int high = (8 - baseOctave) * dpo;        // ~MIDI 96-ish ceiling
    rowScrollOffset = juce::jlimit (low, high, rowScrollOffset + delta);
    repaint();
}

void ActGridComponent::scrollToShowNotes()
{
    using namespace gridtheory;
    const auto& act = project.acts[(size_t) currentActIndex];
    if (! (act.mode == Mode::Mono || act.mode == Mode::Poly || act.mode == Mode::Arp)) return;
    int lo = 100000, hi = -100000;
    for (int s = 0; s < juce::jlimit (1, 64, act.length); ++s)
        for (const auto& n : act.steps[(size_t) s].notes)
        {
            const int r = rowForPitch (act.scale, act.key, n.pitch, baseOctave);
            lo = juce::jmin (lo, r);
            hi = juce::jmax (hi, r);
        }
    if (lo > hi) return;
    const int visible = rowCount();
    if (lo >= rowScrollOffset && hi < rowScrollOffset + visible) return;   // already in view
    const int target = (hi - lo + 1 <= visible) ? lo - (visible - (hi - lo + 1)) / 2 : lo;
    shiftRows (target - rowScrollOffset);
}

void ActGridComponent::shiftOctave (int delta)
{
    // Back-compat: an "octave" shift is just N row-shifts where N is the
    // current scale's degrees-per-octave count.
    using namespace gridtheory;
    const auto& act = project.acts[(size_t) currentActIndex];
    shiftRows (delta * scaleDegreesPerOctave (act.scale));
}

void ActGridComponent::mouseExit (const juce::MouseEvent&)
{
    if (hoverCol != -1 || hoverRow != -1 || laneHandleHover != -1)
    {
        hoverCol = hoverRow = -1;
        laneHandleHover = -1;
        repaint();
    }
}

void ActGridComponent::zoomRows (int delta)
{
    const auto mode = project.acts[(size_t) currentActIndex].mode;
    if (mode != Mode::Mono && mode != Mode::Poly && mode != Mode::Arp) return;
    int rows = juce::jlimit (8, 21, project.pitchedVisibleRows - delta * 2);
    if (rows == project.pitchedVisibleRows) return;
    {
        ScopedStateLock sl (stateLock);
        project.pitchedVisibleRows = rows;
    }
    repaint();
    notifyGridChanged();   // persisted pref -> dirty the host state
}

void ActGridComponent::mouseWheelMove (const juce::MouseEvent& e,
                                       const juce::MouseWheelDetails& w)
{
    const auto& act = project.acts[(size_t) currentActIndex];

    // Mono/Poly/Arp v2: scroll the visible row window. Drum/Chord: no-op
    // (those modes show a fixed, scale-independent row set).
    if (act.mode != Mode::Mono && act.mode != Mode::Poly && act.mode != Mode::Arp)
        return;

    // Cmd/Ctrl + wheel = vertical zoom instead of scroll. Reset the shared
    // accumulator when the gesture type flips so zoom residue can't leak
    // into a spurious row-scroll (and vice versa).
    const bool zoomGesture = e.mods.isCommandDown() || e.mods.isCtrlDown();
    if (zoomGesture != lastWheelWasZoom)
    {
        wheelAccumulator = 0.0f;
        lastWheelWasZoom = zoomGesture;
    }
    if (zoomGesture)
    {
        wheelAccumulator += w.deltaY;
        constexpr float kZoomPerUnit = 0.08f;
        while (wheelAccumulator >=  kZoomPerUnit) { zoomRows (+1); wheelAccumulator -= kZoomPerUnit; }
        while (wheelAccumulator <= -kZoomPerUnit) { zoomRows (-1); wheelAccumulator += kZoomPerUnit; }
        return;
    }

    // Trackpads deliver deltaY in small increments (~0.1 per notch). One row
    // per ~0.05 unit feels natural — a flick-scroll covers ~3 rows, while a
    // gentle scroll inches one row at a time.
    wheelAccumulator += w.deltaY;
    constexpr float kRowPerUnit = 0.05f;
    while (wheelAccumulator >=  kRowPerUnit) { shiftRows (+1); wheelAccumulator -= kRowPerUnit; }
    while (wheelAccumulator <= -kRowPerUnit) { shiftRows (-1); wheelAccumulator += kRowPerUnit; }
}

std::vector<int> ActGridComponent::chordAssistRowOffsets() const
{
    // Shared with the Launchpad (ScaleUtil.h) so both stamp the same chord.
    return gridtheory::chordAssistRowOffsets (project.chordAssistVoicing, project.chordAssistInversion,
                                              project.acts[(size_t) currentActIndex].scale);
}

void ActGridComponent::mouseDown (const juce::MouseEvent& e)
{
    if (onPress && onPress (e)) return;

    auto& act = project.acts[(size_t) currentActIndex];

    if (chordStripArea().contains (e.getPosition()))
    {
        int hit = -1;
        const auto chords = chordsIn (project.acts[(size_t) project.chordTrackAct]);
        for (const auto& s : chordSpans (chords)) if (e.x >= s.x0 && e.x < s.x1) hit = s.chord;
        if (onChordStrip) onChordStrip (chords.empty() ? 0 : hit);
        return;
    }

    // Page tabs (only when the Act spans more than one page). Click in the
    // bottom strip flips the visible page.
    if (pageCount() > 1)
    {
        auto tabsR = pageTabsArea();
        if (tabsR.contains (e.getPosition()))
        {
            int n = pageCount();
            int tabW = tabsR.getWidth() / juce::jmax (1, n);
            int p = juce::jlimit (0, n - 1, (e.x - tabsR.getX()) / juce::jmax (1, tabW));
            if (p != currentActPage) { currentActPage = p; repaint(); }
            return;
        }
    }

    // Value strip: tabs pick the value, the label picks the lane, the body
    // draws.
    if (const auto cs = stripArea(); ! cs.isEmpty() && cs.contains (e.getPosition()))
    {
        const int tab = getStripTab();
        if (e.x < labelColumnWidth())
        {
            if (tab == kStripCc)               showCcLaneMenu (e.getScreenPosition());
            else if (act.mode == Mode::Drum)   showStripLaneMenu (e.getScreenPosition());
            return;
        }
        if (e.y < stripBody().getY())
        {
            for (int t = 0; t <= kStripCc; ++t)
                if (stripTabBounds (t).contains (e.getPosition())) setStripTab (t);
            return;
        }
        stripDrawing     = true;
        stripDidSnapshot = false;   // taken by the first change
        stripErasing     = e.mods.isRightButtonDown() || e.mods.isAltDown();
        stripLastCol     = -1;
        if (tab != kStripCc && isToggleParam ((NoteParam) tab))
        {
            const int col = juce::jlimit (0, colCount() - 1, (e.x - labelColumnWidth()) / juce::jmax (1, columnWidth()));
            const auto v  = noteParamValue (act.steps[(size_t) (col + pageStep0())], (NoteParam) tab, stripPitchFilter());
            stripToggleTo = v.has_value() && *v > 0.5f ? 0.0f : 1.0f;
        }
        stripPaintAt (e.getPosition());
        return;
    }

    // Condition strip under the grid: click a column to set its trig
    // condition. Either button, so it reads as a button row, not a lane.
    {
        const auto strip = conditionStripArea();
        if (strip.contains (e.getPosition()))
        {
            if (e.x < labelColumnWidth())
            {
                showChanceMenu (e.getScreenPosition());
                return;
            }
            if (const int edge = e.mods.isRightButtonDown() ? -1 : stepEdgeAt (e.getPosition()); edge >= 0)
            {
                tickDragStep  = edge;
                tickDragX     = e.x;
                tickDragMoved = false;
                tickDragFrom  = stepTimes (act, actLength (act)).ticks[(size_t) edge];
                return;
            }
            const int col = colAtX (e.x);
            if (col >= 0)
                showConditionMenu (col + pageStep0(), e.getScreenPosition());
            return;
        }
    }

    // Drum-mode: right-click on the lane label area opens the lane editor
    // (rename + MIDI note). Detect before colAtX(), which rejects x in the
    // label region.
    if (act.mode == Mode::Drum && e.mods.isRightButtonDown() && e.x < labelColumnWidth())
    {
        int r = rowAtY (e.y);
        if (r >= 0 && r < (int) act.drum.lanes.size())
        {
            showDrumLaneMenu (r, e.getScreenPosition());
            return;
        }
    }

    // Arp: a click on a note's name puts that key in the arpeggio or takes it
    // out, and leaves the rhythm alone.
    if (act.mode == Mode::Arp && ! e.mods.isPopupMenu() && e.x < labelColumnWidth() && gridArea().contains (e.getPosition()))
    {
        const int p = rawPitchAtRow (rowAtY (e.y));
        auto work = std::make_unique<Act>();
        work->mode = act.mode; work->arp = act.arp; work->steps = act.steps;
        if (toggleArpKey (*work, p))
        {
            if (onBeginEdit) onBeginEdit();
            {
                ScopedStateLock sl (stateLock);
                auto& a = project.acts[(size_t) currentActIndex];
                std::swap (a.arp, work->arp);
                std::swap (a.steps, work->steps);
            }
            if (isArpKey (project.acts[(size_t) currentActIndex], p)) fireAudition (juce::jlimit (1, 16, act.midiChannel), p, 0.8f);
            repaint();
            notifyGridChanged();
        }
        else flash ("The arp needs at least one key");
        return;
    }

    // Shift-click on a drum's name: its mute changes on the next bar.
    if (act.mode == Mode::Drum && e.mods.isShiftDown() && ! e.mods.isPopupMenu()
        && e.x < labelColumnWidth() && gridArea().contains (e.getPosition()))
    {
        const int r = rowAtY (e.y);
        if (r >= 0 && r < (int) act.drum.lanes.size() && onQueueMute) onQueueMute (r);
        return;
    }

    // Drum lane end handle: grab it to drag the lane's loop length. Checked
    // before colAtX, which rejects the grid's right edge where a full-length
    // lane's handle sits on the last page.
    if (! e.mods.isRightButtonDown() && ! e.mods.isCommandDown())
    {
        const int li = laneEndHandleAt (e.getPosition());
        if (li >= 0)
        {
            if (hasSelection())
                clearSelection();
            laneDragIdx         = li;
            laneDragDidSnapshot = false;
            repaint();
            return;
        }
    }

    int col = colAtX (e.x);
    int row = rowAtY (e.y);
    if (col < 0 || row < 0) return;

    // Cmd+click starts a marquee step selection (Cmd+drag extends it).
    // Command is reserved for view gestures elsewhere (Cmd+wheel = zoom),
    // so it's free on plain clicks.
    if (e.mods.isCommandDown() && ! e.mods.isRightButtonDown())
    {
        selAnchorCol = col + pageStep0();
        selBegin = selEnd = selAnchorCol;
        selDragging = true;
        repaint();
        return;
    }

    // Shift+click: inspect the note under the cursor (or the bare step)
    // without changing anything.
    if (e.mods.isShiftDown() && ! e.mods.isRightButtonDown())
    {
        const auto c = findCoveringNote (col, row);
        if (c.isValid()) setFocus (c.originStep + pageStep0(), c.noteIdx);
        else             setFocus (col + pageStep0(), -1);
        return;
    }

    // Right-click: context menu — anchored at the click point so it pops under the cursor.
    // If the click is on an existing note, we open a NOTE-level menu (probability,
    // slide, length, clear). Otherwise we fall back to the STEP-level menu.
    if (e.mods.isRightButtonDown())
    {
        // Inside an active selection the selection menu takes over — step /
        // note menus are still reachable by right-clicking outside it.
        const int absStep = col + pageStep0();
        if (hasSelection() && absStep >= selBegin && absStep <= selEnd)
        {
            showSelectionMenu (e.getScreenPosition(), absStep);
            return;
        }

        auto screenPos = e.getScreenPosition();
        juce::Rectangle<int> anchor (screenPos.x, screenPos.y, 1, 1);

        auto covering = findCoveringNote (col, row);
        if (covering.isValid()) setFocus (covering.originStep + pageStep0(), covering.noteIdx);
        else                    setFocus (col + pageStep0(), -1);
        if (covering.isValid())
        {
            // Convert to GLOBAL act-step here so the lambdas below (which
            // capture by value) don't depend on currentActPage at fire time.
            int originStep = covering.originStep + pageStep0();
            int noteIdx    = covering.noteIdx;
            auto noteSnapshot = (noteIdx < (int) act.steps[(size_t) originStep].notes.size())
                              ? act.steps[(size_t) originStep].notes[(size_t) noteIdx] : Note{};

            // Helper to mutate the captured note safely under lock.
            auto editNote = [this, originStep, noteIdx] (auto fn)
            {
                if (onBeginEdit) onBeginEdit();
                { ScopedStateLock sl (stateLock);
                  auto& a = project.acts[(size_t) currentActIndex];
                  if (noteIdx < (int) a.steps[(size_t) originStep].notes.size())
                      fn (a.steps[(size_t) originStep].notes[(size_t) noteIdx]); }
                repaint(); notifyGridChanged();
            };

            juce::PopupMenu menu;
            menu.addSectionHeader ("Note");

            // --- Probability (every mode) -----------------------------------
            {
                juce::PopupMenu probSub;
                float cur = noteSnapshot.probability;
                probSub.addItem ("Always (100%)", true,
                                 std::abs (cur - 1.0f) < 0.01f,
                    [editNote] { editNote ([] (Note& nn) { nn.probability = 1.0f; }); });
                for (int p : { 90, 75, 66, 50, 33, 25, 10 })
                {
                    float v = p / 100.0f;
                    probSub.addItem (juce::String (p) + "%", true,
                                     std::abs (cur - v) < 0.01f,
                        [editNote, v] { editNote ([v] (Note& nn) { nn.probability = v; }); });
                }
                menu.addSubMenu ("Probability", probSub);
            }

            // --- Conditional (every mode; belongs to the step) --------------
            gridtheory::addTrigConditionSubmenu (menu, act.steps[(size_t) originStep].trig,
                [edit = stepEditor (originStep)] (TrigCondition tc) { edit ([tc] (GridStep& s) { s.trig = tc; }); },
                &act, false);
            gridtheory::addChordSubmenu (menu, act, originStep, noteSnapshot.pitch, stepEditor (originStep));

            // --- Velocity (every mode) --------------------------------------
            {
                juce::PopupMenu velSub;
                struct VE { int pct; const char* label; };
                static constexpr VE vs[] = {
                    { 100, "100%" }, { 80, "80%" }, { 60, "60%" },
                    {  40, "40%"  }, { 20, "20%" }
                };
                for (const auto& e : vs)
                {
                    float v = e.pct / 100.0f;
                    velSub.addItem (e.label, true,
                                    std::abs (noteSnapshot.velocity - v) < 0.05f,
                        [editNote, v] { editNote ([v] (Note& nn) { nn.velocity = v; }); });
                }
                menu.addSubMenu ("Velocity", velSub);
            }

            // --- Length (pitched modes — Drum is always 1 step) -------------
            if (act.mode != Mode::Drum)
            {
                juce::PopupMenu lenSub;
                for (int n : { 1, 2, 3, 4, 6, 8, 12, 16 })
                {
                    lenSub.addItem (juce::String (n) + (n == 1 ? " step" : " steps"),
                                    true, noteSnapshot.lengthSteps == n,
                        [editNote, n] { editNote ([n] (Note& nn) { nn.lengthSteps = n; }); });
                }
                menu.addSubMenu ("Length", lenSub);
            }

            // --- Slide (Mono only) ------------------------------------------
            if (act.mode == Mode::Mono)
            {
                menu.addItem ("Slide (legato to next)", true, noteSnapshot.slide,
                    [editNote] { editNote ([] (Note& nn) { nn.slide = ! nn.slide; }); });
            }

            // --- Chord-mode per-note overrides ------------------------------
            if (act.mode == Mode::Chord)
            {
                juce::PopupMenu vcSub;
                struct VC { int v; const char* label; };
                static constexpr VC vcs[] = {
                    { -1, "(inherit Act voicing)" },
                    {  (int) ChordVoicing::Triad,      "Triad"  },
                    {  (int) ChordVoicing::Seventh,    "7th"    },
                    {  (int) ChordVoicing::Ninth,      "9th"    },
                    {  (int) ChordVoicing::Eleventh,   "11th"   },
                    {  (int) ChordVoicing::Thirteenth, "13th"   },
                    {  (int) ChordVoicing::Sus2,       "Sus2"   },
                    {  (int) ChordVoicing::Sus4,       "Sus4"   },
                };
                for (const auto& e : vcs)
                {
                    vcSub.addItem (e.label, true,
                                   noteSnapshot.chordVoicingOverride == e.v,
                        [editNote, v = e.v] { editNote ([v] (Note& nn) {
                            nn.chordVoicingOverride = v; }); });
                }
                menu.addSubMenu ("Voicing (this note)", vcSub);

                juce::PopupMenu octSub;
                octSub.addItem ("(inherit Act octave)", true,
                                noteSnapshot.chordOctaveOverride == -99,
                    [editNote] { editNote ([] (Note& nn) {
                        nn.chordOctaveOverride = -99; }); });
                for (int o = 1; o <= 7; ++o)
                {
                    octSub.addItem ("Octave " + juce::String (o), true,
                                    noteSnapshot.chordOctaveOverride == o,
                        [editNote, o] { editNote ([o] (Note& nn) {
                            nn.chordOctaveOverride = o; }); });
                }
                menu.addSubMenu ("Octave (this note)", octSub);
            }

            if (act.mode != Mode::Chord)
                menu.addItem ("Pin: Generate and the random tools leave it alone", true, noteSnapshot.pinned,
                    [editNote] { editNote ([] (Note& nn) { nn.pinned = ! nn.pinned; }); });

            menu.addSeparator();
            menu.addItem (juce::String::fromUTF8 ("More for this step\xe2\x80\xa6"),
                [safe = juce::Component::SafePointer<ActGridComponent> (this), actIdx = currentActIndex,
                 originStep, pitch = noteSnapshot.pitch, anchor] {
                    if (safe != nullptr && safe->currentActIndex == actIdx)
                        gridtheory::showStepMenu (safe, safe->project.acts[(size_t) actIdx], originStep, pitch,
                                                  safe->stepEditor (originStep), anchor);
                });
            menu.addItem ("Inspect (every setting)", [safe = juce::Component::SafePointer<ActGridComponent> (this)]
            {
                if (safe != nullptr && safe->onInspect) safe->onInspect();
            });
            menu.addSeparator();
            menu.addItem ("Delete note",
                [this, originStep, noteIdx] {
                    if (onBeginEdit) onBeginEdit();
                    { ScopedStateLock sl (stateLock);
                      auto& a = project.acts[(size_t) currentActIndex];
                      if (noteIdx < (int) a.steps[(size_t) originStep].notes.size())
                          a.steps[(size_t) originStep].notes.erase (
                              a.steps[(size_t) originStep].notes.begin() + noteIdx); }
                    repaint(); notifyGridChanged();
                });

            menu.showMenuAsync (juce::PopupMenu::Options()
                                  .withTargetComponent (this)
                                  .withTargetScreenArea (anchor));
            return;
        }

        gridtheory::showStepMenu (this, act, absStep, -1, stepEditor (absStep), anchor,
                                  act.mode == Mode::Mono || act.mode == Mode::Poly ? rawPitchAtRow (row) : -1);
        return;
    }

    // --- Eraser --------------------------------------------------------------
    // Placed after the right-click menus (which stay available while armed)
    // but before every path that could add or edit a note: while the eraser is
    // on, a left-drag only ever removes. It also comes before the
    // selection-dismissal branch below, because that branch returns early —
    // going through it first would eat the entire first rub after a marquee.
    // Option does the same without arming anything (Logic keeps the E key to
    // itself). Not on a note's end: there Option means "free of the grid".
    auto grabsEnd = [&]
    {
        const auto c = findCoveringNote (col, row);
        return c.isValid() && onNoteEnd (e.x, act, act.steps[(size_t) (c.originStep + pageStep0())].notes[(size_t) c.noteIdx], c.originStep, row);
    };
    if ((eraserArmed || (e.mods.isAltDown() && ! grabsEnd())) && ! e.mods.isRightButtonDown())
    {
        if (hasSelection())
            clearSelection();

        // Same rect guard mouseDrag uses, and for the same reason: rowAtY
        // CLAMPS instead of reporting out-of-range, so without this a click on
        // the Arp/Chord banner above the grid would resolve to the top row and
        // silently rub out a note the user never aimed at.
        if (! gridArea().contains (e.getPosition()))
            return;

        eraseGestureActive = true;
        eraseDidSnapshot   = false;
        eraseAt (col, row);
        return;
    }

    // A plain click while a selection is active just dismisses it — placing
    // a note on the same click would make deselection destructive.
    if (hasSelection())
    {
        clearSelection();
        return;
    }

    // --- Right-edge resize grab ---------------------------------------------
    // If the click lands within the rightmost ~5px of a note (on any cell the
    // note covers), start a length-resize drag instead of placing a new note.
    auto covering = findCoveringNote (col, row);
    const bool selects = ui::clickSelects();
    dragNeedsSnapshot = clickRemoves = false;
    if (! gridArea().contains (e.getPosition())) return;   // rowAtY clamps

    // Double-click deletes, wherever on the note it lands. Not when the first
    // click is what put the note there: that is one eager click, not two.
    if (selects && covering.isValid() && e.getNumberOfClicks() == 2)
    {
        const int  abs   = covering.originStep + pageStep0();
        const auto pitch = act.steps[(size_t) abs].notes[(size_t) covering.noteIdx].pitch;
        if (placedStep != abs || placedPitch != pitch)
        {
            if (onBeginEdit) onBeginEdit();
            {
                ScopedStateLock sl (stateLock);
                auto& notes = act.steps[(size_t) abs].notes;
                // Chord assist stamps a chord in one click, so it goes in one.
                if (act.mode == Mode::Poly && project.chordAssistOn) notes.clear();
                else if (covering.noteIdx < (int) notes.size())      notes.erase (notes.begin() + covering.noteIdx);
            }
            clearFocus();
            notifyGridChanged();
            return;
        }
    }
    if (e.getNumberOfClicks() < 2) placedStep = placedPitch = -1;

    if (covering.isValid())
    {
        const auto& s = act.steps[(size_t) (covering.originStep + pageStep0())];
        const auto& n = s.notes[(size_t) covering.noteIdx];
        int span = juce::jlimit (1, colCount() - covering.originStep, juce::jmax (1, n.lengthSteps));
        if (onNoteEnd (e.x, act, n, covering.originStep, row))
        {
            // Begin resize drag — grabbed the right edge of an existing note.
            dragStep              = covering.originStep;
            dragNoteIdx           = covering.noteIdx;
            dragMode              = DragMode::Resize;
            dragStartLengthSteps  = span;
            dragStartPos          = e.getPosition();
            dragNeedsSnapshot     = true;
            clickRemoves          = ! selects;
            if (selects) setFocus (covering.originStep + pageStep0(), covering.noteIdx);
            return;
        }
        // Pick the note up. A drag changes it; a press that goes nowhere
        // removes it on release (or only selects it, see ui::clickSelects).
        {
            dragStep          = covering.originStep;
            dragNoteIdx       = covering.noteIdx;
            dragMode          = DragMode::Grabbed;
            dragWas           = s;
            dragPitch         = n.pitch;
            dragStartPos      = e.getPosition();
            dragNeedsSnapshot = true;
            clickRemoves      = ! selects;
            if (! selects) return;
            const int   ch = juce::jlimit (1, 16, act.midiChannel), pitch = n.pitch;
            const float v  = n.velocity;
            setFocus (covering.originStep + pageStep0(), covering.noteIdx);
            if (act.mode != Mode::Chord) fireAudition (ch, pitch, v);
            return;
        }
    }

    // Chord assist on a step that already holds the whole chord (an inversion
    // leaves the clicked row itself empty): select the step, don't clear it.
    if (selects && act.mode == Mode::Poly && project.chordAssistOn)
    {
        bool adds = false;
        for (int off : chordAssistRowOffsets())
        {
            const int p = rawPitchAtRow (row + off);
            adds = adds || (p >= 0 && p <= 127 && findNoteAtRow (act.steps[(size_t) (col + pageStep0())], row + off) < 0);
        }
        if (! adds) { setFocus (col + pageStep0(), -1); return; }
    }

    int targetPitch = pitchAtRow (row);
    bool justRemoved = false;

    if (onBeginEdit) onBeginEdit();    // snapshot for undo BEFORE we touch state.
    project.hasInteracted = true;      // first click suppresses the onboarding hint.

    // Everything that mutates project state happens inside the block below and
    // nothing else. The repaint / notify calls used to sit INSIDE it: the
    // covering-note removal path returned while still holding the lock, so
    // onGridChanged() (which reaches AudioProcessor::updateHostDisplay(), a
    // host callback of unbounded duration) ran with the spinlock held while
    // the audio thread busy-waits on that same lock every block. Nothing
    // below the block holds a reference obtained under it; removedCovering is
    // a plain bool copied out before the scope closes.
    bool removedCovering = false;
    bool placedFocus     = false;

    {
        ScopedStateLock sl (stateLock);
        auto& step = act.steps[(size_t) (col + pageStep0())];

        // If the click lands on a cell covered by a prior note's extension
        // (same row), don't create a new note — just remove the covering note
        // (so clicking a note anywhere along its span removes it).
        if (covering.isValid() && covering.originStep != col)
        {
            auto& origin = act.steps[(size_t) (covering.originStep + pageStep0())];
            if (covering.noteIdx < (int) origin.notes.size())
                origin.notes.erase (origin.notes.begin() + covering.noteIdx);
            justRemoved     = true;     // don't audition below.
            removedCovering = true;     // handled; the notify happens after the lock closes.
        }
        else
        {
            int existing = findNoteAtRow (step, row);

            if (existing >= 0)
            {
                // Re-click a note at its origin to remove it. With chord assist
                // on, the whole stamped stack goes at once (per-note removal is
                // still available via right-click > Delete note). Record a hint
                // for the audition block below so erase clicks stay silent.
                if (act.mode == Mode::Poly && project.chordAssistOn)
                    step.notes.clear();
                else
                    step.notes.erase (step.notes.begin() + existing);
                justRemoved = true;
            }
            else
            {
                // Placement rules:
                //   Mono — always replaces (only one note per step)
                //   Poly / Chord — additive; new note stacks on existing notes
                //   Drum / Arp — additive; each click toggles a lane/index
                //
                // Adjacent clicks always create SEPARATE retriggered notes — no
                // auto-extension. For a sustained note the user drags the right
                // edge or uses the right-click "Note length" submenu.
                if (act.mode == Mode::Mono)
                    step.notes.clear();

                bool placedAny = false;
                if (act.mode == Mode::Poly && project.chordAssistOn)
                {
                    // Chord assist: stamp the whole diatonic stack as REAL notes.
                    // Each tone is an ordinary Poly note afterwards — drag its
                    // velocity, resize it, delete one, whatever.
                    for (int off : chordAssistRowOffsets())
                    {
                        // Range-check on the UNCLAMPED semitone — pitchAtRow
                        // clamps to 0..127, which would stamp a bogus rail note
                        // instead of skipping tones that overflow the top.
                        const int p = rawPitchAtRow (row + off);
                        if (p < 0 || p > 127) continue;
                        if (findNoteAtRow (step, row + off) >= 0) continue;   // no dupes
                        Note cn;
                        cn.pitch       = p;
                        cn.velocity    = 0.8f;
                        cn.gate        = 0.95f;
                        cn.lengthSteps = 1;
                        step.notes.push_back (cn);
                        placedAny = true;
                    }

                    // Nothing to add — every tone was already stamped (or out of
                    // range). Treat the click as removal instead: with inversion
                    // on, the clicked root row itself holds no note, so the
                    // "re-click to clear" path above never fires. This keeps
                    // click-again-to-clear working for every voicing/inversion.
                    if (! placedAny && ! step.notes.empty())
                    {
                        step.notes.clear();
                        justRemoved = true;
                    }
                }
                else
                {
                    Note n;
                    n.pitch = targetPitch;
                    n.velocity = 0.8f;
                    n.gate = 0.95f;         // default to full-length gate
                    n.lengthSteps = 1;
                    step.notes.push_back (n);
                    placedAny = true;
                }

                // Prepare drag state. Start Undetermined — the first mouseDrag
                // direction (horizontal vs vertical) resolves this into Resize
                // or VelGate. Lets a single gesture both PLACE and EXTEND.
                // Only arm when THIS click actually added a note — with chord
                // assist the stamp loop can add nothing, and back() would then
                // be an unrelated pre-existing note.
                if (placedAny && ! step.notes.empty())
                {
                    const auto& placed   = step.notes.back();
                    dragStep             = col;
                    dragNoteIdx          = (int) step.notes.size() - 1;
                    dragMode             = DragMode::Undetermined;
                    dragWas              = step;
                    dragPitch            = placed.pitch;
                    dragStartLengthSteps = 1;
                    dragStartPos         = e.getPosition();
                    focusStep    = col + pageStep0();
                    focusNoteIdx = dragNoteIdx;
                    focusPitch   = placed.pitch;
                    placedFocus  = true;
                    placedStep   = focusStep;
                    placedPitch  = focusPitch;
                }
            }
        }
    }

    if (placedFocus) notifyFocus();

    if (removedCovering)
    {
        repaint();
        notifyGridChanged();
        if (onFocusChanged) onFocusChanged();
        return;
    }

    // Audition — only on placement, never on removal (erase clicks stay silent).
    if (onPreviewNote && ! justRemoved)
    {
        int chan = juce::jlimit (1, 16, act.midiChannel);
        if (act.mode == Mode::Poly && project.chordAssistOn)
        {
            for (int off : chordAssistRowOffsets())
            {
                const int p = rawPitchAtRow (row + off);
                if (p >= 0 && p <= 127)
                    fireAudition (chan, p, 0.8f);
            }
        }
        else
            fireAudition (chan, targetPitch, 0.8f);
    }

    repaint();
    notifyGridChanged();
}

void ActGridComponent::mouseDrag (const juce::MouseEvent& e)
{
    if (stripDrawing) { stripPaintAt (e.getPosition()); return; }

    if (tickDragStep >= 0)
    {
        if (std::abs (e.x - tickDragX) < 4 && ! tickDragMoved) return;
        const int ticks = juce::jlimit (1, 8, tickDragFrom + juce::roundToInt ((e.x - tickDragX) / (float) juce::jmax (1, columnWidth())));
        auto step = project.acts[(size_t) currentActIndex].steps[(size_t) tickDragStep];
        auto& locks = step.pLocks;
        const auto it = std::find_if (locks.begin(), locks.end(), [] (const PLock& pl) { return pl.paramID == plock_id::ticks; });
        const int now = it == locks.end() ? 1 : juce::roundToInt (it->value);
        if (now == ticks) return;
        if (ticks == 1)               locks.erase (it);
        else if (it == locks.end())   locks.push_back ({ plock_id::ticks, (float) ticks });
        else                          it->value = (float) ticks;
        if (! tickDragMoved && onBeginEdit) onBeginEdit();
        tickDragMoved = true;
        {
            ScopedStateLock sl (stateLock);
            std::swap (project.acts[(size_t) currentActIndex].steps[(size_t) tickDragStep], step);
        }
        repaint();
        notifyGridChanged();
        return;
    }

    // Lane end-bar drag: sets the lane's loop length. The undo snapshot is
    // taken lazily on the first real change (outside the lock, as always), so
    // a click on the handle that moves nothing pushes nothing.
    if (laneDragIdx >= 0)
    {
        using namespace gridtheory;
        const auto& act = project.acts[(size_t) currentActIndex];
        if (act.mode != Mode::Drum || laneDragIdx >= (int) act.drum.lanes.size())
        {
            laneDragIdx = -1;
            return;
        }
        const int al     = actLength (act);
        const int newLen = laneLengthForX (e.x);
        const int stored = newLen >= al ? 0 : newLen;
        if (stored != act.drum.lanes[(size_t) laneDragIdx].length)
        {
            if (! laneDragDidSnapshot)
            {
                if (onBeginEdit) onBeginEdit();
                laneDragDidSnapshot = true;
            }
            {
                ScopedStateLock sl (stateLock);
                auto& a = project.acts[(size_t) currentActIndex];
                if (laneDragIdx < (int) a.drum.lanes.size())
                    a.drum.lanes[(size_t) laneDragIdx].length = stored;
            }
            repaint();
            notifyGridChanged();
        }
        return;
    }

    // Eraser rub — first, so nothing else can claim the drag. Note this reads
    // the CURRENT cell each event rather than interpolating: at 60Hz a normal
    // hand movement lands in every column it passes through, and skipping a
    // cell is far less annoying than erasing one the cursor jumped over.
    if (eraseGestureActive)
    {
        // rowAtY CLAMPS to 0..rowCount-1 rather than reporting out-of-range,
        // so a `row >= 0` test is vacuous — without the rect check, dragging
        // above or below the grid would keep rubbing out notes on the top or
        // bottom row off-screen. colAtX does return -1 past either edge.
        if (gridArea().contains (e.getPosition()))
        {
            const int col = colAtX (e.x);
            const int row = rowAtY (e.y);
            if (col >= 0 && row >= 0)
                eraseAt (col, row);
        }
        return;
    }

    // Marquee selection in progress — extend the column range. Compute the
    // column directly (colAtX returns -1 past either edge; a drag should
    // clamp to the nearest column instead).
    if (selDragging)
    {
        auto area = gridArea().withTrimmedLeft (labelColumnWidth());
        const int cw  = juce::jmax (1, area.getWidth() / juce::jmax (1, colCount()));
        const int col = juce::jlimit (0, colCount() - 1,
                                      (e.x - labelColumnWidth()) / cw);
        const int absStep = col + pageStep0();
        const int a = juce::jmin (selAnchorCol, absStep);
        const int b = juce::jmax (selAnchorCol, absStep);
        if (a != selBegin || b != selEnd)
        {
            selBegin = a;
            selEnd   = b;
            repaint();
        }
        return;
    }

    // dragNoteIdx, not dragStep, is the "a drag is in flight" sentinel now:
    // dragStep is a page-LOCAL origin and is legitimately NEGATIVE when the
    // grabbed note started on an earlier page, so the old dragStep < 0 test
    // would have abandoned exactly the drags cross-page notes need.
    if (dragNoteIdx < 0) return;

    // The backing step is addressed absolutely; guard it rather than trusting
    // that nothing moved the page under a live gesture.
    const int absDragStep = dragStep + pageStep0();
    if (absDragStep < 0 || absDragStep >= kMaxCols) return;

    // A grabbed note only changes once the mouse has clearly moved, and only
    // then is there something to undo. The snapshot takes the state lock
    // itself, so it cannot wait until inside it.
    if (dragMode == DragMode::Grabbed)
    {
        const int dx = std::abs (e.x - dragStartPos.x), dy = std::abs (e.y - dragStartPos.y);
        if (dy < 5 || dy < dx) return;
        dragMode     = DragMode::Value;
        dragStartPos = e.getPosition();
    }
    if (dragNeedsSnapshot)
    {
        if (dragMode == DragMode::Resize && std::abs (e.x - dragStartPos.x) < 3) return;
        if (onBeginEdit) onBeginEdit();
        dragNeedsSnapshot = false;
        if (clickRemoves) { clickRemoves = false; setFocus (absDragStep, dragNoteIdx); }
    }

    // The lock is scoped to the mutations and nothing else. It used to be
    // function-scoped and stayed held across repaint() and onGridChanged();
    // onGridChanged reaches AudioProcessor::updateHostDisplay(), a host
    // callback of unbounded duration, while the audio thread busy-waits on
    // this same spinlock every block. Only a plain bool crosses the scope
    // boundary, so no reference into the project outlives the lock.
    bool changed = false;
    int  heard   = -1;
    juce::String saying;

    {
        ScopedStateLock sl (stateLock);
        auto& act  = project.acts[(size_t) currentActIndex];
        auto& step = act.steps[(size_t) absDragStep];
        if (dragNoteIdx >= (int) step.notes.size()) return;
        auto& note = step.notes[(size_t) dragNoteIdx];

        // Resolve an Undetermined drag (set at note-place time) based on the
        // first meaningful movement direction.
        if (dragMode == DragMode::Undetermined)
        {
            int dx = std::abs (e.x - dragStartPos.x);
            int dy = std::abs (e.y - dragStartPos.y);
            constexpr int kHysteresis = 4;   // require at least a few pixels to commit
            if (dx < kHysteresis && dy < kHysteresis) return;
            dragMode = (dx > dy) ? DragMode::Resize : DragMode::Value;
        }

        if (dragMode == DragMode::Resize)
        {
            // Resize by grid column. Compute which column the mouse is now over
            // and snap lengthSteps so the note ends at that column. While we're
            // extending, remove any pre-existing same-row notes inside the new
            // span so they don't double-trigger.
            const float endedAt = (float) juce::jmax (1, note.lengthSteps) * juce::jlimit (0.05f, 1.0f, note.gate);
            int colNow = colAtX (e.x);
            if (colNow < dragStep) colNow = dragStep;    // never shrink past origin
            const int maxCol = colCount() - 1;
            if (colNow > maxCol)   colNow = maxCol;
            // Clamped against the absolute end of the Act as well as the page:
            // a note grabbed on an earlier page has a negative dragStep, and
            // the page-only clamp would then allow a length running past the
            // Act's last step.
            int newLen = juce::jlimit (1,
                                       juce::jmin (colCount() - dragStep, kMaxCols - absDragStep),
                                       colNow - dragStep + 1);
            const int oldLen = juce::jmax (1, note.lengthSteps);
            float newGate = note.gate;
            const int  parts = endSnapParts (act, note);
            const bool free  = e.mods.isAltDown();
            if (parts > 1 || (free && endsWhereDrawn (act, note)))
            {
                // Lines inside steps: the note ends on the nearest line, or
                // exactly under the mouse with Alt held. A whole number of
                // steps stops just short, like a freshly placed note.
                const int   maxLen = juce::jmin (colCount() - dragStep, kMaxCols - absDragStep);
                const float x      = (float) (e.x - labelColumnWidth()) / (float) columnWidth() - (float) dragStep;
                float ends = juce::jlimit (free ? 0.05f : 1.0f / (float) parts, (float) maxLen,
                                           free ? x : std::round (x * (float) parts) / (float) parts);
                newLen = juce::jlimit (1, maxLen, (int) std::ceil (ends - 1.0e-3f));
                if (ends > (float) newLen - 0.05f) ends = (float) newLen - 0.05f;
                newGate = juce::jlimit (0.05f, 1.0f, ends / (float) newLen);
            }
            else if (newLen != oldLen && endsWhereDrawn (act, note))
            {
                // Whole steps: keep the note's end where it was inside its
                // last step, so it ends in the step it was dragged to.
                const float inLast = juce::jlimit (0.05f, 1.0f, endedAt - std::ceil (endedAt - 1.0e-3f) + 1.0f);
                newGate = ((float) (newLen - 1) + inLast) / (float) newLen;
            }
            if (newLen != oldLen || std::abs (newGate - note.gate) > 1.0e-4f)
            {
                note.lengthSteps = newLen;
                note.gate        = newGate;

                // Sweep notes in the resized region: any same-row note from
                // dragStep+1..dragStep+newLen-1 gets removed so the resized
                // note replaces them rather than playing alongside.
                int dragRow = -1;
                switch (act.mode)
                {
                    case Mode::Mono:
                    case Mode::Poly:
                    case Mode::Arp:                              // v2 path
                        dragRow = rowForPitch (act.scale, act.key, note.pitch, baseOctave);
                        break;
                    case Mode::Drum:
                        for (int i = 0; i < (int) act.drum.lanes.size(); ++i)
                            if (act.drum.lanes[(size_t) i].midiNote == note.pitch) dragRow = i;
                        break;
                    case Mode::Chord:
                        dragRow = note.pitch;
                        break;
                }
                for (int s = dragStep + 1; s < dragStep + newLen && s < colCount(); ++s)
                {
                    auto& other = act.steps[(size_t) (s + pageStep0())];
                    for (auto it = other.notes.begin(); it != other.notes.end(); )
                    {
                        int otherRow = -1;
                        switch (act.mode)
                        {
                            case Mode::Mono:
                            case Mode::Poly:
                            case Mode::Arp:                      // v2 path
                                otherRow = rowForPitch (act.scale, act.key, it->pitch, baseOctave);
                                break;
                            case Mode::Drum:
                                for (int i = 0; i < (int) act.drum.lanes.size(); ++i)
                                    if (act.drum.lanes[(size_t) i].midiNote == it->pitch) otherRow = i;
                                break;
                            case Mode::Chord:
                                otherRow = it->pitch;
                                break;
                        }
                        if (otherRow == dragRow) it = other.notes.erase (it);
                        else                     ++it;
                    }
                }

                changed = true;
            }
        }
        else
        {
            // Up or down: whatever "Drag" is set to.
            const auto what = dragValueFor (project, act.mode);
            const int  was  = note.pitch;
            const int  rowH = juce::jmax (1, gridArea().getHeight() / juce::jmax (1, rowCount()));
            const float span = act.mode == Mode::Drum ? juce::jmax (60.0f, (float) rowH * 1.3f) : 110.0f;
            const int  now  = dragNote (act, absDragStep, dragWas, dragPitch, what, (float) (dragStartPos.y - e.y), span, (float) rowH);
            if (now < 0) return;
            if (now != was)
            {
                heard = now;
                focusPitch = now;
            }
            saying = ui::noteWords (act, absDragStep, now);
            changed = true;
        }
    }

    if (changed)
    {
        if (heard >= 0) fireAudition (juce::jlimit (1, 16, project.acts[(size_t) currentActIndex].midiChannel), heard, 0.8f);
        if (saying.isNotEmpty()) { said = saying; saidMs = juce::Time::getMillisecondCounter(); }
        repaint();
        notifyGridChanged();
    }
}

void ActGridComponent::mouseUp (const juce::MouseEvent& e)
{
    if (tickDragStep >= 0)
    {
        const int step = tickDragStep;
        tickDragStep = -1;
        if (! tickDragMoved) showConditionMenu (step, e.getScreenPosition());
        return;
    }
    if (stripDrawing) { stripDrawing = false; setStripReadout ({}); }

    // End the erase gesture. eraseDidSnapshot resets with it so the next rub
    // gets its own undo step (one Cmd-Z per stroke, not per note).
    eraseGestureActive = false;
    eraseDidSnapshot   = false;

    if (laneDragIdx >= 0)
    {
        laneDragIdx         = -1;
        laneDragDidSnapshot = false;
        repaint();
    }

    // A click on a note, not a drag: take it out.
    if (clickRemoves && dragNoteIdx >= 0 && e.getDistanceFromDragStart() < 5)
    {
        const int abs = dragStep + pageStep0(), idx = dragNoteIdx;
        const auto& act = project.acts[(size_t) currentActIndex];
        if (abs >= 0 && abs < kMaxCols && idx < (int) act.steps[(size_t) abs].notes.size())
        {
            if (onBeginEdit) onBeginEdit();
            {
                ScopedStateLock sl (stateLock);
                auto& notes = project.acts[(size_t) currentActIndex].steps[(size_t) abs].notes;
                // Chord assist stamps a chord in one click, so it goes in one.
                if (act.mode == Mode::Poly && project.chordAssistOn) notes.clear();
                else                                                 notes.erase (notes.begin() + idx);
            }
            clearFocus();
            repaint();
            notifyGridChanged();
        }
    }
    clickRemoves = false;

    selDragging = false;
    dragStep = -1;
    dragNoteIdx = -1;
    dragMode = DragMode::Value;
}

// ---------------------------------------------------------------------------
// Multi-step selection
// ---------------------------------------------------------------------------

void ActGridComponent::clearSelection()
{
    if (! hasSelection()) return;
    selBegin = selEnd = selAnchorCol = -1;
    selDragging = false;
    repaint();
}

void ActGridComponent::setDropHint (const juce::String& text)
{
    if (dropHint == text) return;
    dropHint = text;
    repaint();
}

void ActGridComponent::togglePin()
{
    const auto f = getFocus();
    int from = 0, to = 0;
    const bool range = getSelectedSteps (from, to);
    if (! range)
    {
        if (f.step < 0 || f.noteIdx < 0) { flash ("Shift-click a note first, or right-click one and choose Pin"); return; }
        from = to = f.step;
    }
    auto& steps = project.acts[(size_t) currentActIndex].steps;
    to = juce::jmin (to, (int) steps.size() - 1);
    auto each = [&] (auto fn)
    {
        for (int s = juce::jmax (0, from); s <= to; ++s)
            for (int i = 0; i < (int) steps[(size_t) s].notes.size(); ++i)
                if (range || i == f.noteIdx) fn (steps[(size_t) s].notes[(size_t) i]);
    };
    bool any = false, all = true;
    each ([&] (const Note& n) { any = true; all = all && n.pinned; });
    if (! any) return;
    if (onBeginEdit) onBeginEdit();         // takes the state lock itself
    {
        ScopedStateLock sl (stateLock);
        each ([on = ! all] (Note& n) { n.pinned = on; });
    }
    repaint();
    notifyGridChanged();
}

void ActGridComponent::flash (const juce::String& text, bool stay)
{
    message = text;
    repaint();
    const int id = ++messageId;
    if (stay || text.isEmpty()) return;
    juce::Component::SafePointer<ActGridComponent> safe (this);
    juce::Timer::callAfterDelay (4000, [safe, id]
    {
        if (safe == nullptr || safe->messageId != id) return;
        safe->message.clear();
        safe->repaint();
    });
}

void ActGridComponent::paintMessage (juce::Graphics& g)
{
    const auto text = getMessage();
    if (text.isEmpty()) return;
    const auto& T = ui::theme();
    const auto area = gridArea();
    if (dropHint.isNotEmpty())
    {
        g.setColour (T.selection);
        g.drawRect (area, 3);
    }
    const auto font = ui::uiFont (15.0f);
    const int  w = juce::jmin (area.getWidth() - 16, juce::GlyphArrangement::getStringWidthInt (font, text) + 28);
    const auto box = juce::Rectangle<int> (w, 28).withCentre ({ area.getCentreX(), area.getBottom() - 26 });
    g.setColour (T.menuBg);
    g.fillRect (box);
    g.setColour (T.menuOutline);
    g.drawRect (box, T.oneBit ? 2 : 1);
    g.setColour (T.menuText);
    g.setFont (font);
    g.drawText (text, box.reduced (8, 0), juce::Justification::centred, true);
}

void ActGridComponent::paintSelectionOverlay (juce::Graphics& g)
{
    if (! hasSelection()) return;
    // Visible portion of the selection on the current page.
    const int colA = juce::jmax (0, selBegin - pageStep0());
    const int colB = juce::jmin (colCount() - 1, selEnd - pageStep0());
    if (colA > colB) return;

    auto r = cellBounds (colA, 0)
                 .getUnion (cellBounds (colB, rowCount() - 1));
    g.setColour (ui::theme().selection.withAlpha (0.14f));
    g.fillRect (r);
    g.setColour (ui::theme().selection.withAlpha (0.75f));
    g.drawRect (r, 2);
}

void ActGridComponent::showSelectionMenu (juce::Point<int> screenPos, int clickAbsStep)
{
    auto& act = project.acts[(size_t) currentActIndex];
    const int len  = juce::jlimit (1, 64, act.length);
    const int from = juce::jlimit (0, len - 1, selBegin);
    const int to   = juce::jlimit (from, len - 1, selEnd);
    const int n    = to - from + 1;

    // The menu is async — "Grid follows active Act" (or CC-driven select)
    // can move focus while it's open, and the captured range would then
    // mutate an Act the user never touched. Pin the Act at open time and
    // no-op any item that fires after the focus moved.
    const int actAtOpen = currentActIndex;

    // All mutations follow the standard protocol: undo snapshot BEFORE the
    // guarded mutation, then repaint + dirty via onGridChanged.
    auto mutateRange = [this, actAtOpen] (std::function<void (gridtheory::Act&)> fn)
    {
        if (currentActIndex != actAtOpen) return;
        if (onBeginEdit) onBeginEdit();
        {
            ScopedStateLock sl (stateLock);
            fn (project.acts[(size_t) currentActIndex]);
        }
        repaint();
        notifyGridChanged();
    };

    juce::PopupMenu menu;
    menu.addSectionHeader ("Steps " + juce::String (from + 1) + juce::String::fromUTF8 ("\xe2\x80\x93")
                           + juce::String (to + 1));

    menu.addItem ("Copy " + juce::String (n) + (n == 1 ? " step" : " steps"),
        [this, actAtOpen, from, to] {
            if (currentActIndex != actAtOpen) return;
            stepClipboard.assign (project.acts[(size_t) currentActIndex].steps.begin() + from,
                                  project.acts[(size_t) currentActIndex].steps.begin() + to + 1);
        });

    menu.addItem ("Cut", [this, actAtOpen, from, to, mutateRange] {
        if (currentActIndex != actAtOpen) return;
        stepClipboard.assign (project.acts[(size_t) currentActIndex].steps.begin() + from,
                              project.acts[(size_t) currentActIndex].steps.begin() + to + 1);
        mutateRange ([from, to] (gridtheory::Act& a) {
            for (int i = from; i <= to; ++i) a.steps[(size_t) i] = gridtheory::GridStep{};
        });
        clearSelection();
    });

    menu.addItem ("Paste here (" + juce::String ((int) stepClipboard.size()) + ")",
        ! stepClipboard.empty(),
        false,
        [this, clickAbsStep, len, mutateRange] {
            mutateRange ([this, clickAbsStep, len] (gridtheory::Act& a) {
                for (int i = 0; i < (int) stepClipboard.size(); ++i)
                {
                    const int dst = clickAbsStep + i;
                    if (dst >= len || dst >= 64) break;
                    a.steps[(size_t) dst] = stepClipboard[(size_t) i];
                }
            });
        });

    menu.addSeparator();

    auto rotateSel = [from, to, mutateRange] (int delta) {
        mutateRange ([from, to, delta] (gridtheory::Act& a) {
            const int n2 = to - from + 1;
            std::vector<gridtheory::GridStep> tmp ((size_t) n2);
            for (int i = 0; i < n2; ++i)
                tmp[(size_t) ((i + delta % n2 + n2) % n2)] = a.steps[(size_t) (from + i)];
            for (int i = 0; i < n2; ++i)
                a.steps[(size_t) (from + i)] = tmp[(size_t) i];
        });
    };
    menu.addItem ("Nudge left",  [rotateSel] { rotateSel (-1); });
    menu.addItem ("Nudge right", [rotateSel] { rotateSel (+1); });

    menu.addItem ("Reverse", [from, to, mutateRange] {
        mutateRange ([from, to] (gridtheory::Act& a) {
            std::reverse (a.steps.begin() + from, a.steps.begin() + to + 1);
        });
    });

    juce::PopupMenu velScale;
    for (int pct : { 120, 110, 90, 75, 50 })
    {
        velScale.addItem (juce::String (pct) + "%", [pct, from, to, mutateRange] {
            mutateRange ([pct, from, to] (gridtheory::Act& a) {
                for (int i = from; i <= to; ++i)
                    for (auto& nn : a.steps[(size_t) i].notes)
                        nn.velocity = juce::jlimit (0.05f, 1.0f,
                                                    nn.velocity * (float) pct / 100.0f);
            });
        });
    }
    menu.addSubMenu ("Scale velocity", velScale);

    menu.addItem ("Clear steps", [this, from, to, mutateRange] {
        mutateRange ([from, to] (gridtheory::Act& a) {
            for (int i = from; i <= to; ++i) a.steps[(size_t) i] = gridtheory::GridStep{};
        });
        clearSelection();
    });

    {
        const auto& loop = project.acts[(size_t) actAtOpen];
        const int g = rhythmLength (loop) % gridSplitOf (loop) == 0 ? gridSplitOf (loop) : 1;
        const bool on = loop.holdLen > 0;
        menu.addItem (on ? "Stop looping steps" : "Loop these steps until I stop it", true, on, [this, actAtOpen, on, from, to, g]
        {
            ScopedStateLock sl (stateLock);
            auto& a = project.acts[(size_t) actAtOpen];
            a.holdFrom = from / g;
            a.holdLen  = on ? 0 : to / g - from / g + 1;
        });
    }

    menu.addSeparator();
    menu.addItem ("Deselect", [this] { clearSelection(); });

    juce::Rectangle<int> anchor (screenPos.x, screenPos.y, 1, 1);
    menu.showMenuAsync (juce::PopupMenu::Options()
                            .withTargetComponent (this)
                            .withTargetScreenArea (anchor));
}

// ---------------------------------------------------------------------------
// Drum-lane editing (rename + MIDI note)
// ---------------------------------------------------------------------------
namespace
{
    // General MIDI drum map (subset) + a handful of common extras. Users can
    // pick from this list or open "Custom…" for any 0..127 value.
    struct DrumNote { int note; const char* name; };
    constexpr DrumNote kCommonDrumNotes[] = {
        { 35, "Acoustic Bass Drum" },
        { 36, "Bass Drum / Kick"   },
        { 37, "Side Stick"         },
        { 38, "Acoustic Snare"     },
        { 39, "Hand Clap"          },
        { 40, "Electric Snare"     },
        { 41, "Low Floor Tom"      },
        { 42, "Closed Hi-Hat"      },
        { 43, "High Floor Tom"     },
        { 44, "Pedal Hi-Hat"       },
        { 45, "Low Tom"            },
        { 46, "Open Hi-Hat"        },
        { 47, "Low-Mid Tom"        },
        { 48, "Hi-Mid Tom"         },
        { 49, "Crash Cymbal 1"     },
        { 50, "High Tom"           },
        { 51, "Ride Cymbal 1"      },
        { 52, "Chinese Cymbal"     },
        { 53, "Ride Bell"          },
        { 54, "Tambourine"         },
        { 55, "Splash Cymbal"      },
        { 56, "Cowbell"            },
        { 57, "Crash Cymbal 2"     },
        { 59, "Ride Cymbal 2"      },
    };

    // Chromatic label for a MIDI note: "C1", "F#3", etc.
    juce::String chromaticNoteName (int midiNote)
    {
        static const char* names[] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
        int n = juce::jlimit (0, 127, midiNote);
        int octave = n / 12 - 1;                // C-1 at 0, middle-C (C4) at 60
        return juce::String (names[n % 12]) + juce::String (octave);
    }

    // Parse a user-typed MIDI value. Accepts either a raw number ("60") or a
    // note-name + octave ("C4", "f#3"). Returns -1 on parse failure.
    // Octave convention matches chromaticNoteName: middle-C = C4 = 60.
    int parseNoteOrNumber (juce::String s)
    {
        s = s.trim();
        if (s.isEmpty()) return -1;

        // Pure-numeric path (handles signed octaves later).
        if (s.containsOnly ("0123456789"))
            return juce::jlimit (0, 127, s.getIntValue());

        // Note-name path: <letter> [#|b] <signed-octave>
        auto upper = s.toUpperCase();
        int  pos   = 0;
        char letter = (char) upper[pos++];   // note-name parse is ASCII-only
        if (letter < 'A' || letter > 'G') return -1;
        static const int letterToSemi[7] = { 9, 11, 0, 2, 4, 5, 7 };  // A..G
        int semi = letterToSemi[letter - 'A'];

        if (pos < upper.length())
        {
            char accidental = (char) upper[pos];
            if (accidental == '#') { ++semi; ++pos; }
            else if (accidental == 'B' && pos + 1 < upper.length()
                     && (upper[pos+1] == '-' || (upper[pos+1] >= '0' && upper[pos+1] <= '9')))
            { --semi; ++pos; }
        }

        auto octStr = upper.substring (pos);
        if (octStr.isEmpty()) return -1;
        int oct = octStr.getIntValue();
        int n = (oct + 1) * 12 + semi;
        if (n < 0 || n > 127) return -1;
        return n;
    }
}

void ActGridComponent::showDrumLaneMenu (int laneIdx, juce::Point<int> screenPos)
{
    auto& act = project.acts[(size_t) currentActIndex];
    if (laneIdx < 0 || laneIdx >= (int) act.drum.lanes.size()) return;
    auto& lane = act.drum.lanes[(size_t) laneIdx];

    juce::PopupMenu menu;
    menu.addSectionHeader ("Lane: " + lane.name);

    menu.addItem (juce::String::fromUTF8 ("Rename\xe2\x80\xa6"),  // ellipsis = U+2026
                  [this, laneIdx] { promptRenameDrumLane (laneIdx); });

    menu.addItem ("Muted", true, lane.muted,
                  [this, laneIdx] {
                      if (onBeginEdit) onBeginEdit();
                      { ScopedStateLock sl (stateLock);
                        auto& a = project.acts[(size_t) currentActIndex];
                        if (laneIdx < (int) a.drum.lanes.size())
                            a.drum.lanes[(size_t) laneIdx].muted = ! a.drum.lanes[(size_t) laneIdx].muted; }
                      repaint();
                      notifyGridChanged();
                  });
    menu.addItem (lane.muted ? "Unmute on the next bar (or Shift-click the name)" : "Mute on the next bar (or Shift-click the name)",
                  true, lane.muteQueued, [this, laneIdx] { if (onQueueMute) onQueueMute (laneIdx); });
    menu.addItem ("Soloed", true, lane.soloed,
                  [this, laneIdx] {
                      if (onBeginEdit) onBeginEdit();
                      { ScopedStateLock sl (stateLock);
                        auto& a = project.acts[(size_t) currentActIndex];
                        if (laneIdx < (int) a.drum.lanes.size())
                            a.drum.lanes[(size_t) laneIdx].soloed = ! a.drum.lanes[(size_t) laneIdx].soloed; }
                      repaint();
                      notifyGridChanged();
                  });

    menu.addItem ("Keep when generating (Generate leaves it alone)", true, lane.genLocked,
                  [this, laneIdx] {
                      if (onBeginEdit) onBeginEdit();
                      { ScopedStateLock sl (stateLock);
                        auto& a = project.acts[(size_t) currentActIndex];
                        if (laneIdx < (int) a.drum.lanes.size())
                            a.drum.lanes[(size_t) laneIdx].genLocked = ! a.drum.lanes[(size_t) laneIdx].genLocked; }
                      repaint();
                      notifyGridChanged();
                  });

    // Velocity scale presets — applied in fireStep.
    juce::PopupMenu velScaleMenu;
    for (float v : { 0.25f, 0.5f, 0.75f, 1.0f, 1.25f, 1.5f })
    {
        velScaleMenu.addItem (juce::String (int (v * 100)) + "%",
                              true,
                              std::abs (lane.velocityScale - v) < 0.01f,
                              [this, laneIdx, v] {
                                  if (onBeginEdit) onBeginEdit();
                                  { ScopedStateLock sl (stateLock);
                                    auto& a = project.acts[(size_t) currentActIndex];
                                    if (laneIdx < (int) a.drum.lanes.size())
                                        a.drum.lanes[(size_t) laneIdx].velocityScale = v; }
                                  repaint();
                                  notifyGridChanged();
                              });
    }
    menu.addSubMenu ("Velocity scale", velScaleMenu);

    // Colour picker — named presets plus "Default (palette)" for reset.
    juce::PopupMenu colourMenu;
    struct ColourOpt { const char* name; juce::uint32 argb; };
    static constexpr ColourOpt colourOpts[] = {
        { "Red",         0xFFE53935 },
        { "Orange",      0xFFFB8C00 },
        { "Yellow",      0xFFFDD835 },
        { "Green",       0xFF43A047 },
        { "Cyan",        0xFF00BCD4 },
        { "Dark Blue",   0xFF1E3A8A },
        { "Purple",      0xFF8E24AA },
        { "Pink",        0xFFE91E63 },
        { "White",       0xFFFFFFFF },
        { "Grey",        0xFF9E9E9E },
    };
    colourMenu.addItem ("Default (palette)", true, lane.colourARGB == 0,
                        [this, laneIdx] {
                            if (onBeginEdit) onBeginEdit();
                            { ScopedStateLock sl (stateLock);
                              auto& a = project.acts[(size_t) currentActIndex];
                              if (laneIdx < (int) a.drum.lanes.size())
                                  a.drum.lanes[(size_t) laneIdx].colourARGB = 0; }
                            repaint(); notifyGridChanged();
                        });
    colourMenu.addSeparator();
    for (const auto& co : colourOpts)
    {
        colourMenu.addItem (co.name, true, lane.colourARGB == co.argb,
                            [this, laneIdx, argb = co.argb] {
                                if (onBeginEdit) onBeginEdit();
                                { ScopedStateLock sl (stateLock);
                                  auto& a = project.acts[(size_t) currentActIndex];
                                  if (laneIdx < (int) a.drum.lanes.size())
                                      a.drum.lanes[(size_t) laneIdx].colourARGB = argb; }
                                repaint(); notifyGridChanged();
                            });
    }
    menu.addSubMenu ("Colour", colourMenu);

    // Per-lane MIDI channel override — honoured at fireStep when > 0.
    juce::PopupMenu chanMenu;
    chanMenu.addItem ("Inherit Act channel", true, lane.channelOverride <= 0,
                      [this, laneIdx] {
                          if (onBeginEdit) onBeginEdit();
                          { ScopedStateLock sl (stateLock);
                            auto& a = project.acts[(size_t) currentActIndex];
                            if (laneIdx < (int) a.drum.lanes.size())
                                a.drum.lanes[(size_t) laneIdx].channelOverride = -1; }
                          repaint(); notifyGridChanged();
                      });
    chanMenu.addSeparator();
    for (int ch = 1; ch <= 16; ++ch)
    {
        chanMenu.addItem ("Ch " + juce::String (ch), true, lane.channelOverride == ch,
                          [this, laneIdx, ch] {
                              if (onBeginEdit) onBeginEdit();
                              { ScopedStateLock sl (stateLock);
                                auto& a = project.acts[(size_t) currentActIndex];
                                if (laneIdx < (int) a.drum.lanes.size())
                                    a.drum.lanes[(size_t) laneIdx].channelOverride = ch; }
                              repaint(); notifyGridChanged();
                          });
    }
    menu.addSubMenu ("MIDI channel", chanMenu);

    showLaneLengthMenu (menu, laneIdx);
    showLaneRateMenu   (menu, laneIdx);
    showLaneSwingMenu  (menu, laneIdx);
    showLaneTurnMenu   (menu, laneIdx);

    menu.addSeparator();
    menu.addSectionHeader ("MIDI note (currently " + chromaticNoteName (lane.midiNote)
                           + " / " + juce::String (lane.midiNote) + ")");
    juce::PopupMenu notes;
    Names common = drumNoteNames;            // the instrument's own, when one is chosen
    if (common.empty()) for (const auto& d : kCommonDrumNotes) common.push_back ({ d.note, d.name });
    for (const auto& d : common)
        notes.addItem (chromaticNoteName (d.first) + "  " + d.second, true, lane.midiNote == d.first,
                       [this, laneIdx, n = d.first] { changeLaneNote (laneIdx, n); });
    notes.addSeparator();
    notes.addItem (juce::String::fromUTF8 ("Custom\xe2\x80\xa6"),
                   [this, laneIdx] { promptCustomDrumNote (laneIdx); });
    menu.addSubMenu ("MIDI note", notes);

    juce::Rectangle<int> anchor (screenPos.x, screenPos.y, 1, 1);
    menu.showMenuAsync (juce::PopupMenu::Options()
                        .withTargetComponent (this)
                        .withTargetScreenArea (anchor));
}

// The drum's hits go along to the new note. Undoable.
void ActGridComponent::changeLaneNote (int laneIdx, int note)
{
    if (onBeginEdit) onBeginEdit();
    {
        ScopedStateLock sl (stateLock);
        setLaneNote (project.acts[(size_t) currentActIndex], laneIdx, note);
    }
    repaint();
    notifyGridChanged();
}

// Polymeter: per-lane loop length. Added to the lane menu as a submenu.
// Captures the Act INDEX and re-resolves under the lock when clicked (the
// follow-active-act timer can move focus while the menu is open).
void ActGridComponent::showLaneLengthMenu (juce::PopupMenu& parent, int laneIdx)
{
    const int actIdx = currentActIndex;
    const auto& act  = project.acts[(size_t) actIdx];
    if (laneIdx < 0 || laneIdx >= (int) act.drum.lanes.size()) return;
    const auto& lane = act.drum.lanes[(size_t) laneIdx];
    const int al     = actLength (act);
    const int cur    = laneLength (act, lane);

    juce::Component::SafePointer<ActGridComponent> safe (this);
    auto setLength = [safe, actIdx, laneIdx] (int len)
    {
        if (safe == nullptr) return;
        if (safe->onBeginEdit) safe->onBeginEdit();
        {
            ScopedStateLock sl (safe->stateLock);
            auto& a = safe->project.acts[(size_t) actIdx];
            if (laneIdx < (int) a.drum.lanes.size())
                a.drum.lanes[(size_t) laneIdx].length = len;
        }
        safe->repaint();
        safe->notifyGridChanged();
    };

    juce::PopupMenu lenMenu;
    lenMenu.addItem ("Follow Act (" + juce::String (al) + " steps)", true, cur == al,
                     [setLength] { setLength (0); });
    lenMenu.addSeparator();

    // Common odd lengths first: they are why polymeter exists.
    juce::PopupMenu all;
    for (int len : { 3, 5, 6, 7, 9, 10, 11, 12, 13, 15 })
        if (len < al)
            lenMenu.addItem (juce::String (len) + " steps", true, cur == len,
                             [setLength, len] { setLength (len); });
    for (int len = 1; len < al; ++len)
        all.addItem (juce::String (len), true, cur == len,
                     [setLength, len] { setLength (len); });
    if (al > 1)
        lenMenu.addSubMenu ("Any length", all);

    parent.addSubMenu ("Loop length"
                         + (cur != al ? juce::String (" (") + juce::String (cur) + ")"
                                      : juce::String()),
                       lenMenu, al > 1);
}

void ActGridComponent::showLaneRateMenu (juce::PopupMenu& parent, int laneIdx)
{
    const int actIdx = currentActIndex;
    const auto& act  = project.acts[(size_t) actIdx];
    if (laneIdx < 0 || laneIdx >= (int) act.drum.lanes.size()) return;
    const auto cur = laneRate (act.drum.lanes[(size_t) laneIdx]);

    juce::Component::SafePointer<ActGridComponent> safe (this);
    auto setRate = [safe, actIdx, laneIdx] (int num, int den)
    {
        if (safe == nullptr) return;
        if (safe->onBeginEdit) safe->onBeginEdit();
        {
            ScopedStateLock sl (safe->stateLock);
            auto& a = safe->project.acts[(size_t) actIdx];
            if (laneIdx < (int) a.drum.lanes.size())
            {
                a.drum.lanes[(size_t) laneIdx].rateNum = num;
                a.drum.lanes[(size_t) laneIdx].rateDen = den;
            }
        }
        safe->repaint();
        safe->notifyGridChanged();
    };

    struct R { int num, den; const char* label; };
    static constexpr R rates[] = {
        { 1, 2, "Half speed (1/2)" },
        { 2, 3, "2/3 (2 steps per 3)" },
        { 3, 4, "3/4 (3 steps per 4)" },
        { 1, 1, "Normal (Act rate)" },
        { 4, 3, "4/3 (4 steps per 3)" },
        { 3, 2, "3/2 (3 steps per 2)" },
        { 2, 1, "Double speed (2x)" },
    };

    juce::PopupMenu rateMenu;
    for (const auto& r : rates)
        rateMenu.addItem (r.label, true, cur.num == r.num && cur.den == r.den,
                          [setRate, n = r.num, d = r.den] { setRate (n, d); });

    parent.addSubMenu ("Rate" + (cur.isUnity() ? juce::String()
                                               : " (" + laneRateLabel (cur) + ")"),
                       rateMenu);
}

void ActGridComponent::showLaneSwingMenu (juce::PopupMenu& parent, int laneIdx)
{
    const int actIdx = currentActIndex;
    const auto& act  = project.acts[(size_t) actIdx];
    if (laneIdx < 0 || laneIdx >= (int) act.drum.lanes.size()) return;
    const float cur    = act.drum.lanes[(size_t) laneIdx].swing;
    const int   actPct = juce::roundToInt (juce::jlimit (0.0f, 1.0f, act.microTiming) * 100.0f);

    juce::Component::SafePointer<ActGridComponent> safe (this);
    auto setSwing = [safe, actIdx, laneIdx] (float v)
    {
        if (safe == nullptr) return;
        if (safe->onBeginEdit) safe->onBeginEdit();
        {
            ScopedStateLock sl (safe->stateLock);
            auto& a = safe->project.acts[(size_t) actIdx];
            if (laneIdx < (int) a.drum.lanes.size())
                a.drum.lanes[(size_t) laneIdx].swing = v;
        }
        safe->repaint();
        safe->notifyGridChanged();
    };

    // Same amounts as the Act's Feel > Swing menu, so a lane can match or
    // break from it.
    juce::PopupMenu swingMenu;
    swingMenu.addItem ("Follow Act (" + (actPct == 0 ? juce::String ("straight")
                                                     : juce::String (actPct) + "%") + ")",
                       true, cur < 0.0f, [setSwing] { setSwing (-1.0f); });
    swingMenu.addSeparator();
    swingMenu.addItem ("Straight", true, cur >= 0.0f && cur < 0.005f,
                       [setSwing] { setSwing (0.0f); });
    for (int p : { 10, 25, 50, 66, 80 })
    {
        const float v = p / 100.0f;
        swingMenu.addItem (juce::String (p) + "%", true, cur >= 0.0f && std::abs (cur - v) < 0.005f,
                           [setSwing, v] { setSwing (v); });
    }

    parent.addSubMenu ("Swing" + (cur < 0.0f ? juce::String()
                                             : " (" + juce::String (juce::roundToInt (cur * 100.0f)) + "%)"),
                       swingMenu);
}

void ActGridComponent::showLaneTurnMenu (juce::PopupMenu& parent, int laneIdx)
{
    const int actIdx = currentActIndex;
    const auto& act  = project.acts[(size_t) actIdx];
    if (laneIdx < 0 || laneIdx >= (int) act.drum.lanes.size()) return;
    const int cur = act.drum.lanes[(size_t) laneIdx].turn;
    auto text = [] (int t) { return (t > 0 ? "+" : "") + juce::String (t) + (std::abs (t) == 1 ? " step" : " steps"); };

    juce::Component::SafePointer<ActGridComponent> safe (this);
    juce::PopupMenu turnMenu;
    for (int t : { 0, 1, 2, 3, 4, -1, -2, -3, -4 })
    {
        turnMenu.addItem (t == 0 ? juce::String ("Off") : text (t), true, cur == t, [safe, actIdx, laneIdx, t]
        {
            if (safe == nullptr) return;
            if (safe->onBeginEdit) safe->onBeginEdit();
            {
                ScopedStateLock sl (safe->stateLock);
                auto& a = safe->project.acts[(size_t) actIdx];
                if (laneIdx < (int) a.drum.lanes.size()) a.drum.lanes[(size_t) laneIdx].turn = t;
            }
            safe->repaint();
            safe->notifyGridChanged();
        });
        if (t == 0 || t == 4) turnMenu.addSeparator();
    }
    parent.addSubMenu ("Turn every pass" + (cur == 0 ? juce::String() : " (" + text (cur) + ")"), turnMenu);
}

// ---------------------------------------------------------------------------
// Value strip
// ---------------------------------------------------------------------------

void ActGridComponent::setValueStripVisible (bool shouldShow)
{
    if (stripVisible == shouldShow) return;
    stripVisible = shouldShow;
    stripDrawing = false;
    repaint();
    if (onValueStripChanged) onValueStripChanged();
}

int ActGridComponent::getStripTab() const
{
    const bool mono = project.acts[(size_t) currentActIndex].mode == Mode::Mono;
    return stripTab == (int) NoteParam::Slide && ! mono ? (int) NoteParam::Velocity : stripTab;
}

void ActGridComponent::setStripTab (int tab)
{
    if (tab == (int) NoteParam::Slide && project.acts[(size_t) currentActIndex].mode != Mode::Mono) return;
    stripTab = juce::jlimit (0, kStripCc, tab);
    stripReadout.clear();
    repaint (stripArea());
    if (onValueStripChanged) onValueStripChanged();
}

juce::Rectangle<int> ActGridComponent::stripBody() const
{
    auto r = stripArea();
    if (r.isEmpty()) return {};
    return r.withTrimmedLeft (labelColumnWidth()).withTrimmedTop (kStripTabsH + 3).withTrimmedBottom (3);
}

juce::Rectangle<int> ActGridComponent::stripTabBounds (int tab) const
{
    const auto r = stripArea().withTrimmedLeft (labelColumnWidth());
    const int w = juce::jmin (76, r.getWidth() / (kStripCc + 1));
    return { r.getX() + tab * w, r.getY() + 1, w, kStripTabsH };
}

juce::Point<float> ActGridComponent::stripPoint (int col, float height01) const
{
    const auto b = stripBody().toFloat();
    return { b.getX() + ((float) col + 0.5f) * (float) columnWidth(), b.getBottom() - height01 * b.getHeight() };
}

int ActGridComponent::stripPitchFilter() const
{
    const auto& act = project.acts[(size_t) currentActIndex];
    if (act.mode != Mode::Drum || stripLane < 0 || act.drum.lanes.empty()) return -1;
    return act.drum.lanes[(size_t) juce::jmin (stripLane, (int) act.drum.lanes.size() - 1)].midiNote;
}

float ActGridComponent::stripNudgeLimit() const
{
    return 0.5f * (float) gridSplitOf (project.acts[(size_t) currentActIndex]);
}

juce::String ActGridComponent::stripValueText (int tab, float v) const
{
    if (tab == kStripCc) return v < 0.0f ? juce::String ("-") : juce::String (juce::roundToInt (v));
    switch ((NoteParam) tab)
    {
        case NoteParam::Velocity: return juce::String (juce::jlimit (1, 127, juce::roundToInt (v * 127.0f)));
        case NoteParam::Gate:
        case NoteParam::Chance:   return juce::String (juce::roundToInt (v * 100.0f)) + "%";
        case NoteParam::Nudge:
        {
            const int n = juce::roundToInt (v * 100.0f);
            return n == 0 ? juce::String ("0") : (n > 0 ? "+" : "") + juce::String (n) + "%";
        }
        case NoteParam::Ratchet:  return "x" + juce::String (juce::roundToInt (v));
        case NoteParam::Cond:
        {
            const auto t = trigConditionLabel (launchpad::condForLevel (juce::roundToInt (v)), false);
            return t.isEmpty() ? juce::String ("Always") : t;
        }
        case NoteParam::Slide:
        case NoteParam::Mute:     return v > 0.5f ? "On" : "Off";
    }
    return {};
}

void ActGridComponent::setStripReadout (const juce::String& t)
{
    if (t == stripReadout) return;
    stripReadout = t;
    repaint (stripArea().withWidth (labelColumnWidth()));
}

void ActGridComponent::stripPaintAt (juce::Point<int> p)
{
    const auto body = stripBody();
    const int  cw   = columnWidth();
    if (body.isEmpty() || cw <= 0) return;
    const int   tab = getStripTab();
    const int   col = juce::jlimit (0, colCount() - 1, (p.x - body.getX()) / cw);
    const float y   = juce::jlimit (0.0f, 1.0f, (float) (body.getBottom() - p.y) / (float) juce::jmax (1, body.getHeight()));

    // Fill every column between the last point and this one, so a fast stroke
    // leaves no gaps (a straight ramp between the two heights).
    const int   from = stripLastCol < 0 ? col : stripLastCol;
    const float y0   = stripLastCol < 0 ? y : stripLastY;
    const int   n    = std::abs (col - from);
    const int   al   = actLength (project.acts[(size_t) currentActIndex]);
    const int   lane = juce::jlimit (0, kNumCcLanes - 1, ccLaneShown);
    const int   filter   = stripPitchFilter();
    const float nudgeLim = stripNudgeLimit();
    const auto  param    = (NoteParam) juce::jmin (tab, kStripCc - 1);

    auto valueAt = [&] (int k)
    {
        const float h = n == 0 ? y : y0 + (y - y0) * (float) k / (float) n;
        if (tab == kStripCc)       return stripErasing ? -1.0f : std::round (h * 127.0f);
        if (stripErasing)          return noteParamDefault (param);
        if (isToggleParam (param)) return stripToggleTo;
        return noteParamFromHeight (param, h, nudgeLim);
    };
    // The step k columns along the stroke, when there is something there to
    // set; -1 otherwise.
    auto targetAt = [&] (const Act& act, int k)
    {
        const int abs = from + (col > from ? k : -k) + pageStep0();
        if (abs < 0 || abs >= al) return -1;
        if (tab == kStripCc) return act.ccLanes[(size_t) lane].values[(size_t) abs] == (juce::int16) valueAt (k) ? -1 : abs;
        const auto now = noteParamValue (act.steps[(size_t) abs], param, filter);
        if (! now.has_value()) return -1;
        // An empty step has no use for a ratchet or a condition of its own.
        if (act.steps[(size_t) abs].notes.empty() && ! stripErasing) return -1;
        return abs;
    };

    bool any = false;
    for (int k = 0; k <= n && ! any; ++k) any = targetAt (project.acts[(size_t) currentActIndex], k) >= 0;
    if (any)
    {
        if (! stripDidSnapshot && onBeginEdit) onBeginEdit();   // one undo step per stroke, outside the lock
        stripDidSnapshot = true;
        ScopedStateLock sl (stateLock);
        auto& act = project.acts[(size_t) currentActIndex];
        for (int k = 0; k <= n; ++k)
        {
            const int abs = targetAt (act, k);
            if (abs < 0) continue;
            if (tab == kStripCc)
            {
                auto& L = act.ccLanes[(size_t) lane];
                if (L.cc < 0 && ! stripErasing) L.cc = defaultCcForLane (lane);
                L.values[(size_t) abs] = (juce::int16) valueAt (k);
            }
            else if (param == NoteParam::Cond && stripErasing) act.steps[(size_t) abs].trig = {};
            else applyNoteParam (act.steps[(size_t) abs], param, filter, valueAt (k), false, nudgeLim);
        }
    }
    stripLastCol = col;
    stripLastY   = y;
    setStripReadout (stripValueText (tab, valueAt (n)));
    if (! any) return;
    repaint();      // the notes above show these values too
    notifyGridChanged();
}

void ActGridComponent::paintStrip (juce::Graphics& g)
{
    static const juce::Colour ccCols[kNumCcLanes] = {
        juce::Colour (0xFF4FC3F7), juce::Colour (0xFFE57CD8),
        juce::Colour (0xFF9CCC65), juce::Colour (0xFFFFB74D) };
    const auto& T   = ui::theme();
    const auto& act = project.acts[(size_t) currentActIndex];
    const auto  cs  = stripArea();
    const int   tab = getStripTab();
    const auto  param = (NoteParam) juce::jmin (tab, kStripCc - 1);
    const int   ccIdx = juce::jlimit (0, kNumCcLanes - 1, ccLaneShown);
    const auto& cc    = act.ccLanes[(size_t) ccIdx];
    const int   filter = stripPitchFilter();
    const bool  drum   = act.mode == Mode::Drum;
    const auto  ink = tab == kStripCc ? (T.oneBit ? T.text : ccCols[ccIdx])
                                      : noteColourForMode (act, drum ? juce::jmax (0, stripLane) : 0);

    g.setColour (T.oneBit ? T.gridBg : juce::Colour (0xFF121212));
    g.fillRect (cs);
    g.setColour (gridLine);
    g.fillRect (cs.withHeight (1));

    // Tabs, in the Launchpad's order.
    const auto& tabFont = ui::fontToFit (ui::Role::Caption, 12.0f, false, "RATCHET", stripTabBounds (0).getWidth() - 4);
    g.setFont (tabFont);
    for (int t = 0; t <= kStripCc; ++t)
    {
        const auto r = stripTabBounds (t).reduced (1, 1);
        const bool on = t == tab;
        const bool usable = t != (int) NoteParam::Slide || act.mode == Mode::Mono;
        if (on)
        {
            g.setColour (T.controlOn);
            g.fillRoundedRectangle (r.toFloat(), T.cellRadius);
        }
        g.setColour (on ? (juce::Colour) T.controlOnText : usable ? (juce::Colour) rowLabelStrong : (juce::Colour) gridLine);
        g.drawText (t == kStripCc ? "CC" : launchpad::noteParamName ((NoteParam) t), r, juce::Justification::centred, false);
    }

    // Label: whose values these are, and the one under the mouse.
    {
        auto lab = cs.withWidth (labelColumnWidth() - 4);
        const auto top = lab.removeFromTop (kStripTabsH);
        juce::String who;
        if (tab == kStripCc) who = cc.cc < 0 ? juce::String ("CC -") : ccName (cc.cc).isNotEmpty() ? ccName (cc.cc) : "CC " + juce::String (cc.cc);
        else if (drum)
            who = isPerNoteParam (param) ? (filter < 0 || act.drum.lanes.empty() ? juce::String ("All drums")
                                                : act.drum.lanes[(size_t) juce::jlimit (0, (int) act.drum.lanes.size() - 1, stripLane)].name)
                                         : juce::String ("Step");
        g.setColour (ink);
        g.setFont (ui::fontToFit (ui::Role::Caption, 12.0f, false, who, top.getWidth()));
        g.drawText (who, top, juce::Justification::centredRight, true);
        g.setColour (rowLabelColour);
        g.setFont (ui::font (ui::Role::Mono, 12.0f));
        g.drawText (stripReadout.isNotEmpty() ? stripReadout
                        : tab == kStripCc ? "lane " + juce::String (ccIdx + 1) : juce::String(),
                    lab.removeFromTop (18), juce::Justification::centredRight, false);
    }

    const auto  body = stripBody();
    const int   al   = actLength (act);
    const float lim  = stripNudgeLimit();
    const int   cw   = columnWidth();
    const bool  bipolar = tab == (int) NoteParam::Nudge;
    if (bipolar)
    {
        g.setColour (gridLine);
        g.fillRect (body.getX(), body.getCentreY(), cw * colCount(), 1);
    }
    for (int c = 0; c < colCount(); ++c)
    {
        const int  abs = c + pageStep0();
        const auto col = juce::Rectangle<int> (body.getX() + c * cw, body.getY(), cw, body.getHeight()).reduced (kGridPadX, 0);
        if (abs >= al)
        {
            if (T.oneBit) drawOneBitHatch (g, col, T.shade);
            else { g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRect (col); }
            continue;
        }
        const auto bar = col.reduced (juce::jmin (3, col.getWidth() / 5), 0);
        auto dot = [&]
        {
            g.setColour (gridLine);
            g.fillRect (col.getCentreX() - 1, (bipolar ? col.getCentreY() : col.getBottom()) - 2, 3, 3);
        };
        auto draw = [&] (float height)
        {
            const int y = col.getBottom() - juce::roundToInt (height * (float) col.getHeight());
            auto r = bipolar ? juce::Rectangle<int>::leftTopRightBottom (bar.getX(), juce::jmin (y, col.getCentreY()),
                                                                         bar.getRight(), juce::jmax (y, col.getCentreY() + 1))
                             : bar.withTop (juce::jmin (y, col.getBottom() - 2));
            g.setColour (T.oneBit ? ink : ink.withAlpha (0.75f));
            g.fillRect (r);
            if (! T.oneBit && ! bipolar) { g.setColour (ink.brighter (0.3f)); g.fillRect (r.withHeight (2)); }
        };

        if (tab == kStripCc)
        {
            const int v = cc.values[(size_t) abs];
            if (v < 0) dot(); else draw ((float) v / 127.0f);
            continue;
        }
        const auto& st = act.steps[(size_t) abs];
        const auto  v  = noteParamValue (st, param, filter);
        const bool  isDefault = v.has_value() && ! isPerNoteParam (param) && param != NoteParam::Cond && *v == noteParamDefault (param);
        if (! v.has_value() || (st.notes.empty() && isDefault)) { dot(); continue; }
        if (isToggleParam (param))
        {
            const auto box = bar.withSizeKeepingCentre (juce::jmin (18, bar.getWidth()), juce::jmin (18, bar.getHeight()));
            g.setColour (*v > 0.5f ? ink : (juce::Colour) rowLabelColour);
            if (*v > 0.5f) g.fillRect (box); else g.drawRect (box, 1);
            continue;
        }
        if (param == NoteParam::Cond)
        {
            if (st.trig.type == TrigConditionType::None) { dot(); continue; }
            if (*v > 0.5f) draw (noteParamHeight (param, *v));
            // The menu-only conditions have no height, just their name.
            if (cw >= 22 && *v < 0.5f)
            {
                g.setColour (ink);
                g.setFont (ui::font (ui::Role::Mono, 12.0f));
                g.drawText (trigConditionLabel (st.trig, cw < 34), col.withTop (col.getBottom() - 16), juce::Justification::centred, false);
            }
            continue;
        }
        if (param == NoteParam::Ratchet && isDefault) { dot(); continue; }
        draw (noteParamHeight (param, *v, lim));
        // A chord's other notes, as ticks: drawing here sets them all alike.
        if (isPerNoteParam (param) && st.notes.size() > 1)
            for (const auto& n : st.notes)
            {
                if (filter >= 0 && n.pitch != filter) continue;
                const float h = param == NoteParam::Velocity ? n.velocity : param == NoteParam::Gate ? n.gate : n.probability;
                if (std::abs (h - *v) < 0.01f) continue;
                const int y = juce::jlimit (col.getY(), col.getBottom() - 2,
                                            col.getBottom() - juce::roundToInt (h * (float) col.getHeight()));
                g.setColour (h > *v ? ink : (juce::Colour) T.gridBg);
                g.fillRect (bar.getX(), y, bar.getWidth(), 2);
            }
    }
}

void ActGridComponent::showStripLaneMenu (juce::Point<int> screenPos)
{
    const auto& lanes = project.acts[(size_t) currentActIndex].drum.lanes;
    juce::PopupMenu m;
    m.addSectionHeader ("Draw values for");
    m.addItem (1, "All drums", true, stripLane < 0);
    m.addSeparator();
    for (int i = 0; i < (int) lanes.size(); ++i)
        m.addItem (2 + i, lanes[(size_t) i].name, true, stripLane == i);
    juce::Component::SafePointer<ActGridComponent> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                         .withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }),
        [safe] (int r) { if (safe != nullptr && r > 0) { safe->stripLane = r - 2; safe->repaint(); } });
}

// ---------------------------------------------------------------------------
// Delete, and explaining a note
// ---------------------------------------------------------------------------

bool ActGridComponent::deleteSelected()
{
    const auto f = getFocus();
    if (! hasSelection() && f.step < 0) return false;
    const int al = actLength (project.acts[(size_t) currentActIndex]);
    if (onBeginEdit) onBeginEdit();
    {
        ScopedStateLock sl (stateLock);
        auto& steps = project.acts[(size_t) currentActIndex].steps;
        if (hasSelection())
            for (int i = juce::jmax (0, selBegin); i <= juce::jmin (al - 1, selEnd); ++i) steps[(size_t) i] = GridStep{};
        else if (f.noteIdx >= 0)
            steps[(size_t) f.step].notes.erase (steps[(size_t) f.step].notes.begin() + f.noteIdx);
        else
            steps[(size_t) f.step] = GridStep{};
    }
    clearSelection();
    // Nothing is selected afterwards, so a second press cannot take the rest
    // of the step with it.
    clearFocus();
    notifyGridChanged();
    return true;
}

juce::String ActGridComponent::getTooltip()
{
    // A drag in progress, or the mouse passing through: say nothing. The
    // tooltip window adds its own half second on top of this one.
    if (juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) return {};
    const auto pos = getMouseXYRelative();

    if (const auto& a = project.acts[(size_t) currentActIndex];
        a.mode == Mode::Drum && pos.x < labelColumnWidth() && gridArea().contains (pos))
    {
        const int r = rowAtY (pos.y);
        if (r < 0 || r >= (int) a.drum.lanes.size()) return {};
        return a.drum.lanes[(size_t) r].name + ". Right-click: mute, length, swing, note. Shift-click: mute on the next bar; "
               "hold Shift and pick several to change them together.";
    }
    if (chordStripArea().contains (pos))
        return project.chordTrackAct == currentActIndex ? "The song's chords. Click one to change it"
                                                        : "The chords this Act follows. Click one to change it";
    if (const auto cs = stripArea(); cs.contains (pos))
    {
        const int tab = getStripTab();
        if (pos.x < labelColumnWidth())
            return tab == kStripCc ? "Click to choose the lane and its controller"
                 : project.acts[(size_t) currentActIndex].mode == Mode::Drum ? "Click to choose which drum this draws"
                                                                              : "Changes every note on the step";
        if (pos.y >= stripBody().getY()) return {};
        static const char* help[] = {
            "Velocity: how hard each note is played",
            "Gate: how much of its length each note sounds for",
            "Chance: how often each note plays",
            "Nudge: play the step early (down) or late (up)",
            "Ratchet: repeat the note inside its step",
            "Condition: when the step plays. Click the row above the strip for all of them",
            "Slide into the next note (Mono)",
            "Mute the whole step",
            "CC: draw a controller's movement" };
        for (int t = 0; t <= kStripCc; ++t)
            if (stripTabBounds (t).contains (pos)) return help[t];
        return {};
    }

    const int col = colAtX (pos.x);
    if (! ui::explainNotes() || col < 0 || juce::Time::getMillisecondCounter() - tipSinceMs < 700) return {};
    const auto& act = project.acts[(size_t) currentActIndex];
    const bool follows = act.chordFollow != 0 && project.chordTrackAct >= 0 && project.chordTrackAct != currentActIndex;
    if (gridArea().contains (pos))
    {
        const auto ref = findCoveringNote (col, rowAtY (pos.y));
        return ref.isValid() ? describeStep (act, ref.originStep + pageStep0(), ref.noteIdx, follows) : juce::String();
    }
    if (conditionStripArea().contains (pos))
    {
        const auto& st = act.steps[(size_t) (col + pageStep0())];
        if (st.trig.type != TrigConditionType::None || ! st.pLocks.empty())
            return describeStep (act, col + pageStep0(), -1);
        return "Click: when this step plays. Drag the edge of a column: how long the step lasts.";
    }
    return {};
}

void ActGridComponent::showCcLaneMenu (juce::Point<int> screenPos)
{
    static const std::pair<int, const char*> common[] = {
        { 1, "Mod wheel" }, { 2, "Breath" }, { 7, "Volume" }, { 10, "Pan" }, { 11, "Expression" },
        { 71, "Resonance" }, { 72, "Release" }, { 73, "Attack" }, { 74, "Cutoff" },
        { 91, "Reverb" }, { 93, "Chorus" } };
    const int actIdx = currentActIndex;
    const auto& act  = project.acts[(size_t) actIdx];
    const int lane   = juce::jlimit (0, kNumCcLanes - 1, ccLaneShown);
    const int curCc  = act.ccLanes[(size_t) lane].cc;

    juce::PopupMenu m;
    m.addSectionHeader ("CC lanes");
    for (int i = 0; i < kNumCcLanes; ++i)
    {
        const auto& L = act.ccLanes[(size_t) i];
        juce::String t = "Lane " + juce::String (i + 1) + ": "
                       + (L.cc >= 0 ? "CC " + juce::String (L.cc) + " " + ccName (L.cc) : juce::String ("not set"));
        if (L.hasAny()) t << "  *";
        m.addItem (1 + i, t, true, i == lane);
    }
    m.addSeparator();
    juce::PopupMenu ctl;
    if (ccNames.empty())
        for (const auto& [num, name] : common) ctl.addItem (1000 + num, juce::String (num) + "  " + name, true, num == curCc);
    else
        for (const auto& [num, name] : ccNames) ctl.addItem (1000 + num, name + "  (CC " + juce::String (num) + ")", true, num == curCc);
    ctl.addSeparator();
    for (int g = 0; g < 8; ++g)
    {
        juce::PopupMenu sub;
        for (int c = g * 16; c < g * 16 + 16; ++c)
            sub.addItem (1000 + c, "CC " + juce::String (c) + " " + ccName (c), true, c == curCc);
        ctl.addSubMenu (juce::String (g * 16) + "-" + juce::String (g * 16 + 15), sub);
    }
    m.addSubMenu ("Controller for lane " + juce::String (lane + 1), ctl);
    m.addItem (21, "Glide from value to value", true, act.ccLanes[(size_t) lane].glide);
    m.addItem (20, "Clear lane " + juce::String (lane + 1), act.ccLanes[(size_t) lane].hasAny());

    juce::Component::SafePointer<ActGridComponent> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                         .withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }),
        [safe, actIdx, lane] (int r)
        {
            if (safe == nullptr || r == 0) return;
            if (r >= 1 && r <= kNumCcLanes) { safe->ccLaneShown = r - 1; safe->repaint(); return; }
            if (actIdx != safe->currentActIndex) return;   // focus moved while the menu was open
            if (safe->onBeginEdit) safe->onBeginEdit();
            {
                ScopedStateLock sl (safe->stateLock);
                auto& L = safe->project.acts[(size_t) actIdx].ccLanes[(size_t) lane];
                if (r == 20) L.values.fill (-1);
                else if (r == 21) L.glide = ! L.glide;
                else if (r >= 1000 && r < 1128) L.cc = r - 1000;
            }
            safe->repaint();
            safe->notifyGridChanged();
        });
}

ActGridComponent::Focus ActGridComponent::getFocus() const
{
    Focus f;
    const auto& act = project.acts[(size_t) currentActIndex];
    if (focusStep < 0 || focusStep >= juce::jlimit (1, kMaxCols, act.length)) return f;
    f.step = focusStep;
    if (focusNoteIdx < 0) return f;
    const auto& notes = act.steps[(size_t) focusStep].notes;
    if (focusNoteIdx < (int) notes.size() && notes[(size_t) focusNoteIdx].pitch == focusPitch)
        f.noteIdx = focusNoteIdx;
    else
        for (int i = 0; i < (int) notes.size(); ++i)
            if (notes[(size_t) i].pitch == focusPitch) { f.noteIdx = i; break; }
    // The selected note is gone (undo, another edit): nothing is selected, or
    // Delete would take the rest of its step.
    return f.noteIdx >= 0 ? f : Focus{};
}

void ActGridComponent::notifyFocus()
{
    // The strip draws whichever drum was last selected.
    const auto& act = project.acts[(size_t) currentActIndex];
    if (act.mode == Mode::Drum && focusPitch >= 0 && stripLane >= 0)
        for (int i = 0; i < (int) act.drum.lanes.size(); ++i)
            if (act.drum.lanes[(size_t) i].midiNote == focusPitch) { stripLane = i; break; }
    repaint();
    if (onFocusChanged) onFocusChanged();
}

void ActGridComponent::setFocus (int absStep, int noteIdx)
{
    const auto& act = project.acts[(size_t) currentActIndex];
    focusStep = (absStep >= 0 && absStep < kMaxCols) ? absStep : -1;
    focusNoteIdx = -1;
    focusPitch   = -1;
    if (focusStep >= 0 && noteIdx >= 0 && noteIdx < (int) act.steps[(size_t) focusStep].notes.size())
    {
        focusNoteIdx = noteIdx;
        focusPitch   = act.steps[(size_t) focusStep].notes[(size_t) noteIdx].pitch;
    }
    notifyFocus();
}

void ActGridComponent::clearFocus()
{
    focusStep = focusNoteIdx = focusPitch = -1;
    notifyFocus();
}

std::function<void (std::function<void (gridtheory::GridStep&)>)> ActGridComponent::stepEditor (int absStep)
{
    return [safe = juce::Component::SafePointer<ActGridComponent> (this), actIdx = currentActIndex, absStep]
           (std::function<void (GridStep&)> edit)
    {
        if (safe == nullptr || safe->currentActIndex != actIdx || absStep < 0 || absStep >= 64) return;
        auto step = safe->project.acts[(size_t) actIdx].steps[(size_t) absStep];
        edit (step);
        if (safe->onBeginEdit) safe->onBeginEdit();
        {
            ScopedStateLock sl (safe->stateLock);
            std::swap (safe->project.acts[(size_t) actIdx].steps[(size_t) absStep], step);
        }
        safe->repaint();
        safe->notifyGridChanged();
    };
}

int ActGridComponent::stepEdgeAt (juce::Point<int> p) const
{
    const int cw = columnWidth(), x = p.x - labelColumnWidth();
    if (cw < 14 || x < cw / 2 || ! conditionStripArea().contains (p)) return -1;
    const int edge = (x + cw / 2) / cw;                   // the boundary nearest the pointer
    if (std::abs (x - edge * cw) > 3 || edge > colCount()) return -1;
    return juce::jmin (63, edge - 1 + pageStep0());
}

void ActGridComponent::showConditionMenu (int absStep, juce::Point<int> screenPos)
{
    const int actIdx = currentActIndex;
    if (absStep < 0 || absStep >= kMaxCols) return;
    const auto current = project.acts[(size_t) actIdx].steps[(size_t) absStep].trig;

    juce::PopupMenu menu;
    menu.addSectionHeader ("Step " + juce::String (absStep + 1) + " condition");

    juce::Component::SafePointer<ActGridComponent> safe (this);
    gridtheory::addTrigConditionItems (menu, current,
        [safe, actIdx, absStep] (TrigCondition tc)
        {
            if (safe == nullptr) return;
            if (safe->onBeginEdit) safe->onBeginEdit();
            {
                ScopedStateLock sl (safe->stateLock);
                safe->project.acts[(size_t) actIdx].steps[(size_t) absStep].trig = tc;
            }
            safe->repaint();
            safe->notifyGridChanged();
        }, &project.acts[(size_t) actIdx]);

    menu.addSeparator();
    const auto edit = stepEditor (absStep);
    gridtheory::addStepTimingItems (menu, project.acts[(size_t) actIdx], absStep, edit);

    menu.addSeparator();
    juce::PopupMenu chance;
    addChanceItems (chance);
    menu.addSubMenu ("Chance rolls for this Act", chance, true, nullptr,
                     project.acts[(size_t) actIdx].chanceLoop > 0);

    menu.showMenuAsync (juce::PopupMenu::Options()
                        .withTargetComponent (this)
                        .withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }));
}

void ActGridComponent::addChanceItems (juce::PopupMenu& menu)
{
    const int actIdx = currentActIndex;
    const auto& act  = project.acts[(size_t) actIdx];
    juce::Component::SafePointer<ActGridComponent> safe (this);

    // loop < 0 = re-roll (new seed, keep the loop length).
    auto set = [safe, actIdx] (int loop)
    {
        if (safe == nullptr) return;
        // The new seed is drawn here on the message thread, never in the
        // engine (getSystemRandom is not thread-safe).
        const auto seed = (juce::uint32) juce::Random::getSystemRandom().nextInt();
        if (safe->onBeginEdit) safe->onBeginEdit();
        {
            ScopedStateLock sl (safe->stateLock);
            auto& a = safe->project.acts[(size_t) actIdx];
            if (loop < 0) a.chanceSeed = seed;
            else          a.chanceLoop = loop;
        }
        safe->repaint();
        safe->notifyGridChanged();
    };

    menu.addSectionHeader ("Chance trigs, note chance, velocity jitter");
    menu.addItem ("Free: new rolls every pass", true, act.chanceLoop == 0, [set] { set (0); });
    for (int n : kChanceLoopChoices)
        menu.addItem (n == 1 ? juce::String ("Lock: same rolls every pass")
                             : "Lock: repeat every " + juce::String (n) + " passes",
                      true, act.chanceLoop == n, [set, n] { set (n); });
    menu.addSeparator();
    menu.addItem ("Re-roll (new seed)", act.chanceLoop > 0, false, [set] { set (-1); });
}

void ActGridComponent::showChanceMenu (juce::Point<int> screenPos)
{
    juce::PopupMenu menu;
    addChanceItems (menu);
    menu.showMenuAsync (juce::PopupMenu::Options()
                        .withTargetComponent (this)
                        .withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }));
}

void ActGridComponent::promptRenameDrumLane (int laneIdx)
{
    auto& act = project.acts[(size_t) currentActIndex];
    if (laneIdx < 0 || laneIdx >= (int) act.drum.lanes.size()) return;
    auto currentName = act.drum.lanes[(size_t) laneIdx].name;

    // AlertWindow with a text editor — picked up automatically by the shared
    // LookAndFeel so it matches the plugin palette.
    auto* aw = new juce::AlertWindow ("Rename lane",
                                      "Enter a new name for this drum lane:",
                                      juce::AlertWindow::NoIcon);
    aw->addTextEditor ("name", currentName);
    aw->addButton ("OK",     1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    aw->enterModalState (true,
        juce::ModalCallbackFunction::create (
            [safe = juce::Component::SafePointer<ActGridComponent> (this), aw, laneIdx] (int result)
            {
                // A DAW can close the plugin editor while this modal is still
                // open, which destroys this component. The old callback held a
                // raw `this` and would then touch the stateLock reference
                // member, repaint() and the onGridChanged std::function on
                // freed memory. The window itself is still deleted on this
                // path, exactly as before, so the bail-out cannot leak it.
                if (safe == nullptr) { delete aw; return; }

                if (result == 1)
                {
                    auto newName = aw->getTextEditorContents ("name").trim();
                    if (newName.isNotEmpty())
                    {
                        {
                            ScopedStateLock sl (safe->stateLock);
                            auto& a = safe->project.acts[(size_t) safe->currentActIndex];
                            if (laneIdx < (int) a.drum.lanes.size())
                                a.drum.lanes[(size_t) laneIdx].name = newName;
                        }
                        safe->repaint();
                        safe->notifyGridChanged();
                    }
                }
                delete aw;
            }),
        true);
}

void ActGridComponent::promptCustomDrumNote (int laneIdx)
{
    auto& act = project.acts[(size_t) currentActIndex];
    if (laneIdx < 0 || laneIdx >= (int) act.drum.lanes.size()) return;

    // Pre-fill with the chromatic name (e.g. "C1") rather than the raw MIDI
    // number — drummers think in note names. We still accept either format
    // when parsing.
    auto current = chromaticNoteName (act.drum.lanes[(size_t) laneIdx].midiNote);

    auto* aw = new juce::AlertWindow ("MIDI note",
                                      "MIDI note for this lane (e.g. C1, F#3, or 36-127):",
                                      juce::AlertWindow::NoIcon);
    aw->addTextEditor ("note", current);
    aw->addButton ("OK",     1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    aw->enterModalState (true,
        juce::ModalCallbackFunction::create (
            [safe = juce::Component::SafePointer<ActGridComponent> (this), aw, laneIdx] (int result)
            {
                // Same hazard as promptRenameDrumLane: closing the editor
                // while this modal is up destroys the component, and the old
                // raw `this` capture then dereferenced freed memory for the
                // stateLock reference member, repaint() and onGridChanged.
                // `delete aw` still runs on every path, unchanged.
                if (safe == nullptr) { delete aw; return; }

                if (result == 1)
                {
                    auto raw = aw->getTextEditorContents ("note").trim();
                    int n = parseNoteOrNumber (raw);
                    if (n >= 0)
                    {
                        safe->changeLaneNote (laneIdx, juce::jlimit (0, 127, n));
                    }
                }
                delete aw;
            }),
        true);
}
