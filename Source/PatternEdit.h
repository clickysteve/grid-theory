// PatternEdit.h
//
// What a click or a drag on a note does, the same in every view of the
// sequence (Grid, Orbit, Dive, Ahead) and on the pads. Pure functions on an
// Act; the caller takes the undo snapshot and holds the state lock.

#pragma once

#include "ActVoices.h"
#include "ArpHelpers.h"
#include "GridTheoryTypes.h"
#include "ScaleUtil.h"
#include "SeqHelpers.h"
#include <algorithm>
#include <vector>

namespace gridtheory
{

// The four views of one sequence. Saved as an int.
enum class SeqView { Grid, Orbit, Dive, Ahead };
constexpr int kNumSeqViews = 4;
inline const char* seqViewName (int v)
{
    static const char* names[] { "Grid", "Orbit", "Dive", "Ahead" };
    return names[juce::jlimit (0, kNumSeqViews - 1, v)];
}

// ---------------------------------------------------------------------------
// What dragging a note up or down changes
// ---------------------------------------------------------------------------

enum class DragValue { Pitch, Level, Repeats, Shape, Chance };   // saved as an int
constexpr int kNumDragValues = 5;
inline const char* dragValueName (DragValue v)
{
    static const char* names[] { "Pitch", "Level", "Repeats", "Shape", "Chance" };
    return names[juce::jlimit (0, kNumDragValues - 1, (int) v)];
}

// Drums and arp triggers have no pitch to drag: a drum is its row, and the
// arpeggio picks the pitches.
inline bool dragOffered (Mode m, DragValue v)
{
    return v != DragValue::Pitch || m == Mode::Mono || m == Mode::Poly;
}

inline DragValue dragValueFor (const Project& p, Mode m)
{
    const auto v = (DragValue) juce::jlimit (0, kNumDragValues - 1, m == Mode::Mono || m == Mode::Poly ? p.dragPitched : p.dragDrum);
    return dragOffered (m, v) ? v : DragValue::Level;
}

inline int noteIndexAt (const GridStep& s, int pitch)
{
    for (size_t i = 0; i < s.notes.size(); ++i) if (s.notes[i].pitch == pitch) return (int) i;
    return -1;
}

// `was` is the step as it was when the drag began, `pitch` the note grabbed,
// `up` how far the mouse went up in pixels, `span` the pixels a full level
// takes and `row` the pixels a scale step takes. Returns the note's pitch now
// (a pitch drag moves it).
inline int dragNote (Act& act, int stepIdx, const GridStep& was, int pitch, DragValue what, float up, float span, float row)
{
    stepIdx = juce::jlimit (0, 63, stepIdx);
    const int i = noteIndexAt (was, pitch);
    if (i < 0) return pitch;
    auto s = was;
    auto& n = s.notes[(size_t) i];
    const int drum = act.mode == Mode::Drum ? pitch : -1;
    switch (what)
    {
        case DragValue::Pitch:
        {
            const int d = juce::roundToInt (up / juce::jmax (10.0f, row));
            const int to = shiftDegrees (pitch, act, d);
            if (to >= 0 && to <= 127 && (to == pitch || noteIndexAt (was, to) < 0)) n.pitch = to;
            else if (const int now = noteIndexAt (act.steps[(size_t) stepIdx], pitch); now < 0)
                return -1;          // in the way: stays where the drag last put it
            break;
        }
        case DragValue::Level:
            n.velocity = juce::jlimit (0.05f, 1.0f, n.velocity + up / juce::jmax (20.0f, span));
            break;
        case DragValue::Repeats:
            setRepeats (s, drum, noteRepeats (act.mode, was, was.notes[(size_t) i]) + juce::roundToInt (up / 18.0f));
            break;
        case DragValue::Shape:
            s.ratchetFade = (juce::int8) juce::jlimit (-100, 100, (int) was.ratchetFade + juce::roundToInt (up / 0.7f));
            if (std::abs ((int) s.ratchetFade) < 8) s.ratchetFade = 0;          // catches at even
            if (noteRepeats (act.mode, was, was.notes[(size_t) i]) < 2) setRepeats (s, drum, 4);
            break;
        case DragValue::Chance:
            n.probability = juce::jlimit (0.05f, 1.0f, std::round ((n.probability + up / 140.0f) * 20.0f) / 20.0f);
            break;
    }
    const int now = n.pitch;
    act.steps[(size_t) stepIdx] = std::move (s);
    return now;
}

// The same for every note of a step at once: the rings of the Orbit view.
inline void dragStep (Act& act, int stepIdx, const GridStep& was, DragValue what, float up, float span, float row)
{
    stepIdx = juce::jlimit (0, 63, stepIdx);
    if (was.notes.empty()) return;
    if (what == DragValue::Repeats || what == DragValue::Shape)
    {
        dragNote (act, stepIdx, was, was.notes.front().pitch, what, up, span, row);
        return;
    }
    auto s = was;
    if (what == DragValue::Pitch)
    {
        // A chord moves as one, as far as its outer notes can go.
        int d = juce::roundToInt (up / juce::jmax (10.0f, row));
        auto fits = [&] (int by) { for (const auto& n : was.notes) if (const int p = shiftDegrees (n.pitch, act, by); p < 0 || p > 127) return false; return true; };
        while (d != 0 && ! fits (d)) d -= d > 0 ? 1 : -1;
        for (auto& n : s.notes) n.pitch = shiftDegrees (n.pitch, act, d);
    }
    else
        for (size_t i = 0; i < s.notes.size(); ++i)
        {
            if (what == DragValue::Level) s.notes[i].velocity    = juce::jlimit (0.05f, 1.0f, was.notes[i].velocity + up / juce::jmax (20.0f, span));
            else                          s.notes[i].probability = juce::jlimit (0.05f, 1.0f, std::round ((was.notes[i].probability + up / 140.0f) * 20.0f) / 20.0f);
        }
    act.steps[(size_t) stepIdx] = std::move (s);
}

// How loud the i-th repeat of a note is, 0..1: what the pads draw.
inline float repeatLevel (const GridStep& s, const Note& n, int i, int total)
{
    return juce::jlimit (0.0f, 1.0f, n.velocity * ratchetShapeAt (s, i, total).velScale);
}

// ---------------------------------------------------------------------------
// Notes
// ---------------------------------------------------------------------------

inline Note freshNote (int pitch, float velocity = 0.8f)
{
    Note n;
    n.pitch = juce::jlimit (0, 127, pitch);
    n.velocity = juce::jlimit (0.01f, 1.0f, velocity);
    n.gate = 0.95f;
    n.lengthSteps = 1;
    return n;
}

// Puts a note on a step (Mono: instead of the one there). False if it is
// there already.
inline bool addNote (Act& act, int step, int pitch, float velocity = 0.8f)
{
    if (step < 0 || step > 63 || pitch < 0 || pitch > 127) return false;
    auto& s = act.steps[(size_t) step];
    if (noteIndexAt (s, pitch) >= 0) return false;
    if (act.mode == Mode::Mono) s.notes.clear();
    s.notes.push_back (freshNote (pitch, velocity));
    return true;
}

// The notes a click on `pitch` puts down: the chord on it with chord assist on.
inline std::vector<int> pitchesFor (const Project& p, const Act& act, int pitch)
{
    if (act.mode != Mode::Poly || ! p.chordAssistOn) return { pitch };
    std::vector<int> v;
    const int root = rowForPitch (act.scale, act.key, pitch, 0);
    for (int off : chordAssistRowOffsets (p.chordAssistVoicing, p.chordAssistInversion, act.scale))
        if (const int q = rawSemitoneForRow (act.scale, act.key, root + off, 0); q >= 0 && q <= 127) v.push_back (q);
    return v;
}

inline bool removeNote (Act& act, int step, int pitch)
{
    if (step < 0 || step > 63) return false;
    auto& notes = act.steps[(size_t) step].notes;
    const auto was = notes.size();
    notes.erase (std::remove_if (notes.begin(), notes.end(), [&] (const Note& n) { return n.pitch == pitch; }), notes.end());
    return notes.size() != was;
}

// The note that sounds at a step on a pitch, its start found by looking back:
// the step it is written on, or -1.
inline int noteCovering (const Act& act, int step, int pitch)
{
    for (int s = juce::jlimit (0, 63, step); s >= 0; --s)
        for (const auto& n : act.steps[(size_t) s].notes)
            if (n.pitch == pitch && s + (act.mode == Mode::Drum ? 1 : juce::jmax (1, n.lengthSteps)) > step) return s;
    return -1;
}

// ---------------------------------------------------------------------------
// Arp: the keys it walks through and the steps that trigger it
// ---------------------------------------------------------------------------

inline bool isArpKey (const Act& act, int pitch)
{
    if (act.arp.hasExtraKey (pitch)) return true;
    for (const auto& s : act.steps) if (noteIndexAt (s, pitch) >= 0) return true;
    return false;
}

inline std::vector<int> arpKeys (const Act& act)
{
    std::array<bool, 128> on {};
    for (const auto& s : act.steps) for (const auto& n : s.notes) on[(size_t) juce::jlimit (0, 127, n.pitch)] = true;
    std::vector<int> v;
    for (int p = 0; p < 128; ++p) if (on[(size_t) p] || act.arp.hasExtraKey (p)) v.push_back (p);
    return v;
}

// Adds or removes a key and leaves the rhythm alone: triggers that stood on a
// key taken out move to the nearest one left. The last key stays while there
// are triggers. False = nothing changed.
inline bool toggleArpKey (Act& act, int pitch)
{
    if (pitch < 0 || pitch > 127) return false;
    if (! isArpKey (act, pitch)) { act.arp.setExtraKey (pitch, true); return true; }
    const auto keys = arpKeys (act);
    int to = -1;
    for (int k : keys) if (k != pitch && (to < 0 || std::abs (k - pitch) < std::abs (to - pitch))) to = k;
    bool triggers = false;
    for (const auto& s : act.steps) triggers = triggers || noteIndexAt (s, pitch) >= 0;
    if (to < 0 && triggers) return false;
    act.arp.setExtraKey (pitch, false);
    for (auto& s : act.steps)
        if (const int i = noteIndexAt (s, pitch); i >= 0)
        {
            if (noteIndexAt (s, to) >= 0) s.notes.erase (s.notes.begin() + i);
            else                          s.notes[(size_t) i].pitch = to;
        }
    return true;
}

// The step whose notes trigger the arp at `step`: itself, an earlier one with
// a note that lasts this long (each step under it is a trigger), or -1.
inline int arpTriggerAt (const Act& act, int step)
{
    for (int s = juce::jlimit (0, 63, step); s >= 0; --s)
        for (const auto& n : act.steps[(size_t) s].notes)
            if (s + juce::jmax (1, n.lengthSteps) > step) return s;
    return -1;
}

// Adds a trigger on a key that is already in the arpeggio (`pitch` when there
// is none yet), or takes the step's trigger away and keeps its keys.
inline bool toggleArpTrigger (Act& act, int step, int pitch, float velocity = 0.8f)
{
    if (step < 0 || step > 63) return false;
    auto& s = act.steps[(size_t) step];
    const int from = arpTriggerAt (act, step);
    if (from < 0)
    {
        int on = juce::jlimit (0, 127, pitch);
        const auto keys = arpKeys (act);
        if (! keys.empty())
        {
            int best = keys.front();
            for (int k : keys) if (std::abs (k - on) < std::abs (best - on)) best = k;
            on = best;
        }
        s.notes.push_back (freshNote (on, velocity));
        return true;
    }
    // Long notes trigger every step they cover: the ones before and after stay.
    std::vector<Note> after;
    for (int o = from; o <= step; ++o)
    {
        auto& notes = act.steps[(size_t) o].notes;
        for (auto& n : notes)
        {
            const int end = o + juce::jmax (1, n.lengthSteps);
            if (end <= step) continue;
            if (end > step + 1) { auto rest = n; rest.lengthSteps = end - step - 1; after.push_back (rest); }
            if (o < step) n.lengthSteps = step - o;
        }
    }
    const auto gone = s.notes;
    s.notes.clear();
    if (step + 1 < 64)
        for (const auto& n : after)
            if (noteIndexAt (act.steps[(size_t) step + 1], n.pitch) < 0) act.steps[(size_t) step + 1].notes.push_back (n);
    for (const auto& n : gone) if (! isArpKey (act, n.pitch)) act.arp.setExtraKey (n.pitch, true);
    return true;
}

// ---------------------------------------------------------------------------
// Loop lengths
// ---------------------------------------------------------------------------

enum class LoopPart { Rhythm, Pitch, Level };

// How many places a loop has: steps for the rhythm, notes (or steps, when the
// loops count steps) for the other two.
inline int loopPlaces (const Act& act, LoopPart part)
{
    const int al = actLength (act);
    if (part == LoopPart::Rhythm) return rhythmLength (act);
    const int all = act.loops.perStep ? al : onsetCount (act, al);
    const int len = part == LoopPart::Pitch ? act.loops.pitchLen : act.loops.velLen;
    return len > 0 ? juce::jlimit (juce::jmin (1, all), juce::jmax (0, all), len) : all;
}

// The step each place of a loop takes its notes from, in order.
inline std::vector<int> loopSources (const Act& act, LoopPart part)
{
    std::vector<int> v;
    const int n = loopPlaces (act, part);
    for (int s = 0; s < 64 && (int) v.size() < n; ++s)
        if (part == LoopPart::Rhythm || act.loops.perStep || stepIsOnset (act.steps[(size_t) s])) v.push_back (s);
    return v;
}

// Full length is stored as 0, so the loop goes on following the Act.
inline void setLoopPlaces (Act& act, LoopPart part, int n)
{
    const int al = actLength (act);
    if (part == LoopPart::Rhythm) { act.loops.rhythmLen = n >= al ? 0 : juce::jmax (1, n); return; }
    const int all = act.loops.perStep ? al : onsetCount (act, al);
    (part == LoopPart::Pitch ? act.loops.pitchLen : act.loops.velLen) = n >= all ? 0 : juce::jmax (1, n);
}

inline void setLaneLength (Act& act, int lane, int n)
{
    if (lane < 0 || lane >= (int) act.drum.lanes.size()) return;
    const int al = actLength (act);
    act.drum.lanes[(size_t) lane].length = n >= al ? 0 : juce::jmax (1, n);
}

} // namespace gridtheory
