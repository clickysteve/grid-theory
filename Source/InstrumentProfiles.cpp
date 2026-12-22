// InstrumentProfiles.cpp
//
// Sources of the built-in profiles:
//   General MIDI drums   General MIDI percussion key map
//   Roland TR-8S         MIDI Implementation Chart, version 1.10 (Oct. 4, 2018)
//   Korg volca sample2   MIDI Implementation Charts, version 1.00 (Nov. 11, 2020):
//                        the single channel one, and the factory setting where
//                        part n listens on channel n
//   Elektron Digitakt    User manual, appendix A (source and filter pages). It
//                        does not say which notes play the tracks, so the
//                        drums are left alone
//   Behringer TD-3       Quick Start Guide: receives notes and pitch bend and
//                        lists no controllers; no factory channel is stated.
//                        Overlapping notes for a slide is what players report,
//                        not something the guide says

#include "InstrumentProfiles.h"
#include <algorithm>

namespace gridtheory
{

const std::vector<InstrumentProfile>& builtInProfiles()
{
    static const auto& list = *new std::vector<InstrumentProfile> {
        { "General MIDI drums", 10, -1,
          { { 36, "Kick" }, { 38, "Snare" }, { 42, "HH-C" }, { 46, "HH-O" }, { 41, "Tom-L" }, { 45, "Tom-M" }, { 48, "Tom-H" },
            { 39, "Clap" }, { 49, "Crash" }, { 51, "Ride" }, { 37, "Rim" }, { 56, "Cowbell" }, { 54, "Tamb" } },
          { { 7, "Volume" }, { 10, "Pan" }, { 11, "Expression" } } },
        { "Roland TR-8S", 10, -1,
          { { 36, "BD" }, { 38, "SD" }, { 42, "CH" }, { 46, "OH" }, { 43, "LT" }, { 47, "MT" }, { 50, "HT" }, { 39, "HC" },
            { 49, "CC" }, { 51, "RC" }, { 37, "RS" } },
          { { 9, "Shuffle" }, { 12, "External in level" }, { 15, "Master FX on" }, { 16, "Delay level" }, { 17, "Delay time" },
            { 18, "Delay feedback" }, { 19, "Master FX ctrl" }, { 71, "Accent" }, { 91, "Reverb level" },
            { 20, "BD tune" }, { 23, "BD decay" }, { 24, "BD level" }, { 96, "BD ctrl" },
            { 25, "SD tune" }, { 28, "SD decay" }, { 29, "SD level" }, { 97, "SD ctrl" },
            { 46, "LT tune" }, { 47, "LT decay" }, { 48, "LT level" }, { 102, "LT ctrl" },
            { 49, "MT tune" }, { 50, "MT decay" }, { 51, "MT level" }, { 103, "MT ctrl" },
            { 52, "HT tune" }, { 53, "HT decay" }, { 54, "HT level" }, { 104, "HT ctrl" },
            { 55, "RS tune" }, { 56, "RS decay" }, { 57, "RS level" }, { 105, "RS ctrl" },
            { 58, "HC tune" }, { 59, "HC decay" }, { 60, "HC level" }, { 106, "HC ctrl" },
            { 61, "CH tune" }, { 62, "CH decay" }, { 63, "CH level" }, { 107, "CH ctrl" },
            { 80, "OH tune" }, { 81, "OH decay" }, { 82, "OH level" }, { 108, "OH ctrl" },
            { 83, "CC tune" }, { 84, "CC decay" }, { 85, "CC level" }, { 109, "CC ctrl" },
            { 86, "RC tune" }, { 87, "RC decay" }, { 88, "RC level" }, { 110, "RC ctrl" } } },
        { "Korg volca sample2 (one channel)", 0, -1,
          { { 48, "Part 1" }, { 49, "Part 2" }, { 50, "Part 3" }, { 51, "Part 4" }, { 52, "Part 5" },
            { 53, "Part 6" }, { 54, "Part 7" }, { 55, "Part 8" }, { 56, "Part 9" }, { 57, "Part 10" } },
          { { 7, "Part 1 level" }, { 10, "Part 1 pan" }, { 43, "Part 1 speed" }, { 42, "Part 1 hi cut" },
            { 14, "Part 2 level" }, { 15, "Part 2 pan" }, { 16, "Part 2 speed" }, { 19, "Part 2 hi cut" },
            { 20, "Part 3 level" }, { 21, "Part 3 pan" }, { 22, "Part 3 speed" }, { 25, "Part 3 hi cut" },
            { 26, "Part 4 level" }, { 27, "Part 4 pan" }, { 28, "Part 4 speed" }, { 31, "Part 4 hi cut" },
            { 50, "Part 5 level" }, { 51, "Part 5 pan" }, { 52, "Part 5 speed" }, { 55, "Part 5 hi cut" },
            { 56, "Part 6 level" }, { 57, "Part 6 pan" }, { 58, "Part 6 speed" }, { 61, "Part 6 hi cut" },
            { 76, "Part 7 level" }, { 77, "Part 7 pan" }, { 78, "Part 7 speed" }, { 81, "Part 7 hi cut" },
            { 82, "Part 8 level" }, { 83, "Part 8 pan" }, { 84, "Part 8 speed" }, { 87, "Part 8 hi cut" },
            { 102, "Part 9 level" }, { 103, "Part 9 pan" }, { 104, "Part 9 speed" }, { 107, "Part 9 hi cut" },
            { 108, "Part 10 level" }, { 109, "Part 10 pan" }, { 110, "Part 10 speed" }, { 113, "Part 10 hi cut" },
            { 91, "Reverb mix" } } },
        { "Korg volca sample2 (one part a channel)", 0, -1, {},
          { { 7, "Level" }, { 10, "Pan" }, { 40, "Sample start" }, { 41, "Sample length" }, { 42, "Hi cut" }, { 43, "Speed" },
            { 49, "Chromatic speed" }, { 44, "Pitch EG int" }, { 45, "Pitch EG attack" }, { 46, "Pitch EG decay" },
            { 47, "Amp EG attack" }, { 48, "Amp EG decay" }, { 50, "Trigger delay" }, { 68, "Loop" }, { 70, "Reverb" },
            { 75, "Reverse" }, { 91, "Reverb mix (ch 1)" } } },
        { "Elektron Digitakt", 0, -1, {},
          { { 16, "Tune" }, { 17, "Play mode" }, { 18, "Bit reduction" }, { 19, "Sample slot" }, { 20, "Start" }, { 21, "Length" },
            { 22, "Loop position" }, { 23, "Sample level" },
            { 74, "Filter frequency" }, { 75, "Resonance" }, { 76, "Filter type" }, { 70, "Filter attack" }, { 71, "Filter decay" },
            { 72, "Filter sustain" }, { 73, "Filter release" }, { 77, "Filter env depth" } } },
        { "Behringer TD-3", 0, kSlideLegato, {}, {} },
    };
    return list;
}

juce::File userProfileFolder()
{
    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("GT_PREFS_DIR", {}); dir.isNotEmpty())
        return juce::File (dir).getChildFile ("Instruments");
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("AMFAS").getChildFile ("Grid Theory").getChildFile ("Instruments");
}

