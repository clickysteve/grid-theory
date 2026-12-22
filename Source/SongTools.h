// SongTools.h
//
// Two ways to get a Song without filling in cells: GROW one out of a single
// Block, and turn what was PERFORMED into one. Both write ordinary Song cells
// (bars, locks and the energy line), so everything can be changed afterwards.
// Work on a copy of the Project, outside the lock.

#pragma once

#include "Sequencer.h"

namespace gridtheory
{

constexpr int kNumSongShapes = 4;
extern const char* const kSongShapeNames[kNumSongShapes];

// Fills the Song from one Block: sections that leave drums out, thin out or
// fill up, and an energy line to match. About `bars` long, in whole rounds of
// the Block. A Block with nothing in it gets `openAct`. Returns the length in
// bars.
int growSong (Project& p, int block, int openAct, int shape, int bars, juce::uint32 seed, double barPpq);

// The bars played become Song cells, equal bars in a row one cell. Each Act
// gets a one-cell Block (one that is there already, or an empty one).
// Returns how many bars went in: fewer than `count` when the Song or the
// Blocks ran out.
int songFromBars (Project& p, const Sequencer::PlayedBar* bars, int count);

} // namespace gridtheory
