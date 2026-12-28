// PluginProcessor.cpp
//
// Wires the Sequencer into processBlock. The sequencer reads the live
// Project state (protected by stateLock) and emits MIDI note events.
//
// XML serialization covers Project (Acts with steps/notes, Blocks with cells,
// Song structure, instance-level mode & clock source). Enough for session
// round-trips and presets.

#include "PluginProcessor.h"
#include "Progression.h"
#include "SongTools.h"
#include "PluginEditor.h"
#include "Controllers/ControllerHub.h"
#include "Develop.h"

using namespace gridtheory;

namespace
{
    // Swap two Projects WITHOUT putting one on the stack.
    //
    // std::swap would resolve to the generic three-move template, which
    // materialises a full 550,624-byte automatic temporary. Combined with the
    // caller's own local that is over 1 MB in a single stack frame, which is
    // the entire default thread stack reserve on Windows. The temporary lives
    // on the heap instead; the three moves are still just pointer steals, so
    // no note vector is freed while the lock is held.
    void swapProjectsViaHeap (Project& a, Project& b,
                              std::unique_ptr<Project>& scratch)
    {
        jassert (scratch != nullptr);
        *scratch = std::move (a);
        a        = std::move (b);
        b        = std::move (*scratch);
    }
}

namespace
{
    // XML helpers -------------------------------------------------------------

    juce::String modeToString (Mode m)
    {
        switch (m)
        {
            case Mode::Mono:  return "Mono";
            case Mode::Poly:  return "Poly";
            case Mode::Drum:  return "Drum";
            case Mode::Arp:   return "Arp";
            case Mode::Chord: return "Chord";
        }
        return "Poly";
    }

    Mode modeFromString (const juce::String& s)
    {
        if (s == "Mono")  return Mode::Mono;
        if (s == "Drum")  return Mode::Drum;
        if (s == "Arp")   return Mode::Arp;
        if (s == "Chord") return Mode::Chord;
        return Mode::Poly;
    }

    juce::String scaleToString (Scale s)
    {
        if (isCustomScale (s)) return "notes:" + juce::String (scaleMask (s));
        switch (s)
        {
            case Scale::Chromatic:       return "Chromatic";
            case Scale::Major:           return "Major";
            case Scale::NaturalMinor:    return "NaturalMinor";
            case Scale::HarmonicMinor:   return "HarmonicMinor";
            case Scale::MelodicMinor:    return "MelodicMinor";
            case Scale::Dorian:          return "Dorian";
            case Scale::Phrygian:        return "Phrygian";
            case Scale::Lydian:          return "Lydian";
            case Scale::Mixolydian:      return "Mixolydian";
            case Scale::Locrian:         return "Locrian";
            case Scale::PentatonicMajor: return "PentatonicMajor";
            case Scale::PentatonicMinor: return "PentatonicMinor";
            case Scale::Blues:           return "Blues";
        }
        return "Major";
    }

    Scale scaleFromString (const juce::String& s)
    {
        if (s.startsWith ("notes:")) return scaleFromInt (kCustomScaleBit | (s.fromFirstOccurrenceOf (":", false, false).getIntValue() & 0xFFF));
        if (s == "Chromatic")       return Scale::Chromatic;
        if (s == "NaturalMinor")    return Scale::NaturalMinor;
        if (s == "HarmonicMinor")   return Scale::HarmonicMinor;
        if (s == "MelodicMinor")    return Scale::MelodicMinor;
        if (s == "Dorian")          return Scale::Dorian;
        if (s == "Phrygian")        return Scale::Phrygian;
        if (s == "Lydian")          return Scale::Lydian;
        if (s == "Mixolydian")      return Scale::Mixolydian;
        if (s == "Locrian")         return Scale::Locrian;
        if (s == "PentatonicMajor") return Scale::PentatonicMajor;
        if (s == "PentatonicMinor") return Scale::PentatonicMinor;
        if (s == "Blues")           return Scale::Blues;
        return Scale::Major;
    }

    void writeTrig (juce::XmlElement& xml, const TrigCondition& t)
    {
        xml.setAttribute ("trigType", (int) t.type);
        xml.setAttribute ("trigN",    t.ratioN);
        xml.setAttribute ("trigM",    t.ratioM);
        xml.setAttribute ("trigPct",  t.percent);
    }

    void readTrig (const juce::XmlElement& xml, TrigCondition& t)
    {
        t.type    = (TrigConditionType) xml.getIntAttribute ("trigType", 0);
        t.ratioN  = xml.getIntAttribute    ("trigN",   1);
        t.ratioM  = xml.getIntAttribute    ("trigM",   1);
        t.percent = (float) xml.getDoubleAttribute ("trigPct", 100.0);
    }

    void writePLocks (juce::XmlElement& parent, const std::vector<PLock>& locks)
    {
        for (const auto& pl : locks)
        {
            auto* pe = new juce::XmlElement ("PLock");
            pe->setAttribute ("paramID", pl.paramID);
            pe->setAttribute ("value",   pl.value);
            parent.addChildElement (pe);
        }
    }

    void readPLocks (const juce::XmlElement& parent, std::vector<PLock>& locks)
    {
        locks.clear();
        for (auto* pe : parent.getChildWithTagNameIterator ("PLock"))
        {
            PLock pl;
            pl.paramID = pe->getStringAttribute ("paramID");
            pl.value   = (float) pe->getDoubleAttribute ("value", 0.0);
            if (pl.paramID.isNotEmpty()) locks.push_back (pl);
        }
    }

    // A step as it comes out of the box. Reading starts from exactly these, so
    // they need not be written: a Project has 6144 steps, nearly all of them
    // like this, and writing them all made every save slow and huge.
    bool isBlankStep (const GridStep& s)
    {
        return s.notes.empty() && s.pLocks.empty() && s.ratchetCount == 1 && ! s.muted && ! s.chordStab
            && juce::exactlyEqual (s.timingNudge, 0.0f)
            && s.ratchetCurve == 0 && s.ratchetFade == 0 && s.ratchetPitch == 0 && s.ratchetSpan <= 1
            && s.trig.type == TrigCondition().type && s.trig.ratioN == TrigCondition().ratioN
            && s.trig.ratioM == TrigCondition().ratioM
            && juce::exactlyEqual (s.trig.percent, TrigCondition().percent);
    }

    juce::XmlElement* stepsToXml (const std::array<GridStep, 64>& steps,
                                  const juce::String& tagName,
                                  const juce::String& slotLabel)
    {
        auto* xml = new juce::XmlElement (tagName);
        if (slotLabel.isNotEmpty())
            xml->setAttribute ("slot", slotLabel);
        for (int i = 0; i < (int) steps.size(); ++i)
        {
            const auto& step = steps[i];
            if (isBlankStep (step)) continue;
            auto* s = new juce::XmlElement ("Step");
            s->setAttribute ("i",         i);
            s->setAttribute ("ratchet",   step.ratchetCount);
            s->setAttribute ("muted",     step.muted);
            s->setAttribute ("chordStab", step.chordStab);
            // Written only when set — keeps the XML lean for the common case.
            if (step.timingNudge != 0.0f)
                s->setAttribute ("nudge", step.timingNudge);
            if (step.ratchetCurve != 0) s->setAttribute ("rCurve", (int) step.ratchetCurve);
            if (step.ratchetFade  != 0) s->setAttribute ("rFade",  (int) step.ratchetFade);
            if (step.ratchetPitch != 0) s->setAttribute ("rPitch", (int) step.ratchetPitch);
            if (step.ratchetSpan  > 1)  s->setAttribute ("rSpan",  (int) step.ratchetSpan);
            writeTrig (*s, step.trig);
            for (const auto& n : step.notes)
            {
                auto* ne = new juce::XmlElement ("Note");
                ne->setAttribute ("pitch",       n.pitch);
                ne->setAttribute ("velocity",    n.velocity);
                ne->setAttribute ("gate",        n.gate);
                ne->setAttribute ("slide",       n.slide);
                if (n.pinned) ne->setAttribute ("pin", 1);
                if (n.repeats > 0) ne->setAttribute ("rep", (int) n.repeats);
                ne->setAttribute ("lengthSteps", n.lengthSteps);
                ne->setAttribute ("probability", n.probability);
                // Chord-mode per-note overrides — written only when set so
                // the XML stays lean for the common case.
                if (n.chordVoicingOverride >= 0)
                    ne->setAttribute ("chordVoicing", n.chordVoicingOverride);
                if (n.chordOctaveOverride > -90)
                    ne->setAttribute ("chordOctave", n.chordOctaveOverride);
                s->addChildElement (ne);
            }
            writePLocks (*s, step.pLocks);
            xml->addChildElement (s);
        }
        return xml;
    }

    void stepsFromXml (const juce::XmlElement& xml, std::array<GridStep, 64>& steps)
    {
        for (auto& s : steps) s = GridStep{};
        for (auto* stepXml : xml.getChildWithTagNameIterator ("Step"))
        {
            int i = stepXml->getIntAttribute ("i", -1);
            if (i < 0 || i >= (int) steps.size()) continue;
            auto& step = steps[i];
            step.ratchetCount = stepXml->getIntAttribute ("ratchet", 1);
            step.muted        = stepXml->getBoolAttribute ("muted", false);
            step.chordStab    = stepXml->getBoolAttribute ("chordStab", false);
            step.timingNudge  = juce::jlimit (-4.0f, 4.0f,   // half a step, times gridSplit (stepNudge)
                                    (float) stepXml->getDoubleAttribute ("nudge", 0.0));
            readTrig (*stepXml, step.trig);
            step.ratchetCurve = (juce::int8) juce::jlimit (-100, 100, stepXml->getIntAttribute ("rCurve", 0));
            step.ratchetFade  = (juce::int8) juce::jlimit (-100, 100, stepXml->getIntAttribute ("rFade", 0));
            step.ratchetPitch = (juce::int8) juce::jlimit (-7, 7, stepXml->getIntAttribute ("rPitch", 0));
            step.ratchetSpan  = (juce::int8) juce::jlimit (1, 8, stepXml->getIntAttribute ("rSpan", 1));
            step.notes.clear();
            for (auto* noteXml : stepXml->getChildWithTagNameIterator ("Note"))
            {
                Note n;
                n.pitch       = noteXml->getIntAttribute ("pitch", 60);
                n.velocity    = (float) noteXml->getDoubleAttribute ("velocity", 0.8);
                n.gate        = (float) noteXml->getDoubleAttribute ("gate", 0.5);
                n.slide       = noteXml->getBoolAttribute ("slide", false);
                n.pinned      = noteXml->getBoolAttribute ("pin", false);
                n.repeats     = (juce::int8) juce::jlimit (0, 8, noteXml->getIntAttribute ("rep", 0));
                n.lengthSteps = noteXml->getIntAttribute ("lengthSteps", 1);
                n.probability = (float) noteXml->getDoubleAttribute ("probability", 1.0);
                n.chordVoicingOverride = noteXml->getIntAttribute ("chordVoicing", -1);
                if (n.chordVoicingOverride >= 0)
                    n.chordVoicingOverride = juce::jmin (n.chordVoicingOverride,
                                                         (int) ChordVoicing::Sus4);
                n.chordOctaveOverride  = noteXml->getIntAttribute ("chordOctave", -99);
                if (n.chordOctaveOverride > -90)
                    n.chordOctaveOverride = juce::jlimit (1, 7, n.chordOctaveOverride);
                step.notes.push_back (n);
            }
            readPLocks (*stepXml, step.pLocks);
        }
    }

