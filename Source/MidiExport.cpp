// MidiExport.cpp

#include "MidiExport.h"
#include "ChordTrack.h"
#include "KeyChange.h"
#include "SeqHelpers.h"
#include "ScaleUtil.h"
#include "ChordUtil.h"
#include "ArpHelpers.h"
#include "ActVoices.h"
#include "Develop.h"
#include "BlockWalk.h"
#include "Perform.h"

namespace gridtheory::midiexport
{

namespace
{
    // Fixed RNG seed — exports are deterministic (same project, same file).
    constexpr juce::int64 kExportSeed = 0x47726964;   // "Grid"

    struct RenderedNote { double on, off; int channel, pitch, vel; bool slide; int fireId; double fired; };

    // A note shape or a gliding CC lane (see ActiveSweep in Sequencer.h).
    struct RenderedSweep { double on, off; int channel; Sweep sweep; int fireId; int lane; double cut; };

    struct RenderState
    {
        juce::MidiMessageSequence seq;
        std::vector<RenderedNote> notes;    // written into seq by flushNotes
        juce::Random rng { kExportSeed };
        // Arp walk state — mirrors the Sequencer's members.
        int arpFireCounter = 0;
        int lastArpIdx     = 0;
        // CC lanes: last value per lane and the Act it came from, so the
        // file holds the same change-only stream the engine sends.
        const Act* ccAct = nullptr;
        std::array<int, kNumCcLanes> ccLast {};
        std::vector<RenderedSweep> sweeps;
        int fireId = 0;
        double fired = 0.0;          // when the step being rendered starts
        std::array<int, 17> lastProgram = [] { std::array<int, 17> a {}; a.fill (-1); return a; }();
        // Nothing starts before this: where the section began.
        double earliest = 0.0;
        // Build-ups: plays per lane and step of the Act playing now.
        const Act* accumAct = nullptr;
        std::array<std::array<int, 64>, kMaxDrumLanes + 1> accum {};
        // The project being exported (for the song-wide chord track).
        const Project* proj = nullptr;
        // The Song's energy line, over [cellFrom, cellTo) of the timeline.
        int energyCell = -1, energyNext = 0;
        double cellFrom = 0.0, cellTo = 1.0;
    };

    // CC lane values for the Act step `raw` on the Act's own clock, at the
    // step's straight-grid time (the engine sends them with the step's first
    // note group, so a swung step's CC can sit a little later live).
    void renderCcLanes (const Act& act, int raw, double atPpq, RenderState& rs)
    {
        auto endGlides = [&] (int lane)
        {
            for (auto& w : rs.sweeps)
                if (w.lane >= 0 && (lane < 0 || w.lane == lane)) w.cut = juce::jmin (w.cut, atPpq);
        };
        if (rs.ccAct != &act) { rs.ccLast.fill (-1); rs.ccAct = &act; endGlides (-1); }
        const auto pos = stepPosAt (act, raw, actLength (act));
        if (pos.offset > 0) return;
        const int ch = juce::jlimit (1, 16, act.midiChannel);
        for (int li = 0; li < kNumCcLanes; ++li)
        {
            const auto& L = act.ccLanes[(size_t) li];
            const int v = L.values[(size_t) juce::jlimit (0, 63, pos.step)];
            if (L.cc < 0 || L.cc > 127 || v < 0) continue;
            endGlides (li);
            if (v != rs.ccLast[(size_t) li])
                rs.seq.addEvent (juce::MidiMessage::controllerEvent (ch, L.cc, juce::jlimit (0, 127, v)),
                                 atPpq * kTicksPerQuarter);
            rs.ccLast[(size_t) li] = v;
            int target = v;
            const int away = ccGlideSteps (act, L, raw, target);
            if (away > 0 && target != v)
            {
                const double to = atPpq + away * 4.0 / juce::jmax (1, act.seqRateDivision);
                rs.sweeps.push_back ({ atPpq, to, ch, { kShapeCc + L.cc, NoteShape::None, 0.0f, (float) v, (float) target },
                                       0, li, to });
                rs.ccLast[(size_t) li] = -1;      // the glide moves it on
            }
        }
    }

    void addNote (RenderState& rs, int channel, int pitch, int vel127,
                  double onPpq, double durPpq, bool slide = false)
    {
        if (pitch < 0 || pitch > 127 || durPpq <= 0.0) return;
        rs.notes.push_back ({ onPpq, onPpq + durPpq, channel, pitch,
                              juce::jlimit (1, 127, vel127), slide, rs.fireId, rs.fired });
    }

