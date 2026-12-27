// Forecast.h
//
// What the open Act is about to play. The real Sequencer runs ahead offline,
// from a copy of where the live one is (its chance rolls included), so what it
// says will play does play, and new playback features are in it for free.
// Message thread only.

#pragma once

#include "GridTheoryTypes.h"
#include <memory>
#include <vector>

namespace gridtheory
{

class Sequencer;

struct ForecastNote
{
    double at = 0.0;            // when it starts, in Act steps on the live playhead's scale
    float  hold = 1.0f;         // Act steps
    float  velocity = 0.8f;
    int    step = 0;            // the grid step it is written on
    int    written = 60;        // the pitch written there
    int    shown = 60;          // the pitch heard, before the Act's octave and the like
    int    repeat = 0, repeats = 1;
    bool   plays = true;        // false: its condition, chance or a mute keeps it silent
};

// What the Sequencer notes down while a Forecast runs it: times in samples.
struct ForecastWatch
{
    struct Event { int64_t at; double hold; float velocity; int step, written, shown, repeat, repeats; bool plays; };
    std::vector<Event> events;
};

class Forecast
{
public:
    Forecast();
    ~Forecast();

    // Looks `steps` Act steps ahead from where `live` is; from the start when
    // it is not playing. Takes the state lock itself.
    void run (const Sequencer& live, const Project& project, StateLockType& lock, int actIndex, double steps);

    const std::vector<ForecastNote>& notes() const { return list; }
    double from() const { return start; }       // Act steps
    double until() const { return end; }
    bool   isLive() const { return liveRun; }   // false: from the start, stopped

private:
    std::unique_ptr<Project>   copy;
    std::unique_ptr<Sequencer> seq;
    std::vector<ForecastNote>  list;
    double start = 0.0, end = 0.0;
    bool   liveRun = false;

    JUCE_DECLARE_NON_COPYABLE (Forecast)
};

} // namespace gridtheory