    juce::XmlElement* actToXml (const Act& act)
    {
        auto* xml = new juce::XmlElement ("Act");
        xml->setAttribute ("name",            act.name);
        xml->setAttribute ("mode",            modeToString (act.mode));
        xml->setAttribute ("scale",           scaleToString (act.scale));
        xml->setAttribute ("key",             act.key);
        xml->setAttribute ("octaveTranspose", act.octaveTranspose);
        xml->setAttribute ("velocityCurve",   (int) act.velocityCurve);
        xml->setAttribute ("velocityJitter",  act.velocityJitter);
        xml->setAttribute ("defaultGate",     act.defaultGate);
        xml->setAttribute ("microTiming",     act.microTiming);
        if (act.chordFollow != 0) xml->setAttribute ("chordFollow", act.chordFollow);
        if (act.chanceLoop != 0)  xml->setAttribute ("chanceLoop",  act.chanceLoop);
        if (act.chanceSeed != 0)  xml->setAttribute ("chanceSeed",  juce::String ((juce::int64) act.chanceSeed));
        if (act.slideStyle != kSlideBend) xml->setAttribute ("slideStyle", act.slideStyle);
        if (act.loops.rhythmLen > 0) xml->setAttribute ("loopRhythm", act.loops.rhythmLen);
        if (act.loops.pitchLen > 0)  xml->setAttribute ("loopPitch",  act.loops.pitchLen);
        if (act.loops.velLen > 0)    xml->setAttribute ("loopVel",    act.loops.velLen);
        if (act.loops.perStep)       xml->setAttribute ("loopPerStep", true);
        if (! (act.motion == ActMotion()))
        {
            const auto& m = act.motion;
            auto* me = new juce::XmlElement ("Motion");
            me->setAttribute ("drift", m.drift);
            me->setAttribute ("seed", juce::String ((juce::int64) m.driftSeed));
            me->setAttribute ("density", m.density);
            me->setAttribute ("turn", m.turn);
            me->setAttribute ("pathOn", m.pathOn);
            juce::StringArray path;
            for (auto v : m.path) path.add (juce::String ((int) v));
            while (path.size() > 0 && path[path.size() - 1] == "-1") path.remove (path.size() - 1);
            if (path.size() > 0) me->setAttribute ("path", path.joinIntoString (","));
            for (int i = 0; i < kNumPassRules; ++i)
            {
                const auto& r = m.rules[(size_t) i];
                if (r == PassRule()) continue;
                auto* re = new juce::XmlElement ("Rule");
                re->setAttribute ("i", i);
                re->setAttribute ("every", r.every);
                re->setAttribute ("action", (int) r.action);
                re->setAttribute ("where", (int) r.where);
                me->addChildElement (re);
            }
            xml->addChildElement (me);
        }
        for (int vi = 0; vi < kNumCanonVoices; ++vi)
        {
            // Written once a voice has been touched, on or off, so switching
            // one off does not lose its settings.
            const auto& v = act.canon[(size_t) vi];
            const CanonVoice d;
            if (! v.on && v.delaySteps == d.delaySteps && v.rateNum == v.rateDen && ! v.reverse
                && ! v.invert && v.transpose == 0 && v.level == d.level && v.channel == 0) continue;
            auto* ve = new juce::XmlElement ("Canon");
            ve->setAttribute ("i", vi);
            ve->setAttribute ("on", v.on);
            ve->setAttribute ("delay", v.delaySteps);
            ve->setAttribute ("rateNum", v.rateNum);
            ve->setAttribute ("rateDen", v.rateDen);
            ve->setAttribute ("reverse", v.reverse);
            ve->setAttribute ("invert", v.invert);
            ve->setAttribute ("transpose", v.transpose);
            ve->setAttribute ("level", v.level);
            ve->setAttribute ("channel", v.channel);
            xml->addChildElement (ve);
        }
        xml->setAttribute ("midiChannel",     act.midiChannel);
        xml->setAttribute ("seqRateDivision", act.seqRateDivision);
        xml->setAttribute ("length",          act.length);
        if (act.gridSplit > 1) xml->setAttribute ("gridSplit", act.gridSplit);
        xml->setAttribute ("transportMode",   (int) act.transportMode);

        // Arp + Chord per-Act settings — these were silently dropped before
        // (a session reload reset arp pattern / chord voicing to defaults).
        xml->setAttribute ("arpPattern",      (int) act.arp.pattern);
        xml->setAttribute ("arpOctaveRange",  act.arp.octaveRange);
        xml->setAttribute ("arpRateDivision", act.arp.rateDivision);
        {
            juce::StringArray keys;
            for (int p = 0; p < 128; ++p) if (act.arp.hasExtraKey (p)) keys.add (juce::String (p));
            if (! keys.isEmpty()) xml->setAttribute ("arpKeys", keys.joinIntoString (","));
        }
        xml->setAttribute ("chordVoicing",    (int) act.chord.voicing);
        xml->setAttribute ("chordInversion",  (int) act.chord.inversion);
        xml->setAttribute ("chordSpread",     (int) act.chord.spread);
        xml->setAttribute ("chordExtended",   act.chord.includeExtendedDegrees);
        xml->setAttribute ("chordRootOctave", act.chord.rootOctave);

        // LFO slots — full config per slot so LFO setups survive session
        // reloads and live inside presets.
        auto* lfosXml = new juce::XmlElement ("LFOs");
        for (int li = 0; li < 4; ++li)
        {
            const auto& L = act.lfos[li];
            auto* le = new juce::XmlElement ("LFO");
            le->setAttribute ("i",              li);
            le->setAttribute ("shape",          (int) L.shape);
            le->setAttribute ("synced",         L.synced);
            le->setAttribute ("rateHz",         L.rateHz);
            le->setAttribute ("rateDivision",   L.rateDivision);
            le->setAttribute ("depth",          L.depth);
            le->setAttribute ("resetOnSwitch",  L.resetOnSwitch);
            le->setAttribute ("crossModTarget", L.crossModTarget);
            le->setAttribute ("crossModAmount", L.crossModAmount);
            le->setAttribute ("crossModParam",  L.crossModParam);
            le->setAttribute ("internalTarget", L.internalTargetParamID);
            le->setAttribute ("ccNumber",       L.midiCCNumber);
            le->setAttribute ("ccChannel",      L.midiCCChannel);
            if (! drawnLfoIsEmpty (L))
            {
                juce::StringArray pts;
                for (auto v : L.drawn) pts.add (juce::String (v, 3));
                le->setAttribute ("drawn", pts.joinIntoString (","));
            }
            if (L.drawnSmooth) le->setAttribute ("drawnSmooth", true);
            lfosXml->addChildElement (le);
        }
        xml->addChildElement (lfosXml);

        // Drum lanes — name, MIDI note, colour, channel override, velocity
        // scale, mute/solo. Serialised so renames + custom colours survive
        // session reloads.
        auto* drumXml = new juce::XmlElement ("Drum");
        for (int li = 0; li < (int) act.drum.lanes.size(); ++li)
        {
            const auto& L = act.drum.lanes[li];
            auto* le = new juce::XmlElement ("Lane");
            le->setAttribute ("i",          li);
            le->setAttribute ("name",       L.name);
            le->setAttribute ("midiNote",   L.midiNote);
            le->setAttribute ("colourARGB", (int) L.colourARGB);
            le->setAttribute ("channel",    L.channelOverride);
            le->setAttribute ("velScale",   L.velocityScale);
            le->setAttribute ("muted",      L.muted);
            le->setAttribute ("soloed",     L.soloed);
            if (L.length > 0)   // polymeter; absent = follow the Act
                le->setAttribute ("length", L.length);
            if (L.swing >= 0.0f)          // per-lane swing; absent = follow the Act
                le->setAttribute ("swing", L.swing);
            if (L.genLocked) le->setAttribute ("genLocked", true);
            if (L.turn != 0) le->setAttribute ("turn", L.turn);
            if (L.rateNum != L.rateDen)   // per-lane rate; absent = 1/1
            {
                le->setAttribute ("rateNum", L.rateNum);
                le->setAttribute ("rateDen", L.rateDen);
            }
            drumXml->addChildElement (le);
        }
        xml->addChildElement (drumXml);

        // GEN panel settings (seeded generators: the knobs that made it).
        {
            const auto& g = act.gen;
            auto* genXml = new juce::XmlElement ("Gen");
            genXml->setAttribute ("seed",       (int) g.seed);
            genXml->setAttribute ("generation", g.generation);
            genXml->setAttribute ("melRole",    g.melRole);
            genXml->setAttribute ("melLength",  g.melLength);
            genXml->setAttribute ("melChange",  g.melChange);
            genXml->setAttribute ("melDensity", g.melDensity);
            genXml->setAttribute ("melRange",   g.melRange);
            genXml->setAttribute ("melOctave",  g.melOctave);
            genXml->setAttribute ("melSmooth",  g.melSmooth);
            genXml->setAttribute ("melFollow",  g.melFollowAct);
            genXml->setAttribute ("melPhrase",  g.melPhrase);
            genXml->setAttribute ("melLong", g.melLong);
            genXml->setAttribute ("melSync", g.melSync);
            genXml->setAttribute ("melAccent", g.melAccent);
            genXml->setAttribute ("melRepeat", g.melRepeat);
            genXml->setAttribute ("melShape", g.melShape);
            genXml->setAttribute ("melNotes", g.melNotes);
            genXml->setAttribute ("bassMove", g.bassMove);
            genXml->setAttribute ("acidSlide",  g.acidSlide);
            genXml->setAttribute ("acidAccent", g.acidAccent);
            genXml->setAttribute ("acidJump",   g.acidJump);
            genXml->setAttribute ("acidColour", g.acidColour);
            genXml->setAttribute ("chordStyle", g.chordStyle);
            genXml->setAttribute ("chordColour", g.chordColour);
            genXml->setAttribute ("chordCount", g.chordCount);
            genXml->setAttribute ("lockRhythm", g.lockRhythm);
            genXml->setAttribute ("lockPitch",  g.lockPitch);
            genXml->setAttribute ("drumStyle",  g.drumStyle);
            genXml->setAttribute ("drumDensity", g.drumDensity);
            genXml->setAttribute ("drumSync",   g.drumSync);
            genXml->setAttribute ("drumGhosts", g.drumGhosts);
            genXml->setAttribute ("drumHats",   g.drumHats);
            genXml->setAttribute ("drumFills",  g.drumFills);
            genXml->setAttribute ("drumEngine", g.drumEngine);
            genXml->setAttribute ("brkRecipe",  g.brkRecipe);
            genXml->setAttribute ("brkDensity", g.brkDensity);
            genXml->setAttribute ("brkComplexity", g.brkComplexity);
            genXml->setAttribute ("brkSync",    g.brkSync);
            genXml->setAttribute ("brkGhosts",  g.brkGhosts);
            genXml->setAttribute ("brkVariation", g.brkVariation);
            genXml->setAttribute ("brkFills",   g.brkFills);
            genXml->setAttribute ("brkToms",    g.brkToms);
            genXml->setAttribute ("brkLayers",  g.brkLayers);
            {
                juce::StringArray muse, shapes, counters, fills;
                for (int v : g.muse) muse.add (juce::String (v));
                for (const auto& s : g.shapes)   shapes.add   (juce::String ((int) s.sides) + ":" + juce::String ((int) s.turn) + ":" + juce::String ((int) s.lane));
                for (const auto& c : g.counters) counters.add (juce::String ((int) c.count) + ":" + juce::String ((int) c.rule) + ":" + juce::String ((int) c.target));
                for (float v : g.mapFill) fills.add (juce::String (v, 3));
                genXml->setAttribute ("muse",     muse.joinIntoString (","));
                genXml->setAttribute ("museRest", g.museRest);
                genXml->setAttribute ("shapes",   shapes.joinIntoString (","));
                genXml->setAttribute ("counters", counters.joinIntoString (","));
                genXml->setAttribute ("mapX", g.mapX);
                genXml->setAttribute ("mapY", g.mapY);
                genXml->setAttribute ("mapFill", fills.joinIntoString (","));
                genXml->setAttribute ("mapVary", g.mapVary);
            }
            xml->addChildElement (genXml);
        }

        // CC lanes (sparse: only lanes in use, only steps with a value).
        {
            juce::XmlElement* ccXml = nullptr;
            for (int li = 0; li < kNumCcLanes; ++li)
            {
                const auto& L = act.ccLanes[(size_t) li];
                if (L.cc < 0 && ! L.hasAny() && ! L.glide) continue;
                if (ccXml == nullptr) ccXml = new juce::XmlElement ("CCLanes");
                auto* le = new juce::XmlElement ("CC");
                le->setAttribute ("lane", li);
                le->setAttribute ("cc", L.cc);
                if (L.glide) le->setAttribute ("glide", 1);
                juce::String vals;
                for (int st = 0; st < 64; ++st)
                    if (L.values[(size_t) st] >= 0)
                        vals << (vals.isEmpty() ? "" : ",") << st << ":" << (int) L.values[(size_t) st];
                le->setAttribute ("values", vals);
                ccXml->addChildElement (le);
            }
            if (ccXml != nullptr) xml->addChildElement (ccXml);
        }

        // Active steps (in the current mode).
        xml->addChildElement (stepsToXml (act.steps, "Steps", {}));

        // Per-mode stashed patterns — indexed by integer-valued Mode.
        static const char* slotLabels[] = { "Mono", "Poly", "Drum", "Arp", "Chord" };
        auto* stash = new juce::XmlElement ("ModeStash");
        for (int slot = 0; slot < 5; ++slot)
            stash->addChildElement (stepsToXml (act.modeStash[slot], "Pattern", slotLabels[slot]));
        xml->addChildElement (stash);
        return xml;
    }

