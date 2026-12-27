// LaunchpadSurface.cpp

#include "LaunchpadSurface.h"
#include "../ScaleUtil.h"
#include "../NewMaterial.h"
#include "../SeqHelpers.h"
#include "../Palette.h"
#include "../Generators.h"
#include "../PatternEdit.h"

namespace gridtheory::launchpad
{

namespace
{
    constexpr Rgb kOff       {   0,   0,   0 };
    constexpr Rgb kWhite     { 127, 127, 127 };
    constexpr Rgb kEmpty     {   3,   3,   3 };
    constexpr Rgb kFaint     {   2,   2,   2 };
    constexpr Rgb kBeat      {   7,   7,   7 };
    constexpr Rgb kRootTint  {   0,   4,  14 };
    constexpr Rgb kRootBeat  {   2,   7,  20 };
    constexpr Rgb kPlayEmpty {  20,  20,  20 };
    constexpr Rgb kPastEnd   {   0,   0,   0 };

    // View colours (the view buttons and the ACTS launcher use the same).
    constexpr Rgb kColActs    {  60,   0, 110 };
    constexpr Rgb kColArrange { 110,   0,  70 };
    constexpr Rgb kColPerform { 127, 100,  0 };
    constexpr Rgb kColGen     { 127,  45,   0 };
    constexpr Rgb kColNote    { 115,  95,   0 };
    constexpr Rgb kColMod     {   0,  55, 127 };
    constexpr Rgb kColKeys    {   0, 110,  40 };
    constexpr Rgb kColScale   {   0, 100,  90 };
    constexpr Rgb kColCc      { 127,  40,   0 };
    constexpr Rgb kColLength  {   0,  90, 110 };

    constexpr Rgb kLfoCols[4] { { 0, 90, 127 }, { 110, 0, 110 }, { 120, 100, 0 }, { 0, 120, 40 } };
    constexpr Rgb kParamCols[kNumNoteParams] {
        { 115, 95, 0 },   // VEL (Drum uses the lane colour)
        { 0, 100, 110 },  // GATE
        { 20, 120, 20 },  // CHANCE
        { 80, 0, 127 },   // NUDGE
        { 127, 50, 0 },   // RATCHET
        { 100, 100, 100 },// COND
        { 0, 80, 127 },   // SLIDE
        { 127, 0, 20 } }; // MUTE

