// Forecast.cpp

#include "Forecast.h"
#include "Sequencer.h"
#include "Develop.h"

namespace gridtheory
{

namespace
{
    struct AheadPlayHead : juce::AudioPlayHead
    {
        double ppq = 0.0, bpm = 120.0;
        BarGrid bars;
        bool   looping = false;
        double loopFrom = 0.0, loopTo = 0.0;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setIsPlaying (true);
            p.setBpm (bpm);
            p.setPpqPosition (ppq);
            p.setTimeSignature (TimeSignature { bars.num, bars.den });
            p.setPpqPositionOfLastBarStart (bars.anchorPpq + std::floor ((ppq - bars.anchorPpq) / bars.barPpq + 1.0e-9) * bars.barPpq);
            p.setIsLooping (looping);
            if (looping) p.setLoopPoints (LoopPoints { loopFrom, loopTo });
            return p;
        }
    };
}

Forecast::Forecast()
    : copy (std::make_unique<Project>()), seq (std::make_unique<Sequencer> (*copy))
{
    list.reserve (512);
}

Forecast::~Forecast() = default;

void Forecast::run (const Sequencer& live, const Project& project, StateLockType& lock, int actIndex, double steps)
{
    list.clear();
    actIndex = juce::jlimit (0, 15, actIndex);

    ForecastWatch watch;
    watch.events.reserve (512);
    AheadPlayHead ph;
    constexpr int kBlock = 1024;
    double sampleRate = 44100.0;

    // A plain run from the top; adopt() below replaces its state.
    seq->prepareToPlay (sampleRate);
    seq->reset();
    seq->setEditorFocusAct (actIndex);
    seq->setCurrentBlockIndex (0);
    const auto held = live.getHeldChordSnapshot();
    {
        ScopedStateLock sl (lock);
        copy->acts[(size_t) actIndex] = project.acts[(size_t) actIndex];
        const int track = juce::jlimit (-1, 15, project.chordTrackAct);
        if (track >= 0 && track != actIndex) copy->acts[(size_t) track] = project.acts[(size_t) track];
        copy->chordTrackAct     = project.chordTrackAct;
        copy->loopRestartsTrigs = project.loopRestartsTrigs;
        copy->scenes            = project.scenes;
        copy->polyphonyCap      = project.polyphonyCap;
        copy->arpInputChannel   = project.arpInputChannel;
        liveRun = live.isPlaying() && live.getActiveActIndex() == actIndex;
        if (liveRun)
        {
            const auto at = seq->adopt (live);
            ph.ppq = at.ppq; ph.bpm = at.bpm; ph.bars = at.bars;
            ph.looping = at.looping; ph.loopFrom = at.loopFrom; ph.loopTo = at.loopTo;
            sampleRate = at.sampleRate;
            start = at.actSteps;
        }
        else
        {
            ph.bpm  = live.getLastKnownBpm();
            ph.bars = barGridFor (live.getTimeSigNumerator(), live.getTimeSigDenominator());
            start = 0.0;
        }
    }
    copy->clockSource           = Project::ClockSource::HostSync;
    copy->noteInput             = Project::NoteInput::Ignore;
    copy->songModeEnabled       = false;
    copy->blockSequencerEnabled = false;
    seq->setSongModeEnabled (false);
    seq->setHeldChord (held);
    if (! liveRun) clearRuntime (*copy);

    auto& act = copy->acts[(size_t) actIndex];
    const double stepPpq    = 4.0 / juce::jmax (1, act.seqRateDivision);
    const double perQuarter = sampleRate * 60.0 / juce::jmax (1.0, ph.bpm);
    const double perStep    = perQuarter * stepPpq;
    end = start + steps;

    // A little more than asked: swing and nudges start notes early.
    const int64_t first = seq->getSampleClock();
    const int64_t need  = (int64_t) std::ceil ((steps + 1.0) * perStep);
    juce::MidiBuffer in, out;
    seq->setWatch (&watch);
    for (int64_t done = 0; done < need; done += kBlock)
    {
        out.clear();
        seq->processBlock (out, kBlock, &ph, 0.0, false, in, nullptr);
        ph.ppq += kBlock / perQuarter;
        if (ph.looping && ph.ppq >= ph.loopTo && ph.ppq - kBlock / perQuarter < ph.loopTo)
            ph.ppq = ph.loopFrom + (ph.ppq - ph.loopTo);
    }
    seq->setWatch (nullptr);

    for (const auto& e : watch.events)
        list.push_back ({ start + (double) (e.at - first) / perStep, (float) (e.hold / perStep), e.velocity,
                          e.step, e.written, e.shown, e.repeat, e.repeats, e.plays });
    std::stable_sort (list.begin(), list.end(), [] (const ForecastNote& a, const ForecastNote& b) { return a.at < b.at; });
}

} // namespace gridtheory
