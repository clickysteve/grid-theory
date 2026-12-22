// MidiImport.h
//
// Turns a Take (a dropped .mid file, or the last bars played) into the steps
// of an Act so that it sounds the same: timing off the grid becomes a nudge,
// lengths become note length and gate, an even roll becomes a ratchet, and
// controllers become CC lanes. Pure functions, no locks, no UI.

#pragma once

#include "MidiTake.h"

namespace gridtheory
{

struct ImportPlan
{
    Mode mode        = Mode::Poly;
    int  rate        = 16;               // the Act's step rate
    int  steps       = 16;               // in the whole take
    int  stepsPerAct = 64;               // whole bars, 64 at most
    int  bars        = 1;
    int  acts() const        { return juce::jmax (1, (steps + stepsPerAct - 1) / stepsPerAct); }
    int  barsPerAct() const  { return juce::jmax (1, bars * stepsPerAct / juce::jmax (1, steps)); }
};

// Works out how to lay the take out. The target's own step rate and mode win
// when they fit; one-note Acts turn into Poly for chords.
ImportPlan planImport (const Take&, const Act& target);

struct ImportResult { int notes = 0, leftOut = 0; };

// Writes part `part` (0 = the first Act's worth) into `act`, replacing its
// pattern. The mode it had keeps its notes in the stash. What would change how
// the notes sound (swing, loops, canon voices, note order) is reset; LFOs stay.
ImportResult importTake (Act& act, const Take&, const ImportPlan&, int part);

} // namespace gridtheory
