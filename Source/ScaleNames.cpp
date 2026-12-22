// ScaleNames.cpp

#include "ScaleNames.h"

namespace gridtheory
{

namespace
{
    Scale fromSteps (std::initializer_list<int> steps)
    {
        int m = 0;
        for (int s : steps) m |= 1 << s;
        return scaleForMask (m);
    }

    juce::File userFile()
    {
        // Tests and the picture tool point this elsewhere.
        if (const auto dir = juce::SystemStats::getEnvironmentVariable ("GT_PREFS_DIR", {}); dir.isNotEmpty())
            return juce::File (dir).getChildFile ("scales.txt");
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("AMFAS").getChildFile ("Grid Theory").getChildFile ("scales.txt");
    }

    // One line per scale: the note mask, a space, the name.
    std::vector<NamedScale>& cache()
    {
        static auto& list = *new std::vector<NamedScale>;
        static bool loaded = false;
        if (! loaded)
        {
            loaded = true;
            juce::StringArray lines;
            userFile().readLines (lines);
            for (const auto& l : lines)
            {
                const auto name = l.fromFirstOccurrenceOf (" ", false, false).trim();
                const int mask = l.getIntValue();
                if (name.isNotEmpty() && mask > 0) list.push_back ({ scaleFromInt (kCustomScaleBit | (mask & 0xFFF)), name });
            }
        }
        return list;
    }

    void save()
    {
        juce::String text;
        for (const auto& s : cache()) text << scaleMask (s.scale) << " " << s.name << "\n";
        const auto f = userFile();
        f.getParentDirectory().createDirectory();
        f.replaceWithText (text);
    }
}

const std::vector<NamedScale>& builtInScales()
{
    static const auto& list = *new std::vector<NamedScale> {
        { Scale::Major,           "Major" },
        { Scale::NaturalMinor,    "Natural Minor" },
        { Scale::HarmonicMinor,   "Harmonic Minor" },
        { Scale::MelodicMinor,    "Melodic Minor" },
        { Scale::Dorian,          "Dorian" },
        { Scale::Phrygian,        "Phrygian" },
        { Scale::Lydian,          "Lydian" },
        { Scale::Mixolydian,      "Mixolydian" },
        { Scale::Locrian,         "Locrian" },
        { Scale::PentatonicMajor, "Pentatonic Major" },
        { Scale::PentatonicMinor, "Pentatonic Minor" },
        { Scale::Blues,           "Blues" },
        { Scale::Chromatic,       "Chromatic" },
    };
    return list;
}

const std::vector<NamedScale>& moreScales()
{
    static const auto& list = *new std::vector<NamedScale> {
        { fromSteps ({ 0, 2, 3, 4, 7, 9 }),           "Major Blues" },
        { fromSteps ({ 0, 1, 4, 5, 7, 8, 10 }),       "Phrygian Dominant" },
        { fromSteps ({ 0, 1, 4, 5, 7, 8, 11 }),       "Double Harmonic" },
        { fromSteps ({ 0, 2, 3, 6, 7, 8, 11 }),       "Hungarian Minor" },
        { fromSteps ({ 0, 2, 4, 6, 7, 9, 10 }),       "Lydian Dominant" },
        { fromSteps ({ 0, 1, 3, 4, 6, 8, 10 }),       "Altered" },
        { fromSteps ({ 0, 1, 3, 5, 7, 8, 11 }),       "Neapolitan Minor" },
        { fromSteps ({ 0, 1, 3, 5, 7, 9, 11 }),       "Neapolitan Major" },
        { fromSteps ({ 0, 2, 4, 5, 7, 8, 11 }),       "Harmonic Major" },
        { fromSteps ({ 0, 2, 4, 6, 8, 10 }),          "Whole Tone" },
        { fromSteps ({ 0, 2, 3, 5, 6, 8, 9, 11 }),    "Diminished (whole, half)" },
        { fromSteps ({ 0, 1, 3, 4, 6, 7, 9, 10 }),    "Diminished (half, whole)" },
        { fromSteps ({ 0, 3, 4, 7, 8, 11 }),          "Augmented" },
        { fromSteps ({ 0, 2, 4, 6, 9, 10 }),          "Prometheus" },
        { fromSteps ({ 0, 2, 4, 5, 7, 9, 10, 11 }),   "Bebop" },
        { fromSteps ({ 0, 2, 3, 7, 8 }),              "Hirajoshi" },
        { fromSteps ({ 0, 1, 5, 7, 10 }),             "In Sen" },
        { fromSteps ({ 0, 1, 5, 6, 10 }),             "Iwato" },
        { fromSteps ({ 0, 2, 3, 7, 9 }),              "Kumoi" },
        { fromSteps ({ 0, 2, 5, 7, 10 }),             "Suspended Pentatonic" },
    };
    return list;
}

std::vector<NamedScale> userScales() { return cache(); }

juce::String scaleName (Scale s)
{
    if (! isCustomScale (s))
    {
        for (const auto& n : builtInScales()) if (n.scale == s) return n.name;
        return "Major";
    }
    for (const auto& n : cache())      if (n.scale == s) return n.name;
    for (const auto& n : moreScales()) if (n.scale == s) return n.name;
    return "Own scale";
}

void saveUserScale (Scale s, const juce::String& name)
{
    const auto clean = name.trim().replaceCharacters ("\r\n", "  ").substring (0, 40);
    if (clean.isEmpty()) return;
    auto& list = cache();
    for (auto& n : list) if (n.scale == s) { n.name = clean; save(); return; }
    list.push_back ({ s, clean });
    save();
}

void removeUserScale (Scale s)
{
    auto& list = cache();
    list.erase (std::remove_if (list.begin(), list.end(), [s] (const NamedScale& n) { return n.scale == s; }), list.end());
    save();
}

const char* keyName (int pc)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[((pc % 12) + 12) % 12];
}

} // namespace gridtheory