    void actFromXml (const juce::XmlElement& xml, Act& act)
    {
        act.name            = xml.getStringAttribute ("name", act.name);
        act.mode            = modeFromString (xml.getStringAttribute ("mode", "Poly"));
        act.scale           = scaleFromString (xml.getStringAttribute ("scale", "Major"));
        act.key             = xml.getIntAttribute ("key", 0);
        act.octaveTranspose = xml.getIntAttribute ("octaveTranspose", 0);
        act.velocityCurve   = (VelocityCurve) xml.getIntAttribute ("velocityCurve", 0);
        act.velocityJitter  = (float) xml.getDoubleAttribute ("velocityJitter", 0.0);
        act.defaultGate     = (float) xml.getDoubleAttribute ("defaultGate", 0.5);
        act.microTiming     = (float) xml.getDoubleAttribute ("microTiming", 0.0);
        act.chordFollow     = juce::jlimit (0, kNumFollowModes - 1, xml.getIntAttribute ("chordFollow", 0));
        act.chanceLoop      = juce::jlimit (0, kChanceLoopMax, xml.getIntAttribute ("chanceLoop", 0));
        act.chanceSeed      = (juce::uint32) xml.getStringAttribute ("chanceSeed", "0").getLargeIntValue();
        act.slideStyle      = juce::jlimit (0, 1, xml.getIntAttribute ("slideStyle", kSlideBend));
        act.loops.rhythmLen = juce::jlimit (0, 64, xml.getIntAttribute ("loopRhythm", 0));
        act.loops.pitchLen  = juce::jlimit (0, 64, xml.getIntAttribute ("loopPitch", 0));
        act.loops.velLen    = juce::jlimit (0, 64, xml.getIntAttribute ("loopVel", 0));
        act.loops.perStep   = xml.getBoolAttribute ("loopPerStep", false);
        act.motion = {};
        if (const auto* me = xml.getChildByName ("Motion"))
        {
            auto& m = act.motion;
            m.drift     = (float) juce::jlimit (0.0, 1.0, me->getDoubleAttribute ("drift", 0.0));
            m.driftSeed = (juce::uint32) me->getStringAttribute ("seed", "1").getLargeIntValue();
            m.density   = (float) juce::jlimit (-1.0, 1.0, me->getDoubleAttribute ("density", 0.0));
            m.turn      = juce::jlimit (-8, 8, me->getIntAttribute ("turn", 0));
            m.pathOn    = me->getBoolAttribute ("pathOn", false);
            const auto path = juce::StringArray::fromTokens (me->getStringAttribute ("path"), ",", {});
            for (int i = 0; i < juce::jmin (64, path.size()); ++i)
                m.path[(size_t) i] = (juce::int8) juce::jlimit (-1, 63, path[i].getIntValue());
            for (auto* re : me->getChildWithTagNameIterator ("Rule"))
            {
                const int i = re->getIntAttribute ("i", -1);
                if (i < 0 || i >= kNumPassRules) continue;
                auto& r = m.rules[(size_t) i];
                r.every  = juce::jlimit (0, 16, re->getIntAttribute ("every", 0));
                r.action = (PassAction) juce::jlimit (0, (int) PassAction::FifthUp, re->getIntAttribute ("action", 0));
                r.where  = (PassWhere)  juce::jlimit (0, (int) PassWhere::Eighth, re->getIntAttribute ("where", 2));
            }
        }
        act.canon.fill ({});
        for (auto* ve : xml.getChildWithTagNameIterator ("Canon"))
        {
            const int vi = ve->getIntAttribute ("i", -1);
            if (vi < 0 || vi >= kNumCanonVoices) continue;
            auto& v = act.canon[(size_t) vi];
            v.on         = ve->getBoolAttribute ("on", false);
            v.delaySteps = juce::jlimit (0, 64, ve->getIntAttribute ("delay", 4));
            v.rateNum    = juce::jlimit (1, 4, ve->getIntAttribute ("rateNum", 1));
            v.rateDen    = juce::jlimit (1, 4, ve->getIntAttribute ("rateDen", 1));
            v.reverse    = ve->getBoolAttribute ("reverse", false);
            v.invert     = ve->getBoolAttribute ("invert", false);
            v.transpose  = juce::jlimit (-21, 21, ve->getIntAttribute ("transpose", 0));
            v.level      = (float) juce::jlimit (0.0, 1.0, ve->getDoubleAttribute ("level", 0.8));
            v.channel    = juce::jlimit (0, 16, ve->getIntAttribute ("channel", 0));
        }
        act.midiChannel     = xml.getIntAttribute ("midiChannel", 1);
        // Clamped on READ, unlike before. This value becomes a loop bound in
        // the sequencer's boundary walk (blockCellPpq = 4.0 / division), so a
        // corrupt or hand-edited session carrying something like 1000000 made
        // the audio thread push half a million boundaries into a vector every
        // block. Every neighbouring field was already clamped; these two were
        // the only numerics reaching a loop bound that were not.
        act.seqRateDivision = juce::jlimit (1, 128,
                                  xml.getIntAttribute ("seqRateDivision", 16));
        act.length          = juce::jlimit (1, 64, xml.getIntAttribute ("length", 16));
        act.gridSplit       = juce::jlimit (1, 8, xml.getIntAttribute ("gridSplit", 1));
        act.transportMode   = (TransportMode) juce::jlimit (0, (int) TransportMode::RandomFree, xml.getIntAttribute ("transportMode", 0));

        // Arp + Chord settings (absent in older saves -> struct defaults).
        // Enum reads are clamped so a corrupt / hand-edited file can't hand
        // the audio thread an out-of-range enum to switch on.
        act.arp.pattern       = (ArpPattern) juce::jlimit (0, (int) ArpPattern::Diverge,
                                    xml.getIntAttribute ("arpPattern", (int) act.arp.pattern));
        act.arp.octaveRange   = juce::jlimit (1, 4,  xml.getIntAttribute ("arpOctaveRange", act.arp.octaveRange));
        act.arp.rateDivision  = juce::jlimit (1, 64, xml.getIntAttribute ("arpRateDivision", act.arp.rateDivision));
        act.arp.extraKeys = { { 0, 0 } };
        for (const auto& k : juce::StringArray::fromTokens (xml.getStringAttribute ("arpKeys"), ",", ""))
            if (k.isNotEmpty()) act.arp.setExtraKey (k.getIntValue(), true);
        act.chord.voicing     = (ChordVoicing)   juce::jlimit (0, (int) ChordVoicing::Sus4,
                                    xml.getIntAttribute ("chordVoicing",   (int) act.chord.voicing));
        act.chord.inversion   = (ChordInversion) juce::jlimit (0, (int) ChordInversion::Third,
                                    xml.getIntAttribute ("chordInversion", (int) act.chord.inversion));
        act.chord.spread      = (ChordSpread)    juce::jlimit (0, (int) ChordSpread::Drop3,
                                    xml.getIntAttribute ("chordSpread",    (int) act.chord.spread));
        act.chord.includeExtendedDegrees = xml.getBoolAttribute ("chordExtended", act.chord.includeExtendedDegrees);
        act.chord.rootOctave  = juce::jlimit (1, 7, xml.getIntAttribute ("chordRootOctave", act.chord.rootOctave));

        // LFO slots (absent in older saves -> defaults).
        if (auto* lfosXml = xml.getChildByName ("LFOs"))
        {
            for (auto* le : lfosXml->getChildWithTagNameIterator ("LFO"))
            {
                int li = le->getIntAttribute ("i", -1);
                if (li < 0 || li >= 4) continue;
                auto& L = act.lfos[li];
                L.shape          = (LFOShape) juce::jlimit (0, (int) LFOShape::Drawn,
                                                            le->getIntAttribute ("shape", 0));
                L.synced         = le->getBoolAttribute   ("synced", true);
                L.rateHz         = (float) le->getDoubleAttribute ("rateHz", 1.0);
                L.rateDivision   = juce::jlimit (1, 64, le->getIntAttribute ("rateDivision", 16));
                L.depth          = juce::jlimit (-1.0f, 1.0f,
                                                 (float) le->getDoubleAttribute ("depth", 0.0));
                L.resetOnSwitch  = le->getBoolAttribute   ("resetOnSwitch", true);
                L.crossModTarget = juce::jlimit (-1, 3, le->getIntAttribute ("crossModTarget", -1));
                L.crossModAmount = juce::jlimit (-1.0f, 1.0f,
                                                 (float) le->getDoubleAttribute ("crossModAmount", 0.0));
                L.crossModParam  = juce::jlimit (0, 1, le->getIntAttribute ("crossModParam", 0));
                L.internalTargetParamID = le->getStringAttribute ("internalTarget");
                L.midiCCNumber   = juce::jlimit (-1, 127, le->getIntAttribute ("ccNumber", -1));
                // CC0 (Bank Select) is deliberately not offered anywhere in
                // the UI — the combo would show "(off)" while the engine
                // still emitted. Normalise a hand-edited 0 to off.
                if (L.midiCCNumber == 0) L.midiCCNumber = -1;
                L.midiCCChannel  = juce::jlimit (1, 16,   le->getIntAttribute ("ccChannel", 1));
                L.drawn.fill (0.0f);
                const auto pts = juce::StringArray::fromTokens (le->getStringAttribute ("drawn"), ",", {});
                for (int pi = 0; pi < juce::jmin (kLfoDrawPoints, pts.size()); ++pi)
                    L.drawn[(size_t) pi] = juce::jlimit (-1.0f, 1.0f, pts[pi].getFloatValue());
                L.drawnSmooth    = le->getBoolAttribute ("drawnSmooth", false);
            }
        }

        // Drum lanes — overwrite defaults if present in XML.
        if (auto* drumXml = xml.getChildByName ("Drum"))
        {
            act.drum.lanes.clear();
            for (auto* le : drumXml->getChildWithTagNameIterator ("Lane"))
            {
                DrumLane L;
                L.name            = le->getStringAttribute ("name",       L.name);
                L.midiNote        = le->getIntAttribute    ("midiNote",   L.midiNote);
                L.colourARGB      = (juce::uint32) le->getIntAttribute ("colourARGB", 0);
                L.channelOverride = le->getIntAttribute    ("channel",    -1);
                L.velocityScale   = (float) le->getDoubleAttribute ("velScale", 1.0);
                L.muted           = le->getBoolAttribute   ("muted",      false);
                L.soloed          = le->getBoolAttribute   ("soloed",     false);
                L.length          = juce::jlimit (0, 64, le->getIntAttribute ("length", 0));
                L.rateNum         = juce::jlimit (1, 4, le->getIntAttribute ("rateNum", 1));
                {
                    const double sw = le->getDoubleAttribute ("swing", -1.0);
                    L.swing = sw < 0.0 ? -1.0f : (float) juce::jlimit (0.0, 1.0, sw);
                }
                L.rateDen         = juce::jlimit (1, 4, le->getIntAttribute ("rateDen", 1));
                L.genLocked       = le->getBoolAttribute ("genLocked", false);
                L.turn            = juce::jlimit (-8, 8, le->getIntAttribute ("turn", 0));
                act.drum.lanes.push_back (L);
            }
        }

        if (auto* genXml = xml.getChildByName ("Gen"))
        {
            auto& g = act.gen;
            auto f01 = [genXml] (const char* n, float d)
            { return (float) juce::jlimit (0.0, 1.0, genXml->getDoubleAttribute (n, d)); };
            g.seed         = (juce::uint32) genXml->getIntAttribute ("seed", 1);
            g.generation   = juce::jlimit (0, 100000, genXml->getIntAttribute ("generation", 0));
            g.melRole      = juce::jlimit (0, 5,  genXml->getIntAttribute ("melRole", 0));
            g.melLength    = juce::jlimit (2, 16, genXml->getIntAttribute ("melLength", 8));
            g.melChange    = f01 ("melChange", 0.2);
            g.melDensity   = f01 ("melDensity", 0.65);
            g.melRange     = juce::jlimit (1, 3,  genXml->getIntAttribute ("melRange", 2));
            g.melOctave    = juce::jlimit (1, 7,  genXml->getIntAttribute ("melOctave", 4));
            g.melSmooth    = f01 ("melSmooth", 0.5);
            g.melFollowAct = juce::jlimit (-1, 15, genXml->getIntAttribute ("melFollow", -1));
            g.melPhrase    = f01 ("melPhrase", 0.0f);
            g.melLong = f01 ("melLong", 0.5f);
            g.melSync = f01 ("melSync", 0.0f);
            g.melAccent = f01 ("melAccent", 0.5f);
            g.melRepeat = f01 ("melRepeat", 0.0f);
            g.bassMove = f01 ("bassMove", 0.5f);
            g.melShape     = juce::jlimit (0, kNumMelodyShapes - 1, genXml->getIntAttribute ("melShape", 0));
            g.melNotes     = juce::jlimit (2, 8, genXml->getIntAttribute ("melNotes", 8));
            g.acidSlide    = f01 ("acidSlide", 0.35f);
            g.acidAccent   = f01 ("acidAccent", 0.35f);
            g.acidJump     = f01 ("acidJump", 0.3f);
            g.acidColour   = f01 ("acidColour", 0.4f);
            g.chordStyle   = juce::jlimit (0, 15, genXml->getIntAttribute ("chordStyle", 0));
            g.chordColour  = juce::jlimit (0, 3, genXml->getIntAttribute ("chordColour", 0));
            g.chordCount   = juce::jlimit (1, 8, genXml->getIntAttribute ("chordCount", 4));
            g.lockRhythm   = genXml->getBoolAttribute ("lockRhythm", false);
            g.lockPitch    = genXml->getBoolAttribute ("lockPitch", false);
            g.drumStyle    = juce::jmax (0, genXml->getIntAttribute ("drumStyle", 0));
            g.drumDensity  = f01 ("drumDensity", 0.5);
            g.drumSync     = f01 ("drumSync", 0.5);
            g.drumGhosts   = f01 ("drumGhosts", 0.4);
            g.drumHats     = f01 ("drumHats", 0.5);
            g.drumFills    = f01 ("drumFills", 0.4);
            g.drumEngine    = juce::jlimit (0, 4, genXml->getIntAttribute ("drumEngine", 0));
            g.brkRecipe     = juce::jmax (0, genXml->getIntAttribute ("brkRecipe", 0));
            g.brkDensity    = f01 ("brkDensity", 0.6);
            g.brkComplexity = f01 ("brkComplexity", 0.45);
            g.brkSync       = f01 ("brkSync", 0.55);
            g.brkGhosts     = f01 ("brkGhosts", 0.65);
            g.brkVariation  = f01 ("brkVariation", 0.45);
            g.brkFills      = f01 ("brkFills", 0.35);
            g.brkToms       = f01 ("brkToms", 0.35);
            g.brkLayers     = juce::jlimit (0, 0x1F, genXml->getIntAttribute ("brkLayers", 0x1F));

            // Lists: a missing one (an older session) keeps the defaults.
            auto list = [genXml] (const char* n) { return juce::StringArray::fromTokens (genXml->getStringAttribute (n), ",", ""); };
            auto part = [] (const juce::String& s, int i, int hi)
            {
                const auto t = juce::StringArray::fromTokens (s, ":", "");
                return (juce::int8) juce::jlimit (0, hi, t[i].getIntValue());
            };
            const auto muse = list ("muse"), shapes = list ("shapes"), counters = list ("counters"), fills = list ("mapFill");
            for (int i = 0; i < juce::jmin (8, muse.size()); ++i) g.muse[(size_t) i] = part (muse[i], 0, kNumMusePositions - 1);
            for (int i = 0; i < juce::jmin (kNumGenShapes, shapes.size()); ++i)
                g.shapes[(size_t) i] = { part (shapes[i], 0, kMaxShapeSides), part (shapes[i], 1, 63), part (shapes[i], 2, 63) };
            for (int i = 0; i < juce::jmin (kNumGenCounters, counters.size()); ++i)
                g.counters[(size_t) i] = { part (counters[i], 0, kMaxCounter), part (counters[i], 1, 4), part (counters[i], 2, kNumGenCounters - 1) };
            for (int i = 0; i < juce::jmin ((int) kNumMapDrums, fills.size()); ++i)
                g.mapFill[(size_t) i] = juce::jlimit (0.0f, 1.0f, fills[i].getFloatValue());
            g.museRest = genXml->getBoolAttribute ("museRest", true);
            g.mapX    = f01 ("mapX", 0.5f);
            g.mapY    = f01 ("mapY", 0.5f);
            g.mapVary = f01 ("mapVary", 0.15f);
        }

        for (auto& L : act.ccLanes) L = CcLane{};
        if (auto* ccXml = xml.getChildByName ("CCLanes"))
        {
            for (auto* le : ccXml->getChildWithTagNameIterator ("CC"))
            {
                const int li = le->getIntAttribute ("lane", -1);
                if (li < 0 || li >= kNumCcLanes) continue;
                auto& L = act.ccLanes[(size_t) li];
                L.cc = juce::jlimit (-1, 127, le->getIntAttribute ("cc", -1));
                L.glide = le->getBoolAttribute ("glide", false);
                for (const auto& tok : juce::StringArray::fromTokens (le->getStringAttribute ("values"), ",", ""))
                {
                    const int st = tok.upToFirstOccurrenceOf (":", false, false).getIntValue();
                    const int v  = tok.fromFirstOccurrenceOf (":", false, false).getIntValue();
                    if (st >= 0 && st < 64 && tok.containsChar (':'))
                        L.values[(size_t) st] = (juce::int16) juce::jlimit (0, 127, v);
                }
            }
        }

        // New format: <Steps>/<ModeStash> blocks. Old format: <Step> children
        // directly under <Act>. Detect and handle both.
        if (auto* stepsXml = xml.getChildByName ("Steps"))
        {
            stepsFromXml (*stepsXml, act.steps);
        }
        else
        {
            // Legacy: <Step> elements on the Act node itself.
            stepsFromXml (xml, act.steps);
        }

        if (auto* stash = xml.getChildByName ("ModeStash"))
        {
            static const char* slotLabels[] = { "Mono", "Poly", "Drum", "Arp", "Chord" };
            for (auto* p : stash->getChildWithTagNameIterator ("Pattern"))
            {
                auto slotLbl = p->getStringAttribute ("slot");
                for (int slot = 0; slot < 5; ++slot)
                    if (slotLbl == slotLabels[slot])
                        stepsFromXml (*p, act.modeStash[slot]);
            }
        }
        // Always ensure the stash slot for the current mode mirrors the active
        // steps — keeps round-tripping consistent.
        act.modeStash[(int) act.mode] = act.steps;
    }

