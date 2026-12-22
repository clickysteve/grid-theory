// MidiTake.cpp

#include "MidiTake.h"
#include "MidiExport.h"
#include <map>

namespace gridtheory
{

namespace
{
    // Rounding slack around bar lines, and how early a downbeat may be.
    constexpr double kEdge = 0.005, kEarly = 0.06;

    bool isOn  (const TimedEvent& e) { return (e.status & 0xf0) == 0x90 && e.d2 > 0; }
    bool isOff (const TimedEvent& e) { return (e.status & 0xf0) == 0x80 || ((e.status & 0xf0) == 0x90 && e.d2 == 0); }
    bool isAllOff (const TimedEvent& e) { return (e.status & 0xf0) == 0xb0 && (e.d1 == 120 || e.d1 >= 123); }

    bool pack (const juce::uint8* d, int n, double ppq, TimedEvent& e)
    {
        if (n < 2 || n > 3 || d[0] < 0x80 || d[0] >= 0xf0) return false;
        e = { ppq, d[0], d[1], n > 2 ? d[2] : (juce::uint8) 0, (juce::uint8) n };
        return true;
    }
}

bool Take::hasNotes() const
{
    for (const auto& e : events) if (isOn (e)) return true;
    return false;
}

std::vector<TimedNote> notesOf (const Take& take)
{
    std::vector<TimedNote> notes;
    std::map<int, size_t> open;                  // channel * 128 + pitch -> note
    for (const auto& e : take.events)
    {
        const int ch = (e.status & 0x0f) + 1, key = ch * 128 + e.d1;
        if (isAllOff (e))
        {
            for (auto it = open.begin(); it != open.end();)
                if (it->first / 128 == ch) { notes[it->second].off = e.ppq; it = open.erase (it); }
                else ++it;
        }
        else if (isOn (e) || isOff (e))
        {
            if (auto it = open.find (key); it != open.end())
            {
                notes[it->second].off = e.ppq;
                open.erase (it);
            }
            if (isOn (e))
            {
                open[key] = notes.size();
                notes.push_back ({ e.ppq, take.length, ch, e.d1, (float) e.d2 / 127.0f });
            }
        }
    }
    notes.erase (std::remove_if (notes.begin(), notes.end(), [] (const TimedNote& n) { return n.off <= n.on; }), notes.end());
    return notes;
}

Take cutTake (const Take& in, double from, double to)
{
    Take out;
    out.bpm = in.bpm; out.bars = in.bars;
    out.length = juce::jmax (0.0, to - from);

    // Notes go in as pairs, so nothing is left hanging at either end.
    Take whole;
    whole.events = in.events;
    whole.length = to;
    std::map<int, TimedEvent> before;            // status and controller -> last value
    for (const auto& e : in.events)
    {
        if (isOn (e) || isOff (e) || isAllOff (e)) continue;
        if (e.ppq >= to - kEdge) break;
        auto at = e;
        at.ppq = e.ppq - from;
        if (e.ppq >= from) { out.events.push_back (at); continue; }
        at.ppq = 0.0;
        before[e.status * 128 + ((e.status & 0xf0) == 0xb0 || (e.status & 0xf0) == 0xa0 ? e.d1 : 0)] = at;
    }
    std::vector<TimedEvent> first;
    for (const auto& b : before) first.push_back (b.second);
    out.events.insert (out.events.begin(), first.begin(), first.end());

    for (const auto& n : notesOf (whole))
    {
        if (n.on < from - kEarly || n.on >= to - kEdge || n.off <= from + kEdge) continue;
        const auto ch = (juce::uint8) (n.channel - 1);
        out.events.push_back ({ juce::jmax (0.0, n.on - from), (juce::uint8) (0x90 | ch), (juce::uint8) n.pitch,
                                (juce::uint8) juce::jlimit (1, 127, juce::roundToInt (n.velocity * 127.0f)), 3 });
        out.events.push_back ({ juce::jmin (out.length, n.off - from), (juce::uint8) (0x80 | ch), (juce::uint8) n.pitch, 0, 3 });
    }
    // At one moment: note ends, then controllers, then new notes.
    auto rank = [] (const TimedEvent& e) { return isOff (e) ? 0 : isOn (e) ? 2 : 1; };
    std::stable_sort (out.events.begin(), out.events.end(), [&] (const TimedEvent& a, const TimedEvent& b)
                      { return a.ppq != b.ppq ? a.ppq < b.ppq : rank (a) < rank (b); });
    return out;
}

juce::MidiFile takeToMidiFile (const Take& take, const juce::String& name)
{
    constexpr double ticks = midiexport::kTicksPerQuarter;
    juce::MidiMessageSequence meta, seq;
    meta.addEvent (juce::MidiMessage::textMetaEvent (3, name), 0.0);
    meta.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / juce::jmax (1.0, take.bpm))), 0.0);
    meta.addEvent (juce::MidiMessage::timeSignatureMetaEvent (take.bars.num, take.bars.den), 0.0);
    for (const auto& e : take.events)
    {
        const juce::uint8 d[3] { e.status, e.d1, e.d2 };
        // Whole ticks here: the file rounds each one down otherwise.
        seq.addEvent (juce::MidiMessage (d, e.size, std::round (e.ppq * ticks)));
    }
    // Says how long the region is, silence at the end included.
    seq.addEvent (juce::MidiMessage::endOfTrack(), std::round (take.length * ticks));
    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (midiexport::kTicksPerQuarter);
    mf.addTrack (meta);
    mf.addTrack (seq);
    return mf;
}

