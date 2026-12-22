// MidiImport.cpp

#include "MidiImport.h"
#include "ScaleUtil.h"
#include <map>

namespace gridtheory
{

namespace
{
    // Step rates to try, and how much each has to earn its place, in quarters
    // of average timing error. Plain 1/16 is free.
    struct Rate { int division; double cost; };
    constexpr Rate kRates[] { { 16, 0.0 }, { 8, 0.010 }, { 24, 0.012 }, { 32, 0.014 },
                              { 12, 0.014 }, { 48, 0.022 }, { 4, 0.018 }, { 6, 0.022 } };

    int stepOf (double on, int rate, int steps)
    {
        return juce::jlimit (0, steps - 1, (int) std::floor (on * rate / 4.0 + 0.5));
    }

    // Which step each note goes to, and whether it is part of a roll: every key
    // in the step struck the same number of times, evenly across it. That has
    // to be known first, since the second half of a roll is nearer to the next
    // step than to its own.
    struct Placed { int step = 0, repeats = 1; bool first = true; };
    std::vector<Placed> place (const std::vector<TimedNote>& notes, int rate, int steps)
    {
        std::vector<Placed> out (notes.size());
        const double len = 4.0 / rate;
        size_t i = 0;
        while (i < notes.size())
        {
            const int s = stepOf (notes[i].on, rate, steps);
            size_t used = 0;
            for (int k : { 8, 6, 4, 3, 2 })
            {
                const double gap = len / k;
                std::map<int, int> hits;             // pitch -> how many so far
                size_t j = i;
                bool even = true;
                for (; even && j < notes.size() && notes[j].on < notes[i].on + len - 0.5 * gap; ++j)
                {
                    int& h = hits[notes[j].pitch];
                    even = h < k && std::abs (notes[j].on - notes[i].on - h * gap) < 0.12 * gap;
                    ++h;
                }
                for (const auto& h : hits) even = even && h.second == k;
                if (! even) continue;
                std::map<int, bool> seen;
                for (size_t n = i; n < j; ++n)
                {
                    out[n] = { s, k, ! seen[notes[n].pitch] };
                    seen[notes[n].pitch] = true;
                }
                used = j - i;
                break;
            }
            if (used == 0) { out[i] = { s, 1, true }; used = 1; }
            i += used;
        }
        return out;
    }

    // Two notes sounding together, beyond the overlap of a slide.
    bool isPolyphonic (const std::vector<TimedNote>& notes, int rate, int steps)
    {
        const auto placed = place (notes, rate, steps);
        for (size_t i = 1; i < notes.size(); ++i)
        {
            const auto& a = notes[i - 1]; const auto& b = notes[i];
            if (a.pitch != b.pitch && placed[i - 1].step == placed[i].step) return true;
            for (size_t k = i; k-- > 0 && k + 8 > i;)
                if (notes[k].pitch != b.pitch && notes[k].off - b.on > 0.5 * juce::jmin (b.off - b.on, 4.0 / rate) + 0.01) return true;
        }
        return false;
    }

    bool fits (Scale s, int key, const std::array<double, 12>& weight)
    {
        const auto def = scaleDefinition (s);
        for (int pc = 0; pc < 12; ++pc)
        {
            if (weight[(size_t) pc] <= 0.0) continue;
            bool in = false;
            for (int i = 0; i < def.count; ++i) in = in || def.steps[i] == (pc - key + 12) % 12;
            if (! in) return false;
        }
        return true;
    }

    // Keep the Act's key and scale if every note is in it. Otherwise the
    // plainest scale that has them all, on the note that counts most.
    void chooseScale (Act& act, const std::vector<TimedNote>& notes)
    {
        std::array<double, 12> weight {};
        for (const auto& n : notes) weight[(size_t) (n.pitch % 12)] += juce::jmin (4.0, n.off - n.on) + 0.05;
        if (notes.empty() || fits (act.scale, act.key, weight)) return;
        const auto* lowest = &notes.front();
        for (const auto& n : notes) if (n.pitch < lowest->pitch) lowest = &n;
        auto tonic = weight;
        tonic[(size_t) (notes.front().pitch % 12)] *= 1.5;
        tonic[(size_t) (lowest->pitch % 12)]       *= 1.5;
        for (const auto group : { 0, 1 })
        {
            double best = 0.0;
            for (const auto s : group == 0 ? std::vector<Scale> { Scale::Major, Scale::NaturalMinor }
                                           : std::vector<Scale> { Scale::HarmonicMinor, Scale::Dorian, Scale::Mixolydian, Scale::MelodicMinor,
                                                                  Scale::Blues, Scale::Phrygian, Scale::Lydian, Scale::Locrian })
                for (int k = 0; k < 12; ++k)
                    if (tonic[(size_t) k] > best && fits (s, k, weight)) { best = tonic[(size_t) k]; act.scale = s; act.key = k; }
            if (best > 0.0) return;
        }
        act.scale = Scale::Chromatic;
    }