    juce::XmlElement* blockToXml (const Block& b)
    {
        auto* xml = new juce::XmlElement ("Block");
        xml->setAttribute ("name",            b.name);
        xml->setAttribute ("seqRateDivision", b.seqRateDivision);
        xml->setAttribute ("transportMode",   (int) b.transportMode);
        xml->setAttribute ("length",          b.length);
        xml->setAttribute ("pageCount",       b.pageCount);
        xml->setAttribute ("freeze",          b.freeze);

        for (int i = 0; i < (int) b.cells.size(); ++i)
        {
            const auto& c = b.cells[i];
            // Skip only cells that are default in EVERY field. The old check
            // (`actIndex < 0`) also matched BLANK cells (-2), silently
            // dropping explicit silences from saved state; and it dropped
            // cells carrying only a retrigger override or p-locks.
            if (c.actIndex == kBlockCellEmpty
                && c.trig.type == TrigConditionType::None
                && ! c.retriggerOverride.has_value()
                && ! followActive (c.follow)
                && c.pLocks.empty())
                continue;
            auto* ce = new juce::XmlElement ("Cell");
            ce->setAttribute ("i",   i);
            ce->setAttribute ("act", c.actIndex);
            if (c.retriggerOverride.has_value())
                ce->setAttribute ("retrigger", *c.retriggerOverride);
            if (followActive (c.follow))
            {
                ce->setAttribute ("plays", c.follow.plays);
                ce->setAttribute ("then",  c.follow.then);
                ce->setAttribute ("else",  c.follow.orElse);
                ce->setAttribute ("oneIn", c.follow.oneIn);
            }
            writeTrig (*ce, c.trig);
            writePLocks (*ce, c.pLocks);
            xml->addChildElement (ce);
        }
        return xml;
    }

    void blockFromXml (const juce::XmlElement& xml, Block& b)
    {
        b.name            = xml.getStringAttribute ("name", b.name);
        b.seqRateDivision = juce::jlimit (1, 128,
                                xml.getIntAttribute ("seqRateDivision", 1));
        b.transportMode   = (TransportMode) juce::jlimit (0, (int) TransportMode::RandomFree, xml.getIntAttribute ("transportMode", 0));
        // Clamped like Act::length. Block::length was the one length never
        // clamped on read, and applyTransportMode's fixed 64-entry scratch
        // returns 0 rather than a shuffled index for anything past it.
        b.length          = juce::jlimit (1, 64,
                                xml.getIntAttribute ("length", 16));
        b.pageCount       = xml.getIntAttribute ("pageCount", 1);
        b.freeze          = xml.getBoolAttribute ("freeze", false);

        for (auto& c : b.cells)
            c = BlockCell{};

        for (auto* cellXml : xml.getChildWithTagNameIterator ("Cell"))
        {
            int i = cellXml->getIntAttribute ("i", -1);
            if (i < 0 || i >= (int) b.cells.size()) continue;
            auto& c = b.cells[i];
            c.actIndex = juce::jlimit (kBlockCellBlank, 15,
                                       cellXml->getIntAttribute ("act", -1));
            if (cellXml->hasAttribute ("retrigger"))
                c.retriggerOverride = cellXml->getBoolAttribute ("retrigger");
            c.follow.plays  = (juce::int8) juce::jlimit (1, 16, cellXml->getIntAttribute ("plays", 1));
            c.follow.then   = (juce::int8) juce::jlimit (kFollowAny, 63, cellXml->getIntAttribute ("then", kFollowOn));
            c.follow.orElse = (juce::int8) juce::jlimit (kFollowAny, 63, cellXml->getIntAttribute ("else", kFollowAny));
            c.follow.oneIn  = (juce::int8) juce::jlimit (0, 16, cellXml->getIntAttribute ("oneIn", 0));
            readTrig (*cellXml, c.trig);
            readPLocks (*cellXml, c.pLocks);
        }
    }

    juce::XmlElement* projectToXml (const Project& p)
    {
        auto* xml = new juce::XmlElement ("GridTheoryProject");
        xml->setAttribute ("version",       1);
        xml->setAttribute ("instanceMode",  modeToString (p.instanceMode));
        xml->setAttribute ("polyphonyCap",  p.polyphonyCap);
        xml->setAttribute ("songModeEnabled", p.songModeEnabled);
        // blockSequencerEnabled was missing here, which meant SEQ silently
        // reverted to OFF on every session reload. It is the one Project
        // field that changes PLAYBACK semantics (the Sequencer gates all
        // Block-driven Act switching on it), so a saved arrangement came
        // back looking correct but playing only the focused Act on loop.
        xml->setAttribute ("blockSequencerEnabled", p.blockSequencerEnabled);
        xml->setAttribute ("cycleRestartsTrigs",    p.loopRestartsTrigs);
        xml->setAttribute ("chordTrackAct",         p.chordTrackAct);
        xml->setAttribute ("blockRegionVisible",    p.blockRegionVisible);
        xml->setAttribute ("seqView",               p.seqView);
        xml->setAttribute ("dragPitched",           p.dragPitched);
        xml->setAttribute ("dragDrum",              p.dragDrum);
        xml->setAttribute ("clockSource",   (int) p.clockSource);
        xml->setAttribute ("internalBPM",   p.internalBPM);
        xml->setAttribute ("arpInputChannel",       p.arpInputChannel);
        xml->setAttribute ("noteInput",             (int) p.noteInput);
        xml->setAttribute ("launch",                (int) p.launch);
        xml->setAttribute ("launchCarryOn",         p.launchCarryOn);
        if (p.instrument.isNotEmpty()) xml->setAttribute ("instrument", p.instrument);
        for (const auto& s : p.scenes)
        {
            auto* sx = new juce::XmlElement ("Scene");
            sx->setAttribute ("density",  s.density);
            sx->setAttribute ("chance",   s.chance);
            sx->setAttribute ("velocity", s.velocity);
            sx->setAttribute ("length",   s.length);
            sx->setAttribute ("swing",    s.swing);
            sx->setAttribute ("drift",    s.drift);
            sx->setAttribute ("degrees",  s.degrees);
            sx->setAttribute ("octave",   s.octave);
            sx->setAttribute ("lanesOff", s.lanesOff);
            xml->addChildElement (sx);
        }
        xml->setAttribute ("ccForActSelect",        p.ccForActSelect);
        xml->setAttribute ("ccChannelForActSelect", p.ccChannelForActSelect);
        xml->setAttribute ("hasInteracted",         p.hasInteracted);
        xml->setAttribute ("uiScale",               p.uiScale);
        xml->setAttribute ("pitchedVisibleRows",    p.pitchedVisibleRows);
        xml->setAttribute ("chordAssistOn",         p.chordAssistOn);
        xml->setAttribute ("chordAssistVoicing",    p.chordAssistVoicing);
        xml->setAttribute ("chordAssistInversion",  p.chordAssistInversion);

        auto* actsXml = new juce::XmlElement ("Acts");
        for (int i = 0; i < (int) p.acts.size(); ++i)
        {
            auto* ax = actToXml (p.acts[i]);
            ax->setAttribute ("index", i);
            actsXml->addChildElement (ax);
        }
        xml->addChildElement (actsXml);

        auto* blocksXml = new juce::XmlElement ("Blocks");
        for (int i = 0; i < (int) p.blocks.size(); ++i)
        {
            auto* bx = blockToXml (p.blocks[i]);
            bx->setAttribute ("index", i);
            blocksXml->addChildElement (bx);
        }
        xml->addChildElement (blocksXml);

        // Song — 64 cells + loop region + length/transport.
        auto* songXml = new juce::XmlElement ("Song");
        songXml->setAttribute ("length",        p.song.length);
        songXml->setAttribute ("loopStart",     p.song.loopStart);
        songXml->setAttribute ("loopEnd",       p.song.loopEnd);
        songXml->setAttribute ("transportMode", (int) p.song.transportMode);
        if (p.song.energyOn)
        {
            juce::StringArray values;
            for (auto e : p.song.energy) values.add (juce::String ((int) e));
            songXml->setAttribute ("energy", values.joinIntoString (" "));
            songXml->setAttribute ("energySteps", p.song.energySteps);
        }
        for (int i = 0; i < (int) p.song.cells.size(); ++i)
        {
            const auto& c = p.song.cells[i];
            if (c.blockIndex < 0 && c.cycleCount == 1
                && c.trig.type == TrigConditionType::None
                && ! c.explicitBars.has_value()
                && c.pLocks.empty())
                continue;
            auto* ce = new juce::XmlElement ("Cell");
            ce->setAttribute ("i",      i);
            ce->setAttribute ("block",  c.blockIndex);
            ce->setAttribute ("cycles", c.cycleCount);
            if (c.explicitBars.has_value())
                ce->setAttribute ("bars", *c.explicitBars);
            writeTrig (*ce, c.trig);
            writePLocks (*ce, c.pLocks);
            songXml->addChildElement (ce);
        }
        xml->addChildElement (songXml);

        return xml;
    }

