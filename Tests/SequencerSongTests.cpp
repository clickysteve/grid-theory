// SequencerSongTests.cpp
// Drives the full Sequencer with a fake AudioPlayHead and checks Song-layer
// semantics: cell durations in Block cycles (robust across Block transport
// modes), explicit bar counts, the Song's own transport mode + loop region,
// Song-cell trig conditions with the Block counter rule, and carry-forward.
// Build with:  cmake --build build --target SequencerSongTests

#include <juce_audio_processors/juce_audio_processors.h>
#include "SongTools.h"
#include "InstrumentProfiles.h"
#include "Sequencer.h"
#include "Forecast.h"
#include "PatternHelpers.h"
#include "ChordTrack.h"
#include "ActVoices.h"
#include "MidiExport.h"
#include "MidiImport.h"
#include "AsHeard.h"
#include "Develop.h"
#include "Generators.h"
#include "GridSplit.h"
#include "ActTools.h"
#include <iostream>
#include <map>
#include <memory>
#include <set>

using namespace gridtheory;

static int failures = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { std::cout << "FAIL: " << msg << "\n"; ++failures; } \
} while (0)

namespace
{
    struct FakePlayHead : public juce::AudioPlayHead
    {
        double ppq = 0.0, bpm = 120.0;
        bool   playing = true;
        int    num = 0, den = 4;           // 0 = the host reports no time signature
        double barStart = -1.0;            // < 0 = worked out from ppq
        double loopStart = 0.0, loopEnd = 0.0;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setIsPlaying (playing);
            p.setPpqPosition (ppq);
            p.setBpm (bpm);
            if (num > 0)
            {
                p.setTimeSignature (juce::AudioPlayHead::TimeSignature { num, den });
                const double bar = 4.0 * num / den;
                p.setPpqPositionOfLastBarStart (barStart >= 0.0 ? barStart : std::floor (ppq / bar) * bar);
            }
            if (loopEnd > loopStart)
            {
                p.setIsLooping (true);
                p.setLoopPoints (juce::AudioPlayHead::LoopPoints { loopStart, loopEnd });
            }
            return p;
        }
    };

    struct Harness
    {
        // Heap, not members by value: a Project is ~538 KB, and a Debug
        // build gives every local in main() its own stack slot, so two dozen
        // Harnesses by value overflowed the 8 MB main-thread stack.
        std::unique_ptr<Project>   projectStore = std::make_unique<Project>();
        Project&                   project      = *projectStore;
        std::unique_ptr<Sequencer> seqStore     = std::make_unique<Sequencer> (project);
        Sequencer&                 seq          = *seqStore;
        FakePlayHead ph;
        double sampleRate = 44100.0;
        int    blockSize  = 512;
        juce::MidiBuffer out, in;

        Harness()
        {
            project.blockSequencerEnabled = true;
            project.songModeEnabled       = true;
            seq.setSongModeEnabled (true);
        }

        void start() { seq.prepareToPlay (sampleRate); }

        // Mirrors GridTheoryProcessor::processBlock: the processor re-asserts
        // song mode AND the user-selected block index on EVERY audio block.
        // (Regression: setCurrentBlockIndex used to clobber the song-driven
        // activeBlockIndex each block, silently disabling Block switching.)
        int userBlockIndex = 0;

        void runToPpq (double target)
        {
            const double spq = sampleRate * 60.0 / ph.bpm;
            while (ph.ppq < target)
            {
                out.clear();
                seq.setSongModeEnabled (project.songModeEnabled);
                seq.setCurrentBlockIndex (userBlockIndex);
                seq.processBlock (out, blockSize, &ph, 0.0, false, in, nullptr);
                ph.ppq += (double) blockSize / spq;
            }
        }

        // Like runToPpq but counts the note-ons emitted along the way.
        int countNoteOnsTo (double target)
        {
            const double spq = sampleRate * 60.0 / ph.bpm;
            int count = 0;
            while (ph.ppq < target)
            {
                out.clear();
                seq.setSongModeEnabled (project.songModeEnabled);
                seq.setCurrentBlockIndex (userBlockIndex);
                seq.processBlock (out, blockSize, &ph, 0.0, false, in, nullptr);
                for (const auto meta : out)
                    if (meta.getMessage().isNoteOn()) ++count;
                ph.ppq += (double) blockSize / spq;
            }
            return count;
        }

        // Note-ons per MIDI pitch up to `target` (polymeter tests).
        std::map<int, int> noteOnsByPitchTo (double target)
        {
            const double spq = sampleRate * 60.0 / ph.bpm;
            std::map<int, int> counts;
            while (ph.ppq < target)
            {
                out.clear();
                seq.setSongModeEnabled (project.songModeEnabled);
                seq.setCurrentBlockIndex (userBlockIndex);
                seq.processBlock (out, blockSize, &ph, 0.0, false, in, nullptr);
                for (const auto meta : out)
                    if (meta.getMessage().isNoteOn())
                        ++counts[meta.getMessage().getNoteNumber()];
                ph.ppq += (double) blockSize / spq;
            }
            return counts;
        }
    };

    // A single looping 16-step 1/16 Drum Act with a kick lane (36) and a hat
    // lane (42), each with one hit on step 0. hatLength 0 = follow the Act.
    void setupPolymeterAct (Harness& h, int hatLength)
    {
        h.project.songModeEnabled = false;
        h.seq.setSongModeEnabled (false);
        h.project.blockSequencerEnabled = false;
        auto& a = h.project.acts[0];
        a.mode = Mode::Drum;
        a.length = 16;
        a.seqRateDivision = 16;
        a.drum.lanes.clear();
        DrumLane kick; kick.midiNote = 36; kick.name = "Kick";
        DrumLane hat;  hat.midiNote  = 42; hat.name  = "Hat"; hat.length = hatLength;
        a.drum.lanes.push_back (kick);
        a.drum.lanes.push_back (hat);
        for (int p : { 36, 42 })
        {
            Note n; n.pitch = p;
            a.steps[0].notes.push_back (n);
        }
    }

    // A host that cycles [loopStart, loopEnd) like Logic's yellow bar.
    // splitAtLoopEnd = the host cuts its buffer exactly at the cycle end;
    // otherwise a buffer straddles it and the NEXT buffer reports the
    // wrapped position (what Logic actually does).
    struct LoopPlayHead : public juce::AudioPlayHead
    {
        double ppq = 0.0, loopStart = 0.0, loopEnd = 4.0;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setIsPlaying (true);
            p.setPpqPosition (ppq);
            p.setBpm (120.0);
            p.setIsLooping (true);
            p.setLoopPoints (LoopPoints { loopStart, loopEnd });
            return p;
        }
    };

    struct TimedNote { juce::int64 on, off; };

    // Runs the sequencer under a cycling host for `totalSamples` and returns,
    // per pitch, every note with its absolute on/off sample (off = -1 while
    // still sounding at the end).
    std::map<int, std::vector<TimedNote>> runCycling (Project& project, double loopStart,
                                                      double loopEnd, bool splitAtLoopEnd,
                                                      juce::int64 totalSamples)
    {
        auto seqStore = std::make_unique<Sequencer> (project);   // heap: see Harness
        Sequencer& seq = *seqStore;
        seq.prepareToPlay (44100.0);
        LoopPlayHead ph;
        ph.ppq = loopStart; ph.loopStart = loopStart; ph.loopEnd = loopEnd;
        const double spq = 44100.0 * 60.0 / 120.0;
        std::map<int, std::vector<TimedNote>> notes;
        juce::MidiBuffer out, in;
        juce::int64 t = 0;
        while (t < totalSamples)
        {
            int n = 512;
            if (splitAtLoopEnd && ph.ppq + n / spq > loopEnd)
                n = juce::jmax (1, (int) std::llround ((loopEnd - ph.ppq) * spq));
            out.clear();
            seq.processBlock (out, n, &ph, 0.0, false, in, nullptr);
            for (const auto meta : out)
            {
                const auto& m = meta.getMessage();
                const juce::int64 at = t + meta.samplePosition;
                if (m.isNoteOn())
                    notes[m.getNoteNumber()].push_back ({ at, -1 });
                else if (m.isNoteOff())
                    for (auto& tn : notes[m.getNoteNumber()])
                        if (tn.off < 0) { tn.off = at; break; }
            }
            t += n;
            ph.ppq += n / spq;
            if (ph.ppq >= loopEnd - 1.0e-9)
                ph.ppq = loopStart + (ph.ppq - loopEnd);
        }
        return notes;
    }

    // Absolute times in quarter notes.
    struct PlayedNote { double on, off; int pitch, vel, ch; };

    // Live playback of Act 0 on its own, `quarters` long.
    std::vector<PlayedNote> playLive (Project& project, double quarters, int blockSize)
    {
        project.songModeEnabled = false;
        project.blockSequencerEnabled = false;
        auto seqStore = std::make_unique<Sequencer> (project);
        auto& seq = *seqStore;
        seq.prepareToPlay (44100.0);
        FakePlayHead ph;
        const double spq = 22050.0;
        std::vector<PlayedNote> notes;
        juce::MidiBuffer out, in;
        for (juce::int64 t = 0; (double) t / spq < quarters; t += blockSize)
        {
            ph.ppq = (double) t / spq;
            out.clear();
            seq.processBlock (out, blockSize, &ph, 0.0, false, in, nullptr);
            for (const auto meta : out)
            {
                const auto& m = meta.getMessage();
                const double at = (double) (t + meta.samplePosition) / spq;
                if (m.isNoteOn()) notes.push_back ({ at, -1.0, m.getNoteNumber(), m.getVelocity(), m.getChannel() });
                else if (m.isNoteOff())
                    for (auto& n : notes)
                        if (n.off < 0 && n.pitch == m.getNoteNumber() && n.ch == m.getChannel()) { n.off = at; break; }
            }
        }
        return notes;
    }

    void sortNotes (std::vector<PlayedNote>& v)
    {
        // Times that differ by a sample or two are the same time: group them
        // first, so the comparison is a proper order.
        std::sort (v.begin(), v.end(), [] (const PlayedNote& a, const PlayedNote& b) { return a.on < b.on; });
        for (size_t from = 0; from < v.size();)
        {
            size_t to = from + 1;
            while (to < v.size() && v[to].on - v[to - 1].on < 0.001) ++to;
            std::sort (v.begin() + (long) from, v.begin() + (long) to, [] (const PlayedNote& a, const PlayedNote& b)
                       { return a.ch != b.ch ? a.ch < b.ch : a.pitch != b.pitch ? a.pitch < b.pitch : a.on < b.on; });
            from = to;
        }
    }

    // What you hear is what you drag out: compares live playback with the
    // exported file, first `quarters` of both.
    void checkExportMatches (Project& project, double quarters, const char* what)
    {
        const auto mf = midiexport::exportAct (project, 0, 120.0);
        std::vector<PlayedNote> file;
        for (int t = 0; t < mf.getNumTracks(); ++t)
        {
            juce::MidiMessageSequence seq (*mf.getTrack (t));
            seq.updateMatchedPairs();
            for (const auto* e : seq)
                if (e->message.isNoteOn())
                    file.push_back ({ e->message.getTimeStamp() / midiexport::kTicksPerQuarter,
                                      e->noteOffObject ? e->noteOffObject->message.getTimeStamp() / midiexport::kTicksPerQuarter : -1.0,
                                      e->message.getNoteNumber(), e->message.getVelocity(), e->message.getChannel() });
        }
        for (int bs : { 128, 1024 })
        {
            auto live = playLive (project, quarters + 1.0, bs);
            // Two notes on one key at the same moment: the first is cut to
            // nothing, and which one that is hangs on a rounded sample. Leave
            // both out.
            std::vector<PlayedNote> contested;
            for (const auto* v : { &live, &file })
                for (const auto& n : *v) if (n.off >= 0 && n.off - n.on < 0.0005) contested.push_back (n);
            auto cut = [&] (std::vector<PlayedNote> v)
            {
                v.erase (std::remove_if (v.begin(), v.end(), [&] (const PlayedNote& n)
                {
                    for (const auto& c : contested)
                        if (c.pitch == n.pitch && c.ch == n.ch && std::abs (c.on - n.on) < 0.001) return true;
                    return n.on > quarters - 0.0517;   // off every grid, so no note sits on the edge
                }), v.end());
                sortNotes (v);
                return v;
            };
            if (std::getenv ("GT_DUMP") != nullptr)      // with "seed 100000", for one failing pattern
                for (const auto* v : std::initializer_list<const std::vector<PlayedNote>*> { &live, &file })
                {
                    auto w = *v; sortNotes (w);
                    for (const auto& n : w) std::cout << (v == &live ? "live " : "file ") << n.on << " - " << n.off << " p" << n.pitch << " v" << n.vel << " ch" << n.ch << "\n";
                }
            const auto a = cut (live), b = cut (file);
            std::string why;
            if (a.size() != b.size() || a.empty()) why = std::to_string (a.size()) + " live vs " + std::to_string (b.size()) + " exported; ";
            const bool counts = why.empty();
            // With a note too many or too few, say where they part.
            for (size_t i = 0; ! counts && i < std::max (a.size(), b.size()); ++i)
            {
                auto text = [] (const std::vector<PlayedNote>& v, size_t k)
                { return k < v.size() ? std::to_string (v[k].on) + " p" + std::to_string (v[k].pitch) : std::string ("nothing"); };
                if (i < a.size() && i < b.size() && std::abs (a[i].on - b[i].on) < 0.003 && a[i].pitch == b[i].pitch) continue;
                why += "note " + std::to_string (i) + " live " + text (a, i) + ", file " + text (b, i) + "; ";
                break;
            }
            // Each exported note against the nearest unused live one on its key:
            // the order of notes a sample apart means nothing.
            std::vector<bool> used (a.size());
            for (size_t i = 0; counts && why.empty() && i < b.size(); ++i)
            {
                size_t best = a.size();
                for (size_t k = 0; k < a.size() && a[k].on < b[i].on + 0.004; ++k)
                    if (! used[k] && a[k].pitch == b[i].pitch && a[k].ch == b[i].ch && std::abs (a[k].on - b[i].on) <= 0.003
                        && (best == a.size() || std::abs (a[k].on - b[i].on) < std::abs (a[best].on - b[i].on))) best = k;
                const auto text = [] (const PlayedNote& n) { return std::to_string (n.on) + "-" + std::to_string (n.off) + " p" + std::to_string (n.pitch) + " v" + std::to_string (n.vel); };
                if (best == a.size()) { why = "note " + std::to_string (i) + ": no live note for " + text (b[i]); break; }
                used[best] = true;
                const auto& l = a[best];
                if (std::abs (l.vel - b[i].vel) > 1 || (l.off < quarters && b[i].off < quarters && std::abs (l.off - b[i].off) > 0.004))
                    why = "note " + std::to_string (i) + ": live " + text (l) + ", file " + text (b[i]);
            }
            CHECK (why.empty(), std::string (what) + " (buffer " + std::to_string (bs) + "): export matches playback: " + why);
        }
    }

    std::vector<PlayedNote> played (const Take& t)
    {
        std::vector<PlayedNote> v;
        for (const auto& n : notesOf (t)) v.push_back ({ n.on, n.off, n.pitch, juce::roundToInt (n.velocity * 127.0f), n.channel });
        sortNotes (v);
        return v;
    }

    std::string noteDifference (const std::vector<PlayedNote>& a, const std::vector<PlayedNote>& b, double tol, double offTol)
    {
        if (a.size() != b.size()) return std::to_string (a.size()) + " vs " + std::to_string (b.size()) + " notes";
        for (size_t i = 0; i < a.size(); ++i)
            if (std::abs (a[i].on - b[i].on) > tol || a[i].pitch != b[i].pitch || std::abs (a[i].vel - b[i].vel) > 1
                || std::abs (a[i].off - b[i].off) > offTol)
                return "note " + std::to_string (i) + ": " + std::to_string (a[i].on) + "-" + std::to_string (a[i].off) + " p" + std::to_string (a[i].pitch)
                     + " v" + std::to_string (a[i].vel) + " vs " + std::to_string (b[i].on) + "-" + std::to_string (b[i].off) + " p" + std::to_string (b[i].pitch)
                     + " v" + std::to_string (b[i].vel);
        return {};
    }

    Take throughFile (const Take& t)
    {
        juce::TemporaryFile tmp (".mid");
        Take back;
        const bool ok = midiexport::writeMidiFile (takeToMidiFile (t, "test"), tmp.getFile()) && takeFromMidiFile (tmp.getFile(), {}, back);
        CHECK (ok, "a file written can be read");
        return back;
    }

    // Host playback as the plugin sees it, optionally cycling.
    void playThrough (Sequencer& seq, FakePlayHead& ph, double quarters, int bs, double loopEnd = 0.0)
    {
        juce::MidiBuffer out, in;
        for (double done = 0.0; done < quarters - 1.0e-9; done += bs / 22050.0)
        {
            out.clear();
            seq.setCurrentBlockIndex (0);
            seq.processBlock (out, bs, &ph, 0.0, false, in, nullptr);
            ph.ppq += bs / 22050.0;
            if (loopEnd > 0.0 && ph.ppq >= loopEnd) ph.ppq -= loopEnd;
        }
    }

    Take lastBars (const Sequencer& seq, int bars)
    {
        PlayedLog::Raw raw;
        raw.take.events.reserve (PlayedLog::kSize);
        if (! seq.getPlayedLog().copyLast (bars, raw)) return {};
        return PlayedLog::finish (std::move (raw));
    }

    // Plays Act 0, splits its steps, plays it again: the same notes at the
    // same times (note ends too, except drums, which are triggers).
    std::string splitDifference (Project& project, double quarters, int bs)
    {
        auto a = playLive (project, quarters, bs);
        if (! splitSteps (project.acts[0])) return "did not split";
        auto b = playLive (project, quarters, bs);
        sortNotes (a); sortNotes (b);
        const bool drum = project.acts[0].mode == Mode::Drum;
        if (a.size() != b.size()) return std::to_string (a.size()) + " notes before, " + std::to_string (b.size()) + " after";
        for (size_t i = 0; i < a.size(); ++i)
            if (std::abs (a[i].on - b[i].on) > 0.0005 || a[i].pitch != b[i].pitch || a[i].ch != b[i].ch || a[i].vel != b[i].vel
                || (! drum && a[i].off > 0 && b[i].off > 0 && std::abs (a[i].off - b[i].off) > 0.0005))
                return "note " + std::to_string (i) + ": before " + std::to_string (a[i].on) + "-" + std::to_string (a[i].off)
                     + " p" + std::to_string (a[i].pitch) + " v" + std::to_string (a[i].vel)
                     + ", after " + std::to_string (b[i].on) + "-" + std::to_string (b[i].off)
                     + " p" + std::to_string (b[i].pitch) + " v" + std::to_string (b[i].vel);
        return {};
    }

    // Plays with notes and controllers arriving from the host. Times are in
    // quarters at 120 BPM.
    struct InputNote { double on, off; int pitch; float vel = 100.0f / 127.0f; };
    struct Played { double at; juce::MidiMessage m; };
    std::vector<Played> playWithInput (Project& project, const std::vector<InputNote>& keys, double quarters,
                                       int bs, const LiveMods& mods = {}, FakePlayHead* head = nullptr,
                                       const std::vector<Played>& other = {})
    {
        auto seqStore = std::make_unique<Sequencer> (project);
        auto& seq = *seqStore;
        FakePlayHead own;
        auto& ph = head != nullptr ? *head : own;
        seq.prepareToPlay (44100.0);
        const double spq = 22050.0, start = ph.ppq;
        std::vector<Played> played;
        juce::MidiBuffer out, in;
        for (juce::int64 t = 0; (double) t / spq < quarters; t += bs)
        {
            ph.ppq = start + (double) t / spq;
            if (ph.loopEnd > ph.loopStart)
                while (ph.ppq >= ph.loopEnd) ph.ppq -= ph.loopEnd - ph.loopStart;
            in.clear();
            auto add = [&] (double at, const juce::MidiMessage& m)
            {
                const auto s = (juce::int64) std::llround (at * spq) - t;
                if (s >= 0 && s < bs) in.addEvent (m, (int) s);
            };
            for (const auto& k : keys)
            {
                add (k.off, juce::MidiMessage::noteOff (1, k.pitch));
                add (k.on,  juce::MidiMessage::noteOn (1, k.pitch, k.vel));
            }
            for (const auto& o : other) add (o.at, o.m);
            out.clear();
            seq.setSongModeEnabled (project.songModeEnabled);
            seq.setLiveMods (mods);
            seq.setCurrentBlockIndex (0);
            seq.processBlock (out, bs, &ph, 0.0, false, in, nullptr);
            for (const auto meta : out)
                if ((double) (t + meta.samplePosition) / spq < quarters)   // the last buffer runs over
                    played.push_back ({ (double) (t + meta.samplePosition) / spq, meta.getMessage() });
        }
        return played;
    }

    std::string onsText (const std::vector<Played>& v)       // "time:pitch ..." of the note-ons
    {
        std::string s;
        for (const auto& p : v)
            if (p.m.isNoteOn())
                s += juce::String (p.at, 2).toStdString() + ":" + std::to_string (p.m.getNoteNumber()) + " ";
        return s;
    }

    Act& soloAct (Project& p, Mode mode, int length)
    {
        auto& a = p.acts[0];
        a.mode = mode; a.length = length; a.seqRateDivision = 16;
        a.scale = Scale::Major; a.key = 0; a.midiChannel = 1;
        return a;
    }

    Note& put (Act& a, int step, int pitch, float vel = 0.8f)
    {
        Note n; n.pitch = pitch; n.velocity = vel;
        a.steps[(size_t) step].notes.push_back (n);
        return a.steps[(size_t) step].notes.back();
    }

    void lock (Act& a, int step, const char* id, float v) { a.steps[(size_t) step].pLocks.push_back ({ id, v }); }

    // Everything that makes an Act develop (Motion.h, Develop.h), at random.
    void randomMotion (Act& a, juce::Random& r)
    {
        auto& m = a.motion;
        a.transportMode = (TransportMode) r.nextInt ((int) TransportMode::RandomFree + 1);
        if (r.nextInt (3) == 0) m.turn = r.nextInt (7) - 3;
        if (r.nextInt (3) == 0) { m.pathOn = true; for (auto& v : m.path) v = (juce::int8) (r.nextInt (18) - 1); }
        if (r.nextInt (3) == 0) m.density = r.nextFloat() * 2.0f - 1.0f;
        if (r.nextInt (3) == 0) { m.drift = r.nextFloat(); m.driftSeed = (juce::uint32) r.nextInt(); }
        for (auto& rule : m.rules)
            if (r.nextInt (2) == 0)
                rule = { 1 + r.nextInt (4), (PassAction) r.nextInt ((int) PassAction::FifthUp + 1), (PassWhere) r.nextInt (4) };
        if (a.mode == Mode::Drum)
            for (auto& l : a.drum.lanes) if (r.nextInt (4) == 0) l.turn = r.nextInt (5) - 2;
    }

    // The step extras (StepFx.h, StepTimes), a random few of them.
    void randomStepFx (Act& a, juce::Random& r, bool timing)
    {
        for (int s = 0; s < a.length; ++s)
        {
            auto f = [&] (float lo, float hi) { return lo + (hi - lo) * r.nextFloat(); };
            if (timing && r.nextInt (6) == 0) lock (a, s, plock_id::ticks, (float) (2 + r.nextInt (3)));
            if (timing && r.nextInt (7) == 0) { const int n[] { 1, 2, 3, 4, 8 }; lock (a, s, plock_id::skip, (float) n[r.nextInt (5)]); }
            if (r.nextInt (5) == 0) { lock (a, s, plock_id::orn, (float) (1 + r.nextInt (7))); lock (a, s, plock_id::ornSize, r.nextFloat()); }
            if (r.nextInt (5) == 0)
            {
                lock (a, s, plock_id::accDeg, (float) (r.nextInt (7) - 3)); lock (a, s, plock_id::accVel, f (-0.1f, 0.1f));
                lock (a, s, plock_id::accLimit, (float) (1 + r.nextInt (4))); lock (a, s, plock_id::accMode, (float) r.nextInt (3));
            }
            if (r.nextInt (5) == 0) lock (a, s, plock_id::strum, f (-1.0f, 1.0f));
            if (r.nextInt (8) == 0) lock (a, s, plock_id::channel, (float) (1 + r.nextInt (3)));
            if (r.nextInt (6) == 0) lock (a, s, plock_id::move, (float) r.nextInt (5));
            if (r.nextInt (8) == 0) { lock (a, s, plock_id::velocity, f (0.3f, 0.9f)); lock (a, s, plock_id::glide, 1.0f); }
            if (r.nextInt (8) == 0) { lock (a, s, plock_id::elseVel, 0.5f); lock (a, s, plock_id::elseDeg, 2.0f); }
        }
    }

    // A block whose cells advance once per quarter note, N cells long.
    void setupQuarterBlock (Block& b, int length, int stampAct)
    {
        b.seqRateDivision = 4;      // cell = 1/4 bar = one quarter note
        b.length          = length;
        b.cells[0].actIndex = stampAct;
    }
}

