// ScaleNames.h
//
// What scales are called: the built-in ones, a longer list of known scales
// that are only sets of notes, and the ones you make yourself. Yours are kept
// per machine (scales.txt in the app-data folder); a session stores the notes,
// so it opens anywhere.

#pragma once

#include "ScaleUtil.h"

namespace gridtheory
{

struct NamedScale { Scale scale; juce::String name; };

const std::vector<NamedScale>& builtInScales();   // the 13 in the main menu, in its order
const std::vector<NamedScale>& moreScales();
std::vector<NamedScale> userScales();             // message thread

// "Own scale" for a set of notes nobody has named.
juce::String scaleName (Scale);

void saveUserScale (Scale, const juce::String& name);
void removeUserScale (Scale);

// C C# D ..
const char* keyName (int pc);

} // namespace gridtheory