    // Writes the collected notes, resolving the same pitch overlapping itself
    // the way the engine does: a slide onto the same pitch is a tie, anything
    // else ends the first note where the second starts.
    void flushNotes (RenderState& rs)
    {
        auto& ns = rs.notes;
        std::stable_sort (ns.begin(), ns.end(),
                          [] (const RenderedNote& a, const RenderedNote& b) { return a.on < b.on; });
        std::map<int, size_t> last;          // channel * 128 + pitch -> note
        std::map<int, size_t> tied;          // and the note that was last tied to it
        for (size_t i = 0; i < ns.size(); ++i)
        {
            auto& n = ns[i];
            const int key = n.channel * 128 + n.pitch;
            if (auto it = last.find (key); it != last.end() && ns[it->second].off > n.on + 1.0e-9)
            {
                auto& prev = ns[it->second];
                const auto tie = tied.find (key);
                const auto& owner = tie != tied.end() ? ns[tie->second] : prev;
                // Voices are rendered one after another, so the time of the
                // step says which came first; at one time, the leader did.
                const bool sameTime = std::abs (n.fired - owner.fired) < 1.0e-6;
                const bool earlier = sameTime ? n.fireId < owner.fireId : n.fired < owner.fired;
                // The same two rules as Sequencer::startNote: a slid note is
                // not cut by an echo of its own or an earlier step, nor is the note it was tied to by
                // an echo due at that moment.
                if ((prev.slide && (earlier || n.fireId == owner.fireId) && ! n.slide)
                    || (tie != tied.end() && earlier && n.on - owner.on < 1.0e-6))
                {
                    n.off = n.on;            // dropped below
                    continue;
                }
                if (prev.slide)
                {
                    tied[key] = i;
                    prev.off = n.off;
                    prev.slide = n.slide;
                    n.off = n.on;            // dropped below
                    continue;
                }
                prev.off = n.on;
            }
            else if (it != last.end())
                ns[it->second].off = juce::jmin (ns[it->second].off, n.on);   // rounding must not put it after n's start
            last[key] = i;
            tied.erase (key);
        }
        for (const auto& n : ns)
        {
            if (n.off <= n.on) continue;
            rs.seq.addEvent (juce::MidiMessage::noteOn (n.channel, n.pitch, (juce::uint8) n.vel),
                             n.on * kTicksPerQuarter);
            rs.seq.addEvent (juce::MidiMessage::noteOff (n.channel, n.pitch), n.off * kTicksPerQuarter);
        }

        // Movements stop where the next step's note starts on their channel,
        // and bend and pressure go back to rest there.
        for (const auto& w : rs.sweeps)
        {
            double cut = w.cut;
            const bool settles = w.sweep.dest < kShapeCc;
            if (settles)
                for (const auto& n : ns)
                    if (n.channel == w.channel && n.fireId != w.fireId && n.off > n.on && n.on > w.on - 1.0e-9)
                    { cut = juce::jmin (cut, n.on); break; }
            int last = -1;
            const double len = juce::jmax (1.0e-9, w.off - w.on);
            for (int k = 0;; ++k)
            {
                const double t = juce::jmin (w.off, w.on + k * kSweepStepPpq);
                if (t > cut + 1.0e-9) break;
                const int v = sweepValue (w.sweep, (t - w.on) / len, len);
                if (v != last) rs.seq.addEvent (sweepMessage<juce::MidiMessage> (w.sweep, w.channel, v), t * kTicksPerQuarter);
                last = v;
                if (t >= w.off) break;
            }
            const int rest = w.sweep.dest == kShapeBend ? 8192 : 0;
            if (settles && last != rest)
                rs.seq.addEvent (sweepMessage<juce::MidiMessage> (w.sweep, w.channel, rest), cut * kTicksPerQuarter);
        }
        rs.sweeps.clear();
        ns.clear();
    }

    // Render one lane group of one act step: the step `stepIdx`, carrying only
    // the drum lanes in `laneMask` (all lanes outside polymeter). Mirrors
    // Sequencer::onActStepAdvance + fireStep minus trig conditions,
    // probability rolls and LFO modulation (see header).
    // stepScale: lane step length in Act steps (per-lane rate), 1 otherwise.
    void renderStepGroup (const Act& act, int raw, int stepIdx, juce::uint32 laneMask,
                          double atPpq, const PLockResolved& outerLocks, RenderState& rs,
                          double stepScale, float swing, const CanonVoice* voice = nullptr);

    // Render ONE step of lane clock `clock` (raw counter `raw` on that clock)
    // firing at absolute ppq `atPpq`. A polymetric Drum Act fans out into one
    // group per distinct lane step, exactly like the live engine's boundary
    // walk; the unity clock is the Act's own step grid.
    void renderOneStep (const Act& act, int raw, double atPpq,
                        const PLockResolved& outerLocks, RenderState& rs,
                        LaneClock clock = {})
    {
        if (clock.isUnity())
            renderCcLanes (act, raw, atPpq, rs);
        LaneStepGroup groups[kMaxDrumLanes + 1];
        const int nGroups = laneStepGroups (act, raw, groups, clock);
        for (int gi = 0; gi < nGroups; ++gi)
            renderStepGroup (act, raw, groups[gi].stepIdx, groups[gi].laneMask,
                             atPpq, outerLocks, rs, clock.actStepsPerLaneStep(),
                             groups[gi].swing);
    }

    // Render every step of the Act's NON-unity lane clocks whose base time
    // lies in [from, to), counted from the section anchor `anchorPpq`.
    void renderRateLanes (const Act& act, double anchorPpq, double from, double to,
                          const PLockResolved& outerLocks, RenderState& rs)
    {
        LaneClock clocks[kMaxDrumLanes + 1];
        const int nClocks = actLaneClocks (act, clocks);
        if (nClocks <= 1) return;
        const double actStepPpq = 4.0 / (double) juce::jmax (1, act.seqRateDivision);
        for (int ci = 1; ci < nClocks; ++ci)
        {
            const double clkPpq = actStepPpq * clocks[ci].actStepsPerLaneStep();
            int raw = juce::jmax (0, (int) std::ceil ((from - anchorPpq) / clkPpq - 1.0e-9));
            for (;; ++raw)
            {
                const double base = anchorPpq + (double) raw * clkPpq;
                if (base >= to - 1.0e-9) break;
                renderOneStep (act, raw, base, outerLocks, rs, clocks[ci]);
            }
        }
    }

