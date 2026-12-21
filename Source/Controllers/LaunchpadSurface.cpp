// LaunchpadSurface.cpp

#include "LaunchpadSurface.h"
#include "../ScaleUtil.h"
#include "../SeqHelpers.h"
#include "../Palette.h"

namespace gridtheory::launchpad
{

namespace
{
    constexpr Rgb kOff       {   0,   0,   0 };
    constexpr Rgb kWhite     { 127, 127, 127 };
    constexpr Rgb kEmpty     {   3,   3,   3 };
    constexpr Rgb kBeat      {   7,   7,   7 };
    constexpr Rgb kRootTint  {   0,   4,  14 };
    constexpr Rgb kRootBeat  {   2,   7,  20 };
    constexpr Rgb kPlayEmpty {  20,  20,  20 };
    constexpr Rgb kPastEnd   {   0,   0,   0 };

    Rgb dim (Rgb c, float k)
    {
        auto s = [k] (uint8_t v) { return (uint8_t) juce::jlimit (0, 127, (int) std::lround (v * k)); };
        return { s (c.r), s (c.g), s (c.b) };
    }

    bool actHasNotes (const Act& a)
    {
        for (const auto& s : a.steps)
            if (! s.notes.empty()) return true;
        return false;
    }

    bool blockHasCells (const Block& b)
    {
        for (const auto& c : b.cells)
            if (c.actIndex != kBlockCellEmpty) return true;
        return false;
    }

    int scaleCount (const Act& a) { return scaleDefinition (a.scale).count; }

    bool isPitched (Mode m) { return m == Mode::Mono || m == Mode::Poly || m == Mode::Arp; }

    // Steps a fourth apart, counted in the scale: 3 degrees of a 7-note
    // scale, 2 of a pentatonic, 5 semitones of chromatic.
    int keysRowStep (const Act& a) { return juce::jmax (1, (scaleCount (a) * 5 + 6) / 12); }

    const Mode kModePads[4] = { Mode::Mono, Mode::Poly, Mode::Drum, Mode::Arp };
    const int  kLengthPads[4] = { 8, 16, 32, 64 };
}

int coveringOrigin (const Act& act, int step, int pitch)
{
    if (step < 0 || step >= 64) return -1;
    for (int o = step; o >= 0 && o >= step - 63; --o)
        for (const auto& n : act.steps[(size_t) o].notes)
            if (n.pitch == pitch && o + juce::jmax (1, n.lengthSteps) > step)
                return o;
    return -1;
}

// ---------------------------------------------------------------------------
// Geometry
// ---------------------------------------------------------------------------

int Surface::pageCount (const Act& a) const { return (actLength (a) + 7) / 8; }

int Surface::rowsPerScroll (const Act& a) const
{
    if (a.mode == Mode::Drum)  return 8;
    if (a.mode == Mode::Chord) return 1;
    return scaleCount (a);   // an octave
}

int Surface::stepRowPitch (const Act& a, int actIdx, int row) const
{
    const int base = rowBase[(size_t) actIdx] == kUnset ? 0 : rowBase[(size_t) actIdx];
    if (a.mode == Mode::Drum)
    {
        const int lane = base + row;
        return (lane >= 0 && lane < (int) a.drum.lanes.size()) ? a.drum.lanes[(size_t) lane].midiNote : -1;
    }
    if (a.mode == Mode::Chord)
    {
        const int deg = base + row;
        const int degrees = a.chord.includeExtendedDegrees ? 11 : 7;
        return (deg >= 0 && deg < degrees) ? deg : -1;
    }
    const int p = rawSemitoneForRow (a.scale, a.key, base + row, 0);
    return (p >= 0 && p <= 127) ? p : -1;
}

int Surface::keysPitch (const Project& proj, int actIdx, int row, int col) const
{
    if (actIdx < 0 || actIdx >= (int) proj.acts.size() || row < 0 || row > 7 || col < 0 || col > 7)
        return -1;
    const auto& a = proj.acts[(size_t) actIdx];
    if (a.mode == Mode::Drum)
    {
        if (row > 3 || col > 3) return -1;
        const int lane = row * 4 + col;
        return lane < (int) a.drum.lanes.size() ? a.drum.lanes[(size_t) lane].midiNote : -1;
    }
    const int base = keysBase[(size_t) actIdx] == kUnset ? rowForPitch (a.scale, a.key, 48, 0)
                                                        : keysBase[(size_t) actIdx];
    const int p = rawSemitoneForRow (a.scale, a.key, base + row * keysRowStep (a) + col, 0);
    return (p >= 0 && p <= 127) ? p : -1;
}

void Surface::clampRowBase (const Project& proj, int actIdx)
{
    const auto& a = proj.acts[(size_t) actIdx];
    auto& b = rowBase[(size_t) actIdx];
    if (a.mode == Mode::Drum)
    {
        b = juce::jlimit (0, juce::jmax (0, (int) a.drum.lanes.size() - 8), b);
        return;
    }
    if (a.mode == Mode::Chord)
    {
        const int degrees = a.chord.includeExtendedDegrees ? 11 : 7;
        b = juce::jlimit (0, juce::jmax (0, degrees - 8), b);
        return;
    }
    // Keep the 8 visible rows inside MIDI 0..127.
    while (rawSemitoneForRow (a.scale, a.key, b, 0) < 0) ++b;
    while (b > 0 && rawSemitoneForRow (a.scale, a.key, b + 7, 0) > 127) --b;
}

void Surface::recentre (const Project& proj, int actIdx)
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
    if (hi >= lo)
        b = hi - lo < 8 ? (lo + hi) / 2 - 3 : lo;   // centred when it fits, else from the lowest note
    else
        b = rowForPitch (a.scale, a.key, 60, 0) - 2;  // around middle C
    clampRowBase (proj, actIdx);
}

