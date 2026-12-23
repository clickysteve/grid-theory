// MelodyTools.h
//
// The pattern tools for Mono and Poly Acts that make or change a line: runs,
// arpeggios, a motif that climbs, an answer, filling and thinning, octave
// jumps, chord tones only, and moves that stay in the scale. Pure and seeded.
// Steps keep everything that is not their notes (conditions, ratchets, locks).

#pragma once

#include "ActVoices.h"
#include "Generators.h"
#include <algorithm>
#include <vector>

namespace gridtheory
{

enum class Contour { Up, Down, UpDown };

namespace melody
{
    inline int length (const Act& a) { return juce::jlimit (1, 64, a.length); }

    // How much weight a step has in the bar: 4 on the bar line .. 0 in between.
    inline int weight (int step)
    {
        for (int w = 4, every = 16; w > 0; --w, every /= 2) if (step % every == 0) return w;
        return 0;
    }

    inline std::vector<int> onsets (const Act& a)
    {
        std::vector<int> out;
        for (int i = 0; i < length (a); ++i) if (! a.steps[(size_t) i].notes.empty()) out.push_back (i);
        return out;
    }

    // The rhythm a line is written on: the one there is, or eighths.
    inline std::vector<int> rhythm (Act& a)
    {
        auto on = onsets (a);
        if (! on.empty()) return on;
        Note n;
        n.gate = 0.85f;
        n.lengthSteps = length (a) > 1 ? 2 : 1;
        for (int i = 0; i < length (a); i += 2)
        {
            n.velocity = i % 4 == 0 ? 0.8f : 0.65f;
            a.steps[(size_t) i].notes = { n };
            on.push_back (i);
        }
        return on;
    }

    // One note on the step, as long and as loud as what was there.
    inline void setOnly (GridStep& s, int pitch)
    {
        s.notes.resize (1);
        s.notes.front().pitch = juce::jlimit (0, 127, pitch);
    }

    // Where the i-th of `n` notes stands when the line turns round at the ends.
    inline int walk (Contour c, int i, int n)
    {
        if (n < 2) return 0;
        if (c == Contour::Up)   return i % n;
        if (c == Contour::Down) return n - 1 - i % n;
        const int k = i % (2 * n - 2);
        return k < n ? k : 2 * n - 2 - k;
    }

    // The lowest key note at or above the C the Act's lines usually sit on.
    inline int home (const Act& a) { return 12 * juce::jlimit (2, 7, a.gen.melOctave) + a.key; }

