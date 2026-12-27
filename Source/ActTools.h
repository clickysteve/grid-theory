// ActTools.h
//
// Whole-Act edits that are not about one step: emptying an Act, moving its
// notes along when the key or scale changes, and taking a cell out of a Block.
// Pure: the callers hold the locks and take the undo step.

#pragma once

#include "ScaleUtil.h"
#include <algorithm>

namespace gridtheory
{

// The notes of every mode, not only the one showing. Key, scale, rate, drums
// and channel stay.
inline void emptyAct (Act& a)
{
    for (auto& s : a.steps) s = GridStep{};
    for (auto& mode : a.modeStash) for (auto& s : mode) s = GridStep{};
    for (auto& l : a.ccLanes) l = CcLane{};
    a.arp.extraKeys = { { 0, 0 } };
}

inline bool inScale (Scale scale, int key, int pitch)
{
    return ((scaleMask (scale) >> (((pitch - key) % 12 + 12) % 12)) & 1) != 0;
}

// Where a note goes when an Act changes from one key and scale to another. The
// same degree if the scales have as many notes (E in C major becomes Eb in C
// minor), else the nearest note that is in the new scale, the lower of two.
inline int pitchInNewScale (int pitch, Scale from, int fromKey, Scale to, int toKey)
{
    const int shift = ((toKey - fromKey) % 12 + 18) % 12 - 6;
    const auto a = scaleDefinition (from), b = scaleDefinition (to);
    const int above = ((pitch - fromKey) % 12 + 12) % 12;
    int out = -1;
    if (a.count == b.count)
        for (int d = 0; d < a.count; ++d)
            if (a.steps[d] == above) out = pitch - above + b.steps[d] + shift;
    if (out < 0)
        for (int away = 0; away < 12 && out < 0; ++away)
            for (int q : { pitch + shift - away, pitch + shift + away })
                if (out < 0 && inScale (to, toKey, q)) out = q;
    while (out < 0)   out += 12;
    while (out > 127) out -= 12;
    return out;
}

inline bool keepsScalePitches (Mode m) { return m == Mode::Mono || m == Mode::Poly || m == Mode::Arp; }

// Sets the key and scale; with moveNotes the pitched patterns come along.
inline void setKeyAndScale (Act& a, int key, Scale scale, bool moveNotes)
{
    if (moveNotes)
    {
        auto move = [&] (std::array<GridStep, 64>& steps)
        {
            for (auto& s : steps)
            {
                for (auto& n : s.notes) n.pitch = pitchInNewScale (n.pitch, a.scale, a.key, scale, key);
                // Two notes can land on one key: the first stays.
                for (size_t i = 1; i < s.notes.size();)
                {
                    const bool twice = std::any_of (s.notes.begin(), s.notes.begin() + (long) i,
                                                    [&] (const Note& o) { return o.pitch == s.notes[i].pitch; });
                    if (twice) s.notes.erase (s.notes.begin() + (long) i); else ++i;
                }
                auto& t = s.trig;
                if ((t.type == TrigConditionType::Played || t.type == TrigConditionType::NotPlayed) && t.ratioN >= 0)
                    t.ratioN = pitchInNewScale (t.ratioN, a.scale, a.key, scale, key);
            }
        };
        if (keepsScalePitches (a.mode)) move (a.steps);
        for (auto m : { Mode::Mono, Mode::Poly, Mode::Arp })
            if (m != a.mode) move (a.modeStash[(size_t) m]);
        const auto was = a.arp;
        a.arp.extraKeys = { { 0, 0 } };
        for (int p = 0; p < 128; ++p)
            if (was.hasExtraKey (p)) a.arp.setExtraKey (pitchInNewScale (p, a.scale, a.key, scale, key), true);
    }
    a.key = key;
    a.scale = scale;
}

inline bool hasNotesOutsideScale (const Act& a)
{
    if (! keepsScalePitches (a.mode)) return false;
    for (const auto& s : a.steps) for (const auto& n : s.notes) if (! inScale (a.scale, a.key, n.pitch)) return true;
    return false;
}

// Takes the Act out of a cell. At either end that makes the Block shorter:
// "acts #" counts what is there, and an empty first cell would only play
// whatever was on before. In the middle the cell stays, and carries on the
// Act before it, so the others keep their place.
inline void removeBlockCell (Block& b, int cell)
{
    int len = juce::jlimit (1, 64, b.length);
    if (cell < 0 || cell >= 64) return;
    if (cell >= len) { b.cells[(size_t) cell] = BlockCell{}; return; }     // it never played
    auto empty = [&] (int i) { return b.cells[(size_t) i].actIndex == kBlockCellEmpty; };
    b.cells[(size_t) cell] = BlockCell{};

    if (cell == len - 1)
        while (len > 1 && empty (len - 1)) b.cells[(size_t) --len] = BlockCell{};
    int gone = 0;
    if (cell == 0) while (gone < len - 1 && empty (gone)) ++gone;
    if (gone > 0)
    {
        for (int i = 0; i < len; ++i)
            b.cells[(size_t) i] = i + gone < len ? std::move (b.cells[(size_t) (i + gone)]) : BlockCell{};
        len -= gone;
    }
    // "Then go to cell 3" still means the same cell.
    for (int i = 0; i < len; ++i)
        for (auto* to : { &b.cells[(size_t) i].follow.then, &b.cells[(size_t) i].follow.orElse })
            if (*to >= 0)
            {
                const int t = *to - gone;
                *to = (juce::int8) (t >= 0 && t < len ? t : kFollowOn);
            }
    b.length = len;
    b.pageCount = juce::jlimit (1, 4, (len + 15) / 16);
}

} // namespace gridtheory
