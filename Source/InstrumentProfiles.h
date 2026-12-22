// InstrumentProfiles.h
//
// What a synth or drum machine listens to: its channel, which note plays which
// drum, what its controllers are called, how it slides. Choosing one sets all
// of that in every Act and gives the CC lanes their names.
//
// RULE: a built-in profile only says what the maker's own document says. The
// sources are named in InstrumentProfiles.cpp; what they do not state is left
// out. Anything else is a text file of your own (see userFolder()).

#pragma once

#include "GridTheoryTypes.h"
#include <utility>
#include <vector>

namespace gridtheory
{

struct InstrumentProfile
{
    using Names = std::vector<std::pair<int, juce::String>>;
    juce::String name;
    int   channel = 0;            // 1..16, 0 = leave alone
    int   slide   = -1;           // SlideStyle, -1 = leave alone
    Names drums;                  // MIDI note, name
    Names ccs;                    // controller, name
};

const std::vector<InstrumentProfile>& builtInProfiles();
std::vector<InstrumentProfile> userProfiles();                     // message thread, reads the files
const InstrumentProfile* findProfile (const juce::String& name);   // built in or yours; valid until the next call
juce::File userProfileFolder();
// Makes the folder with one example in it when there is nothing there.
void prepareUserProfileFolder();

// name = / channel = / slides = bend or legato / drum 36 = Kick / cc 74 = Cutoff
InstrumentProfile parseProfile (const juce::String& text, const juce::String& fallbackName);

// Changes the Project to suit. Drum patterns keep their hits: each lane gets
// the note of the same kind of drum, or the next free one.
void applyProfile (Project& p, const InstrumentProfile& profile);

// Gives a lane another MIDI note and takes its hits along.
void setLaneNote (Act& act, int lane, int note);

} // namespace gridtheory
