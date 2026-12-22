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

enum ChordFollow { kFollowOff = 0, kFollowTranspose = 1, kFollowSnap = 2 };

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
inline ChordAt chordTrackAt (const Act& src, double ppq)
{
    ChordAt c;
    const int len = actLength (src);
    const double stepPpq = 4.0 / (double) juce::jlimit (1, 64, src.seqRateDivision);
    const long long raw = (long long) std::floor (juce::jmax (0.0, ppq) / stepPpq + 1.0e-9);
    const auto times = stepTimes (src, len);     // chords can be held for longer than a step
    const int at = times.any ? stepPosAt (src, (int) (raw % times.total), len, times).step : (int) (raw % len);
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

// Moves one pitch of an Act that follows the chord track.
//   Transpose: by the chord root's distance from the Act's key, counted in
//   the Act's scale, so a riff written on the tonic moves to each chord and
//   stays in key (C major riff over Am becomes the same shape on A minor).
//   Snap: to the nearest chord tone (ties go down).
inline int followPitch (int pitch, const Act& act, const ChordAt& c, int mode)
{
    if (! c.valid || mode == kFollowOff) return pitch;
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