int main (int argc, char** argv)
{
    // "SequencerSongTests 2 6" does every sixth seed of the long random tests,
    // from the third on, so that several copies can share the work.
    const int part = argc > 2 ? std::atoi (argv[1]) : 0, parts = argc > 2 ? std::max (1, std::atoi (argv[2])) : 1;
    // A third number makes them that many times longer.
    const int more = argc > 3 ? std::max (1, std::atoi (argv[3])) : 1;
    // GT_SEED=216 runs only that seed (with a third number big enough to reach it).
    const char* only = std::getenv ("GT_SEED");
    auto notMine = [&] (int seed) { return only != nullptr ? seed != std::atoi (only) : seed % parts != part; };
    // --- 1. Forward: cell holds for exactly length * cycles cell-arrivals ---
    {
        Harness h;
        setupQuarterBlock (h.project.blocks[0], 4, 0);
        setupQuarterBlock (h.project.blocks[1], 4, 1);
        h.project.song.cells[0].blockIndex = 0;
        h.project.song.cells[1].blockIndex = 1;
        h.project.song.loopStart = 0;
        h.project.song.loopEnd   = 1;

        h.start();
        h.runToPpq (2.0);
        CHECK (h.seq.getCurrentSongCell()  == 0, "fwd: still on song cell 0 mid-way");
        CHECK (h.seq.getActiveBlockIndex() == 0, "fwd: block 0 active mid-way");

        h.runToPpq (4.5);   // 5th cell arrival at ppq 4.0 advances the song
        CHECK (h.seq.getCurrentSongCell()  == 1, "fwd: song cell 1 after one block cycle");
        CHECK (h.seq.getActiveBlockIndex() == 1, "fwd: block 1 active after advance");

        h.runToPpq (8.5);   // loop wraps back
        CHECK (h.seq.getCurrentSongCell()  == 0, "fwd: looped back to cell 0");
        CHECK (h.seq.getActiveBlockIndex() == 0, "fwd: block 0 active again");
    }

    // --- 2. Reverse Block transport must not fast-advance the Song ----------
    // (regression: the old wrap-detect saw prevCell > newCell on EVERY
    //  reversed step and burned a cycle per cell)
    {
        Harness h;
        setupQuarterBlock (h.project.blocks[0], 4, 0);
        setupQuarterBlock (h.project.blocks[1], 4, 1);
        h.project.blocks[0].transportMode = TransportMode::Reverse;
        h.project.song.cells[0].blockIndex = 0;
        h.project.song.cells[1].blockIndex = 1;
        h.project.song.loopEnd = 1;

        h.start();
        h.runToPpq (3.5);
        CHECK (h.seq.getCurrentSongCell() == 0,
               "reverse: song holds cell 0 for the full block cycle");
        h.runToPpq (4.5);
        CHECK (h.seq.getCurrentSongCell() == 1, "reverse: advances after full cycle");
    }

    // --- 3. Explicit bars override cycles ------------------------------------
    {
        Harness h;
        setupQuarterBlock (h.project.blocks[0], 16, 0);   // 16 cells = 4 bars/cycle
        setupQuarterBlock (h.project.blocks[1], 16, 1);
        h.project.song.cells[0].blockIndex   = 0;
        h.project.song.cells[0].explicitBars = 2;          // advance after 2 bars = 8 cells
        h.project.song.cells[1].blockIndex   = 1;
        h.project.song.loopEnd = 1;

        h.start();
        h.runToPpq (7.5);
        CHECK (h.seq.getCurrentSongCell() == 0, "bars: still on cell 0 before 2 bars");
        h.runToPpq (8.5);
        CHECK (h.seq.getCurrentSongCell() == 1, "bars: advanced after 2 bars");
        CHECK (h.seq.getActiveBlockIndex() == 1, "bars: block 1 active");
    }

    // --- 4. Song transport Reverse starts at the loop end --------------------
    {
        Harness h;
        for (int i = 0; i < 4; ++i)
        {
            setupQuarterBlock (h.project.blocks[i], 4, i);
            h.project.song.cells[i].blockIndex = i;
        }
        h.project.song.loopStart     = 0;
        h.project.song.loopEnd       = 3;
        h.project.song.transportMode = TransportMode::Reverse;

        h.start();
        h.runToPpq (0.5);
        CHECK (h.seq.getCurrentSongCell()  == 3, "rev song: starts at loop end");
        CHECK (h.seq.getActiveBlockIndex() == 3, "rev song: block 3 active first");
        h.runToPpq (4.5);
        CHECK (h.seq.getCurrentSongCell()  == 2, "rev song: walks backwards");
        CHECK (h.seq.getActiveBlockIndex() == 2, "rev song: block 2 second");
    }

    // --- 5. Failed trig carries the current Block forward ---------------------
    {
        Harness h;
        setupQuarterBlock (h.project.blocks[0], 4, 0);
        setupQuarterBlock (h.project.blocks[1], 4, 1);
        h.project.song.cells[0].blockIndex = 0;
        h.project.song.cells[1].blockIndex = 1;
        h.project.song.cells[1].trig.type    = TrigConditionType::Percent;
        h.project.song.cells[1].trig.percent = 0.0f;       // never fires
        h.project.song.loopEnd = 1;

        h.start();
        h.runToPpq (4.5);
        CHECK (h.seq.getCurrentSongCell()  == 1, "trig: playhead reached cell 1");
        CHECK (h.seq.getActiveBlockIndex() == 0, "trig: failed roll carries block 0");
    }

    // --- 6. Counter rule: interruption resets the Block's play counter -------
    // Cells: B0, B0, B1 over a 0..2 loop. Block 0's counter must count 1, 2
    // across its two cells, then reset to 0 when Block 1 interrupts.
    {
        Harness h;
        setupQuarterBlock (h.project.blocks[0], 4, 0);
        setupQuarterBlock (h.project.blocks[1], 4, 1);
        h.project.song.cells[0].blockIndex = 0;
        h.project.song.cells[1].blockIndex = 0;
        h.project.song.cells[2].blockIndex = 1;
        h.project.song.loopEnd = 2;

        h.start();
        h.runToPpq (0.5);
        CHECK (h.project.blocks[0].playCount == 1, "counter: 1 on first cell");
        h.runToPpq (4.5);
        CHECK (h.project.blocks[0].playCount == 2, "counter: 2 on second cell (same block)");
        h.runToPpq (8.5);
        CHECK (h.project.blocks[0].playCount == 0, "counter: reset when block 1 interrupts");
        CHECK (h.project.blocks[1].playCount == 1, "counter: block 1 at 1");
    }

    // --- 7. Song mode toggled ON mid-play enters the loop-start cell ---------
    // (regression: without the edge detector, cell 0's stamp was skipped and
    //  the first advance jumped straight to cell 1)
    {
        Harness h;
        h.project.songModeEnabled = false;      // start with song mode OFF
        h.seq.setSongModeEnabled (false);
        setupQuarterBlock (h.project.blocks[0], 4, 0);
        setupQuarterBlock (h.project.blocks[2], 4, 2);
        h.project.song.cells[0].blockIndex = 2;  // loop start stamps Block 2
        h.project.song.loopEnd = 0;

        h.start();
        h.runToPpq (1.5);                        // rolling with song mode off
        CHECK (h.seq.getActiveBlockIndex() == 0, "toggle: block 0 before enable");

        h.project.songModeEnabled = true;        // user flips Song ON mid-play
        h.seq.setSongModeEnabled (true);
        h.runToPpq (2.5);
        CHECK (h.seq.getCurrentSongCell()  == 0, "toggle: entered loop-start cell");
        CHECK (h.seq.getActiveBlockIndex() == 2, "toggle: cell 0 stamp applied immediately");
    }

    // --- 8. Song-driven Block switch RETRIGGERS the Act playhead --------------
    // (regression for the documented v0.1 limitation: positions derived from
    //  absolute host ppq, so a switch at ppq 4 with a 3-step Act landed on
    //  step 4 % 3 = 1 instead of restarting at step 0. Per-layer ppq anchors
    //  make the switch boundary the new step 0.)
    {
        Harness h;
        // Acts with an ODD length (3 quarter-note steps) so the global-modulo
        // bug is visible: 4 quarters into the timeline is NOT a multiple of 3.
        for (int i = 0; i < 2; ++i)
        {
            auto& a = h.project.acts[i];
            a.mode = Mode::Poly;
            a.length = 3;
            a.seqRateDivision = 4;          // step = one quarter
            a.steps[0].notes.push_back ([] { Note n; n.pitch = 60; return n; }());
        }
        setupQuarterBlock (h.project.blocks[0], 4, 0);
        setupQuarterBlock (h.project.blocks[1], 4, 1);
        h.project.song.cells[0].blockIndex = 0;
        h.project.song.cells[1].blockIndex = 1;
        h.project.song.loopEnd = 1;

        h.start();
        h.runToPpq (3.5);
        // Act cycles 0,1,2,0... but every quarter-note block cell re-stamps
        // act 0 (retrigger), so the act restarts each cell: always step 0
        // shortly after each boundary. At 3.5 the last boundary was 3.0.
        CHECK (h.seq.getCurrentActStep() == 0,
               "anchor: act restarts at each stamped cell");
        h.runToPpq (4.2);   // song switched to block 1 / act 1 at ppq 4.0
        CHECK (h.seq.getActiveBlockIndex() == 1, "anchor: block 1 after switch");
        CHECK (h.seq.getCurrentActStep()   == 0,
               "anchor: act playhead RESTARTED at the switch (not global modulo)");
        h.runToPpq (5.2);   // one quarter later: step 1 of the new act
        CHECK (h.seq.getCurrentActStep()   == 1,
               "anchor: act advances from its own step 0 after the switch");
    }

    // --- 9. Full swing must not drop notes at audio-block edges ---------------
    // (regression: boundaries were generated per audio block and a swung fire
    //  time that landed past the block's end was discarded, never rescanned —
    //  odd steps vanished whenever their shifted time crossed a buffer edge.)
    {
        Harness h;
        h.project.songModeEnabled = false;
        h.seq.setSongModeEnabled (false);
        h.project.blockSequencerEnabled = false;    // single act looping
        auto& a = h.project.acts[0];
        a.mode = Mode::Poly;
        a.length = 16;
        a.seqRateDivision = 16;
        a.microTiming = 1.0f;                       // full swing: odd steps +1/2 step
        for (int i = 0; i < 16; ++i)
            a.steps[i].notes.push_back ([] { Note n; n.pitch = 60; return n; }());

        h.start();
        // One bar of 16 steps: the last swung fire lands at ppq 3.875, and
        // stopping at 3.95 keeps bar 2's step 0 (ppq 4.0) out of the count.
        int fired = h.countNoteOnsTo (3.95);
        CHECK (fired == 16, "swing: all 16 steps fire across buffer edges (got "
                            + std::to_string (fired) + ")");
    }

    // --- 10. Polymeter: a 3-step hat lane loops independently of the Act ------
    // Three bars = 48 steps (stopping at 11.9 keeps bar 4 out: each audio
    // block runs ~0.02 ppq past the loop target). The 16-step kick hits on raw 0/16/32; the hat
    // lane wraps every 3 steps, so its step 0 comes round on 0,3,...,45.
    {
        Harness h;
        setupPolymeterAct (h, 3);
        h.start();
        auto counts = h.noteOnsByPitchTo (11.9);
        CHECK (counts[36] == 3,  "poly: kick follows the Act (3 hits, got "
                                 + std::to_string (counts[36]) + ")");
        CHECK (counts[42] == 16, "poly: 3-step hat lane wraps on its own (16 hits, got "
                                 + std::to_string (counts[42]) + ")");
    }

    // --- 11. Polymeter off: the same Act with the hat following the Act -------
    {
        Harness h;
        setupPolymeterAct (h, 0);
        h.start();
        auto counts = h.noteOnsByPitchTo (11.9);
        CHECK (counts[36] == 3 && counts[42] == 3,
               "poly off: both lanes follow the Act (got kick "
               + std::to_string (counts[36]) + ", hat " + std::to_string (counts[42]) + ")");
    }

    // --- 12. A lane longer than the Act is clamped to the Act -----------------
    {
        Harness h;
        setupPolymeterAct (h, 40);
        h.start();
        auto counts = h.noteOnsByPitchTo (11.9);
        CHECK (counts[42] == 3, "poly clamp: hat length 40 plays as 16 (got "
                                + std::to_string (counts[42]) + ")");
    }

    // --- 13. Ratio trigs count each lane's OWN visits to the step -------------
    // Step 0 carries 1:2. The hat (3-step loop) visits it 16 times in three
    // bars and fires on visits 1,3,5,...: 8 hits. The kick visits it 3 times
    // and fires on visits 1 and 3: 2 hits. A shared column counter would
    // interleave the two lanes' visits and give neither of these.
    {
        Harness h;
        setupPolymeterAct (h, 3);
        auto& tc = h.project.acts[0].steps[0].trig;
        tc.type = TrigConditionType::Ratio;
        tc.ratioN = 1;
        tc.ratioM = 2;
        h.start();
        auto counts = h.noteOnsByPitchTo (11.9);
        CHECK (counts[42] == 8, "poly ratio: hat fires every other visit (8, got "
                                + std::to_string (counts[42]) + ")");
        CHECK (counts[36] == 2, "poly ratio: kick fires every other visit (2, got "
                                + std::to_string (counts[36]) + ")");
    }

    // --- 14. Per-lane timing nudge only moves the lane that owns the step -----
    // Hat (3-step loop) has a hit on step 1 nudged late by half a step; the
    // kick lane is on step 0. Both still fire the right number of times
    // across buffer edges (nudged boundaries are scanned per lane group).
    {
        Harness h;
        setupPolymeterAct (h, 3);
        auto& a = h.project.acts[0];
        a.steps[0].notes.clear();
        { Note n; n.pitch = 36; a.steps[0].notes.push_back (n); }
        { Note n; n.pitch = 42; a.steps[1].notes.push_back (n); }
        a.steps[1].timingNudge = 0.5f;
        h.start();
        auto counts = h.noteOnsByPitchTo (11.9);
        CHECK (counts[36] == 3,  "poly nudge: kick unaffected (3, got "
                                 + std::to_string (counts[36]) + ")");
        CHECK (counts[42] == 16, "poly nudge: nudged hat still fires every loop (16, got "
                                 + std::to_string (counts[42]) + ")");
    }

    // --- 15. GEN transforms keep polymetric lanes inside their own loop -------
    {
        Act a;
        a.mode = Mode::Drum;
        a.length = 16;
        DrumLane kick; kick.midiNote = 36;
        DrumLane perc; perc.midiNote = 39; perc.length = 5;
        a.drum.lanes = { kick, perc };
        auto hitsOf = [&a] (int pitch)
        {
            std::vector<int> v;
            for (int i = 0; i < 16; ++i)
                for (const auto& n : a.steps[(size_t) i].notes)
                    if (n.pitch == pitch) v.push_back (i);
            return v;
        };
        auto put = [&a] (int step, int pitch) { Note n; n.pitch = pitch; a.steps[(size_t) step].notes.push_back (n); };

        put (0, 36); put (1, 39);
        reverseGrid (a);
        CHECK (hitsOf (36) == std::vector<int> { 15 }, "gen: kick reversed over 16 steps");
        CHECK (hitsOf (39) == std::vector<int> { 3 },  "gen: 5-step perc reversed within its loop");

        rotateGrid (a, 3);   // perc 3 -> (3+3)%5 = 1; kick 15 -> 2
        CHECK (hitsOf (36) == std::vector<int> { 2 },  "gen: kick rotated over 16 steps");
        CHECK (hitsOf (39) == std::vector<int> { 1 },  "gen: perc rotated within its loop");

        applyEuclideanLane (a, 39, 3, 0);   // E(3,5) inside the perc lane only
        auto perc3 = hitsOf (39);
        CHECK (perc3.size() == 3 && perc3.back() < 5, "gen: per-lane euclid uses the lane length");
        CHECK (hitsOf (36) == std::vector<int> { 2 },  "gen: per-lane euclid leaves other lanes alone");
    }

    // --- 16. FILL / !FILL / 1ST / !1ST ----------------------------------------
    // One bar = one pass of a 16-step Act. Step 0 = FILL (pitch 60), step 4 =
    // !FILL (62), step 8 = 1ST (64), step 12 = !1ST (65). Three passes with
    // Fill off for the first two and on for the third.
    {
        Harness h;
        h.project.songModeEnabled = false;
        h.seq.setSongModeEnabled (false);
        h.project.blockSequencerEnabled = false;
        auto& a = h.project.acts[0];
        a.mode = Mode::Poly;
        a.length = 16;
        a.seqRateDivision = 16;
        auto put = [&a] (int step, int pitch, TrigConditionType t)
        {
            Note n; n.pitch = pitch;
            a.steps[(size_t) step].notes.push_back (n);
            a.steps[(size_t) step].trig.type = t;
        };
        put (0,  60, TrigConditionType::Fill);
        put (4,  62, TrigConditionType::NotFill);
        put (8,  64, TrigConditionType::First);
        put (12, 65, TrigConditionType::NotFirst);

        h.start();
        auto off = h.noteOnsByPitchTo (7.9);          // passes 1-2, Fill off
        h.seq.setFillActive (true);
        auto on  = h.noteOnsByPitchTo (11.9);         // pass 3, Fill on
        CHECK (off[60] == 0 && on[60] == 1, "fill: FILL plays only while Fill is on");
        CHECK (off[62] == 2 && on[62] == 0, "fill: !FILL drops out while Fill is on");
        CHECK (off[64] + on[64] == 1,       "1st: 1ST plays on the first pass only");
        CHECK (off[65] + on[65] == 2,       "1st: !1ST plays on every pass but the first");
    }

    // --- 17. Per-lane rate: double and half speed ---------------------------
    // 16-step 1/16 Act, one bar = 4 ppq. Kick at the Act rate hits once per
    // bar. A hat at x2 runs its 16 lane steps in half a bar (2 hits/bar); at
    // x1/2 it needs two bars per loop.
    {
        Harness h;
        setupPolymeterAct (h, 0);
        h.project.acts[0].drum.lanes[1].rateNum = 2;
        h.project.acts[0].drum.lanes[1].rateDen = 1;
        h.start();
        auto c = h.noteOnsByPitchTo (11.9);   // 3 bars
        CHECK (c[36] == 3, "rate x2: kick 3 (got " + std::to_string (c[36]) + ")");
        CHECK (c[42] == 6, "rate x2: hat 6 (got " + std::to_string (c[42]) + ")");
    }
    {
        Harness h;
        setupPolymeterAct (h, 0);
        h.project.acts[0].drum.lanes[1].rateNum = 1;
        h.project.acts[0].drum.lanes[1].rateDen = 2;
        h.start();
        auto c = h.noteOnsByPitchTo (11.9);   // 3 bars: hat at 0 and 8 ppq
        CHECK (c[36] == 3, "rate x1/2: kick 3 (got " + std::to_string (c[36]) + ")");
        CHECK (c[42] == 2, "rate x1/2: hat 2 (got " + std::to_string (c[42]) + ")");
    }

    // --- 18. Per-lane rate: x3/4 timing + lane length together ---------------
    // Hat on every step at x3/4: lane step = 4/3 of a 1/16 = 1/3 ppq, so one
    // bar (4 ppq) holds exactly 12 hats, none on a 1/16 grid line except
    // every third. With length 5 as well, a 1/16 kick on all steps is
    // unaffected (16 per bar).
    {
        Harness h;
        setupPolymeterAct (h, 5);
        auto& a = h.project.acts[0];
        a.drum.lanes[1].rateNum = 3;
        a.drum.lanes[1].rateDen = 4;
        for (int s2 = 1; s2 < 16; ++s2)
            for (int p : { 36, 42 })
            {
                Note n; n.pitch = p;
                a.steps[(size_t) s2].notes.push_back (n);
            }
        h.start();
        auto c = h.noteOnsByPitchTo (3.95);
        CHECK (c[36] == 16, "rate x3/4: kick 16 per bar (got " + std::to_string (c[36]) + ")");
        CHECK (c[42] == 12, "rate x3/4: hat 12 per bar (got " + std::to_string (c[42]) + ")");

        // The published Act playhead follows the Act clock, not the hat's.
        CHECK (h.seq.getCurrentActStep() == 15, "rate: Act playhead stays on the Act clock");
    }

    // --- 19. Per-lane rate: changing a rate mid-play moves the lane ----------
    {
        Harness h;
        setupPolymeterAct (h, 0);
        h.start();
        auto c1 = h.noteOnsByPitchTo (3.9);
        h.project.acts[0].drum.lanes[1].rateNum = 2;   // hat to x2 from bar 2
        auto c2 = h.noteOnsByPitchTo (7.9);
        CHECK (c1[42] == 1 && c2[42] == 2, "rate: switching to x2 mid-play doubles the hat");
        CHECK (c1[36] == 1 && c2[36] == 1, "rate: kick unaffected by the hat's rate");
    }

    // --- 20. Host cycle wrap is seamless ------------------------------------
    // Logic cycling bar 2 (ppq 4..8) over a 16-step Poly Act. Step 0 holds a
    // 4-step note (11025 samples at gate 0.5), step 15 a 2-step note that
    // rings across the loop point (11025 samples at gate 1.0). Regression:
    // a cycle wrap was treated as a rewind, which sent all-notes-off and
    // dropped scheduled note-offs, chopping the downbeat note to about one
    // buffer and cutting the step-15 note at the loop point, every pass.
    for (bool split : { false, true })
    {
        auto projectStore = std::make_unique<Project>();   // heap: see Harness
        Project& project = *projectStore;
        project.songModeEnabled = false;
        project.blockSequencerEnabled = false;
        auto& a = project.acts[0];
        a.mode = Mode::Poly;
        a.length = 16;
        a.seqRateDivision = 16;
        Note down; down.pitch = 60; down.lengthSteps = 4; down.gate = 0.5f;
        Note tail; tail.pitch = 64; tail.lengthSteps = 2; tail.gate = 1.0f;
        a.steps[0].notes.push_back (down);
        a.steps[15].notes.push_back (tail);

        const juce::int64 pass = 4 * 22050;      // one cycle = 4 quarters
        auto notes = runCycling (project, 4.0, 8.0, split, 3 * pass - 2000);
        const std::string tag = split ? " (host splits at loop end)" : " (wrap mid-buffer)";

        const auto& d = notes[60];
        CHECK (d.size() == 3, "cycle: downbeat plays every pass" + tag
                              + " (got " + std::to_string (d.size()) + ")");
        bool downOk = true, spacingOk = true;
        for (size_t i = 0; i < d.size(); ++i)
        {
            if (d[i].off < 0 || std::abs ((d[i].off - d[i].on) - 11025) > 2) downOk = false;
            if (i > 0 && std::abs ((d[i].on - d[i - 1].on) - pass) > 2) spacingOk = false;
        }
        CHECK (downOk,    "cycle: downbeat note keeps its full length" + tag);
        CHECK (spacingOk, "cycle: downbeats exactly one cycle apart" + tag);

        const auto& t2 = notes[64];
        bool tailOk = t2.size() >= 2;
        for (const auto& tn : t2)
            if (tn.off >= 0 && std::abs ((tn.off - tn.on) - 11025) > 2) tailOk = false;
        CHECK (tailOk, "cycle: a note ringing across the loop point ends naturally" + tag);
    }

    // --- 21. Per-lane swing ----------------------------------------------------
    // 16-step Drum Act, kick (36) and hat (42) on every step. One step is
    // 5512.5 samples; 50% swing pushes odd steps 1378 samples late. First the
    // hat swings on its own over a straight Act, then the Act swings and the
    // kick opts out with its own "straight" setting.
    for (int variant = 0; variant < 2; ++variant)
    {
        auto projectStore = std::make_unique<Project>();   // heap: see Harness
        Project& project = *projectStore;
        project.songModeEnabled = false;
        project.blockSequencerEnabled = false;
        auto& a = project.acts[0];
        a.mode = Mode::Drum;
        a.length = 16;
        a.seqRateDivision = 16;
        DrumLane kick; kick.midiNote = 36;
        DrumLane hat;  hat.midiNote  = 42;
        if (variant == 0) { a.microTiming = 0.0f; hat.swing  = 0.5f; }
        else              { a.microTiming = 0.5f; kick.swing = 0.0f; }
        a.drum.lanes = { kick, hat };
        for (int i = 0; i < 16; ++i)
            for (int p : { 36, 42 })
            {
                Note n; n.pitch = p; n.gate = 0.25f;
                a.steps[(size_t) i].notes.push_back (n);
            }
        CHECK (actIsPolymetric (a), "lane swing: a lane's own swing takes the per-lane path");

        auto notes = runCycling (project, 0.0, 64.0, false, 4 * 22050 - 1000);
        const std::string tag = variant == 0 ? " (hat swings, Act straight)"
                                             : " (Act swings, kick straight)";
        const auto& k = notes[36];
        const auto& hh = notes[42];
        bool kickOk = k.size() == 16, hatOk = hh.size() == 16;
        for (size_t i = 0; kickOk && i < k.size(); ++i)
            if (std::abs ((double) k[i].on - i * 5512.5) > 1.5) kickOk = false;
        for (size_t i = 0; hatOk && i < hh.size(); ++i)
        {
            const double want = i * 5512.5 + ((i & 1) ? 1378.125 : 0.0);
            if (std::abs ((double) hh[i].on - want) > 1.5) hatOk = false;
        }
        CHECK (kickOk, "lane swing: kick plays straight" + tag
                       + " (" + std::to_string (k.size()) + " hits)");
        CHECK (hatOk,  "lane swing: hat swings its odd steps" + tag
                       + " (" + std::to_string (hh.size()) + " hits)");
    }

    // --- 22. ONCE is per lane when swing splits a column ----------------------
    // Kick straight, hat swung: step 1 holds both and carries ONCE, so the two
    // lanes fire as separate groups. Each must play exactly once. (A column
    // flag let the first group through and silenced the second for good.)
    {
        Harness h;
        setupPolymeterAct (h, 0);
        auto& a = h.project.acts[0];
        a.steps[0].notes.clear();
        for (int p : { 36, 42 })
        {
            Note n; n.pitch = p;
            a.steps[1].notes.push_back (n);
        }
        a.drum.lanes[1].swing = 0.5f;
        a.steps[1].trig.type = TrigConditionType::Once;
        h.start();
        auto c = h.noteOnsByPitchTo (11.9);
        CHECK (c[36] == 1, "once/swing: kick fires once (got " + std::to_string (c[36]) + ")");
        CHECK (c[42] == 1, "once/swing: hat fires once (got " + std::to_string (c[42]) + ")");
    }

    // --- 23. Host loop: restart trig counting vs count across passes ----------
    // One-bar host cycle over a one-bar Act. Step 0 = 1:2 (pitch 60), step 8 =
    // 1ST (pitch 64). Four passes. Restart: every pass is a first pass, so
    // both play 4 times. Count across: 1:2 plays every other pass (2) and
    // 1ST only once.
    for (bool restart : { true, false })
    {
        auto projectStore = std::make_unique<Project>();   // heap: see Harness
        Project& project = *projectStore;
        project.songModeEnabled = false;
        project.blockSequencerEnabled = false;
        project.loopRestartsTrigs = restart;
        auto& a = project.acts[0];
        a.mode = Mode::Poly;
        a.length = 16;
        a.seqRateDivision = 16;
        { Note n; n.pitch = 60; a.steps[0].notes.push_back (n); }
        a.steps[0].trig.type = TrigConditionType::Ratio;
        a.steps[0].trig.ratioN = 1;
        a.steps[0].trig.ratioM = 2;
        { Note n; n.pitch = 64; a.steps[8].notes.push_back (n); }
        a.steps[8].trig.type = TrigConditionType::First;

        for (bool split : { false, true })
        {
            auto notes = runCycling (project, 0.0, 4.0, split, 4 * 4 * 22050 - 2000);
            const std::string tag = std::string (restart ? " (restart" : " (count across")
                                  + (split ? ", host splits)" : ", wrap mid-buffer)");
            const int r = (int) notes[60].size(), f = (int) notes[64].size();
            CHECK (r == (restart ? 4 : 2), "loop count: 1:2 step" + tag
                                           + " (got " + std::to_string (r) + ")");
            CHECK (f == (restart ? 4 : 1), "loop count: 1ST step" + tag
                                           + " (got " + std::to_string (f) + ")");
        }
    }

    // --- 23b. N:M is the Nth pass of every M, and a Block that repeats an Act
    // goes on counting (it used to start again at every cell: 1:2 always, 2:2
    // never). Eight one-bar passes: Act alone, one-cell Block, A A Block, and a
    // one-bar host cycle over a Block of Act B.
    for (int how = 0; how < 4; ++how)
        for (const auto& [n, m] : { std::pair { 1, 2 }, { 2, 2 }, { 1, 4 }, { 3, 4 }, { 4, 4 }, { 8, 8 } })
        {
            auto projectStore = std::make_unique<Project>();
            Project& project = *projectStore;
            project.songModeEnabled = false;
            project.blockSequencerEnabled = how > 0;
            const int act = how == 3 ? 1 : 0;
            auto& a = project.acts[(size_t) act];
            a.mode = Mode::Poly; a.length = 16; a.seqRateDivision = 16;
            { Note x; x.pitch = 60; a.steps[4].notes.push_back (x); }
            a.steps[4].trig.type = TrigConditionType::Ratio; a.steps[4].trig.ratioN = n; a.steps[4].trig.ratioM = m;
            project.blocks[0].length = how == 2 ? 2 : 1;
            for (int c = 0; c < 2; ++c) project.blocks[0].cells[(size_t) c].actIndex = act;

            const double bar = 4 * 22050.0;
            auto notes = runCycling (project, 0.0, how == 3 ? 4.0 : 400.0, false, (juce::int64) (8 * bar) - 2000);
            std::string got, want;
            for (const auto& x : notes[60]) got += std::to_string ((int) (x.on / bar) + 1) + " ";
            for (int pass = 1; pass <= 8; ++pass) if ((pass - 1) % m == n - 1) want += std::to_string (pass) + " ";
            CHECK (got == want, std::to_string (n) + ":" + std::to_string (m) + " setup " + std::to_string (how) + " plays on " + want + "(got " + got + ")");
        }

    // --- 24. CC lanes: values land on their steps, only on change ---------
    // Step 0 = 10, step 4 = 10 (same value: not re-sent), step 8 = 90 on
    // CC 74, channel 3. Two bars at 1/16 = two passes: the second pass
    // starts at 10 again after 90, so it sends 10 and 90 again.
    {
        Harness h;
        h.project.songModeEnabled = false;
        h.seq.setSongModeEnabled (false);
        h.project.blockSequencerEnabled = false;
        auto& a = h.project.acts[0];
        a.mode = Mode::Poly;
        a.length = 16;
        a.seqRateDivision = 16;
        a.midiChannel = 3;
        a.ccLanes[0].cc = 74;
        a.ccLanes[0].values[0] = 10;
        a.ccLanes[0].values[4] = 10;
        a.ccLanes[0].values[8] = 90;
        a.ccLanes[1].values[2] = 50;      // lane with no controller: silent
        h.start();

        const double spq = h.sampleRate * 60.0 / h.ph.bpm;
        std::vector<std::pair<double, int>> ccs;   // (ppq, value)
        while (h.ph.ppq < 8.0 - 1.0e-9)
        {
            h.out.clear();
            h.seq.setSongModeEnabled (false);
            h.seq.processBlock (h.out, h.blockSize, &h.ph, 0.0, false, h.in, nullptr);
            for (const auto meta : h.out)
            {
                const auto& m = meta.getMessage();
                if (m.isController() && m.getControllerNumber() < 120)   // skip the start-up all-notes-off
                {
                    CHECK (m.getChannel() == 3 && m.getControllerNumber() == 74, "cc lanes: channel 3, CC 74");
                    const double at = h.ph.ppq + meta.samplePosition / spq;
                    if (at < 8.0 - 1.0e-6)   // the last buffer overlaps pass 3's downbeat
                        ccs.push_back ({ at, m.getControllerValue() });
                }
            }
            h.ph.ppq += (double) h.blockSize / spq;
        }
        CHECK (ccs.size() == 4, "cc lanes: 4 changes over 2 passes (got " + std::to_string (ccs.size()) + ")");
        if (ccs.size() == 4)
        {
            CHECK (ccs[0].second == 10 && std::abs (ccs[0].first - 0.0) < 0.01, "cc lanes: 10 at step 0");
            CHECK (ccs[1].second == 90 && std::abs (ccs[1].first - 2.0) < 0.01, "cc lanes: 90 at step 8");
            CHECK (ccs[2].second == 10 && std::abs (ccs[2].first - 4.0) < 0.01, "cc lanes: 10 again on pass 2");
        }
    }

    // --- 25. Recording capture: Act-step positions, step input, thru -----
    {
        Harness h;
        h.project.songModeEnabled = false;
        h.seq.setSongModeEnabled (false);
        h.project.blockSequencerEnabled = false;
        auto& a = h.project.acts[0];
        a.mode = Mode::Mono;
        a.length = 16;
        a.seqRateDivision = 16;
        h.start();
        h.seq.setRecordArmed (true);

        const double spq = h.sampleRate * 60.0 / h.ph.bpm;   // samples per quarter
        // Play to ppq 1.0 (= Act step 4), then send a note-on 100 samples into
        // the next block and its note-off in the block after.
        h.runToPpq (1.0);
        const double startPpq = h.ph.ppq;
        h.in.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 100);
        h.out.clear();
        h.seq.processBlock (h.out, h.blockSize, &h.ph, 0.0, false, h.in, nullptr);
        bool thru = false;
        for (const auto meta : h.out)
            if (meta.getMessage().isNoteOn() && meta.getMessage().getNoteNumber() == 64) thru = true;
        CHECK (thru, "record: armed input is echoed to the output");
        h.in.clear();
        h.ph.ppq += h.blockSize / spq;

        Sequencer::RecordEvent ev[8];
        int n = h.seq.popRecordEvents (ev, 8);
        CHECK (n == 1 && ev[0].noteOn && ev[0].playing && ev[0].pitch == 64, "record: live note-on queued");
        if (n == 1)
        {
            const double expect = (startPpq + 100.0 / spq) * 4.0;   // Act steps at 1/16
            CHECK (std::abs (ev[0].stepPos - expect) < 0.01,
                   "record: step position of the note's own sample (got " + std::to_string (ev[0].stepPos)
                   + ", want " + std::to_string (expect) + ")");
        }

        // Transport stopped: notes arrive as step input.
        h.ph.playing = false;
        h.in.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 90), 10);
        h.out.clear();
        h.seq.processBlock (h.out, h.blockSize, &h.ph, 0.0, false, h.in, nullptr);
        h.in.clear();
        n = h.seq.popRecordEvents (ev, 8);
        CHECK (n == 1 && ! ev[0].playing && ev[0].pitch == 67, "record: stopped = step input");

        // Disarmed: nothing queued.
        h.seq.setRecordArmed (false);
        h.in.addEvent (juce::MidiMessage::noteOn (1, 69, (juce::uint8) 90), 10);
        h.seq.processBlock (h.out, h.blockSize, &h.ph, 0.0, false, h.in, nullptr);
        h.in.clear();
        CHECK (h.seq.popRecordEvents (ev, 8) == 0, "record: disarmed queues nothing");
    }

    // --- 26. Chord track: a following Act moves with the progression -------
    // Act A (the track, not playing): C bar 1, F bar 2 (32 steps). Act B,
    // Mono, 16 steps, one C4 on step 0, transpose in key. B plays on loop:
    // pass 1 sounds C4, pass 2 F4, pass 3 C4 again.
    {
        Harness h;
        h.project.songModeEnabled = false;
        h.seq.setSongModeEnabled (false);
        h.project.blockSequencerEnabled = false;
        auto& t = h.project.acts[0];
        t.mode = Mode::Poly; t.length = 32; t.seqRateDivision = 16;
        for (int p : { 60, 64, 67 }) { Note n; n.pitch = p; n.lengthSteps = 16; t.steps[0].notes.push_back (n); }
        for (int p : { 53, 57, 60 }) { Note n; n.pitch = p; n.lengthSteps = 16; t.steps[16].notes.push_back (n); }
        auto& b = h.project.acts[1];
        b.mode = Mode::Mono; b.length = 16; b.seqRateDivision = 16;
        b.chordFollow = kFollowTranspose;
        { Note n; n.pitch = 60; b.steps[0].notes.push_back (n); }
        h.project.chordTrackAct = 0;
        h.seq.setEditorFocusAct (1);
        h.start();

        const double spq = h.sampleRate * 60.0 / h.ph.bpm;
        std::vector<int> played;
        while (h.ph.ppq < 12.0 - 1.0e-9)
        {
            h.out.clear();
            h.seq.setSongModeEnabled (false);
            h.seq.processBlock (h.out, h.blockSize, &h.ph, 0.0, false, h.in, nullptr);
            for (const auto meta : h.out)
                if (meta.getMessage().isNoteOn()) played.push_back (meta.getMessage().getNoteNumber());
            h.ph.ppq += (double) h.blockSize / spq;
        }
        CHECK (played.size() >= 3 && played[0] == 60 && played[1] == 65 && played[2] == 60,
               "chord track: follower plays C4, F4, C4 over C, F, C");

        b.chordFollow = kFollowOff;
        h.ph.ppq = 0.0;
        h.seq.reset();
        played.clear();
        while (h.ph.ppq < 8.0 - 1.0e-9)
        {
            h.out.clear();
            h.seq.processBlock (h.out, h.blockSize, &h.ph, 0.0, false, h.in, nullptr);
            for (const auto meta : h.out)
                if (meta.getMessage().isNoteOn()) played.push_back (meta.getMessage().getNoteNumber());
            h.ph.ppq += (double) h.blockSize / spq;
        }
        CHECK (played.size() >= 2 && played[0] == 60 && played[1] == 60, "chord track: follow off = as written");
    }

    // Note-ons (pass index, pitch, velocity) for a looping one-bar Act.
    struct Hit { int pass; int pitch; int vel; };
    auto collectHits = [] (Project& project, double toPpq)
    {
        auto seqp = std::make_unique<Sequencer> (project);   // heap: Debug main() frames are huge
        auto& seq = *seqp;
        FakePlayHead ph;
        seq.setSongModeEnabled (false);
        seq.prepareToPlay (44100.0);
        juce::MidiBuffer out, in;
        const double spq = 44100.0 * 60.0 / ph.bpm;
        std::vector<Hit> hits;
        while (ph.ppq < toPpq - 1.0e-9)
        {
            out.clear();
            seq.setSongModeEnabled (false);
            seq.processBlock (out, 512, &ph, 0.0, false, in, nullptr);
            for (const auto meta : out)
                if (meta.getMessage().isNoteOn())
                {
                    const double at = ph.ppq + (double) meta.samplePosition / spq;
                    hits.push_back ({ (int) std::floor (at / 4.0 + 1.0e-6), meta.getMessage().getNoteNumber(),
                                      meta.getMessage().getVelocity() });
                }
            ph.ppq += 512.0 / spq;
        }
        return hits;
    };
    auto onePolyBar = [] (Project& project) -> Act&
    {
        project.songModeEnabled = false;
        project.blockSequencerEnabled = false;
        auto& a = project.acts[0];
        a.mode = Mode::Poly;
        a.length = 16;
        a.seqRateDivision = 16;
        return a;
    };

    // --- 27. Recurrence: plays on the ticked passes of its cycle -----------
    // Step 0 (60): last of 4. Step 8 (64): passes 1 and 3 of 3. Eight bars:
    // 60 on passes 4 and 8; 64 on passes 1, 3, 4, 6, 7.
    {
        auto pp = std::make_unique<Project>();
        auto& project = *pp;
        auto& a = onePolyBar (project);
        { Note n; n.pitch = 60; a.steps[0].notes.push_back (n); }
        a.steps[0].trig.type   = TrigConditionType::Recurrence;
        a.steps[0].trig.ratioM = 4;
        a.steps[0].trig.ratioN = 0b1000;
        { Note n; n.pitch = 64; a.steps[8].notes.push_back (n); }
        a.steps[8].trig.type   = TrigConditionType::Recurrence;
        a.steps[8].trig.ratioM = 3;
        a.steps[8].trig.ratioN = 0b101;

        std::vector<int> p60, p64;
        for (const auto& hh : collectHits (project, 31.5))
            (hh.pitch == 60 ? p60 : p64).push_back (hh.pass + 1);
        CHECK ((p60 == std::vector<int> { 4, 8 }), "recurrence: last of 4 plays on passes 4 and 8");
        CHECK ((p64 == std::vector<int> { 1, 3, 4, 6, 7 }), "recurrence: 1+3 of 3 plays on passes 1,3,4,6,7");
    }

    // --- 28. Recurrence in a polymetric Act counts each lane's own visits ---
    // Kick (16 steps) and hat (8 steps) share step 0 = 2nd of 2. Four bars:
    // the kick visits 4 times (plays 2), the hat 8 times (plays 4).
    {
        auto hp = std::make_unique<Harness>();
        auto& h = *hp;
        setupPolymeterAct (h, 8);
        auto& a = h.project.acts[0];
        a.steps[0].trig.type   = TrigConditionType::Recurrence;
        a.steps[0].trig.ratioM = 2;
        a.steps[0].trig.ratioN = 0b10;
        h.start();
        auto c = h.noteOnsByPitchTo (16.0 - 1.0e-9);
        CHECK (c[36] == 2, "recurrence polymeter: kick plays 2 of 4 visits (got " + std::to_string (c[36]) + ")");
        CHECK (c[42] == 4, "recurrence polymeter: hat plays 4 of 8 visits (got " + std::to_string (c[42]) + ")");
    }

    // --- 29. Locked chance repeats every N passes, per seed ----------------
    // Steps 0-7: notes at 50% probability. Steps 8-15: Chance 50% trigs.
    // Lock 2: pass k plays exactly what pass k+2 plays. Same seed in a fresh
    // engine = same hits; another seed = different hits.
    {
        auto build = [&] (Project& project, juce::uint32 seed, int loop)
        {
            auto& a = onePolyBar (project);
            for (int st = 0; st < 16; ++st)
            {
                Note n; n.pitch = 48 + st;
                if (st < 8) n.probability = 0.5f;
                a.steps[(size_t) st].notes.push_back (n);
                if (st >= 8) { a.steps[(size_t) st].trig.type = TrigConditionType::Percent;
                               a.steps[(size_t) st].trig.percent = 50.0f; }
            }
            a.chanceSeed = seed;
            a.chanceLoop = loop;
        };
        auto passSets = [&] (const std::vector<Hit>& hits, int passes)
        {
            std::vector<std::vector<int>> sets ((size_t) passes);
            for (const auto& hh : hits)
                if (hh.pass >= 0 && hh.pass < passes) sets[(size_t) hh.pass].push_back (hh.pitch);
            return sets;
        };

        auto p1p = std::make_unique<Project>(); auto& p1 = *p1p; build (p1, 1234u, 2);
        const auto s1 = passSets (collectHits (p1, 24.0), 6);
        CHECK (s1[0] == s1[2] && s1[2] == s1[4], "locked chance: passes 1, 3, 5 identical");
        CHECK (s1[1] == s1[3] && s1[3] == s1[5], "locked chance: passes 2, 4, 6 identical");
        CHECK (s1[0] != s1[1], "locked chance: the two passes of a lock-2 loop differ");
        CHECK (! s1[0].empty() && s1[0].size() < 16, "locked chance: a 50% bar plays some, not all");

        auto p2p = std::make_unique<Project>(); auto& p2 = *p2p; build (p2, 1234u, 2);
        CHECK (passSets (collectHits (p2, 24.0), 6) == s1, "locked chance: same seed, same hits");

        auto p3p = std::make_unique<Project>(); auto& p3 = *p3p; build (p3, 98765u, 2);
        CHECK (passSets (collectHits (p3, 24.0), 6) != s1, "locked chance: new seed re-rolls");

        auto p4p = std::make_unique<Project>(); auto& p4 = *p4p; build (p4, 1234u, 1);
        const auto s4 = passSets (collectHits (p4, 16.0), 4);
        CHECK (s4[0] == s4[1] && s4[1] == s4[2] && s4[2] == s4[3], "locked chance: lock 1 = every pass the same");
    }

    // --- 30. Locked chance repeats velocity jitter too --------------------
    {
        auto pp = std::make_unique<Project>();
        auto& project = *pp;
        auto& a = onePolyBar (project);
        for (int st = 0; st < 16; st += 2) { Note n; n.pitch = 60; a.steps[(size_t) st].notes.push_back (n); }
        a.velocityJitter = 1.0f;
        a.chanceLoop = 1;
        a.chanceSeed = 77u;
        std::vector<int> v0, v1;
        for (const auto& hh : collectHits (project, 8.0))
            if (hh.pass <= 1) (hh.pass == 0 ? v0 : v1).push_back (hh.vel);
        CHECK (v0.size() == 8 && v0 == v1, "locked chance: jittered velocities repeat each pass");
        bool varied = false;
        for (int v : v0) varied |= (v != v0[0]);
        CHECK (varied, "locked chance: jitter still varies from step to step");
    }

    // --- 31. Locked chance in a polymetric Act rolls per lane group --------
    // Lock 1: each group rolls the same on every visit, so over four bars the
    // kick plays 0 or 4 times and the hat 0 or 8, never in between.
    for (juce::uint32 seed : { 1u, 2u, 3u, 4u, 5u, 6u })
    {
        auto hp = std::make_unique<Harness>();
        auto& h = *hp;
        setupPolymeterAct (h, 8);
        auto& a = h.project.acts[0];
        a.steps[0].trig.type    = TrigConditionType::Percent;
        a.steps[0].trig.percent = 50.0f;
        a.chanceLoop = 1;
        a.chanceSeed = seed;
        h.start();
        auto c = h.noteOnsByPitchTo (15.5);
        CHECK ((c[36] == 0 || c[36] == 4) && (c[42] == 0 || c[42] == 8),
               "locked chance polymeter: all-or-nothing per lane (kick " + std::to_string (c[36])
               + ", hat " + std::to_string (c[42]) + ")");
    }

    // --- 32. The chance hash is roughly uniform ---------------------------
    {
        double sum = 0.0;
        int below = 0;
        for (int i = 0; i < 20000; ++i)
        {
            const float u = chanceUnit (chanceKey (42u, i % 16, i % 64, i, i / 7, kSaltNoteProb));
            sum += u;
            below += u < 0.25f ? 1 : 0;
        }
        CHECK (std::abs (sum / 20000.0 - 0.5) < 0.01, "chance hash: mean near 0.5");
        CHECK (std::abs (below / 20000.0 - 0.25) < 0.015, "chance hash: quartile near 0.25");
    }

    // --- 33. Ratchets are evenly spaced at every buffer size ---------------
    // (They used to pile up at the end of the buffer they started in.)
    for (int bs : { 32, 128, 512, 4096 })
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        put (a, 4, 60);
        a.steps[4].ratchetCount = 4;
        const auto n = playLive (*p, 2.0, bs);
        bool ok = n.size() == 4;
        for (size_t i = 0; ok && i < 4; ++i) ok = std::abs (n[i].on - (1.0 + 0.0625 * (double) i)) < 0.0002;
        CHECK (ok, "ratchet x4 evenly spaced at buffer " + std::to_string (bs));
    }

    // --- 34. Ratchet shapes ------------------------------------------------
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        put (a, 0, 60);
        a.steps[0].ratchetCount = 4;
        a.steps[0].ratchetCurve = 80;
        a.steps[0].ratchetFade  = -80;
        a.steps[0].ratchetPitch = 1;
        const auto n = playLive (*p, 1.0, 512);
        CHECK (n.size() == 4, "shaped ratchet: four hits");
        if (n.size() == 4)
        {
            CHECK (n[1].on - n[0].on > n[2].on - n[1].on && n[2].on - n[1].on > n[3].on - n[2].on, "speed up: gaps shrink");
            CHECK (n[0].vel > n[1].vel && n[1].vel > n[2].vel && n[2].vel > n[3].vel, "fade out: each hit quieter");
            CHECK (n[0].pitch == 60 && n[1].pitch == 62 && n[2].pitch == 64 && n[3].pitch == 65, "climb: up the scale");
            CHECK (n[3].on < 0.25 && n[3].off <= 0.26, "shaped ratchet stays inside its step");
        }
        checkExportMatches (*p, 4.0, "shaped ratchet");
    }

    // --- 35. Slides overlap, and a legato slide sends no pitch bend --------
    for (int style : { (int) kSlideBend, (int) kSlideLegato })
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        a.slideStyle = style;
        a.microTiming = 0.5f;
        put (a, 0, 48).slide = true;
        put (a, 1, 50).slide = true;   // within the sweep's 2 semitones
        put (a, 2, 51);
        const auto n = playLive (*p, 2.0, 256);
        CHECK (n.size() == 3 && n[0].off > n[1].on && n[1].off > n[2].on, "slide: held until the next note starts");
        CHECK (n.size() == 3 && n[0].off < n[1].on + 0.1, "slide: let go soon after");
        checkExportMatches (*p, 4.0, style == kSlideBend ? "bend slides" : "legato slides");

        Sequencer seq (*p);
        seq.prepareToPlay (44100.0);
        FakePlayHead ph;
        juce::MidiBuffer out, in;
        int bends = 0;
        for (int i = 0; i < 80; ++i, ph.ppq += 512.0 / 22050.0)
        {
            out.clear();
            seq.processBlock (out, 512, &ph, 0.0, false, in, nullptr);
            for (const auto m : out) bends += m.getMessage().isPitchWheel() && m.getMessage().getPitchWheelValue() != 0x2000;
        }
        CHECK ((bends > 0) == (style == kSlideBend), "slide style decides about pitch bend");
    }

    // --- 36. Separate loops ------------------------------------------------
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        const int pitches[] { 60, 62, 64, 65 };
        for (int i = 0; i < 4; ++i) put (a, i * 4, pitches[i], 0.4f + 0.15f * (float) i);
        a.loops.pitchLen = 3;
        auto n = playLive (*p, 11.9, 512);
        bool ok = n.size() == 12;
        for (size_t i = 0; ok && i < 12; ++i) ok = n[i].pitch == pitches[i % 3] && std::abs (n[i].on - (double) i) < 0.001;
        CHECK (ok, "pitch loop: three pitches over four hits");
        checkExportMatches (*p, 12.0, "pitch loop");

        a.loops.pitchLen = 0; a.loops.velLen = 2;
        n = playLive (*p, 7.9, 512);
        ok = n.size() == 8;
        for (size_t i = 0; ok && i < 8; ++i) ok = n[i].pitch == pitches[i % 4] && n[i].vel == n[i % 2].vel;
        CHECK (ok, "velocity loop: two levels over four hits");

        a.loops = {}; a.loops.rhythmLen = 12;
        n = playLive (*p, 5.9, 512);
        ok = n.size() == 6;
        for (size_t i = 0; ok && i < 6; ++i) ok = n[i].pitch == pitches[i % 3];
        CHECK (ok, "rhythm loop: turns round after 12 steps");
        checkExportMatches (*p, 3.0, "rhythm loop");

        a.loops = { 12, 5, 7, true };
        a.transportMode = TransportMode::PingPong;
        a.microTiming = 0.4f;
        checkExportMatches (*p, 16.0, "all loops, per step, ping-pong, swung");
    }

    // --- 37. Canon voices --------------------------------------------------
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        put (a, 0, 60); put (a, 4, 64); put (a, 8, 67);
        auto& v = a.canon[0];
        v.on = true; v.delaySteps = 2; v.transpose = 2; v.channel = 5; v.level = 0.5f;
        auto voice = [&] (double q) { auto n = playLive (*p, q, 512);
            n.erase (std::remove_if (n.begin(), n.end(), [] (const PlayedNote& x) { return x.ch != 5; }), n.end()); return n; };
        auto n = voice (3.9);
        CHECK (n.size() == 3 && std::abs (n[0].on - 0.5) < 0.001 && std::abs (n[1].on - 1.5) < 0.001, "canon: enters late");
        CHECK (n.size() == 3 && n[0].pitch == 64 && n[1].pitch == 67 && n[2].pitch == 71, "canon: a third up, in key");
        CHECK (n.size() == 3 && n[0].vel < 60, "canon: its own level");
        checkExportMatches (*p, 4.0, "canon, first pass");

        v = {}; v.on = true; v.channel = 5; v.delaySteps = 0; v.invert = true;
        n = voice (3.9);
        CHECK (n.size() == 3 && n[0].pitch == 60 && n[1].pitch == 57 && n[2].pitch == 53, "canon: mirrored in key");

        v = {}; v.on = true; v.channel = 5; v.delaySteps = 0; v.reverse = true;
        n = voice (3.9);
        CHECK (n.size() == 3 && n[0].pitch == 67 && n[2].pitch == 60 && std::abs (n[0].on - 1.75) < 0.001, "canon: backwards");

        v = {}; v.on = true; v.channel = 5; v.delaySteps = 0; v.rateNum = 2; v.rateDen = 1;
        n = voice (3.9);
        CHECK (n.size() == 6 && std::abs (n[1].on - 0.5) < 0.001, "canon: twice as fast");
        checkExportMatches (*p, 4.0, "canon at double speed");
        v.rateNum = 3; v.rateDen = 4;
        a.canon[1].on = true; a.canon[1].reverse = true; a.canon[1].channel = 6; a.canon[1].delaySteps = 0;
        a.steps[4].ratchetCount = 3; a.steps[4].ratchetCurve = -60;
        a.microTiming = 0.3f; a.loops.pitchLen = 2;
        checkExportMatches (*p, 4.0, "two voices, loops, swing and a shaped ratchet");
    }

    // --- 38. Block cell transpose in key -----------------------------------
    {
        auto hp = std::make_unique<Harness>();
        auto& h = *hp;
        h.project.songModeEnabled = false;
        auto& a = soloAct (h.project, Mode::Mono, 16);
        put (a, 0, 60); put (a, 8, 64);
        auto& b = h.project.blocks[0];
        b.seqRateDivision = 1; b.length = 2;
        b.cells[0].actIndex = 0; b.cells[1].actIndex = 0;
        b.cells[1].pLocks.push_back ({ plock_id::degree, 3.0f });
        h.start();
        auto n = h.noteOnsByPitchTo (7.9);
        CHECK (n[60] == 1 && n[64] == 1 && n[65] == 1 && n[69] == 1, "cell transpose: +3 scale steps in the second bar");
    }

    // --- 39. Nothing is left hanging ---------------------------------------
    // Stop in the middle of ratchets, slides and canon voices: every note-on
    // got its note-off and nothing plays after the stop.
    for (int stopAt = 1; stopAt < 40; stopAt += 3)
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        p->blockSequencerEnabled = false;
        for (int s = 0; s < 16; ++s) { put (a, s, 48 + s).slide = true; a.steps[(size_t) s].ratchetCount = 1 + s % 5; a.steps[(size_t) s].ratchetCurve = 60; }
        a.canon[0].on = true; a.canon[0].channel = 2; a.canon[0].rateNum = 3; a.canon[0].rateDen = 2;
        auto seq = std::make_unique<Sequencer> (*p);
        seq->prepareToPlay (44100.0);
        FakePlayHead ph;
        juce::MidiBuffer out, in;
        std::map<int, int> held;
        int after = 0;
        for (int i = 0; i < stopAt + 30; ++i)
        {
            ph.playing = i < stopAt;
            out.clear();
            seq->processBlock (out, 1024, &ph, 0.0, false, in, nullptr);
            for (const auto meta : out)
            {
                const auto& m = meta.getMessage();
                const int key = m.getChannel() * 128 + m.getNoteNumber();
                if (m.isNoteOn())  { ++held[key]; after += i >= stopAt; }
                if (m.isNoteOff()) held[key] = juce::jmax (0, held[key] - 1);
            }
            if (ph.playing) ph.ppq += 1024.0 / 22050.0;
        }
        int hanging = 0;
        for (auto& [k, c] : held) hanging += c;
        CHECK (after == 0 && hanging == 0, "stop at buffer " + std::to_string (stopAt) + ": " + std::to_string (after)
               + " late notes, " + std::to_string (hanging) + " hanging");
    }

    // --- 40. A generated acid line plays and exports the same --------------
    for (juce::uint32 seed = 1; seed <= 6; ++seed)
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        GenSettings g; applyAcidDefaults (g); g.melRole = kRoleAcid; g.seed = seed;
        generateAct (a, g, nullptr);
        adoptGenSettings (a, g);
        CHECK (a.slideStyle == kSlideLegato, "acid: slides become overlap-only");
        checkExportMatches (*p, 4.0, "acid line");
    }

    // --- 41. Split steps: twice the steps, the same sound --------------------
    // Random Acts using everything at once, so features are also checked
    // against each other.
    int splitCount = 0;
    for (int seed = 1; seed <= 240; ++seed)
    {
        if (notMine (seed)) continue;
        juce::Random r (seed);
        auto p = std::make_unique<Project>();
        const Mode modes[] { Mode::Mono, Mode::Poly, Mode::Drum };
        const Mode mode = modes[seed % 3];
        const int lens[] { 16, 8, 12, 7, 32, 5 };
        auto& a = soloAct (*p, mode, lens[r.nextInt (6)]);
        const int rates[] { 16, 8, 12, 24, 4 };
        a.seqRateDivision = rates[r.nextInt (5)];
        a.transportMode   = (TransportMode) r.nextInt (4);
        a.microTiming     = r.nextBool() ? r.nextFloat() : 0.0f;
        a.velocityCurve   = (VelocityCurve) r.nextInt (6);
        a.slideStyle      = r.nextInt (2);
        const int kit[] { 36, 38, 42, 46 };
        for (int s = 0; s < a.length; ++s)
        {
            if (r.nextInt (3) == 0) continue;
            auto& st = a.steps[(size_t) s];
            const int count = mode == Mode::Mono ? 1 : 1 + r.nextInt (2);
            for (int k = 0; k < count; ++k)
            {
                Note n;
                n.pitch       = mode == Mode::Drum ? kit[(r.nextInt (2) + 2 * k) % 4] : 48 + 12 * k + r.nextInt (12);
                n.velocity    = 0.2f + 0.8f * r.nextFloat();
                n.gate        = 0.1f + 0.85f * r.nextFloat();
                n.lengthSteps = mode == Mode::Drum || r.nextInt (3) ? 1 : 1 + r.nextInt (4);
                n.slide       = mode == Mode::Mono && r.nextInt (4) == 0;
                n.probability = r.nextInt (5) == 0 ? 0.5f : 1.0f;
                st.notes.push_back (n);
            }
            if (r.nextInt (4) == 0)
            {
                const int counts[] { 2, 3, 4, 6, 8 };
                st.ratchetCount = counts[r.nextInt (5)];
                st.ratchetCurve = (juce::int8) (r.nextInt (201) - 100);
                st.ratchetFade  = (juce::int8) (r.nextInt (201) - 100);
                st.ratchetPitch = (juce::int8) (r.nextInt (5) - 2);
            }
            if (r.nextInt (3) == 0) st.timingNudge = r.nextFloat() - 0.5f;
            if (r.nextInt (6) == 0) st.pLocks.push_back ({ plock_id::gate, 0.3f });
            if (r.nextInt (8) == 0) st.pLocks.push_back ({ plock_id::ratchet, 3.0f });
            const int t = r.nextInt (8);
            if (t == 0) { st.trig.type = TrigConditionType::Percent; st.trig.percent = 50.0f; }
            if (t == 1) { st.trig.type = TrigConditionType::Ratio; st.trig.ratioN = 1; st.trig.ratioM = 2; }
            if (t == 2) st.trig.type = TrigConditionType::NotFirst;
        }
        Note anchor; anchor.pitch = mode == Mode::Drum ? 36 : 48;
        if (a.steps[0].notes.empty()) a.steps[0].notes.push_back (anchor);
        a.chanceLoop = 4; a.chanceSeed = (juce::uint32) seed; a.velocityJitter = r.nextBool() ? 0.6f : 0.0f;
        if (mode != Mode::Drum)
        {
            if (r.nextInt (3) == 0) a.loops.rhythmLen = 1 + r.nextInt (a.length);
            if (r.nextInt (3) == 0) a.loops.pitchLen  = 1 + r.nextInt (a.length);
            if (r.nextInt (3) == 0) a.loops.velLen    = 1 + r.nextInt (a.length);
            a.loops.perStep = r.nextBool();
            for (int v = 0; v < 2; ++v)
                if (r.nextInt (3) == 0)
                {
                    auto& c = a.canon[(size_t) v];
                    c.on = true; c.delaySteps = r.nextInt (12); c.rateNum = 1 + r.nextInt (4); c.rateDen = 1 + r.nextInt (4);
                    c.reverse = r.nextBool(); c.invert = r.nextBool(); c.transpose = r.nextInt (9) - 4; c.channel = 2 + v;
                }
        }
        else
        {
            for (auto& lane : a.drum.lanes)
            {
                if (r.nextInt (3) == 0) lane.length = 1 + r.nextInt (a.length);
                if (r.nextInt (4) == 0) { lane.rateNum = 1 + r.nextInt (3); lane.rateDen = 1 + r.nextInt (3); }
                if (r.nextInt (4) == 0) lane.swing = r.nextFloat();
            }
        }
        if (seed % 5 == 0)
        {
            a.lfos[0].depth = 0.4f;
            a.lfos[0].internalTargetParamID = seed % 2 ? lfo_target::gate : lfo_target::velocity;
        }
        if (seed % 3 == 0) randomStepFx (a, r, true);
        if (seed % 4 < 2) randomMotion (a, r);
        const int bs = seed % 2 ? 512 : 96;
        auto why = splitDifference (*p, 11.0, bs);
        if (why.empty() && splitBlocker (a) == nullptr) { ++splitCount; why = splitDifference (*p, 11.0, bs); if (! why.empty()) why = "second split: " + why; }
        CHECK (why.empty(), "split, seed " + std::to_string (seed) + ": " + why);
    }
    CHECK (splitCount > 50 / parts, "split: enough Acts were split twice");

    // A split Act also exports what it plays, and can take notes in between.
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        a.microTiming = 0.6f;
        for (int s = 0; s < 16; s += 2) put (a, s, 48 + s);
        put (a, 3, 70).slide = true; put (a, 4, 72);
        a.steps[6].ratchetCount = 3; a.steps[6].ratchetCurve = 50;
        a.steps[8].timingNudge = -0.45f;
        a.ccLanes[0].cc = 74; a.ccLanes[0].values[0] = 10; a.ccLanes[0].values[5] = 90;
        a.canon[0].on = true; a.canon[0].channel = 2; a.canon[0].reverse = true; a.canon[0].delaySteps = 0;
        CHECK (splitSteps (a), "splits");
        CHECK (a.length == 32 && a.seqRateDivision == 32 && a.gridSplit == 2, "32 steps of 1/32");
        CHECK (a.ccLanes[0].values[0] == 10 && a.ccLanes[0].values[10] == 90 && a.ccLanes[0].values[5] == -1, "CC values moved with their steps");
        put (a, 21, 90);
        checkExportMatches (*p, 4.0, "split Act");
        a.canon[0].on = false; a.steps[8].timingNudge = 0.0f; a.microTiming = 0.0f;
        double at = -1;
        for (const auto& n : playLive (*p, 3.9, 512)) if (n.pitch == 90) at = n.on;
        CHECK (std::abs (at - 21.0 / 8.0) < 0.001, "a note between the old steps plays between them");
    }

    // What cannot be split says why and is left alone.
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 33);
        CHECK (splitBlocker (a) != nullptr && ! splitSteps (a) && a.length == 33, "33 steps do not split");
        a.length = 16; a.seqRateDivision = 32;
        CHECK (! splitSteps (a), "1/32 does not split");
        a.seqRateDivision = 16; a.mode = Mode::Arp;
        CHECK (! splitSteps (a), "Arp does not split");
    }

    // --- 42. Controllers pass through, notes only when asked ---------------
    {
        auto p = std::make_unique<Project>();
        soloAct (*p, Mode::Mono, 16);
        p->ccForActSelect = 20;
        const std::vector<Played> other {
            { 0.1, juce::MidiMessage::controllerEvent (1, 64, 127) }, { 0.2, juce::MidiMessage::pitchWheel (3, 9000) },
            { 0.3, juce::MidiMessage::programChange (1, 7) },         { 0.4, juce::MidiMessage::channelPressureChange (1, 50) },
            { 0.5, juce::MidiMessage::controllerEvent (1, 20, 0) },   { 0.6, juce::MidiMessage::allNotesOff (1) },
            { 0.7, juce::MidiMessage::midiClock() } };
        const std::vector<InputNote> keys { { 0.25, 0.5, 61 } };
        auto count = [&] { int notes = 0, rest = 0;
            for (const auto& e : playWithInput (*p, keys, 1.0, 256, {}, nullptr, other))
            { if (e.at < 0.05) continue; if (e.m.isNoteOnOrOff()) ++notes; else ++rest; }
            return std::pair<int, int> { notes, rest }; };
        CHECK ((count() == std::pair<int, int> { 0, 4 }), "through: pedal, bend, program and pressure pass; notes, the Act CC, all-notes-off and clock do not");
        p->noteInput = Project::NoteInput::PlayThrough;
        CHECK ((count() == std::pair<int, int> { 2, 4 }), "through: the note and its end pass when asked");
        p->acts[0].mode = Mode::Arp;
        CHECK (count().first != 1, "through: Arp keeps its keys");
    }

    // --- 43. Transpose from keys, at any buffer size ------------------------
    for (int bs : { 64, 512, 4096 })
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 4);
        a.seqRateDivision = 4;
        for (int s = 0; s < 4; ++s) put (a, s, 60);
        const std::string b = " at buffer " + std::to_string (bs);
        // Keys on beats 2 and 3 (the chord's lowest note counts), let go early.
        const std::vector<InputNote> keys { { 1.0, 1.2, 65 }, { 2.0, 2.2, 69 }, { 2.0, 2.2, 57 } };
        p->noteInput = Project::NoteInput::Transpose;
        auto got = onsText (playWithInput (*p, keys, 3.9, bs));
        CHECK (got == "0.00:60 1.00:65 2.00:57 3.00:57 ", "transpose" + b + ": " + got);
        p->noteInput = Project::NoteInput::TransposeInKey;
        put (a, 1, 64); put (a, 3, 64);
        a.mode = Mode::Poly;
        got = onsText (playWithInput (*p, { { 0.0, 0.2, 62 } }, 1.9, bs));
        CHECK (got == "0.00:62 1.00:62 1.00:65 ", "transpose in key: C+E up a step is D+F" + b + ": " + got);
        a.key = 9;     // A major: A is home
        got = onsText (playWithInput (*p, { { 0.0, 0.2, 57 } }, 0.9, bs));
        CHECK (got == "0.00:60 ", "transpose in key: the key note changes nothing" + b + ": " + got);
        a.key = 0; a.mode = Mode::Drum;
        p->noteInput = Project::NoteInput::Transpose;
        got = onsText (playWithInput (*p, { { 0.0, 0.2, 65 } }, 0.9, bs));
        CHECK (got == "0.00:60 ", "transpose leaves drums alone" + b + ": " + got);
    }

    // --- 51. Keys a hair late, on either side of a buffer edge --------------
    // Logic reports its position up to two samples ahead of where it puts the
    // region's own notes, so a step can end one buffer and its key open the next.
    for (const double late : { 1.0 / 22050.0, 2.0 / 22050.0 })
    {
        int wrong = 0, moved = 0;
        std::string first;
        auto note = [&] (int bs, const std::string& got, const std::string& want)
        { if (got != want && wrong++ == 0) first = " buffer " + std::to_string (bs) + ": " + got; };
        for (int bs = 32; bs <= 300; ++bs)
        {
            auto p = std::make_unique<Project>();
            auto& a = soloAct (*p, Mode::Mono, 4);
            a.seqRateDivision = 4;
            for (int s = 0; s < 4; ++s) put (a, s, 60);
            p->noteInput = Project::NoteInput::Transpose;
            const auto ev = playWithInput (*p, { { 1.0 + late, 1.9, 65 }, { 2.0 + late, 2.9, 67 }, { 3.0 + late, 3.9, 60 } }, 3.9, bs);
            note (bs, onsText (ev), "0.00:60 1.00:65 2.00:67 3.00:60 ");
            for (const auto& e : ev)      // never early, never more than 0.25 ms late
                if (e.m.isNoteOn() && std::abs (e.at - std::round (e.at)) * 22050.0 > 12.0) ++moved;

            p->noteInput = Project::NoteInput::Restart;
            for (int s = 0; s < 4; ++s) a.steps[(size_t) s].notes[0].pitch = 60 + s;
            note (bs, onsText (playWithInput (*p, { { 2.0 + late, 2.5, 40 } }, 3.9, bs)),
                  "0.00:60 1.00:61 2.00:60 3.00:61 ");
        }
        CHECK (wrong == 0, "late keys govern their step at every buffer size: " + std::to_string (wrong) + " wrong," + first);
        CHECK (moved == 0, "late keys: steps stay within 0.25 ms, " + std::to_string (moved) + " did not");
    }

    // The same with the cycle on: nothing lost or doubled at the wrap.
    {
        int wrong = 0; std::string first;
        for (int bs = 32; bs <= 300; ++bs)
        {
            auto p = std::make_unique<Project>();
            auto& a = soloAct (*p, Mode::Mono, 4);
            a.seqRateDivision = 4;
            for (int s = 0; s < 4; ++s) put (a, s, 60);
            p->noteInput = Project::NoteInput::Transpose;
            FakePlayHead head; head.loopStart = 0.0; head.loopEnd = 2.0;
            const double late = 2.0 / 22050.0;
            const auto got = onsText (playWithInput (*p, { { 1.0 + late, 1.9, 65 }, { 2.0 + late, 2.9, 67 }, { 3.0 + late, 3.9, 62 } }, 3.9, bs, {}, &head));
            if (got != "0.00:60 1.00:65 2.00:67 3.00:62 " && wrong++ == 0) first = " buffer " + std::to_string (bs) + ": " + got;
        }
        CHECK (wrong == 0, "late keys across a cycle: " + std::to_string (wrong) + " wrong," + first);
    }

    // --- 44. Keys choose and start Acts -------------------------------------
    for (int bs : { 64, 512, 4096 })
    for (bool seqOn : { false, true })
    {
        auto p = std::make_unique<Project>();
        p->blockSequencerEnabled = seqOn;
        for (int i = 0; i < 3; ++i)
        {
            auto& a = p->acts[(size_t) i];
            a.mode = Mode::Mono; a.length = 3; a.seqRateDivision = 4;
            for (int s = 0; s < 3; ++s) put (a, s, 40 + 10 * i + s);
        }
        p->noteInput = Project::NoteInput::ChooseAct;
        // B from the top, C on beat 5, C again on beat 6, a note out of range.
        const auto ev = playWithInput (*p, { { 0.0, 0.5, 37 }, { 4.0, 4.5, 38 }, { 5.0, 5.5, 38 }, { 5.5, 5.6, 80 } }, 6.9, bs);
        const auto got = onsText (ev);
        CHECK (got == "0.00:50 1.00:51 2.00:52 3.00:50 4.00:60 5.00:60 6.00:61 ",
               "choose Act at buffer " + std::to_string (bs) + (seqOn ? " (SEQ on)" : "") + ": " + got);
        // The first note of the new Act must not be cut by the switch.
        bool cut = false;
        for (const auto& e : ev) if (e.m.isAllNotesOff() && e.at > 4.0001 && e.at < 5.0) cut = true;
        CHECK (! cut, "choose Act: nothing silences the new Act's first note");
    }

    // --- 45. Restart, on time and a little late -----------------------------
    for (int bs : { 64, 512, 4096 })
        for (double late : { 0.0, 0.05, -0.05 })
        {
            auto p = std::make_unique<Project>();
            auto& a = soloAct (*p, Mode::Mono, 8);
            for (int s = 0; s < 8; ++s) put (a, s, 60 + s);
            p->noteInput = Project::NoteInput::Restart;
            const auto ev = playWithInput (*p, { { 0.75 + late, 1.5, 48 } }, 1.4, bs);
            // Step 4 (the old third beat of the pattern) may have sounded
            // already when the key is late; step 1 answers the key.
            std::vector<double> firsts, seconds;
            for (const auto& e : ev)
                if (e.m.isNoteOn() && e.m.getNoteNumber() == 60) firsts.push_back (e.at);
                else if (e.m.isNoteOn() && e.m.getNoteNumber() == 61) seconds.push_back (e.at);
            CHECK (firsts.size() == 2 && std::abs (firsts[1] - (0.75 + juce::jmax (0.0, late))) < 0.005,
                   "restart: step 1 at the key: " + onsText (ev));
            CHECK (seconds.size() == 2 && std::abs (seconds[1] - 1.0) < 0.001, "restart: step 2 back on the grid: " + onsText (ev));
        }

    // --- 46. Keys step through the pattern ----------------------------------
    for (int bs : { 64, 4096 })
        for (Mode mode : { Mode::Mono, Mode::Drum })
        {
            auto p = std::make_unique<Project>();
            auto& a = soloAct (*p, mode, 16);
            put (a, 0, 60, 0.5f); put (a, 3, 62, 0.5f); put (a, 7, 64, 0.5f);
            p->noteInput = Project::NoteInput::Step;
            const auto ev = playWithInput (*p, { { 0.3, 0.4, 48 }, { 0.8, 0.9, 70, 1.0f }, { 1.1, 1.2, 48 }, { 2.0, 2.1, 48 } }, 3.0, bs);
            const auto got = onsText (ev);
            CHECK (got == "0.30:60 0.80:62 1.10:64 2.00:60 ", "step: keys play the next notes: " + got);
            std::vector<int> vel;
            for (const auto& e : ev) if (e.m.isNoteOn()) vel.push_back (e.m.getVelocity());
            CHECK (vel.size() == 4 && vel[1] > vel[0] && vel[0] == vel[2], "step: a harder key plays louder");
        }

    // --- 47. Keys on the loop start belong to the new pass ------------------
    for (int bs : { 500, 512 })
    {
        auto p = std::make_unique<Project>();
        for (int i = 0; i < 2; ++i)
        {
            auto& a = p->acts[(size_t) i];
            a.mode = Mode::Mono; a.length = 4; a.seqRateDivision = 4;
            for (int s = 0; s < 4; ++s) put (a, s, 50 + 10 * i);
        }
        p->noteInput = Project::NoteInput::ChooseAct;
        FakePlayHead ph; ph.loopEnd = 4.0;
        const auto got = onsText (playWithInput (*p, { { 0.0, 0.5, 37 }, { 2.0, 2.5, 36 }, { 4.0, 4.5, 37 }, { 6.0, 6.5, 36 } }, 7.5, bs, {}, &ph));
        CHECK (got == "0.00:60 1.00:60 2.00:50 3.00:50 4.00:60 5.00:60 6.00:50 7.00:50 ", "keys across a cycle: " + got);
    }

    // --- 48. Time signature ---------------------------------------------------
    for (auto sig : { std::pair<int, int> { 3, 4 }, { 7, 8 }, { 4, 4 }, { 5, 4 } })
    {
        const double bar = 4.0 * sig.first / sig.second;
        auto p = std::make_unique<Project>();
        p->blockSequencerEnabled = true;
        for (int i = 0; i < 2; ++i) { auto& a = p->acts[(size_t) i]; a.mode = Mode::Mono; a.length = 64; put (a, 0, 60 + i); }
        auto& blk = p->blocks[0];
        blk.length = 2; blk.seqRateDivision = 1;
        blk.cells[0].actIndex = 0; blk.cells[1].actIndex = 1;
        FakePlayHead ph; ph.num = sig.first; ph.den = sig.second;
        std::string want;
        for (int k = 0; k < 4; ++k) want += juce::String (bar * k, 2).toStdString() + ":" + std::to_string (60 + k % 2) + " ";
        const auto got = onsText (playWithInput (*p, {}, bar * 4.0 - 0.1, 512, {}, &ph));
        CHECK (got == want, "one-bar cells in " + std::to_string (sig.first) + "/" + std::to_string (sig.second) + ": " + got);

        // The file agrees, and says so.
        const auto mf = midiexport::exportBlock (*p, 0, 120.0, sig.first, sig.second);
        double second = -1.0; int n = 0, d = 0;
        for (int t = 0; t < mf.getNumTracks(); ++t)
            for (const auto* e : *mf.getTrack (t))
            {
                if (e->message.isNoteOn() && e->message.getNoteNumber() == 61) second = e->message.getTimeStamp() / midiexport::kTicksPerQuarter;
                if (e->message.isTimeSignatureMetaEvent()) e->message.getTimeSignatureInfo (n, d);
            }
        CHECK (std::abs (second - bar) < 0.001 && n == sig.first && d == sig.second, "export in the same time signature");
    }
    {
        // Eight bars of 4/4 and one of 2/4 have gone by: bar lines sit two
        // beats off the 4/4 grid, and the cells go with them.
        auto p = std::make_unique<Project>();
        p->blockSequencerEnabled = true;
        auto& a = p->acts[0]; a.mode = Mode::Mono; a.length = 64; put (a, 0, 60);
        p->blocks[0].length = 1; p->blocks[0].cells[0].actIndex = 0;
        FakePlayHead ph; ph.num = 4; ph.barStart = 34.0; ph.ppq = 34.0;
        const auto got = onsText (playWithInput (*p, {}, 3.9, 512, {}, &ph));
        CHECK (got == "0.00:60 ", "cells start on the host's bar line: " + got);
        const auto g = barGridFor (4, 4, 100.0, 34.0);
        CHECK (g.anchorPpq == 0.0, "a bar start that cannot be right is ignored");
    }
    {
        // Explicit bars on a Song cell are the host's bars.
        Harness h;
        h.ph.num = 3;
        h.project.blocks[0].cells[0].actIndex = 0; h.project.blocks[1].cells[0].actIndex = 1;
        h.project.blocks[0].length = h.project.blocks[1].length = 1;
        h.project.song.length = 2; h.project.song.loopEnd = 1;
        h.project.song.cells[0].blockIndex = 0; h.project.song.cells[0].explicitBars = 2;
        h.project.song.cells[1].blockIndex = 1;
        h.start();
        h.runToPpq (5.8);
        CHECK (h.seq.getCurrentSongCell() == 0, "two bars of 3/4: still the first Song cell");
        h.runToPpq (6.2);
        CHECK (h.seq.getCurrentSongCell() == 1, "two bars of 3/4: the next Song cell");
    }

    // --- 49. Automation -------------------------------------------------------
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        for (int s = 0; s < 16; ++s) put (a, s, 60, 0.8f);
        auto play = [&] (const LiveMods& m) { return playWithInput (*p, {}, 3.95, 512, m); };
        auto notes = [] (const std::vector<Played>& v) { int n = 0; for (const auto& e : v) if (e.m.isNoteOn()) ++n; return n; };
        const auto plain = onsText (play ({}));

        LiveMods m; m.semis = 5;
        CHECK (onsText (play (m)).find (":60") == std::string::npos && notes (play (m)) == 16, "automation: transpose");
        m = {}; m.degrees = 2;
        CHECK (onsText (play (m)).find ("0.00:64") == 0, "automation: transpose in key, C to E");

        int last = 0; std::string lastText;
        for (float d : { 0.0f, 0.1f, 0.25f, 0.4f, 0.55f, 0.7f, 0.85f, 1.0f })
        {
            m = {}; m.density = d;
            const auto v = play (m);
            CHECK (notes (v) >= last, "automation: more density never plays fewer notes");
            CHECK (onsText (v) == onsText (play (m)), "automation: density picks the same notes every time");
            if (last == 0 && notes (v) > 0) CHECK (onsText (v).find ("0.00:") == 0, "automation: the downbeat comes in first");
            last = notes (v); lastText = onsText (v);
            if (d == 0.0f) CHECK (last == 0, "automation: density 0 is silence");
            if (d == 0.55f) CHECK (last > 2 && last < 16, "automation: half density is some of them: " + lastText);
        }
        CHECK (lastText == plain, "automation: density 100 is the pattern as written");

        m = {}; m.chance = 0.0f;
        CHECK (notes (play (m)) == 0, "automation: chance 0");
        m = {}; m.swing = 0.5f;
        CHECK (onsText (play (m)) != plain, "automation: swing moves the off steps");
        a.microTiming = 0.5f;
        const auto written = onsText (play ({}));
        a.microTiming = 0.0f;
        CHECK (onsText (play (m)) == written, "automation: added swing is the same swing");
        m = {}; m.velocity = 0.5f; m.length = 0.5f;
        const auto v = play (m); const auto w = play ({});
        auto first = [] (const std::vector<Played>& e, bool on) { for (const auto& x : e) if (on ? x.m.isNoteOn() : (x.m.isNoteOff() && x.at > 0.0)) return x; return e.front(); };
        CHECK (std::abs (first (v, true).m.getVelocity() * 2 - first (w, true).m.getVelocity()) <= 1, "automation: velocity");
        CHECK (std::abs (first (v, false).at * 2.0 - first (w, false).at) < 0.001, "automation: note length");

        put (p->acts[2], 0, 72); p->acts[2].mode = Mode::Mono;
        m = {}; m.act = 2;
        CHECK (onsText (play (m)) == "0.00:72 ", "automation: play Act C: " + onsText (play (m)));
    }

    // --- 50. External clock: one tick every 1/24, first one on the start -----
    for (int bs : { 64, 441, 512 })
    {
        auto p = std::make_unique<Project>();
        Sequencer seq (*p);
        seq.prepareToPlay (44100.0);
        FakePlayHead ph;
        juce::MidiBuffer out, in, ext;
        int ticks = 0; bool atStart = false;
        for (int t = 0; t < 22050 * 4; t += bs)
        {
            ph.ppq = t / 22050.0; out.clear(); ext.clear();
            seq.processBlock (out, juce::jmin (bs, 22050 * 4 - t), &ph, 0.0, false, in, &ext);
            for (const auto meta : ext) if (meta.getMessage().isMidiClock()) { ++ticks; if (t == 0 && meta.samplePosition == 0) atStart = true; }
        }
        CHECK (ticks == 96 && atStart, "clock: 96 ticks in four beats at buffer " + std::to_string (bs) + ", got " + std::to_string (ticks));
    }

    // --- 52. Step lengths and skips ------------------------------------------
    auto ons = [] (Project& project, double quarters, int bs = 512)
    { return onsText (playWithInput (project, {}, quarters, bs)); };
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 4);
        for (int s = 0; s < 4; ++s) put (a, s, 60 + s).gate = 1.0f;
        lock (a, 1, plock_id::ticks, 3.0f);
        for (int bs : { 64, 512, 1024 })
            CHECK (ons (*p, 1.7, bs) == "0.00:60 0.25:61 1.00:62 1.25:63 1.50:60 ", "a step three long: " + ons (*p, 1.7, bs));
        double held = 0;
        for (const auto& n : playLive (*p, 1.4, 512)) if (n.pitch == 61) held = n.off - n.on;
        CHECK (std::abs (held - 0.75) < 0.002, "its note is three long too: " + std::to_string (held));
        CHECK (midiexport::polymeterCycleSteps (a) == 6, "the export is six steps");

        a.steps[1].pLocks.clear();
        lock (a, 3, plock_id::skip, 2.0f);
        CHECK (ons (*p, 2.0) == "0.00:60 0.25:61 0.50:62 0.75:63 1.00:60 1.25:61 1.50:62 1.75:60 ", "skipped every other pass: " + ons (*p, 2.0));
        CHECK (midiexport::polymeterCycleSteps (a) == 7, "4 + 3 steps");
        a.transportMode = TransportMode::Reverse;
        CHECK (ons (*p, 1.75) == "0.00:63 0.25:62 0.50:61 0.75:60 1.00:62 1.25:61 1.50:60 ", "skips in reverse: " + ons (*p, 1.75));
        a.transportMode = TransportMode::Forward;

        for (auto& s : a.steps) { s.pLocks.clear(); s.pLocks.push_back ({ plock_id::skip, 1.0f }); }
        CHECK (ons (*p, 1.0) == "0.00:60 0.25:61 0.50:62 0.75:63 ", "everything skipped plays everything");
        for (auto& s : a.steps) s.pLocks.clear();

        // A Block that restarts the Act while a long step is still going.
        lock (a, 3, plock_id::ticks, 8.0f);
        p->blockSequencerEnabled = true;
        setupQuarterBlock (p->blocks[0], 2, 0);
        auto harness = [&] (int bs)
        {
            auto seqStore = std::make_unique<Sequencer> (*p);
            auto& seq = *seqStore; seq.prepareToPlay (44100.0); FakePlayHead ph; juce::MidiBuffer out, in; std::vector<Played> v;
            for (juce::int64 t = 0; t < 22050 * 4; t += bs)
            {
                ph.ppq = (double) t / 22050.0; out.clear(); seq.setCurrentBlockIndex (0);
                seq.processBlock (out, bs, &ph, 0.0, false, in, nullptr);
                for (const auto m : out) if (t + m.samplePosition < 22050 * 4 - 8) v.push_back ({ (double) (t + m.samplePosition) / 22050.0, m.getMessage() });
            }
            return onsText (v);
        };
        for (int bs : { 100, 512, 4096 })
            CHECK (harness (bs) == "0.00:60 0.25:61 0.50:62 0.75:63 2.00:60 2.25:61 2.50:62 2.75:63 ", "restart under a long step: " + harness (bs));

        // Another Act's first step keeps its beat when it wants to be early.
        auto& b = p->acts[1];
        b.mode = Mode::Mono; b.length = 4; b.seqRateDivision = 16;
        put (b, 0, 72); b.steps[0].timingNudge = -0.4f;
        p->blocks[0].cells[1].actIndex = 1;
        a.steps[3].pLocks.clear();
        for (int bs : { 100, 512, 4096 })
            CHECK (harness (bs) == "0.00:60 0.25:61 0.50:62 0.75:63 1.00:72 2.00:60 2.25:61 2.50:62 2.75:63 3.00:72 ", "early first step of a new Act: " + harness (bs));
    }

    // --- 53. Build-ups --------------------------------------------------------
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 4);
        put (a, 0, 60, 0.5f);
        lock (a, 0, plock_id::accDeg, 1.0f); lock (a, 0, plock_id::accLimit, 2.0f);
        CHECK (ons (*p, 5.0) == "0.00:60 1.00:62 2.00:64 3.00:60 4.00:62 ", "build-up wraps: " + ons (*p, 5.0));
        a.steps[0].pLocks.push_back ({ plock_id::accMode, 1.0f });
        CHECK (ons (*p, 5.0) == "0.00:60 1.00:62 2.00:64 3.00:62 4.00:60 ", "build-up turns round");
        a.steps[0].pLocks.back().value = 2.0f;
        CHECK (ons (*p, 5.0) == "0.00:60 1.00:62 2.00:64 3.00:64 4.00:64 ", "build-up stops");
        CHECK (midiexport::polymeterCycleSteps (a) == 12, "export covers the build-up");
        a.steps[0].trig.type = TrigConditionType::Ratio; a.steps[0].trig.ratioN = 1; a.steps[0].trig.ratioM = 2;
        CHECK (ons (*p, 5.0) == "0.00:60 2.00:62 4.00:64 ", "only plays count: " + ons (*p, 5.0));
        a.steps[0].trig = {}; a.steps[0].pLocks.clear();
        lock (a, 0, plock_id::accVel, 0.25f); lock (a, 0, plock_id::accLimit, 4.0f);
        const auto v = playLive (*p, 2.5, 512);
        CHECK (v.size() == 3 && v[0].vel == 64 && std::abs (v[1].vel - 95) <= 1 && v[2].vel == 127, "velocity builds up");

        // A Block restarting the same Act does not start the build-up again.
        a.steps[0].pLocks.clear(); lock (a, 0, plock_id::accDeg, 1.0f); lock (a, 0, plock_id::accLimit, 7.0f);
        Harness h; h.project.songModeEnabled = false; h.project.acts[0] = a;
        setupQuarterBlock (h.project.blocks[0], 1, 0);
        h.start();
        const auto by = h.noteOnsByPitchTo (2.9);
        CHECK (by.count (60) == 1 && by.count (62) == 1 && by.count (64) == 1, "build-up runs across Block cells");
    }

    // --- 54. Otherwise and listening -------------------------------------------
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 4);
        put (a, 0, 60, 0.8f);
        a.steps[0].trig.type = TrigConditionType::First;
        lock (a, 0, plock_id::elseDeg, 2.0f); lock (a, 0, plock_id::elseVel, 0.5f);
        const auto v = playLive (*p, 1.5, 512);
        CHECK (v.size() == 2 && v[0].pitch == 60 && v[1].pitch == 64 && std::abs (v[1].vel * 2 - v[0].vel) <= 1, "otherwise: another note, softer");
        a.steps[0].trig = {}; a.steps[0].notes[0].probability = 0.0f;
        CHECK (ons (*p, 1.5) == "0.00:64 1.00:64 ", "otherwise when a note's own chance fails");

        auto& d = soloAct (*p, Mode::Drum, 4);
        for (auto& st : d.steps) st = {};
        put (d, 0, 36); put (d, 1, 42); put (d, 3, 38);
        d.drum.lanes.clear();
        for (int note : { 36, 42, 38, 46 }) { DrumLane l; l.midiNote = note; d.drum.lanes.push_back (l); }
        d.steps[0].trig.type = TrigConditionType::Ratio; d.steps[0].trig.ratioN = 1; d.steps[0].trig.ratioM = 2;
        d.steps[1].trig.type = TrigConditionType::Played; d.steps[1].trig.ratioN = 36; d.steps[1].trig.ratioM = 1;
        for (int bs : { 64, 1024 })
            CHECK (ons (*p, 2.0, bs) == "0.00:36 0.25:42 0.75:38 1.75:38 ", "hat only after a kick that played: " + ons (*p, 2.0, bs));
        d.steps[1].trig.type = TrigConditionType::NotPlayed;
        CHECK (ons (*p, 2.0) == "0.00:36 0.75:38 1.25:42 1.75:38 ", "hat only without the kick: " + ons (*p, 2.0));
        d.steps[1].trig.ratioN = -1; d.steps[3].trig.type = TrigConditionType::Played; d.steps[3].trig.ratioN = -1; d.steps[3].trig.ratioM = 2;
        CHECK (ons (*p, 2.0) == "0.00:36 1.25:42 1.75:38 ", "any note, two steps back: " + ons (*p, 2.0));
        d.steps[1].trig = {}; d.steps[3].trig = {}; d.drum.lanes[0].length = 3;
        d.steps[0].trig = {}; d.steps[1].trig.type = TrigConditionType::Played; d.steps[1].trig.ratioN = 36; d.steps[1].trig.ratioM = 1;
        CHECK (ons (*p, 2.6).find ("0.25:42") != std::string::npos && ons (*p, 2.6).find ("1.25:42") == std::string::npos, "listening across lanes of their own length: " + ons (*p, 2.6));
        d.drum.lanes[0].length = 0; d.steps[1].trig = {};
        d.steps[0].trig.type = TrigConditionType::Fill; lock (d, 0, plock_id::elsePitch, 46.0f);
        CHECK (ons (*p, 1.0) == "0.00:46 0.25:42 0.75:38 ", "otherwise: another drum: " + ons (*p, 1.0));
        checkExportMatches (*p, 1.0, "otherwise instead of a fill");
    }

    // --- 55. Strum and ornaments ------------------------------------------------
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Poly, 8);
        for (int n : { 60, 64, 67 }) put (a, 4, n).gate = 1.0f;
        lock (a, 4, plock_id::strum, 0.5f);
        auto v = playLive (*p, 1.9, 512); sortNotes (v);
        CHECK (v.size() == 3 && v[0].pitch == 60 && std::abs (v[1].on - 1.0625) < 0.001 && std::abs (v[2].on - 1.125) < 0.001
               && std::abs (v[0].off - v[2].off) < 0.001, "strum up, ending together");
        a.steps[4].pLocks[0].value = -0.5f;
        CHECK (ons (*p, 1.9).substr (5, 2) == "67", "strum down: " + ons (*p, 1.9));

        auto& m = soloAct (*p, Mode::Mono, 8);
        for (auto& st : m.steps) st = {};
        put (m, 4, 60).gate = 1.0f;
        lock (m, 4, plock_id::orn, (float) (int) Ornament::Flam); lock (m, 4, plock_id::ornSize, 0.5f);
        for (int bs : { 33, 512 })
        {
            v = playLive (*p, 1.9, bs);
            CHECK (v.size() == 2 && std::abs (v[0].on - (1.0 - 0.19 * 0.25)) < 0.001 && std::abs (v[1].on - 1.0) < 0.001 && v[0].vel < v[1].vel,
                   "a flam leads into the beat");
        }
        m.steps[4].pLocks[0].value = (float) (int) Ornament::RunUp;
        v = playLive (*p, 1.9, 512);
        CHECK (v.size() == 4 && v[0].pitch == 55 && v[1].pitch == 57 && v[2].pitch == 59 && v[3].pitch == 60 && std::abs (v[3].on - 1.0) < 0.001, "run-up");
        m.steps[4].pLocks[0].value = (float) (int) Ornament::Turn;
        v = playLive (*p, 1.9, 512);
        CHECK (v.size() == 4 && v[0].pitch == 62 && v[1].pitch == 60 && v[2].pitch == 59 && v[3].pitch == 60 && std::abs (v[3].off - 1.25) < 0.001, "turn");
        m.steps[4].pLocks[0].value = (float) (int) Ornament::Trill;
        v = playLive (*p, 1.9, 512);
        CHECK (v.size() == 4 && v[1].pitch == 62 && v[2].pitch == 60, "trill");
        m.steps[4].pLocks[0].value = (float) (int) Ornament::Echo;
        v = playLive (*p, 2.9, 512);
        CHECK (v.size() == 4 && v[0].vel > v[1].vel && v[1].vel > v[2].vel && v[2].vel > v[3].vel, "echo");
        // Bounce: gaps and hits shrink by a quarter each time, all within the span.
        m.steps[4].pLocks[0].value = (float) (int) Ornament::Bounce;
        const float sizeBefore = m.steps[4].pLocks[1].value;
        for (const auto& [size, span] : { std::pair { 0.25f, 1.0 }, std::pair { 0.75f, 2.0 } })
        {
            m.steps[4].pLocks[1].value = size;
            v = playLive (*p, 3.0 - 0.01, 64);
            while (! v.empty() && v.back().on > 1.0 + span) v.pop_back();       // the next pass
            bool falls = v.size() >= 5 && std::abs (v[0].on - 1.0) < 0.001;
            for (size_t i = 2; i < v.size(); ++i)
                falls = falls && std::abs ((v[i].on - v[i - 1].on) - 0.75 * (v[i - 1].on - v[i - 2].on)) < 0.002 && v[i].vel < v[i - 1].vel && v[i - 1].off <= v[i].on + 1e-6;
            CHECK (falls && std::abs (v[1].on - v[0].on - 0.25 * span) < 0.001 && v.back().on < 1.0 + span, "bounce over " + std::to_string (span) + " beats: " + std::to_string (v.size()) + " hits");
        }
        checkExportMatches (*p, 2.0, "bounce");
        m.steps[4].pLocks[1].value = sizeBefore;
        // An echo due just when its note slides on to the same key, at sample
        // positions that round either way: the slide still wins.
        {
            auto q = std::make_unique<Project> (*p);
            auto& e = q->acts[0];
            e.steps[4].pLocks[0].value = (float) (int) Ornament::Echo;
            e.steps[4].pLocks[1].value = 0.2f;                       // one step apart
            e.steps[4].notes[0].slide = true;
            e.steps[5] = {}; e.steps[5].notes.push_back (e.steps[4].notes[0]);
            e.steps[5].notes[0].slide = false;
            for (int bs : { 64, 128, 500, 512, 1024 })
            {
                v = playLive (*q, 1.95, bs);      // the echoes after the slide still sound
                CHECK (v.size() == 3 && std::abs (v[0].on - 1.0) < 0.001 && v[0].off > 1.3, "echo under a slide, buffer " + std::to_string (bs) + ": " + std::to_string (v.size()) + " notes, off " + (v.empty() ? std::string ("-") : std::to_string (v[0].off)));
            }
            checkExportMatches (*q, 1.95, "echo under a slide");
        }
        // On the very first step there is no earlier: the note keeps its beat.
        m.steps[0] = m.steps[4]; m.steps[4] = {};
        m.steps[0].pLocks[0].value = (float) (int) Ornament::Flam;
        v = playLive (*p, 2.5, 512);
        CHECK (v.size() == 3 && v[0].on == 0.0 && std::abs (v[1].on - (2.0 - 0.19 * 0.25)) < 0.001 && std::abs (v[2].on - 2.0) < 0.001,
               "flam on step 1: left out at the start, there from then on");
    }

    // --- 56. Note order ----------------------------------------------------------
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 4);
        for (int s = 0; s < 4; ++s) put (a, s, 60 + s);
        lock (a, 1, plock_id::move, 1.0f);              // 60 60 61 62 | 63 63 60 61 | ...
        CHECK (ons (*p, 2.0) == "0.00:60 0.25:60 0.50:61 0.75:62 1.00:63 1.25:63 1.50:60 1.75:61 ", "repeat a pitch: " + ons (*p, 2.0));
        CHECK (midiexport::polymeterCycleSteps (a) == 16, "export: until the pitches line up");
        a.steps[1].pLocks[0].value = 2.0f;              // back one
        CHECK (ons (*p, 1.0) == "0.00:60 0.25:63 0.50:60 0.75:61 ", "back one: " + ons (*p, 1.0));
        a.steps[1].pLocks[0].value = 3.0f;              // skip two
        CHECK (ons (*p, 1.0) == "0.00:60 0.25:63 0.50:60 0.75:61 ", "skip two: " + ons (*p, 1.0));
        a.steps[1].pLocks[0].value = 4.0f;              // start again
        CHECK (ons (*p, 2.0) == "0.00:60 0.25:60 0.50:61 0.75:62 1.00:63 1.25:60 1.50:61 1.75:62 ", "start again: " + ons (*p, 2.0));
    }

    // --- 57. Shapes, glides, channel and program ----------------------------------
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 8);
        put (a, 0, 60).gate = 1.0f; a.steps[0].notes[0].lengthSteps = 4;
        put (a, 4, 62);
        lock (a, 0, plock_id::shape, (float) (int) NoteShape::Rise); lock (a, 0, plock_id::shapeAmt, 0.5f);
        auto ev = playWithInput (*p, {}, 1.9, 512);
        double lastBend = -1, prev = 8192; bool rising = true, centred = false; int n = 0;
        for (const auto& e : ev)
            if (e.m.isPitchWheel())
            {
                const int v = e.m.getPitchWheelValue();
                if (e.at < 0.999) { rising = rising && v >= prev; prev = v; lastBend = v; ++n; }
                else if (v == 8192) centred = std::abs (e.at - 1.0) < 0.001;
            }
        CHECK (n > 60 && rising && lastBend > 12000 && centred, "a rising bend as long as its note, centred by the next: " + std::to_string (n));

        a.steps[0].pLocks.clear();
        a.ccLanes[0].cc = 74; a.ccLanes[0].values[0] = 0; a.ccLanes[0].values[4] = 100; a.ccLanes[0].glide = true;
        ev = playWithInput (*p, {}, 1.9, 512);
        int half = -1, top = -1, down = -1;
        for (const auto& e : ev)
            if (e.m.isController())
            {
                if (e.at <= 0.5) half = e.m.getControllerValue();
                if (e.at <= 1.001) top = e.m.getControllerValue();
                if (e.at <= 1.5) down = e.m.getControllerValue();
            }
        CHECK (std::abs (half - 50) <= 2 && top == 100 && std::abs (down - 50) <= 2, "a CC lane glides: " + std::to_string (half) + " " + std::to_string (top) + " " + std::to_string (down));
        auto ccAt = [&] (double t) { int v = -1; for (const auto& e : ev) if (e.m.isController() && e.at <= t + 0.0005) v = e.m.getControllerValue(); return v; };
        const auto mf = midiexport::exportAct (*p, 0, 120.0);
        int checked = 0; bool same = true;
        for (const auto* e : *mf.getTrack (1))
            if (e->message.isController())
            {
                const double t = e->message.getTimeStamp() / midiexport::kTicksPerQuarter;
                if (t < 1.85) { ++checked; same = same && std::abs (ccAt (t) - e->message.getControllerValue()) <= 2; }
            }
        CHECK (checked > 60 && same, "the export glides the same way");
        a.ccLanes[0] = CcLane{};

        lock (a, 4, plock_id::channel, 5.0f); lock (a, 4, plock_id::program, 12.0f);
        ev = playWithInput (*p, {}, 3.9, 512);
        int programs = 0; bool order = false;
        for (size_t i = 0; i < ev.size(); ++i)
            if (ev[i].m.isProgramChange())
            {
                ++programs;
                for (size_t k = i + 1; k < ev.size(); ++k)
                    if (ev[k].m.isNoteOn()) { order = ev[k].m.getChannel() == 5 && ev[k].m.getNoteNumber() == 62; break; }
            }
        CHECK (programs == 1 && order, "a program change once, before its note on channel 5");
        a.steps[4].pLocks.clear();

        // Velocity slides between two locked steps.
        for (auto& st : a.steps) st = {};
        for (int s = 0; s < 5; ++s) put (a, s, 60 + s);
        lock (a, 0, plock_id::velocity, 0.2f); lock (a, 0, plock_id::glide, 1.0f); lock (a, 4, plock_id::velocity, 1.0f);
        const auto v = playLive (*p, 1.2, 512);
        CHECK (v.size() == 5 && std::abs (v[1].vel - 51) <= 1 && std::abs (v[2].vel - 76) <= 1 && std::abs (v[3].vel - 102) <= 1, "velocity slides to the next lock");

        // An LFO on pitch moves in scale steps.
        for (auto& st : a.steps) st = {};
        for (int s = 0; s < 8; ++s) put (a, s, 60);
        a.lfos[0].depth = 1.0f; a.lfos[0].synced = false; a.lfos[0].rateHz = 0.5f; a.lfos[0].internalTargetParamID = lfo_target::pitch;
        std::map<int, int> seen;
        for (const auto& x : playLive (*p, 4.0, 512)) ++seen[x.pitch];
        bool inKey = true;
        for (const auto& [pitch, count] : seen) { const int pc = pitch % 12; inKey = inKey && (pc == 0 || pc == 2 || pc == 4 || pc == 5 || pc == 7 || pc == 9 || pc == 11); }
        CHECK (seen.size() > 3 && inKey, "LFO on pitch stays in the scale: " + std::to_string (seen.size()) + " pitches");
    }

    // --- 58. What you hear is what you drag out, with all of it at once -----------
    for (int seed = 0; seed < 150 * more; ++seed)
    {
        if (notMine (seed)) continue;
        juce::Random r (9000 + seed);
        auto p = std::make_unique<Project>();
        const Mode mode = seed % 3 == 0 ? Mode::Mono : seed % 3 == 1 ? Mode::Poly : Mode::Drum;
        auto& a = soloAct (*p, mode, 5 + r.nextInt (12));
        a.transportMode = (TransportMode) r.nextInt (4);
        a.microTiming   = r.nextBool() ? r.nextFloat() : 0.0f;
        const int kit[] { 36, 38, 42, 46 };
        for (int s = 0; s < a.length; ++s)
        {
            if (s > 0 && r.nextInt (3) == 0) continue;
            const int count = mode == Mode::Mono ? 1 : 1 + r.nextInt (3);
            for (int k = 0; k < count; ++k)
            {
                const float vel = 0.3f + 0.6f * r.nextFloat();      // on its own line: compilers differ in the order of arguments
                auto& n = put (a, s, mode == Mode::Drum ? kit[k] : 48 + 5 * k + r.nextInt (5), vel);
                n.gate = 0.2f + 0.75f * r.nextFloat();
                n.slide = mode == Mode::Mono && r.nextInt (4) == 0;
                if (mode != Mode::Drum && r.nextInt (4) == 0) n.lengthSteps = 1 + r.nextInt (3);
            }
            if (r.nextInt (4) == 0) a.steps[(size_t) s].ratchetCount = 2 + r.nextInt (3);
            if (mode == Mode::Drum && r.nextInt (3) == 0)
                for (auto& n : a.steps[(size_t) s].notes) n.repeats = (juce::int8) r.nextInt (6);
            if (s > 0 && r.nextInt (4) == 0) a.steps[(size_t) s].timingNudge = r.nextFloat() * 0.8f - 0.4f;
        }
        a.drum.lanes.clear();
        for (int note : kit) { DrumLane l; l.midiNote = note; a.drum.lanes.push_back (l); }
        if (mode == Mode::Drum && r.nextBool()) { a.drum.lanes[0].length = 3; a.drum.lanes[1].rateNum = 3; a.drum.lanes[1].rateDen = 2; }
        if (mode != Mode::Drum && r.nextInt (3) == 0) a.loops.pitchLen = 3;
        randomStepFx (a, r, true);
        // Several times round, so that skips and build-ups have moved on. Grace
        // notes of the next pass begin just before the end.
        p->polyphonyCap = 64;                  // a limit for the synth: files do not have it
        checkExportMatches (*p, juce::jmin (12.0, midiexport::polymeterCycleSteps (a) / 4.0) - 0.1, ("everything, seed " + std::to_string (seed)).c_str());
    }

    // --- 59. The most expensive Act there is still leaves the audio thread room ---
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Poly, 64);
        a.transportMode = TransportMode::Random;
        a.seqRateDivision = 32;
        for (int s = 0; s < 64; ++s)
        {
            for (int k = 0; k < 3; ++k) put (a, s, 48 + s % 12 + 4 * k);
            const int every[] { 0, 2, 3, 4, 6, 8 };
            lock (a, s, plock_id::skip, (float) every[s % 6]);
            lock (a, s, plock_id::move, (float) (s % 4));
        }
        a.loops.pitchLen = 7; a.loops.velLen = 5;
        for (int v = 0; v < 3; ++v) { a.canon[(size_t) v].on = true; a.canon[(size_t) v].delaySteps = 3 + v; a.canon[(size_t) v].reverse = v == 1; }
        p->blockSequencerEnabled = false; p->songModeEnabled = false;
        for (bool developing : { false, true })
        {
        if (developing)
        {
            a.motion.drift = 0.7f; a.motion.density = 0.5f; a.motion.turn = 3;
            for (auto& rule : a.motion.rules) rule = { 2, PassAction::Shuffle, PassWhere::All };
        }
        auto seqStore = std::make_unique<Sequencer> (*p);
        auto& seq = *seqStore; seq.prepareToPlay (44100.0); FakePlayHead ph; juce::MidiBuffer out, in;
        double total = 0, worst = 0;
        const int blocks = 400;
        for (int b = 0; b < blocks; ++b)
        {
            ph.ppq = b * 256.0 / 22050.0; out.clear(); seq.setCurrentBlockIndex (0);
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            seq.processBlock (out, 256, &ph, 0.0, false, in, nullptr);
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            total += ms; worst = std::max (worst, ms);
        }
        std::cout << "worst Act, 256 samples (5.8 ms): average " << total / blocks << " ms, longest " << worst << " ms\n";
        CHECK (total / blocks < 2.0, "the heaviest Act keeps up");     // unoptimised build
        }
    }

    // --- 60. Export as heard: conditions, locked chance and LFOs ------------
    auto liveAct = [] (Mode mode)
    {
        auto p = std::make_unique<Project>();
        auto& a = p->acts[0];
        a.mode = mode; a.length = 16; a.seqRateDivision = 16;
        p->blockSequencerEnabled = false; p->songModeEnabled = false;
        return p;
    };
    {
        auto p = liveAct (Mode::Mono);
        auto& a = p->acts[0];
        for (int s = 0; s < 16; ++s) { Note n; n.pitch = 48 + s; n.gate = 0.5f; a.steps[(size_t) s].notes = { n }; }
        a.steps[4].trig.type = TrigConditionType::Ratio; a.steps[4].trig.ratioN = 1; a.steps[4].trig.ratioM = 2;
        for (int s = 8; s < 16; ++s) { a.steps[(size_t) s].trig.type = TrigConditionType::Percent; a.steps[(size_t) s].trig.percent = 50.0f; }
        a.chanceSeed = 77; a.chanceLoop = 4;
        a.lfos[0].depth = 1.0f; a.lfos[0].midiCCNumber = 74; a.lfos[0].midiCCChannel = 1; a.lfos[0].rateDivision = 1;
        AsHeard how; how.passes = 4;
        const auto take = renderAsHeard (*p, how);
        CHECK (std::abs (take.length - 16.0) < 1.0e-9, "4 passes of a bar are 4 bars");
        auto live = playLive (*p, 17.0, 256);
        live.erase (std::remove_if (live.begin(), live.end(), [] (const PlayedNote& n) { return n.on > 15.99; }), live.end());
        sortNotes (live);
        const auto heard = played (take);
        const auto why = noteDifference (heard, live, 0.002, 0.004);
        CHECK (why.empty(), "as heard matches playback: " + why);
        CHECK (heard.size() > 40 && heard.size() < 62, "conditions and chance leave notes out: " + std::to_string (heard.size()));
        int fours = 0, ccs = 0;
        for (const auto& n : heard) fours += n.pitch == 52;
        for (const auto& e : take.events) ccs += (e.status & 0xf0) == 0xb0 && e.d1 == 74;
        CHECK (fours == 2, "a 1:2 step plays in 2 of 4 passes");
        CHECK (ccs > 50, "the LFO's controller is in it: " + std::to_string (ccs));
        const auto again = noteDifference (heard, played (throughFile (take)), 0.001, 0.001);
        CHECK (again.empty(), "and survives the file: " + again);
        how.bpm = 93.7;
        CHECK (noteDifference (heard, played (renderAsHeard (*p, how)), 0.001, 0.001).empty(), "at any tempo");
        how.bars = barGridFor (3, 4);
        CHECK (std::abs (renderAsHeard (*p, how).length - 16.0) < 1.0e-9, "passes are the Act's own length");
    }

    // --- 61. As heard: Block passes and the Song once through ---------------
    {
        auto p = liveAct (Mode::Mono);
        for (int i = 0; i < 2; ++i)
        {
            auto& a = p->acts[(size_t) i];
            a.mode = Mode::Mono; a.length = 16;
            Note n; n.pitch = 60 + i; a.steps[0].notes = { n };
        }
        for (int b = 0; b < 2; ++b)
        {
            auto& blk = p->blocks[(size_t) b];
            blk.length = 2; blk.seqRateDivision = 1;
            blk.cells[0].actIndex = b; blk.cells[1].actIndex = 1 - b;
        }
        AsHeard how; how.scope = AsHeard::Block; how.passes = 3;
        auto t = renderAsHeard (*p, how);
        CHECK (std::abs (t.length - 24.0) < 1.0e-9 && played (t).size() == 6, "a Block three times round");
        p->song.length = 3; p->song.loopStart = 0; p->song.loopEnd = 2;
        p->song.cells[0].blockIndex = 0; p->song.cells[1].blockIndex = 1; p->song.cells[1].cycleCount = 2;
        p->song.cells[2].blockIndex = 0; p->song.cells[2].explicitBars = 1;
        how.scope = AsHeard::Song;
        t = renderAsHeard (*p, how);
        CHECK (std::abs (t.length - 28.0) < 1.0e-9, "the Song once: 2 + 4 + 1 bars, got " + std::to_string (t.length / 4.0));
        CHECK (played (t).size() == 7, "one note per bar");
    }

    // --- 62. The last bars played -------------------------------------------
    for (int bs : { 64, 512, 1000 })
    {
        const std::string at = " (buffer " + std::to_string (bs) + ")";
        auto p = liveAct (Mode::Mono);
        auto& a = p->acts[0];
        a.length = 64;
        for (int s = 0; s < 64; s += 2) { Note n; n.pitch = 40 + s; n.gate = 0.5f; a.steps[(size_t) s].notes = { n }; }
        auto seq = std::make_unique<Sequencer> (*p);
        seq->prepareToPlay (44100.0);
        FakePlayHead ph;
        CHECK (seq->getPlayedLog().barsHeld() == 0, "nothing played yet");
        playThrough (*seq, ph, 13.0, bs);
        CHECK (seq->getPlayedLog().barsHeld() == 3, "3 whole bars held" + at);
        auto two = lastBars (*seq, 2);
        CHECK (std::abs (two.length - 8.0) < 1.0e-9, "two bars long" + at);
        auto n = played (two);
        CHECK (n.size() == 16 && n.front().pitch == 56 && std::abs (n.front().on) < 0.002 && n.back().pitch == 86, "bars 2 and 3" + at);

        // A note tried out on the grid is not part of the performance.
        seq->queueAuditionNote (1, 5, 0.8f);
        playThrough (*seq, ph, 4.0, bs);
        for (const auto& x : played (lastBars (*seq, 1))) CHECK (x.pitch != 5, "auditioned notes stay out" + at);

        // Stopping keeps it, a short false start does not lose it.
        ph.playing = false; playThrough (*seq, ph, 1.0, bs);
        CHECK (seq->getPlayedLog().barsHeld() == 5, "stopped in bar 5: it counts" + at);
        ph.ppq = 0.0; ph.playing = true; playThrough (*seq, ph, 0.4, bs);
        ph.playing = false; playThrough (*seq, ph, 1.0, bs);
        CHECK (seq->getPlayedLog().barsHeld() == 5, "a false start is passed over" + at);

        // From the middle of a bar: bars stay bars.
        ph.ppq = 6.0; ph.playing = true; playThrough (*seq, ph, 6.5, bs);
        auto mid = lastBars (*seq, 1);
        n = played (mid);
        CHECK (n.size() == 8 && n.front().pitch == 72 && std::abs (n.front().on) < 0.002, "bar 3 after starting in bar 2" + at);

        // Host cycle: the bars go on counting.
        a.length = 16; ph.ppq = 0.0; ph.playing = false; playThrough (*seq, ph, 0.5, bs);
        ph.ppq = 0.0; ph.playing = true; ph.loopStart = 0.0; ph.loopEnd = 4.0;
        playThrough (*seq, ph, 16.2, bs, 4.0);
        n = played (lastBars (*seq, 4));
        CHECK (n.size() == 32, "4 passes of a one-bar cycle: " + std::to_string (n.size()) + at);
        for (size_t i = 0; i < n.size(); ++i)
            CHECK (std::abs (n[i].on - (double) i * 0.5) < 0.004, "in time across the cycle" + at);
    }
    {   // The ring goes round: never more than it holds, still whole bars.
        auto p = liveAct (Mode::Mono);
        for (auto& s : p->acts[0].steps) { Note n; n.gate = 0.4f; s.notes = { n }; s.ratchetCount = 8; }
        for (int i = 0; i < 4; ++i) { auto& l = p->acts[0].lfos[(size_t) i]; l.depth = 1.0f; l.midiCCNumber = 20 + i; l.rateDivision = 16; }
        auto seq = std::make_unique<Sequencer> (*p);
        seq->prepareToPlay (44100.0);
        FakePlayHead ph;
        playThrough (*seq, ph, 800.0, 1024);
        const int held = seq->getPlayedLog().barsHeld();
        CHECK (held > 8 && held < 200, "the log keeps the latest bars: " + std::to_string (held));
        const auto t = lastBars (*seq, 100000);
        CHECK (std::abs (t.length - held * 4.0) < 1.0e-9 && (int) played (t).size() == held * 128, "all of them whole");
    }

    // --- 63. MIDI in: what goes out comes back in ----------------------------
    {
        juce::Random r (4242);
        int left = 0, sameRate = 0;
        for (int round = 0; round < 120; ++round)
        {
            auto p = liveAct (round % 3 == 0 ? Mode::Drum : round % 3 == 1 ? Mode::Mono : Mode::Poly);
            auto& a = p->acts[0];
            const int rates[] { 16, 8, 24, 32 };
            a.seqRateDivision = rates[r.nextInt (4)];
            a.length = (1 + r.nextInt (2)) * a.seqRateDivision;
            if (a.length > 64) a.length = 64;
            if (a.mode == Mode::Drum)
                for (int d : { 36, 38, 42 }) { DrumLane l; l.midiNote = d; a.drum.lanes.push_back (l); }
            for (int s = 0; s < a.length; ++s)
            {
                auto& st = a.steps[(size_t) s];
                if (s > 0 && s < a.length - 1 && r.nextInt (3) == 0) continue;
                const int voices = a.mode == Mode::Mono ? 1 : 1 + r.nextInt (3);
                for (int v = 0; v < voices; ++v)
                {
                    Note n;
                    n.pitch = a.mode == Mode::Drum ? (v == 0 ? 36 : v == 1 ? 38 : 42) : 48 + v * 5 + r.nextInt (5);
                    n.velocity = 0.2f + 0.8f * r.nextFloat();
                    n.gate = 0.2f + 0.75f * r.nextFloat();
                    st.notes.push_back (n);
                }
                if (s > 0) st.timingNudge = r.nextInt (2) == 0 ? 0.0f : 0.2f * (r.nextFloat() - 0.5f);
                if (voices == 1 && r.nextInt (6) == 0) st.ratchetCount = 2 + r.nextInt (3);
            }
            AsHeard how; how.passes = 1;
            const auto before = renderAsHeard (*p, how);
            const auto take = throughFile (before);
            auto q = liveAct (a.mode);
            if (a.mode == Mode::Drum) q->acts[0].drum.lanes = a.drum.lanes;
            q->acts[0].seqRateDivision = a.seqRateDivision;
            const auto plan = planImport (take, q->acts[0]);
            sameRate += plan.rate == a.seqRateDivision;
            left += importTake (q->acts[0], take, plan, 0).leftOut;
            how.passes = 1;
            const auto after = renderAsHeard (*q, how);
            const auto why = noteDifference (played (before), played (after), 0.006, 0.02);
            CHECK (why.empty() && plan.acts() == 1 && q->acts[0].mode == a.mode,
                   "round trip " + std::to_string (round) + " at 1/" + std::to_string (a.seqRateDivision) + ": " + why
                   + " (rate " + std::to_string (plan.rate) + ")");
        }
        CHECK (sameRate > 105, "the rate it was written at, nearly always: " + std::to_string (sameRate));
        CHECK (left == 0, "nothing is left out: " + std::to_string (left));
    }

    // --- 64. MIDI in: choosing rate, mode, scale and length ------------------
    {
        auto make = [] (std::vector<gridtheory::TimedNote> notes, double length, BarGrid bars = {})
        {
            Take raw;
            raw.bars = bars;
            for (const auto& n : notes)
            {
                raw.events.push_back ({ n.on,  (juce::uint8) (0x90 | (n.channel - 1)), (juce::uint8) n.pitch, 100, 3 });
                raw.events.push_back ({ n.off, (juce::uint8) (0x80 | (n.channel - 1)), (juce::uint8) n.pitch, 0, 3 });
            }
            std::stable_sort (raw.events.begin(), raw.events.end(), [] (const TimedEvent& x, const TimedEvent& y) { return x.ppq < y.ppq; });
            return cutTake (raw, 0.0, length);
        };
        auto p = liveAct (Mode::Poly);
        auto& a = p->acts[0];
        std::vector<gridtheory::TimedNote> n;
        for (int i = 0; i < 12; ++i) n.push_back ({ i / 3.0, i / 3.0 + 0.2, 1, 60 });
        CHECK (planImport (make (n, 4.0), a).rate == 24 || planImport (make (n, 4.0), a).rate == 12, "triplets get a triplet rate");
        n.clear();
        juce::Random r (9);
        for (int i = 0; i < 16; ++i) { const double t = juce::jmax (0.0, i * 0.25 + 0.05 * (r.nextDouble() - 0.5)); n.push_back ({ t, t + 0.2, 1, 60 + i % 3 }); }
        CHECK (planImport (make (n, 4.0), a).rate == 16, "loose playing stays on 1/16");
        n.clear();
        for (int i = 0; i < 32; ++i) n.push_back ({ i * 0.125, i * 0.125 + 0.1, 1, 60 + i % 5 });
        CHECK (planImport (make (n, 4.0), a).rate == 32, "1/32 notes get 1/32 steps");

        // Chords into a one-note Act make it Poly; its old line is kept.
        a.mode = Mode::Mono;
        Note old; old.pitch = 50; a.steps[3].notes = { old };
        auto chord = make ({ { 0.0, 2.0, 1, 57 }, { 0.0, 2.0, 1, 60 }, { 0.0, 2.0, 1, 64 } }, 4.0);
        auto plan = planImport (chord, a);
        CHECK (plan.mode == Mode::Poly, "chords need Poly");
        importTake (a, chord, plan, 0);
        CHECK (a.steps[0].notes.size() == 3 && a.steps[0].notes[0].lengthSteps == 8 && a.modeStash[(size_t) Mode::Mono][3].notes.size() == 1,
               "three notes, half a bar long, the Mono line stashed");
        CHECK (a.scale == Scale::Major && a.key == 0, "already in C major: scale unchanged");

        // Out of the Act's scale: every note still has a row.
        auto fsharp = make ({ { 0.0, 1.0, 1, 54 }, { 1.0, 2.0, 1, 57 }, { 2.0, 3.0, 1, 61 }, { 3.0, 4.0, 1, 64 }, { 3.5, 4.0, 1, 56 } }, 4.0);
        importTake (a, fsharp, planImport (fsharp, a), 0);
        CHECK (a.key == 6 && a.scale == Scale::NaturalMinor, "F# minor found: key " + std::to_string (a.key));
        auto mess = make ({ { 0.0, 1.0, 1, 60 }, { 1.0, 2.0, 1, 61 }, { 2.0, 3.0, 1, 62 }, { 3.0, 3.5, 1, 63 }, { 3.5, 4.0, 1, 64 } }, 4.0);
        importTake (a, mess, planImport (mess, a), 0);
        CHECK (a.scale == Scale::Chromatic, "no scale fits: chromatic");

        // Channel 10 into an empty Act: drums, with lanes made as needed.
        auto fresh = std::make_unique<Project>();
        auto& d = fresh->acts[1];
        auto beat = make ({ { 0.0, 0.1, 10, 36 }, { 1.0, 1.1, 10, 38 }, { 1.0, 1.1, 10, 76 } }, 4.0);
        plan = planImport (beat, d);
        const int lanes = (int) d.drum.lanes.size();
        CHECK (plan.mode == Mode::Drum, "channel 10 is drums");
        CHECK (importTake (d, beat, plan, 0).notes == 3 && drumLaneIndexForPitch (d, 76) >= 0 && (int) d.drum.lanes.size() > lanes, "a lane for a new drum");

        // Longer than one Act: whole bars each, nothing lost between them.
        n.clear();
        for (int i = 0; i < 24; ++i) n.push_back ({ i * 1.0, i + 0.5, 1, 60 });
        auto song = make (n, 24.0);
        plan = planImport (song, a);
        CHECK (plan.acts() == 2 && plan.stepsPerAct == 64 && plan.barsPerAct() == 4, "6 bars: 4 and 2");
        CHECK (importTake (a, song, plan, 0).notes + importTake (d, song, plan, 1).notes == 24 && a.length == 64 && d.length == 32, "split over two Acts");
        auto waltz = make (n, 24.0, barGridFor (3, 4));
        a.seqRateDivision = 16;
        CHECK (planImport (waltz, a).stepsPerAct == 60, "in 3/4 an Act takes 5 bars");

        // Controllers.
        Take cc = make ({ { 0.0, 1.0, 1, 60 } }, 4.0);
        for (int i = 0; i < 16; ++i) cc.events.push_back ({ i * 0.25, 0xb0, 74, (juce::uint8) (i * 8), 3 });
        std::stable_sort (cc.events.begin(), cc.events.end(), [] (const TimedEvent& x, const TimedEvent& y) { return x.ppq < y.ppq; });
        a.seqRateDivision = 16;
        importTake (a, cc, planImport (cc, a), 0);
        CHECK (a.ccLanes[0].cc == 74 && a.ccLanes[0].values[5] == 40 && a.ccLanes[1].cc == -1, "a controller becomes a lane");

        // Overlaps in a one-note Act come back as slides.
        a = *std::make_unique<Act>(); a.mode = Mode::Mono;
        auto legato = make ({ { 0.0, 0.30, 1, 40 }, { 0.25, 0.45, 1, 43 } }, 4.0);
        plan = planImport (legato, a);
        importTake (a, legato, plan, 0);
        CHECK (plan.mode == Mode::Mono && a.steps[0].notes[0].slide && ! a.steps[1].notes[0].slide && a.slideStyle == kSlideLegato, "legato");

        // Not MIDI, or nothing in it.
        juce::TemporaryFile tmp (".mid");
        Take none;
        CHECK (! takeFromMidiFile (tmp.getFile(), {}, none), "no file");
        tmp.getFile().replaceWithText ("MThd nonsense");
        CHECK (! takeFromMidiFile (tmp.getFile(), {}, none), "not a MIDI file");
        midiexport::writeMidiFile (takeToMidiFile (make ({}, 4.0), "empty"), tmp.getFile());
        CHECK (! takeFromMidiFile (tmp.getFile(), {}, none), "no notes");
        juce::Random junk (3);
        midiexport::writeMidiFile (takeToMidiFile (make (n, 24.0), "x"), tmp.getFile());
        juce::MemoryBlock good; tmp.getFile().loadFileAsData (good);
        for (int i = 0; i < 300; ++i)
        {
            auto bad = good;
            for (int k = 0; k < 6; ++k) bad[(size_t) junk.nextInt ((int) bad.getSize())] = (char) junk.nextInt (256);
            tmp.getFile().replaceWithData (bad.getData(), bad.getSize());
            Take t;
            if (takeFromMidiFile (tmp.getFile(), {}, t)) importTake (a, t, planImport (t, a), 0);
        }
    }

    // --- 65. Turning, paths and directions ----------------------------------
    auto pitchesOf = [] (const std::vector<PlayedNote>& v)
    { std::string t; for (const auto& n : v) t += (t.empty() ? "" : " ") + std::to_string (n.pitch); return t; };
    auto scaleAct = [] (int steps)
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, steps);
        for (int s = 0; s < steps; ++s) put (a, s, 60 + s).gate = 0.5f;
        return p;
    };
    {
        auto p = scaleAct (4);
        auto& a = p->acts[0];
        a.motion.turn = 1;
        CHECK (pitchesOf (playLive (*p, 2.9, 256)) == "60 61 62 63 63 60 61 62 62 63 60 61", "turning: one step later every pass: " + pitchesOf (playLive (*p, 2.9, 256)));
        CHECK (midiexport::polymeterCycleSteps (a) == 16, "exported until it is back");
        checkExportMatches (*p, 4.0, "turning");
        a.motion.turn = 0;
        a.motion.pathOn = true;
        a.motion.path[0] = 3; a.motion.path[1] = 1; a.motion.path[2] = 1;
        CHECK (pitchesOf (playLive (*p, 0.95, 256)) == "63 61 61 63", "a drawn path; a step without one plays itself");
        lock (a, 1, plock_id::ticks, 3.0f);
        const auto uneven = playLive (*p, 1.4, 256);
        CHECK (uneven.size() == 4 && std::abs (uneven[1].on - 0.25) < 0.001 && std::abs (uneven[2].on - 1.0) < 0.001, "a long step keeps its place under a path");
        a.steps[1].pLocks.clear(); a.motion.pathOn = false;

        for (auto [mode, want] : { std::pair { TransportMode::PendulumEnds, "60 61 62 63 63 62 61 60 60 61 62 63" } })
        { a.transportMode = mode; CHECK (pitchesOf (playLive (*p, 2.9, 256)) == want, "both ends twice"); }

        auto q = scaleAct (16);
        auto& b = q->acts[0];
        b.transportMode = TransportMode::RandomFree;
        auto v = playLive (*q, 63.9, 512);
        bool repeats = false; std::map<int, int> seen;
        for (size_t i = 0; i < v.size(); ++i) { ++seen[v[i].pitch]; repeats = repeats || (i > 0 && v[i].pitch == v[i - 1].pitch); }
        CHECK (v.size() == 256 && ! repeats && seen.size() == 16, "random, never twice running");
        b.transportMode = TransportMode::Drunk;
        v = playLive (*q, 31.9, 512); bool leaps = false, starts = true;
        for (size_t i = 0; i < v.size(); ++i) { if (i % 16 == 0) starts = starts && v[i].pitch == 60; else leaps = leaps || std::abs (v[i].pitch - v[i - 1].pitch) > 1; }
        CHECK (! leaps && starts, "a drunk walk goes a step at a time, from step 1");
        b.transportMode = TransportMode::RandomPages;
        v = playLive (*q, 7.95, 512); bool whole = true; std::map<int, int> pages;
        for (size_t i = 0; i < v.size(); ++i) { whole = whole && (v[i].pitch - 60) % 4 == (int) i % 4; if (i % 4 == 0) ++pages[v[i].pitch]; }
        CHECK (whole && pages.size() == 4 && pages[60] == 2, "whole pages, each once a pass");
        for (int n = 1; n <= 64; ++n)
            for (int m = 4; m <= (int) TransportMode::RandomFree; ++m)
                for (int raw = -n; raw < 3 * n; ++raw)
                {
                    const int at = applyTransportMode (raw, n, (TransportMode) m);
                    if (at < 0 || at >= n) CHECK (false, "direction out of range");
                }
    }

    // --- 66. Rules ----------------------------------------------------------
    {
        auto p = scaleAct (8);
        auto& a = p->acts[0];
        auto second = [&] (PassAction what, PassWhere where)
        {
            a.motion.rules[1] = { 2, what, where };
            auto v = playLive (*p, 3.95, 256);
            std::vector<PlayedNote> one, two;
            for (const auto& n : v) (n.on < 1.99 ? one : two).push_back (n);
            CHECK (pitchesOf (one) == "60 61 62 63 64 65 66 67", "the first pass is as written");
            return pitchesOf (two);
        };
        CHECK (second (PassAction::Backwards, PassWhere::Half)    == "60 61 62 63 67 66 65 64", "backwards");
        CHECK (second (PassAction::Stutter,   PassWhere::Half)    == "60 61 62 63 64 64 64 64", "stutter");
        CHECK (second (PassAction::Silence,   PassWhere::Quarter) == "60 61 62 63 64 65", "left out");
        CHECK (second (PassAction::OctaveUp,  PassWhere::Quarter) == "60 61 62 63 64 65 78 79", "octave up");
        CHECK (second (PassAction::DoubleHits, PassWhere::Eighth) == "60 61 62 63 64 65 66 67 67", "twice as many");
        CHECK (second (PassAction::Shuffle,   PassWhere::All).size() == 23, "shuffled");
        a.motion.rules[1] = { 4, PassAction::Backwards, PassWhere::All };
        CHECK (midiexport::polymeterCycleSteps (a) == 32, "exported until the rule has had its turn");
        checkExportMatches (*p, 8.0, "a rule");
    }

    // --- 67. Density and drift ---------------------------------------------
    {
        auto p = scaleAct (16);
        auto& a = p->acts[0];
        for (int s = 0; s < 16; ++s) if (s % 4 != 0) a.steps[(size_t) s].notes.clear();
        auto countAt = [&] (float d) { a.motion.density = d; return (int) playLive (*p, 3.95, 256).size(); };
        int before = 0;
        for (float d : { -1.0f, -0.5f, -0.2f, 0.0f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f })
        {
            const int n = countAt (d);
            CHECK (n >= before, "denser never has fewer notes");
            if (d == 0.0f)  CHECK (n == 4, "0 is as written");
            if (d == -1.0f) CHECK (n == 0, "all the way down is silent");
            if (d == 1.0f)  CHECK (n == 16, "all the way up fills every step: " + std::to_string (n));
            before = n;
        }
        a.motion.density = 0.0f;
        for (int s = 0; s < 16; ++s) { a.steps[(size_t) s].notes.clear(); put (a, s, 60 + 2 * (s % 3), s % 4 == 0 ? 0.9f : 0.6f); }
        const auto written = playLive (*p, 31.95, 256);
        a.motion.drift = 0.8f;
        const auto wandered = playLive (*p, 31.95, 256);
        a.motion.drift = 0.0f;
        const auto back = playLive (*p, 31.95, 256);
        auto pass = [&] (const std::vector<PlayedNote>& v, int k)
        { std::vector<PlayedNote> o; for (const auto& n : v) if (n.on > 4 * k - 0.01 && n.on < 4 * k + 3.99) o.push_back (n); return pitchesOf (o); };
        CHECK (pitchesOf (written) == pitchesOf (back), "drift back at 0 is the original");
        CHECK (pass (written, 0) == pass (wandered, 0), "drift starts as written");
        int different = 0; for (int k = 1; k < 8; ++k) different += pass (wandered, k) != pass (written, k);
        CHECK (different >= 5, "then it wanders: " + std::to_string (different));
        bool inKey = true; for (const auto& n : wandered) { const int pc = n.pitch % 12; inKey = inKey && pc != 1 && pc != 3 && pc != 6 && pc != 8 && pc != 10; }
        CHECK (inKey, "and stays in the scale");

        // Keep: what a pass played becomes the pattern.
        a.motion.drift = 0.8f; a.motion.turn = 1; a.motion.density = -0.2f;
        const auto live = playLive (*p, 31.95, 256);
        auto kept = std::make_unique<Project> (*p);
        kept->acts[0].steps = *developedSteps (a, 5);
        settleMotion (kept->acts[0]);
        CHECK (pass (playLive (*kept, 3.95, 256), 0) == pass (live, 5), "Keep writes the pass that was heard");
    }
    {
        // The same for drums that go their own ways.
        for (int seed = 0; seed < 30; ++seed)
        {
            juce::Random r (seed);
            auto p = std::make_unique<Project>();
            auto& a = soloAct (*p, Mode::Drum, 8);
            a.drum.lanes.clear();
            for (int note : { 36, 38, 42 }) { DrumLane l; l.midiNote = note; l.turn = r.nextInt (3) - 1; a.drum.lanes.push_back (l); }
            for (int s = 0; s < 8; ++s) for (int note : { 36, 38, 42 }) if (r.nextBool()) put (a, s, note, 0.5f + 0.4f * r.nextFloat());
            put (a, 0, 36);
            a.motion.turn = r.nextInt (3); a.motion.drift = r.nextFloat(); a.motion.density = r.nextFloat() - 0.5f;
            auto live = playLive (*p, 9.95, 256);
            live.erase (std::remove_if (live.begin(), live.end(), [] (const PlayedNote& n) { return n.on < 7.99; }), live.end());
            sortNotes (live);
            auto kept = std::make_unique<Project> (*p);
            kept->acts[0].steps = *developedSteps (a, 4);
            settleMotion (kept->acts[0]);
            auto now = playLive (*kept, 1.95, 256); sortNotes (now);
            CHECK (pitchesOf (now) == pitchesOf (live), "Keep, drums " + std::to_string (seed) + ": " + pitchesOf (live) + " became " + pitchesOf (now));
        }
    }

    // --- 68. Passes go on counting over Block cells and the host's cycle ----
    {
        auto p = scaleAct (4);
        auto& a = p->acts[0];
        a.seqRateDivision = 4;                 // one pass a bar
        a.motion.turn = 1;
        auto line = [&] (const auto& m)
        {
            std::vector<PlayedNote> v;
            for (auto& [pitch, ns] : m) for (auto& n : ns) v.push_back ({ (double) n.on, 0, pitch, 0, 1 });
            std::sort (v.begin(), v.end(), [] (const PlayedNote& x, const PlayedNote& y) { return x.on < y.on; });
            return pitchesOf (v);
        };
        const std::string want = "60 61 62 63 63 60 61 62 62 63 60 61";
        p->songModeEnabled = false;
        for (bool blocks : { false, true })
            for (bool split : { false, true })
            {
                p->blockSequencerEnabled = blocks;
                p->blocks[0].length = 1; p->blocks[0].cells[0].actIndex = 0;
                clearRuntime (*p);
                const auto got = line (runCycling (*p, 0.0, 4.0, split, (juce::int64) (22050 * 11.9)));
                CHECK (got == want, "a one-bar cycle keeps turning, blocks " + std::to_string (blocks) + " split " + std::to_string (split) + ": " + got);
            }
        // An early first note of the next cell belongs to the next pass.
        p->blockSequencerEnabled = true;
        a.steps[3].timingNudge = -0.4f;
        clearRuntime (*p);
        const auto got = line (runCycling (*p, 0.0, 16.0, false, (juce::int64) (22050 * 11.5)));
        CHECK (got == want, "with an early note: " + got);

        // The Block export counts the same way as playing it.
        a.steps[3].timingNudge = 0.0f;
        p->blocks[0].length = 3; p->acts[1] = a; p->acts[1].motion.turn = -1;
        p->blocks[0].cells[0].actIndex = 0; p->blocks[0].cells[1].actIndex = 1; p->blocks[0].cells[2].actIndex = 0;
        AsHeard how; how.scope = AsHeard::Block; how.passes = 1;
        Take file;
        juce::TemporaryFile tmp (".mid");
        midiexport::writeMidiFile (midiexport::exportBlock (*p, 0, 120.0), tmp.getFile());
        CHECK (takeFromMidiFile (tmp.getFile(), {}, file), "block file");
        CHECK (pitchesOf (played (file)) == pitchesOf (played (renderAsHeard (*p, how))) && pitchesOf (played (file)) == "60 61 62 63 60 61 62 63 63 60 61 62",
               "Block export: " + pitchesOf (played (file)));
    }

    // --- 69. Holding a few steps --------------------------------------------
    {
        auto p = scaleAct (8);
        auto& a = p->acts[0];
        p->blockSequencerEnabled = false; p->songModeEnabled = false;
        auto seqStore = std::make_unique<Sequencer> (*p);
        auto& seq = *seqStore; seq.prepareToPlay (44100.0); FakePlayHead ph; juce::MidiBuffer out, in;
        std::string got;
        for (int b = 0; b * 128 < 22050 * 4 - 200; ++b)
        {
            ph.ppq = b * 128.0 / 22050.0;
            if (ph.ppq > 0.9 && ph.ppq < 0.91) { a.holdFrom = 2; a.holdLen = 2; }
            if (ph.ppq > 2.9 && ph.ppq < 2.91) a.holdLen = 0;
            out.clear(); seq.setCurrentBlockIndex (0);
            seq.processBlock (out, 128, &ph, 0.0, false, in, nullptr);
            for (const auto meta : out) if (meta.getMessage().isNoteOn()) got += " " + std::to_string (meta.getMessage().getNoteNumber());
        }
        CHECK (got == " 60 61 62 63 62 63 62 63 62 63 62 63 64 65 66 67", "held steps go round, then back in time:" + got);
    }

    // --- 70. Random Acts that develop: what you hear is what you drag out ----
    for (int seed = 0; seed < 150 * more; ++seed)
    {
        if (notMine (seed)) continue;
        juce::Random r (7000 + seed);
        auto p = std::make_unique<Project>();
        const Mode mode = seed % 3 == 0 ? Mode::Mono : seed % 3 == 1 ? Mode::Poly : Mode::Drum;
        auto& a = soloAct (*p, mode, 5 + r.nextInt (12));
        a.microTiming = r.nextBool() ? r.nextFloat() : 0.0f;
        const int kit[] { 36, 38, 42, 46 };
        for (int s = 0; s < a.length; ++s)
        {
            if (s > 0 && r.nextInt (3) == 0) continue;
            const int count = mode == Mode::Mono ? 1 : 1 + r.nextInt (3);
            for (int k = 0; k < count; ++k)
            {
                const float vel = 0.3f + 0.6f * r.nextFloat();      // on its own line: compilers differ in the order of arguments
                auto& n = put (a, s, mode == Mode::Drum ? kit[k] : 48 + 7 * k + r.nextInt (7), vel);
                n.gate = 0.2f + 0.75f * r.nextFloat();
                n.slide = mode == Mode::Mono && r.nextInt (4) == 0;
            }
        }
        a.drum.lanes.clear();
        for (int note : kit) { DrumLane l; l.midiNote = note; a.drum.lanes.push_back (l); }
        if (mode == Mode::Drum && r.nextBool()) { a.drum.lanes[0].length = 3; a.drum.lanes[1].rateNum = 3; a.drum.lanes[1].rateDen = 2; }
        if (mode != Mode::Drum && r.nextInt (3) == 0) a.loops.pitchLen = 3;
        if (mode == Mode::Mono && r.nextInt (3) == 0) { a.canon[0].on = true; a.canon[0].channel = 3; a.canon[0].delaySteps = 0; a.canon[0].reverse = r.nextBool(); }
        if (r.nextBool()) randomStepFx (a, r, true);
        randomMotion (a, r);
        p->polyphonyCap = 64;                  // a limit for the synth: files do not have it
        if (a.motion.density < -0.2f) a.motion.density = -0.2f;
        if (mode != Mode::Drum && r.nextInt (3) == 0)       // following chords, in some scale
        {
            auto& t = p->acts[5];
            t.mode = Mode::Poly; t.length = 8 * (1 + r.nextInt (2)); t.key = r.nextInt (12);
            for (int c = 0; c < t.length; c += 4)
                for (int i = 0; i < 3; ++i) { Note n; n.pitch = 48 + 4 * i + r.nextInt (4); t.steps[(size_t) c].notes.push_back (n); }
            p->chordTrackAct = 5;
            a.chordFollow = 1 + r.nextInt (kNumFollowModes - 1);
            a.key = r.nextInt (12);
            a.scale = scaleForMask (r.nextInt (4096) | 0b10010001);
        }
        for (auto& rule : a.motion.rules) if (rule.action == PassAction::Silence && rule.every == 1) rule.every = 2;   // leave something to compare
        checkExportMatches (*p, juce::jmin (12.0, midiexport::polymeterCycleSteps (a) / 4.0) - 0.1, ("developing, seed " + std::to_string (seed)).c_str());
    }

    // --- 71. Every way of following the chords, heard and exported alike ------
    for (int mode = 0; mode < kNumFollowModes; ++mode)
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, mode % 2 == 0 ? Mode::Mono : Mode::Poly, 8);
        const int tune[] { 60, 62, 64, 65, 67, 69, 71, 72 };
        for (int s = 0; s < 8; ++s) put (a, s, tune[s], 0.8f).gate = 0.6f;
        a.chordFollow = mode;
        a.canon[0].on = mode == kFollowSmooth; a.canon[0].channel = 2; a.canon[0].transpose = 2; a.canon[0].delaySteps = 0;
        auto& t = p->acts[3];
        t.mode = Mode::Poly; t.length = 32; t.key = 0;
        for (int c = 0; c < 4; ++c)
            for (int i = 0; i < 3; ++i) { Note n; n.pitch = (c == 0 ? 60 : c == 1 ? 57 : c == 2 ? 65 : 55) + (i == 0 ? 0 : i == 1 ? (c == 1 ? 3 : 4) : 7); n.lengthSteps = 8; t.steps[(size_t) (c * 8)].notes.push_back (n); }
        p->chordTrackAct = 3;
        checkExportMatches (*p, mode == kFollowOff ? 1.9 : 7.9, ("following, way " + std::to_string (mode)).c_str());
    }

    // --- 72. A cell in another key --------------------------------------------
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Mono, 16);
        const int tune[] { 60, 64, 67, 71 };
        for (int s = 0; s < 4; ++s) put (a, s * 4, tune[s], 0.8f).gate = 0.5f;
        auto& d = p->acts[1];
        d.mode = Mode::Drum; d.length = 16;
        put (d, 0, 36, 0.9f);
        p->blockSequencerEnabled = true;
        auto& b = p->blocks[0];
        b.length = 4;
        for (int c = 0; c < 4; ++c) b.cells[(size_t) c].actIndex = c == 3 ? 1 : 0;
        b.cells[1].pLocks = { { plock_id::key, 2.0f } };
        b.cells[2].pLocks = { { plock_id::scale, (float) (int) Scale::NaturalMinor } };
        b.cells[3].pLocks = { { plock_id::key, 7.0f } };
        AsHeard how; how.scope = AsHeard::Block; how.passes = 1;
        Take file;
        juce::TemporaryFile tmp (".mid");
        midiexport::writeMidiFile (midiexport::exportBlock (*p, 0, 120.0), tmp.getFile());
        CHECK (takeFromMidiFile (tmp.getFile(), {}, file), "key change file");
        const std::string want = "60 64 67 71 62 66 69 73 60 63 67 70 36";
        CHECK (pitchesOf (played (renderAsHeard (*p, how))) == want, "key change heard: " + pitchesOf (played (renderAsHeard (*p, how))));
        CHECK (pitchesOf (played (file)) == want, "key change exported: " + pitchesOf (played (file)));
        // The Song cell's key is on top of the Block cell's.
        p->songModeEnabled = true; p->song.length = 1; p->song.loopStart = 0; p->song.loopEnd = 0;
        p->song.cells[0].blockIndex = 0;
        p->song.cells[0].pLocks = { { plock_id::key, 5.0f } };
        how.scope = AsHeard::Song;
        const std::string song = "65 69 72 76 65 69 72 76 65 68 72 75 36";
        CHECK (pitchesOf (played (renderAsHeard (*p, how))) == song, "key change in the Song: " + pitchesOf (played (renderAsHeard (*p, how))));
    }

    // --- 73. A Block cell says what comes next --------------------------------
    {
        auto p = std::make_unique<Project>();
        for (int i = 0; i < 4; ++i)
        {
            auto& a = p->acts[(size_t) i];
            a.mode = Mode::Mono; a.length = 16;
            put (a, 0, 60 + i, 0.8f).gate = 0.5f;
        }
        p->blockSequencerEnabled = true;
        auto& b = p->blocks[0];
        b.length = 4;
        for (int c = 0; c < 4; ++c) b.cells[(size_t) c].actIndex = c;
        b.cells[0].follow.plays = 2; b.cells[0].follow.then = 2;       // A A C, then back to B, D
        b.cells[2].follow.then  = 1;
        b.cells[1].follow.then  = 3;
        AsHeard how; how.scope = AsHeard::Block; how.passes = 1;
        CHECK (blockPassArrivals (b, 0) == 5, "one time through a Block with jumps: " + std::to_string (blockPassArrivals (b, 0)));
        const auto heard = played (renderAsHeard (*p, how));
        CHECK (pitchesOf (heard).rfind ("60 60 62 61 63", 0) == 0, "what happens next: " + pitchesOf (heard));
        Take file;
        juce::TemporaryFile tmp (".mid");
        midiexport::writeMidiFile (midiexport::exportBlock (*p, 0, 120.0), tmp.getFile());
        CHECK (takeFromMidiFile (tmp.getFile(), {}, file), "follow file");
        CHECK (noteDifference (heard, played (file), 0.002, 0.005).empty(), "what happens next, exported: " + noteDifference (heard, played (file), 0.002, 0.005));

        // By chance: goes somewhere else now and then, the same way each time
        // the section starts, and the file agrees.
        b.cells[0].follow = {}; b.cells[1].follow = {}; b.cells[2].follow = {};
        for (int c = 0; c < 4; ++c) { b.cells[(size_t) c].follow.oneIn = 3; b.cells[(size_t) c].follow.orElse = (juce::int8) (c == 3 ? 0 : kFollowAny); }
        int elsewhere = 0, on = 0;
        BlockWalk w;
        int prev = w.at (b, 0, 7, 0);
        for (int raw = 1; raw < 3000; ++raw) { const int c = w.at (b, 0, 7, raw); (c == (prev + 1) % 4 ? on : elsewhere)++; prev = c; }
        CHECK (elsewhere > 550 && elsewhere < 1050, "one time in three goes elsewhere: " + std::to_string (elsewhere));
        BlockWalk again;
        CHECK (again.at (b, 0, 7, 2999) == prev, "the walk can be picked up anywhere");
        const auto live = played (renderAsHeard (*p, how));
        midiexport::writeMidiFile (midiexport::exportBlock (*p, 0, 120.0), tmp.getFile());
        Take file2;
        CHECK (takeFromMidiFile (tmp.getFile(), {}, file2), "follow file 2");
        CHECK (noteDifference (live, played (file2), 0.002, 0.005).empty(), "by chance, exported: " + noteDifference (live, played (file2), 0.002, 0.005));
        // Any direction ends up where it was sent.
        for (int mode = 0; mode <= (int) TransportMode::RandomFree; ++mode)
        {
            b.transportMode = (TransportMode) mode;
            for (auto& c : b.cells) c.follow = {};
            for (int c = 0; c < 4; ++c) b.cells[(size_t) c].follow.then = 2;
            BlockWalk d;
            bool ok = true;
            for (int raw = 1; raw < 40; ++raw) ok = ok && d.at (b, 0, 0, raw) == 2;
            CHECK (ok, "go to a cell in direction " + std::to_string (mode));
        }
    }

    // --- 74. Launching an Act on the beat, the bar or the pattern end ---------
    {
        auto onsets = [&] (Project::Launch when, bool carryOn, double askAt, int bs)
        {
            auto p = std::make_unique<Project>();
            for (int i = 0; i < 2; ++i)
            {
                auto& a = p->acts[(size_t) i];
                a.mode = Mode::Mono; a.length = i == 0 ? 6 : 16;
                for (int s = 0; s < a.length; ++s) put (a, s, (i == 0 ? 40 : 60) + s, 0.8f).gate = 0.4f;
            }
            p->launch = when; p->launchCarryOn = carryOn;
            auto seq = std::make_unique<Sequencer> (*p);
            seq->prepareToPlay (44100.0);
            FakePlayHead ph;
            juce::MidiBuffer out, in;
            std::string first;
            double at = -1.0;
            bool asked = false;
            for (int n = 0; ph.ppq < 12.0; ++n)
            {
                if (! asked && ph.ppq >= askAt) { asked = true; seq->launchAct (1); }
                out.clear();
                seq->processBlock (out, bs, &ph, 0.0, false, in, nullptr);
                for (const auto m : out)
                    if (m.getMessage().isNoteOn() && m.getMessage().getNoteNumber() >= 60 && at < 0.0)
                    { at = ph.ppq + m.samplePosition / 22050.0; first = std::to_string (m.getMessage().getNoteNumber()); }
                ph.ppq += bs / 22050.0;
            }
            return std::make_pair (at, first);
        };
        for (int bs : { 64, 512, 4096 })
        {
            const std::string tag = " (buffer " + std::to_string (bs) + ")";
            auto near = [] (double a, double b) { return std::abs (a - b) < 0.002; };
            auto r = onsets (Project::Launch::Beat, false, 1.3, bs);
            CHECK (near (r.first, 2.0) && r.second == "60", "launch on the beat: " + std::to_string (r.first) + " p" + r.second + tag);
            r = onsets (Project::Launch::Bar, false, 1.3, bs);
            CHECK (near (r.first, 4.0) && r.second == "60", "launch on the bar: " + std::to_string (r.first) + " p" + r.second + tag);
            r = onsets (Project::Launch::PatternEnd, false, 1.6, bs);
            CHECK (near (r.first, 3.0) && r.second == "60", "launch at the pattern's end: " + std::to_string (r.first) + " p" + r.second + tag);
            r = onsets (Project::Launch::Beat, true, 1.3, bs);
            CHECK (near (r.first, 2.0) && r.second == "68", "launch, carrying on: " + std::to_string (r.first) + " p" + r.second + tag);
        }
    }

    // --- 75. Effects while held: letting go lands where it would have been ----
    {
        auto run = [&] (juce::uint32 fx, double from, double to, double end, int bs)
        {
            auto p = std::make_unique<Project>();
            auto& a = soloAct (*p, Mode::Mono, 16);
            for (int s = 0; s < 16; ++s) put (a, s, 48 + s, 0.8f).gate = 0.5f;
            auto seq = std::make_unique<Sequencer> (*p);
            seq->prepareToPlay (44100.0);
            FakePlayHead ph;
            juce::MidiBuffer out, in;
            std::vector<std::pair<double, int>> got;
            while (ph.ppq < end)
            {
                seq->setHoldFx (ph.ppq + bs / 22050.0 > from && ph.ppq + bs / 22050.0 <= to ? fx : 0);
                out.clear();
                seq->processBlock (out, bs, &ph, 0.0, false, in, nullptr);
                for (const auto m : out) if (m.getMessage().isNoteOn()) got.push_back ({ ph.ppq + m.samplePosition / 22050.0, m.getMessage().getNoteNumber() });
                ph.ppq += bs / 22050.0;
            }
            return got;
        };
        auto list = [] (const std::vector<std::pair<double, int>>& v, double from, double to)
        {
            std::string s;
            for (const auto& [t, n] : v) if (t >= from - 0.004 && t < to - 0.004) s += (s.empty() ? "" : " ") + std::to_string (n - 48);
            return s;
        };
        const auto plain = run (0, 0, 0, 12.0, 256);
        struct Case { juce::uint32 fx; const char* name; const char* during; };
        const Case cases[] = {
            { kFxRepeatBeat,  "repeat a beat",  "0 1 2 3 0 1 2 3 0 1 2 3 0 1 2 3" },
            { kFxRepeatHalf,  "repeat half",    "0 1 0 1 0 1 0 1 0 1 0 1 0 1 0 1" },
            { kFxFreeze,      "freeze",         "0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0" },
            { kFxReverse,     "reverse",        "15 14 13 12 11 10 9 8 7 6 5 4 3 2 1 0" },
            { kFxHalfSpeed,   "half speed",     "0 1 2 3 4 5 6 7" },
            { kFxDoubleSpeed, "double speed",   "0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15" },
            { kFxOctaveUp,    "octave up",      "12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27" },
        };
        for (const auto& c : cases)
            for (int bs : { 100, 441 })
            {
                // Pressed just before a bar, let go just before the next.
                const auto v = run (c.fx, 4.0, 8.0, 12.0, bs);
                CHECK (list (v, 4.0, 8.0) == c.during, std::string (c.name) + " while held: " + list (v, 4.0, 8.0));
                CHECK (list (v, 0.0, 4.0) == list (plain, 0.0, 4.0), std::string (c.name) + " before");
                CHECK (list (v, 8.0, 11.9) == list (plain, 8.0, 11.9), std::string (c.name) + " after letting go: " + list (v, 8.0, 11.9));
            }
        // Any time, any mixture: afterwards as if nothing had happened.
        juce::Random r (75);
        for (int k = 0; k < 24; ++k)
        {
            const auto fx = (juce::uint32) (1 + r.nextInt (255));
            const double from = 1.0 + 3.0 * r.nextDouble();
            const double to = from + 3.0 * r.nextDouble();
            const auto v = run (fx, from, to, 10.0, 333);
            CHECK (list (v, 8.0, 9.9) == list (plain, 8.0, 9.9), "held effects " + std::to_string (fx) + " leave nothing behind: " + list (v, 8.0, 9.9));
        }
    }

    // --- 76. Scenes, cell locks and the energy line, heard and in the file ----
    {
        auto p = std::make_unique<Project>();
        auto& d = p->acts[0];
        d.mode = Mode::Drum; d.length = 16;
        const int kit[] { 36, 38, 42 };
        for (int n : kit) { DrumLane l; l.midiNote = n; d.drum.lanes.push_back (l); }
        for (int s = 0; s < 16; ++s)
        {
            if (s % 4 == 0) put (d, s, 36, 0.9f);
            if (s % 8 == 4) put (d, s, 38, 0.8f);
            if (s % 2 == 0) put (d, s, 42, s % 4 ? 0.4f : 0.7f);
        }
        p->blockSequencerEnabled = p->songModeEnabled = true;
        p->blocks[0].length = 1; p->blocks[0].cells[0].actIndex = 0;
        auto& song = p->song;
        song.length = 6; song.loopStart = 0; song.loopEnd = 5;
        for (int c = 0; c < 6; ++c) { song.cells[(size_t) c].blockIndex = 0; song.cells[(size_t) c].explicitBars = 2; }
        song.cells[1].pLocks = { { plock_id::lanesOff, 1.0f } };                                     // no kick
        song.cells[2].pLocks = { { plock_id::density, -0.6f }, { plock_id::level, 0.5f } };
        p->scenes[1].velocity = 0.5f; p->scenes[1].lanesOff = 4; p->scenes[1].swing = 0.4f;
        song.cells[3].pLocks = { { plock_id::scene, 1.0f } };                                        // no hats
        AsHeard how; how.scope = AsHeard::Song; how.passes = 1;
        auto both = [&] (const char* what)
        {
            const auto heard = played (renderAsHeard (*p, how));
            Take file;
            juce::TemporaryFile tmp (".mid");
            midiexport::writeMidiFile (midiexport::exportSong (*p, 120.0), tmp.getFile());
            CHECK (takeFromMidiFile (tmp.getFile(), {}, file), std::string (what) + ": file");
            const auto diff = noteDifference (heard, played (file), 0.002, 0.01);
            CHECK (diff.empty(), std::string (what) + ", heard and exported: " + diff);
            return heard;
        };
        auto count = [] (const std::vector<PlayedNote>& v, int cell, int pitch)
        { int n = 0; for (const auto& x : v) n += x.on >= cell * 8 - 0.01 && x.on < cell * 8 + 7.99 && (pitch < 0 || x.pitch == pitch); return n; };
        const auto a = both ("arrangement");
        CHECK (count (a, 0, 36) == 8 && count (a, 1, 36) == 0 && count (a, 1, 42) == 16, "a cell without its kick");
        CHECK (count (a, 2, -1) < count (a, 0, -1) * 8 / 10 && count (a, 2, -1) > 0, "a thinner cell: " + std::to_string (count (a, 2, -1)));
        CHECK (count (a, 3, 42) == 0 && count (a, 3, 36) == 8, "scene B leaves the hats out");

        song.energyOn = true;
        const int line[] { 0, 25, 50, 75, 100, 50 };
        for (int c = 0; c < 6; ++c) { song.energy[(size_t) c] = (juce::int8) line[c]; song.cells[(size_t) c].pLocks.clear(); }
        for (bool steps : { true, false })
        {
            song.energySteps = steps;
            const auto e = both (steps ? "energy in steps" : "energy as a line");
            int before = 0;
            if (steps)
                for (int c = 0; c < 5; ++c) { const int n = count (e, c, -1); CHECK (c % 2 == 0 ? n > before : n >= before, "more energy, more notes, cell " + std::to_string (c) + ": " + std::to_string (n)); if (c % 2 == 0) before = n; }
        }
        song.energySteps = true;
        song.energy.fill (50);
        const auto level = both ("energy in the middle");
        song.energyOn = false;
        CHECK (noteDifference (level, both ("no energy line"), 0.001, 0.001).empty(), "the middle of the line changes nothing");
    }

    // --- 77. Mutes that wait and land together; and what was played, kept ------
    {
        auto p = std::make_unique<Project>();
        for (int i = 0; i < 2; ++i)
        {
            auto& a = p->acts[(size_t) i];
            a.mode = Mode::Drum; a.length = 16;
            for (int n : { 36, 38 }) { DrumLane l; l.midiNote = n + i * 10; a.drum.lanes.push_back (l); }
            for (int s = 0; s < 16; s += 4) { put (a, s, 36 + i * 10, 0.8f); put (a, s, 38 + i * 10, 0.8f); }
        }
        p->launch = Project::Launch::Bar;
        auto seq = std::make_unique<Sequencer> (*p);
        seq->prepareToPlay (44100.0);
        seq->startBarLog();
        FakePlayHead ph;
        juce::MidiBuffer out, in;
        std::map<int, std::map<int, int>> bars;                 // bar -> pitch -> hits
        int stage = 0;
        while (ph.ppq < 32.0 - 0.01)
        {
            if (stage == 0 && ph.ppq > 5.0)  { ++stage; seq->setMutesWait (true); p->acts[0].drum.lanes[0].muteQueued = true; }
            if (stage == 1 && ph.ppq > 9.0)  { ++stage; p->acts[0].drum.lanes[1].muteQueued = true; }
            if (stage == 2 && ph.ppq > 13.0) { ++stage; seq->setMutesWait (false); }
            if (stage == 3 && ph.ppq > 17.0) { ++stage; p->acts[0].drum.lanes[1].muteQueued = true; }
            if (stage == 4 && ph.ppq > 21.0) { ++stage; seq->launchAct (1); }
            out.clear();
            seq->processBlock (out, 512, &ph, 0.0, false, in, nullptr);
            for (const auto m : out) if (m.getMessage().isNoteOn()) ++bars[(int) ((ph.ppq + m.samplePosition / 22050.0 + 0.001) / 4.0)][m.getMessage().getNoteNumber()];
            ph.ppq += 512 / 22050.0;
        }
        CHECK (bars[3][36] == 4 && bars[3][38] == 4, "queued mutes wait while they are held");
        CHECK (bars[4][36] == 0 && bars[4][38] == 0, "then land together on the bar");
        CHECK (bars[5][36] == 0 && bars[5][38] == 4, "and one comes back on the next");
        CHECK (bars[6][46] == 4 && bars[6][38] == 0, "the launched Act takes over");
        const int n = seq->stopBarLog();
        CHECK (n == 8, "eight bars kept: " + std::to_string (n));

        std::vector<Sequencer::PlayedBar> log;
        for (int i = 0; i < n; ++i) log.push_back (seq->getPlayedBar (i));
        p->blocks[0].cells[0].actIndex = 5;                     // in use: left alone
        CHECK (songFromBars (*p, log.data(), n) == 8, "all bars in the Song");
        CHECK (p->song.length == 4 && *p->song.cells[0].explicitBars == 4 && p->blocks[0].cells[0].actIndex == 5, "equal bars are one cell: " + std::to_string (p->song.length));
        AsHeard how; how.scope = AsHeard::Song; how.passes = 1;
        std::map<int, std::map<int, int>> again;
        for (const auto& x : played (renderAsHeard (*p, how))) ++again[(int) ((x.on + 0.001) / 4.0)][x.pitch];
        bool same = true;
        for (int b = 0; b < 8; ++b) for (int pitch : { 36, 38, 46, 48 }) same = same && again[b][pitch] == bars[b][pitch];
        CHECK (same, "the Song plays what was performed");
    }

    // --- 78. A Song grown from one Block ---------------------------------------
    for (int shape = 0; shape < kNumSongShapes; ++shape)
        for (juce::uint32 seed : { 0u, 1u, 2u, 3u })
        {
            auto p = std::make_unique<Project>();
            auto& d = p->acts[0];
            d.mode = Mode::Drum; d.length = 16;
            for (int n : { 36, 38, 42, 45 }) { DrumLane l; l.midiNote = n; d.drum.lanes.push_back (l); put (d, 0, n, 0.8f); put (d, 8, n, 0.6f); }
            auto& b = p->blocks[2];
            b.length = 1 + (int) seed; b.seqRateDivision = 1;
            for (int c = 0; c < b.length; ++c) b.cells[(size_t) c].actIndex = 0;
            const int bars = growSong (*p, 2, 0, shape, 32, seed, 4.0);
            const std::string tag = std::string (kSongShapeNames[shape]) + " " + std::to_string (seed);
            int sum = 0;
            bool whole = true;
            for (int c = 0; c < p->song.length; ++c)
            {
                const auto& cell = p->song.cells[(size_t) c];
                sum += cell.explicitBars.value_or (0);
                whole = whole && cell.blockIndex == 2 && *cell.explicitBars % b.length == 0;
            }
            CHECK (sum == bars && whole && bars >= 16 && bars <= 64 && p->songModeEnabled, "grown song " + tag + ": " + std::to_string (bars) + " bars");
            const auto mf = midiexport::exportSong (*p, 120.0);
            CHECK (mf.getNumTracks() > 0, "grown song exports");
            Take file;
            juce::TemporaryFile tmp (".mid");
            midiexport::writeMidiFile (mf, tmp.getFile());
            AsHeard how; how.scope = AsHeard::Song; how.passes = 1;
            CHECK (takeFromMidiFile (tmp.getFile(), {}, file), "grown song file");
            const auto diff = noteDifference (played (renderAsHeard (*p, how)), played (file), 0.002, 0.01);
            CHECK (diff.empty(), "grown song " + tag + " heard and exported: " + diff);
        }

    // --- 79. Instrument profiles ------------------------------------------------
    {
        auto p = std::make_unique<Project>();
        auto& d = p->acts[0];
        d.mode = Mode::Drum;
        for (int n : { 36, 38, 41, 45, 48 }) { DrumLane l; l.midiNote = n; d.drum.lanes.push_back (l); put (d, n - 36, n, 0.8f); }
        const auto* tr = findProfile ("Roland TR-8S");
        CHECK (tr != nullptr, "built-in profile found");
        applyProfile (*p, *tr);
        CHECK (d.midiChannel == 10 && d.drum.lanes[2].midiNote == 43 && d.drum.lanes[3].midiNote == 47 && d.drum.lanes[4].midiNote == 50
               && d.steps[5].notes[0].pitch == 43 && d.steps[12].notes[0].pitch == 50 && d.drum.lanes[0].name == "BD", "drums and their hits move to the TR-8S notes");
        applyProfile (*p, *findProfile ("Korg volca sample2 (one channel)"));
        CHECK (d.drum.lanes[0].midiNote == 48 && d.drum.lanes[4].midiNote == 52 && d.steps[0].notes[0].pitch == 48 && d.steps[2].notes[0].pitch == 49
               && d.steps[12].notes[0].pitch == 52 && d.midiChannel == 10, "notes that change places do not collide");
        const auto own = parseProfile ("# mine\nname = Box\nchannel = 3\nslides = legato\ndrum 40 = Thud\ncc 20 = Grit = more\n", "file");
        CHECK (own.name == "Box" && own.channel == 3 && own.slide == kSlideLegato && own.drums.size() == 1 && own.drums[0].first == 40
               && own.ccs.size() == 1 && own.ccs[0].second == "Grit = more", "a profile of your own");
        for (const auto& prof : builtInProfiles())
            for (const auto* names : { &prof.drums, &prof.ccs })
                for (size_t i = 0; i < names->size(); ++i)
                    for (size_t k = 0; k < i; ++k) CHECK ((*names)[i].first != (*names)[k].first, prof.name.toStdString() + " names one number twice");
    }

    // --- 80. Playback that starts part of the way in ----------------------------
    // The first buffer already shows the Act, cell and step that would be
    // there had it played from the top (it used to flash step 1 of the first
    // Act), and sounds the same from then on.
    {
        juce::Random r (80);
        for (int round = 0; round < 60; ++round)
        {
            const bool seqOn = round % 3 != 0;
            const int  cells = 1 + r.nextInt (6);
            std::vector<int> lens, stamps;
            for (int i = 0; i < 4; ++i)  { const int l = 5 + r.nextInt (20); lens.push_back (l); }
            for (int c = 0; c < cells; ++c)
            { const int s = r.nextInt (6); stamps.push_back (c == 0 ? r.nextInt (4) : s > 3 ? kBlockCellEmpty : s); }
            auto set = [&] (Harness& h)
            {
                h.project.songModeEnabled = false;
                h.seq.setSongModeEnabled (false);
                h.project.blockSequencerEnabled = seqOn;
                for (int i = 0; i < 4; ++i)
                {
                    auto& a = h.project.acts[(size_t) i];
                    a.mode = Mode::Mono; a.length = lens[(size_t) i]; a.seqRateDivision = 16;
                    for (int s = 0; s < a.length; ++s) { Note n; n.pitch = 36 + 20 * i + s % 19; n.gate = 0.5f; a.steps[(size_t) s].notes = { n }; }
                }
                auto& b = h.project.blocks[0];
                b.length = cells; b.seqRateDivision = 1;
                for (int c = 0; c < cells; ++c) b.cells[(size_t) c].actIndex = stamps[(size_t) c];
                h.start();
            };
            const int skip = 1 + r.nextInt (1200);
            const double one = 512.0 / (44100.0 * 60.0 / 120.0);
            Harness whole, late;
            set (whole); set (late);
            whole.runToPpq ((skip - 0.5) * one);
            late.ph.ppq = whole.ph.ppq;
            for (int k = 0; k < 40; ++k)
            {
                const double to = whole.ph.ppq + 0.5 * one;
                const auto x = whole.noteOnsByPitchTo (to), y = late.noteOnsByPitchTo (to);
                const bool same = whole.seq.getActiveActIndex() == late.seq.getActiveActIndex()
                               && whole.seq.getCurrentActStep() == late.seq.getCurrentActStep()
                               && (! seqOn || whole.seq.getCurrentBlockCell() == late.seq.getCurrentBlockCell());
                CHECK (same && x == y, "started at buffer " << skip << " (round " << round << ", " << k << " later): Act "
                       << late.seq.getActiveActIndex() << " step " << late.seq.getCurrentActStep() << " cell " << late.seq.getCurrentBlockCell() << ", should be "
                       << whole.seq.getActiveActIndex() << " / " << whole.seq.getCurrentActStep() << " / " << whole.seq.getCurrentBlockCell()
                       << (x == y ? "" : ", and other notes"));
                if (! same || x != y) break;
            }
        }

        // A host cycle that begins in the middle of a Block.
        Harness h;
        h.project.songModeEnabled = false;
        h.seq.setSongModeEnabled (false);
        h.project.blockSequencerEnabled = true;
        auto& b = h.project.blocks[0];
        b.length = 4; b.seqRateDivision = 1;
        for (int c = 0; c < 4; ++c) { b.cells[(size_t) c].actIndex = c; h.project.acts[(size_t) c].length = 16; }
        h.start();
        h.ph.loopStart = 9.0; h.ph.loopEnd = 15.0; h.ph.ppq = 14.0;
        h.runToPpq (15.0);
        h.ph.ppq -= 6.0;
        h.runToPpq (h.ph.ppq + 0.01);
        CHECK (h.seq.getActiveActIndex() == 2 && h.seq.getCurrentBlockCell() == 2 && h.seq.getCurrentActStep() == 4,
               "cycle back into bar 3: Act " << h.seq.getActiveActIndex() << " cell " << h.seq.getCurrentBlockCell() << " step " << h.seq.getCurrentActStep());
    }

    // --- 81. Each drum of a step repeats on its own ------------------------------
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Drum, 4);
        a.drum.lanes.clear();
        for (int n : { 36, 38, 42 }) { DrumLane l; l.midiNote = n; a.drum.lanes.push_back (l); }
        put (a, 0, 36); put (a, 0, 42).repeats = 4; put (a, 2, 38);
        auto count = [&] { std::map<int, int> m; for (const auto& n : playLive (*p, 0.95, 512)) ++m[n.pitch]; return m; };
        CHECK (count() == (std::map<int, int> { { 36, 1 }, { 38, 1 }, { 42, 4 } }), "a hat rolls over one kick");
        const auto v = playLive (*p, 0.95, 64);
        CHECK (v.size() == 6 && std::abs (v[2].on - 0.0625) < 0.0005 && std::abs (v[4].on - 0.1875) < 0.0005, "evenly over the step");
        checkExportMatches (*p, 0.95, "a hat rolls over one kick");
        a.steps[0].ratchetCount = 2;
        CHECK (count()[36] == 2 && count()[42] == 4, "a drum without its own follows the step");
        a.drum.lanes[2].length = 3;
        checkExportMatches (*p, 0.95, "the same, lanes of different lengths");
        a.drum.lanes[2].length = 0;
        const auto before = playLive (*p, 0.95, 512);
        CHECK (splitSteps (a) && noteDifference (before, playLive (*p, 0.95, 512), 0.001, 0.002).empty(), "split steps keep every drum's repeats");
        lock (a, 0, plock_id::ratchet, 3.0f);
        CHECK (count()[36] == 3 && count()[42] == 3, "a ratchet lock is for all of them");
        setRepeats (a.steps[0], 42, 1); setRepeats (a.steps[0], -1, 1);
        CHECK (a.steps[0].ratchetSpan == 1 && mostRepeats (Mode::Drum, a.steps[0]) == 1, "back to single hits");
    }

    // --- 82. Arp keys that stand on no step ---------------------------------------
    {
        auto p = std::make_unique<Project>();
        auto& a = soloAct (*p, Mode::Arp, 4);
        a.arp.octaveRange = 1;
        for (int s = 0; s < 4; ++s) put (a, s, 60);
        a.arp.setExtraKey (64, true); a.arp.setExtraKey (67, true);
        CHECK (ons (*p, 1.0) == "0.00:60 0.25:64 0.50:67 0.75:60 ", "extra keys are in the arpeggio: " + ons (*p, 1.0));
        for (auto pat : { ArpPattern::AsPlaced, ArpPattern::Down, ArpPattern::Converge })
        { a.arp.pattern = pat; checkExportMatches (*p, 0.95, "extra keys"); }
        setKeyAndScale (a, 0, Scale::NaturalMinor, true);
        CHECK (a.arp.hasExtraKey (63) && ! a.arp.hasExtraKey (64) && a.arp.hasExtraKey (67), "they move with the scale");
        emptyAct (a);
        CHECK (! a.arp.hasExtraKey (67), "and go when the Act is cleared");
    }

    // --- 83. The look ahead says what then plays ------------------------------------
    for (int seed = 0; seed < 90 * more; ++seed)
    {
        if (notMine (seed)) continue;
        juce::Random r (8300 + seed);
        auto store = std::make_unique<Harness>();
        auto& h = *store;
        const Mode modes[] { Mode::Mono, Mode::Poly, Mode::Drum, Mode::Arp };
        const Mode mode = modes[seed % 4];
        auto& a = soloAct (h.project, mode, 5 + r.nextInt (12));
        const bool blocks = r.nextInt (3) == 0;
        h.project.songModeEnabled = false; h.project.blockSequencerEnabled = blocks;
        h.project.blocks[0].length = 1; h.project.blocks[0].cells[0].actIndex = 0;
        a.microTiming = r.nextBool() ? r.nextFloat() : 0.0f;
        const int kit[] { 36, 38, 42, 46 };
        for (int s = 0; s < a.length; ++s)
        {
            if (r.nextInt (3) == 0) continue;
            const int count = mode == Mode::Mono ? 1 : 1 + r.nextInt (3);
            for (int k = 0; k < count; ++k)
            {
                const float vel = 0.3f + 0.6f * r.nextFloat();
                auto& n = put (a, s, mode == Mode::Drum ? kit[k] : 48 + 7 * k + r.nextInt (7), vel);
                n.gate = 0.2f + 0.7f * r.nextFloat();
                if (r.nextInt (3) == 0) n.probability = 0.5f;
                if (mode == Mode::Drum) n.repeats = (juce::int8) juce::jmax (0, r.nextInt (6) - 2);
            }
            auto& st = a.steps[(size_t) s];
            if (r.nextInt (5) == 0) { st.trig.type = TrigConditionType::Percent; st.trig.percent = 50.0f; }
            else if (r.nextInt (5) == 0) { st.trig.type = TrigConditionType::Ratio; st.trig.ratioN = 1; st.trig.ratioM = 2; }
        }
        a.drum.lanes.clear();
        for (int note : kit) { DrumLane l; l.midiNote = note; a.drum.lanes.push_back (l); }
        if (mode == Mode::Drum && r.nextBool()) { a.drum.lanes[0].length = 3; a.drum.lanes[1].rateNum = 3; a.drum.lanes[1].rateDen = 2; }
        if (mode == Mode::Drum && r.nextInt (3) == 0) a.drum.lanes[3].muted = true;
        if (mode == Mode::Arp) a.arp.pattern = (ArpPattern) r.nextInt (9);
        if (r.nextInt (3) == 0) { a.chanceSeed = 77; a.chanceLoop = 2; }
        if (r.nextInt (3) == 0) a.velocityJitter = 0.4f;
        if (r.nextInt (3) == 0) a.motion.drift = 0.5f;
        if (r.nextInt (3) == 0) { a.lfos[0].depth = 0.4f; a.lfos[0].internalTargetParamID = lfo_target::probability; }

        h.start();
        const double one = 512.0 / 22050.0;
        h.runToPpq ((blocks ? 0.3 : 1.0 + r.nextInt (300) * 0.01));
        const double from = h.ph.ppq;
        StateLockType lock;
        Forecast ahead;
        const double steps = blocks ? 8.0 : 24.0;
        ahead.run (h.seq, h.project, lock, 0, steps);
        // By time, pitch and loudness against what the live one goes on to play.
        std::vector<std::string> said, did;
        auto line = [] (double at, int pitch) { return std::to_string (juce::roundToInt (at * 200.0)) + ":" + std::to_string (pitch); };
        const double lastly = steps / 4.0 - 0.2;
        int silent = 0;
        for (const auto& n : ahead.notes())
        {
            const double at = (n.at - ahead.from()) / 4.0;
            if (! n.plays) { ++silent; continue; }
            if (at > 0.02 && at < lastly) said.push_back (line (at, n.shown));
        }
        while (h.ph.ppq < from + lastly + 0.3)
        {
            const double base = h.ph.ppq - from;
            h.out.clear();
            h.seq.setCurrentBlockIndex (0);
            h.seq.processBlock (h.out, 512, &h.ph, 0.0, false, h.in, nullptr);
            for (const auto meta : h.out)
                if (meta.getMessage().isNoteOn())
                {
                    const double at = base + meta.samplePosition / 22050.0;
                    if (at > 0.02 && at < lastly) did.push_back (line (at, meta.getMessage().getNoteNumber()));
                }
            h.ph.ppq += one;
        }
        // The first moment may hold repeats booked before the look ahead began.
        std::set<std::string> a1 (said.begin(), said.end()), b1 (did.begin(), did.end());
        std::string missing, extra;
        auto near = [] (const std::set<std::string>& s, const std::string& x)
        {
            const auto c = x.find (':');
            const int t = std::stoi (x.substr (0, c));
            for (int d = -1; d <= 1; ++d) if (s.count (std::to_string (t + d) + x.substr (c)) > 0) return true;
            return false;
        };
        for (const auto& x : a1) if (! near (b1, x)) extra += " " + x;
        for (const auto& x : b1) if (! near (a1, x) && std::stoi (x) > 50) missing += " " + x;
        CHECK (extra.empty() && missing.empty() && ahead.isLive(), "look ahead, seed " + std::to_string (seed) + ": said but not played" + extra + "; played but not said" + missing);
    }
    {
        Harness h;                                      // stopped: from the top
        auto& a = soloAct (h.project, Mode::Mono, 4);
        for (int s = 0; s < 4; ++s) put (a, s, 60 + s);
        a.steps[2].muted = true;
        a.steps[3].trig.type = TrigConditionType::Ratio; a.steps[3].trig.ratioN = 1; a.steps[3].trig.ratioM = 2;
        StateLockType lock;
        Forecast ahead;
        ahead.run (h.seq, h.project, lock, 0, 7.5);
        std::string got;
        for (const auto& n : ahead.notes())
            if (n.at < 7.9) got += std::to_string (juce::roundToInt (n.at)) + (n.plays ? "+" : "-") + std::to_string (n.shown) + " ";
        CHECK (got == "0+60 1+61 2-62 3+63 4+60 5+61 6-62 7-63 " && ! ahead.isLive(), "look ahead while stopped: " + got);
    }

    if (failures == 0) { std::cout << "all sequencer song tests passed\n"; return 0; }
    std::cout << failures << " failure(s)\n";
    return 1;
}