void Surface::sync (const Project& proj, const Context& ctx)
{
    const int act = juce::jlimit (0, (int) proj.acts.size() - 1, ctx.focusAct);
    const auto& a = proj.acts[(size_t) act];

    if (act != lastAct)
    {
        holds.clear();
        page = 0;
        lastAct = act;
    }
    if (rowBase[(size_t) act] == kUnset) recentre (proj, act);
    else                                  clampRowBase (proj, act);   // lanes or scale may have changed

    if (follow && ctx.playing && ctx.playStep >= 0 && view == View::Step && holds.empty())
        page = ctx.playStep / 8;
    page = juce::jlimit (0, pageCount (a) - 1, page);
}

Surface::Hold* Surface::findHold (int id)
{
    for (auto& h : holds) if (h.id == id) return &h;
    return nullptr;
}

void Surface::dropHold (int id)
{
    holds.erase (std::remove_if (holds.begin(), holds.end(), [id] (const Hold& h) { return h.id == id; }),
                 holds.end());
}

void Surface::scroll (const Project& proj, const Context& ctx, int rows)
{
    const int act = ctx.focusAct;
    if (view == View::Keys)
    {
        const auto& a = proj.acts[(size_t) act];
        auto& kb = keysBase[(size_t) act];
        if (kb == kUnset) kb = rowForPitch (a.scale, a.key, 48, 0);
        kb += rows;
        // Keep at least the bottom-left pad playable.
        while (rawSemitoneForRow (a.scale, a.key, kb, 0) < 0) ++kb;
        while (kb > 0 && rawSemitoneForRow (a.scale, a.key, kb, 0) > 120) --kb;
        return;
    }
    rowBase[(size_t) act] += rows;
    clampRowBase (proj, act);
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

void Surface::handle (const Project& proj, const Context& ctx, int id, bool isDown, float vel,
                      std::vector<Command>& out)
{
    if (id < 0 || id >= kNumIds) return;
    pressed[(size_t) id] = isDown;

    if (isGridPad (id))
    {
        switch (view)
        {
            case View::Step: handleStep (proj, ctx, id, isDown, vel, out); break;
            case View::Acts: handleActs (proj, ctx, id, isDown, out);      break;
            case View::Keys: break;   // played on the MIDI thread by the hub; lit from `pressed`
        }
        return;
    }
    handleButton (proj, ctx, buttonForId (model, id), isDown, out);
}

void Surface::handleStep (const Project& proj, const Context& ctx, int id, bool isDown, float vel,
                          std::vector<Command>& out)
{
    const int actIdx = ctx.focusAct;
    const auto& a = proj.acts[(size_t) actIdx];
    const int row = padRow (id), col = padCol (id);
    const int step = page * 8 + col;

    if (! isDown)
    {
        if (auto* h = findHold (id))
        {
            if (h->pendingRemove && ! h->used)
                out.push_back ({ Command::Type::RemoveNote, actIdx, h->removeStep, h->pitch });
            dropHold (id);
        }
        return;
    }

    if (lengthHeld)
    {
        out.push_back ({ Command::Type::SetActLength, actIdx, 0, 0, juce::jlimit (1, 64, step + 1) });
        return;
    }
    if (step >= actLength (a)) return;
    if (clearHeld)
    {
        out.push_back ({ Command::Type::ClearStep, actIdx, step });
        return;
    }

    const int pitch = stepRowPitch (a, actIdx, row);
    if (pitch < 0) return;

    // Hold a note and tap further right on its row: that note's length.
    for (auto& h : holds)
    {
        if (h.pitch != pitch || h.step >= step) continue;
        const int origin = h.pendingRemove ? h.removeStep : h.step;
        Command c { Command::Type::SetNoteLength, actIdx, origin, pitch, step - origin + 1 };
        c.velocity = vel;
        out.push_back (c);
        h.used = true;
        return;
    }

    Hold h;
    h.id = id;
    h.step = step;
    h.pitch = pitch;
    const int origin = coveringOrigin (a, step, pitch);
    if (origin >= 0)
    {
        // A note is here (or its tail is): removed on release unless the
        // press turns into a length gesture first.
        h.pendingRemove = true;
        h.removeStep = origin;
    }
    else
    {
        Command c { Command::Type::AddNote, actIdx, step, pitch };
        c.velocity = juce::jlimit (0.25f, 1.0f, vel);
        out.push_back (c);
        if (a.mode != Mode::Chord)
        {
            Command au { Command::Type::Audition, actIdx, step, pitch };
            au.velocity = c.velocity;
            out.push_back (au);
        }
    }
    holds.push_back (h);
}

void Surface::handleActs (const Project& proj, const Context& ctx, int id, bool isDown,
                          std::vector<Command>& out)
{
    const int row = padRow (id), col = padCol (id);

    if (row >= 6)   // Acts A-H (top), I-P
    {
        const int idx = (7 - row) * 8 + col;
        if (! isDown) { dropHold (id); return; }
        for (auto& h : holds)
            if (h.step >= 0 && h.step != idx)
            {
                out.push_back ({ Command::Type::CopyAct, h.step, 0, 0, idx });
                h.used = true;
                return;
            }
        Hold h; h.id = id; h.step = idx;
        holds.push_back (h);
        out.push_back ({ Command::Type::SelectAct, 0, 0, 0, idx });
        return;
    }
    if (! isDown) return;

    if (row >= 4)   // Blocks
    {
        out.push_back ({ Command::Type::SelectBlock, 0, 0, 0, (5 - row) * 8 + col });
        return;
    }
    if (row == 3)
    {
        if (col < 4) out.push_back ({ Command::Type::SetMode, ctx.focusAct, 0, 0, (int) kModePads[col] });
        else         out.push_back ({ Command::Type::SetActLength, ctx.focusAct, 0, 0, kLengthPads[col - 4] });
        return;
    }
    if (row == 2)
    {
        if (col == 0) out.push_back ({ Command::Type::ToggleSeq });
        if (col == 1) out.push_back ({ Command::Type::ToggleSong });
    }
    juce::ignoreUnused (proj);
}

void Surface::handleButton (const Project& proj, const Context& ctx, ButtonHit hit, bool isDown,
                            std::vector<Command>& out)
{
    const auto& a = proj.acts[(size_t) ctx.focusAct];
    const int fine   = view == View::Keys ? scaleCount (a) : 1;   // KEYS moves by octaves
    const int coarse = rowsPerScroll (a);

    // Held modifiers act on press AND release; everything else on press.
    switch (hit.button)
    {
        case Button::Shift:  shiftHeld  = isDown; return;
        case Button::Length: lengthHeld = isDown; return;
        case Button::Clear:
            clearHeld = isDown;
            if (isDown && shiftHeld) { out.push_back ({ Command::Type::ClearAct, ctx.focusAct }); clearHeld = false; }
            return;
        case Button::Fill:
        {
            Command c { Command::Type::SetFill };
            c.flag = isDown;
            out.push_back (c);
            return;
        }
        case Button::None:
            return;
        case Button::Up:
            if (isDown) scroll (proj, ctx, shiftHeld ? coarse : fine);
            return;
        case Button::Down:
            if (isDown) scroll (proj, ctx, -(shiftHeld ? coarse : fine));
            return;
        case Button::Left:
            if (! isDown) return;
            if (view == View::Keys)      scroll (proj, ctx, -1);
            else if (view == View::Step) { page = shiftHeld ? 0 : juce::jmax (0, page - 1); holds.clear(); }
            return;
        case Button::Right:
            if (! isDown) return;
            if (view == View::Keys)      scroll (proj, ctx, 1);
            else if (view == View::Step) { page = shiftHeld ? pageCount (a) - 1 : juce::jmin (pageCount (a) - 1, page + 1); holds.clear(); }
            return;
        case Button::ViewActs: if (isDown) setView (View::Acts); return;
        case Button::ViewStep: if (isDown) setView (View::Step); return;
        case Button::ViewKeys: if (isDown) setView (View::Keys); return;
        case Button::Rec:
            if (isDown) out.push_back ({ Command::Type::ToggleRec });
            return;
        case Button::Undo:
            if (isDown) out.push_back ({ shiftHeld ? Command::Type::Redo : Command::Type::Undo });
            return;
        case Button::Duplicate:
            if (isDown) out.push_back ({ shiftHeld ? Command::Type::HalveAct : Command::Type::DuplicateAct, ctx.focusAct });
            return;
        case Button::Follow:
            if (isDown) follow = ! follow;
            return;
        case Button::Mute:
            if (isDown) out.push_back ({ Command::Type::ToggleMute });
            return;
        case Button::ActSelect:
            if (isDown) out.push_back ({ Command::Type::SelectAct, 0, 0, 0, hit.arg + (shiftHeld ? 8 : 0) });
            return;
    }
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------

Surface::Window Surface::window (const Project& proj, const Context& ctx) const
{
    Window w;
    if (view != View::Step) return w;
    const auto& a = proj.acts[(size_t) ctx.focusAct];
    w.valid = true;
    w.act = ctx.focusAct;
    w.stepBegin = page * 8;
    w.stepCount = juce::jmin (8, actLength (a) - page * 8);
    w.rowLo = rowBase[(size_t) ctx.focusAct] == kUnset ? 0 : rowBase[(size_t) ctx.focusAct];
    w.rowCount = 8;
    w.drum = a.mode == Mode::Drum;
    if (a.mode == Mode::Chord) w.valid = false;   // legacy Chord grids are not outlined
    return w;
}

void Surface::render (const Project& proj, const Context& ctx, Frame& f) const
{
    f.fill (kOff);
    const int actIdx = juce::jlimit (0, (int) proj.acts.size() - 1, ctx.focusAct);
    const auto& a = proj.acts[(size_t) actIdx];
    const int len = actLength (a);
    const Rgb modeCol = rgbFromARGB (palette::modeARGB (a.mode));
    const float pulse = 0.5f + 0.5f * std::sin (ctx.pulse * juce::MathConstants<float>::twoPi);

    // ---- Grid ----
    if (view == View::Step)
    {
        for (int r = 0; r < 8; ++r)
        {
            const int pitch = stepRowPitch (a, actIdx, r);
            const Rgb rowCol = a.mode == Mode::Drum
                ? rgbFromARGB (palette::drumLaneARGB (a, (rowBase[(size_t) actIdx] == kUnset ? 0 : rowBase[(size_t) actIdx]) + r))
                : modeCol;
            const bool rootRow = isPitched (a.mode) && pitch >= 0 && ((pitch - a.key) % 12 + 12) % 12 == 0;
            for (int c = 0; c < 8; ++c)
            {
                const int step = page * 8 + c;
                Rgb col = kPastEnd;
                if (lengthHeld)
                {
                    col = step < len ? Rgb { 0, 40, 40 } : Rgb { 6, 0, 0 };
                    if (step == len - 1) col = { 0, 115, 115 };
                }
                else if (step < len && pitch >= 0)
                {
                    const bool beat = step % 4 == 0;
                    col = rootRow ? (beat ? kRootBeat : kRootTint) : (beat ? kBeat : kEmpty);
                    if (a.mode == Mode::Drum) col = dim (rowCol, beat ? 0.07f : 0.035f);

                    const int origin = coveringOrigin (a, step, pitch);
                    if (origin == step)
                    {
                        float v = 0.8f;
                        for (const auto& n : a.steps[(size_t) step].notes)
                            if (n.pitch == pitch) { v = n.velocity; break; }
                        col = dim (rowCol, 0.3f + 0.7f * juce::jlimit (0.0f, 1.0f, v));
                    }
                    else if (origin >= 0)
                        col = dim (rowCol, 0.16f);

                    if (ctx.playStep == step)
                        col = origin >= 0 ? mix (col, kWhite, 0.6f) : kPlayEmpty;
                }
                if (pressed[(size_t) padId (r, c)]) col = kWhite;
                f[(size_t) padId (r, c)] = col;
            }
        }
    }
    else if (view == View::Keys)
    {
        for (int r = 0; r < 8; ++r)
            for (int c = 0; c < 8; ++c)
            {
                const int p = keysPitch (proj, actIdx, r, c);
                Rgb col = kOff;
                if (p >= 0)
                {
                    if (a.mode == Mode::Drum)
                        col = dim (rgbFromARGB (palette::drumLaneARGB (a, r * 4 + c)), 0.35f);
                    else
                    {
                        const int pc = ((p % 12) + 12) % 12;
                        col = { 10, 10, 10 };
                        if (ctx.chordValid && ctx.chordPcs[(size_t) pc]) col = { 0, 45, 28 };
                        if (pc == a.key) col = dim (modeCol, 0.9f);
                    }
                }
                if (pressed[(size_t) padId (r, c)] && p >= 0) col = { 0, 127, 0 };
                f[(size_t) padId (r, c)] = col;
            }
    }
    else   // Acts
    {
        for (int i = 0; i < 16; ++i)
        {
            const auto& ai = proj.acts[(size_t) i];
            Rgb col = dim (rgbFromARGB (palette::modeARGB (ai.mode)), actHasNotes (ai) ? 0.35f : 0.06f);
            if (i == actIdx) col = mix (rgbFromARGB (palette::modeARGB (ai.mode)), kWhite, 0.25f);
            if (ctx.playing && i == ctx.playingAct) col = mix (col, Rgb { 0, 127, 0 }, 0.3f + 0.6f * pulse);
            const int id = padId (7 - i / 8, i % 8);
            if (pressed[(size_t) id]) col = kWhite;
            f[(size_t) id] = col;
        }
        for (int i = 0; i < 16; ++i)
        {
            const Rgb purple { 60, 0, 100 };
            Rgb col = dim (purple, blockHasCells (proj.blocks[(size_t) i]) ? 0.4f : 0.08f);
            if (i == ctx.focusBlock) col = mix (purple, kWhite, 0.3f);
            if (ctx.playing && ctx.seqOn && i == ctx.playingBlock) col = mix (col, Rgb { 0, 127, 0 }, 0.3f + 0.6f * pulse);
            f[(size_t) padId (5 - i / 8, i % 8)] = col;
        }
        for (int c = 0; c < 4; ++c)
        {
            const Rgb mc = rgbFromARGB (palette::modeARGB (kModePads[c]));
            f[(size_t) padId (3, c)] = a.mode == kModePads[c] ? mc : dim (mc, 0.15f);
            const Rgb lc { 0, 90, 110 };
            f[(size_t) padId (3, c + 4)] = len == kLengthPads[c] ? lc : dim (lc, 0.15f);
        }
        f[(size_t) padId (2, 0)] = ctx.seqOn  ? Rgb { 0, 110, 30 } : Rgb { 0, 12, 3 };
        f[(size_t) padId (2, 1)] = ctx.songOn ? Rgb { 110, 0, 90 } : Rgb { 12, 0, 10 };
    }

    // ---- Buttons ----
    auto light = [&] (Button b, Rgb col)
    {
        if (const int id = idForButton (model, b); id >= 0)
            f[(size_t) id] = pressed[(size_t) id] ? mix (col, kWhite, 0.5f) : col;
        for (const auto& e : buttonTable (model))   // labelled duplicates (Pro: Record + Record Arm)
            if (e.button == b && e.id != idForButton (model, b))
                f[(size_t) e.id] = pressed[(size_t) e.id] ? mix (col, kWhite, 0.5f) : col;
    };

    const bool canScroll = view != View::Acts;
    const bool canPage   = view == View::Keys || (view == View::Step && pageCount (a) > 1);
    light (Button::Up,    canScroll ? Rgb { 30, 30, 30 } : Rgb { 3, 3, 3 });
    light (Button::Down,  canScroll ? Rgb { 30, 30, 30 } : Rgb { 3, 3, 3 });
    light (Button::Left,  canPage && (view == View::Keys || page > 0) ? Rgb { 30, 30, 30 } : Rgb { 3, 3, 3 });
    light (Button::Right, canPage && (view == View::Keys || page < pageCount (a) - 1) ? Rgb { 30, 30, 30 } : Rgb { 3, 3, 3 });
    light (Button::ViewActs, view == View::Acts ? Rgb { 60, 0, 110 } : Rgb { 8, 0, 14 });
    light (Button::ViewStep, view == View::Step ? dim (modeCol, 1.0f) : dim (modeCol, 0.12f));
    light (Button::ViewKeys, view == View::Keys ? Rgb { 0, 110, 40 } : Rgb { 0, 12, 4 });
    light (Button::Shift,  shiftHeld ? kWhite : Rgb { 14, 14, 14 });

    light (Button::Rec,    ctx.recArmed ? Rgb { 127, 0, 0 } : Rgb { 20, 0, 0 });
    const bool undoAvail = shiftHeld ? ctx.canRedo : ctx.canUndo;
    light (Button::Undo,   undoAvail ? Rgb { 70, 45, 0 } : Rgb { 6, 4, 0 });
    light (Button::Clear,  clearHeld ? Rgb { 127, 30, 0 } : Rgb { 25, 6, 0 });
    light (Button::Duplicate, Rgb { 0, 35, 12 });
    light (Button::Length, lengthHeld ? Rgb { 0, 127, 127 } : Rgb { 0, 22, 22 });
    light (Button::Follow, follow ? Rgb { 0, 90, 0 } : Rgb { 0, 8, 0 });
    light (Button::Fill,   ctx.fill ? Rgb { 127, 110, 0 } : Rgb { 22, 18, 0 });
    light (Button::Mute,   ctx.muted ? Rgb { 127, 0, 40 } : Rgb { 14, 0, 4 });

    if (model == Model::ProMk3)   // Track Select row (CC 101..108): Acts A-H, or I-P while Shift is held
        for (int i = 0; i < 8; ++i)
        {
            const int act = i + (shiftHeld ? 8 : 0);
            const auto& ai = proj.acts[(size_t) act];
            f[(size_t) (101 + i)] = act == actIdx ? rgbFromARGB (palette::modeARGB (ai.mode))
                                                : dim (rgbFromARGB (palette::modeARGB (ai.mode)), actHasNotes (ai) ? 0.25f : 0.05f);
        }

    f[(size_t) kLogoId] = ctx.playing ? dim (modeCol, 0.3f + 0.7f * pulse) : dim (modeCol, 0.3f);

    for (int id = 0; id < kNumIds; ++id)
        if (! idExists (model, id)) f[(size_t) id] = kOff;
}

} // namespace gridtheory::launchpad
