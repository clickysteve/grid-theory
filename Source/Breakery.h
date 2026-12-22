// Breakery.h
//
// BREAKERY: The Breakery's break generator (https://github.com/clickysteve/the-breakery,
// MIT licence) running inside Grid Theory's Drum mode, as one more choice in
// the GEN panel beside BEAT. It composes a drum performance the way The
// Breakery's GROOVE engine does, on MIDI lanes instead of samples:
//
//   1. FOUNDATION  backbeat (possibly displaced), extra snares with
//                  complexity, kicks chosen by generate-and-test against a
//                  target syncopation (Longuet-Higgins & Lee), kick pairs,
//                  and HARDCORE's four-on-the-floor layer.
//   2. SUPPORT     a timekeeper (hat or ride, eighths or sixteenths) with ONE
//                  accent cycle per break, open-hat lifts, ghost FIGURES
//                  around the backbeats (anticipation, rebound, pickup,
//                  rolling), 32nd drags, and percussion into the gaps.
//   3. PHRASE      bars derived from that groove cell, never regenerated:
//                  A (groove), A2 (answer), B (development, chops in the UK
//                  breakbeat recipes), T (turnaround with a fill of one of
//                  six kinds: run, displace, drop, stutter, chop, roll).
//   4. TOMS        tom fills re-voice the snare run or play their own figure.
//   5. DYNAMICS    velocity from each hit's role and accent cycle, with a
//                  small correlated drift (programmed recipes stay exact).
//
// What it does NOT do, so it never takes over the Act: it writes only the
// LAYERS that are switched on (kick, snare, cymbals, toms, percussion) and
// only to lanes the kit already has; it never changes the Act's length,
// swing, rate, lanes or any lane it does not own. 32nd-note rolls and drags
// become a ratchet only on a step where nothing else plays (a ratchet is per
// step, so on a shared step it would retrigger the other drums too); on a
// shared step the extra strokes are dropped. Swing and microtiming are left to
// the Act's own swing and the Humanize tool.

#pragma once

#include "GridTheoryTypes.h"
#include <vector>

namespace gridtheory
{

// Layers (GenSettings::brkLayers).
enum BreakeryLayer
{
    kBrkKick    = 1 << 0,
    kBrkSnare   = 1 << 1,   // backbeats, ghosts, fills, rolls
    kBrkCymbals = 1 << 2,   // closed and open hat, ride, crash
    kBrkToms    = 1 << 3,
    kBrkPerc    = 1 << 4,
    kBrkAll     = 0x1F
};

int         numBreakeryRecipes();
const char* breakeryRecipeName (int index);
const char* breakeryRecipeBlurb (int index);

// A recipe sets every control to its defaults (as picking a recipe does in
// The Breakery). Leaves the seed and the layers alone.
void applyBreakeryRecipeDefaults (GenSettings& g, int recipeIndex);

void generateBreakery (Act& act, const GenSettings& g);

// --- exposed for tests -------------------------------------------------------

enum class BrkCat { Kick, Snare, Ghost, Hat, Open, Ride, Crash, Perc, HTom, MTom, LTom };

struct BreakHit
{
    BrkCat cat   = BrkCat::Kick;
    int    bar   = 0;
    int    step  = 0;       // sixteenth in the bar, 0..15
    int    sub   = 0;       // ticks after the step, 0..11 (6 = a 32nd)
    float  level = 0.8f;    // nominal dynamic 0..1
    int    role  = 0;       // BrkRole (Breakery.cpp)
    float  vel   = 0.8f;    // performed velocity 0..1
};

// The performed phrase for `bars` bars (1..4), before it is mapped to lanes.
std::vector<BreakHit> breakeryPhrase (const GenSettings& g, int bars);

// The bar roles of a phrase (A, A2, B, T as 0..3), for tests.
std::vector<int> breakeryPlan (int recipeIndex, int bars);

} // namespace gridtheory