    // The chord heard at every step: what the Act follows, else the chords in
    // the pattern itself, else the key's own triad. Pitches, low to high.
    inline std::vector<std::vector<int>> chordsAt (const Act& a, const ChordMap* follow)
    {
        const int len = length (a);
        std::vector<int> own;
        for (int row : { 0, 2, 4 }) own.push_back (rawSemitoneForRow (a.scale, a.key, row, juce::jlimit (2, 7, a.gen.melOctave)));
        std::vector<std::vector<int>> out ((size_t) len, own);
        if (follow != nullptr && follow->any)
        {
            for (int i = 0; i < len; ++i)
            {
                std::vector<int> c;
                const int root = juce::jmax (0, follow->root[(size_t) i]);
                for (int n = 0; n < 12; ++n)
                    if (follow->pcs[(size_t) i][(size_t) ((root + n) % 12)]) c.push_back (12 * juce::jlimit (2, 7, a.gen.melOctave) + root + n);
                if (c.size() >= 2) out[(size_t) i] = c;
            }
            return out;
        }
        std::vector<int> now;
        for (int pass = 0; pass < 2; ++pass)        // twice, so the start hears the last chord
            for (int i = 0; i < len; ++i)
            {
                if (a.steps[(size_t) i].notes.size() >= 3)
                {
                    now.clear();
                    for (const auto& n : a.steps[(size_t) i].notes) now.push_back (n.pitch);
                    std::sort (now.begin(), now.end());
                }
                if (! now.empty()) out[(size_t) i] = now;
            }
        return out;
    }
}

// New pitches on the rhythm that is there: up or down the scale, an octave at
// a time.
inline void scaleRun (Act& a, Contour c)
{
    const int n = scaleDegreesPerOctave (a.scale) + 1;
    int k = 0;
    for (int s : melody::rhythm (a))
        melody::setOnly (a.steps[(size_t) s], rawSemitoneForRow (a.scale, 0, melody::walk (c, k++, n), 0) + melody::home (a));
}

// The same over chord tones. Where the pattern holds chords they are broken
// up: each one is spread in eighths until the next.
inline void arpeggiate (Act& a, Contour c, const ChordMap* follow)
{
    const auto chords = melody::chordsAt (a, follow);
    const int len = melody::length (a);
    bool hasChords = false;
    for (int i = 0; i < len; ++i) hasChords = hasChords || a.steps[(size_t) i].notes.size() >= 3;
    if (hasChords)
        for (int i = 0, next = 0; i < len; i = next)
        {
            next = i + 1;
            if (a.steps[(size_t) i].notes.size() < 3) continue;
            while (next < len && a.steps[(size_t) next].notes.empty()) ++next;
            Note n = a.steps[(size_t) i].notes.front();
            n.lengthSteps = 1; n.gate = 0.9f;
            a.steps[(size_t) i].notes = { n };
            for (int k = i + 2; k < next; k += 2) a.steps[(size_t) k].notes = { n };
        }
    int k = 0;
    const std::vector<int>* last = nullptr;
    for (int s : melody::rhythm (a))
    {
        auto tones = chords[(size_t) s];
        if (last == nullptr || *last != chords[(size_t) s]) k = 0;      // a new chord starts from its first note
        last = &chords[(size_t) s];
        tones.push_back (tones.front() + 12);
        melody::setOnly (a.steps[(size_t) s], tones[(size_t) melody::walk (c, k++, (int) tones.size())]);
    }
}

// The first quarter again and again, `degrees` scale steps higher each time.
inline void climbMotif (Act& a, int degrees)
{
    const int len = melody::length (a), part = juce::jmax (1, len / 4);
    if (len < 4) return;
    for (int i = part; i < len; ++i)
    {
        a.steps[(size_t) i].notes = a.steps[(size_t) (i % part)].notes;
        for (auto& n : a.steps[(size_t) i].notes)
        {
            n.pitch  = juce::jlimit (0, 127, shiftDegrees (n.pitch, a, degrees * (i / part)));
            n.pinned = false;
            n.lengthSteps = juce::jmin (n.lengthSteps, len - i);
        }
    }
}

// The second half answers the first: the same start, then its own way, and it
// ends on the key note.
inline void answerFirstHalf (Act& a, juce::uint32 seed)
{
    const int len = melody::length (a), half = len / 2;
    if (half < 2) return;
    juce::Random rng ((juce::int64) seed);
    const int shift = rng.nextBool() ? 1 : -1;
    int last = -1;
    for (int i = 0; i < half; ++i)
    {
        auto& to = a.steps[(size_t) (half + i)].notes;
        to = a.steps[(size_t) i].notes;
        for (auto& n : to)
        {
            if (2 * i >= half) n.pitch = juce::jlimit (0, 127, shiftDegrees (n.pitch, a, shift * (1 + rng.nextInt (2))));
            n.pinned = false;
            n.lengthSteps = juce::jmin (n.lengthSteps, half - i);
        }
        if (! to.empty()) last = half + i;
    }
    if (last < 0) return;
    // The key note nearest to the lowest note of the last step; the rest of a
    // chord moves with it.
    auto& end = a.steps[(size_t) last].notes;
    int low = 127;
    for (const auto& n : end) low = juce::jmin (low, n.pitch);
    const int above = ((low - a.key) % 12 + 12) % 12;
    const int rows  = rowForPitch (a.scale, a.key, low - above + (above > 6 ? 12 : 0), 0) - rowForPitch (a.scale, a.key, low, 0);
    for (auto& n : end) n.pitch = juce::jlimit (0, 127, shiftDegrees (n.pitch, a, rows));
}

// Takes out about a third of the steps that play, the lightest first. The
// first note stays.
inline void thinLine (Act& a, juce::uint32 seed)
{
    juce::Random rng ((juce::int64) seed);
    auto on = melody::onsets (a);
    if (on.size() < 2) return;
    std::vector<std::pair<float, int>> order;
    for (size_t i = 1; i < on.size(); ++i)
    {
        const float w = (float) melody::weight (on[i]);
        order.push_back ({ w + rng.nextFloat() * 1.5f, on[i] });
    }
    std::sort (order.begin(), order.end());
    const size_t out = juce::jmax ((size_t) 1, on.size() / 3);
    for (size_t i = 0; i < juce::jmin (out, order.size()); ++i) a.steps[(size_t) order[i].second].notes.clear();
}

// Puts a softer note half way into the longest gaps, on the way from the note
// before to the one after.
inline void fillLine (Act& a, juce::uint32 seed)
{
    juce::Random rng ((juce::int64) seed);
    const auto on = melody::onsets (a);
    const int len = melody::length (a);
    if (on.empty()) return;
    struct Gap { int at, before, after; float order; };
    std::vector<Gap> gaps;
    for (size_t i = 0; i < on.size(); ++i)
    {
        const int from = on[i], to = i + 1 < on.size() ? on[i + 1] : len;
        if (to - from < 2) continue;
        const float jitter = rng.nextFloat();
        gaps.push_back ({ from + (to - from) / 2, from, i + 1 < on.size() ? on[i + 1] : on[0], (float) (to - from) + jitter });
    }
    std::sort (gaps.begin(), gaps.end(), [] (const Gap& x, const Gap& y) { return x.order > y.order; });
    const size_t want = juce::jmax ((size_t) 1, on.size() / 3);
    for (size_t i = 0; i < juce::jmin (want, gaps.size()); ++i)
    {
        const auto& g = gaps[i];
        auto top = [&] (int s) { int p = 0; for (const auto& n : a.steps[(size_t) s].notes) p = juce::jmax (p, n.pitch); return p; };
        const int lo = rowForPitch (a.scale, a.key, top (g.before), 0), hi = rowForPitch (a.scale, a.key, top (g.after), 0);
        int row = lo + (hi - lo) / 2;
        if (row == lo) row += rng.nextBool() ? 1 : -1;
        Note n = a.steps[(size_t) g.before].notes.front();
        n.pitch = juce::jlimit (0, 127, rawSemitoneForRow (a.scale, a.key, row, 0));
        n.velocity = juce::jmax (0.25f, n.velocity * 0.8f);
        n.lengthSteps = 1; n.pinned = false; n.slide = false;
        a.steps[(size_t) g.at].notes = { n };
        for (auto& b : a.steps[(size_t) g.before].notes) b.lengthSteps = juce::jmin (b.lengthSteps, g.at - g.before);
    }
}

// Every so often a note jumps an octave, away from the end it is near.
inline void octaveJumps (Act& a, juce::uint32 seed)
{
    juce::Random rng ((juce::int64) seed);
    const auto on = melody::onsets (a);
    bool any = false;
    for (size_t i = 1; i < on.size(); ++i)
    {
        const bool must = ! any && i + 1 == on.size();
        if (rng.nextFloat() > 0.3f && ! must) continue;
        any = true;
        const int by = a.steps[(size_t) on[i]].notes.front().pitch >= 72 ? -12 : 12;
        for (auto& n : a.steps[(size_t) on[i]].notes)
            if (n.pitch + by >= 0 && n.pitch + by <= 127) n.pitch += by;
    }
}

// Moves every note to the nearest tone of the chord sounding there.
inline void chordTonesOnly (Act& a, const ChordMap* follow)
{
    const auto chords = melody::chordsAt (a, follow);
    for (int i = 0; i < melody::length (a); ++i)
    {
        auto& notes = a.steps[(size_t) i].notes;
        if (notes.size() >= 3 && (follow == nullptr || ! follow->any)) continue;     // it is the chord
        for (auto& n : notes)
        {
            int best = n.pitch, away = 99;
            for (int c : chords[(size_t) i])
                for (int p = ((c % 12) + 12) % 12; p <= 127; p += 12)
                    if (std::abs (p - n.pitch) < away) { away = std::abs (p - n.pitch); best = p; }
            n.pitch = best;
        }
        for (size_t k = 1; k < notes.size();)
            if (std::any_of (notes.begin(), notes.begin() + (long) k, [&] (const Note& o) { return o.pitch == notes[k].pitch; }))
                notes.erase (notes.begin() + (long) k);
            else ++k;
    }
}

inline void moveInScale (Act& a, int degrees)
{
    for (int i = 0; i < melody::length (a); ++i)
        for (auto& n : a.steps[(size_t) i].notes)
        {
            const int p = shiftDegrees (n.pitch, a, degrees);
            if (p >= 0 && p <= 127) n.pitch = p;
        }
}

// Upside down round the middle of the line, on the scale.
inline void mirrorInScale (Act& a)
{
    int lo = 1000, hi = -1000;
    auto row = [&] (int p) { return rowForPitch (a.scale, a.key, p, 0); };
    for (int i = 0; i < melody::length (a); ++i)
        for (const auto& n : a.steps[(size_t) i].notes) { lo = juce::jmin (lo, row (n.pitch)); hi = juce::jmax (hi, row (n.pitch)); }
    if (hi < lo) return;
    for (int i = 0; i < melody::length (a); ++i)
        for (auto& n : a.steps[(size_t) i].notes)
            n.pitch = juce::jlimit (0, 127, rawSemitoneForRow (a.scale, a.key, lo + hi - row (n.pitch), 0));
}

} // namespace gridtheory