    Rgb dim (Rgb c, float k)
    {
        auto s = [k] (uint8_t v) { return (uint8_t) juce::jlimit (0, 127, (int) std::lround (v * k)); };
        return { s (c.r), s (c.g), s (c.b) };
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

    int scaleCount (const Act& a) { return scaleDefinition (a.scale).count; }

    bool isPitched (Mode m) { return m == Mode::Mono || m == Mode::Poly || m == Mode::Arp; }
    bool canGenerate (Mode m) { return m == Mode::Mono || m == Mode::Poly || m == Mode::Drum; }

    // Steps a fourth apart, counted in the scale: 3 degrees of a 7-note
    // scale, 2 of a pentatonic, 5 semitones of chromatic.
    int keysRowStep (const Act& a) { return juce::jmax (1, (scaleCount (a) * 5 + 6) / 12); }

    const Mode kModePads[4] = { Mode::Mono, Mode::Poly, Mode::Drum, Mode::Arp };
    const int  kLengthPads[4] = { 8, 16, 32, 64 };

    // SCALE: piano keys -> pitch class.
    constexpr int kWhiteKeys[7] = { 0, 2, 4, 5, 7, 9, 11 };
    int blackKeyPc (int col)   // row 7, -1 = no key
    {
        switch (col) { case 1: return 1; case 2: return 3; case 4: return 6; case 5: return 8; case 6: return 10; default: return -1; }
    }

    bool isPerNoteParam (NoteParam p)
    {
        return p == NoteParam::Velocity || p == NoteParam::Gate || p == NoteParam::Chance || p == NoteParam::Slide;
    }
    bool isRampParam (NoteParam p)
    {
        return p == NoteParam::Velocity || p == NoteParam::Gate || p == NoteParam::Chance || p == NoteParam::Nudge;
    }

    // A bar for 7 levels on rows 1..7 of a column: lit up to `level`, the top bright.
    void bar (Frame& f, int col, int level, Rgb c, bool fromCentre = false)
    {
        for (int r = 1; r <= 7; ++r)
        {
            bool lit;
            if (fromCentre) lit = level >= 4 ? (r >= 4 && r <= level) : (r <= 4 && r >= level);
            else            lit = r <= level;
            Rgb px = kFaint;
            if (fromCentre && r == 4) px = dim (c, 0.12f);
            if (lit) px = r == level ? c : dim (c, 0.3f);
            f[(size_t) padId (r, col)] = px;
        }
    }

    // A fader on one row: columns up to round(v*7) lit.
    void fader (Frame& f, int row, float v, Rgb c)
    {
        const int lvl = juce::jlimit (0, 7, (int) std::lround (juce::jlimit (0.0f, 1.0f, v) * 7.0f));
        for (int col = 0; col < 8; ++col)
            f[(size_t) padId (row, col)] = col < lvl ? dim (c, 0.35f) : col == lvl ? c : kFaint;
    }

    int nearestIndex (const float* vals, int n, float v)
    {
        int best = 0;
        for (int i = 1; i < n; ++i)
            if (std::abs (vals[i] - v) < std::abs (vals[best] - v)) best = i;
        return best;
    }

    Rgb lengthOverlay (int step, int len)
    {
        return step == len - 1 ? Rgb { 0, 115, 115 } : step < len ? Rgb { 0, 40, 40 } : Rgb { 6, 0, 0 };
    }

    // ---- Palette (Classic = the original constants) ----
    struct Guides { Rgb empty, beat, root, rootBeat, playEmpty; };

    Guides guidesFor (const Context& c)
    {
        if (! c.palette.themed) return { kEmpty, kBeat, kRootTint, kRootBeat, kPlayEmpty };
        // The ink at a few percent, so the guides tint with the theme
        // (grey on Stage, amber on Amber) at Classic's brightness levels.
        const Rgb g = rgbFromARGB (c.palette.guide);
        return { dim (g, 0.025f), dim (g, 0.06f), dim (g, 0.11f), dim (g, 0.18f),
                 rgbFromARGB (c.palette.playhead, 0.75f) };
    }

    Rgb modeRgb (const Context& c, Mode m)                  { return rgbFromARGB (c.palette.modeARGB (m)); }
    Rgb laneRgb (const Context& c, const Act& a, int lane)  { return rgbFromARGB (c.palette.laneARGB (a, lane)); }
    Rgb currentRgb (const Context& c, Rgb classic)          { return c.palette.themed ? rgbFromARGB (c.palette.current) : classic; }
    Rgb playingMix (const Context& c, Rgb col, float pulse)
    {
        const Rgb to = c.palette.themed ? rgbFromARGB (c.palette.playing) : Rgb { 0, 127, 0 };
        return mix (col, to, 0.3f + 0.6f * pulse);
    }
    float pulseWave (const Context& c) { return 0.5f + 0.5f * std::sin (c.pulse * juce::MathConstants<float>::twoPi); }

    void playheadColumn (Frame& f, int col, const Context& c)
    {
        const Rgb playEmpty = guidesFor (c).playEmpty;
        for (int r = 1; r <= 7; ++r)
        {
            auto& px = f[(size_t) padId (r, col)];
            px = (px == kFaint || px == kEmpty) ? playEmpty : mix (px, kWhite, 0.4f);
        }
    }

    // Distance between two colours, 0..~441 (8-bit RGB).
    int colourDistance (juce::uint32 a, juce::uint32 b)
    {
        const int dr = (int) ((a >> 16) & 0xFF) - (int) ((b >> 16) & 0xFF);
        const int dg = (int) ((a >> 8) & 0xFF)  - (int) ((b >> 8) & 0xFF);
        const int db = (int) (a & 0xFF)         - (int) (b & 0xFF);
        return (int) std::lround (std::sqrt ((double) (dr * dr + dg * dg + db * db)));
    }
    int maxChannel (juce::uint32 c) { return juce::jmax ((int) ((c >> 16) & 0xFF), (int) ((c >> 8) & 0xFF), (int) (c & 0xFF)); }
    double luminance (juce::uint32 c)
    {
        return 0.2126 * ((c >> 16) & 0xFF) + 0.7152 * ((c >> 8) & 0xFF) + 0.0722 * (c & 0xFF);
    }
}

// ---------------------------------------------------------------------------
// Palette

PadPalette padPaletteFromRoles (juce::uint32 paper, juce::uint32 ink,
                                juce::uint32 activity, juce::uint32 selection)
{
    PadPalette p;
    p.themed = true;

    // The note colour: whichever of ink / paper lights. Too dark either way
    // (a theme of greys) = white.
    juce::uint32 note = luminance (ink) >= luminance (paper) ? ink : paper;
    if (maxChannel (note) < 0x80) note = 0xFFF2F2F2;
    p.note = p.guide = note;

    // A role colour is usable when it lights (an LED cannot show a dark
    // colour) and reads apart from the colours already taken.
    constexpr int kMinLight = 0x70, kMinApart = 110;
    auto pick = [&] (std::initializer_list<juce::uint32> wants, std::initializer_list<juce::uint32> avoid)
    {
        for (auto w : wants)
        {
            if (maxChannel (w) < kMinLight) continue;
            bool ok = true;
            for (auto a : avoid) ok = ok && colourDistance (w, a) >= kMinApart;
            if (ok) return w;
        }
        return *(wants.end() - 1);
    };
    p.playhead = pick ({ activity, 0xFF00E05A, 0xFF3C8CFF, 0xFFFFFFFF }, { note });
    p.current  = pick ({ selection, 0xFFFF3B5C, 0xFFFFB000, 0xFF3C8CFF }, { note, p.playhead });
    p.playing  = p.playhead;
    return p;
}

int lanePlayStep (const Act& a, int lane, const Context& c)
{
    if (c.playStep < 0) return -1;
    if (a.mode != Mode::Drum || lane < 0 || lane >= (int) a.drum.lanes.size() || ! actIsPolymetric (a))
        return c.playStep;
    // The same sums the grid uses for its lane playheads
    // (ActGridComponent::setPlayheadRaw).
    const auto& l  = a.drum.lanes[(size_t) lane];
    const int  len = laneLength (a, l);
    const auto clk = laneRate (l);
    if (! clk.isUnity())
    {
        if (c.playPos < 0.0) return -1;
        const int raw = (int) std::floor (c.playPos * clk.num / clk.den + 1.0e-6);
        return laneStepAt (a, l, raw);
    }
    if ((len != actLength (a) || l.turn != 0) && c.playRaw >= 0)
        return laneStepAt (a, l, c.playRaw);
    return c.playStep;
}

// ---------------------------------------------------------------------------
// Names and value maps
// ---------------------------------------------------------------------------

const char* viewName (View v)
{
    switch (v)
    {
        case View::Step:    return "STEP";
        case View::Keys:    return "KEYS";
        case View::Acts:    return "ACTS";
        case View::Note:    return "NOTE";
        case View::Mod:     return "MOD";
        case View::Gen:     return "GEN";
        case View::Scale:   return "SCALE";
        case View::Arrange: return "ARRANGE";
        case View::Chords:  return "CHORDS";
        case View::Perform: return "PERFORM";
    }
    return "";
}

const char* keysLayoutName (KeysLayout l)
{
    static const char* n[kNumKeysLayouts] = { "IN KEY", "OCTAVES", "FOURTHS", "WICKI", "THIRDS", "PIANO" };
    return n[juce::jlimit (0, kNumKeysLayouts - 1, (int) l)];
}

const char* keysLayoutLabel (KeysLayout l)
{
    static const char* n[kNumKeysLayouts] = { "In key", "Octaves", "Fourths", "Wicki", "Thirds", "Piano" };
    return n[juce::jlimit (0, kNumKeysLayouts - 1, (int) l)];
}

const char* viewHint (View v)
{
    switch (v)
    {
        case View::Step:    return "Tap to add or remove notes. Hold a note: tap further right for its length (Left / Right turn the page), or keep holding to choose a chance or condition. Arrows page and scroll; with LENGTH held, Left / Right remove or add 8 steps.";
        case View::Keys:    return "Play notes: each octave has its own colour, bright on the key note. Hold a pad and its twins light too. Layouts are in SCALE. REC records.";
        case View::Acts:    return "Top: Acts (hold one, tap another to copy), Blocks, mode + length, SEQ / SONG / START, views + canon voices, step rate.";
        case View::Note:    return "Bottom row picks VEL GATE CHANCE NUDGE RATCHET COND SLIDE MUTE; rows above set it per step. Hold + tap ramps.";
        case View::Mod:     return "Bottom row: LFO 1-4, CC 1-4. Draw CC values per step, or set an LFO (tap its pad again to draw its shape).";
        case View::Gen:     return "Style / role and faders up top, keep rhythm / keep pitch, DICE, NEXT and transforms on the bottom row. Undo / Redo step through takes.";
        case View::Scale:   return "Key on the piano rows, scale below, then chord assist voicing / inversion. Row 2: assist on, six KEYS layouts, chord track. Bottom: octave. Row 6: how the Act follows the chords.";
        case View::Arrange: return "Paint Acts (bottom two rows) into the Block's cells (top four rows); painting past the end adds cells. Row 3: BLANK, ERASE, number of Acts.";
        case View::Perform: return "Top: Acts, then drum mutes. Hold the middle row: loop, half loop, freeze, reverse, slow, fast, octave, thin. Below: scene fader, launch timing, record to Song. Hold the bottom left pad to collect mutes.";
        case View::Chords:  return "Chords in key: triad, 7th, 9th, sus 2, sus 4 upwards, borrowed on top. Bottom row: hold for spread / inversions. Hold a chord of the song (second row) and press another to replace it.";
    }
    return "";
}

const char* noteParamName (NoteParam p)
{
    static const char* n[kNumNoteParams] = { "VEL", "GATE", "CHANCE", "NUDGE", "RATCHET", "COND", "SLIDE", "MUTE" };
    return n[juce::jlimit (0, kNumNoteParams - 1, (int) p)];
}

int arpKeyPitch (const Act& a, int row, int col, int columns)
{
    const int octave = juce::jmax (1, scaleDegreesPerOctave (a.scale));
    const int perRow = octave <= columns ? columns / octave * octave : columns;
    if (col < 0 || col >= perRow) return -1;
    const int p = rawSemitoneForRow (a.scale, a.key, octave * 2 + row * perRow + col, 0);
    return p >= 0 && p <= 127 ? p : -1;
}

int shownRepeats (const Act& a, const GridStep& st, int pitch)
{
    if (pitch < 0) return mostRepeats (a.mode, st);
    for (const auto& n : st.notes) if (n.pitch == pitch) return noteRepeats (a.mode, st, n);
    return 0;
}

void Surface::setView (View v)
{
    if (v != view) announcement = viewName (v);
    view = v;
    holds.clear();
}

TrigCondition condForLevel (int level)
{
    TrigCondition t;
    switch (juce::jlimit (1, 7, level))
    {
        case 2: t.type = TrigConditionType::Ratio; t.ratioN = 1; t.ratioM = 2; break;
        // The 2nd of 2. (Ratio 2:2 means the first two of two, which is always.)
        case 3: t.type = TrigConditionType::Recurrence; t.ratioN = 0b10; t.ratioM = 2; break;
        case 4: t.type = TrigConditionType::Ratio; t.ratioN = 1; t.ratioM = 4; break;
        case 5: t.type = TrigConditionType::Fill;    break;
        case 6: t.type = TrigConditionType::NotFill; break;
        case 7: t.type = TrigConditionType::First;   break;
        default: break;
    }
    return t;
}

int levelForCond (const TrigCondition& t)
{
    switch (t.type)
    {
        case TrigConditionType::None:    return 1;
        case TrigConditionType::Ratio:
            if (t.ratioN == 1 && t.ratioM == 2) return 2;
            if (t.ratioN == 1 && t.ratioM == 4) return 4;
            return 0;
        case TrigConditionType::Fill:    return 5;
        case TrigConditionType::NotFill: return 6;
        case TrigConditionType::First:   return 7;
        case TrigConditionType::Recurrence: return t.ratioN == 0b10 && t.ratioM == 2 ? 3 : 0;
        case TrigConditionType::Percent:
        case TrigConditionType::Prev:
        case TrigConditionType::NotPrev:
        case TrigConditionType::Once:
        case TrigConditionType::Played:
        case TrigConditionType::NotPlayed:
        case TrigConditionType::NotFirst: return 0;
    }
    return 0;
}

HoldChoice holdChoice (int menuRow, int col)
{
    using K = HoldChoice::Kind;
    HoldChoice c;
    auto pass = [&] (int n, int of)   // the nth pass of every `of`
    {
        c.kind = K::Cond;
        c.trig.type   = n == 1 ? TrigConditionType::Ratio : TrigConditionType::Recurrence;
        c.trig.ratioN = n == 1 ? 1 : 1 << (n - 1);
        c.trig.ratioM = of;
    };
    auto when = [&] (TrigConditionType t) { c.kind = K::Cond; c.trig.type = t; };
    if (col < 0 || col > 7) return c;
    if (menuRow == 0)
    {
        static constexpr float chances[8] = { 1.0f, 0.9f, 0.75f, 0.6f, 0.5f, 0.4f, 0.25f, 0.1f };
        c.kind   = col == 0 ? K::Always : K::Chance;
        c.chance = chances[col];
    }
    else if (menuRow == 1)
    {
        if (col < 2)       pass (col + 1, 2);
        else if (col < 5)  pass (col - 1, 3);
        else if (col == 6) when (TrigConditionType::Fill);
        else if (col == 7) when (TrigConditionType::NotFill);
    }
    else if (menuRow == 2)
    {
        if (col < 4)       pass (col + 1, 4);
        else if (col < 6)  pass (col == 4 ? 1 : 8, 8);
        else               when (col == 6 ? TrigConditionType::First : TrigConditionType::NotFirst);
    }
    return c;
}

namespace
{
    bool sameTrig (const TrigCondition& a, const TrigCondition& b)
    {
        // "1:4" and "pass 1 of 4" are the same condition.
        auto mask = [] (const TrigCondition& t) { return t.type == TrigConditionType::Ratio ? (1 << juce::jlimit (0, 8, t.ratioN)) - 1 : t.ratioN; };
        auto passes = [] (const TrigCondition& t) { return t.type == TrigConditionType::Ratio || t.type == TrigConditionType::Recurrence; };
        if (passes (a) && passes (b)) return a.ratioM == b.ratioM && mask (a) == mask (b);
        return a.type == b.type && ! passes (a);
    }
}

float noteLevelValue (NoteParam p, int level)
{
    level = juce::jlimit (1, 7, level);
    switch (p)
    {
        case NoteParam::Velocity:
        case NoteParam::Gate:
        case NoteParam::Chance:  return (float) level / 7.0f;
        case NoteParam::Nudge:   return (float) (level - 4) / 6.0f;            // -0.5 .. 0.5
        case NoteParam::Ratchet: return (float) kRatchets[(size_t) juce::jmin (level - 1, 5)];
        case NoteParam::Cond:
        case NoteParam::Slide:
        case NoteParam::Mute:    return (float) level;
    }
    return 0.0f;
}

int noteValueLevel (NoteParam p, float v)
{
    switch (p)
    {
        case NoteParam::Velocity:
        case NoteParam::Gate:
        case NoteParam::Chance:  return juce::jlimit (1, 7, (int) std::lround (v * 7.0f));
        case NoteParam::Nudge:   return juce::jlimit (1, 7, (int) std::lround (v * 6.0f) + 4);
        case NoteParam::Ratchet:
        {
            int best = 0;
            for (int i = 1; i < (int) kRatchets.size(); ++i)
                if (std::abs (kRatchets[(size_t) i] - v) < std::abs (kRatchets[(size_t) best] - v)) best = i;
            return best + 1;
        }
        case NoteParam::Cond:
        case NoteParam::Slide:
        case NoteParam::Mute:    return 0;
    }
    return 0;
}

int ccLevelValue (int level)  { return (int) std::lround ((juce::jlimit (1, 7, level) - 1) * 127.0 / 6.0); }
int ccValueLevel (int value)  { return value < 0 ? 0 : juce::jlimit (1, 7, 1 + (int) std::lround (value * 6.0 / 127.0)); }
float lfoLevelValue (int level) { return (float) (juce::jlimit (1, 7, level) - 4) / 3.0f; }
int lfoValueLevel (float v)   { return juce::jlimit (1, 7, (int) std::lround (juce::jlimit (-1.0f, 1.0f, v) * 3.0f) + 4); }

int coveringOrigin (const Act& act, int step, int pitch)
{
    if (step < 0 || step >= 64) return -1;
    for (int o = step; o >= 0 && o >= step - 63; --o)
        for (const auto& n : act.steps[(size_t) o].notes)
            if (n.pitch == pitch && o + juce::jmax (1, n.lengthSteps) > step)
                return o;
    return -1;
}

int blockCellAct (const Block& b, int cell)
{
    const int len = juce::jlimit (1, 64, b.length);
    if (cell < 0 || cell >= len) return -1;
    for (int k = 0; k < len; ++k)
    {
        const int c = ((cell - k) % len + len) % len;
        const int a = b.cells[(size_t) c].actIndex;
        if (a >= 0) return a;
        if (a == kBlockCellBlank) return -1;
    }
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

int Surface::brushFor (const Context& ctx) const { return brush == kBrushFocus ? ctx.focusAct : brush; }

int Surface::notePitchFilter (const Act& a) const
{
    if (a.mode != Mode::Drum || a.drum.lanes.empty()) return -1;
    return a.drum.lanes[(size_t) juce::jlimit (0, (int) a.drum.lanes.size() - 1, noteLane)].midiNote;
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
    const int count = scaleCount (a);
    const int low   = rawSemitoneForRow (a.scale, a.key, base, 0);   // the bottom left pad
    int p = -1;
    switch (keysLayout)
    {
        case KeysLayout::InKey:
            p = rawSemitoneForRow (a.scale, a.key, base + row * keysRowStep (a) + col, 0);
            break;
        case KeysLayout::Octaves:
            // Eight rows are most of the MIDI range, so it starts lower. A
            // scale with more notes than a row has pads just runs on.
            p = rawSemitoneForRow (a.scale, a.key, base + row * juce::jmin (8, count) + col - (count > 8 ? count : 2 * count), 0);
            break;
        case KeysLayout::Fourths: p = low + 5 * row + col;     break;
        case KeysLayout::Wicki:   p = low + 5 * row + 2 * col; break;
        case KeysLayout::Thirds:  p = low + 3 * row + 4 * col; break;
        case KeysLayout::Piano:
        {
            const int key = row % 2 == 1 ? blackKeyPc (col) : col == 7 ? 12 : kWhiteKeys[col];
            if (key < 0) return -1;
            p = (low / 12 + row / 2) * 12 + key;
            break;
        }
    }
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
    arpShown = a.mode == Mode::Arp;

    if (act != lastAct)
    {
        holds.clear();
        page = 0;
        lfoHalf = 0;
        lastAct = act;
    }
    if (rowBase[(size_t) act] == kUnset) recentre (proj, act);
    else                                  clampRowBase (proj, act);   // lanes or scale may have changed

    // A note held on its own for a moment offers its conditions. From then on
    // letting go keeps the note.
    if (view == View::Step && holds.size() == 1 && ! lengthHeld && ! clearHeld)
    {
        auto& h = holds.front();
        const int o = h.origin();
        bool there = false;
        if (o >= 0 && o < 64) for (const auto& n : a.steps[(size_t) o].notes) there |= n.pitch == h.pitch || h.clears;
        if (! there || h.step / 8 != page) h.menu = false;
        else if (! h.menu && ! (h.used && ! h.clears && h.pendingRemove) && ctx.nowMs - h.since >= kHoldMenuMs) h.menu = h.used = true;
    }

    const bool paged = view == View::Step || view == View::Note || (view == View::Mod && modTarget >= 4);
    if (follow && ctx.playing && ctx.playStep >= 0 && paged && holds.empty() && ! lengthHeld)
        page = ctx.playStep / 8;
    page = juce::jlimit (0, pageCount (a) - 1, page);

    noteLane = juce::jlimit (0, juce::jmax (0, (int) a.drum.lanes.size() - 1), noteLane);

    const auto& blk = proj.blocks[(size_t) juce::jlimit (0, (int) proj.blocks.size() - 1, ctx.focusBlock)];
    arrPage = juce::jlimit (0, (juce::jlimit (1, 64, blk.length) - 1) / 32, arrPage);
    if (brush >= (int) proj.acts.size()) brush = kBrushFocus;
    if (view == View::Chords) refreshChords (proj, ctx);
}

// ---------------------------------------------------------------------------
// CHORDS
// ---------------------------------------------------------------------------

int Surface::heldChordSlot() const
{
    for (int c = 0; c < 8; ++c)
        if (pressed[(size_t) padId (1, c)] && chordPage * 8 + c <= chordCount) return chordPage * 8 + c;
    return -1;
}

void Surface::refreshChords (const Project& proj, const Context& ctx)
{
    const bool has = proj.chordTrackAct >= 0 && proj.chordTrackAct < (int) proj.acts.size();
    const auto& src = proj.acts[(size_t) (has ? proj.chordTrackAct : juce::jlimit (0, (int) proj.acts.size() - 1, ctx.focusAct))];
    std::array<int, 64> starts {};
    chordCount = has ? chordStarts (src, starts) : 0;
    for (int i = 0; i < chordCount; ++i) chordSlots[(size_t) i] = packStep (src.steps[(size_t) starts[(size_t) i]]);
    chordPage = juce::jlimit (0, chordCount / 8, chordPage);

    // The pads only change with the key, what is held and the slot before.
    // Working them out allocates, and this runs under the state lock.
    const int  slot   = heldChordSlot();
    const bool spread = pressed[(size_t) padId (0, 0)], first = pressed[(size_t) padId (0, 1)], second = pressed[(size_t) padId (0, 2)];
    const auto before = slot >= 0 && chordCount > 0 && ! first && ! second ? chordSlots[(size_t) ((slot - 1 + chordCount) % chordCount)] : kNoNotes;
    juce::uint64 sig = 1469598103934665603ULL;
    for (juce::uint64 v : { (juce::uint64) src.key, (juce::uint64) (int) src.scale, (juce::uint64) chordOctave,
                            (juce::uint64) (spread ? 1 : 0) + (first ? 2 : 0) + (second ? 4 : 0), before })
        sig = (sig ^ v) * 1099511628211ULL;
    if (sig == chordSig) return;
    chordSig = sig;
    const auto prev = unpackNotes (before);
    for (int r = 2; r < 8; ++r)
        for (int c = 0; c < 8; ++c)
        {
            PaletteShape sh;
            sh.kind      = r == 7 ? ChordKind::Triad : (ChordKind) (r - 2);
            sh.inversion = second ? 2 : first ? 1 : 0;
            sh.spread    = spread;
            sh.octave    = chordOctave + (c == 7 ? 1 : 0);
            auto chord = paletteChord (juce::jlimit (0, 11, src.key), src.scale, c % 7, r == 7, sh);
            if (! prev.empty()) chord = nearestVoicing (chord, prev);
            chordPads[(size_t) r][(size_t) c] = packNotes (chord);
        }
}

juce::uint64 Surface::padNotes (const Project& proj, int act, int row, int col) const
{
    if (view == View::Keys)
    {
        const int p = keysPitch (proj, act, row, col);
        return p < 0 ? kNoNotes : (kNoNotes << 8) | (juce::uint64) p;
    }
    if (view != View::Chords || row == 0) return kNoNotes;
    if (row == 1)
    {
        const int i = chordPage * 8 + col;
        return i < chordCount ? chordSlots[(size_t) i] : kNoNotes;
    }
    return chordPads[(size_t) row][(size_t) col];
}

void Surface::handleChords (const Project& proj, const Context& ctx, int id, bool isDown, std::vector<Command>& out)
{
    const int row = padRow (id), col = padCol (id);
    if (row == 0 && isDown && col >= 6) chordOctave = juce::jlimit (2, 8, chordOctave + (col == 7 ? 1 : -1));
    refreshChords (proj, ctx);
    if (! isDown || row < 2) return;
    if (const int slot = heldChordSlot(); slot >= 0)
    {
        Command c { Command::Type::PutChord };
        c.act   = ctx.focusAct;
        c.value = slot;
        c.notes = chordPads[(size_t) row][(size_t) col];
        out.push_back (c);
    }
}

void Surface::renderChords (const Project& proj, const Context& ctx, Frame& f) const
{
    juce::ignoreUnused (proj);
    const Rgb inKey { 70, 30, 110 }, tonic { 120, 90, 0 }, borrowed { 0, 50, 90 }, slotCol { 60, 60, 60 };
    int now = 0;
    for (int i = 0; i < 12; ++i) if (ctx.chordValid && ctx.chordPcs[(size_t) i]) now |= 1 << i;
    for (int r = 2; r < 8; ++r)
        for (int c = 0; c < 8; ++c)
        {
            int mask = 0;
            const auto v = chordPads[(size_t) r][(size_t) c];
            for (int i = 0; i < 8; ++i) if (const int n = (int) ((v >> (8 * i)) & 0xFF); n < 128) mask |= 1 << (n % 12);
            Rgb col = r == 7 ? dim (borrowed, 0.6f) : dim (c % 7 == 0 ? tonic : inKey, r == 2 ? 0.9f : r % 2 == 1 ? 0.2f : 0.4f);
            if (now != 0 && mask == now) col = playingMix (ctx, Rgb { 0, 110, 50 }, 1.0f);
            if (pressed[(size_t) padId (r, c)]) col = { 0, 127, 0 };
            f[(size_t) padId (r, c)] = col;
        }
    for (int c = 0; c < 8; ++c)
    {
        const int i = chordPage * 8 + c;
        Rgb col = i < chordCount ? slotCol : i == chordCount ? dim (slotCol, 0.1f) : kOff;
        if (i < chordCount && i == ctx.chordIndex) col = playingMix (ctx, Rgb { 0, 110, 50 }, 1.0f);
        if (pressed[(size_t) padId (1, c)] && i <= chordCount) col = kWhite;
        f[(size_t) padId (1, c)] = col;
    }
    const Rgb holdCol { 0, 90, 110 };
    for (int c = 0; c < 3; ++c) f[(size_t) padId (0, c)] = pressed[(size_t) padId (0, c)] ? kWhite : dim (holdCol, c == 0 ? 0.6f : 0.25f);
    f[(size_t) padId (0, 6)] = dim (kColLength, chordOctave < 5 ? 1.0f : 0.15f);
    f[(size_t) padId (0, 7)] = dim (kColLength, chordOctave > 5 ? 1.0f : 0.15f);
}

Surface::Hold* Surface::findHold (int id)
{
    for (auto& h : holds) if (h.id == id) return &h;
    return nullptr;
}

const Surface::Hold* Surface::menuHold() const
{
    if (view != View::Step || lengthHeld || clearHeld) return nullptr;
    for (const auto& h : holds) if (h.menu && h.step / 8 == page) return &h;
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
    const auto& a = proj.acts[(size_t) act];
    if (view == View::Keys)
    {
        auto& kb = keysBase[(size_t) act];
        if (kb == kUnset) kb = rowForPitch (a.scale, a.key, 48, 0);
        // A piano always starts on C, so it only moves by octaves.
        if (keysLayout == KeysLayout::Piano) rows = rows > 0 ? scaleCount (a) : -scaleCount (a);
        kb += rows;
        // Keep at least the bottom-left pad playable.
        while (rawSemitoneForRow (a.scale, a.key, kb, 0) < 0) ++kb;
        while (kb > 0 && rawSemitoneForRow (a.scale, a.key, kb, 0) > 120) --kb;
        return;
    }
    if (view == View::Chords) { chordOctave = juce::jlimit (2, 8, chordOctave + (rows > 0 ? 1 : -1)); return; }
    if (view == View::Note)
    {
        // Drum: pick the lane the per-note parameters edit.
        if (a.mode == Mode::Drum && ! a.drum.lanes.empty())
            noteLane = juce::jlimit (0, (int) a.drum.lanes.size() - 1, noteLane + (rows > 0 ? 1 : -1));
        return;
    }
    if (view != View::Step) return;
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

    // Shift + grid pad in STEP / KEYS on a pad without dynamics: pick the
    // entry velocity (column = level). Releases fall through: a pad pressed
    // before Shift still ends its hold normally.
    if (isGridPad (id) && isDown && velocityPickerShown (ctx))
    {
        Command c { Command::Type::SetEntryVelocity };
        c.value = kEntryVelocities[(size_t) padCol (id)];
        out.push_back (c);
        return;
    }
    pressed[(size_t) id] = isDown;

    if (isGridPad (id))
    {
        switch (view)
        {
            case View::Step:    handleStep    (proj, ctx, id, isDown, vel, out); break;
            case View::Note:    handleNote    (proj, ctx, id, isDown, out);      break;
            case View::Mod:     handleMod     (proj, ctx, id, isDown, out);      break;
            case View::Gen:     handleGen     (proj, ctx, id, isDown, out);      break;
            case View::Scale:   handleScale   (proj, ctx, id, isDown, out);      break;
            case View::Acts:    handleActs    (proj, ctx, id, isDown, out);      break;
            case View::Arrange: handleArrange (proj, ctx, id, isDown, out);      break;
            case View::Perform: handlePerform (proj, ctx, id, isDown, out);      break;
            case View::Chords:  handleChords  (proj, ctx, id, isDown, out);      break;
            case View::Keys:    break;   // played on the MIDI thread by the hub; lit from `pressed`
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
            if (h->clears && ! h->used)
                out.push_back ({ Command::Type::ClearStep, actIdx, h->origin() });
            else if (h->pendingRemove && ! h->used)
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
    if (const auto* h = menuHold())
    {
        const int heldRow = padRow (h->id), o = h->origin();
        if (row != heldRow)
        {
            const auto pick = holdChoice (menuTopRow (heldRow) - row, col);
            const auto now  = a.steps[(size_t) o].trig;
            auto chance = [&] (float v)
            {
                Command c { Command::Type::SetStepParam, actIdx, o, h->clears ? -1 : h->pitch, (int) NoteParam::Chance };
                c.f = v;
                out.push_back (c);
            };
            auto trig = [&] (const TrigCondition& t)
            {
                Command c { Command::Type::SetStepTrig, actIdx, o };
                c.trig = t;
                out.push_back (c);
            };
            if (pick.kind == HoldChoice::Kind::Chance) chance (pick.chance);
            if (pick.kind == HoldChoice::Kind::Always) { chance (1.0f); trig ({}); }
            if (pick.kind == HoldChoice::Kind::Cond)   trig (sameTrig (pick.trig, now) ? TrigCondition {} : pick.trig);   // again: off
            return;
        }
        // Its own row still sets the length, below.
        if (col <= padCol (h->id)) return;
    }
    if (step >= actLength (a)) return;
    if (clearHeld)
    {
        out.push_back ({ Command::Type::ClearStep, actIdx, step });
        return;
    }

    const int pitch = stepRowPitch (a, actIdx, row);
    if (pitch < 0) return;
    const int base = rowBase[(size_t) actIdx] == kUnset ? 0 : rowBase[(size_t) actIdx];

    // Drum: the lane tapped last is the one the NOTE view edits.
    if (a.mode == Mode::Drum)
        noteLane = base + row;

    // Poly with chord assist: a tap stamps the chord, a tap on a note clears
    // the step (the grid's rules).
    if (a.mode == Mode::Poly && proj.chordAssistOn)
    {
        const int rootRow = base + row;
        // Hold a chord and tap further right on its row: the chord's length.
        for (auto& held : holds)
        {
            if (held.pitch != pitch || held.step >= step) continue;
            const int o = held.origin();
            for (const auto& n : a.steps[(size_t) o].notes)
            {
                Command c { Command::Type::SetNoteLength, actIdx, o, n.pitch, step - o + 1 };
                c.velocity = n.velocity;
                out.push_back (c);
            }
            held.used = true;
            return;
        }
        Hold h;
        h.id = id;
        h.step = step;
        h.pitch = pitch;
        h.since = ctx.nowMs;
        h.clears = true;
        if (const int origin = coveringOrigin (a, step, pitch); origin >= 0)
        {
            h.pendingRemove = true;   // empties the step when it comes up
            h.removeStep = origin;
            holds.push_back (h);
            return;
        }
        h.used = true;
        holds.push_back (h);
        Command c { Command::Type::StampChord, actIdx, step, pitch, rootRow };
        c.velocity = juce::jlimit (0.25f, 1.0f, vel);
        out.push_back (c);
        for (int off : chordAssistRowOffsets (proj.chordAssistVoicing, proj.chordAssistInversion, a.scale))
        {
            const int p = rawSemitoneForRow (a.scale, a.key, rootRow + off, 0);
            if (p < 0 || p > 127) continue;
            Command au { Command::Type::Audition, actIdx, step, p };
            au.velocity = c.velocity;
            out.push_back (au);
        }
        return;
    }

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
    h.since = ctx.nowMs;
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

void Surface::handleNote (const Project& proj, const Context& ctx, int id, bool isDown,
                          std::vector<Command>& out)
{
    const int actIdx = ctx.focusAct;
    const auto& a = proj.acts[(size_t) actIdx];
    const int row = padRow (id), col = padCol (id);

    if (! isDown) { dropHold (id); return; }

    if (row == 0)
    {
        const auto p = (NoteParam) col;
        if (! noteParamAvailable (a, p)) return;
        if (p != noteParam) announcement = arpKeysPage (a, p) ? "KEYS" : noteParamName (p);
        noteParam = p;
        holds.clear();
        return;
    }

    const int step = page * 8 + col;
    if (lengthHeld)
    {
        out.push_back ({ Command::Type::SetActLength, actIdx, 0, 0, juce::jlimit (1, 64, step + 1) });
        return;
    }
    if (arpKeysPage (a, noteParam))
    {
        if (const int p = arpKeyPitch (a, row - 1, col, 8); p >= 0) out.push_back ({ Command::Type::ToggleArpKey, actIdx, 0, p });
        return;
    }
    if (step >= actLength (a)) return;
    if (! noteParamAvailable (a, noteParam)) return;

    const int filter = notePitchFilter (a);
    auto stepHasTarget = [&] (int s)
    {
        for (const auto& n : a.steps[(size_t) s].notes)
            if (filter < 0 || n.pitch == filter) return true;
        return false;
    };
    auto set = [&] (int s, float v, bool toggle)
    {
        if (isPerNoteParam (noteParam) && ! stepHasTarget (s)) return;
        Command c { Command::Type::SetStepParam, actIdx, s, filter, (int) noteParam };
        c.f = v;
        c.flag = toggle;
        out.push_back (c);
    };

    if (clearHeld)   // CLEAR + column: back to the default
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
        set (step, def, false);
        return;
    }

    // Hold one column and tap another: ramp between them.
    if (isRampParam (noteParam))
        for (auto& h : holds)
        {
            if (h.step < 0 || h.step == step) continue;
            const float va = noteLevelValue (noteParam, h.level), vb = noteLevelValue (noteParam, row);
            const int lo = juce::jmin (h.step, step), hi = juce::jmax (h.step, step);
            for (int s = lo; s <= hi; ++s)
            {
                const float t = (float) (s - h.step) / (float) (step - h.step);
                set (s, va + (vb - va) * t, false);
            }
            h.used = true;
            return;
        }

    const bool toggle = noteParam == NoteParam::Slide || noteParam == NoteParam::Mute;
    set (step, noteLevelValue (noteParam, row), toggle);

    Hold h;
    h.id = id;
    h.step = step;
    h.level = row;
    holds.push_back (h);
}

void Surface::handleMod (const Project& proj, const Context& ctx, int id, bool isDown,
                         std::vector<Command>& out)
{
    const int actIdx = ctx.focusAct;
    const auto& a = proj.acts[(size_t) actIdx];
    const int row = padRow (id), col = padCol (id);

    if (! isDown) { dropHold (id); return; }

    if (row == 0)
    {
        if (col == modTarget && col < 4)
        {
            lfoDraw = ! lfoDraw;
            if (lfoDraw && a.lfos[(size_t) col].shape != LFOShape::Drawn)
                out.push_back ({ Command::Type::SetLfo, actIdx, 0, 0, col, 0.8f, false, (int) LfoField::Draw });
            announcement = lfoDraw ? "DRAW" : "LFO " + std::to_string (col + 1);
        }
        else
        {
            if (col != modTarget)
                announcement = (col < 4 ? "LFO " : "CC ") + std::to_string (col % 4 + 1);
            modTarget = col;
            lfoDraw = false;
            lfoHalf = 0;
        }
        holds.clear();
        return;
    }

    if (modTarget >= 4)   // ---- CC lane ----
    {
        const int lane = modTarget - 4;
        const int step = page * 8 + col;
        if (lengthHeld)
        {
            out.push_back ({ Command::Type::SetActLength, actIdx, 0, 0, juce::jlimit (1, 64, step + 1) });
            return;
        }
        if (step >= actLength (a)) return;
        auto setCc = [&] (int s, int v) { out.push_back ({ Command::Type::SetCc, actIdx, s, 0, lane, 0.8f, false, v }); };
        if (clearHeld) { setCc (step, -1); return; }

        for (auto& h : holds)
        {
            if (h.step < 0 || h.step == step) continue;
            const int va = ccLevelValue (h.level), vb = ccLevelValue (row);
            const int lo = juce::jmin (h.step, step), hi = juce::jmax (h.step, step);
            for (int s = lo; s <= hi; ++s)
                setCc (s, (int) std::lround (va + (vb - va) * (double) (s - h.step) / (double) (step - h.step)));
            h.used = true;
            return;
        }
        const int cur = a.ccLanes[(size_t) lane].values[(size_t) step];
        setCc (step, ccValueLevel (cur) == row ? -1 : ccLevelValue (row));   // tap the top of a bar: clear
        Hold h;
        h.id = id;
        h.step = step;
        h.level = row;
        holds.push_back (h);
        return;
    }

    const int slot = modTarget;
    auto lfo = [&] (LfoField fld, int iv, float fv)
    {
        out.push_back ({ Command::Type::SetLfo, actIdx, iv, 0, slot, 0.8f, false, (int) fld, fv });
    };

    if (lfoDraw)   // ---- drawing a cycle ----
    {
        const int point = lfoHalf * 8 + col;
        if (clearHeld) { lfo (LfoField::Point, point, 0.0f); return; }
        for (auto& h : holds)
        {
            if (h.step < 0 || h.step == point) continue;
            const float va = lfoLevelValue (h.level), vb = lfoLevelValue (row);
            const int lo = juce::jmin (h.step, point), hi = juce::jmax (h.step, point);
            for (int p = lo; p <= hi; ++p)
                lfo (LfoField::Point, p, va + (vb - va) * (float) (p - h.step) / (float) (point - h.step));
            h.used = true;
            return;
        }
        lfo (LfoField::Point, point, lfoLevelValue (row));
        Hold h;
        h.id = id;
        h.step = point;
        h.level = row;
        holds.push_back (h);
        return;
    }

    // ---- LFO settings ----
    switch (row)
    {
        case 7:
            lfo (LfoField::Shape, col, 0.0f);
            if ((LFOShape) col == LFOShape::Drawn) lfoDraw = true;
            break;
        case 6:
            if (col < (int) kLfoRates.size()) lfo (LfoField::Rate, kLfoRates[(size_t) col], 0.0f);
            else                              lfo (LfoField::Synced, a.lfos[(size_t) slot].synced ? 0 : 1, 0.0f);
            break;
        case 5: lfo (LfoField::Depth, 0, kLfoDepths[(size_t) col]); break;
        case 4:
            if (col < 4) lfo (LfoField::Target, col, 0.0f);
            else         lfo (LfoField::Cc, kLfoCcs[(size_t) (col - 4)], 0.0f);
            break;
        case 3:
            if (col == 0) lfo (LfoField::Reset,  a.lfos[(size_t) slot].resetOnSwitch ? 0 : 1, 0.0f);
            if (col == 1) lfo (LfoField::Smooth, a.lfos[(size_t) slot].drawnSmooth ? 0 : 1, 0.0f);
            if (col >= 3 && col <= 5) lfo (LfoField::Target, col + 1, 0.0f);     // pitch, ratchet, strum
            if (col == 7)
            {
                lfoDraw = true;
                if (a.lfos[(size_t) slot].shape != LFOShape::Drawn) lfo (LfoField::Draw, 0, 0.0f);
            }
            break;
        default: break;
    }
}

namespace
{
    constexpr std::array<float, 3> kAcidWidths  { 0.1f, 0.45f, 1.0f };
    constexpr std::array<int, 3>   kChordCounts { 2, 4, 8 };
    constexpr std::array<int, 8>   kCounterPads { 0, 2, 3, 4, 5, 6, 7, 8 };   // steps between hits
    constexpr std::array<int, 8>   kShapePads   { 0, 2, 3, 4, 5, 6, 7, 8 };   // corners
    // The drum engines on the last three style pads.
    constexpr std::array<int, 3>   kEnginePads  { kEngineMap, kEngineShapes, kEngineCounters };

    // The role the generator will really use in this mode.
    int pitchedRole (const Act& a)
    {
        const int r = a.gen.melRole;
        return r == (a.mode == Mode::Poly ? (int) kRoleAcid : (int) kRoleChords) ? (int) kRoleMelody : r;
    }
}

void Surface::handleGen (const Project& proj, const Context& ctx, int id, bool isDown,
                         std::vector<Command>& out)
{
    if (! isDown) return;
    const int actIdx = ctx.focusAct;
    const auto& a = proj.acts[(size_t) actIdx];
    const int row = padRow (id), col = padCol (id);
    auto set = [&] (GenField fld, int iv, float fv)
    {
        out.push_back ({ Command::Type::SetGen, actIdx, 0, 0, iv, 0.8f, false, (int) fld, fv });
    };
    auto action = [&] (GenAction g) { out.push_back ({ Command::Type::Gen, actIdx, 0, 0, (int) g }); };
    const float fv = (float) col / 7.0f;

    if (row == 0)
    {
        static const GenAction drum[8]  { GenAction::Dice, GenAction::Next, GenAction::Thin,    GenAction::Thicken,
                                          GenAction::Mutate, GenAction::Humanize, GenAction::RotLeft, GenAction::RotRight };
        static const GenAction pitch[8] { GenAction::Dice, GenAction::Next, GenAction::OctDown, GenAction::OctUp,
                                          GenAction::Mutate, GenAction::Humanize, GenAction::RotLeft, GenAction::RotRight };
        if (! canGenerate (a.mode) && col < 4) return;   // Arp / Chord: transforms only
        if (a.mode == Mode::Chord && col < 6) return;     // degree rows: rotate only
        action (a.mode == Mode::Drum ? drum[col] : pitch[col]);
        return;
    }
    if (! canGenerate (a.mode)) return;

    if (a.mode == Mode::Drum && a.gen.drumEngine >= kEngineMap && row <= 5)
    {
        // One row per shape, drum counter or fill.
        const int item = 5 - row, e = a.gen.drumEngine;
        if (item < 0 || row == 0 || (e == kEngineShapes && item >= kNumGenShapes)) return;
        const int v = e == kEngineShapes ? kShapePads[(size_t) col] : e == kEngineCounters ? kCounterPads[(size_t) col] : 0;
        set (GenField::ListItem, item * 32 + v, fv);
        return;
    }
    if (a.mode == Mode::Drum)
    {
        switch (row)
        {
            case 7: case 6:
            {
                const int idx = (7 - row) * 8 + col;
                if (idx < numDrumStyles()) set (GenField::Style, idx, 0.0f);
                else if (idx >= 13) set (GenField::Engine, kEnginePads[(size_t) (idx - 13)], 0.0f);
                break;
            }
            case 5: set (GenField::Density, 0, fv); break;
            case 4: set (GenField::Sync,    0, fv); break;
            case 3: set (GenField::Ghosts,  0, fv); break;
            case 2: set (GenField::Hats,    0, fv); break;
            case 1: set (GenField::Fills,   0, fv); break;
            default: break;
        }
        return;
    }

    const int role = pitchedRole (a);
    const bool acid = role == kRoleAcid, chords = role == kRoleChords;
    if (row == 7 && col == 3) { set (GenField::Role, role == kRoleMuse ? kRoleShapes : kRoleMuse, 0.0f); return; }
    if (role >= kRoleMuse && row >= 2 && ! (row == 7 && col < 3))
    {
        // Muse: DICE sets its sliders, the pads its octave. Shapes: corners.
        if (role == kRoleMuse && row == 2 && col < 7) set (GenField::Octave, col + 1, 0.0f);
        if (role == kRoleShapes && row >= 3 && row <= 6) set (GenField::ListItem, (6 - row) * 32 + kShapePads[(size_t) col], 0.0f);
        return;
    }
    switch (row)
    {
        case 7:
            if (col < 3) set (GenField::Role, col < 2 ? col : a.mode == Mode::Poly ? (int) kRoleChords : (int) kRoleAcid, 0.0f);
            if (col == 4 && ! chords) set (GenField::Follow, a.gen.melFollowAct < 0 ? 1 : 0, 0.0f);
            if (col >= 5)
            {
                if (acid)        set (GenField::AcidColour, 0, kAcidWidths[(size_t) (col - 5)]);
                else if (chords) set (GenField::ChordCount, kChordCounts[(size_t) (col - 5)], 0.0f);
                else if (role == kRoleMelody) set (GenField::Range, col - 4, 0.0f);
            }
            break;
        case 6: set (GenField::Density, 0, fv); break;
        case 5:
            if (chords) { if (col < numChordStyles()) set (GenField::ChordStyle, col, 0.0f); }
            else        set (acid ? GenField::AcidSlide : GenField::Change, 0, fv);
            break;
        case 4: set (acid ? GenField::AcidAccent : GenField::Smooth, 0, fv); break;
        case 3:
            if (chords)    { if (col < 4) set (GenField::ChordColour, col, 0.0f); }
            else if (acid) set (GenField::AcidJump, 0, fv);
            else           set (GenField::Length, kGenLengths[(size_t) col], 0.0f);
            break;
        case 2: if (col < 7) set (GenField::Octave, col + 1, 0.0f); break;
        case 1:
            if (col == 0) set (GenField::Keep, a.gen.lockRhythm ? 0 : 1, 0.0f);
            if (col == 1) set (GenField::Keep, a.gen.lockPitch  ? 0 : 2, 0.0f);
            if (col >= 3 && ! acid && ! chords && role < kRoleMuse) set (GenField::Phrase, 0, (float) (col - 3) / 4.0f);
            break;
        default: break;
    }
}

void Surface::handleScale (const Project& proj, const Context& ctx, int id, bool isDown,
                           std::vector<Command>& out)
{
    if (! isDown) return;
    const int actIdx = ctx.focusAct;
    const auto& a = proj.acts[(size_t) actIdx];
    const int row = padRow (id), col = padCol (id);
    auto cmd = [&] (Command::Type t, int value, int arg = 0)
    {
        out.push_back ({ t, actIdx, 0, 0, value, 0.8f, false, arg });
    };

    switch (row)
    {
        case 7: if (const int pc = blackKeyPc (col); pc >= 0) cmd (Command::Type::SetKey, pc); break;
        case 6: if (col < 7) cmd (Command::Type::SetKey, kWhiteKeys[col]); break;
        case 5: if (col < kNumFollowModes && a.mode != Mode::Drum) cmd (Command::Type::SetChordFollow, col); break;
        case 4: case 3:
        {
            const int idx = (4 - row) * 8 + col;
            if (idx < (int) kScalePads.size()) cmd (Command::Type::SetScale, (int) kScalePads[(size_t) idx]);
            break;
        }
        case 2:
            if (col < 5) cmd (Command::Type::SetAssist, col, (int) AssistField::Voicing);
            else         cmd (Command::Type::SetAssist, col - 5, (int) AssistField::Inversion);
            break;
        case 1:
            if (col == 0) cmd (Command::Type::SetAssist, proj.chordAssistOn ? 0 : 1, (int) AssistField::On);
            if (col >= 1 && col <= kNumKeysLayouts)
            {
                keysLayout = (KeysLayout) (col - 1);
                announcement = keysLayoutName (keysLayout);
            }
            if (col == 7 && a.mode == Mode::Poly) cmd (Command::Type::ToggleChordTrack, 0);
            break;
        case 0: if (col < 7) cmd (Command::Type::SetOctave, col - 3); break;
        default: break;
    }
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
        if (col == 2 || col == 3)   // the screen: the view before, the next one
        {
            const int v = (ctx.seqView + (col == 3 ? 1 : kNumSeqViews - 1)) % kNumSeqViews;
            out.push_back ({ Command::Type::SetSeqView, 0, 0, 0, v });
            announcement = juce::String (seqViewName (v)).toUpperCase().toStdString();
        }
        if (col >= 4) out.push_back ({ Command::Type::StartFrom, ctx.focusAct, 0, 0, col - 4 });
        return;
    }
    if (row == 1)
    {
        static const View launch[5] { View::Gen, View::Note, View::Mod, View::Scale, View::Arrange };
        if (col < 5) setView (launch[col]);
        else if (const Mode m = proj.acts[(size_t) ctx.focusAct].mode; m == Mode::Mono || m == Mode::Poly)
            out.push_back ({ Command::Type::ToggleCanon, ctx.focusAct, 0, 0, col - 5 });
        return;
    }
    if (row == 0 && col < (int) kActRates.size())
        out.push_back ({ Command::Type::SetActRate, ctx.focusAct, 0, 0, kActRates[(size_t) col] });
    juce::ignoreUnused (proj);
}

void Surface::handleArrange (const Project& proj, const Context& ctx, int id, bool isDown,
                             std::vector<Command>& out)
{
    const int row = padRow (id), col = padCol (id);
    const int blk = juce::jlimit (0, (int) proj.blocks.size() - 1, ctx.focusBlock);
    const auto& b = proj.blocks[(size_t) blk];
    const int len = juce::jlimit (1, 64, b.length);

    if (! isDown) { dropHold (id); return; }

    auto setCell = [&] (int cell, int actIndex)
    {
        out.push_back ({ Command::Type::SetBlockCell, 0, cell, 0, blk, 0.8f, false, actIndex });
    };

    auto takeOut = [&] (int cell)
    {
        out.push_back ({ Command::Type::SetBlockCell, 0, cell, 0, blk, 0.8f, true, kBlockCellEmpty });
    };

    if (row >= 4)
    {
        const int cell = arrPage * 32 + (7 - row) * 8 + col;
        if (lengthHeld)
        {
            out.push_back ({ Command::Type::SetBlockLength, 0, 0, 0, blk, 0.8f, false, juce::jlimit (1, 64, cell + 1) });
            return;
        }
        // A Block's length is the number of Acts in its sequence, and new
        // Blocks start at 1. Painting past the end therefore GROWS the
        // sequence to include that cell; clearing past the end does nothing.
        auto growTo = [&] (int lastCell)
        {
            if (lastCell >= len)
                out.push_back ({ Command::Type::SetBlockLength, 0, 0, 0, blk, 0.8f, false,
                                 juce::jlimit (1, 64, lastCell + 1) });
        };
        if (clearHeld) { if (cell < len) takeOut (cell); return; }
        const int paint = brushFor (ctx);
        for (auto& h : holds)
        {
            if (h.step < 0 || h.step == cell) continue;
            growTo (juce::jmax (h.step, cell));
            for (int c = juce::jmin (h.step, cell); c <= juce::jmax (h.step, cell); ++c)
                setCell (c, paint);
            h.used = true;
            return;
        }
        if (cell >= len)
        {
            growTo (cell);
            setCell (cell, paint);   // a stale stamp past the end is replaced, not toggled
        }
        else
        {
            if (b.cells[(size_t) cell].actIndex == paint && paint != kBlockCellEmpty) takeOut (cell); else setCell (cell, paint);
        }
        Hold h;
        h.id = id;
        h.step = cell;
        holds.push_back (h);
        return;
    }
    if (row == 3)
    {
        if (col == 0) brush = brush == kBlockCellBlank ? kBrushFocus : kBlockCellBlank;
        if (col == 1) brush = brush == kBlockCellEmpty ? kBrushFocus : kBlockCellEmpty;
        if (col >= 4)
            out.push_back ({ Command::Type::SetBlockLength, 0, 0, 0, blk, 0.8f, false, kBlockLengths[(size_t) (col - 4)] });
        return;
    }
    if (row == 2)
    {
        if (col == 0) out.push_back ({ Command::Type::ToggleSeq });
        return;
    }
    // Rows 1-0: the 16 Acts as brushes.
    brush = (1 - row) * 8 + col;
}

juce::uint32 Surface::heldFx() const
{
    juce::uint32 m = 0;
    if (view == View::Perform)
        for (int c = 0; c < 8; ++c)
            if (pressed[(size_t) padId (3, c)]) m |= 1u << c;
    return m;
}

void Surface::handlePerform (const Project& proj, const Context& ctx, int id, bool isDown,
                             std::vector<Command>& out)
{
    if (! isDown) return;                   // what is held is read by the hub
    const int row = padRow (id), col = padCol (id);
    Command c;
    if (row >= 6)
    {
        c.type = Command::Type::SelectAct;
        c.value = (7 - row) * 8 + col;
    }
    else if (row >= 4)
    {
        const auto& a = proj.acts[(size_t) ctx.focusAct];
        const int lane = (5 - row) * 8 + col;
        if (a.mode != Mode::Drum || lane >= (int) a.drum.lanes.size()) return;
        c.type = Command::Type::ToggleLaneMute;
        c.act = ctx.focusAct;
        c.value = lane;
        c.flag = holdsMutes();
    }
    else if (row == 2)
    {
        c.type = Command::Type::SetSceneFader;
        c.f = (float) col / 7.0f;
    }
    else if (row == 1 && col < 5)
    {
        c.type = Command::Type::SetLaunch;
        c.value = col < 4 ? col : (int) proj.launch;
        c.flag = col < 4 ? proj.launchCarryOn : ! proj.launchCarryOn;
    }
    else if (row == 1 && col == 7) c.type = Command::Type::RecordSong;
    else return;
    out.push_back (c);
}

void Surface::pressViewButton (View primary, View again, View shifted)
{
    if (shiftHeld)             setView (shifted);
    else if (view == primary)  setView (again);
    else if (view == again)    setView (primary);
    else                       setView (primary);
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
            if (isDown && shiftHeld)
            {
                // Shift+CLEAR clears what the view is about.
                if (view == View::Mod && modTarget >= 4)
                    out.push_back ({ Command::Type::ClearCcLane, ctx.focusAct, 0, 0, modTarget - 4 });
                else if (view == View::Mod && lfoDraw)
                    out.push_back ({ Command::Type::SetLfo, ctx.focusAct, -1, 0, modTarget, 0.8f, false, (int) LfoField::Point, 0.0f });
                else
                    out.push_back ({ Command::Type::ClearAct, ctx.focusAct });
                clearHeld = false;
            }
            return;
        case Button::Hear:
        case Button::Fill:
        {
            // Hear notes, or with Shift the fill while it is held. Letting
            // go ends the fill even when Shift came up first.
            if (hit.button == Button::Hear && ! shiftHeld && ! fillHeld)
            {
                if (isDown) out.push_back ({ Command::Type::ToggleHear });
                return;
            }
            if (! isDown && ! fillHeld) return;
            fillHeld = isDown;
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
        case Button::Right:
        {
            if (! isDown) return;
            const bool right = hit.button == Button::Right;
            if (view == View::Keys) { scroll (proj, ctx, right ? 1 : -1); return; }
            if (view == View::Chords) { chordPage = juce::jlimit (0, chordCount / 8, chordPage + (right ? 1 : -1)); return; }
            if (view == View::Step || view == View::Note || (view == View::Mod && modTarget >= 4))
            {
                if (lengthHeld)
                {
                    // A page of eight more, or fewer, and show the new end.
                    const int len  = actLength (a);
                    const int next = right ? juce::jmin (64, (len / 8 + 1) * 8) : juce::jmax (8, (len - 1) / 8 * 8);
                    if (right ? next <= len : next >= len) return;
                    out.push_back ({ Command::Type::SetActLength, ctx.focusAct, 0, 0, next });
                    page = (next - 1) / 8;
                    holds.clear();
                    return;
                }
                if (right) page = shiftHeld ? pageCount (a) - 1 : juce::jmin (pageCount (a) - 1, page + 1);
                else       page = shiftHeld ? 0 : juce::jmax (0, page - 1);
                // STEP: a held note stays held, so its end can be on another page.
                if (view == View::Step) for (auto& h : holds) h.used = true;
                else                    holds.clear();
                return;
            }
            if (view == View::Mod && lfoDraw) { lfoHalf = right ? 1 : 0; holds.clear(); return; }
            if (view == View::Arrange)
            {
                const auto& blk = proj.blocks[(size_t) juce::jlimit (0, (int) proj.blocks.size() - 1, ctx.focusBlock)];
                const int pages = (juce::jlimit (1, 64, blk.length) + 31) / 32;
                arrPage = juce::jlimit (0, pages - 1, arrPage + (right ? 1 : -1));
                holds.clear();
            }
            return;
        }
        case Button::ViewActs:
            if (isDown && ! shiftHeld && view == View::Arrange) setView (View::Perform);
            else if (isDown) pressViewButton (View::Acts, View::Arrange, View::Gen);
            return;
        case Button::ViewStep:    if (isDown) pressViewButton (View::Step, View::Note,    View::Mod);   return;
        case Button::ViewKeys:    if (isDown) pressViewButton (View::Keys, View::Scale,   View::Chords); return;
        case Button::ViewGen:     if (isDown) setView (View::Gen);     return;
        case Button::ViewMod:     if (isDown) setView (View::Mod);     return;
        case Button::ViewArrange: if (isDown) setView (View::Arrange); return;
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
        case Button::Play:
            if (isDown) out.push_back ({ shiftHeld ? Command::Type::ToggleMute : Command::Type::TogglePlay });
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
    const bool cols = view == View::Note || (view == View::Mod && modTarget >= 4);
    if (view != View::Step && ! cols) return w;
    const auto& a = proj.acts[(size_t) ctx.focusAct];
    w.valid = true;
    w.act = ctx.focusAct;
    w.stepBegin = page * 8;
    w.stepCount = juce::jmin (8, actLength (a) - page * 8);
    w.rowLo = rowBase[(size_t) ctx.focusAct] == kUnset ? 0 : rowBase[(size_t) ctx.focusAct];
    w.rowCount = 8;
    w.drum = a.mode == Mode::Drum;
    w.columnsOnly = cols;
    if (a.mode == Mode::Chord) w.valid = false;   // legacy Chord grids are not outlined
    return w;
}

void Surface::renderStep (const Project& proj, const Context& ctx, Frame& f) const
{
    const int actIdx = juce::jlimit (0, (int) proj.acts.size() - 1, ctx.focusAct);
    const auto& a = proj.acts[(size_t) actIdx];
    const int len = actLength (a);
    const int base = rowBase[(size_t) actIdx] == kUnset ? 0 : rowBase[(size_t) actIdx];
    const bool drum = a.mode == Mode::Drum;
    const Rgb modeCol = modeRgb (ctx, a.mode);
    const Guides gd = guidesFor (ctx);
    const float wave = pulseWave (ctx);
    // The Inspector's note pulses towards white (Classic) or the selection
    // colour (themed: notes are already white there).
    const Rgb focusCol = currentRgb (ctx, kWhite);
    const Rgb recCol   = currentRgb (ctx, Rgb { 110, 0, 0 });

    for (int r = 0; r < 8; ++r)
    {
        const int pitch = stepRowPitch (a, actIdx, r);
        const int lane = base + r;
        const Rgb rowCol = drum ? laneRgb (ctx, a, lane) : modeCol;
        // A polymeter lane stops at its own length, like the grid's shading.
        const int rowLen = (drum && lane < (int) a.drum.lanes.size())
                               ? juce::jmin (len, laneLength (a, a.drum.lanes[(size_t) lane])) : len;
        const int rowPlay = lanePlayStep (a, lane, ctx);
        const bool rootRow = isPitched (a.mode) && pitch >= 0 && ((pitch - a.key) % 12 + 12) % 12 == 0;
        for (int c = 0; c < 8; ++c)
        {
            const int step = page * 8 + c;
            Rgb col = kPastEnd;
            if (lengthHeld)
                col = lengthOverlay (step, len);
            else if (step < rowLen && pitch >= 0)
            {
                const bool beat = step % 4 == 0;
                col = rootRow ? (beat ? gd.rootBeat : gd.root) : (beat ? gd.beat : gd.empty);
                if (drum) col = dim (rowCol, beat ? 0.07f : 0.035f);

                const int origin = coveringOrigin (a, step, pitch);
                const Note* n = nullptr;
                if (origin >= 0)
                    for (const auto& x : a.steps[(size_t) origin].notes)
                        if (x.pitch == pitch) { n = &x; break; }
                const bool muted = origin >= 0 && a.steps[(size_t) origin].muted;

                if (origin == step)
                {
                    const float v = n != nullptr ? n->velocity : 0.8f;
                    float k = 0.3f + 0.7f * juce::jlimit (0.0f, 1.0f, v);
                    // Might not play: a step condition or a note chance
                    // under 100% breathes between ~55% and full.
                    const bool maybe = a.steps[(size_t) step].trig.type != TrigConditionType::None
                                    || (n != nullptr && n->probability < 0.999f);
                    if (maybe) k *= 0.55f + 0.45f * wave;
                    col = dim (rowCol, muted ? 0.1f : k);
                }
                else if (origin >= 0)
                    col = dim (rowCol, muted ? 0.05f : 0.16f);

                if (origin < 0 && ctx.recCursor == step)
                    col = dim (recCol, 0.6f);
                if (origin >= 0 && origin == ctx.focusStep && pitch == ctx.focusPitch)
                    col = mix (col, focusCol, 0.25f + 0.65f * wave);

                if (rowPlay == step)
                    col = origin >= 0 ? (ctx.palette.themed ? rowCol : mix (col, kWhite, 0.6f)) : gd.playEmpty;
            }
            // A note held from another page is not on this one.
            bool elsewhere = false;
            for (const auto& h : holds) elsewhere |= h.id == padId (r, c) && h.step != step;
            if (pressed[(size_t) padId (r, c)] && ! elsewhere) col = kWhite;
            f[(size_t) padId (r, c)] = col;
        }
    }
    renderHoldMenu (proj, ctx, f);
}

void Surface::renderHoldMenu (const Project& proj, const Context& ctx, Frame& f) const
{
    const auto* h = menuHold();
    if (h == nullptr) return;
    const auto& a  = proj.acts[(size_t) ctx.focusAct];
    const auto& st = a.steps[(size_t) juce::jlimit (0, 63, h->origin())];
    const int heldRow = padRow (h->id);
    float chance = 1.0f;
    for (const auto& n : st.notes) if (n.pitch == h->pitch) chance = n.probability;
    const bool any = chance >= 0.999f, free = st.trig.type == TrigConditionType::None;
    int nearest = 1;
    for (int c = 2; c < 8; ++c)
        if (std::abs (holdChoice (0, c).chance - chance) < std::abs (holdChoice (0, nearest).chance - chance)) nearest = c;

    for (int r = 0; r < 8; ++r)
        for (int c = 0; c < 8; ++c)
        {
            if (r == heldRow) continue;   // the note and its length
            const int menuRow = menuTopRow (heldRow) - r;
            const auto pick = holdChoice (menuRow, c);
            Rgb col = kOff;
            bool on = false;
            switch (pick.kind)
            {
                case HoldChoice::Kind::None:   break;
                case HoldChoice::Kind::Always: col = { 100, 100, 100 }; on = any && free; break;
                case HoldChoice::Kind::Chance: col = { 0, 60, 127 };    on = ! any && c == nearest; break;
                case HoldChoice::Kind::Cond:
                    // A colour per cycle, then FILL and FIRST.
                    col = pick.trig.type == TrigConditionType::Fill  || pick.trig.type == TrigConditionType::NotFill  ? Rgb { 120, 100, 0 }
                        : pick.trig.type == TrigConditionType::First || pick.trig.type == TrigConditionType::NotFirst ? Rgb { 0, 110, 60 }
                        : pick.trig.ratioM == 2 ? Rgb { 127, 50, 0 } : pick.trig.ratioM == 3 ? Rgb { 127, 0, 80 }
                        : pick.trig.ratioM == 4 ? Rgb { 80, 0, 127 } : Rgb { 0, 100, 110 };
                    on = sameTrig (pick.trig, st.trig);
                    break;
            }
            f[(size_t) padId (r, c)] = dim (col, on ? 1.0f : 0.16f);
        }
}

void Surface::renderNote (const Project& proj, const Context& ctx, Frame& f) const
{
    const auto& a = proj.acts[(size_t) ctx.focusAct];
    const int len = actLength (a);
    const int filter = notePitchFilter (a);
    Rgb pc = kParamCols[(int) noteParam];
    if (noteParam == NoteParam::Velocity)
        pc = a.mode == Mode::Drum ? laneRgb (ctx, a, noteLane) : modeRgb (ctx, a.mode);

    const bool keys = arpKeysPage (a, noteParam) && ! lengthHeld;
    if (keys)
        for (int r = 0; r < 7; ++r)
            for (int c = 0; c < 8; ++c)
            {
                const int p = arpKeyPitch (a, r, c, 8);
                if (p < 0) continue;
                const bool root = ((p - a.key) % 12 + 12) % 12 == 0;
                f[(size_t) padId (r + 1, c)] = isArpKey (a, p) ? modeRgb (ctx, a.mode) : root ? kRootBeat : kEmpty;
            }

    for (int c = 0; c < 8 && ! keys; ++c)
    {
        const int step = page * 8 + c;
        if (lengthHeld)
        {
            for (int r = 1; r <= 7; ++r) f[(size_t) padId (r, c)] = lengthOverlay (step, len);
            continue;
        }
        if (step >= len) continue;

        const auto& st = a.steps[(size_t) step];
        const Note* n = nullptr;
        for (const auto& x : st.notes)
            if (filter < 0 || x.pitch == filter) { n = &x; break; }

        switch (noteParam)
        {
            case NoteParam::Velocity:
            case NoteParam::Gate:
            case NoteParam::Chance:
                if (n == nullptr) { for (int r = 1; r <= 7; ++r) f[(size_t) padId (r, c)] = step % 4 == 0 ? kEmpty : kFaint; break; }
                bar (f, c, noteValueLevel (noteParam, noteParam == NoteParam::Velocity ? n->velocity
                                                    : noteParam == NoteParam::Gate ? n->gate : n->probability), pc);
                break;
            case NoteParam::Nudge:   bar (f, c, noteValueLevel (noteParam, st.timingNudge), pc, true); break;
            case NoteParam::Ratchet: 
                // Drums repeat on their own: this is the lane's count.
                if (filter >= 0 && n == nullptr) { for (int r = 1; r <= 7; ++r) f[(size_t) padId (r, c)] = step % 4 == 0 ? kEmpty : kFaint; break; }
                bar (f, c, noteValueLevel (noteParam, (float) shownRepeats (a, st, filter)), pc);
                break;
            case NoteParam::Cond:
            {
                const int lvl = levelForCond (st.trig);
                for (int r = 1; r <= 7; ++r)
                    f[(size_t) padId (r, c)] = r == lvl ? (lvl == 1 ? dim (pc, 0.35f) : pc) : kFaint;
                if (lvl == 0) f[(size_t) padId (7, c)] = Rgb { 60, 20, 60 };   // a condition with no pad
                break;
            }
            case NoteParam::Slide:
            {
                bool any = false;
                for (const auto& x : st.notes) any |= x.slide;
                for (int r = 1; r <= 7; ++r)
                    f[(size_t) padId (r, c)] = st.notes.empty() ? kFaint : any ? pc : dim (pc, 0.08f);
                break;
            }
            case NoteParam::Mute:
                for (int r = 1; r <= 7; ++r)
                    f[(size_t) padId (r, c)] = st.muted ? pc : (st.notes.empty() ? kFaint : dim (pc, 0.08f));
                break;
        }
        if (ctx.playStep == step) playheadColumn (f, c, ctx);
    }
    for (int c = 0; c < kNumNoteParams; ++c)
    {
        const bool avail = noteParamAvailable (a, (NoteParam) c);
        f[(size_t) padId (0, c)] = ! avail ? kOff : c == (int) noteParam ? kParamCols[c] : dim (kParamCols[c], 0.12f);
    }
}

void Surface::renderMod (const Project& proj, const Context& ctx, Frame& f) const
{
    const auto& a = proj.acts[(size_t) ctx.focusAct];
    const int len = actLength (a);

    for (int c = 0; c < 4; ++c)
    {
        const auto& l = a.lfos[(size_t) c];
        const bool active = std::abs (l.depth) > 0.001f;
        f[(size_t) padId (0, c)] = c == modTarget ? (lfoDraw ? mix (kLfoCols[c], kWhite, 0.35f) : kLfoCols[c])
                                                  : dim (kLfoCols[c], active ? 0.3f : 0.08f);
        const bool used = a.ccLanes[(size_t) c].hasAny();
        f[(size_t) padId (0, c + 4)] = c + 4 == modTarget ? kColCc : dim (kColCc, used ? 0.3f : 0.08f);
    }

    if (modTarget >= 4)
    {
        const auto& lane = a.ccLanes[(size_t) (modTarget - 4)];
        for (int c = 0; c < 8; ++c)
        {
            const int step = page * 8 + c;
            if (lengthHeld)
            {
                for (int r = 1; r <= 7; ++r) f[(size_t) padId (r, c)] = lengthOverlay (step, len);
                continue;
            }
            if (step >= len) continue;
            const int v = lane.values[(size_t) step];
            if (v < 0) { for (int r = 1; r <= 7; ++r) f[(size_t) padId (r, c)] = step % 4 == 0 ? kEmpty : kFaint; }
            else bar (f, c, ccValueLevel (v), kColCc);
            if (ctx.playStep == step) playheadColumn (f, c, ctx);
        }
        return;
    }

    const int slot = modTarget;
    const auto& l = a.lfos[(size_t) slot];
    const Rgb sc = kLfoCols[slot];

    if (lfoDraw)
    {
        const int livePoint = ctx.lfoLive ? juce::jlimit (0, kLfoDrawPoints - 1, (int) (ctx.lfoPhase[(size_t) slot] * kLfoDrawPoints)) : -1;
        for (int c = 0; c < 8; ++c)
        {
            const int p = lfoHalf * 8 + c;
            bar (f, c, lfoValueLevel (l.drawn[(size_t) p]), sc, true);
            if (p == livePoint) playheadColumn (f, c, ctx);
        }
        return;
    }

    // Settings page.
    for (int c = 0; c < 8; ++c)
    {
        const Rgb shapeCol = c == (int) LFOShape::Drawn ? Rgb { 127, 20, 70 } : Rgb { 60, 60, 60 };
        f[(size_t) padId (7, c)] = c == (int) l.shape ? sc : dim (shapeCol, 0.25f);
    }
    for (int c = 0; c < (int) kLfoRates.size(); ++c)
        f[(size_t) padId (6, c)] = (l.synced && l.rateDivision == kLfoRates[(size_t) c]) ? sc : dim (sc, l.synced ? 0.12f : 0.04f);
    f[(size_t) padId (6, 7)] = l.synced ? Rgb { 0, 100, 20 } : Rgb { 60, 10, 0 };
    {
        const int sel = nearestIndex (kLfoDepths.data(), (int) kLfoDepths.size(), l.depth);
        for (int c = 0; c < 8; ++c)
        {
            const float v = kLfoDepths[(size_t) c];
            const bool between = (l.depth > 0 && v > 0 && v <= l.depth + 1e-4f) || (l.depth < 0 && v < 0 && v >= l.depth - 1e-4f);
            f[(size_t) padId (5, c)] = c == sel ? sc : between ? dim (sc, 0.3f) : c == 3 ? dim (kWhite, 0.06f) : kFaint;
        }
    }
    {
        int tgt = 0;
        if      (l.internalTargetParamID == lfo_target::velocity)    tgt = 1;
        else if (l.internalTargetParamID == lfo_target::gate)        tgt = 2;
        else if (l.internalTargetParamID == lfo_target::probability) tgt = 3;
        else if (l.internalTargetParamID == lfo_target::pitch)       tgt = 4;
        else if (l.internalTargetParamID == lfo_target::ratchet)     tgt = 5;
        else if (l.internalTargetParamID == lfo_target::strum)       tgt = 6;
        for (int c = 4; c < 7; ++c)
            f[(size_t) padId (3, c - 1)] = c == tgt ? sc : dim (sc, 0.12f);
        const Rgb tc[4] { { 40, 40, 40 }, kParamCols[0], kParamCols[1], kParamCols[2] };
        for (int c = 0; c < 4; ++c)
            f[(size_t) padId (4, c)] = c == tgt ? tc[c] : dim (tc[c], 0.12f);
        for (int c = 0; c < 4; ++c)
            f[(size_t) padId (4, c + 4)] = l.midiCCNumber == kLfoCcs[(size_t) c] ? kColCc : dim (kColCc, 0.1f);
    }
    f[(size_t) padId (3, 0)] = l.resetOnSwitch ? Rgb { 0, 90, 30 } : Rgb { 0, 10, 3 };
    f[(size_t) padId (3, 1)] = l.drawnSmooth ? Rgb { 90, 90, 90 } : Rgb { 10, 10, 10 };
    f[(size_t) padId (3, 7)] = Rgb { 127, 20, 70 };
    // Live phase meter on row 1.
    if (ctx.lfoLive && std::abs (l.depth) > 0.001f)
    {
        const int pcol = juce::jlimit (0, 7, (int) (ctx.lfoPhase[(size_t) slot] * 8.0f));
        const float b = 0.25f + 0.75f * (ctx.lfoValue[(size_t) slot] * 0.5f + 0.5f);
        for (int c = 0; c < 8; ++c) f[(size_t) padId (1, c)] = c == pcol ? dim (sc, b) : kFaint;
    }
    else
        for (int c = 0; c < 8; ++c) f[(size_t) padId (1, c)] = kFaint;
}

void Surface::renderGen (const Project& proj, const Context& ctx, Frame& f) const
{
    const auto& a = proj.acts[(size_t) ctx.focusAct];
    const auto& g = a.gen;
    const float pulse = 0.5f + 0.5f * std::sin (ctx.pulse * juce::MathConstants<float>::twoPi);

    // Row 0: actions.
    const Rgb dice = mix (kColGen, kWhite, 0.2f + 0.3f * pulse);
    const Rgb act0[8] { dice, kColGen,
                        a.mode == Mode::Drum ? Rgb { 0, 40, 127 } : Rgb { 30, 30, 110 },
                        a.mode == Mode::Drum ? Rgb { 0, 120, 30 } : Rgb { 30, 30, 110 },
                        Rgb { 110, 0, 90 }, Rgb { 0, 100, 110 }, Rgb { 50, 50, 50 }, Rgb { 50, 50, 50 } };
    for (int c = 0; c < 8; ++c)
    {
        bool avail = canGenerate (a.mode) || c >= 4;
        if (a.mode == Mode::Chord) avail = c >= 6;
        Rgb col = avail ? act0[c] : kOff;
        if (avail && pressed[(size_t) padId (0, c)]) col = kWhite;
        f[(size_t) padId (0, c)] = col;
    }
    if (! canGenerate (a.mode)) return;

    if (a.mode == Mode::Drum)
    {
        for (int i = 0; i < 16; ++i)
        {
            const int r = 7 - i / 8, c = i % 8;
            const bool on = i < 13 ? g.drumEngine == kEngineBeat && i == g.drumStyle : g.drumEngine == kEnginePads[(size_t) (i - 13)];
            const Rgb  col = i < 13 ? kColGen : Rgb { 0, 90, 110 };
            f[(size_t) padId (r, c)] = i >= numDrumStyles() && i < 13 ? kOff : on ? mix (col, kWhite, 0.25f) : dim (col, 0.15f);
        }
        if (g.drumEngine >= kEngineMap)
        {
            static const Rgb cols[5] { { 127, 90, 0 }, { 110, 0, 90 }, { 0, 90, 110 }, { 110, 110, 0 }, { 0, 120, 30 } };
            for (int item = 0; item < (g.drumEngine == kEngineShapes ? kNumGenShapes : 5); ++item)
            {
                if (g.drumEngine == kEngineMap) { fader (f, 5 - item, g.mapFill[(size_t) item], cols[item]); continue; }
                const bool sh = g.drumEngine == kEngineShapes;
                const int  v  = sh ? (int) g.shapes[(size_t) item].sides : (int) g.counters[(size_t) item].count;
                for (int c = 0; c < 8; ++c)
                    f[(size_t) padId (5 - item, c)] = (sh ? kShapePads : kCounterPads)[(size_t) c] == v ? cols[item] : dim (cols[item], 0.1f);
            }
            return;
        }
        fader (f, 5, g.drumDensity, Rgb { 127, 90, 0 });
        fader (f, 4, g.drumSync,    Rgb { 110, 0, 90 });
        fader (f, 3, g.drumGhosts,  Rgb { 0, 90, 110 });
        fader (f, 2, g.drumHats,    Rgb { 110, 110, 0 });
        fader (f, 1, g.drumFills,   Rgb { 0, 120, 30 });
        return;
    }

    const int role = pitchedRole (a);
    const bool acid = role == kRoleAcid, chords = role == kRoleChords;
    const Rgb cGold { 127, 90, 0 }, cMag { 110, 0, 90 }, cTeal { 0, 90, 110 }, cYel { 110, 110, 0 };
    const Rgb roleCol[3] { rgbFromARGB (palette::kMono), Rgb { 0, 40, 127 },
                           a.mode == Mode::Poly ? rgbFromARGB (palette::kPoly) : Rgb { 90, 127, 0 } };
    const int rolePad = role == kRoleBass ? 1 : role == kRoleMelody ? 0 : role >= kRoleMuse ? 3 : 2;
    for (int c = 0; c < 3; ++c)
        f[(size_t) padId (7, c)] = rolePad == c ? roleCol[c] : dim (roleCol[c], 0.12f);
    const Rgb other { 0, 90, 110 };        // MUSE, pressed again SHAPES
    f[(size_t) padId (7, 3)] = role == kRoleShapes ? mix (other, kWhite, 0.4f) : role == kRoleMuse ? other : dim (other, 0.12f);
    if (role >= kRoleMuse)
    {
        if (role == kRoleMuse)
            for (int c = 0; c < 7; ++c) f[(size_t) padId (2, c)] = c + 1 == g.melOctave ? kColLength : dim (kColLength, 0.12f);
        else
            for (int item = 0; item < kNumGenShapes; ++item)
                for (int c = 0; c < 8; ++c)
                    f[(size_t) padId (6 - item, c)] = kShapePads[(size_t) c] == (int) g.shapes[(size_t) item].sides ? kColGen : dim (kColGen, 0.1f);
        const Rgb keepCol { 127, 40, 20 };
        f[(size_t) padId (1, 0)] = g.lockRhythm ? keepCol : dim (keepCol, 0.12f);
        f[(size_t) padId (1, 1)] = g.lockPitch  ? keepCol : dim (keepCol, 0.12f);
        return;
    }
    if (! chords)
        f[(size_t) padId (7, 4)] = g.melFollowAct >= 0 ? Rgb { 0, 120, 60 } : Rgb { 0, 12, 6 };
    for (int c = 5; c < 8; ++c)
    {
        Rgb col = kOff;
        if (acid)        col = g.acidColour + 0.01f >= kAcidWidths[(size_t) (c - 5)] ? kColGen : kFaint;
        else if (chords) col = g.chordCount == kChordCounts[(size_t) (c - 5)] ? kColGen : dim (kColGen, 0.12f);
        else if (role == kRoleMelody)
            col = c - 4 <= g.melRange ? (c - 4 == g.melRange ? kColGen : dim (kColGen, 0.3f)) : kFaint;
        f[(size_t) padId (7, c)] = col;
    }
    auto pick = [&] (int row, int count, int chosen, Rgb col)
    {
        for (int c = 0; c < count; ++c) f[(size_t) padId (row, c)] = c == chosen ? col : dim (col, 0.12f);
    };
    fader (f, 6, g.melDensity, cGold);
    if (chords) pick (5, numChordStyles(), g.chordStyle, cMag);
    else        fader (f, 5, acid ? g.acidSlide : g.melChange, cMag);
    fader (f, 4, acid ? g.acidAccent : g.melSmooth, cTeal);
    if (chords)    pick (3, 4, g.chordColour, cYel);
    else if (acid) fader (f, 3, g.acidJump, cYel);
    else
        for (int c = 0; c < 8; ++c)
            f[(size_t) padId (3, c)] = kGenLengths[(size_t) c] == g.melLength ? cYel : dim (cYel, 0.1f);
    for (int c = 0; c < 7; ++c)
        f[(size_t) padId (2, c)] = c + 1 == g.melOctave ? kColLength : dim (kColLength, 0.12f);
    const Rgb keep { 127, 40, 20 };
    f[(size_t) padId (1, 0)] = g.lockRhythm ? keep : dim (keep, 0.12f);
    f[(size_t) padId (1, 1)] = g.lockPitch  ? keep : dim (keep, 0.12f);
    if (! acid && ! chords)
        for (int c = 3; c < 8; ++c)
            f[(size_t) padId (1, c)] = (float) (c - 3) / 4.0f <= g.melPhrase + 0.01f ? Rgb { 0, 100, 40 } : kFaint;
}

void Surface::renderKeys (const Project& proj, const Context& ctx, Frame& f) const
{
    const int actIdx = juce::jlimit (0, (int) proj.acts.size() - 1, ctx.focusAct);
    const auto& a = proj.acts[(size_t) actIdx];
    // A colour per octave, counted from the key note: pads of one colour are
    // in one octave, so two lit key notes are the same note only when their
    // colours match. Five, so no two octaves in reach share one (InKey spans
    // four). Not green: that is what sounds.
    static constexpr Rgb octaves[5] { { 0, 40, 127 }, { 127, 50, 0 }, { 127, 0, 80 }, { 110, 110, 0 }, { 90, 90, 90 } };
    const auto def = scaleDefinition (a.scale);
    std::array<bool, 128> held {};
    for (int r = 0; r < 8; ++r)
        for (int c = 0; c < 8; ++c)
            if (pressed[(size_t) padId (r, c)])
                if (const int p = keysPitch (proj, actIdx, r, c); p >= 0) held[(size_t) p] = true;

    for (int r = 0; r < 8; ++r)
        for (int c = 0; c < 8; ++c)
        {
            const int p = keysPitch (proj, actIdx, r, c);
            Rgb col = kOff;
            if (p >= 0)
            {
                if (a.mode == Mode::Drum)
                    col = dim (laneRgb (ctx, a, r * 4 + c), 0.35f);
                else
                {
                    const int above = p - a.key + 12;   // never negative
                    const int rel   = above % 12;
                    bool inScale = false;
                    for (int i = 0; i < def.count; ++i) inScale |= def.steps[i] == rel;
                    const Rgb oct = octaves[(size_t) (above / 12) % 5];
                    col = rel == 0 ? oct : inScale ? dim (oct, 0.14f) : Rgb { 2, 2, 2 };
                    if (rel != 0 && ctx.chordValid && ctx.chordPcs[(size_t) (p % 12)]) col = { 0, 45, 28 };
                }
                if (held[(size_t) p])                  col = { 0, 60, 0 };    // the same note as a held pad
                if (pressed[(size_t) padId (r, c)])    col = { 0, 127, 0 };
            }
            f[(size_t) padId (r, c)] = col;
        }
}

void Surface::renderScale (const Project& proj, const Context& ctx, Frame& f) const
{
    const auto& a = proj.acts[(size_t) ctx.focusAct];
    const Rgb modeCol = modeRgb (ctx, a.mode);
    const auto def = scaleDefinition (a.scale);
    auto inScale = [&] (int pc)
    {
        const int rel = ((pc - a.key) % 12 + 12) % 12;
        for (int i = 0; i < def.count; ++i) if (def.steps[i] == rel) return true;
        return false;
    };
    auto keyCol = [&] (int pc, bool white)
    {
        if (pc == a.key) return modeCol;
        if (inScale (pc)) return white ? Rgb { 40, 40, 40 } : Rgb { 18, 18, 40 };
        return white ? Rgb { 5, 5, 5 } : Rgb { 2, 2, 6 };
    };
    for (int c = 0; c < 7; ++c) f[(size_t) padId (6, c)] = keyCol (kWhiteKeys[c], true);
    for (int c = 0; c < 8; ++c)
        if (const int pc = blackKeyPc (c); pc >= 0) f[(size_t) padId (7, c)] = keyCol (pc, false);

    for (int i = 0; i < (int) kScalePads.size(); ++i)
    {
        const int r = 4 - i / 8, c = i % 8;
        f[(size_t) padId (r, c)] = kScalePads[(size_t) i] == a.scale ? kColScale : dim (kColScale, 0.12f);
    }

    const Rgb asCol { 120, 100, 0 };
    const float onK = proj.chordAssistOn ? 1.0f : 0.45f;
    for (int c = 0; c < 5; ++c)
        f[(size_t) padId (2, c)] = c == proj.chordAssistVoicing ? dim (asCol, onK) : dim (asCol, 0.08f);
    for (int c = 0; c < 3; ++c)
        f[(size_t) padId (2, c + 5)] = c == proj.chordAssistInversion ? dim (Rgb { 127, 60, 0 }, onK) : dim (Rgb { 127, 60, 0 }, 0.08f);
    f[(size_t) padId (1, 0)] = proj.chordAssistOn ? asCol : dim (asCol, 0.1f);
    if (a.mode != Mode::Drum)
        for (int c = 0; c < kNumFollowModes; ++c)
            f[(size_t) padId (5, c)] = c == a.chordFollow ? Rgb { 0, 120, 60 } : Rgb { 0, 12, 6 };
    for (int c = 0; c < kNumKeysLayouts; ++c)
        f[(size_t) padId (1, c + 1)] = dim (kColKeys, c == (int) keysLayout ? 1.0f : 0.12f);
    if (a.mode == Mode::Poly)
        f[(size_t) padId (1, 7)] = proj.chordTrackAct == ctx.focusAct ? Rgb { 127, 100, 0 } : Rgb { 14, 10, 0 };
    for (int c = 0; c < 7; ++c)
        f[(size_t) padId (0, c)] = c - 3 == a.octaveTranspose ? kColLength : c == 3 ? dim (kColLength, 0.25f) : dim (kColLength, 0.08f);
}

void Surface::renderActs (const Project& proj, const Context& ctx, Frame& f) const
{
    const int actIdx = juce::jlimit (0, (int) proj.acts.size() - 1, ctx.focusAct);
    const auto& a = proj.acts[(size_t) actIdx];
    const int len = actLength (a);
    const float pulse = 0.5f + 0.5f * std::sin (ctx.pulse * juce::MathConstants<float>::twoPi);

    for (int i = 0; i < 16; ++i)
    {
        const auto& ai = proj.acts[(size_t) i];
        Rgb col = dim (modeRgb (ctx, ai.mode), actHasNotes (ai) ? 0.35f : 0.06f);
        if (i == actIdx) col = currentRgb (ctx, mix (modeRgb (ctx, ai.mode), kWhite, 0.25f));
        if (ctx.playing && i == ctx.playingAct) col = playingMix (ctx, col, pulse);
        const int id = padId (7 - i / 8, i % 8);
        if (pressed[(size_t) id]) col = kWhite;
        f[(size_t) id] = col;
    }
    for (int i = 0; i < 16; ++i)
    {
        const Rgb purple { 60, 0, 100 };
        const Rgb blockCol = ctx.palette.themed ? rgbFromARGB (ctx.palette.note) : purple;
        Rgb col = dim (blockCol, blockHasCells (proj.blocks[(size_t) i]) ? 0.4f : 0.08f);
        if (i == ctx.focusBlock) col = currentRgb (ctx, mix (purple, kWhite, 0.3f));
        if (ctx.playing && ctx.seqOn && i == ctx.playingBlock) col = playingMix (ctx, col, pulse);
        f[(size_t) padId (5 - i / 8, i % 8)] = col;
    }
    for (int c = 0; c < 4; ++c)
    {
        const Rgb mc = rgbFromARGB (palette::modeARGB (kModePads[c]));
        f[(size_t) padId (3, c)] = a.mode == kModePads[c] ? mc : dim (mc, 0.15f);
        f[(size_t) padId (3, c + 4)] = len == kLengthPads[c] ? kColLength : dim (kColLength, 0.15f);
    }
    f[(size_t) padId (2, 0)] = ctx.seqOn  ? Rgb { 0, 110, 30 } : Rgb { 0, 12, 3 };
    f[(size_t) padId (2, 2)] = pressed[(size_t) padId (2, 2)] ? kWhite : Rgb { 0, 30, 34 };
    f[(size_t) padId (2, 3)] = pressed[(size_t) padId (2, 3)] ? kWhite : ctx.seqView == 0 ? Rgb { 0, 30, 34 } : Rgb { 0, 90, 100 };
    f[(size_t) padId (2, 1)] = ctx.songOn ? Rgb { 110, 0, 90 } : Rgb { 12, 0, 10 };
    {
        // START: pulsing while the focused Act is empty (the obvious move).
        const Rgb startCol[4] { rgbFromARGB (palette::kDrum), Rgb { 0, 40, 127 },
                                rgbFromARGB (palette::kPoly), rgbFromARGB (palette::kMono) };
        const float k = actHasNotes (a) ? 0.18f : 0.5f + 0.5f * pulse;
        for (int c = 0; c < 4; ++c)
            f[(size_t) padId (2, c + 4)] = pressed[(size_t) padId (2, c + 4)] ? kWhite : dim (startCol[c], k);
    }
    const Rgb launch[5] { kColGen, kColNote, kColMod, kColScale, kColArrange };
    for (int c = 0; c < 5; ++c) f[(size_t) padId (1, c)] = dim (launch[c], 0.5f);
    if (a.mode == Mode::Mono || a.mode == Mode::Poly)
        for (int v = 0; v < kNumCanonVoices; ++v)
        {
            const Rgb col = rgbFromARGB (palette::canonARGB (v));
            f[(size_t) padId (1, 5 + v)] = a.canon[(size_t) v].on ? col : dim (col, 0.12f);
        }
    for (int c = 0; c < (int) kActRates.size(); ++c)
        f[(size_t) padId (0, c)] = juce::jlimit (1, 64, a.seqRateDivision) == kActRates[(size_t) c]
                                       ? Rgb { 90, 90, 90 } : Rgb { 8, 8, 8 };
}

void Surface::renderArrange (const Project& proj, const Context& ctx, Frame& f) const
{
    const int blk = juce::jlimit (0, (int) proj.blocks.size() - 1, ctx.focusBlock);
    const auto& b = proj.blocks[(size_t) blk];
    const int len = juce::jlimit (1, 64, b.length);
    const int paint = brushFor (ctx);

    for (int i = 0; i < 32; ++i)
    {
        const int cell = arrPage * 32 + i;
        const int r = 7 - i / 8, c = i % 8;
        Rgb col = kOff;
        if (lengthHeld)
            col = lengthOverlay (cell, len);
        else if (cell < len)
        {
            const int ai = b.cells[(size_t) cell].actIndex;
            if (ai >= 0 && ai < (int) proj.acts.size())
                col = dim (modeRgb (ctx, proj.acts[(size_t) ai].mode), actHasNotes (proj.acts[(size_t) ai]) ? 0.7f : 0.3f);
            else if (ai == kBlockCellBlank)
                col = { 25, 0, 0 };
            else
            {
                const int carried = blockCellAct (b, cell);
                col = carried >= 0 ? dim (modeRgb (ctx, proj.acts[(size_t) carried].mode), 0.07f) : kFaint;
            }
            if (cell == ctx.playBlockCell)
                col = ctx.palette.themed ? mix (col, rgbFromARGB (ctx.palette.playhead), 0.7f) : mix (col, kWhite, 0.55f);
        }
        if (pressed[(size_t) padId (r, c)]) col = kWhite;
        f[(size_t) padId (r, c)] = col;
    }
    f[(size_t) padId (3, 0)] = paint == kBlockCellBlank ? Rgb { 127, 0, 0 } : Rgb { 20, 0, 0 };
    f[(size_t) padId (3, 1)] = paint == kBlockCellEmpty ? Rgb { 90, 90, 90 } : Rgb { 10, 10, 10 };
    for (int c = 0; c < 4; ++c)
        f[(size_t) padId (3, c + 4)] = len == kBlockLengths[(size_t) c] ? kColLength : dim (kColLength, 0.12f);
    f[(size_t) padId (2, 0)] = ctx.seqOn ? Rgb { 0, 110, 30 } : Rgb { 0, 12, 3 };
    for (int i = 0; i < 16; ++i)
    {
        const auto& ai = proj.acts[(size_t) i];
        const Rgb mc = modeRgb (ctx, ai.mode);
        f[(size_t) padId (1 - i / 8, i % 8)] = i == paint ? currentRgb (ctx, mix (mc, kWhite, 0.4f)) : dim (mc, actHasNotes (ai) ? 0.3f : 0.06f);
    }
}

void Surface::renderPerform (const Project& proj, const Context& ctx, Frame& f) const
{
    const auto& a = proj.acts[(size_t) ctx.focusAct];
    const float pulse = 0.5f + 0.5f * std::sin (ctx.pulse * juce::MathConstants<float>::twoPi);
    const bool blink = std::fmod (ctx.pulse * 4.0f, 1.0f) < 0.5f;
    const Rgb lit = ctx.palette.themed ? rgbFromARGB (ctx.palette.playhead) : kColPerform;

    for (int i = 0; i < 16; ++i)
    {
        const auto& ai = proj.acts[(size_t) i];
        Rgb col = dim (modeRgb (ctx, ai.mode), actHasNotes (ai) ? 0.35f : 0.06f);
        if (i == ctx.focusAct) col = currentRgb (ctx, mix (modeRgb (ctx, ai.mode), kWhite, 0.25f));
        if (ctx.playing && i == ctx.playingAct) col = playingMix (ctx, col, pulse);
        if (i == ctx.queuedAct) col = blink ? kWhite : kOff;
        f[(size_t) padId (7 - i / 8, i % 8)] = col;
    }
    if (a.mode == Mode::Drum)
        for (int i = 0; i < juce::jmin (16, (int) a.drum.lanes.size()); ++i)
        {
            const auto& l = a.drum.lanes[(size_t) i];
            const Rgb on = laneRgb (ctx, a, i);
            // A mute that waits blinks between what it is and what it will be.
            const bool muted = l.muteQueued && blink ? ! l.muted : l.muted;
            f[(size_t) padId (5 - i / 8, i % 8)] = dim (on, muted ? 0.08f : 0.8f);
        }
    for (int c = 0; c < 8; ++c)
        f[(size_t) padId (3, c)] = (ctx.holdFx & (1u << c)) != 0 || pressed[(size_t) padId (3, c)] ? kWhite : dim (lit, 0.3f);
    const int at = juce::roundToInt (ctx.scene * 7.0f);
    for (int c = 0; c < 8; ++c)
        f[(size_t) padId (2, c)] = c == at ? kWhite : dim (kColMod, c < at ? 0.6f : 0.12f);
    for (int c = 0; c < 4; ++c)
        f[(size_t) padId (1, c)] = dim (kColKeys, (int) proj.launch == c ? 1.0f : 0.12f);
    f[(size_t) padId (1, 4)] = dim (kColScale, proj.launchCarryOn ? 1.0f : 0.12f);
    f[(size_t) padId (1, 7)] = dim (Rgb { 127, 0, 0 }, ctx.songRec ? 0.4f + 0.6f * pulse : 0.15f);
    if (a.mode == Mode::Drum) f[(size_t) padId (0, 0)] = holdsMutes() ? kWhite : dim (lit, 0.3f);
}

void Surface::render (const Project& proj, const Context& ctx, Frame& f) const
{
    f.fill (kOff);
    const int actIdx = juce::jlimit (0, (int) proj.acts.size() - 1, ctx.focusAct);
    const auto& a = proj.acts[(size_t) actIdx];
    const Rgb modeCol = modeRgb (ctx, a.mode);
    const float pulse = pulseWave (ctx);

    switch (view)
    {
        case View::Step:    renderStep    (proj, ctx, f); break;
        case View::Note:    renderNote    (proj, ctx, f); break;
        case View::Mod:     renderMod     (proj, ctx, f); break;
        case View::Gen:     renderGen     (proj, ctx, f); break;
        case View::Keys:    renderKeys    (proj, ctx, f); break;
        case View::Scale:   renderScale   (proj, ctx, f); break;
        case View::Acts:    renderActs    (proj, ctx, f); break;
        case View::Arrange: renderArrange (proj, ctx, f); break;
        case View::Perform: renderPerform (proj, ctx, f); break;
        case View::Chords:  renderChords  (proj, ctx, f); break;
    }

    // ---- Entry velocity picker (Shift held, pads without dynamics) ----
    // A staircase: column c is velocity level c, the chosen column bright.
    if (velocityPickerShown (ctx))
    {
        const int chosen = entryVelocityLevel (ctx.entryVelocity);
        for (int c = 0; c < 8; ++c)
            for (int r = 0; r < 8; ++r)
            {
                Rgb px = kOff;
                if (r <= c) px = c == chosen ? (r == c ? kWhite : modeCol) : dim (modeCol, r == c ? 0.45f : 0.12f);
                f[(size_t) padId (r, c)] = px;
            }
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

    const auto& blk = proj.blocks[(size_t) juce::jlimit (0, (int) proj.blocks.size() - 1, ctx.focusBlock)];
    const bool pagedView = view == View::Step || view == View::Note || (view == View::Mod && modTarget >= 4);
    const bool canUp     = view == View::Step || view == View::Keys || view == View::Chords || (view == View::Note && a.mode == Mode::Drum);
    bool leftOk = false, rightOk = false;
    if (view == View::Keys)        { leftOk = rightOk = true; }
    else if (view == View::Chords) { leftOk = chordPage > 0; rightOk = chordPage < chordCount / 8; }
    else if (pagedView && lengthHeld) { leftOk = actLength (a) > 8; rightOk = actLength (a) < 64; }
    else if (pagedView)            { leftOk = page > 0; rightOk = page < pageCount (a) - 1; }
    else if (view == View::Mod && lfoDraw) { leftOk = lfoHalf > 0; rightOk = lfoHalf < 1; }
    else if (view == View::Arrange) { leftOk = arrPage > 0; rightOk = arrPage < (juce::jlimit (1, 64, blk.length) - 1) / 32; }
    const Rgb on { 30, 30, 30 }, offc { 3, 3, 3 };
    light (Button::Up,    canUp ? on : offc);
    light (Button::Down,  canUp ? on : offc);
    light (Button::Left,  leftOk  ? on : offc);
    light (Button::Right, rightOk ? on : offc);

    // View buttons: lit in the colour of whichever of their views is showing.
    light (Button::ViewActs, view == View::Acts ? kColActs : view == View::Arrange ? kColArrange
                           : view == View::Perform ? kColPerform
                           : view == View::Gen  ? kColGen  : dim (kColActs, 0.13f));
    light (Button::ViewStep, view == View::Step ? modeCol  : view == View::Note ? kColNote
                           : view == View::Mod  ? kColMod  : dim (modeCol, 0.12f));
    light (Button::ViewKeys, view == View::Keys ? kColKeys : view == View::Scale ? kColScale
                           : view == View::Chords ? Rgb { 90, 40, 127 } : dim (kColKeys, 0.11f));
    light (Button::ViewGen,     view == View::Gen     ? kColGen     : dim (kColGen, 0.12f));
    light (Button::ViewMod,     view == View::Mod     ? kColMod     : dim (kColMod, 0.12f));
    light (Button::ViewArrange, view == View::Arrange ? kColArrange : dim (kColArrange, 0.12f));
    light (Button::Shift,  shiftHeld ? kWhite : Rgb { 14, 14, 14 });

    light (Button::Rec,    ctx.recArmed ? Rgb { 127, 0, 0 } : Rgb { 20, 0, 0 });
    const bool undoAvail = shiftHeld ? ctx.canRedo : ctx.canUndo;
    light (Button::Undo,   undoAvail ? Rgb { 70, 45, 0 } : Rgb { 6, 4, 0 });
    light (Button::Clear,  clearHeld ? Rgb { 127, 30, 0 } : Rgb { 25, 6, 0 });
    light (Button::Duplicate, Rgb { 0, 35, 12 });
    light (Button::Length, lengthHeld ? Rgb { 0, 127, 127 } : Rgb { 0, 22, 22 });
    light (Button::Follow, follow ? Rgb { 0, 90, 0 } : Rgb { 0, 8, 0 });
    const Rgb fillCol = ctx.fill ? Rgb { 127, 110, 0 } : Rgb { 22, 18, 0 };
    light (Button::Fill, fillCol);
    light (Button::Hear, shiftHeld || ctx.fill ? fillCol : ctx.hearNotes ? Rgb { 0, 70, 127 } : Rgb { 0, 6, 14 });
    const Rgb muteCol = ctx.muted ? Rgb { 127, 0, 40 } : Rgb { 14, 0, 4 };
    light (Button::Mute, muteCol);
    // PLAY: green while the host runs. Shift shows the mute under it, and a
    // muted plugin pulses red here (there may be no other mute light).
    const Rgb playCol = ctx.playing ? Rgb { 0, 127, 20 } : Rgb { 0, 18, 4 };
    light (Button::Play, shiftHeld ? muteCol : ctx.muted ? mix (playCol, muteCol, pulse) : playCol);

    if (model == Model::ProMk3)   // Track Select row (CC 101..108): Acts A-H, or I-P while Shift is held
        for (int i = 0; i < 8; ++i)
        {
            const int act = i + (shiftHeld ? 8 : 0);
            const auto& ai = proj.acts[(size_t) act];
            f[(size_t) (101 + i)] = act == actIdx ? currentRgb (ctx, modeRgb (ctx, ai.mode))
                                                : dim (modeRgb (ctx, ai.mode), actHasNotes (ai) ? 0.25f : 0.05f);
        }

    f[(size_t) kLogoId] = ctx.playing ? dim (modeCol, 0.3f + 0.7f * pulse) : dim (modeCol, 0.3f);

    for (int id = 0; id < kNumIds; ++id)
        if (! idExists (model, id)) f[(size_t) id] = kOff;
}

} // namespace gridtheory::launchpad