bool takeFromMidiFile (const juce::File& file, const BarGrid& hostBars, Take& out)
{
    if (! file.existsAsFile() || file.getSize() > 8 * 1024 * 1024) return false;
    juce::FileInputStream in (file);
    juce::MidiFile mf;
    if (! in.openedOk() || ! mf.readFrom (in)) return false;

    double perQuarter = mf.getTimeFormat();
    if (perQuarter <= 0) { mf.convertTimestampTicksToSeconds(); perQuarter = 0.5; }   // film time: call it 120 BPM

    Take whole;
    whole.bars = barGridFor (hostBars.num, hostBars.den);
    double end = 0.0, firstSig = 1.0e9;
    for (int t = 0; t < mf.getNumTracks(); ++t)
        for (const auto* ev : *mf.getTrack (t))
        {
            const auto& m = ev->message;
            const double ppq = m.getTimeStamp() / perQuarter;
            TimedEvent e;
            if (m.isTempoMetaEvent() && ppq < 1.0e-6 && m.getTempoSecondsPerQuarterNote() > 0.0)
                whole.bpm = 60.0 / m.getTempoSecondsPerQuarterNote();
            else if (m.isTimeSignatureMetaEvent() && ppq < firstSig)
            {
                int num = 4, den = 4;
                m.getTimeSignatureInfo (num, den);
                whole.bars = barGridFor (num, den);
                firstSig = ppq;
            }
            else if (m.isEndOfTrackMetaEvent()) end = juce::jmax (end, ppq);
            else if (! m.isMetaEvent() && ! m.isSysEx() && pack (m.getRawData(), m.getRawDataSize(), ppq, e))
                whole.events.push_back (e);
        }
    // Ends before starts, so a repeated key in another track closes properly.
    std::stable_sort (whole.events.begin(), whole.events.end(), [] (const TimedEvent& a, const TimedEvent& b)
                      { return a.ppq != b.ppq ? a.ppq < b.ppq : isOff (a) && ! isOff (b); });

    whole.length = juce::jmax (end, whole.events.empty() ? 0.0 : whole.events.back().ppq);
    const auto notes = notesOf (whole);
    if (notes.empty()) return false;

    // From the bar of the first note to the end of the bar the last one
    // starts in; a tail that rings a little over the bar line adds no bar.
    const double bar = whole.bars.barPpq;
    double lastOn = 0.0, lastOff = 0.0;
    for (const auto& n : notes) { lastOn = juce::jmax (lastOn, n.on); lastOff = juce::jmax (lastOff, n.off); }
    const double from = std::floor ((notes.front().on + kEarly) / bar) * bar;
    const double upTo = juce::jmax (lastOn + 2.0 * kEdge, lastOff - 0.25, end - 0.25);
    out = cutTake (whole, from, juce::jmax (from + bar, std::ceil (upTo / bar - 1.0e-6) * bar));
    return out.hasNotes();
}

