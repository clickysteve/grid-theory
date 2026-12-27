// LinnStrumentGrid.cpp

#include "LinnStrumentGrid.h"
#include "../ScaleUtil.h"
#include "../SeqHelpers.h"
#include "../Palette.h"
#include "../PatternEdit.h"

namespace gridtheory::linnstrument
{

using launchpad::GenAction;
using launchpad::StartKind;
using launchpad::AssistField;

// ---------------------------------------------------------------------------
// Colours
// ---------------------------------------------------------------------------

Colour nearestColour (juce::uint32 argb)
{
    // Rough sRGB of each LED colour (they are named, not measured).
    struct Ref { Colour c; int r, g, b; };
    static constexpr Ref refs[] = {
        { Red, 255, 0, 0 },     { Yellow, 255, 220, 0 }, { Green, 0, 200, 0 },  { Cyan, 0, 220, 230 },
        { Blue, 20, 40, 230 },  { Magenta, 170, 0, 220 },{ White, 255, 255, 255 }, { Orange, 255, 120, 0 },
        { Lime, 150, 230, 0 },  { Pink, 255, 0, 150 } };
    const int r = (int) ((argb >> 16) & 0xFF), g = (int) ((argb >> 8) & 0xFF), b = (int) (argb & 0xFF);
    // Greys read as white on an LED.
    if (std::abs (r - g) < 30 && std::abs (g - b) < 30 && std::abs (r - b) < 30) return White;
    Colour best = White;
    long bestD = -1;
    for (const auto& ref : refs)
    {
        const long d = (long) (r - ref.r) * (r - ref.r) + (long) (g - ref.g) * (g - ref.g) + (long) (b - ref.b) * (b - ref.b);
        if (bestD < 0 || d < bestD) { bestD = d; best = ref.c; }
    }
    return best;
}

namespace
{
    // A note's tail: a different colour from its start, since there is no dimming.
    Colour tailFor (Colour c)
    {
        switch (c)
        {
            case Cyan:    return Green;
            case Yellow:  return Orange;
            case Orange:  return Red;
            case Green:   return Lime;
            case Red:     return Pink;
            case Lime:    return Green;
            case Magenta: return Pink;
            case Pink:    return Magenta;
            case Blue:    return Cyan;
            case White:   return Cyan;
            case Off:     return Off;
        }
        return Blue;
    }

    constexpr Colour kGuide     = Blue;    // root rows on the beat, empty
    constexpr Colour kPlayhead  = White;   // playhead over an empty cell
    constexpr Colour kParamCols[launchpad::kNumNoteParams] { Yellow, Cyan, Green, Magenta, Orange, Pink, Blue, Red };
    const Mode kModes[4] = { Mode::Mono, Mode::Poly, Mode::Drum, Mode::Arp };
    constexpr int kLengths[4] = { 8, 16, 32, 64 };

    bool isPitched (Mode m)   { return m == Mode::Mono || m == Mode::Poly || m == Mode::Arp; }
    bool canGenerate (Mode m) { return m == Mode::Mono || m == Mode::Poly || m == Mode::Drum; }
    int  scaleCount (const Act& a) { return scaleDefinition (a.scale).count; }

    bool isPerNoteParam (NoteParam p)
    {
        return p == NoteParam::Velocity || p == NoteParam::Gate || p == NoteParam::Chance || p == NoteParam::Slide;
    }
    bool isRampParam (NoteParam p)
    {
        return p == NoteParam::Velocity || p == NoteParam::Gate || p == NoteParam::Chance || p == NoteParam::Nudge;
    }

    bool actHasNotes (const Act& a)
    {
        for (int s = 0; s < 64; ++s)
            if (! a.steps[(size_t) s].notes.empty()) return true;
        return false;
    }

    bool blockHasCells (const Block& b)
    {
        for (const auto& c : b.cells)
            if (c.actIndex != kBlockCellEmpty) return true;
        return false;
    }

    Colour modeColour (Mode m) { return nearestColour (palette::modeARGB (m)); }
    Colour modeColour (const Context& c, Mode m)               { return nearestColour (c.palette.modeARGB (m)); }
    Colour laneColour (const Context& c, const Act& a, int l)  { return nearestColour (c.palette.laneARGB (a, l)); }

    // The palette's roles on 10 colours. Classic keeps the original ones. A
    // themed role that snaps onto a colour already in use (a note's start or
    // tail) moves to the next free one, since there is no brightness to
    // tell them apart.
    struct LinnRoles { Colour playhead, current, playing, rec; };
    LinnRoles linnRoles (const Context& c, Colour head)
    {
        if (! c.palette.themed) return { kPlayhead, White, Lime, Red };
        const Colour tail = tailFor (head);
        auto freeOf = [] (Colour want, std::initializer_list<Colour> avoid)
        {
            for (Colour cand : { want, Green, White, Cyan, Yellow, Magenta })
            {
                bool ok = cand != Off;
                for (auto a : avoid) ok = ok && cand != a;
                if (ok) return cand;
            }
            return want;
        };
        const Colour play = freeOf (nearestColour (c.palette.playhead), { head, tail });
        const Colour cur  = freeOf (nearestColour (c.palette.current),  { head, tail, play });
        return { play, cur, play, cur };
    }
    float linnWave (const Context& c) { return 0.5f + 0.5f * std::sin (c.pulse * juce::MathConstants<float>::twoPi); }

    void set (LedFrame& f, int col, int row, uint8_t c) { f[(size_t) cellIndex (col, row)] = c; }

    float velocityOf (int v) { return juce::jlimit (0.05f, 1.0f, (float) v / 127.0f); }

