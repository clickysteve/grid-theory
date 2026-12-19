// PatternHelpers.h
//
// Note-entry helpers and transformations. Mutate an Act in place.
//
// GENERATORS (Euclidean, randomise, presets) and mutateGrid's pitch moves
// stay in the Act's scale and key. transposeGrid and invertGrid deliberately
// do NOT: they are chromatic by design and will produce off-scale pitches.
// The grid copes with that because paint AND hit-test both map pitch to row
// through the snapping rowForPitch, so an off-scale note stays clickable,
// erasable and draggable on the row it renders on. See
// ActGridComponent::findCoveringNote.
//
// Every one of these is reached from the editor's rail GEN button
// (GridTheoryEditor::showPatternToolsMenu). That call site runs them on a
// COPY of the Act, outside the state lock, and moves the result back in
// under the lock: several of them allocate, and the audio thread spins on
// that same lock. Keep it that way.
//
// The pitched generators are NOT valid in Drum or legacy Chord mode (they
// write scale pitches, which those modes resolve differently); the menu
// gates them by mode rather than these functions doing it themselves.

#pragma once

#include "GridTheoryTypes.h"

namespace gridtheory
{

// Euclidean distribution: places `pulses` notes across `steps` steps (pass
// act.length for the active pattern) as evenly as possible, optionally
// rotated. Each pulse becomes a note on the scale root in octave 4.
void applyEuclidean (Act& act, int pulses, int steps = 16, int rotation = 0);

// Per-lane Euclidean for Drum mode: distributes `pulses` hits of the given
// lane's MIDI note across that lane's own loop length (the Act length unless
// the lane is polymetric), leaving every OTHER lane's notes untouched.
// Rotation shifts the pattern right.
void applyEuclideanLane (Act& act, int laneMidiNote, int pulses, int rotation = 0);

// Mutate: bounded random tweaks that keep the pattern recognisable —
// velocity wobble, occasional pitch moves by one scale row, occasional
// note nudges to an adjacent empty step, rare add/remove. amount 0..1
// scales how much changes per pass. Call repeatedly to "evolve".
void mutateGrid (Act& act, float amount, juce::Random& rng);

// Humanize: bakes performance feel INTO the data (visible + undoable).
// velAmount wobbles velocities (0..1 = up to +/-20%); timeAmount writes
// per-step timingNudge offsets (0..1 = up to +/-0.18 step). Pass 0 to
// leave that dimension untouched.
void humanizeGrid (Act& act, float timeAmount, float velAmount, juce::Random& rng);

// Clears all per-step timingNudge offsets (undoes baked timing humanise).
void clearTimingNudge (Act& act);

// Fills empty steps with random in-scale notes (~50% density).
void applyRandomiseInScale (Act& act);

// The three presets below stamp a 16-step figure and TILE it every bar
// across the active length, clearing only 0..length-1. The inactive tail is
// preserved, matching reverseGrid/rotateGrid.
//
// Four-on-the-floor kick pattern: root note on steps 1, 5, 9, 13 of each bar.
void applyFourOnTheFloor (Act& act);

// Offbeat eighths: root note on steps 3, 7, 11, 15 of each bar.
void applyOffbeatEighths (Act& act);

// Rock backbeat: root on 1 & 9, snare-register note on 5 & 13, per bar.
void applyBackbeat (Act& act);

// Horizontal reverse — step 0 swaps with 15, 1 with 14, etc. In a Drum Act
// with polymetric lanes, each such lane's hits reverse within its own loop.
void reverseGrid (Act& act);

// Vertical mirror — flip each note's pitch around middle row (C4 by default).
void invertGrid (Act& act);

// Transpose every note by N semitones (clamped to 0..127).
void transposeGrid (Act& act, int semitones);

// Rotate the step array by `delta` positions with wrap. Positive shifts right
// (step i -> step (i+delta) % 16); negative shifts left. Full GridStep is
// moved — notes, trig, ratchet, muted flag, everything rotates together.
// Polymetric drum lanes rotate their hits by the same delta within their own
// loop length (column data still rotates over the Act length).
void rotateGrid (Act& act, int delta);

} // namespace gridtheory