// ---------------------------------------------------------------------------

void PlayedLog::begin (double phase, const BarGrid& bars, double bpm)
{
    // An empty run is reused: scrubbing about must not push the good ones out.
    const auto& c = takes[(size_t) current];
    if (c.end > c.start) current = (current + 1) % kRuns;
    clock = juce::jmax (0.0, phase);
    takes[(size_t) current] = { written, written, clock, clock, bpm, bars };
    playing = true;
}

void PlayedLog::add (const juce::MidiBuffer& midi, double quartersPerSample)
{
    for (const auto meta : midi)
    {
        TimedEvent e;
        if (! pack (meta.data, meta.numBytes, clock + meta.samplePosition * quartersPerSample, e)) continue;
        ring[(size_t) (written++ % kSize)] = e;
    }
    takes[(size_t) current].last = written;
}

void PlayedLog::correct (double hostPhase)
{
    const double bar = barLength();
    const double d = std::remainder (hostPhase - clock, bar);
    if (std::abs (d) < 0.02) clock += d;
}

void PlayedLog::advance (double quarters, double bpm)
{
    clock += quarters;
    auto& t = takes[(size_t) current];
    t.end = juce::jmax (t.end, clock);
    t.bpm = bpm;
}

bool PlayedLog::range (const Run& t, bool live, int bars, double& from, double& to) const
{
    const double bar = t.bars.barPpq;
    if (t.end <= t.start || bar <= 0.0) return false;
    // Playing: up to the last bar line. Stopped: the bar it stopped in too,
    // unless it only just began.
    const double begin = std::floor (t.start / bar + 1.0e-6);
    double last = live ? std::floor (t.end / bar + 1.0e-6) : std::ceil ((t.end - 0.5) / bar);
    if (last <= begin) last = begin + 1.0;
    double first = juce::jmax (begin, last - (double) juce::jmax (1, bars));
    // Whole bars only from what the ring still holds.
    if (written - t.first > (juce::uint64) kSize)
        first = juce::jmax (first, std::ceil (ring[(size_t) (written % kSize)].ppq / bar));
    from = first * bar;
    to   = last * bar;
    return to > from;
}

const PlayedLog::Run* PlayedLog::pick() const
{
    // The latest run of at least a bar, else the latest with anything in it.
    const Run* any = nullptr;
    for (int i = 0; i < kRuns; ++i)
    {
        const auto& t = takes[(size_t) ((current + kRuns - i) % kRuns)];
        if (t.last == t.first || t.end <= t.start || written - t.last >= (juce::uint64) kSize) continue;
        if (t.end - t.start >= t.bars.barPpq - 0.5) return &t;
        if (any == nullptr) any = &t;
    }
    return any;
}

int PlayedLog::barsHeld() const
{
    const auto* t = pick();
    double from = 0, to = 0;
    if (t == nullptr || ! range (*t, playing && t == &takes[(size_t) current], 100000, from, to)) return 0;
    return juce::roundToInt ((to - from) / t->bars.barPpq);
}

bool PlayedLog::copyLast (int bars, Raw& out) const
{
    const auto* t = pick();
    if (t == nullptr || ! range (*t, playing && t == &takes[(size_t) current], bars, out.from, out.to)) return false;
    out.take.bpm = t->bpm;
    out.take.bars = t->bars;
    out.take.events.clear();
    const auto oldest = written > (juce::uint64) kSize ? written - (juce::uint64) kSize : 0;
    for (auto i = juce::jmax (oldest, t->first); i < t->last; ++i)
        out.take.events.push_back (ring[(size_t) (i % kSize)]);
    return true;
}

} // namespace gridtheory
