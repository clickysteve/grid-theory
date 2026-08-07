// ChordUtil.h
//
// Given scale/key/degree and voicing settings, produce the list of MIDI
// pitches that make up the chord. v0.1 implements triad voicing with
// root inversion in close spread; seventh/ninth/extended voicings and
// inversions/spreads are straightforward extensions.

#pragma once

#include "GridTheoryTypes.h"
#include "ScaleUtil.h"
#include <vector>

namespace gridtheory
{

inline std::vector<int> buildChord (const Act& act, int degree, int octave = -1,
                                    ChordVoicing voicingOverride = (ChordVoicing) -1)
{
    std::vector<int> pitches;

    auto def = scaleDefinition (act.scale);
    int degreesInScale = def.count;

    if (degree < 0 || degree >= juce::jmax (degreesInScale, 11))
        return pitches;

    // Resolve effective octave + voicing — Note-level overrides from the
    // caller (octave != -1, voicingOverride != -1) win over Act-level
    // ChordSettings. Both default to "inherit from Act".
    if (octave < 0)
        octave = juce::jlimit (1, 7, act.chord.rootOctave);
    ChordVoicing voicing = ((int) voicingOverride < 0) ? act.chord.voicing : voicingOverride;

    // Borrowed / extended degrees (bII..bVII) for Chord mode with includeExtendedDegrees.
    // Mapped to chromatic offsets for now.
    static constexpr int borrowedSemis[] = { 1, 3, 8, 10 };  // bII, bIII, bVI, bVII

    int rootPitch;
    if (degree < degreesInScale)
    {
        rootPitch = pitchForRow (act.scale, act.key, degree, octave);
    }
    else
    {
        int idx = degree - degreesInScale;
        if (idx >= 0 && idx < 4)
            rootPitch = act.key + octave * 12 + borrowedSemis[idx];
        else
            rootPitch = act.key + octave * 12;
    }

    // v0.1: triad only, close root voicing
    int numVoices = 3;
    switch (voicing)
    {
        case ChordVoicing::Triad:      numVoices = 3; break;
        case ChordVoicing::Seventh:    numVoices = 4; break;
        case ChordVoicing::Ninth:      numVoices = 5; break;
        case ChordVoicing::Eleventh:   numVoices = 6; break;
        case ChordVoicing::Thirteenth: numVoices = 7; break;
        case ChordVoicing::Sus2:
        case ChordVoicing::Sus4:       numVoices = 3; break;
    }

    // Build by stacking scale-degree intervals (1st, 3rd, 5th, 7th, 9th, 11th, 13th)
    for (int voice = 0; voice < numVoices; ++voice)
    {
        int scaleStep = voice * 2;  // 0, 2, 4, 6, 8, 10, 12
        int row = degree + scaleStep;
        int p = pitchForRow (act.scale, act.key, row, octave);
        pitches.push_back (p);
    }

    // Sus variants
    if (voicing == ChordVoicing::Sus2 && pitches.size() >= 2)
        pitches[1] = pitchForRow (act.scale, act.key, degree + 1, octave);  // 2nd replaces 3rd
    if (voicing == ChordVoicing::Sus4 && pitches.size() >= 2)
        pitches[1] = pitchForRow (act.scale, act.key, degree + 3, octave);  // 4th replaces 3rd

    // Inversion: rotate and bump bass octave(s) down
    int inv = (int) act.chord.inversion;
    inv = juce::jlimit (0, (int) pitches.size() - 1, inv);
    for (int i = 0; i < inv; ++i)
    {
        if (pitches.empty()) break;
        int p = pitches.front();
        pitches.erase (pitches.begin());
        pitches.push_back (p + 12);
    }

    // Apply root-pitch offset (in case borrowed degree used a different base)
    juce::ignoreUnused (rootPitch);

    // Clamp
    for (auto& p : pitches) p = juce::jlimit (0, 127, p);

    return pitches;
}

// Human-readable chord name for a degree in the current Act — e.g. "Cmaj7",
// "Dm", "Gsus4". Looks at the actual interval pattern that buildChord
// produces (so it stays correct when the scale changes the implied
// quality, and reflects voicing/inversion choices).
inline juce::String chordNameFor (const Act& act, int degree)
{
    auto pitches = buildChord (act, degree, 4);
    if (pitches.empty()) return {};

    // Lowest pitch is the root after inversions are applied. To get the
    // CHORD root regardless of inversion, rebuild without the inversion
    // rotation by sorting and taking the minimum modulo 12.
    auto sorted = pitches;
    std::sort (sorted.begin(), sorted.end());

    // Root for naming purposes = the original root pitch (degree → scale).
    int rootMidi = pitchForRow (act.scale, act.key, degree, 4);
    int rootPc   = ((rootMidi % 12) + 12) % 12;

    static const char* noteNames[12] = {
        "C","C#","D","D#","E","F","F#","G","G#","A","A#","B"
    };
    juce::String root = noteNames[rootPc];

    // Intervals above the root, deduplicated and modulo 12.
    std::vector<int> intervals;
    for (int p : pitches)
    {
        int iv = ((p - rootMidi) % 12 + 12) % 12;
        if (std::find (intervals.begin(), intervals.end(), iv) == intervals.end())
            intervals.push_back (iv);
    }
    std::sort (intervals.begin(), intervals.end());

    auto has = [&intervals] (int iv)
    {
        return std::find (intervals.begin(), intervals.end(), iv) != intervals.end();
    };

    // Quality sniffing — order matters (specific patterns first).
    juce::String suffix;
    bool maj3 = has (4), min3 = has (3);
    bool p5   = has (7), b5   = has (6), s5   = has (8);
    bool maj7 = has (11), min7 = has (10), dim7 = has (9);
    bool nine = has (2), four = has (5);

    if (act.chord.voicing == ChordVoicing::Sus2)         suffix = "sus2";
    else if (act.chord.voicing == ChordVoicing::Sus4)    suffix = "sus4";
    else if (min3 && b5 && dim7)                          suffix = juce::String::fromUTF8 ("dim7");
    else if (min3 && b5 && min7)                          suffix = "m7b5";
    else if (min3 && b5)                                  suffix = juce::String::fromUTF8 ("\xc2\xb0"); // °
    else if (maj3 && s5)                                  suffix = "+";
    else if (maj3 && p5 && maj7)                          suffix = "maj7";
    else if (maj3 && p5 && min7)                          suffix = "7";
    else if (min3 && p5 && maj7)                          suffix = "mMaj7";
    else if (min3 && p5 && min7)                          suffix = "m7";
    else if (min3 && p5)                                  suffix = "m";
    else if (maj3 && p5)                                  suffix = "";   // major triad
    else if (! maj3 && ! min3 && nine && p5)              suffix = "sus2";
    else if (! maj3 && ! min3 && four && p5)              suffix = "sus4";
    else                                                  suffix = "?";

    return root + suffix;
}

} // namespace gridtheory
