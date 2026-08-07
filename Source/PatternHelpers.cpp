// PatternHelpers.cpp

#include "PatternHelpers.h"
#include "ScaleUtil.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <initializer_list>
#include <utility>

namespace gridtheory
{

static Note makeNote (int pitch, float vel = 0.8f, float gate = 0.5f)
{
    Note n;
    n.pitch = juce::jlimit (0, 127, pitch);
    n.velocity = vel;
    n.gate = gate;
    return n;
}

static int rootPitch (const Act& act, int octave = 4)
{
    return juce::jlimit (0, 127, act.key + octave * 12);
}

namespace
{
    // Is step i a pulse in an (pulses, steps, rotation) Euclidean pattern?
    bool euclidPulseAt (int i, int pulses, int steps, int rotation)
    {
        if (steps <= 0 || pulses <= 0) return false;
        int j = ((i - rotation) % steps + steps) % steps;
        return ((j + 1) * pulses) / steps > (j * pulses) / steps;
    }
}

void applyEuclidean (Act& act, int pulses, int steps, int rotation)
{
    steps  = juce::jlimit (1, 64, steps);
    pulses = juce::jlimit (0, steps, pulses);
    int root = rootPitch (act);

    for (int i = 0; i < steps && i < (int) act.steps.size(); ++i)
    {
        auto& s = act.steps[i];
        s.notes.clear();
        if (euclidPulseAt (i, pulses, steps, rotation))
            s.notes.push_back (makeNote (root));
    }
}

void applyEuclideanLane (Act& act, int laneMidiNote, int pulses, int rotation)
{
    const int steps = juce::jlimit (1, 64, act.length);
    pulses = juce::jlimit (0, steps, pulses);

    for (int i = 0; i < steps && i < (int) act.steps.size(); ++i)
    {
        auto& s = act.steps[i];
        // Strip this lane's existing hits, leave other lanes alone.
        s.notes.erase (std::remove_if (s.notes.begin(), s.notes.end(),
                           [laneMidiNote] (const Note& n)
                           { return n.pitch == laneMidiNote; }),
                       s.notes.end());
        if (euclidPulseAt (i, pulses, steps, rotation))
            s.notes.push_back (makeNote (laneMidiNote, 0.85f, 0.4f));
    }
}

void mutateGrid (Act& act, float amount, juce::Random& rng)
{
    amount = juce::jlimit (0.0f, 1.0f, amount);
    if (amount <= 0.0f) return;
    const int len = juce::jlimit (1, 64, act.length);
    const bool pitched = act.mode == Mode::Mono || act.mode == Mode::Poly
                      || act.mode == Mode::Arp;

    // Pass 1: per-note tweaks (velocity always; pitch only in pitched modes).
    for (int i = 0; i < len; ++i)
    {
        for (auto& n : act.steps[i].notes)
        {
            if (rng.nextFloat() < amount * 0.6f)
            {
                n.velocity = juce::jlimit (0.15f, 1.0f,
                    n.velocity + (rng.nextFloat() * 2.0f - 1.0f) * 0.2f * amount);
            }
            if (pitched && rng.nextFloat() < amount * 0.25f)
            {
                // Move one scale row up or down (stay in scale, stay sane).
                int row   = rowForPitch (act.scale, act.key, n.pitch, 0);
                row      += (rng.nextBool() ? 1 : -1);
                n.pitch   = juce::jlimit (0, 127,
                                pitchForRow (act.scale, act.key, row, 0));
            }
        }
    }

    // Pass 2: structural tweaks — nudge a note to an adjacent empty step,
    // occasionally drop or duplicate one. Bounded per pass so a single
    // "Mutate" click never trashes the pattern.
    int structuralBudget = juce::jmax (1, (int) std::round (amount * 3.0f));
    for (int attempt = 0; attempt < 8 && structuralBudget > 0; ++attempt)
    {
        int i = rng.nextInt (len);
        auto& s = act.steps[i];
        if (s.notes.empty()) continue;

        float roll = rng.nextFloat();
        if (roll < 0.45f)
        {
            // Nudge: move the whole step's notes one column left/right if
            // the neighbour is empty.
            int j = i + (rng.nextBool() ? 1 : -1);
            if (j >= 0 && j < len && act.steps[j].notes.empty())
            {
                act.steps[j].notes = std::move (s.notes);
                s.notes.clear();
                --structuralBudget;
            }
        }
        else if (roll < 0.65f && amount > 0.4f)
        {
            // Drop one note (wild mutations only).
            s.notes.pop_back();
            --structuralBudget;
        }
        else if (roll < 0.85f)
        {
            // Echo: copy one note into a random empty step at lower velocity.
            int j = rng.nextInt (len);
            if (act.steps[j].notes.empty())
            {
                Note copy = s.notes[(size_t) rng.nextInt ((int) s.notes.size())];
                copy.velocity = juce::jlimit (0.1f, 1.0f, copy.velocity * 0.7f);
                copy.lengthSteps = 1;
                act.steps[j].notes.push_back (copy);
                --structuralBudget;
            }
        }
    }
}

void humanizeGrid (Act& act, float timeAmount, float velAmount, juce::Random& rng)
{
    timeAmount = juce::jlimit (0.0f, 1.0f, timeAmount);
    velAmount  = juce::jlimit (0.0f, 1.0f, velAmount);
    const int len = juce::jlimit (1, 64, act.length);

    for (int i = 0; i < len; ++i)
    {
        auto& s = act.steps[i];
        if (s.notes.empty()) continue;

        if (timeAmount > 0.0f)
            s.timingNudge = juce::jlimit (-0.4f, 0.4f,
                (rng.nextFloat() * 2.0f - 1.0f) * 0.18f * timeAmount);

        if (velAmount > 0.0f)
            for (auto& n : s.notes)
                n.velocity = juce::jlimit (0.1f, 1.0f,
                    n.velocity + (rng.nextFloat() * 2.0f - 1.0f) * 0.2f * velAmount);
    }
}

void clearTimingNudge (Act& act)
{
    for (auto& s : act.steps)
        s.timingNudge = 0.0f;
}

void applyRandomiseInScale (Act& act)
{
    // System random, not a millisecond-counter seed: two clicks inside the
    // same millisecond produced byte-identical patterns, so a second press
    // looked like it did nothing.
    auto& rng = juce::Random::getSystemRandom();
    auto def = scaleDefinition (act.scale);
    int degrees = def.count;

    const int len = juce::jlimit (1, 64, act.length);
    for (int i = 0; i < len; ++i)
    {
        auto& s = act.steps[i];
        if (rng.nextFloat() < 0.45f)
        {
            int row = rng.nextInt (juce::Range<int> (0, degrees * 3)); // 3 octaves
            int pitch = pitchForRow (act.scale, act.key, row, 3);
            s.notes.clear();
            s.notes.push_back (makeNote (pitch, 0.5f + rng.nextFloat() * 0.4f));
        }
        else
        {
            s.notes.clear();
        }
    }
}

namespace
{
    // Which pitch a preset's "voice" should use.
    //
    // In Drum mode a Note's pitch IS a lane's MIDI note and the grid only
    // renders a note whose pitch matches some lane exactly, so writing a
    // scale root here would produce an empty-looking grid that still fired
    // MIDI. Resolve to a real lane instead (index clamped, GM fallback if the
    // Act has no lanes configured at all). Every other mode uses the scale
    // root as before.
    int presetPitch (const Act& act, int laneIdx, int gmFallback, int octave)
    {
        if (act.mode == Mode::Drum)
        {
            if (act.drum.lanes.empty())
                return gmFallback;
            const int i = juce::jlimit (0, (int) act.drum.lanes.size() - 1, laneIdx);
            return act.drum.lanes[(size_t) i].midiNote;
        }
        return rootPitch (act, octave);
    }

