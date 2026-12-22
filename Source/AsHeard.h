// AsHeard.h
//
// Renders an Act, Block or the Song by running the real Sequencer offline, so
// the file holds what you would hear: step conditions, chance, LFOs, build-ups
// and host automation included. MidiExport.h writes the pattern as drawn.
// Locked chance gives the same take every time; free chance rolls a new one.

#pragma once

#include "MidiTake.h"

namespace gridtheory
{

struct AsHeard
{
    enum Scope { Act, Block, Song };
    Scope   scope  = Act;
    int     index  = 0;                  // which Act or Block
    int     passes = 4;                  // times round (the Song plays once)
    double  bpm    = 120.0;
    BarGrid bars;
    bool    fill   = false;              // the Fill switch
    LiveMods mods;                       // host automation, as it stands now
    std::vector<int> heldKeys;           // keys feeding an Arp Act
};

Take renderAsHeard (const Project&, const AsHeard&);

} // namespace gridtheory