    // Canon voices whose steps start in [from, to), counted from the section
    // anchor. Voices are already in (their delay wraps into the loop), which
    // is what the plugin plays from the second time round.
    void renderCanonVoices (const Act& act, double anchorPpq, double from, double to,
                            const PLockResolved& outerLocks, RenderState& rs)
    {
        if (! canonActive (act)) return;
        const double actStepPpq = 4.0 / (double) juce::jmax (1, act.seqRateDivision);
        for (const auto& v : act.canon)
        {
            if (! v.on) continue;
            const double scale = canonRate (v).actStepsPerLaneStep();
            const double clkPpq = actStepPpq * scale;
            const double anchor = anchorPpq + canonDelayPpq (v, actStepPpq);
            for (int raw = (int) std::ceil ((from - anchor) / clkPpq - 1.0e-9);; ++raw)
            {
                const double base = anchor + (double) raw * clkPpq;
                if (base >= to - 1.0e-9) break;
                const int at = canonWrapRaw (act, raw);
                const auto pos = rhythmPosAt (act, at, v.reverse);
                if (pos.offset > 0) continue;
                renderStepGroup (act, at, pos.step, kAllLanesMask,
                                 base, outerLocks, rs, scale, act.microTiming, &v);
            }
        }
    }

    void renderStepGroup (const Act& act, int raw, int stepIdx, juce::uint32 laneMask,
                          double atPpq, const PLockResolved& outerLocks, RenderState& rs,
                          double stepScale, float swing, const CanonVoice* voice)
    {
        stepIdx = juce::jlimit (0, 63, stepIdx);
        // What the arrangement adds here. (rs.proj is our own copy.)
        const float energy = rs.energyCell < 0 ? -1.0f
            : energyAt (rs.proj->song, rs.energyCell, rs.energyNext, (float) ((atPpq - rs.cellFrom) / (rs.cellTo - rs.cellFrom)));
        const LiveMods mods = playMods (*rs.proj, {}, outerLocks, energy, 0);
        const_cast<Act&> (act).driftLive = mods.drift;
        const_cast<Act&> (act).fillLive  = mods.fill;
        GridStep loopScratch;
        const auto& step = (loopsActive (act) || voice != nullptr)
                         ? assembleStep (act, raw, loopScratch, voice != nullptr && voice->reverse)
                         : act.steps[(size_t) stepIdx];
        const StepPos here = rhythmPosAt (act, raw, voice != nullptr && voice->reverse);

        const double stepPpq = 4.0 / (double) juce::jmax (1, act.seqRateDivision)
                             * juce::jlimit (0.25, 4.0, stepScale);

        // Arp fill-in: a column with no own notes that is covered by an
        // earlier long note still triggers the arp (one walk per column).
        GridStep synthStep;
        const GridStep* evalStep = &step;
        if (act.mode == Mode::Arp && ! step.muted && step.notes.empty())
        {
            for (int origin = stepIdx - 1; origin >= 0; --origin)
            {
                bool found = false;
                for (const auto& nn : act.steps[(size_t) origin].notes)
                {
                    int span = juce::jmax (1, nn.lengthSteps);
                    if (origin + span - 1 >= stepIdx)
                    {
                        Note placeholder = nn;
                        placeholder.lengthSteps = 1;
                        synthStep.notes.push_back (placeholder);
                        evalStep = &synthStep;
                        found = true;
                        break;
                    }
                }
                if (found) break;
            }
        }

        GridStep devScratch;
        int ruleSemis = 0;
        evalStep = &developStep (act, *evalStep, stepIdx, voice != nullptr ? placeOf (act, here) : placeAt (act, raw, stepScale),
                                 devScratch, ruleSemis);

        if (evalStep->muted || evalStep->notes.empty()) return;
        // The export is the pattern as it plays with Fill OFF: FILL steps are
        // the variation you perform, so they stay out (and !FILL steps stay in).
        // Its Otherwise is what plays instead.
        const StepFx fx = readStepFx (*evalStep);
        const bool otherwise = evalStep->trig.type == TrigConditionType::Fill;
        if (otherwise && ! fx.hasElse) return;

        // Swing + per-step humanise nudge shift the audible fire time.
        const double onBeat = atPpq
                            + actSwingPpq (act, raw, stepPpq, modSwing (act, swing, mods.swing, outerLocks.swing))
                            + stepNudge (act, stepIdx) * stepPpq;
        // Grace notes start early; at the start of a section there is no
        // earlier, so they are left out and nothing plays before it.
        const double wantLead = ornamentLead (act, stepIdx) * stepPpq;
        const double startPpq = juce::jmax (onBeat - wantLead, juce::jmin (atPpq, rs.earliest));
        const double leadSteps = juce::jmax (0.0, onBeat - startPpq) / stepPpq;
        const double firePpq = juce::jmax (onBeat, startPpq);
        ++rs.fireId;
        rs.fired = startPpq;
        if (rs.accumAct != &act) { for (auto& row : rs.accum) row.fill (0); rs.accumAct = &act; }

        PLockResolved pl = mergeLocks (resolvePLocks (evalStep->pLocks), outerLocks);

        auto ratchetFor = [&] (int count) { return juce::jlimit (1, 8, pl.overrideRatchet ? pl.ratchet : count); };
        const int arpRateMul = (act.mode == Mode::Arp) ? arpRateMultiplier (act) : 1;
        const int stepTicks  = here.ticks;
        const int firesPerRepeat = arpRateMul * (act.mode == Mode::Arp ? stepTicks : 1);
        const int mostFires = ratchetFor (mostRepeats (act.mode, *evalStep)) * firesPerRepeat;
        const int ratchetSpan = ratchetSpanOf (act, *evalStep, stepIdx, pl.overrideRatchet);

        const int leadChannel = juce::jlimit (1, 16, act.midiChannel);
        const int channel = voice != nullptr && voice->channel > 0
                          ? juce::jlimit (1, 16, voice->channel) : pl.channel > 0 ? pl.channel : leadChannel;
        const int axis = voice != nullptr ? canonAxis (act) : 60;
        const bool pitched = act.mode != Mode::Drum && act.mode != Mode::Chord;
        const int totalSemiOffset = pl.transposeSemis + 12 * act.octaveTranspose + ruleSemis + (pitched ? mods.semis : 0);

        bool anyDrumSoloed = false;
        if (act.mode == Mode::Drum)
            for (const auto& lane : act.drum.lanes)
                if (lane.soloed) { anyDrumSoloed = true; break; }

        auto findDrumLane = [&act] (int pitch) -> const DrumLane*
        {
            for (const auto& lane : act.drum.lanes)
                if (lane.midiNote == pitch) return &lane;
            return nullptr;
        };

        // Song-wide chord track, read at the step's straight-grid time.
        const Act* chordSrc = rs.proj != nullptr
                            ? chordTrackFor (*rs.proj, (int) (&act - rs.proj->acts.data())) : nullptr;
        const ChordAt chordNow = chordSrc != nullptr ? chordTrackAt (*chordSrc, atPpq) : ChordAt{};

        const KeyChange keyChange = pitched && rs.proj != nullptr ? keyChangeFor (*rs.proj, act, outerLocks) : KeyChange{};

        struct Resolved { int pitch; float velScale; int channelOverride; };
        auto resolvePitches = [&] (const Note& n) -> std::vector<Resolved>
        {
            std::vector<Resolved> result;
            switch (act.mode)
            {
                case Mode::Mono:
                case Mode::Poly:
                    result.push_back ({ juce::jlimit (0, 127, n.pitch), 1.0f, -1 });
                    break;

                case Mode::Drum:
                {
                    int p = juce::jlimit (0, 127, n.pitch);
                    if (auto* lane = findDrumLane (p))
                    {
                        if (lane->muted || ((mods.lanesOff >> (lane - act.drum.lanes.data())) & 1) != 0) break;
                        if (anyDrumSoloed && ! lane->soloed) break;
                        result.push_back ({ p, juce::jmax (0.0f, lane->velocityScale),
                                            lane->channelOverride });
                    }
                    else
                        result.push_back ({ p, 1.0f, -1 });
                    break;
                }

                case Mode::Arp:
                {
                    auto pat   = act.arp.pattern;
                    auto pools = buildArpPools (act, {});   // no live held chord offline
                    const auto& walkPool = (pat == ArpPattern::AsPlaced)
                                           ? pools.placedPool : pools.sortedPool;
                    if (walkPool.empty()) break;
                    int sz  = (int) walkPool.size();
                    int idx = arpIndexFor (pat, rs.arpFireCounter, sz,
                                           rs.lastArpIdx, rs.rng);
                    ++rs.arpFireCounter;
                    rs.lastArpIdx = idx;
                    int p = walkPool[(size_t) juce::jlimit (0, sz - 1, idx)];
                    result.push_back ({ juce::jlimit (0, 127, p), 1.0f, -1 });

                    if (evalStep->chordStab)
                    {
                        result.clear();
                        for (int pp : pools.sortedPool)
                            result.push_back ({ juce::jlimit (0, 127, pp), 1.0f, -1 });
                    }
                    break;
                }

                case Mode::Chord:
                {
                    int  octOv = (n.chordOctaveOverride > -90) ? n.chordOctaveOverride : -1;
                    auto vcOv  = (n.chordVoicingOverride < 0)
                                   ? (ChordVoicing) -1
                                   : (ChordVoicing) n.chordVoicingOverride;
                    for (int p : buildChord (act, juce::jmax (0, n.pitch), octOv, vcOv))
                        result.push_back ({ juce::jlimit (0, 127, p), 1.0f, -1 });
                    break;
                }
            }
            return result;
        };

        const bool arpSingleTrigger = (act.mode == Mode::Arp);

        if (pl.program >= 0 && rs.lastProgram[(size_t) channel] != pl.program)
        {
            rs.seq.addEvent (juce::MidiMessage::programChange (channel, pl.program), startPpq * kTicksPerQuarter);
            rs.lastProgram[(size_t) channel] = pl.program;
        }
        juce::uint32 played = 0;
        bool elseSent = false, shapeSent = false;

        for (int r = 0; r < mostFires; ++r)
        {
            bool firedThisRatchet = false;

            for (const auto& written : evalStep->notes)
            {
                Note n = written;
                if (arpSingleTrigger && firedThisRatchet) break;
                if (! noteInLaneMask (act, n, laneMask)) continue;
                const int totalFires = ratchetFor (noteRepeats (act.mode, *evalStep, written)) * firesPerRepeat;
                if (r >= totalFires) continue;
                const RatchetHit hit = ratchetShapeAt (*evalStep, r, totalFires, ratchetSpan);
                if (! densityKeeps (act, stepIdx, n.velocity, mods.density)) continue;

                const auto* lane = act.mode == Mode::Drum ? findDrumLane (written.pitch) : nullptr;
                const int ticks = act.mode == Mode::Arp || (lane != nullptr && laneLength (act, *lane) != actLength (act)) ? 1 : stepTicks;
                int bit = kOrphanLaneBit;
                if (laneMask != kAllLanesMask)
                    if (const int li = drumLaneIndexForPitch (act, written.pitch); li >= 0) bit = li;
                if (otherwise && act.mode == Mode::Drum && fx.elsePitch >= 0)
                {
                    if (elseSent && r == 0) continue;
                    elseSent = true;
                    n.pitch = fx.elsePitch;
                }
                const int grown = otherwise || ! fx.accumulates() ? 0
                                : accumulatorSteps (fx, voice != nullptr ? rhythmPosAt (act, raw, voice->reverse).pass
                                                                         : rs.accum[(size_t) bit][(size_t) stepIdx]);

                auto pitches = resolvePitches (n);
                if (voice != nullptr)
                    for (auto& r2 : pitches)
                        r2.pitch = canonPitch (r2.pitch, act, *voice, axis);
                if (chordNow.valid)
                    for (auto& r : pitches)
                        r.pitch = followPitch (r.pitch, act, chordNow, act.chordFollow);
                const int noteTicks = arpSingleTrigger || act.mode == Mode::Drum
                                    ? ticks * (act.mode == Mode::Drum ? juce::jmax (1, n.lengthSteps) : 1)
                                    : columnsToTicks (act, raw, n.lengthSteps, voice != nullptr && voice->reverse);
                const double hitScale = act.mode == Mode::Arp ? (double) stepTicks : (double) ticks;
                const double baseSteps = totalFires == 1 ? (double) noteTicks : hit.length * hitScale;
                const bool slide = act.mode == Mode::Mono && n.slide && r == totalFires - 1
                                && (voice == nullptr || channel != leadChannel);

                for (const auto& res : pitches)
                {
                    float v = applyVelocityCurve (n.velocity, accentStep (act, stepIdx),
                                                  act.velocityCurve,
                                                  act.velocityJitter, rs.rng);
                    v *= res.velScale;
                    if (pl.overrideVelocity) v = pl.velocity;
                    else if (const float slid = slidingVelocity (act, stepIdx); slid >= 0.0f) v = slid;
                    v += fx.accVel * (float) grown;
                    if (otherwise) v *= fx.elseVel;
                    v *= hit.velScale * mods.velocity;
                    if (voice != nullptr) v *= juce::jlimit (0.0f, 1.0f, voice->level);
                    v = juce::jlimit (0.0f, 1.0f, v);

                    float gate = pl.overrideGate ? pl.gate : n.gate;
                    gate = juce::jlimit (0.05f, 1.0f, gate);

                    const int degrees = pitched ? pl.transposeDegrees + hit.degrees + mods.degrees + fx.accDeg * grown
                                                + (otherwise ? fx.elseDeg : 0) : 0;
                    const int emitChan = pl.channel <= 0 && res.channelOverride > 0
                                       ? juce::jlimit (1, 16, res.channelOverride) : channel;

                    // The same sums as Sequencer::fireStep, in steps.
                    double hold = baseSteps * (double) gate * (double) mods.length;
                    if (slide)
                        hold = slideHoldSteps (act, raw, stepIdx, totalFires == 1 ? noteTicks : ratchetSpan * ticks,
                                               modSwing (act, juce::jlimit (0.0f, 1.0f, act.microTiming), mods.swing, outerLocks.swing),
                                               voice != nullptr && voice->reverse)
                             - (totalFires == 1 ? 0.0 : hit.start * hitScale);
                    const double late = strumDelay (act, *evalStep, written, pl.overrideStrum ? pl.strum : 0.0f)
                                      * (totalFires == 1 ? 1.0 : juce::jmin (1.0, hit.length));
                    hold = juce::jmax (juce::jmin (hold, 0.05), hold - late);
                    const double at = hit.start * hitScale + late;

                    StepFx ornament = fx;
                    if (otherwise) ornament.orn = Ornament::None;
                    NoteHit hits[kMaxNoteHits];
                    const int nHits = ornamentHits (act, ornament, written.pitch,
                                                    act.mode == Mode::Drum && fx.orn == Ornament::Trill ? baseSteps : hold,
                                                    leadSteps, r == 0, totalFires > 1, hits);
                    for (int h = 0; h < nHits; ++h)
                        addNote (rs, emitChan,
                                 juce::jlimit (0, 127, keyChange.apply (shiftDegrees (res.pitch, act, degrees + (pitched ? hits[h].degrees : 0))
                                                                        + totalSemiOffset)),
                                 (int) std::round (juce::jlimit (0.0f, 1.0f, v * hits[h].vel) * 127.0f),
                                 firePpq + (at + hits[h].at) * stepPpq, hits[h].hold * stepPpq, slide && hits[h].last);
                    if (r == 0 && ! otherwise && ! shapeSent && fx.shape != NoteShape::None
                        && (voice == nullptr || channel != leadChannel))
                    {
                        shapeSent = true;
                        const double on = firePpq + at * stepPpq;
                        const double off = on + (totalFires == 1 ? hold : (double) (ratchetSpan * ticks)) * stepPpq;
                        rs.sweeps.push_back ({ on, off, emitChan, { fx.shapeDest, fx.shape, fx.shapeAmt, 0.0f, 0.0f }, rs.fireId, -1, off });
                    }
                    if (! otherwise) played |= 1u << bit;
                    firedThisRatchet = true;
                }
            }
        }
        if (voice == nullptr)
            for (int b = 0; b <= kOrphanLaneBit; ++b)
                if ((played >> b) & 1u) ++rs.accum[(size_t) b][(size_t) stepIdx];
    }