void prepareUserProfileFolder()
{
    const auto dir = userProfileFolder();
    dir.createDirectory();
    if (dir.findChildFiles (juce::File::findFiles, false, "*.txt").isEmpty())
        dir.getChildFile ("Example.txt").replaceWithText (
            "# One instrument a file. Leave out what does not apply.\n"
            "name = My drum machine\n"
            "channel = 10\n"
            "slides = bend\n"
            "drum 36 = Kick\n"
            "drum 38 = Snare\n"
            "cc 74 = Cutoff\n");
}

InstrumentProfile parseProfile (const juce::String& text, const juce::String& fallbackName)
{
    InstrumentProfile p;
    p.name = fallbackName;
    for (const auto& line : juce::StringArray::fromLines (text))
    {
        if (line.trimStart().startsWithChar ('#')) continue;
        const auto key   = line.upToFirstOccurrenceOf ("=", false, false).trim().toLowerCase();
        const auto value = line.fromFirstOccurrenceOf ("=", false, false).trim();
        if (value.isEmpty()) continue;
        const auto digits = key.retainCharacters ("0123456789");
        const int number  = digits.isEmpty() ? -1 : digits.getIntValue();
        if (key == "name")         p.name = value.substring (0, 60);
        else if (key == "channel") p.channel = juce::jlimit (0, 16, value.getIntValue());
        else if (key == "slides")  p.slide = value.startsWithIgnoreCase ("leg") ? kSlideLegato : kSlideBend;
        else if (key.startsWith ("drum") && number >= 0 && number < 128 && p.drums.size() < 16) p.drums.push_back ({ number, value.substring (0, 24) });
        else if (key.startsWith ("cc") && number >= 0 && number < 120)                          p.ccs.push_back ({ number, value.substring (0, 40) });
    }
    return p;
}