    void projectFromXml (const juce::XmlElement& xml, Project& p)
    {
        p.instanceMode    = modeFromString (xml.getStringAttribute ("instanceMode", "Poly"));
        p.polyphonyCap    = xml.getIntAttribute ("polyphonyCap", 8);
        p.songModeEnabled = xml.getBoolAttribute ("songModeEnabled", false);
        // Sessions written before these were serialised have no attribute,
        // so fall back to the struct defaults rather than to false/true
        // blindly.
        // (Defaults kept in sync with GridTheoryTypes.h by hand; a Project{}
        // temporary here would construct half a megabyte just to read a bool.)
        p.blockSequencerEnabled = xml.getBoolAttribute ("blockSequencerEnabled", false);
        p.loopRestartsTrigs     = xml.getBoolAttribute ("cycleRestartsTrigs", false);   // "loopRestartsTrigs" (to v0.33) held the old default
        p.chordTrackAct         = juce::jlimit (-1, 15, xml.getIntAttribute ("chordTrackAct", -1));
        p.blockRegionVisible    = xml.getBoolAttribute ("blockRegionVisible",    true);
        p.seqView               = juce::jlimit (0, 3, xml.getIntAttribute ("seqView", 0));
        p.dragPitched           = juce::jlimit (0, 4, xml.getIntAttribute ("dragPitched", 0));
        p.dragDrum              = juce::jlimit (1, 4, xml.getIntAttribute ("dragDrum", 1));
        p.clockSource     = (Project::ClockSource) xml.getIntAttribute ("clockSource", 0);
        p.internalBPM     = (float) xml.getDoubleAttribute ("internalBPM", 120.0);
        p.arpInputChannel        = xml.getIntAttribute ("arpInputChannel", 0);
        p.noteInput              = (Project::NoteInput) juce::jlimit (0, (int) Project::NoteInput::Step,
                                       xml.getIntAttribute ("noteInput", 0));
        p.launch                 = (Project::Launch) juce::jlimit (0, (int) Project::Launch::PatternEnd, xml.getIntAttribute ("launch", 0));
        p.launchCarryOn          = xml.getBoolAttribute ("launchCarryOn", false);
        p.instrument             = xml.getStringAttribute ("instrument");
        p.scenes                 = {};
        int sceneIndex = 0;
        for (auto* sx : xml.getChildWithTagNameIterator ("Scene"))
        {
            if (sceneIndex >= 2) break;
            auto& s = p.scenes[(size_t) sceneIndex++];
            auto f = [sx] (const char* id, float lo, float hi, float def)
            { return juce::jlimit (lo, hi, (float) sx->getDoubleAttribute (id, def)); };
            s.density  = f ("density", -1.0f, 1.0f, 0.0f);
            s.chance   = f ("chance", 0.0f, 1.0f, 1.0f);
            s.velocity = f ("velocity", 0.0f, 2.0f, 1.0f);
            s.length   = f ("length", 0.1f, 2.0f, 1.0f);
            s.swing    = f ("swing", -1.0f, 1.0f, 0.0f);
            s.drift    = f ("drift", 0.0f, 1.0f, 0.0f);
            s.degrees  = juce::jlimit (-14, 14, sx->getIntAttribute ("degrees", 0));
            s.octave   = juce::jlimit (-2, 2, sx->getIntAttribute ("octave", 0));
            s.lanesOff = sx->getIntAttribute ("lanesOff", 0) & 0xFFFF;
        }
        p.ccForActSelect         = xml.getIntAttribute ("ccForActSelect", -1);
        p.ccChannelForActSelect  = xml.getIntAttribute ("ccChannelForActSelect", 0);
        p.hasInteracted          = xml.getBoolAttribute ("hasInteracted", false);
        p.uiScale                = juce::jlimit (1.0f, 1.5f,
                                       (float) xml.getDoubleAttribute ("uiScale", 1.0));
        p.pitchedVisibleRows     = juce::jlimit (8, 21,
                                       xml.getIntAttribute ("pitchedVisibleRows", 21));
        p.chordAssistOn          = xml.getBoolAttribute ("chordAssistOn", false);
        p.chordAssistVoicing     = juce::jlimit (0, 4, xml.getIntAttribute ("chordAssistVoicing", 0));
        p.chordAssistInversion   = juce::jlimit (0, 2, xml.getIntAttribute ("chordAssistInversion", 0));

        if (auto* actsXml = xml.getChildByName ("Acts"))
        {
            for (auto* ax : actsXml->getChildWithTagNameIterator ("Act"))
            {
                int i = ax->getIntAttribute ("index", -1);
                if (i >= 0 && i < (int) p.acts.size())
                    actFromXml (*ax, p.acts[i]);
            }
        }
        if (auto* blocksXml = xml.getChildByName ("Blocks"))
        {
            for (auto* bx : blocksXml->getChildWithTagNameIterator ("Block"))
            {
                int i = bx->getIntAttribute ("index", -1);
                if (i >= 0 && i < (int) p.blocks.size())
                    blockFromXml (*bx, p.blocks[i]);
            }
        }

        if (auto* songXml = xml.getChildByName ("Song"))
        {
            p.song.length        = songXml->getIntAttribute ("length", 16);
            p.song.loopStart     = songXml->getIntAttribute ("loopStart", 0);
            p.song.loopEnd       = songXml->getIntAttribute ("loopEnd", 15);
            p.song.transportMode = (TransportMode) juce::jlimit (0, (int) TransportMode::RandomFree, songXml->getIntAttribute ("transportMode", 0));
            p.song.energyOn    = songXml->hasAttribute ("energy");
            p.song.energySteps = songXml->getBoolAttribute ("energySteps", false);
            p.song.energy.fill (50);
            if (p.song.energyOn)
            {
                const auto values = juce::StringArray::fromTokens (songXml->getStringAttribute ("energy"), false);
                for (int i = 0; i < juce::jmin (64, values.size()); ++i)
                    p.song.energy[(size_t) i] = (juce::int8) juce::jlimit (0, 100, values[i].getIntValue());
            }
            for (auto& c : p.song.cells) c = SongCell{};
            for (auto* ce : songXml->getChildWithTagNameIterator ("Cell"))
            {
                int i = ce->getIntAttribute ("i", -1);
                if (i < 0 || i >= (int) p.song.cells.size()) continue;
                auto& c = p.song.cells[i];
                c.blockIndex = juce::jlimit (-1, 15, ce->getIntAttribute ("block", -1));
                c.cycleCount = juce::jlimit (1, 64, ce->getIntAttribute ("cycles", 1));
                if (ce->hasAttribute ("bars"))
                    c.explicitBars = juce::jlimit (1, 256, ce->getIntAttribute ("bars", 1));
                readTrig (*ce, c.trig);
                readPLocks (*ce, c.pLocks);
            }
        }
    }
}

// ----------------------------------------------------------------------------
// Construction
// ----------------------------------------------------------------------------

// Host automation, in the order readLiveMods takes them.
static const char* const kLiveModIDs[] = { "transpose", "transposeInKey", "density", "chance",
                                           "velocity", "noteLength", "swing", "playAct", "drift", "scene" };

GridTheoryProcessor::GridTheoryProcessor()
    : AudioProcessor (
       #if JucePlugin_IsSynth
        // Software Instrument (aumu) build — needs at least one audio output
        // bus so Logic includes it on a Software Instrument track. Audio is
        // silent; we only emit MIDI.
        BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)
       #else
        // MIDI FX (aumi) build — no audio buses.
        BusesProperties()
       #endif
      ),
      parameters     (*this, nullptr, "GridTheory", createParameterLayout()),
      sequencer      (project)
{
    for (size_t i = 0; i < liveModParams.size(); ++i)
        liveModParams[i] = parameters.getRawParameterValue (kLiveModIDs[i]);
    initializeDefaultProject();
    liveScratch.ensureSize (256 * 3);
    controllers = std::make_unique<ControllerHub> (*this);
}

GridTheoryProcessor::~GridTheoryProcessor()
{
    // Devices first: closing the Launchpad input stops the MIDI thread that
    // calls injectLiveNote, and the hub hands the surface back to the device.
    controllers.reset();

    // Stop the MIDI output's background thread before the processor goes away.
    juce::ScopedLock mol (midiOutLock);
    if (externalMidiOut != nullptr)
        externalMidiOut->stopBackgroundThread();
    externalMidiOut.reset();
}

void GridTheoryProcessor::initializeDefaultProject()
{
    // Acts A..P — each a blank 16-step grid on C major
    for (int i = 0; i < (int) project.acts.size(); ++i)
    {
        auto& act = project.acts[i];
        act.name = juce::String::charToString ((juce_wchar) ('A' + i));
        act.scale = Scale::Major;
        act.key = 0;
        act.midiChannel = 1;
        act.seqRateDivision = 16;    // 1/16
    }

    // Block 1: Act A stamped on cell 0; remaining cells empty (carry forward)
    for (int i = 0; i < (int) project.blocks.size(); ++i)
    {
        auto& block = project.blocks[i];
        block.name = "Block " + juce::String (i + 1);
        block.seqRateDivision = 1;   // 1 bar
        block.length = 1;            // one Act; grows as the user sequences more
    }
    project.blocks[0].cells[0].actIndex = 0;  // first Block starts on Act A
}

// ----------------------------------------------------------------------------
// Lifecycle
// ----------------------------------------------------------------------------

gridtheory::LiveMods GridTheoryProcessor::readLiveMods() const
{
    auto v = [this] (int i) { return liveModParams[(size_t) i]->load (std::memory_order_relaxed); };
    gridtheory::LiveMods m;
    m.semis    = juce::roundToInt (v (0));
    m.degrees  = juce::roundToInt (v (1));
    m.density  = v (2) * 0.01f;
    m.chance   = v (3) * 0.01f;
    m.velocity = v (4) * 0.01f;
    m.length   = v (5) * 0.01f;
    m.swing    = v (6) * 0.01f;
    m.act      = juce::roundToInt (v (7)) - 1;
    m.drift    = v (8) * 0.01f;
    m.scene    = v (9) * 0.01f;
    return m;
}

juce::StringArray GridTheoryProcessor::activeLiveMods() const
{
    juce::StringArray names;
    for (auto* id : kLiveModIDs)
        if (auto* p = parameters.getParameter (id))
            if (std::abs (p->getValue() - p->getDefaultValue()) > 1.0e-4f)
                names.add (p->getName (32) + " " + p->getCurrentValueAsText());
    return names;
}

void GridTheoryProcessor::resetLiveMods()
{
    for (auto* id : kLiveModIDs)
        if (auto* p = parameters.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getDefaultValue());
            p->endChangeGesture();
        }
}

void GridTheoryProcessor::prepareToPlay (double sampleRate, int /*samplesPerBlock*/)
{
    // Under the state lock: reset() -> enterSongCell() reads Song cells and
    // writes Block play counters, which the UI mutates under the same lock.
    ScopedStateLock sl (stateLock);
    // Sync song mode BEFORE the block-index write (mirrors processBlock) —
    // otherwise the clobber guard in setCurrentBlockIndex sees a stale
    // 'false' and stomps the song-stamped active block until first playback.
    sequencer.setSongModeEnabled (project.songModeEnabled);
    sequencer.prepareToPlay (sampleRate);
    sequencer.setCurrentBlockIndex (currentBlockIndex);
}

void GridTheoryProcessor::releaseResources() {}

// ----------------------------------------------------------------------------
// Audio / MIDI processing
// ----------------------------------------------------------------------------

void GridTheoryProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                        juce::MidiBuffer& midiMessages)
{
    // The LFO engine's velocity-follower decays exponentially towards zero
    // and parks in the denormal range indefinitely once notes stop, which on
    // x86 costs a microcode assist per operation. Cheap insurance either way.
    juce::ScopedNoDenormals noDenormals;

   #if JucePlugin_IsSynth
    // Software Instrument build — clear audio output (we don't generate audio,
    // we only emit MIDI). Without this, the track outputs uninitialised noise.
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());
   #else
    juce::ignoreUnused (buffer);
   #endif

    bool panic = parameters.getRawParameterValue ("panic")->load() > 0.5f;
    if (panic)
    {
        midiMessages.clear();
        sequencer.allNotesOff (midiMessages);
        return;
    }

    bool globalMute = parameters.getRawParameterValue ("globalMute")->load() > 0.5f;
    bool freeze = parameters.getRawParameterValue ("blockFreeze")->load() > 0.5f;
    bool fill   = parameters.getRawParameterValue ("fill")->load() > 0.5f;
    {
        ScopedStateLock sl (stateLock);
        // Freeze the block that's PLAYING. In Song mode that's the
        // song-driven active block, which can differ from the user's
        // editing selection — freezing the selected-but-not-playing block
        // was a silent no-op.
        const int freezeIdx = juce::jlimit (0, 15,
            project.songModeEnabled ? sequencer.getActiveBlockIndex()
                                    : currentBlockIndex);
        // Exactly one block can be frozen, and only via the param. Clearing
        // the others prevents stale freeze flags stranding on blocks that
        // were active when the target changed (rewind-while-frozen, song
        // toggles) and then leaking into saved sessions.
        for (auto& b : project.blocks) b.freeze = false;
        project.blocks[(size_t) freezeIdx].freeze = freeze;
    }

    // Capture incoming MIDI (for Arp held-chord detection), then clear and
    // let the sequencer write its output.
    //
    // `incomingScratch` and `externalScratch` are MEMBERS, and we copy rather
    // than swapWith. swapWith exchanges the underlying byte array, so the
    // wrapper's long-lived buffer (which JUCE deliberately only clear()s so
    // its capacity is reused) came back holding a zero-capacity array, and
    // the real storage was freed when our local died at the end of the
    // block. That was a free plus several reallocs on the audio thread every
    // single callback. clear() on a member keeps the capacity on both sides.
    incomingScratch.clear();
    // -1 means "every event", so nothing is dropped. Passing numSamples here
    // would silently discard any event at or past the block end, which the
    // old swapWith carried through.
    incomingScratch.addEvents (midiMessages, 0, -1, 0);
    midiMessages.clear();
    auto& incoming = incomingScratch;

    // Notes played on a controller surface (Launchpad KEYS) join the host's
    // input at the top of the block, so recording, the Arp's held chord and
    // the record-armed echo treat them exactly like keyboard notes. A copy
    // goes in liveScratch for the unarmed echo below.
    liveScratch.clear();
    {
        const auto scope = liveNoteFifo.read (liveNoteFifo.getNumReady());
        auto take = [&] (int start, int size)
        {
            for (int i = start; i < start + size; ++i)
            {
                const auto& n = liveNoteBuf[(size_t) i];
                const auto m = n.on ? juce::MidiMessage::noteOn (n.channel, n.pitch, n.velocity)
                                    : juce::MidiMessage::noteOff (n.channel, n.pitch);
                incoming.addEvent (m, 0);
                liveScratch.addEvent (m, 0);
            }
        };
        take (scope.startIndex1, scope.blockSize1);
        take (scope.startIndex2, scope.blockSize2);
    }

    // External-only buffer gets the MIDI clock / start / stop stream and is
    // merged with midiMessages for the external hardware ONLY (not the DAW).
    externalScratch.clear();
    auto& externalOnly = externalScratch;
    bool haveExternal;
    {
        juce::ScopedLock mol (midiOutLock);
        haveExternal = (externalMidiOut != nullptr);
    }

    {
        ScopedStateLock sl (stateLock);
        sequencer.setSongModeEnabled (project.songModeEnabled);
        sequencer.setFillActive (fill);
        sequencer.setLiveMods (readLiveMods());
        sequencer.setCurrentBlockIndex (currentBlockIndex);
        sequencer.processBlock (midiMessages,
                                buffer.getNumSamples(),
                                getPlayHead(),
                                0.0,
                                globalMute,
                                incoming,
                                haveExternal ? &externalOnly : nullptr);

        // Controller notes are heard even when Rec is off. Armed, the
        // Sequencer already echoes its input; in Arp mode the notes are the
        // held chord, so they are not echoed either. Nor when the note input
        // is set to something: Play through has passed them on already, and
        // the other choices make them controls.
        if (! liveScratch.isEmpty()
            && project.noteInput == gridtheory::Project::NoteInput::Ignore && ! globalMute && ! sequencer.isRecordArmed()
            && project.acts[(size_t) juce::jlimit (0, 15, sequencer.getActiveActIndex())].mode != gridtheory::Mode::Arp)
            midiMessages.addEvents (liveScratch, 0, -1, 0);
    }

    // Flag for the editor's MIDI-activity LED — set if anything was emitted
    // this block. The flag is sticky for ~250ms in the editor's timer so
    // brief bursts still show as a clear flash.
    if (! midiMessages.isEmpty())
        midiActivityFlag = true;

    // Mirror to the external MIDI device (if one is selected). We merge notes
    // + clock into a single buffer so everything lands with correct timing.
    {
        juce::ScopedLock mol (midiOutLock);
        if (externalMidiOut != nullptr && (! midiMessages.isEmpty() || ! externalOnly.isEmpty()))
        {
            // sendBlockOfMessages, NOT sendBlockOfMessagesNow.
            //
            // sendBlockOfMessagesNow loops over the buffer issuing one
            // blocking OS call per message (CoreMIDI MIDISend, ALSA,
            // midiOutShortMsg), on the audio thread, inside this lock. A
            // busy step (a Poly chord plus ratchets plus LFO CC) was twenty
            // or more syscalls per render callback, and on Windows
            // midiOutShortMsg can block outright on a busy device.
            //
            // sendBlockOfMessages hands the buffer to the device's
            // background thread, which is exactly what startBackgroundThread()
            // (already called in setSelectedMidiOutputIdentifier) exists for.
            // That thread was being started and then left idle.
            //
            // Honest caveat: this is not allocation-free either, JUCE
            // allocates a PendingMessage per event. It trades N blocking
            // syscalls for N small heap allocations, and it also gives BETTER
            // timing, because sendBlockOfMessagesNow flattened every event to
            // the start of the block whereas this preserves each event's
            // sample offset (JUCE converts offsets to milliseconds against
            // the timestamp and sample rate we pass here).
            combinedScratch.clear();
            combinedScratch.addEvents (midiMessages, 0, buffer.getNumSamples(), 0);
            combinedScratch.addEvents (externalOnly, 0, buffer.getNumSamples(), 0);
            externalMidiOut->sendBlockOfMessages (combinedScratch,
                                                  juce::Time::getMillisecondCounterHiRes() + midiOutDelayMs.load(),
                                                  getSampleRate());
        }
    }
}

// ----------------------------------------------------------------------------
// Editor
// ----------------------------------------------------------------------------

juce::AudioProcessorEditor* GridTheoryProcessor::createEditor()
{
    applyPendingState();
    return new GridTheoryEditor (*this);
}

// ----------------------------------------------------------------------------
// Current-focus setters
// ----------------------------------------------------------------------------

void GridTheoryProcessor::setCurrentActIndex (int i)
{
    if (i >= 0 && i < (int) project.acts.size())
    {
        // Under the lock. forceSwitchToAct writes acts[].playCount,
        // stepPrevFired (64 bools), stepPlayCount (64 ints), arpFireCounter
        // and lastArpIdx, every one of which the audio thread reads and
        // writes in onActStepAdvance. Clicking an Act in the rail during
        // playback raced stepPlayCount against the audio thread's
        // increment, so Ratio and ONCE trigs would silently fire on the
        // wrong pass. Bounded and allocation-free, so it is safe to hold.
        ScopedStateLock sl (stateLock);
        currentActIndex = i;
        // Sticky editor focus: the Sequencer remembers this so a host-driven
        // loop rewind (which calls Sequencer::reset) doesn't snap us back
        // to Act A while SEQ is off.
        sequencer.setEditorFocusAct (i);
        // When the Block sequencer is bypassed (SEQ OFF), the engine should
        // follow the user's editing focus directly. Push the new focus into
        // the Sequencer so playback re-aims immediately.
        // Already playing it (the editor following a switch made by a key,
        // a CC or automation): forcing it again would restart its step
        // counters just after its first step.
        if ((! project.blockSequencerEnabled
             || project.noteInput == gridtheory::Project::NoteInput::ChooseAct)
            && sequencer.getActiveActIndex() != i)
            sequencer.launchAct (i);
    }
}

void GridTheoryProcessor::setCurrentBlockIndex (int i)
{
    if (i >= 0 && i < (int) project.blocks.size())
    {
        ScopedStateLock sl (stateLock);   // same reason as setCurrentActIndex
        currentBlockIndex = i;
        sequencer.setCurrentBlockIndex (i);
    }
}

void GridTheoryProcessor::ensureDrumLanes (gridtheory::Act& act)
{
    if (! act.drum.lanes.empty()) return;
    struct DrumDef { int note; const char* name; juce::uint32 colour; };
    static constexpr DrumDef defs[] = {
        { 36, "Kick",  0xFFE53935 },  // red
        { 38, "Snare", 0xFF43A047 },  // green
        { 42, "HH-C",  0xFFFB8C00 },  // orange
        { 46, "HH-O",  0xFFFDD835 },  // yellow
        { 41, "Tom-L", 0xFF1E3A8A },  // dark blue
        { 45, "Tom-R", 0xFF8E24AA },  // purple
        { 48, "FX",    0xFFE91E63 },  // pink
        { 39, "Clap",  0xFFFFFFFF },  // white
        { 49, "Crash", 0xFF00BCD4 },  // cyan
        { 51, "Ride",  0xFF9E9E9E },  // grey
    };
    for (const auto& d : defs)
    {
        gridtheory::DrumLane lane;
        lane.midiNote    = d.note;
        lane.name        = d.name;
        lane.colourARGB  = d.colour;
        act.drum.lanes.push_back (lane);
    }
}

void GridTheoryProcessor::setActMode (int actIndex, gridtheory::Mode mode)
{
    if (actIndex < 0 || actIndex >= (int) project.acts.size()) return;

    // Early-out and snapshot BOTH happen before the lock is taken.
    // pushUndoSnapshot acquires the same non-recursive spinlock internally,
    // so calling it from inside our scope would self-deadlock. Mode switching
    // used to push no snapshot at all, so hitting "3" on a Poly Act by
    // mistake emptied the grid and Cmd+Z reverted the PREVIOUS note edit
    // instead, costing the user a real edit and leaving the mode wrong.
    if (project.acts[(size_t) actIndex].mode == mode) return;
    pushUndoSnapshot();

    ScopedStateLock sl (stateLock);
    auto& act = project.acts[actIndex];
    if (act.mode == mode) return;

    // Stash the current pattern under the OLD mode, then load (or initialise)
    // the slot for the NEW mode. This preserves per-mode patterns across
    // mode switches: Poly -> Drum -> Poly restores the Poly pattern intact.
    //
    // These stay COPIES, not swaps. Both the stash slot and `steps` have to
    // hold the same pattern afterwards (the load path relies on
    // modeStash[mode] == steps), so a swap would leave the destination slot
    // holding the outgoing slot's stale contents.
    const int oldSlot = (int) act.mode;
    const int newSlot = (int) mode;
    act.modeStash[oldSlot] = act.steps;
    act.steps              = act.modeStash[newSlot];

    act.mode = mode;
    if (mode == gridtheory::Mode::Drum) ensureDrumLanes (act);
    project.instanceMode = mode;  // v0.1 treats mode as a shared instance attr too
    markStateDirty();
}

void GridTheoryProcessor::auditionNote (int channel, int pitch, float velocity)
{
    sequencer.queueAuditionNote (channel, pitch, velocity);
}

bool GridTheoryProcessor::editChordTrack (int openAct, const std::function<bool (Act&)>& edit)
{
    const int home = chordHome (project, openAct);
    if (home < 0) return false;
    const bool fresh = project.chordTrackAct < 0;
    auto work = std::make_unique<Act>();
    {
        ScopedStateLock sl (stateLock);
        *work = project.acts[(size_t) home];
        if (fresh) { work->key = project.acts[(size_t) openAct].key; work->scale = project.acts[(size_t) openAct].scale; }
    }
    if (work->mode != Mode::Poly)
    {
        work->modeStash[(size_t) work->mode] = work->steps;
        work->steps = work->modeStash[(size_t) Mode::Poly];
        work->mode = Mode::Poly;
    }
    if (! edit (*work)) return false;
    work->modeStash[(size_t) Mode::Poly] = work->steps;
    const int  newKey   = work->key;
    const auto newScale = work->scale;

    pushUndoSnapshot();
    ScopedStateLock sl (stateLock);
    auto& to = project.acts[(size_t) home];
    work->playCount = to.playCount;
    std::swap (to, *work);
    project.chordTrackAct = home;
    if (fresh && home != openAct)
    {
        auto& here = project.acts[(size_t) openAct];
        if (isEmptyAct (here)) { here.key = newKey; here.scale = newScale; }
        // A Poly Act that has notes may well be chords already: left as it is.
        if (here.chordFollow == kFollowOff && (here.mode == Mode::Mono || here.mode == Mode::Arp || (here.mode == Mode::Poly && isEmptyAct (here))))
            here.chordFollow = kFollowSmooth;
    }
    return true;
}