    // Shared walking state for Block/Song rendering.
    struct FlattenState
    {
        int    activeAct   = -1;      // -1 = nothing playing yet
        int    actRaw      = 0;       // continuing act step counter
        double nextStepPpq = 0.0;     // absolute ppq of the next act step
        double actAnchorPpq = 0.0;    // where the current act section started (raw 0)
        double windowFrom  = 0.0;     // end of the last rendered window
        double earliest    = 0.0;     // steps do not start before this (see RenderState)
        bool   silent      = false;   // inside a BLANK cell window
        bool   played      = false;   // since the section started
        PLockResolved cellLocks;      // Block-cell locks for the current cell
        PLockResolved songLocks;      // Song-cell locks for the current cell
        BlockWalk walk;               // which cell comes when
        juce::uint32 salt = 0;
    };

    // Fire all act steps that fall inside [from, to).
    void renderActWindow (const Project& proj, FlattenState& fs,
                          double to, RenderState& rs)
    {
        const double from = fs.windowFrom;
        fs.windowFrom = juce::jmax (fs.windowFrom, to);
        if (fs.activeAct < 0 || fs.silent) return;
        const auto& act = proj.acts[(size_t) juce::jlimit (0, 15, fs.activeAct)];
        const double stepPpq = 4.0 / (double) juce::jmax (1, act.seqRateDivision);
        const auto locks = mergeLocks (fs.cellLocks, fs.songLocks);
        fs.played = true;
        rs.earliest = fs.earliest;
        while (fs.nextStepPpq < to - 1.0e-9)
        {
            renderOneStep (act, fs.actRaw, fs.nextStepPpq, locks, rs);
            ++fs.actRaw;
            fs.nextStepPpq += stepPpq;
        }
        // Lanes at their own rate walk their own clocks from the section
        // anchor, like the live engine.
        renderRateLanes (act, fs.actAnchorPpq, from, to, locks, rs);
        renderCanonVoices (act, fs.actAnchorPpq, from, to, locks, rs);
    }