std::vector<InstrumentProfile> userProfiles()
{
    std::vector<InstrumentProfile> list;
    auto files = userProfileFolder().findChildFiles (juce::File::findFiles, false, "*.txt");
    files.sort();
    for (const auto& f : files)
        if (f.getSize() < 65536 && list.size() < 100)
            list.push_back (parseProfile (f.loadFileAsString(), f.getFileNameWithoutExtension()));
    return list;
}

const InstrumentProfile* findProfile (const juce::String& name)
{
    if (name.isEmpty()) return nullptr;
    for (const auto& p : builtInProfiles()) if (p.name == name) return &p;
    static auto& kept = *new InstrumentProfile;
    for (auto& p : userProfiles()) if (p.name == name) { kept = std::move (p); return &kept; }
    return nullptr;
}

void setLaneNote (Act& act, int lane, int note)
{
    if (lane < 0 || lane >= (int) act.drum.lanes.size()) return;
    note = juce::jlimit (0, 127, note);
    auto& l = act.drum.lanes[(size_t) lane];
    const int was = l.midiNote;
    l.midiNote = note;
    if (was == note) return;
    // Another lane on the old note keeps its hits.
    for (const auto& other : act.drum.lanes) if (other.midiNote == was) return;
    auto& steps = act.mode == Mode::Drum ? act.steps : act.modeStash[(size_t) Mode::Drum];
    for (auto& s : steps) for (auto& n : s.notes) if (n.pitch == was) n.pitch = note;
}

namespace
{
    // The same kind of drum in the General MIDI map.
    int kindOf (int note)
    {
        switch (note)
        {
            case 35: case 36: return 1;
            case 38: case 40: return 2;
            case 42: case 44: return 3;
            case 46:          return 4;
            case 41: case 43: return 5;
            case 45: case 47: return 6;
            case 48: case 50: return 7;
            case 39:          return 8;
            case 49: case 57: return 9;
            case 51: case 59: return 10;
            case 37:          return 11;
            default:          return 0;
        }
    }
}

void applyProfile (Project& p, const InstrumentProfile& profile)
{
    p.instrument = profile.name;
    for (auto& a : p.acts)
    {
        if (profile.channel > 0) a.midiChannel = profile.channel;
        if (profile.slide >= 0)  a.slideStyle  = profile.slide;
        auto& lanes = a.drum.lanes;
        if (profile.drums.empty() || lanes.empty()) continue;

        std::vector<int> to (lanes.size(), -1);
        std::vector<bool> taken (profile.drums.size(), false);
        auto give = [&] (size_t lane, auto fits)
        {
            for (size_t d = 0; d < profile.drums.size() && to[lane] < 0; ++d)
                if (! taken[d] && fits (profile.drums[d])) { taken[d] = true; to[lane] = (int) d; }
        };
        // By kind of drum, when the instrument is laid out like General MIDI;
        // otherwise simply in order.
        const bool gm = std::any_of (profile.drums.begin(), profile.drums.end(), [] (const auto& d) { return kindOf (d.first) == 1; });
        for (size_t i = 0; gm && i < lanes.size(); ++i)
            give (i, [&] (const auto& d) { return d.first == lanes[i].midiNote; });
        for (size_t i = 0; gm && i < lanes.size(); ++i)
            give (i, [&] (const auto& d) { return kindOf (d.first) != 0 && kindOf (d.first) == kindOf (lanes[i].midiNote); });
        for (size_t i = 0; i < lanes.size(); ++i)
            give (i, [] (const auto&) { return true; });

        // All at once, so that two lanes can swap notes.
        auto move = [&] (std::array<GridStep, 64>& steps)
        {
            for (auto& s : steps) for (auto& n : s.notes)
                for (size_t i = 0; i < lanes.size(); ++i)
                    if (to[i] >= 0 && lanes[i].midiNote == n.pitch) { n.pitch = profile.drums[(size_t) to[i]].first; break; }
        };
        move (a.mode == Mode::Drum ? a.steps : a.modeStash[(size_t) Mode::Drum]);
        for (size_t i = 0; i < lanes.size(); ++i)
            if (to[i] >= 0)
            {
                lanes[i].midiNote = profile.drums[(size_t) to[i]].first;
                lanes[i].name     = profile.drums[(size_t) to[i]].second;
            }
    }
}

} // namespace gridtheory
