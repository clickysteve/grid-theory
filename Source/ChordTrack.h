// ChordTrack.h
//
// The song-wide chord track: one Poly Act (Project::chordTrackAct) supplies a
// progression that other Acts follow at PLAYBACK time. The progression runs
// against the host timeline (ppq from the song's start), so it carries on
// across Act and Block switches instead of restarting with each section.
//
// Pure and allocation-free: the Sequencer calls it on the audio thread for
// every fired note, and the MIDI exporter uses the same code so a dragged
// .mid sounds like playback.

#pragma once

#include "GridTheoryTypes.h"
#include "ScaleUtil.h"
#include "SeqHelpers.h"

namespace gridtheory
{

enum ChordFollow
{
    kFollowOff = 0,
    kFollowTranspose,    // the whole line moves by the chord's root, in key
    kFollowSnap,         // every note goes to the nearest chord note
    kFollowSmooth,       // the line's chord notes move as little as possible, the rest stay
    kFollowRoot,         // every note plays the chord's root
    kFollowPedal,        // every note stays on the key note
    kNumFollowModes
};

struct FollowMode { const char* chip; const char* menu; };
constexpr FollowMode kFollowModes[kNumFollowModes] = {
    { "off",       "Play as written" },
    { "transpose", "Transpose in key" },
    { "snap",      "Snap to chord notes" },
    { "smooth",    "Smooth: move as little as possible" },
    { "root",      "Play the chord's root" },
    { "pedal",     "Hold the key note" },
};

// The root of a pitch-class set: the pc that the most chord tones stack on
// (a third and a fifth above it, then a seventh). Inversions put another
// tone at the bottom, so the lowest note alone would give Em/B a B root.
// Ties, and anything that is not a tertian chord, go to the lowest note.
inline int chordRootOf (const std::array<bool, 12>& pcs, int lowestPc)
{
    auto has = [&pcs] (int pc) { return pcs[(size_t) (((pc % 12) + 12) % 12)]; };
    int best = lowestPc, bestScore = 0;
    for (int k = 0; k < 12; ++k)
    {
        const int r = (lowestPc + k) % 12;   // lowest note first wins ties
        if (! has (r)) continue;
        int score = 0;
        if (has (r + 4) || has (r + 3)) score += 4;
        if (has (r + 7))                score += 4;
        else if (has (r + 6))           score += 2;   // diminished fifth
        if (has (r + 10) || has (r + 11)) score += 1;
        if (score > bestScore) { bestScore = score; best = r; }
    }
    return best;
}

struct ChordAt
{
    bool valid = false;
    int  root  = 0;                 // pitch class 0..11
    std::array<bool, 12> pcs {};
};

// The chord sounding in `src` at host position `ppq`: the notes of the most
// recent step (at or before the position, wrapping round the loop) that has
// any. A gap therefore holds the last chord, like a lead sheet.
inline int chordTrackStep (const Act& src, double ppq)
{
    const int len = actLength (src);
    const double stepPpq = 4.0 / (double) juce::jlimit (1, 64, src.seqRateDivision);
    const long long raw = (long long) std::floor (juce::jmax (0.0, ppq) / stepPpq + 1.0e-9);
    const auto times = stepTimes (src, len);     // chords can be held for longer than a step
    return times.any ? stepPosAt (src, (int) (raw % times.total), len, times).step : (int) (raw % len);
}

inline ChordAt chordTrackAt (const Act& src, double ppq)
{
    ChordAt c;
    const int len = actLength (src), at = chordTrackStep (src, ppq);
    for (int k = 0; k < len; ++k)
    {
        const auto& st = src.steps[(size_t) (((at - k) % len + len) % len)];
        if (st.notes.empty()) continue;
        int lowest = 1000;
        for (const auto& n : st.notes)
        {
            const int pc = ((n.pitch % 12) + 12) % 12;
            c.pcs[(size_t) pc] = true;
            lowest = juce::jmin (lowest, n.pitch);
        }
        c.valid = true;
        c.root = chordRootOf (c.pcs, ((lowest % 12) + 12) % 12);
        return c;
    }
    return c;
}

// From one pitch class to another the short way, -5..+6, a tritone up.
inline int nearestMove (int fromPc, int toPc)
{
    const int d = ((toPc - fromPc) % 12 + 12) % 12;
    return d > 6 ? d - 12 : d;
}

// How far each note of the key chord moves to get to `c`, as good voice
// leading would: every one to its own chord note, with the least movement
// overall. `rel` holds the semitones above the key of its (up to 3) notes.
inline std::array<int, 3> smoothMoves (const std::array<int, 3>& rel, int count, int key, const ChordAt& c)
{
    int to[12], n = 0;
    for (int i = 0; i < 12; ++i) if (c.pcs[(size_t) i]) to[n++] = i;
    std::array<int, 3> best {}, cur {};
    int bestCost = 1000;
    auto place = [&] (auto&& self, int voice, int used, int cost) -> void
    {
        if (cost >= bestCost) return;
        if (voice == count) { bestCost = cost; best = cur; return; }
        for (int i = 0; i < n; ++i)
        {
            // Two voices may share a note only when there are not enough.
            if (((used >> i) & 1) != 0 && n >= count) continue;
            cur[(size_t) voice] = nearestMove ((key + rel[(size_t) voice]) % 12, to[i]);
            self (self, voice + 1, used | (1 << i), cost + std::abs (cur[(size_t) voice]));
        }
    };
    place (place, 0, 0, 0);
    return best;
}

// Moves one pitch of an Act that follows the chord track (ChordFollow).
//   Transpose: by the chord root's distance from the Act's key, counted in
//   the Act's scale, so a riff written on the tonic moves to each chord and
//   stays in key (C major riff over Am becomes the same shape on A minor).
//   Snap: to the nearest chord tone (ties go down).
//   Smooth: see smoothMoves; a passing note only gives way to a chord note
//   from outside the scale right next to it.
inline int followPitch (int pitch, const Act& act, const ChordAt& c, int mode)
{
    if (! c.valid || mode == kFollowOff) return pitch;
    auto pcOf = [] (int p) { return ((p % 12) + 12) % 12; };
    auto fit  = [] (int p) { while (p < 0) p += 12; while (p > 127) p -= 12; return p; };

    if (mode == kFollowRoot)  return fit (pitch + nearestMove (pcOf (pitch), c.root));
    if (mode == kFollowPedal) return fit (pitch + nearestMove (pcOf (pitch), pcOf (act.key)));
    if (mode == kFollowSmooth)
    {
        const auto def = scaleDefinition (act.scale);
        auto has = [&def] (int semis) { for (int i = 0; i < def.count; ++i) if (def.steps[i] == semis) return true; return false; };
        std::array<int, 3> tonic {};
        int count = 0;
        tonic[(size_t) count++] = 0;
        if (const int third = has (4) ? 4 : has (3) ? 3 : 0; third > 0) tonic[(size_t) count++] = third;
        if (const int fifth = has (7) ? 7 : has (6) ? 6 : 0; fifth > 0) tonic[(size_t) count++] = fifth;
        const int rel = pcOf (pitch - act.key);
        for (int i = 0; i < count; ++i)
            if (tonic[(size_t) i] == rel)
                return fit (pitch + smoothMoves (tonic, count, act.key, c)[(size_t) i]);
        if (! c.pcs[(size_t) pcOf (pitch)])
            for (int d : { -1, 1 })
                if (c.pcs[(size_t) pcOf (pitch + d)] && ! has (pcOf (pitch + d - act.key))) return fit (pitch + d);
        return pitch;
    }
    if (mode == kFollowTranspose)
    {
        const int rootRel  = ((c.root - act.key) % 12 + 12) % 12;
        const int degShift = rowForPitch (act.scale, act.key, act.key + rootRel, 0);
        const int row      = rowForPitch (act.scale, act.key, pitch, 0);
        return juce::jlimit (0, 127, rawSemitoneForRow (act.scale, act.key, row + degShift, 0));
    }
    for (int d = 0; d <= 6; ++d)
    {
        if (c.pcs[(size_t) (((pitch - d) % 12 + 12) % 12)]) return juce::jlimit (0, 127, pitch - d);
        if (c.pcs[(size_t) (((pitch + d) % 12 + 12) % 12)]) return juce::jlimit (0, 127, pitch + d);
    }
    return pitch;
}

// The chord track an Act should follow, or nullptr (no track, the Act does
// not follow, it IS the track, or its mode has no pitches to move).
inline const Act* chordTrackFor (const Project& p, int actIndex)
{
    if (p.chordTrackAct < 0 || p.chordTrackAct >= (int) p.acts.size()) return nullptr;
    if (actIndex == p.chordTrackAct) return nullptr;
    const auto& a = p.acts[(size_t) juce::jlimit (0, (int) p.acts.size() - 1, actIndex)];
    if (a.chordFollow == kFollowOff) return nullptr;
    if (! (a.mode == Mode::Mono || a.mode == Mode::Poly || a.mode == Mode::Arp)) return nullptr;
    return &p.acts[(size_t) p.chordTrackAct];
}

} // namespace gridtheory