void GridTheoryProcessor::injectLiveNote (int channel, int pitch, float velocity, bool noteOn)
{
    // Two producers (the Launchpad's MIDI thread and the on-screen pads on
    // the message thread); AbstractFifo is single-producer. Never the audio
    // thread, which only reads, so a short spin here cannot glitch audio.
    const juce::SpinLock::ScopedLockType pl (liveNoteProducerLock);
    const auto scope = liveNoteFifo.write (1);
    if (scope.blockSize1 + scope.blockSize2 == 0) return;   // full: drop rather than block
    auto& n = liveNoteBuf[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)];
    n.channel  = (juce::uint8) juce::jlimit (1, 16, channel);
    n.pitch    = (juce::uint8) juce::jlimit (0, 127, pitch);
    n.velocity = (juce::uint8) juce::jlimit (1, 127, (int) std::lround (velocity * 127.0f));
    n.on       = noteOn;
}

// ----------------------------------------------------------------------------
// Preset browser
// ----------------------------------------------------------------------------

juce::File GridTheoryProcessor::getPresetsDirectory()
{
    auto dir = juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                .getChildFile ("Library/Audio/Presets/AMFAS/Grid Theory");
    dir.createDirectory();
    return dir;
}

juce::StringArray GridTheoryProcessor::listPresets() const
{
    juce::StringArray out;
    auto files = getPresetsDirectory().findChildFiles (juce::File::findFiles, false, "*.xml");
    for (const auto& f : files) out.add (f.getFileNameWithoutExtension());
    out.sort (false);
    return out;
}

bool GridTheoryProcessor::savePreset (const juce::String& name)
{
    if (name.trim().isEmpty()) return false;
    auto snapshot = std::make_unique<gridtheory::Project>();   // never on the stack
    {
        ScopedStateLock sl (stateLock);
        *snapshot = project;
    }
    std::unique_ptr<juce::XmlElement> xml (projectToXml (*snapshot));
    auto file = getPresetsDirectory().getChildFile (name.trim() + ".xml");
    return xml->writeTo (file, {});
}

bool GridTheoryProcessor::loadPreset (const juce::String& name)
{
    auto file = getPresetsDirectory().getChildFile (name + ".xml");
    auto xml  = juce::XmlDocument::parse (file);
    if (! xml) return false;
    // Snapshot for undo before we clobber state.
    pushUndoSnapshot();

    // Parse outside the lock into a FRESH Project, then swap it in. Same two
    // reasons as setStateInformation: the parse is tens of milliseconds and
    // the audio thread spins on this lock, and projectFromXml merges rather
    // than replaces, so a preset that omits an element would otherwise
    // inherit the previous project's stale values (most visibly the
    // mode-stash patterns, which would then surface on a mode switch).
    auto loaded = std::make_unique<gridtheory::Project>();
    projectFromXml (*xml, *loaded);

    auto swapScratch = std::make_unique<gridtheory::Project>();
    {
        ScopedStateLock sl (stateLock);
        swapProjectsViaHeap (project, *loaded, swapScratch);
    }
    // *loaded now holds the outgoing project; it is freed here, unlocked.

    bumpStateVersion();
    markStateDirty();
    return true;
}

// ----------------------------------------------------------------------------
// Undo / redo
// ----------------------------------------------------------------------------

void GridTheoryProcessor::pushUndoSnapshot()
{
    // The undo and redo stacks are message-thread-only: the audio thread
    // never touches them, only `project`. So the ONLY thing that needs the
    // spinlock is the read of `project` into a buffer. Everything else (the
    // deque push, the depth trim, destroying the redo stack) is thousands of
    // vector operations that used to run inside the lock while the audio
    // thread busy-waited on it, and none of it needed to.
    auto snapPtr = std::make_unique<gridtheory::Project>();    // never on the stack
    auto& snap = *snapPtr;
    {
        const juce::ScopedLock ul (undoLock);
        if (! snapshotPool.empty())
        {
        // Reuse a retired snapshot's buffers: assigning into vectors that
        // already have capacity skips most of the ~6000 allocations a fresh
        // Project copy would otherwise ask the allocator for.
            snap = std::move (snapshotPool.back());
            snapshotPool.pop_back();
        }
    }

    {
        ScopedStateLock sl (stateLock);
        snap = project;
    }

    {
        const juce::ScopedLock ul (undoLock);
        undoStack.push_back (std::move (snap));
        while (undoStack.size() > kUndoDepth)
        {
            recycleSnapshot (std::move (undoStack.front()));
            undoStack.pop_front();
        }

        // A new edit invalidates the redo branch. Retire the entries into the
        // pool rather than freeing them outright, so the next few snapshots
        // get warm buffers.
        while (! redoStack.empty())
        {
            recycleSnapshot (std::move (redoStack.back()));
            redoStack.pop_back();
        }
        // A plain snapshot is a NEW edit, so break any in-flight coalesce run.
        lastCoalesceTag.clear();
    }
}

// Caller must already hold undoLock.
void GridTheoryProcessor::recycleSnapshot (gridtheory::Project&& p)
{
    if (snapshotPool.size() < kSnapshotPoolMax)
        snapshotPool.push_back (std::move (p));
}

void GridTheoryProcessor::pushUndoSnapshotCoalesced (const juce::String& tag)
{
    const auto now = juce::Time::getMillisecondCounter();
    if (tag == lastCoalesceTag && now - lastCoalesceMs < 600)
    {
        lastCoalesceMs = now;      // gesture continuing — keep the one snapshot
        return;
    }
    pushUndoSnapshot();            // clears lastCoalesceTag...
    lastCoalesceTag = tag;         // ...so re-arm it for this gesture
    lastCoalesceMs  = now;
}

void GridTheoryProcessor::swapInKeepingView (gridtheory::Project& incoming)
{
    // Allocated before the lock so the critical section contains only moves.
    auto swapScratch = std::make_unique<gridtheory::Project>();

    {
        ScopedStateLock sl (stateLock);

        // View/tool preferences are NOT edits: undoing a note must never
        // resize the window, change the grid zoom, or flip the chord-assist
        // settings (which push no snapshots of their own).
        const float viewScale  = project.uiScale;
        const int   viewRows   = project.pitchedVisibleRows;
        const bool  caOn       = project.chordAssistOn;
        const int   caVoicing  = project.chordAssistVoicing;
        const int   caInv      = project.chordAssistInversion;
        // blockRegionVisible only collapses the Block strip in the editor and
        // does not affect the sequencer, so it belongs with the view prefs.
        // It became user-visible once refreshAfterProjectSwap started
        // APPLYING it: collapsing the strip and then undoing an unrelated
        // note edit would reopen it. songModeEnabled deliberately stays
        // undoable, because that one really does change playback.
        const bool  blockVis   = project.blockRegionVisible;
        const int   seqView = project.seqView, dragPitched = project.dragPitched, dragDrum = project.dragDrum;
        // A setting, like the view prefs: undoing a note must not change what
        // the keyboard does.
        const auto  noteInput  = project.noteInput;
        const auto  launch     = project.launch;
        const bool  carryOn    = project.launchCarryOn;

        // A swap rather than a move-assign. A move-ASSIGN would free the
        // destination's several thousand note vectors right here, inside the
        // lock; a swap is pointer exchange and hands the outgoing buffers to
        // `incoming`, which is destroyed (or recycled) after the lock is
        // released.
        for (size_t i = 0; i < project.acts.size(); ++i)
            gridtheory::keepRuntime (incoming.acts[i], project.acts[i]);

        swapProjectsViaHeap (project, incoming, swapScratch);

        project.uiScale              = viewScale;
        project.pitchedVisibleRows   = viewRows;
        project.chordAssistOn        = caOn;
        project.chordAssistVoicing   = caVoicing;
        project.chordAssistInversion = caInv;
        project.blockRegionVisible   = blockVis;
        project.seqView = seqView; project.dragPitched = dragPitched; project.dragDrum = dragDrum;
        project.noteInput            = noteInput;
        project.launch               = launch;
        project.launchCarryOn        = carryOn;
    }
}

void GridTheoryProcessor::saveCheckpoint()
{
    // Fill a fresh copy first, so the old checkpoint survives until the new
    // one exists. Only the read of `project` needs the lock.
    auto snap = std::make_unique<gridtheory::Project>();
    {
        ScopedStateLock sl (stateLock);
        *snap = project;
    }
    const juce::ScopedLock ul (undoLock);
    checkpoint.swap (snap);
    checkpointTime = juce::Time::getCurrentTime();
}

bool GridTheoryProcessor::returnToCheckpoint()
{
    auto copy = std::make_unique<gridtheory::Project>();
    {
        const juce::ScopedLock ul (undoLock);
        if (checkpoint == nullptr) return false;
        *copy = *checkpoint;   // the checkpoint stays, to come back to again
    }
    pushUndoSnapshot();
    swapInKeepingView (*copy);
    bumpStateVersion();
    markStateDirty();
    return true;
}

bool GridTheoryProcessor::editProject (const std::function<bool (gridtheory::Project&)>& edit)
{
    pushUndoSnapshot();
    auto copy = std::make_unique<gridtheory::Project>();
    {
        const juce::ScopedLock ul (undoLock);       // the snapshot is the live state, and free to read
        if (undoStack.empty()) return false;
        *copy = undoStack.back();
    }
    if (! edit (*copy))
    {
        const juce::ScopedLock ul (undoLock);
        if (! undoStack.empty()) undoStack.pop_back();
        return false;
    }
    swapInKeepingView (*copy);
    bumpStateVersion();
    markStateDirty();
    return true;
}

juce::String GridTheoryProcessor::toggleSongRecording()
{
    if (! sequencer.isBarLogOn())
    {
        { ScopedStateLock sl (getStateLock()); sequencer.startBarLog(); }
        return sequencer.isPlaying() ? "Pick Acts, mute drums, move the scene fader: it goes into the Song"
                                     : "Press play in Logic: what you do then goes into the Song";
    }
    int n = 0;
    { ScopedStateLock sl (getStateLock()); n = sequencer.stopBarLog(); }
    if (n == 0) return "Nothing was played, so the Song is as it was";
    std::vector<gridtheory::Sequencer::PlayedBar> played;
    for (int i = 0; i < n; ++i) played.push_back (sequencer.getPlayedBar (i));
    int used = 0;
    editProject ([&] (gridtheory::Project& p) { used = gridtheory::songFromBars (p, played.data(), n); return used > 0; });
    juce::String text = juce::String (used) + (used == 1 ? " bar is" : " bars are") + " in the Song now";
    if (used < n) text << " (the Song is full, " << (n - used) << " did not fit)";
    if (! project.songModeEnabled || ! project.blockSequencerEnabled) text << ". Turn on Song and SEQ to hear it";
    return text;
}

// Undo and redo are mirror images, so they share one implementation. `from`
// is the stack we pop the restored project off; `to` is the stack the
// project being replaced gets pushed onto.
bool GridTheoryProcessor::swapProjectFromStack (std::deque<gridtheory::Project>& from,
                                                std::deque<gridtheory::Project>& to)
{
    const juce::ScopedLock ul (undoLock);
    if (from.empty()) return false;

    // Pop OUTSIDE the lock. The old code did the pop, a full 538 KB copy of
    // the live project onto the other stack, and a depth trim, all inside it.
    // Heap, not stack: a Project is over half a megabyte and this would
    // otherwise sit in the same frame as the swap temporary.
    auto incomingPtr = std::make_unique<gridtheory::Project> (std::move (from.back()));
    from.pop_back();
    auto& incoming = *incomingPtr;

    swapInKeepingView (incoming);

    // `incoming` now holds the project we just replaced, which is exactly
    // the entry the opposite stack needs. No copy is made anywhere.
    to.push_back (std::move (incoming));
    while (to.size() > kUndoDepth)
    {
        recycleSnapshot (std::move (to.front()));
        to.pop_front();
    }

    // Break any in-flight coalesce run. Without this, an edit made within
    // the 600 ms coalesce window AFTER an undo pushed no snapshot and left
    // the redo stack uncleared, so redo jumped to a state that never existed
    // on this branch of history and the edit itself could not be undone.
    lastCoalesceTag.clear();

    bumpStateVersion();
    markStateDirty();
    return true;
}

bool GridTheoryProcessor::undo() { return swapProjectFromStack (undoStack, redoStack); }
bool GridTheoryProcessor::redo() { return swapProjectFromStack (redoStack, undoStack); }

// ----------------------------------------------------------------------------
// External MIDI output
// ----------------------------------------------------------------------------