    // Stamp a 16-step figure across the ACTIVE length only, tiling it every
    // bar and clearing only 0..length-1.
    //
    // The originals cleared all 64 steps and hard-coded indices 0/4/8/12,
    // which had two bugs: on a short Act (say 8 steps) two of the four hits
    // landed in the inactive tail and were never heard, and on any Act the
    // user's stored tail data was destroyed even though reverseGrid and
    // rotateGrid deliberately preserve it. On a 64-step Act the figure only
    // covered the first quarter.
    void stampFigure (Act& act,
                      std::initializer_list<std::pair<int, Note>> figure)
    {
        const int len = juce::jlimit (1, 64, act.length);
        for (int i = 0; i < len; ++i)
            act.steps[(size_t) i].notes.clear();

        for (int base = 0; base < len; base += 16)
            for (const auto& hit : figure)
                if (base + hit.first < len)
                    act.steps[(size_t) (base + hit.first)].notes.push_back (hit.second);
    }
}

void applyFourOnTheFloor (Act& act)
{
    // Lane 0 / GM kick in Drum mode, scale root in octave 3 otherwise.
    const Note k = makeNote (presetPitch (act, 0, 36, 3), 0.9f, 0.4f);
    stampFigure (act, { { 0, k }, { 4, k }, { 8, k }, { 12, k } });
}

void applyOffbeatEighths (Act& act)
{
    // Lane 2 / GM closed hat in Drum mode — offbeats are a hat figure.
    const Note o = makeNote (presetPitch (act, 2, 42, 3), 0.7f, 0.3f);
    stampFigure (act, { { 2, o }, { 6, o }, { 10, o }, { 14, o } });
}

void applyBackbeat (Act& act)
{
    const Note kick  = makeNote (presetPitch (act, 0, 36, 3), 0.9f, 0.4f);
    const Note snare = makeNote (presetPitch (act, 1, 38, 4), 0.8f, 0.4f);
    stampFigure (act, { { 0, kick }, { 4, snare }, { 8, kick }, { 12, snare } });
}

void reverseGrid (Act& act)
{
    // Only reverse the active portion (0..length-1). The tail (length..63)
    // holds stored-but-inactive steps; leaving them alone matches the user's
    // mental model ("reverse my pattern" means the VISIBLE pattern).
    const int len = juce::jlimit (1, 64, act.length);
    std::reverse (act.steps.begin(), act.steps.begin() + len);
}

void invertGrid (Act& act)
{
    int centre = 60 + act.key;  // middle C relative to key
    const int len = juce::jlimit (1, 64, act.length);
    for (int i = 0; i < len; ++i)
        for (auto& n : act.steps[i].notes)
            n.pitch = juce::jlimit (0, 127, 2 * centre - n.pitch);
}

void transposeGrid (Act& act, int semitones)
{
    const int len = juce::jlimit (1, 64, act.length);
    for (int i = 0; i < len; ++i)
        for (auto& n : act.steps[i].notes)
            n.pitch = juce::jlimit (0, 127, n.pitch + semitones);
}

void rotateGrid (Act& act, int delta)
{
    // Rotate within the active length only (same rationale as reverseGrid).
    const int N = juce::jlimit (1, 64, act.length);
    int d = ((delta % N) + N) % N;    // normalise to [0, N)
    if (d == 0) return;

    // In place, move-based, zero allocation. The old version built a
    // temporary vector and deep-copied every GridStep twice (up to 128 note
    // vector allocations for a 64-step Act) to achieve the same result.
    // std::rotate with the pivot at N-d shifts right by d.
    std::rotate (act.steps.begin(), act.steps.begin() + (N - d), act.steps.begin() + N);
}

} // namespace gridtheory
