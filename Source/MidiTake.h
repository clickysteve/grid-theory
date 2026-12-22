// MidiTake.h
//
// A stretch of MIDI with its bars: what Grid Theory just played (PlayedLog),
// what it would play (AsHeard.h), or a file somebody dropped on the grid.
// All three turn into the same Take, so all three can become a .mid file or
// the steps of an Act (MidiImport.h).

#pragma once

#include "SeqHelpers.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

namespace gridtheory
{

struct TimedEvent
{
    double ppq = 0.0;
    juce::uint8 status = 0, d1 = 0, d2 = 0, size = 3;
};

struct TimedNote
{
    double on = 0.0, off = 0.0;
    int    channel = 1, pitch = 60;
    float  velocity = 0.8f;
};

struct Take
{
    std::vector<TimedEvent> events;      // in time order, ppq 0 = the start
    double  length = 0.0;                // quarter notes
    double  bpm = 120.0;
    BarGrid bars;

    bool hasNotes() const;
};

// Notes of a take. One still sounding at the end stops there; the same key
// struck again ends the note before it.
std::vector<TimedNote> notesOf (const Take&);

// The part of a take between two times. A note that started just before (an
// early downbeat) moves to the start; the last controller, bend and program
// values from before it are sent at the start.
Take cutTake (const Take&, double from, double to);

juce::MidiFile takeToMidiFile (const Take&, const juce::String& name);

// False when the file is not MIDI or holds no notes. Leading empty bars go,
// and the length is rounded up to whole bars. `hostBars` counts when the file
// says nothing about its time signature.
bool takeFromMidiFile (const juce::File&, const BarGrid& hostBars, Take& out);

// ---------------------------------------------------------------------------
// The last things Grid Theory played. Written on the audio thread, read by
// the editor, both under the processor's state lock. A ring: it never grows,
// the oldest events go first. Only what the sequencer itself plays goes in,
// not notes passed through or tried out on the grid.
class PlayedLog
{
public:
    PlayedLog() : ring ((size_t) kSize) {}

    // Playback starts here (or jumped here). phase = quarters into the bar.
    void begin (double phase, const BarGrid&, double bpm);
    void add (const juce::MidiBuffer&, double quartersPerSample);
    // End of a buffer. hostPhase = where in the bar the host says the buffer
    // STARTED; small drift against our own count is corrected.
    void advance (double quarters, double bpm);
    void correct (double hostPhase);
    void stop() { playing = false; }

    double barLength() const { return takes[(size_t) current].bars.barPpq; }

    // Room for everything the ring can hold; reserve it before taking the lock.
    static constexpr int kSize = 32768;
    // Whole bars there are to have (0 = nothing yet).
    int barsHeld() const;
    // The last `bars` bars, or as many as there are. `out.events` must have
    // been reserved. Times are still those of the log: call finish() next,
    // outside the lock.
    struct Raw { Take take; double from = 0.0, to = 0.0; };
    bool copyLast (int bars, Raw& out) const;
    static Take finish (Raw&& raw) { return cutTake (raw.take, raw.from, raw.to); }

private:
    struct Run { juce::uint64 first = 0, last = 0; double start = 0.0, end = 0.0, bpm = 120.0; BarGrid bars; };
    static constexpr int kRuns = 8;
    bool range (const Run&, bool live, int bars, double& from, double& to) const;
    const Run* pick() const;

    std::vector<TimedEvent> ring;
    juce::uint64 written = 0;
    std::array<Run, kRuns> takes {};
    int    current = 0;
    bool   playing = false;
    double clock = 0.0;
};

} // namespace gridtheory