void GridTheoryProcessor::setSelectedMidiOutputIdentifier (const juce::String& id)
{
    std::unique_ptr<juce::MidiOutput> newOut;
    if (id.isNotEmpty())
    {
        newOut = juce::MidiOutput::openDevice (id);
        if (newOut != nullptr)
            newOut->startBackgroundThread();
    }
    {
        juce::ScopedLock sl (midiOutLock);
        externalMidiOut.swap (newOut);
        selectedMidiOutIdentifier = (externalMidiOut != nullptr) ? id : juce::String{};
    }
    // Old device (if any) is destructed after we drop the lock — safe because
    // its background thread is stopped in the destructor.
    markStateDirty();
}

void GridTheoryProcessor::setMidiOutDelayMs (int ms)
{
    ms = juce::jlimit (0, kMaxMidiOutDelayMs, ms);
    const int before = midiOutDelayMs.exchange (ms);
    if (ms == before) return;
    if (ms < before)
    {
        // What is still waiting was booked with the longer delay: a note-off
        // sent from now on could overtake its own note-on and leave the note
        // ringing. Drop it and silence the device; the pattern plays on.
        juce::ScopedLock sl (midiOutLock);
        if (externalMidiOut != nullptr)
        {
            externalMidiOut->clearAllPendingMessages();
            for (int ch = 1; ch <= 16; ++ch)
                externalMidiOut->sendMessageNow (juce::MidiMessage::allNotesOff (ch));
        }
    }
    markStateDirty();
}

// ----------------------------------------------------------------------------
// Clipboard
// ----------------------------------------------------------------------------

void GridTheoryProcessor::copyActToClipboard (int actIndex)
{
    if (actIndex < 0 || actIndex >= (int) project.acts.size()) return;
    // No lock: the message thread is the only one that changes what is copied.
    actClipboard      = project.acts[(size_t) actIndex];
    actClipboardValid = true;
}

void GridTheoryProcessor::pasteActFromClipboard (int actIndex)
{
    if (actClipboardValid) putAct (actIndex, std::make_unique<gridtheory::Act> (actClipboard));
}

void GridTheoryProcessor::duplicateAct (int from, int to)
{
    if (from == to || from < 0 || from >= (int) project.acts.size()) return;
    putAct (to, std::make_unique<gridtheory::Act> (project.acts[(size_t) from]));
}

// Replaces an Act. Its name stays: only the pattern and how it plays move.
void GridTheoryProcessor::putAct (int actIndex, std::unique_ptr<gridtheory::Act> act)
{
    if (actIndex < 0 || actIndex >= (int) project.acts.size()) return;
    act->name = project.acts[(size_t) actIndex].name;
    pushUndoSnapshot();                          // takes the lock itself
    {
        ScopedStateLock sl (stateLock);
        auto& here = project.acts[(size_t) actIndex];
        gridtheory::keepRuntime (*act, here);
        std::swap (*act, here);                  // the old one is freed outside the lock
    }
    markStateDirty();
}

void GridTheoryProcessor::copyBlockToClipboard (int blockIndex)
{
    if (blockIndex < 0 || blockIndex >= (int) project.blocks.size()) return;
    ScopedStateLock sl (stateLock);
    blockClipboard      = project.blocks[blockIndex];
    blockClipboardValid = true;
}

void GridTheoryProcessor::pasteBlockFromClipboard (int blockIndex)
{
    if (! blockClipboardValid) return;
    if (blockIndex < 0 || blockIndex >= (int) project.blocks.size()) return;

    // Same as pasteActFromClipboard: this replaces all 64 cells (act stamps,
    // trigs, p-locks, retrigger overrides) and was not undoable.
    pushUndoSnapshot();
    {
        ScopedStateLock sl (stateLock);
        auto savedName = project.blocks[blockIndex].name;
        project.blocks[blockIndex] = blockClipboard;
        project.blocks[blockIndex].name = savedName;
    }
    markStateDirty();
}

// ----------------------------------------------------------------------------
// State save/load
// ----------------------------------------------------------------------------

// ANY THREAD, with as little as 512 KB of stack. Logic asks for the state on a
// worker thread whenever the main thread is held up (the mouse in a plugin
// window is enough), so a Project on the stack here crashed the process that
// hosts every copy of the plugin.
void GridTheoryProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    {
        // Loaded, but not in place yet (see setStateInformation).
        const juce::ScopedLock pl (pendingStateLock);
        if (! pendingState.isEmpty()) { destData = pendingState; return; }
    }

    // Snapshot the project under the spinlock, then release before the slow
    // XML conversion so the audio thread doesn't spin waiting for us. The
    // buffer is kept, so from the second save on the copy finds its memory
    // already there and the lock is held for less.
    const juce::ScopedLock gl (saveLock);
    if (saveScratch == nullptr) saveScratch = std::make_unique<gridtheory::Project>();
    auto& snapshot = *saveScratch;
    int actIdxSnap, blockIdxSnap;
    {
        ScopedStateLock sl (stateLock);
        snapshot    = project;
        actIdxSnap  = currentActIndex;
        blockIdxSnap = currentBlockIndex;
    }

    auto* root = projectToXml (snapshot);
    root->setAttribute ("currentActIndex",   actIdxSnap);
    root->setAttribute ("currentBlockIndex", blockIdxSnap);
    root->setAttribute ("externalMidiOutId", getSelectedMidiOutputIdentifier());
    root->setAttribute ("externalMidiOutDelay", midiOutDelayMs.load());

    // Embed parameter state too
    auto paramState = parameters.copyState();
    if (auto px = paramState.createXml())
        root->addChildElement (px.release());

    std::unique_ptr<juce::XmlElement> xml (root);
    copyXmlToBinary (*xml, destData);
}

// Any thread, like getStateInformation. An open window reads the Project on the
// message thread all the time, so then the swap has to happen there: the state
// waits in pendingState until applyPendingState, which the controller hub's
// timer calls. Never wait for the message thread here: it may be what the host
// is holding up.
void GridTheoryProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr) return;

    const bool later = ! juce::MessageManager::existsAndIsCurrentThread() && getActiveEditor() != nullptr;
    {
        const juce::ScopedLock pl (pendingStateLock);
        pendingState.reset();                         // the newest one wins
        if (later) pendingState.append (data, (size_t) sizeInBytes);
    }
    if (! later) applyState (*xml);
}

void GridTheoryProcessor::applyPendingState()
{
    // Taken only once it is in place, or a save in between would get the old one.
    juce::MemoryBlock data;
    {
        const juce::ScopedLock pl (pendingStateLock);
        if (pendingState.isEmpty()) return;
        data = pendingState;
    }
    if (auto xml = getXmlFromBinary (data.getData(), (int) data.getSize())) applyState (*xml);
    const juce::ScopedLock pl (pendingStateLock);
    if (pendingState == data) pendingState.reset();   // else a newer one came: next time
}

void GridTheoryProcessor::applyState (const juce::XmlElement& stateXml)
{
    const auto* xml = &stateXml;

    // Parse into a SEPARATE Project, outside the lock, then swap it in.
    //
    // projectFromXml walks 16 Acts x (64 steps + 5 x 64 stashed steps) =
    // 6144 <Step> elements, each doing string-keyed attribute lookups,
    // vector clears and push_backs. That is tens of milliseconds. It used to
    // run inside the spinlock the audio thread busy-waits on every block, so
    // loading a session or switching presets during playback guaranteed a
    // dropout: a normal-priority thread holding a lock a real-time thread
    // spins on is textbook priority inversion.
    //
    // A fresh local also fixes a second bug: projectFromXml MERGES into
    // whatever it is given rather than replacing it, so loading a session
    // that omitted an element (an older build's file, a hand-trimmed one)
    // left the previous project's stale mode-stash patterns in place and
    // they would surface when the user switched that Act's mode.
    auto loaded = std::make_unique<gridtheory::Project>();
    projectFromXml (*xml, *loaded);

    const int actIdxLoaded   = juce::jlimit (0, (int) loaded->acts.size() - 1,
                                             xml->getIntAttribute ("currentActIndex", 0));
    const int blockIdxLoaded = juce::jlimit (0, (int) loaded->blocks.size() - 1,
                                             xml->getIntAttribute ("currentBlockIndex", 0));
    const juce::String midiOutIdSaved = xml->getStringAttribute ("externalMidiOutId", {});
    setMidiOutDelayMs (xml->getIntAttribute ("externalMidiOutDelay", 0));

    // Build the parameter tree outside the lock too: ValueTree::fromXml
    // allocates a node per parameter.
    juce::ValueTree loadedParams;
    if (auto* paramXml = xml->getChildByName (parameters.state.getType().toString()))
        loadedParams = juce::ValueTree::fromXml (*paramXml);

    auto swapScratch = std::make_unique<gridtheory::Project>();
    {
        ScopedStateLock sl (stateLock);
        // swap, not assign, so the outgoing project's thousands of note
        // vectors are freed after the lock is released rather than inside it.
        // `loaded` holds the outgoing project afterwards and is destroyed at
        // function exit, unlocked; no extra local is needed for that.
        swapProjectsViaHeap (project, *loaded, swapScratch);
        // Clamp on the way in. This path bypasses the clamping setters, so an
        // out-of-range attribute (hand-edited session, corrupt state, a build
        // with a different act/block count) would otherwise be handed straight
        // to code that indexes the fixed-size arrays with it.
        currentActIndex   = actIdxLoaded;
        currentBlockIndex = blockIdxLoaded;
        // Push restored focus into the sequencer so loop rewinds with SEQ
        // off don't drop us back on Act A after a state reload.
        sequencer.setEditorFocusAct (currentActIndex);
        sequencer.setSongModeEnabled (project.songModeEnabled);   // before the index write (see prepareToPlay)
        sequencer.setCurrentBlockIndex (currentBlockIndex);
    }
    // replaceState fires listener callbacks, so it must not hold the lock.
    if (loadedParams.isValid())
        parameters.replaceState (loadedParams);

    // The host has handed us a completely different song. Undo history from
    // the previous one is meaningless against it, and pressing Cmd+Z would
    // have restored a full snapshot of the OLD session straight over the
    // newly loaded one.
    {
        const juce::ScopedLock ul (undoLock);
        undoStack.clear();
        redoStack.clear();
        snapshotPool.clear();
        checkpoint.reset();
        lastCoalesceTag.clear();
    }

    bumpStateVersion();
    markStateDirty();

    // Reopen the MIDI device AFTER dropping the spinlock — opening a device is
    // heavyweight and we don't want the audio thread spinning on it.
    if (midiOutIdSaved.isNotEmpty())
        setSelectedMidiOutputIdentifier (midiOutIdSaved);
}

// ----------------------------------------------------------------------------
// Parameter layout
// ----------------------------------------------------------------------------

juce::AudioProcessorValueTreeState::ParameterLayout
GridTheoryProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "panic",       1 }, "Panic",        false));
    params.push_back (std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "globalMute",  1 }, "Global Mute",  false));
    params.push_back (std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "blockFreeze", 1 }, "Block Freeze", false));
    // FILL: engages FILL trig conditions (and silences !FILL ones). Tap the
    // FILL button to latch, hold it for a momentary fill; automatable, and
    // any controller the host maps to it works too.
    params.push_back (std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "fill",        1 }, "Fill",         false));

    // Automation with no knobs on our own screen: these exist for the host's
    // automation lanes and Smart Controls. Each sits on top of the pattern and
    // its default changes nothing. Append only, and give later additions a
    // higher version hint: Audio Unit hosts number parameters in that order.
    using FloatAttr = juce::AudioParameterFloatAttributes;
    auto percent = [&params] (const char* id, const char* name, float lo, float hi, float def, int since = 2)
    {
        params.push_back (std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { id, since }, name, juce::NormalisableRange<float> (lo, hi, 1.0f), def,
            FloatAttr().withLabel ("%")
                       .withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v)); })));
    };
    params.push_back (std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID { "transpose",      2 }, "Transpose",        -24, 24, 0,
        juce::AudioParameterIntAttributes().withLabel ("semitones")));
    params.push_back (std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID { "transposeInKey", 2 }, "Transpose in Key", -14, 14, 0,
        juce::AudioParameterIntAttributes().withLabel ("scale steps")));
    percent ("density",    "Density",        0.0f, 100.0f, 100.0f);
    percent ("chance",     "Chance",         0.0f, 100.0f, 100.0f);
    percent ("velocity",   "Velocity",       0.0f, 200.0f, 100.0f);
    percent ("noteLength", "Note Length",   10.0f, 200.0f, 100.0f);
    percent ("swing",      "Added Swing", -100.0f, 100.0f,   0.0f);
    {
        juce::StringArray names { "As set" };
        for (int i = 0; i < 16; ++i) names.add (juce::String::charToString ((juce_wchar) ('A' + i)));
        params.push_back (std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID { "playAct", 2 }, "Play Act", names, 0));
    }
    percent ("drift",      "Drift",          0.0f, 100.0f,   0.0f, 3);
    percent ("scene",      "Scene Fader",    0.0f, 100.0f,   0.0f, 4);

    return { params.begin(), params.end() };
}

// ----------------------------------------------------------------------------
// Required JUCE factory function
// ----------------------------------------------------------------------------

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GridTheoryProcessor();
}