    juce::String drumName (int note)
    {
        const char* gm = juce::MidiMessage::getRhythmInstrumentName (note);
        return gm != nullptr ? juce::String (gm) : juce::MidiMessage::getMidiNoteName (note, true, true, 3);
    }

    void importControllers (Act& act, const Take& take, double from, double stepPpq, int steps)
    {
        std::map<int, int> count;
        for (const auto& e : take.events)
            if ((e.status & 0xf0) == 0xb0 && e.d1 < 120) ++count[e.d1];
        if (count.empty()) return;           // the file has none: leave the lanes be
        std::vector<std::pair<int, int>> order;
        for (const auto& c : count) order.push_back ({ -c.second, c.first });
        std::sort (order.begin(), order.end());
        for (int li = 0; li < kNumCcLanes; ++li)
        {
            auto& lane = act.ccLanes[(size_t) li];
            lane = CcLane();
            if (li >= (int) order.size()) continue;
            lane.cc = order[(size_t) li].second;
            int before = -1;
            for (const auto& e : take.events)
            {
                if ((e.status & 0xf0) != 0xb0 || e.d1 != lane.cc) continue;
                const int s = (int) std::floor ((e.ppq - from) / stepPpq + 0.5);
                if (s >= steps) break;
                if (s < 0) before = e.d2;
                else lane.values[(size_t) s] = e.d2;
            }
            if (lane.values[0] < 0 && before >= 0) lane.values[0] = (juce::int16) before;
        }
    }
}

ImportPlan planImport (const Take& take, const Act& target)
{
    ImportPlan plan;
    const auto notes = notesOf (take);
    const double bar = take.bars.barPpq;
    plan.bars = juce::jmax (1, juce::roundToInt (take.length / bar));

    double best = 1.0e9;
    for (const auto& r : kRates)
    {
        const double perBar = bar * r.division / 4.0;
        if (std::abs (perBar - std::round (perBar)) > 1.0e-6 || perBar > 64.0 || perBar < 1.0) continue;
        const int steps = plan.bars * juce::roundToInt (perBar);
        double err = r.division == target.seqRateDivision ? -0.008 : r.cost;
        std::map<int, int> hits;             // step * 128 + pitch
        const auto placed = place (notes, r.division, steps);
        for (size_t i = 0; i < notes.size(); ++i)
        {
            const auto& n = notes[i]; const auto& at = placed[i];
            if (! at.first) err += 0.04 / (double) notes.size();          // rolls are fine, but not for everything
            else
            {
                err += std::abs (n.on - at.step * 4.0 / r.division) / (double) notes.size();
                if (++hits[at.step * 128 + n.pitch] > 1) err += 0.08 / (double) notes.size();
            }
        }
        if (err < best) { best = err; plan.rate = r.division; }
    }
    const int perBar = juce::jmax (1, (int) std::ceil (bar * plan.rate / 4.0 - 1.0e-6));
    plan.steps       = plan.bars * perBar;
    plan.stepsPerAct = perBar >= 64 ? 64 : 64 / perBar * perBar;

    bool ch10 = ! notes.empty(), empty = true;
    for (const auto& n : notes) ch10 = ch10 && n.channel == 10;
    for (const auto& s : target.steps) empty = empty && s.notes.empty();
    if (target.mode == Mode::Drum || (ch10 && empty)) plan.mode = Mode::Drum;
    else plan.mode = target.mode == Mode::Mono && ! isPolyphonic (notes, plan.rate, plan.steps) ? Mode::Mono : Mode::Poly;
    return plan;
}

ImportResult importTake (Act& act, const Take& take, const ImportPlan& plan, int part)
{
    ImportResult result;
    const auto notes = notesOf (take);

    if (act.mode != plan.mode)
    {
        act.modeStash[(size_t) act.mode] = act.steps;
        act.mode = plan.mode;
    }
    for (auto& s : act.steps) s = GridStep();

    const int first = part * plan.stepsPerAct;
    const int count = juce::jlimit (1, 64, juce::jmin (plan.stepsPerAct, plan.steps - first));
    const double stepPpq = 4.0 / plan.rate;
    act.length          = count;
    act.pageCount       = juce::jlimit (1, 4, (count + 15) / 16);
    act.seqRateDivision = plan.rate;
    act.gridSplit       = 1;
    act.octaveTranspose = 0;
    act.microTiming     = 0.0f;
    act.velocityCurve   = VelocityCurve::Linear;
    act.velocityJitter  = 0.0f;
    act.transportMode   = TransportMode::Forward;
    act.loops           = ParamLoops();
    act.motion          = ActMotion();
    act.chordFollow     = 0;
    for (auto& v : act.canon) v = CanonVoice();

    const bool drum = plan.mode == Mode::Drum, mono = plan.mode == Mode::Mono;
    if (drum)
        for (auto& l : act.drum.lanes)
        {
            l.length = 0; l.rateNum = l.rateDen = 1; l.turn = 0; l.swing = -1.0f; l.velocityScale = 1.0f;
        }
    else
        chooseScale (act, notes);
    importControllers (act, take, first * stepPpq, stepPpq, count);

    const auto placed = place (notes, plan.rate, plan.steps);
    for (int s = 0; s < count; ++s)
    {
        std::vector<TimedNote> here;
        int k = 1;
        bool mixed = false;
        for (size_t i = 0; i < notes.size(); ++i)
        {
            if (placed[i].step != first + s) continue;
            ++result.notes;
            mixed = mixed || (! here.empty() && placed[i].repeats != k);
            k = juce::jmax (k, placed[i].repeats);
            if (placed[i].first) here.push_back (notes[i]);
            else if (placed[i].repeats != k) ++result.leftOut;
        }
        if (here.empty()) continue;
        auto& step = act.steps[(size_t) s];
        const double at = (first + s) * stepPpq;

        // A stray note rounded into the same step cannot repeat with it: the
        // roll gives way.
        const bool roll = k > 1 && ! mixed;
        if (roll) step.ratchetCount = k;
        else if (k > 1) result.leftOut += k - 1;

        double off = 0.0;
        for (const auto& n : here) off += (n.on - at) / stepPpq / (double) here.size();
        step.timingNudge = std::abs (off) * stepPpq < 0.003 ? 0.0f : (float) juce::jlimit (-0.5, 0.5, off);

        for (const auto& n : here)
        {
            bool taken = false;
            for (const auto& there : step.notes) taken = taken || there.pitch == n.pitch;
            if (drum && ! taken && drumLaneIndexForPitch (act, n.pitch) < 0)
            {
                if ((int) act.drum.lanes.size() >= kMaxDrumLanes) taken = true;
                else
                {
                    DrumLane lane;
                    lane.midiNote = n.pitch;
                    lane.name     = drumName (n.pitch);
                    act.drum.lanes.push_back (lane);
                }
            }
            if (taken) { ++result.leftOut; continue; }

            Note note;
            note.pitch    = n.pitch;
            note.velocity = juce::jlimit (0.01f, 1.0f, n.velocity);
            const double unit = roll ? stepPpq / k : stepPpq;
            double length = juce::jmax (0.05, (n.off - n.on) / unit);
            if (roll) length = juce::jmin (1.0, length);
            note.lengthSteps = juce::jlimit (1, count - s, (int) std::ceil (length - 0.02));
            note.gate        = (float) juce::jlimit (0.05, 1.0, length / note.lengthSteps);
            if (mono)
            {
                if (! step.notes.empty()) { ++result.leftOut; continue; }
                // Held into the next note: a slide, played as an overlap the
                // way it was in the file.
                for (const auto& next : notes)
                    if (next.on > n.on + 1.0e-6)
                    {
                        note.slide = n.off > next.on + 0.004 && next.pitch != n.pitch;
                        break;
                    }
                if (note.slide) act.slideStyle = kSlideLegato;
            }
            step.notes.push_back (note);
        }
    }
    result.notes -= result.leftOut;
    act.modeStash[(size_t) act.mode] = act.steps;
    return result;
}

} // namespace gridtheory