    void appendCc (std::vector<Msg>& out, int channel, int cc, int value)
    {
        out.push_back ({ (uint8_t) (0xB0 | ((channel - 1) & 0x0F)), (uint8_t) (cc & 0x7F), (uint8_t) (value & 0x7F) });
    }
}

const char* gridViewName (GridView v)
{
    switch (v)
    {
        case GridView::Step: return "STEP";
        case GridView::Note: return "NOTE";
        case GridView::Keys: return "KEYS";
    }
    return "";
}

// ---------------------------------------------------------------------------
// Messages
// ---------------------------------------------------------------------------

void appendEnterUserFirmware (std::vector<Msg>& out) { appendNrpn (out, 1, kNrpnUserFirmware, 1); }
void appendLeaveUserFirmware (std::vector<Msg>& out) { appendNrpn (out, 1, kNrpnUserFirmware, 0); }
void appendQuery (std::vector<Msg>& out, int param)  { appendNrpn (out, 1, kNrpnQuery, param); }

void appendRowSetup (std::vector<Msg>& out, bool slide)
{
    for (int ch = 1; ch <= kRows; ++ch)
    {
        appendCc (out, ch, kCcSlide, slide ? 1 : 0);
        appendCc (out, ch, kCcX, 0);
        appendCc (out, ch, kCcY, 0);
        appendCc (out, ch, kCcZ, 0);
    }
}

void LedWriter::invalidateColumn (int col)
{
    if (col < 0 || col >= kMaxCols) return;
    for (int r = 0; r < kRows; ++r) sent[(size_t) cellIndex (col, r)] = 0xFF;
}

int LedWriter::update (const LedFrame& next, Size s, int maxCells, std::vector<Msg>& out)
{
    const int cols = numCols (s);
    int curCol = -1, curRow = -1, n = 0;
    // Column by column: one CC 20 per column touched, a CC 21 per row change.
    for (int c = 0; c < cols && n < maxCells; ++c)
        for (int r = 0; r < kRows && n < maxCells; ++r)
        {
            if (c == 0 && r == kGlobalSettingsRow) continue;
            const auto idx = (size_t) cellIndex (c, r);
            if (sent[idx] == next[idx]) continue;
            if (c != curCol) { appendCc (out, 1, kCcColumn, c); curCol = c; }
            if (r != curRow) { appendCc (out, 1, kCcRow, r);    curRow = r; }
            appendCc (out, 1, kCcColour, next[idx]);
            sent[idx] = next[idx];
            ++n;
        }
    return n;
}

bool LedWriter::isSent (const LedFrame& f, Size s) const
{
    for (int c = 0; c < numCols (s); ++c)
        for (int r = 0; r < kRows; ++r)
            if (! (c == 0 && r == 0) && sent[(size_t) cellIndex (c, r)] != f[(size_t) cellIndex (c, r)]) return false;
    return true;
}

// ---------------------------------------------------------------------------
// Input decoder
// ---------------------------------------------------------------------------

void InputDecoder::reset()
{
    nrpnMsb.fill (127);
    nrpnLsb.fill (127);
    dataMsb.fill (0);
    slideFrom.fill (-1);
    slideOffPending.fill (0);
}

InEvent InputDecoder::decode (const uint8_t* d, int size)
{
    InEvent e;
    if (d == nullptr || size < 3) return e;
    const int status = d[0] & 0xF0, ch = d[0] & 0x0F;
    const int d1 = d[1] & 0x7F, d2 = d[2] & 0x7F;

    if (status == 0xB0)
    {
        switch (d1)
        {
            case 99:  nrpnMsb[(size_t) ch] = d2; return e;
            case 98:  nrpnLsb[(size_t) ch] = d2; return e;
            case 6:   dataMsb[(size_t) ch] = d2; return e;
            case 101: case 100: nrpnMsb[(size_t) ch] = nrpnLsb[(size_t) ch] = 127; return e;
            case 38:
            {
                if (nrpnMsb[(size_t) ch] == 127 && nrpnLsb[(size_t) ch] == 127) return e;
                const int param = (nrpnMsb[(size_t) ch] << 7) | nrpnLsb[(size_t) ch];
                const int value = (dataMsb[(size_t) ch] << 7) | d2;
                if (param == kNrpnUserFirmware) { e.type = InEvent::Type::ModeChanged; e.value = value; }
                else if (param == kNrpnModel)   { e.type = InEvent::Type::ModelReply;  e.value = value; }
                return e;
            }
            case kCcSlideFrom:
                if (ch < kRows) slideFrom[(size_t) ch] = d2;
                return e;
            default: return e;
        }
    }

    const bool on  = status == 0x90 && d2 > 0;
    const bool off = status == 0x80 || (status == 0x90 && d2 == 0);
    if ((! on && ! off) || ch >= kRows || d1 >= kMaxCols) return e;
    e.row = ch;
    e.col = d1;

    if (on)
    {
        e.velocity = d2;
        if (slideFrom[(size_t) ch] >= 0)
        {
            // The Note On after CC 119: the finger moved here from slideFrom.
            e.type = InEvent::Type::Slide;
            e.fromCol = slideFrom[(size_t) ch];
            slideOffPending[(size_t) ch] |= 1u << (unsigned) e.fromCol;
            slideFrom[(size_t) ch] = -1;
        }
        else e.type = InEvent::Type::Press;
        return e;
    }

    // The Note Off that completes a slide (velocity = the new column) is
    // not a release: the finger is still down, one cell over.
    if ((slideOffPending[(size_t) ch] >> (unsigned) d1) & 1u)
    {
        slideOffPending[(size_t) ch] &= ~(1u << (unsigned) d1);
        return e;
    }
    e.type = InEvent::Type::Release;
    return e;
}

// ---------------------------------------------------------------------------
// Surface geometry
// ---------------------------------------------------------------------------

int GridSurface::pageCount (const Act& a) const { return (actLength (a) + kSteps - 1) / kSteps; }

int GridSurface::stepRowPitch (const Act& a, int actIdx, int row) const
{
    const int base = rowBase[(size_t) actIdx] == kUnset ? 0 : rowBase[(size_t) actIdx];
    if (a.mode == Mode::Drum)
    {
        const int lane = base + row;
        return (lane >= 0 && lane < (int) a.drum.lanes.size()) ? a.drum.lanes[(size_t) lane].midiNote : -1;
    }
    if (a.mode == Mode::Chord) return -1;   // legacy Chord Acts: edit them on screen
    const int p = rawSemitoneForRow (a.scale, a.key, base + row, 0);
    return (p >= 0 && p <= 127) ? p : -1;
}

int GridSurface::defaultKeysBase (const Act& a) const
{
    return 36 + ((a.key % 12) + 12) % 12;   // C2 + key: our choice (see the header)
}

int GridSurface::keysPitch (const Project& proj, int actIdx, int row, int col) const
{
    if (actIdx < 0 || actIdx >= (int) proj.acts.size() || row < 0 || row >= kRows || col < 1 || col > playCols (size))
        return -1;
    const auto& a = proj.acts[(size_t) actIdx];
    if (a.mode == Mode::Drum)
    {
        const int base = rowBase[(size_t) actIdx] == kUnset ? 0 : rowBase[(size_t) actIdx];
        const int lane = base + row;
        return (lane >= 0 && lane < (int) a.drum.lanes.size()) ? a.drum.lanes[(size_t) lane].midiNote : -1;
    }
    const int base = keysBase[(size_t) actIdx] == kUnset ? defaultKeysBase (a) : keysBase[(size_t) actIdx];
    const int p = base + row * 5 + (col - 1);
    return (p >= 0 && p <= 127) ? p : -1;
}

void GridSurface::clampRowBase (const Project& proj, int actIdx)
{
    const auto& a = proj.acts[(size_t) actIdx];
    auto& b = rowBase[(size_t) actIdx];
    if (a.mode == Mode::Drum || ! isPitched (a.mode))
    {
        b = juce::jlimit (0, juce::jmax (0, (int) a.drum.lanes.size() - kRows), b);
        return;
    }
    while (rawSemitoneForRow (a.scale, a.key, b, 0) < 0) ++b;
    while (b > 0 && rawSemitoneForRow (a.scale, a.key, b + kRows - 1, 0) > 127) --b;
}

void GridSurface::recentre (const Project& proj, int actIdx)
{
    const auto& a = proj.acts[(size_t) actIdx];
    auto& b = rowBase[(size_t) actIdx];
    if (! isPitched (a.mode)) { b = 0; clampRowBase (proj, actIdx); return; }

    int lo = 1000, hi = -1000;
    for (int s = 0; s < actLength (a); ++s)
        for (const auto& n : a.steps[(size_t) s].notes)
        {
            const int r = rowForPitch (a.scale, a.key, n.pitch, 0);
            lo = juce::jmin (lo, r);
            hi = juce::jmax (hi, r);
        }
    if (hi >= lo) b = hi - lo < kRows ? (lo + hi) / 2 - 3 : lo;
    else          b = rowForPitch (a.scale, a.key, 60, 0) - 2;   // around middle C
    clampRowBase (proj, actIdx);
}

void GridSurface::sync (const Project& proj, const Context& ctx)
{
    const int act = juce::jlimit (0, (int) proj.acts.size() - 1, ctx.focusAct);
    const auto& a = proj.acts[(size_t) act];
    arpShown = a.mode == Mode::Arp;
    if (act != lastAct)
    {
        holds.clear();
        page = 0;
        lastAct = act;
    }
    // A mode change (Poly -> Drum, say) makes the old rows meaningless.
    if (rowBase[(size_t) act] == kUnset || modeSeen[(size_t) act] != (int) a.mode) recentre (proj, act);
    else                                                                         clampRowBase (proj, act);
    modeSeen[(size_t) act] = (int) a.mode;

    if (follow && ctx.playing && ctx.playStep >= 0 && view != GridView::Keys && holds.empty())
        page = ctx.playStep / kSteps;
    page = juce::jlimit (0, pageCount (a) - 1, page);
    noteLane = juce::jlimit (0, juce::jmax (0, (int) a.drum.lanes.size() - 1), noteLane);
    if (! launchpad::noteParamAvailable (a, noteParam)) noteParam = NoteParam::Velocity;
}

GridSurface::Hold* GridSurface::findHold (int cell)
{
    for (auto& h : holds) if (h.cell == cell) return &h;
    return nullptr;
}

void GridSurface::dropHold (int cell)
{
    holds.erase (std::remove_if (holds.begin(), holds.end(), [cell] (const Hold& h) { return h.cell == cell; }),
                 holds.end());
}

void GridSurface::scroll (const Project& proj, const Context& ctx, int rows)
{
    const int act = ctx.focusAct;
    const auto& a = proj.acts[(size_t) act];
    if (view == GridView::Keys && a.mode != Mode::Drum)
    {
        auto& kb = keysBase[(size_t) act];
        if (kb == kUnset) kb = defaultKeysBase (a);
        kb = juce::jlimit (0, 120, kb + rows);
        return;
    }
    if (view == GridView::Note)
    {
        if (a.mode == Mode::Drum && ! a.drum.lanes.empty())
            noteLane = juce::jlimit (0, (int) a.drum.lanes.size() - 1, noteLane + (rows > 0 ? 1 : -1));
        return;
    }
    rowBase[(size_t) act] += rows;
    clampRowBase (proj, act);
}

launchpad::Surface::Window GridSurface::window (const Project& proj, const Context& ctx) const
{
    launchpad::Surface::Window w;
    const int act = juce::jlimit (0, (int) proj.acts.size() - 1, ctx.focusAct);
    const auto& a = proj.acts[(size_t) act];
    if (view == GridView::Keys || isMenuShown() || a.mode == Mode::Chord) return w;
    w.valid = true;
    w.act = act;
    w.stepBegin = page * kSteps;
    w.stepCount = juce::jmax (1, juce::jmin (kSteps, actLength (a) - page * kSteps));
    w.rowLo = rowBase[(size_t) act] == kUnset ? 0 : rowBase[(size_t) act];
    w.rowCount = kRows;
    w.drum = a.mode == Mode::Drum;
    w.columnsOnly = view == GridView::Note;
    return w;
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

void GridSurface::handle (const Project& proj, const Context& ctx, const InEvent& e, std::vector<Command>& out)
{
    switch (e.type)
    {
        case InEvent::Type::Press:   press   (proj, ctx, e.col, e.row, e.velocity, out); break;
        case InEvent::Type::Release: release (proj, ctx, e.col, e.row, out); break;
        case InEvent::Type::Slide:   slide   (proj, ctx, e.row, e.fromCol, e.col, e.velocity, out); break;
        case InEvent::Type::None:
        case InEvent::Type::ModeChanged:
        case InEvent::Type::ModelReply:  break;
    }
}

void GridSurface::press (const Project& proj, const Context& ctx, int col, int row, int vel, std::vector<Command>& out)
{
    if (row < 0 || row >= kRows || col < 0 || col >= numCols (size)) return;
    pressed[(size_t) cellIndex (col, row)] = true;
    if (col == 0) { pressSwitch (proj, ctx, row, true, out); return; }

    const int c = col - 1;   // 0-based playing column
    if (undoHeld) { out.push_back ({ Command::Type::Redo }); return; }
    if (navHeld)  { if (c < kSteps) pressNav (proj, ctx, c, row, out); return; }
    if (isMenuShown())
    {
        menuUsed = true;
        if (c < kSteps) pressMenu (proj, ctx, c, row, out);
        return;
    }
    switch (view)
    {
        case GridView::Step: if (c < kSteps) pressStep (proj, ctx, c, row, vel, out); break;
        case GridView::Note: if (c < kSteps) pressNote (proj, ctx, c, row, out); break;
        case GridView::Keys: break;   // played on the MIDI thread by the hub; lit from `pressed`
    }
}

void GridSurface::release (const Project& proj, const Context& ctx, int col, int row, std::vector<Command>& out)
{
    if (row < 0 || row >= kRows || col < 0 || col >= kMaxCols) return;
    pressed[(size_t) cellIndex (col, row)] = false;
    if (col == 0) { pressSwitch (proj, ctx, row, false, out); return; }
    const int cell = cellIndex (col, row);
    if (actHold == cell) actHold = -1;
    if (auto* h = findHold (cell))
    {
        if (h->pendingRemove && ! h->used && view == GridView::Step)
            out.push_back ({ Command::Type::RemoveNote, ctx.focusAct, h->removeStep, h->pitch });
        dropHold (cell);
    }
}

void GridSurface::slide (const Project& proj, const Context& ctx, int row, int from, int to, int vel,
                         std::vector<Command>& out)
{
    if (row < 0 || row >= kRows || to < 0 || to >= numCols (size)) return;
    const int fromCell = (from >= 0 && from < kMaxCols) ? cellIndex (from, row) : -1;
    auto* h = fromCell >= 0 ? findHold (fromCell) : nullptr;

    // STEP: sliding a held note sets its length (the start stays put).
    if (h != nullptr && view == GridView::Step && ! isMenuShown() && ! navHeld && from >= 1 && to >= 1 && h->pitch >= 0)
    {
        const auto& a = proj.acts[(size_t) ctx.focusAct];
        const int origin = h->pendingRemove ? h->removeStep : h->step;
        const int end = juce::jmin (page * kSteps + (to - 1), actLength (a) - 1);
        const int len = juce::jmax (1, end - origin + 1);
        Command c { Command::Type::SetNoteLength, ctx.focusAct, origin, h->pitch, len };
        c.velocity = velocityOf (vel);
        out.push_back (c);
        h->used = true;
        h->cell = cellIndex (to, row);
        pressed[(size_t) fromCell] = false;
        pressed[(size_t) h->cell] = true;
        return;
    }
    // Anywhere else a slide is a release and a press.
    if (from >= 0) release (proj, ctx, from, row, out);
    press (proj, ctx, to, row, vel, out);
}

void GridSurface::pressSwitch (const Project&, const Context& ctx, int row, bool down, std::vector<Command>& out)
{
    switch (row)
    {
        case kSplitRow:   if (down) out.push_back ({ Command::Type::ToggleRec }); break;
        case kSwitch2Row: undoHeld = down; if (down) out.push_back ({ Command::Type::Undo }); break;
        case kSwitch1Row: clearHeld = down; break;
        case kOctaveRow:  navHeld = down; if (down) holds.clear(); break;
        case kVolumeRow:
            if (down)
            {
                if (menuLatched) { menuLatched = false; menuClosingPress = true; break; }
                menuDown = true;
                menuUsed = false;
                holds.clear();
            }
            else
            {
                if (menuClosingPress) { menuClosingPress = false; break; }
                if (menuDown && ! menuUsed) menuLatched = true;   // a plain tap keeps it open
                menuDown = false;
                actHold = -1;
            }
            break;
        case kPresetRow:
            if (down)
            {
                menuLatched = false;
                if (view == GridView::Keys) setView (padView);
                else { padView = view; setView (GridView::Keys); }
            }
            break;
        case kPerSplitRow:
            if (down)
            {
                menuLatched = false;
                setView (view == GridView::Step ? GridView::Note : GridView::Step);
                padView = view;
            }
            break;
        default: break;
    }
    juce::ignoreUnused (ctx);
}

void GridSurface::pressStep (const Project& proj, const Context& ctx, int c, int row, int vel, std::vector<Command>& out)
{
    const int actIdx = ctx.focusAct;
    const auto& a = proj.acts[(size_t) actIdx];
    const int step = page * kSteps + c;
    if (step >= actLength (a)) return;
    if (clearHeld) { out.push_back ({ Command::Type::ClearStep, actIdx, step }); return; }

    const int pitch = stepRowPitch (a, actIdx, row);
    if (pitch < 0) return;
    const int base = rowBase[(size_t) actIdx] == kUnset ? 0 : rowBase[(size_t) actIdx];
    const float v = velocityOf (vel);
    const int cell = cellIndex (c + 1, row);

    if (a.mode == Mode::Drum) noteLane = base + row;

    // Poly with chord assist: stamp the chord, a press on a note clears the step.
    if (a.mode == Mode::Poly && proj.chordAssistOn)
    {
        const int rootRow = base + row;
        if (launchpad::coveringOrigin (a, step, pitch) >= 0)
        {
            out.push_back ({ Command::Type::ClearStep, actIdx, step });
            return;
        }
        Command s { Command::Type::StampChord, actIdx, step, pitch, rootRow };
        s.velocity = v;
        out.push_back (s);
        for (int off : chordAssistRowOffsets (proj.chordAssistVoicing, proj.chordAssistInversion, a.scale))
        {
            const int p = rawSemitoneForRow (a.scale, a.key, rootRow + off, 0);
            if (p < 0 || p > 127) continue;
            Command au { Command::Type::Audition, actIdx, step, p };
            au.velocity = v;
            out.push_back (au);
        }
        return;
    }

    // Hold a note and press further right on its row: its length.
    for (auto& h : holds)
    {
        if (h.pitch != pitch || h.step >= step) continue;
        const int origin = h.pendingRemove ? h.removeStep : h.step;
        Command l { Command::Type::SetNoteLength, actIdx, origin, pitch, step - origin + 1 };
        l.velocity = v;
        out.push_back (l);
        h.used = true;
        return;
    }

    Hold h;
    h.cell = cell;
    h.step = step;
    h.pitch = pitch;
    const int origin = launchpad::coveringOrigin (a, step, pitch);
    if (origin >= 0)
    {
        h.pendingRemove = true;
        h.removeStep = origin;
    }
    else
    {
        Command n { Command::Type::AddNote, actIdx, step, pitch };
        n.velocity = v;
        out.push_back (n);
        Command au { Command::Type::Audition, actIdx, step, pitch };
        au.velocity = v;
        out.push_back (au);
    }
    holds.push_back (h);
}

void GridSurface::pressNote (const Project& proj, const Context& ctx, int c, int row, std::vector<Command>& out)
{
    const int actIdx = ctx.focusAct;
    const auto& a = proj.acts[(size_t) actIdx];

    if (row == kRows - 1)   // the parameter row
    {
        if (c < launchpad::kNumNoteParams)
        {
            const auto p = (NoteParam) c;
            if (! launchpad::noteParamAvailable (a, p)) return;
            noteParam = p;
            holds.clear();
        }
        else if (a.mode == Mode::Drum && c == kSteps - 2) scroll (proj, ctx, -1);
        else if (a.mode == Mode::Drum && c == kSteps - 1) scroll (proj, ctx, +1);
        return;
    }

    const int level = row + 1;   // rows 0..6 = levels 1..7
    const int step = page * kSteps + c;
    if (launchpad::arpKeysPage (a, noteParam))
    {
        if (const int p = launchpad::arpKeyPitch (a, row, c, kSteps); p >= 0) out.push_back ({ Command::Type::ToggleArpKey, actIdx, 0, p });
        return;
    }
    if (step >= actLength (a)) return;
    if (! launchpad::noteParamAvailable (a, noteParam)) return;

    const int filter = (a.mode == Mode::Drum && ! a.drum.lanes.empty())
                           ? a.drum.lanes[(size_t) juce::jlimit (0, (int) a.drum.lanes.size() - 1, noteLane)].midiNote : -1;
    auto stepHasTarget = [&] (int s)
    {
        for (const auto& n : a.steps[(size_t) s].notes)
            if (filter < 0 || n.pitch == filter) return true;
        return false;
    };
    auto setParam = [&] (int s, float v, bool toggle)
    {
        if (isPerNoteParam (noteParam) && ! stepHasTarget (s)) return;
        Command cmd { Command::Type::SetStepParam, actIdx, s, filter, (int) noteParam };
        cmd.f = v;
        cmd.flag = toggle;
        out.push_back (cmd);
    };

    if (clearHeld)
    {
        float def = 0.0f;
        switch (noteParam)
        {
            case NoteParam::Velocity: def = 0.8f;  break;
            case NoteParam::Gate:     def = 0.95f; break;
            case NoteParam::Chance:   def = 1.0f;  break;
            case NoteParam::Ratchet:  def = 1.0f;  break;
            case NoteParam::Cond:     def = 1.0f;  break;
            case NoteParam::Nudge:
            case NoteParam::Slide:
            case NoteParam::Mute:     def = 0.0f;  break;
        }
        setParam (step, def, false);
        return;
    }

    if (isRampParam (noteParam))
        for (auto& h : holds)
        {
            if (h.step < 0 || h.step == step) continue;
            const float va = launchpad::noteLevelValue (noteParam, h.level);
            const float vb = launchpad::noteLevelValue (noteParam, level);
            const int lo = juce::jmin (h.step, step), hi = juce::jmax (h.step, step);
            for (int s = lo; s <= hi; ++s)
            {
                const float t = (float) (s - h.step) / (float) (step - h.step);
                setParam (s, va + (vb - va) * t, false);
            }
            h.used = true;
            return;
        }

    const bool toggle = noteParam == NoteParam::Slide || noteParam == NoteParam::Mute;
    setParam (step, launchpad::noteLevelValue (noteParam, level), toggle);

    Hold h;
    h.cell = cellIndex (c + 1, row);
    h.step = step;
    h.level = level;
    holds.push_back (h);
}

void GridSurface::pressNav (const Project& proj, const Context& ctx, int c, int row, std::vector<Command>& out)
{
    const int actIdx = ctx.focusAct;
    const auto& a = proj.acts[(size_t) actIdx];
    const int octave = a.mode == Mode::Drum ? kRows : (view == GridView::Keys ? 12 : juce::jmax (1, scaleCount (a)));
    switch (row)
    {
        case 7:
            if (c < 4 && c < pageCount (a)) { page = c; follow = false; }
            else if (c == kSteps - 1) follow = ! follow;
            break;
        case 6: scroll (proj, ctx, +octave); break;
        case 5: scroll (proj, ctx, +1); break;
        case 4:
            if (view == GridView::Keys) keysBase[(size_t) actIdx] = kUnset;
            else recentre (proj, actIdx);
            break;
        case 3: scroll (proj, ctx, -1); break;
        case 2: scroll (proj, ctx, -octave); break;
        case 0:
            out.push_back ({ Command::Type::SetActLength, actIdx, 0, 0, juce::jlimit (1, 64, page * kSteps + c + 1) });
            break;
        default: break;
    }
}

void GridSurface::pressMenu (const Project& proj, const Context& ctx, int c, int row, std::vector<Command>& out)
{
    const int actIdx = ctx.focusAct;
    const auto& a = proj.acts[(size_t) actIdx];
    auto cmd = [&] (Command::Type t, int value = 0) { out.push_back ({ t, actIdx, 0, 0, value }); };
    auto closeTo = [&] (GridView v) { menuLatched = false; menuDown = false; setView (v); if (v != GridView::Keys) padView = v; };

    switch (row)
    {
        case 7:   // Acts: press = focus, hold one + press another = copy
            if (c >= (int) proj.acts.size()) return;
            if (actHold >= 0)
            {
                const int src = (actHold % kMaxCols) - 1;
                if (src != c && src >= 0) out.push_back ({ Command::Type::CopyAct, src, 0, 0, c });
                return;
            }
            actHold = cellIndex (c + 1, row);
            out.push_back ({ Command::Type::SelectAct, 0, 0, 0, c });
            return;

        case 6:
            if (c < (int) proj.blocks.size()) out.push_back ({ Command::Type::SelectBlock, 0, 0, 0, c });
            return;

        case 5:
            if (c < 4)                                   cmd (Command::Type::SetMode, (int) kModes[c]);
            else if (c >= 5 && c <= 8)                   cmd (Command::Type::SetActLength, kLengths[c - 5]);
            else if (c >= 10 && c - 10 < (int) launchpad::kActRates.size())
                cmd (Command::Type::SetActRate, launchpad::kActRates[(size_t) (c - 10)]);
            return;

        case 4:
            switch (c)
            {
                case 0:  if (ctx.canUndo) out.push_back ({ Command::Type::Undo }); break;
                case 1:  if (ctx.canRedo) out.push_back ({ Command::Type::Redo }); break;
                case 3:  cmd (Command::Type::DuplicateAct); break;
                case 4:  cmd (Command::Type::HalveAct); break;
                case 6:  out.push_back ({ Command::Type::ToggleSeq }); break;
                case 7:  out.push_back ({ Command::Type::ToggleSong }); break;
                case 8:  { Command f { Command::Type::SetFill }; f.flag = ! ctx.fill; out.push_back (f); break; }
                case 9:  out.push_back ({ Command::Type::ToggleMute }); break;
                case 11: cmd (Command::Type::ClearAct); break;
                case 12: case 13: case 14: case 15:
                    cmd (Command::Type::StartFrom, (int) (StartKind) (c - 12));
                    break;
                default: break;
            }
            return;

        case 3:
        {
            const bool drum = a.mode == Mode::Drum;
            switch (c)
            {
                case 0: if (canGenerate (a.mode)) cmd (Command::Type::Gen, (int) GenAction::Dice); break;
                case 1: if (canGenerate (a.mode)) cmd (Command::Type::Gen, (int) GenAction::Next); break;
                case 2: cmd (Command::Type::Gen, (int) (drum ? GenAction::Thin : GenAction::OctDown)); break;
                case 3: cmd (Command::Type::Gen, (int) (drum ? GenAction::Thicken : GenAction::OctUp)); break;
                case 4: cmd (Command::Type::Gen, (int) GenAction::Mutate); break;
                case 5: cmd (Command::Type::Gen, (int) GenAction::Humanize); break;
                case 6: cmd (Command::Type::Gen, (int) GenAction::RotLeft); break;
                case 7: cmd (Command::Type::Gen, (int) GenAction::RotRight); break;
                // Off, then two pads that step through the ways of following.
                case 9:  if (! drum) cmd (Command::Type::SetChordFollow, kFollowOff); break;
                case 10: if (! drum) cmd (Command::Type::SetChordFollow, a.chordFollow == kFollowTranspose ? kFollowSnap : kFollowTranspose); break;
                case 11: if (! drum) cmd (Command::Type::SetChordFollow, a.chordFollow == kFollowSmooth ? kFollowRoot : a.chordFollow == kFollowRoot ? kFollowPedal : kFollowSmooth); break;
                case 12: if (a.mode == Mode::Poly || proj.chordTrackAct == actIdx) cmd (Command::Type::ToggleChordTrack); break;
                case 14: cmd (Command::Type::SetOctave, a.octaveTranspose - 1); break;
                case 15: cmd (Command::Type::SetOctave, a.octaveTranspose + 1); break;
                default: break;
            }
            return;
        }

        case 2:
            if (c < launchpad::kNumNoteParams)
            {
                const auto p = (NoteParam) c;
                if (! launchpad::noteParamAvailable (a, p)) return;
                noteParam = p;
                closeTo (GridView::Note);
            }
            else if (c == 9)
            {
                Command as { Command::Type::SetAssist };
                as.arg = (int) AssistField::On;
                as.value = proj.chordAssistOn ? 0 : 1;
                out.push_back (as);
            }
            else if (c >= 10 && c <= 14)
            {
                Command as { Command::Type::SetAssist };
                as.arg = (int) AssistField::Voicing;
                as.value = c - 10;
                out.push_back (as);
            }
            else if (c == 15)
            {
                Command as { Command::Type::SetAssist };
                as.arg = (int) AssistField::Inversion;
                as.value = (juce::jlimit (0, 2, proj.chordAssistInversion) + 1) % 3;
                out.push_back (as);
            }
            return;

        case 1:
            if (c < 12) cmd (Command::Type::SetKey, c);
            else if (c == 13 || c == 14)
            {
                const int n = (int) launchpad::kScalePads.size();
                int idx = 0;
                for (int i = 0; i < n; ++i) if (launchpad::kScalePads[(size_t) i] == a.scale) idx = i;
                idx = ((idx + (c == 14 ? 1 : -1)) % n + n) % n;
                cmd (Command::Type::SetScale, (int) launchpad::kScalePads[(size_t) idx]);
            }
            return;

        case 0:
            if (c == 0) closeTo (GridView::Step);
            else if (c == 1) closeTo (GridView::Note);
            else if (c == 2) closeTo (GridView::Keys);
            else if (c >= 5 && c < 5 + kNumSeqViews) out.push_back ({ Command::Type::SetSeqView, 0, 0, 0, c - 5 });   // the screen
            else if (c == kSteps - 1) follow = ! follow;
            return;

        default: return;
    }
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------

void GridSurface::render (const Project& proj, const Context& ctx, LedFrame& f) const
{
    f.fill (Off);
    if (navHeld)            renderNav  (proj, ctx, f);
    else if (isMenuShown()) renderMenu (proj, ctx, f);
    else switch (view)
    {
        case GridView::Step: renderStep (proj, ctx, f); break;
        case GridView::Note: renderNote (proj, ctx, f); break;
        case GridView::Keys: renderKeys (proj, ctx, f); break;
    }
    renderSwitches (ctx, f);
}

void GridSurface::renderSwitches (const Context& ctx, LedFrame& f) const
{
    set (f, 0, kSplitRow,    ctx.recArmed ? Red : Off);
    set (f, 0, kSwitch2Row,  undoHeld ? White : (ctx.canUndo ? Yellow : Off));
    set (f, 0, kSwitch1Row,  clearHeld ? White : Orange);
    set (f, 0, kOctaveRow,   navHeld ? White : Blue);
    set (f, 0, kVolumeRow,   isMenuShown() ? White : Cyan);
    set (f, 0, kPresetRow,   view == GridView::Keys ? Magenta : Off);
    set (f, 0, kPerSplitRow, view == GridView::Step ? Green : view == GridView::Note ? Lime : Off);
}

void GridSurface::renderStep (const Project& proj, const Context& ctx, LedFrame& f) const
{
    const int actIdx = ctx.focusAct;
    const auto& a = proj.acts[(size_t) actIdx];
    const int len = actLength (a);
    const int base = rowBase[(size_t) actIdx] == kUnset ? 0 : rowBase[(size_t) actIdx];
    const Colour modeCol = modeColour (ctx, a.mode);
    // No brightness: "might not play" and the Inspector's note blink instead
    // of pulsing (one cycle per two beats, from the hub's pulse).
    const bool blinkLow = linnWave (ctx) < 0.35f;
    const bool blinkHigh = linnWave (ctx) > 0.5f;

    for (int row = 0; row < kRows; ++row)
    {
        const int pitch = stepRowPitch (a, actIdx, row);
        if (pitch < 0) continue;
        const bool drum = a.mode == Mode::Drum;
        const int lane = base + row;
        const Colour head = drum ? laneColour (ctx, a, lane) : modeCol;
        const Colour tail = tailFor (head);
        const auto roles = linnRoles (ctx, head);
        const bool rootRow = ! drum && ((pitch - a.key) % 12 + 12) % 12 == 0;
        const int rowLen = (drum && lane < (int) a.drum.lanes.size())
                               ? juce::jmin (len, laneLength (a, a.drum.lanes[(size_t) lane])) : len;
        const int rowPlay = launchpad::lanePlayStep (a, lane, ctx);
        for (int c = 0; c < kSteps; ++c)
        {
            const int step = page * kSteps + c;
            if (step >= rowLen) break;
            uint8_t px = Off;
            const int origin = launchpad::coveringOrigin (a, step, pitch);
            const Note* n = nullptr;
            if (origin >= 0)
                for (const auto& x : a.steps[(size_t) origin].notes)
                    if (x.pitch == pitch) { n = &x; break; }
            const bool muted = origin >= 0 && a.steps[(size_t) origin].muted;
            if (origin == step)
            {
                const bool maybe = a.steps[(size_t) step].trig.type != TrigConditionType::None
                                || (n != nullptr && n->probability < 0.999f);
                px = muted || (maybe && blinkLow) ? tail : head;
            }
            else if (origin >= 0)   px = muted ? Off : tail;
            else if (rowPlay == step) px = roles.playhead;
            else if (ctx.recCursor == step) px = roles.rec;
            else if (rootRow && step % 4 == 0) px = kGuide;
            if (origin >= 0 && origin == ctx.focusStep && pitch == ctx.focusPitch && blinkHigh)
                px = roles.current;
            set (f, c + 1, row, px);
        }
    }
}

void GridSurface::renderNote (const Project& proj, const Context& ctx, LedFrame& f) const
{
    const int actIdx = ctx.focusAct;
    const auto& a = proj.acts[(size_t) actIdx];
    const int len = actLength (a);
    const int filter = (a.mode == Mode::Drum && ! a.drum.lanes.empty())
                           ? a.drum.lanes[(size_t) juce::jlimit (0, (int) a.drum.lanes.size() - 1, noteLane)].midiNote : -1;
    const Colour pc = kParamCols[(int) noteParam];

    auto bar = [&] (int col, int level, bool fromCentre)
    {
        for (int r = 0; r < kRows - 1; ++r)
        {
            const int lv = r + 1;
            bool lit;
            if (fromCentre) lit = level >= 4 ? (lv >= 4 && lv <= level) : (lv <= 4 && lv >= level);
            else            lit = lv <= level;
            if (lit) set (f, col, r, lv == level ? White : pc);
        }
    };

    const bool keys = launchpad::arpKeysPage (a, noteParam);
    if (keys)
        for (int r = 0; r < kRows - 1; ++r)
            for (int c = 0; c < kSteps; ++c)
                if (const int p = launchpad::arpKeyPitch (a, r, c, kSteps); p >= 0)
                    set (f, c + 1, r, isArpKey (a, p) ? modeColour (ctx, a.mode) : ((p - a.key) % 12 + 12) % 12 == 0 ? kGuide : (uint8_t) Off);

    for (int c = 0; c < kSteps && ! keys; ++c)
    {
        const int step = page * kSteps + c;
        if (step >= len) break;
        const auto& st = a.steps[(size_t) step];
        const Note* n = nullptr;
        for (const auto& x : st.notes) if (filter < 0 || x.pitch == filter) { n = &x; break; }
        const int col = c + 1;
        switch (noteParam)
        {
            case NoteParam::Velocity:
            case NoteParam::Gate:
            case NoteParam::Chance:
                if (n != nullptr)
                    bar (col, launchpad::noteValueLevel (noteParam, noteParam == NoteParam::Velocity ? n->velocity
                                                                  : noteParam == NoteParam::Gate ? n->gate : n->probability), false);
                break;
            case NoteParam::Nudge:   if (! st.notes.empty()) bar (col, launchpad::noteValueLevel (noteParam, st.timingNudge), true); break;
            case NoteParam::Ratchet: if (n != nullptr) bar (col, launchpad::noteValueLevel (noteParam, (float) launchpad::shownRepeats (a, st, filter)), false); break;
            case NoteParam::Cond:
            {
                const int lvl = launchpad::levelForCond (st.trig);
                if (lvl > 0) set (f, col, lvl - 1, lvl == 1 ? pc : White);
                else         set (f, col, 6, Magenta);   // a condition with no pad
                break;
            }
            case NoteParam::Slide:
            case NoteParam::Mute:
            {
                bool on = st.muted;
                if (noteParam == NoteParam::Slide) { on = false; for (const auto& x : st.notes) on = on || x.slide; }
                if (on) for (int r = 0; r < kRows - 1; ++r) set (f, col, r, pc);
                else if (! st.notes.empty()) set (f, col, 0, kGuide);
                break;
            }
        }
        if (ctx.playStep == step)
            for (int r = 0; r < kRows - 1; ++r)
                if (f[(size_t) cellIndex (col, r)] == Off) set (f, col, r, linnRoles (ctx, Off).playhead);
    }

    for (int c = 0; c < launchpad::kNumNoteParams; ++c)
    {
        const bool avail = launchpad::noteParamAvailable (a, (NoteParam) c);
        set (f, c + 1, kRows - 1, ! avail ? Off : c == (int) noteParam ? White : kParamCols[c]);
    }
    if (a.mode == Mode::Drum && ! a.drum.lanes.empty())
    {
        set (f, kSteps - 2, kRows - 1, laneColour (ctx, a, noteLane));
        set (f, kSteps - 1, kRows - 1, Cyan);
        set (f, kSteps,     kRows - 1, Cyan);
    }
}

void GridSurface::renderKeys (const Project& proj, const Context& ctx, LedFrame& f) const
{
    const int actIdx = ctx.focusAct;
    const auto& a = proj.acts[(size_t) actIdx];
    const auto def = scaleDefinition (a.scale);
    std::array<bool, 12> inScale {};
    for (int i = 0; i < def.count; ++i) inScale[(size_t) (((def.steps[i] + a.key) % 12 + 12) % 12)] = true;
    const int base = rowBase[(size_t) actIdx] == kUnset ? 0 : rowBase[(size_t) actIdx];

    for (int row = 0; row < kRows; ++row)
        for (int col = 1; col <= playCols (size); ++col)
        {
            const int p = keysPitch (proj, actIdx, row, col);
            if (p < 0) continue;
            uint8_t px = Off;
            if (pressed[(size_t) cellIndex (col, row)]) px = White;
            else if (a.mode == Mode::Drum) px = laneColour (ctx, a, base + row);
            else
            {
                const int pcl = p % 12;
                if (ctx.chordValid && ctx.chordPcs[(size_t) pcl]) px = Yellow;
                else if (pcl == ((a.key % 12) + 12) % 12)        px = Green;
                else if (inScale[(size_t) pcl])                  px = Blue;
            }
            set (f, col, row, px);
        }
}

void GridSurface::renderNav (const Project& proj, const Context& ctx, LedFrame& f) const
{
    const auto& a = proj.acts[(size_t) ctx.focusAct];
    const int pages = pageCount (a);
    const int playPage = ctx.playStep >= 0 ? ctx.playStep / kSteps : -1;
    for (int c = 0; c < 4; ++c)
        set (f, c + 1, 7, c >= pages ? Off : c == page ? White : c == playPage ? Yellow : Green);
    set (f, kSteps, 7, follow ? Lime : Off);
    for (int c = 0; c < kSteps; ++c)
    {
        set (f, c + 1, 6, Cyan);
        set (f, c + 1, 5, Blue);
        set (f, c + 1, 3, Blue);
        set (f, c + 1, 2, Cyan);
    }
    set (f, kSteps / 2, 4, White);
    set (f, kSteps / 2 + 1, 4, White);
    // Length on the current page.
    const int len = actLength (a);
    for (int c = 0; c < kSteps; ++c)
    {
        const int step = page * kSteps + c;
        set (f, c + 1, 0, step == len - 1 ? White : step < len ? Lime : Off);
    }
}

void GridSurface::renderMenu (const Project& proj, const Context& ctx, LedFrame& f) const
{
    const int actIdx = ctx.focusAct;
    const auto& a = proj.acts[(size_t) actIdx];

    for (int c = 0; c < kSteps && c < (int) proj.acts.size(); ++c)
    {
        const auto& x = proj.acts[(size_t) c];
        uint8_t px = Off;
        const auto roles = linnRoles (ctx, modeColour (ctx, x.mode));
        if (c == actIdx)                          px = roles.current;
        else if (ctx.playing && c == ctx.playingAct) px = roles.playing;
        else if (actHasNotes (x))                 px = modeColour (ctx, x.mode);
        set (f, c + 1, 7, px);
    }
    for (int c = 0; c < kSteps && c < (int) proj.blocks.size(); ++c)
    {
        uint8_t px = Off;
        const auto roles = linnRoles (ctx, Blue);
        if (c == ctx.focusBlock)                       px = roles.current;
        else if (ctx.playing && c == ctx.playingBlock) px = roles.playing;
        else if (blockHasCells (proj.blocks[(size_t) c])) px = Blue;
        set (f, c + 1, 6, px);
    }

    for (int c = 0; c < 4; ++c) set (f, c + 1, 5, a.mode == kModes[c] ? White : modeColour (kModes[c]));
    for (int c = 0; c < 4; ++c) set (f, c + 6, 5, actLength (a) == kLengths[c] ? White : Lime);
    for (int c = 0; c < (int) launchpad::kActRates.size(); ++c)
        set (f, c + 11, 5, juce::jlimit (1, 64, a.seqRateDivision) == launchpad::kActRates[(size_t) c] ? White : Cyan);

    set (f, 1, 4, ctx.canUndo ? Yellow : Off);
    set (f, 2, 4, ctx.canRedo ? Yellow : Off);
    set (f, 4, 4, Lime);
    set (f, 5, 4, Lime);
    set (f, 7, 4, ctx.seqOn ? Green : Blue);
    set (f, 8, 4, ctx.songOn ? Green : Blue);
    set (f, 9, 4, ctx.fill ? Orange : Blue);
    set (f, 10, 4, ctx.muted ? Red : Blue);
    set (f, 12, 4, Red);
    for (int c = 0; c < 4; ++c) set (f, c + 13, 4, Orange);

    const bool gen = canGenerate (a.mode);
    set (f, 1, 3, gen ? Magenta : Off);
    set (f, 2, 3, gen ? Pink : Off);
    for (int c = 2; c < 8; ++c) set (f, c + 1, 3, Cyan);
    if (a.mode != Mode::Drum)
    {
        // White = the first choice of the pad, then Yellow, then Pink.
        const int way = a.chordFollow;
        set (f, 10, 3, way == kFollowOff ? White : Green);
        set (f, 11, 3, way == kFollowTranspose ? White : way == kFollowSnap ? Yellow : Green);
        set (f, 12, 3, way == kFollowSmooth ? White : way == kFollowRoot ? Yellow : way == kFollowPedal ? Pink : Green);
    }
    if (a.mode == Mode::Poly || proj.chordTrackAct == actIdx)
        set (f, 13, 3, proj.chordTrackAct == actIdx ? White : Yellow);
    set (f, 15, 3, a.octaveTranspose < 0 ? White : Cyan);
    set (f, 16, 3, a.octaveTranspose > 0 ? White : Cyan);

    for (int c = 0; c < launchpad::kNumNoteParams; ++c)
    {
        const bool avail = launchpad::noteParamAvailable (a, (NoteParam) c);
        set (f, c + 1, 2, ! avail ? Off : (view == GridView::Note && c == (int) noteParam) ? White : kParamCols[c]);
    }
    set (f, 10, 2, proj.chordAssistOn ? Green : Blue);
    for (int c = 0; c < 5; ++c) set (f, c + 11, 2, proj.chordAssistVoicing == c ? White : Cyan);
    set (f, 16, 2, Yellow);

    const auto def = scaleDefinition (a.scale);
    std::array<bool, 12> inScale {};
    for (int i = 0; i < def.count; ++i) inScale[(size_t) (((def.steps[i] + a.key) % 12 + 12) % 12)] = true;
    for (int c = 0; c < 12; ++c)
        set (f, c + 1, 1, c == ((a.key % 12) + 12) % 12 ? White : inScale[(size_t) c] ? Blue : Off);
    set (f, 14, 1, Cyan);
    set (f, 15, 1, Cyan);

    set (f, 1, 0, view == GridView::Step ? White : Green);
    set (f, 2, 0, view == GridView::Note ? White : Lime);
    set (f, 3, 0, view == GridView::Keys ? White : Magenta);
    for (int v = 0; v < kNumSeqViews; ++v) set (f, 6 + v, 0, ctx.seqView == v ? White : Cyan);
    set (f, kSteps, 0, follow ? Lime : Off);
}

} // namespace gridtheory::linnstrument