    // Process one Block cell arriving at absolute ppq `cellStart`.
    void enterBlockCell (Project& proj, const Block& block, int rawCell,
                         double cellStart, FlattenState& fs)
    {
        const int cellIdx = fs.walk.at (block, (int) (&block - proj.blocks.data()), fs.salt, rawCell);
        const auto& cell = block.cells[(size_t) juce::jlimit (0, 63, cellIdx)];
        fs.cellLocks = resolvePLocks (cell.pLocks);

        if (cell.actIndex == kBlockCellBlank) { fs.silent = true; return; }
        // The step a new Act starts with cannot begin before the Act does.
        if (fs.silent || (cell.actIndex >= 0 && cell.actIndex != fs.activeAct)) fs.earliest = cellStart;
        fs.silent = false;

        if (cell.actIndex >= 0 && cell.actIndex < (int) proj.acts.size())
        {
            const bool retrigger = cell.retriggerOverride.value_or (true);
            if (cell.actIndex != fs.activeAct || retrigger)
            {
                // Passes go on counting over a restart (Sequencer::bankPasses).
                if (retrigger && fs.activeAct >= 0 && fs.played)
                {
                    auto& ending = proj.acts[(size_t) fs.activeAct];
                    ending.passBase += passesBegun (ending, fs.actAnchorPpq, cellStart);
                    fs.played = false;
                }
                fs.activeAct   = cell.actIndex;
                if (retrigger)
                {
                    fs.actRaw       = 0;
                    fs.nextStepPpq  = cellStart;
                    fs.actAnchorPpq = cellStart;
                }
            }
        }
        // Empty cell (or first cell unstamped): carry forward. If nothing has
        // ever been stamped, activeAct stays -1 and the window renders silence.
    }

