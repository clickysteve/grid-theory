// AsHeard.cpp

#include "AsHeard.h"
#include "Sequencer.h"
#include "Develop.h"
#include "BlockWalk.h"

namespace gridtheory
{

namespace
{
    struct OfflinePlayHead : juce::AudioPlayHead
    {
        double ppq = 0.0, bpm = 120.0;
        BarGrid bars;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setIsPlaying (true);
            p.setBpm (bpm);
            p.setPpqPosition (ppq);
            p.setTimeSignature (TimeSignature { bars.num, bars.den });
            p.setPpqPositionOfLastBarStart (std::floor (ppq / bars.barPpq + 1.0e-9) * bars.barPpq);
            return p;
        }
    };

    // 40 samples to a MIDI tick at any tempo, so times come out exact.
    constexpr int    kSamplesPerQuarter = 960 * 40;
    constexpr int    kBlock = 1920;
    constexpr double kLongest = 4096.0;  // quarters
}

Take renderAsHeard (const Project& source, const AsHeard& how)
{
    auto p = std::make_unique<Project> (source);
    clearRuntime (*p);
    p->clockSource           = Project::ClockSource::HostSync;
    p->noteInput             = Project::NoteInput::Ignore;
    p->songModeEnabled       = how.scope == AsHeard::Song;
    p->blockSequencerEnabled = how.scope != AsHeard::Act;
    for (auto& b : p->blocks) b.freeze = false;

    OfflinePlayHead ph;
    ph.bpm  = juce::jlimit (20.0, 999.0, how.bpm);
    ph.bars = barGridFor (how.bars.num, how.bars.den);

    const int index = juce::jlimit (0, 15, how.index);
    double length = kLongest;
    if (how.scope == AsHeard::Act)
    {
        const auto& a = p->acts[(size_t) index];
        const auto  t = stepTimes (a, actLength (a));
        length = (t.any ? t.total : actLength (a)) * 4.0 / juce::jmax (1, a.seqRateDivision) * juce::jmax (1, how.passes);
    }
    else if (how.scope == AsHeard::Block)
    {
        const auto& b = p->blocks[(size_t) index];
        length = blockPassArrivals (b, index) * blockCellPpq (b, ph.bars.barPpq) * juce::jmax (1, how.passes);
    }
    length = juce::jmin (length, kLongest);

    auto seq = std::make_unique<Sequencer> (*p);
    seq->setSongModeEnabled (p->songModeEnabled);
    seq->setEditorFocusAct (index);
    seq->setCurrentBlockIndex (how.scope == AsHeard::Block ? index : 0);
    seq->setFillActive (how.fill);
    auto mods = how.mods;
    mods.act = -1;
    seq->setLiveMods (mods);
    seq->prepareToPlay (ph.bpm / 60.0 * kSamplesPerQuarter);

    juce::MidiBuffer in, out;
    const int inCh = juce::jlimit (1, 16, juce::jmax (1, p->arpInputChannel));
    for (int k : how.heldKeys)
        in.addEvent (juce::MidiMessage::noteOn (inCh, juce::jlimit (0, 127, k), (juce::uint8) 100), 0);

    Take raw;
    raw.bpm = ph.bpm;
    raw.bars = ph.bars;
    for (juce::int64 at = 0; ph.ppq < length; at += kBlock)
    {
        ph.ppq = (double) at / kSamplesPerQuarter;
        out.clear();
        seq->processBlock (out, kBlock, &ph, 0.0, false, in, nullptr);
        in.clear();
        for (const auto meta : out)
            if (meta.numBytes >= 2 && meta.numBytes <= 3 && meta.data[0] < 0xf0)
                raw.events.push_back ({ (double) (at + meta.samplePosition) / kSamplesPerQuarter, meta.data[0], meta.data[1],
                                        meta.numBytes > 2 ? meta.data[2] : (juce::uint8) 0, (juce::uint8) meta.numBytes });
        if (how.scope == AsHeard::Song && seq->getSongPassEnd() >= 0.0) length = juce::jmin (length, seq->getSongPassEnd());
    }
    return cutTake (raw, 0.0, length);
}

} // namespace gridtheory