    juce::MidiFile finalise (RenderState& rs, double bpm, const juce::String& name, const BarGrid& bars)
    {
        flushNotes (rs);
        juce::MidiMessageSequence meta;
        meta.addEvent (juce::MidiMessage::textMetaEvent (3, name), 0.0);
        if (bpm > 1.0)
            meta.addEvent (juce::MidiMessage::tempoMetaEvent (
                               (int) std::round (60000000.0 / bpm)), 0.0);
        meta.addEvent (juce::MidiMessage::timeSignatureMetaEvent (bars.num, bars.den), 0.0);

        rs.seq.sort();
        rs.seq.updateMatchedPairs();

        juce::MidiFile mf;
        mf.setTicksPerQuarterNote (kTicksPerQuarter);
        mf.addTrack (meta);
        mf.addTrack (rs.seq);
        return mf;
    }
} // namespace

// The project to render: a copy, because passes are counted in the Acts.
static std::unique_ptr<Project> exportCopy (const Project& source)
{
    auto p = std::make_unique<Project> (source);
    clearRuntime (*p);
    return p;
}

// Grid steps until a loop of `len` steps plays the same again, paths, turns
// and rules included.
static int repeatSteps (const Act& act, int len)
{
    const auto t = stepTimes (act, len);
    const int steps = len % gridSplitOf (act) == 0 ? len / gridSplitOf (act) : len;
    return (int) juce::jmin ((juce::int64) kMaxExportSteps + 1,
               (juce::int64) t.total * (std::lcm (t.cycle, motionCycle (act, steps)) / t.cycle));
}

static int lanesCycleSteps (const Act& act)
{
    const int al = actLength (act);
    if (actHasVoices (act) && (loopsActive (act) || canonActive (act)))
    {
        // Separate loops: until they line up. Canon voices: until every
        // playhead is back at the start of that together (num and den are at
        // most 4, so in twelfths of a cycle everything is whole).
        const int base = loopsCycleSteps (act, kMaxExportSteps);
        juce::int64 cycle = std::lcm ((juce::int64) base, (juce::int64) repeatSteps (act, rhythmLength (act)));
        for (const auto& v : act.canon)
        {
            if (! v.on || cycle > kMaxExportSteps) continue;
            const auto c = canonRate (v);
            // The voice repeats every base * den / num Act steps; the first
            // whole number of cycles that is a multiple of it:
            const juce::int64 num = (juce::int64) base * c.den;
            const juce::int64 g = std::gcd (num, cycle * c.num);
            cycle *= num / g;
        }
        if ((act.microTiming > 0.0f) && (cycle & 1) != 0) cycle *= 2;
        if (cycle <= kMaxExportSteps) return (int) cycle;
        return juce::jmax (al, (kMaxExportSteps / al) * al);
    }
    // (A plain Ping-pong exports one length of the Act, as it always has.)
    const auto times = stepTimes (act, al);
    int actPeriod = times.any ? times.total : al;
    if (motionCycle (act, al / (al % gridSplitOf (act) == 0 ? gridSplitOf (act) : 1)) > 1) actPeriod = repeatSteps (act, al);
    if (actPeriod > kMaxExportSteps) return juce::jmax (al, (kMaxExportSteps / al) * al);
    if (! actIsPolymetric (act)) return actPeriod;

    // Least common multiple of every lane's period in Act steps (the Act's
    // own length is always one of them, via orphan notes). A lane of length L
    // at rate num/den repeats every L * den / num Act steps, so work in units
    // of 1/N Act step, N = lcm of every rate numerator (at most 12), where
    // every period is an integer; the result is a multiple of al * N and so
    // divides back down to whole Act steps.
    auto gcd64 = [] (juce::int64 a, juce::int64 b)
    { while (b != 0) { const auto t = a % b; a = b; b = t; } return a; };

    juce::int64 N = 1;
    for (const auto& lane : act.drum.lanes)
    {
        const juce::int64 n = laneRate (lane).num;
        N = N / gcd64 (N, n) * n;
    }

    // Swing alternates on the clock's raw parity, so a swung loop of odd
    // length only repeats exactly after two passes. (On a split grid the
    // swing itself repeats every two ORIGINAL steps.)
    const juce::int64 swingPair = 2 * gridSplitOf (act);
    auto swungPeriod = [swingPair, gcd64] (juce::int64 len, float swing)
    { return swing > 0.0f ? len / gcd64 (len, swingPair) * swingPair : len; };

    const juce::int64 cap = (juce::int64) kMaxExportSteps * N;
    juce::int64 cycle = swungPeriod (actPeriod, juce::jlimit (0.0f, 1.0f, act.microTiming)) * N;
    for (const auto& lane : act.drum.lanes)
    {
        const auto r = laneRate (lane);
        const int own = laneLength (act, lane), split = own % gridSplitOf (act) == 0 ? gridSplitOf (act) : 1;
        // A turning lane takes that many more rounds to come back.
        const int rounds = lane.turn == 0 ? 1 : own / split / std::gcd (own / split, wrapInto (lane.turn, own / split));
        const juce::int64 l = swungPeriod (own == al ? std::lcm ((juce::int64) actPeriod, (juce::int64) own * rounds)
                                                     : (juce::int64) own * rounds, laneSwing (act, lane))
                            * r.den * (N / r.num);
        cycle = cycle / gcd64 (cycle, l) * l;
        if (cycle > cap) break;
    }
    if (cycle <= cap) return (int) (cycle / N);
    // Too long to export whole: as many complete Act passes as fit.
    return juce::jmax (al, (kMaxExportSteps / al) * al);
}

int polymeterCycleSteps (const Act& act)
{
    const int base = lanesCycleSteps (act);
    // Build-ups: long enough to hear them come round (or arrive).
    juce::int64 times = 1;
    for (int s = 0; s < actLength (act); ++s)
    {
        if (! stepIsOnset (act.steps[(size_t) s])) continue;
        const auto fx = readStepFx (act.steps[(size_t) s]);
        if (fx.accumulates()) times = std::lcm (times, (juce::int64) accumulatorPeriod (fx));
        if (times * base > kMaxExportSteps) return juce::jmax (base, kMaxExportSteps / base * base);
    }
    return (int) (times * base);
}

juce::MidiFile exportAct (const Project& source, int actIndex, double bpm, int tsNum, int tsDen)
{
    const auto copy = exportCopy (source);
    auto& p = *copy;
    RenderState rs;
    rs.proj = &p;
    const auto& act = p.acts[(size_t) juce::jlimit (0, 15, actIndex)];
    const double stepPpq = 4.0 / (double) juce::jmax (1, act.seqRateDivision);
    int len = polymeterCycleSteps (act);
    // Following the chord track: export until the Act and the progression
    // line up again (both start at ppq 0), so the file has every chord.
    if (const Act* track = chordTrackFor (p, juce::jlimit (0, 15, actIndex)))
    {
        const juce::int64 actRate = juce::jlimit (1, 64, act.seqRateDivision);
        const juce::int64 tRate   = juce::jlimit (1, 64, track->seqRateDivision);
        const juce::int64 a = (juce::int64) len * tRate;               // both in 1/(actRate*tRate) bars
        const juce::int64 b = (juce::int64) (stepTimes (*track, actLength (*track)).any ? stepTimes (*track, actLength (*track)).total : actLength (*track)) * actRate;
        juce::int64 g = a, h = b;
        while (h != 0) { const auto t = g % h; g = h; h = t; }
        const juce::int64 l = a / g * b;
        if (l % tRate == 0 && l / tRate <= kMaxExportSteps) len = (int) (l / tRate);
        else len = juce::jmax (len, (kMaxExportSteps / len) * len);
    }
    for (int raw = 0; raw < len; ++raw)
        renderOneStep (act, raw, (double) raw * stepPpq, {}, rs);
    renderRateLanes (act, 0.0, 0.0, (double) len * stepPpq, {}, rs);
    renderCanonVoices (act, 0.0, 0.0, (double) len * stepPpq, {}, rs);
    return finalise (rs, bpm, act.name, barGridFor (tsNum, tsDen));
}

juce::MidiFile exportBlock (const Project& source, int blockIndex, double bpm, int tsNum, int tsDen)
{
    const auto copy = exportCopy (source);
    auto& p = *copy;
    const auto bars = barGridFor (tsNum, tsDen);
    RenderState rs;
    rs.proj = &p;
    FlattenState fs;
    const auto& block = p.blocks[(size_t) juce::jlimit (0, 15, blockIndex)];
    const double cellPpq = blockCellPpq (block, bars.barPpq);
    const int len = blockPassArrivals (block, (int) (&block - p.blocks.data()));

    for (int raw = 0; raw < len; ++raw)
    {
        const double cellStart = (double) raw * cellPpq;
        enterBlockCell (p, block, raw, cellStart, fs);
        renderActWindow (p, fs, cellStart + cellPpq, rs);
    }
    return finalise (rs, bpm, block.name, bars);
}

juce::MidiFile exportSong (const Project& source, double bpm, int tsNum, int tsDen)
{
    const auto copy = exportCopy (source);
    auto& p = *copy;
    const auto bars = barGridFor (tsNum, tsDen);
    RenderState rs;
    rs.proj = &p;
    FlattenState fs;
    const auto& song = p.song;
    const int len = juce::jlimit (1, 64, song.length);
    const int lo  = juce::jlimit (0, len - 1, song.loopStart);
    const int hi  = juce::jlimit (lo, len - 1, song.loopEnd);
    const int loopLen = hi - lo + 1;

    int    activeBlock = -1;
    int    blockRaw    = 0;       // continuing block cell counter
    double cursor      = 0.0;     // absolute ppq

    for (int rawSong = 0; rawSong < loopLen; ++rawSong)
    {
        const int songIdx = lo + applyTransportMode (rawSong, loopLen,
                                                     song.transportMode);
        const auto& sc = song.cells[(size_t) juce::jlimit (0, 63, songIdx)];
        fs.songLocks = resolvePLocks (sc.pLocks);
        fs.earliest  = cursor;

        // Stamp or carry the Block. A stamped DIFFERENT block restarts its
        // cell walk (mirrors the ppq-anchor retrigger in the live engine).
        if (sc.blockIndex >= 0 && sc.blockIndex < (int) p.blocks.size()
            && sc.blockIndex != activeBlock)
        {
            activeBlock = sc.blockIndex;
            blockRaw    = 0;
            fs.salt     = (juce::uint32) rawSong;
        }
        if (activeBlock < 0)
        {
            // Nothing stamped yet — a leading un-stamped cell renders
            // silence for its CONFIGURED duration (explicit bars, else
            // cycleCount treated as bars — there's no carried block whose
            // cycle length could apply), so later cells stay on time.
            cursor += bars.barPpq * (double) (sc.explicitBars.has_value()
                                          ? juce::jmax (1, *sc.explicitBars)
                                          : juce::jmax (1, sc.cycleCount));
            continue;
        }

        const auto& block = p.blocks[(size_t) activeBlock];
        const double cellPpq = blockCellPpq (block, bars.barPpq);

        // Cell duration: explicit bars beat cycles (length * cycleCount
        // block-cell arrivals). A Song cell can only end where a Block cell
        // does, so bars that do not divide evenly round up, as they do live.
        const int arrivals = songCellArrivals (sc, block, bars.barPpq);
        if (song.energyOn)
        {
            rs.energyCell = juce::jlimit (0, 63, songIdx);
            rs.energyNext = lo + applyTransportMode (rawSong + 1, loopLen, song.transportMode);
            rs.cellFrom = cursor;
            rs.cellTo   = cursor + arrivals * cellPpq;
        }

        for (int a = 0; a < arrivals; ++a)
        {
            enterBlockCell (p, block, blockRaw, cursor, fs);
            ++blockRaw;
            renderActWindow (p, fs, cursor + cellPpq, rs);
            cursor += cellPpq;
        }
    }
    return finalise (rs, bpm, "Song", bars);
}

bool writeMidiFile (const juce::MidiFile& mf, const juce::File& dest)
{
    if (dest.exists()) dest.deleteFile();
    juce::FileOutputStream os (dest);
    if (! os.openedOk()) return false;
    // MidiFile::writeTo returns false on failure; flush happens on destruct.
    return const_cast<juce::MidiFile&> (mf).writeTo (os, 1);
}

} // namespace gridtheory::midiexport
