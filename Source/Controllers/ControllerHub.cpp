// ControllerHub.cpp

#include "ControllerHub.h"
#include "../PluginProcessor.h"
#include "../ChordTrack.h"
#include "../SeqHelpers.h"

using namespace gridtheory;
using launchpad::Command;

namespace
{
    // Process-wide state: which instance drives the devices, and the
    // machine-level settings every instance shares. Touched on the message
    // thread only (constructors, destructors, timers, the Settings tab).
    struct Registry
    {
        juce::Array<ControllerHub*> hubs;
        ControllerHub* owner = nullptr;

        bool launchpadEnabled = true;
        bool linnEnabled      = false;
        bool linnChordAccent  = true;
        juce::String launchpadChoice;
        std::unique_ptr<juce::PropertiesFile> props;

        Registry()
        {
            juce::PropertiesFile::Options o;
            o.applicationName     = "Grid Theory Controllers";
            o.filenameSuffix      = "settings";
            o.folderName          = "AMFAS/Grid Theory";
            o.osxLibrarySubFolder = "Application Support";
            props = std::make_unique<juce::PropertiesFile> (o);
            launchpadEnabled = props->getBoolValue ("launchpadEnabled", true);
            linnEnabled      = props->getBoolValue ("linnLights", false);
            linnChordAccent  = props->getBoolValue ("linnChordAccent", true);
            launchpadChoice  = props->getValue ("launchpadDevice", {});
        }

        void save()
        {
            props->setValue ("launchpadEnabled", launchpadEnabled);
            props->setValue ("linnLights",       linnEnabled);
            props->setValue ("linnChordAccent",  linnChordAccent);
            props->setValue ("launchpadDevice",  launchpadChoice);
            props->saveIfNeeded();
        }
    };

    Registry& registry()
    {
        static Registry r;
        return r;
    }

    float paramValue (GridTheoryProcessor& p, const char* id)
    {
        if (auto* v = p.parameters.getRawParameterValue (id)) return v->load();
        return 0.0f;
    }

    void setParam (GridTheoryProcessor& p, const char* id, bool on)
    {
        if (auto* prm = p.parameters.getParameter (id))
            prm->setValueNotifyingHost (on ? 1.0f : 0.0f);
    }
}

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------

bool ControllerHub::isLaunchpadEnabled()          { return registry().launchpadEnabled; }
juce::String ControllerHub::getLaunchpadChoice()  { return registry().launchpadChoice; }
bool ControllerHub::isLinnLightsEnabled()         { return registry().linnEnabled; }
bool ControllerHub::isLinnChordAccent()           { return registry().linnChordAccent; }

void ControllerHub::setLaunchpadEnabled (bool on)
{
    auto& r = registry();
    r.launchpadEnabled = on;
    r.save();
    if (r.owner != nullptr) r.owner->housekeeping();
}

void ControllerHub::setLaunchpadChoice (const juce::String& id)
{
    auto& r = registry();
    if (r.launchpadChoice == id) return;
    r.launchpadChoice = id;
    r.save();
    if (r.owner != nullptr) { r.owner->closeLaunchpad(); r.owner->housekeeping(); }
}

void ControllerHub::setLinnLightsEnabled (bool on)
{
    auto& r = registry();
    r.linnEnabled = on;
    r.save();
    if (r.owner != nullptr) r.owner->housekeeping();
}

void ControllerHub::setLinnChordAccent (bool on)
{
    auto& r = registry();
    r.linnChordAccent = on;
    r.save();
}

// ---------------------------------------------------------------------------
// Lifetime and ownership
// ---------------------------------------------------------------------------

ControllerHub::ControllerHub (GridTheoryProcessor& p) : processor (p)
{
    for (auto& k : keysPitch) k.store (-1);
    keysSounding.fill (-1);
    cmds.reserve (1024);   // surface.handle appends under the state lock: never grow there

    auto& r = registry();
    r.hubs.add (this);
    if (r.owner == nullptr) r.owner = this;
    startTimerHz (30);
}

ControllerHub::~ControllerHub()
{
    stopTimer();
    releaseDevices();
    auto& r = registry();
    r.hubs.removeAllInstancesOf (this);
    if (r.owner == this)
        r.owner = r.hubs.isEmpty() ? nullptr : r.hubs.getLast();   // most recently loaded takes over
}

bool ControllerHub::isOwner() const { return registry().owner == this; }

void ControllerHub::claim()
{
    auto& r = registry();
    if (r.owner == this) return;
    if (r.owner != nullptr) r.owner->releaseDevices();
    r.owner = this;
    tick = 0;   // housekeeping (device open) on the next tick
}

void ControllerHub::releaseDevices()
{
    closeLaunchpad();
    closeLinn();
}

// ---------------------------------------------------------------------------
// Devices
// ---------------------------------------------------------------------------

juce::Array<juce::MidiDeviceInfo> ControllerHub::findLaunchpadOutputs()
{
    juce::Array<juce::MidiDeviceInfo> out;
    for (const auto& d : juce::MidiOutput::getAvailableDevices())
        if (launchpad::modelForPortName (d.name) != launchpad::Model::None)
            out.add (d);
    return out;
}

void ControllerHub::housekeeping()
{
    if (! isOwner()) return;
    auto& r = registry();

    // ---- Launchpad ----
    if (! r.launchpadEnabled)
    {
        closeLaunchpad();
    }
    else
    {
        const auto outs = findLaunchpadOutputs();
        if (lpOut != nullptr)
        {
            bool present = false;
            for (const auto& d : outs) present |= d.name == lpName;
            if (! present) closeLaunchpad();   // unplugged
        }
        if (lpOut == nullptr)
        {
            if (r.launchpadChoice.isNotEmpty())
            {
                for (const auto& d : outs)
                    if (d.identifier == r.launchpadChoice) { openLaunchpad (d, launchpad::modelForPortName (d.name)); break; }
            }
            else if (! outs.isEmpty())
            {
                // Auto: the first model found, on that model's preferred port
                // (the 2015 Pro has three ports and only one takes Programmer layout).
                const auto model = launchpad::modelForPortName (outs[0].name);
                juce::Array<juce::MidiDeviceInfo> same;
                juce::StringArray names;
                for (const auto& d : outs)
                    if (launchpad::modelForPortName (d.name) == model) { same.add (d); names.add (d.name); }
                const int idx = launchpad::preferredPortIndex (model, names);
                if (idx >= 0) openLaunchpad (same[idx], model);
            }
        }
    }

    // ---- LinnStrument ----
    if (! r.linnEnabled)
    {
        closeLinn();
    }
    else
    {
        const auto outs = juce::MidiOutput::getAvailableDevices();
        if (linnOut != nullptr)
        {
            bool present = false;
            for (const auto& d : outs) present |= d.name == linnName;
            if (! present) closeLinn();
        }
        if (linnOut == nullptr)
            for (const auto& d : outs)
                if (linnstrument::isLinnStrumentPort (d.name)) { openLinn (d); break; }
    }
}

void ControllerHub::openLaunchpad (const juce::MidiDeviceInfo& outInfo, launchpad::Model model)
{
    auto out = juce::MidiOutput::openDevice (outInfo.identifier);
    if (out == nullptr) return;

    // The input port has the same name as the output on macOS; elsewhere
    // fall back to that model's preferred input port.
    juce::MidiDeviceInfo inInfo;
    const auto ins = juce::MidiInput::getAvailableDevices();
    for (const auto& d : ins)
        if (d.name == outInfo.name) { inInfo = d; break; }
    if (inInfo.identifier.isEmpty())
    {
        juce::Array<juce::MidiDeviceInfo> same;
        juce::StringArray names;
        for (const auto& d : ins)
            if (launchpad::modelForPortName (d.name) == model) { same.add (d); names.add (d.name); }
        if (const int idx = launchpad::preferredPortIndex (model, names); idx >= 0) inInfo = same[idx];
    }

    lpOut   = std::move (out);
    lpName  = outInfo.name;
    lpModel = model;
    lpModelAtomic.store (model);
    surface.setModel (model);
    keysSounding.fill (-1);
    padFifo.reset();

    for (const auto& msg : launchpad::openMessages (model))
        sendRaw (msg);
    forceFullFrame = true;

    if (inInfo.identifier.isNotEmpty())
    {
        lpIn = juce::MidiInput::openDevice (inInfo.identifier, this);
        if (lpIn != nullptr) lpIn->start();
    }
}

void ControllerHub::closeLaunchpad()
{
    if (lpIn != nullptr)
    {
        lpIn->stop();
        lpIn.reset();
    }
    keysActive = false;
    // The input is closed, so keysSounding is ours now: end any KEYS notes
    // still held so nothing hangs.
    for (auto& k : keysSounding)
        if (k >= 0)
        {
            processor.injectLiveNote ((k >> 8) & 0x1F, k & 0x7F, 0.0f, false);
            k = -1;
        }

    if (lpOut != nullptr)
    {
        // Hand the device back (MK3: Live mode, which redraws its own LEDs;
        // older models: LEDs off and their default layout).
        for (const auto& msg : launchpad::closeMessages (lpModel))
            sendRaw (msg);
        lpOut.reset();
    }
    lpModel = launchpad::Model::None;
    lpModelAtomic.store (launchpad::Model::None);
    lpName.clear();
    sentFrame = {};
    lastWindow = {};
}

void ControllerHub::openLinn (const juce::MidiDeviceInfo& outInfo)
{
    linnOut = juce::MidiOutput::openDevice (outInfo.identifier);
    if (linnOut == nullptr) return;
    linnName  = outInfo.name;
    linnForce = true;
}

void ControllerHub::closeLinn()
{
    linnOut.reset();
    linnName.clear();
}

void ControllerHub::sendRaw (const std::vector<uint8_t>& bytes)
{
    if (lpOut == nullptr || bytes.size() < 3) return;
    if (bytes.front() == 0xF0)   // JUCE wraps the payload in F0 .. F7 itself
        lpOut->sendMessageNow (juce::MidiMessage::createSysExMessage (bytes.data() + 1, (int) bytes.size() - 2));
    else
        lpOut->sendMessageNow (juce::MidiMessage (bytes[0], bytes[1], bytes[2]));
}

// ---------------------------------------------------------------------------
// MIDI input thread
// ---------------------------------------------------------------------------

void ControllerHub::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    int id = -1;
    bool down = false;
    float vel = 0.0f;
    const bool isNote = m.isNoteOnOrOff();
    const auto model  = lpModelAtomic.load();
    if (isNote)
    {
        id   = launchpad::idFromWire (model, false, m.getNoteNumber());
        down = m.isNoteOn();
        vel  = launchpad::padsSendVelocity (model) ? m.getFloatVelocity() : launchpad::kFixedPadVelocity;
    }
    else if (m.isController())
    {
        id   = launchpad::idFromWire (model, true, m.getControllerNumber());
        down = m.getControllerValue() > 0;
        vel  = 1.0f;
    }
    else return;   // aftertouch, sysex replies, clock
    if (id < 0 || id >= launchpad::kNumIds) return;

    if (isNote && launchpad::isGridPad (id))
    {
        auto& sounding = keysSounding[(size_t) id];
        if (sounding >= 0)   // a release, or a retrigger: end the old note first
        {
            processor.injectLiveNote ((sounding >> 8) & 0x1F, sounding & 0x7F, 0.0f, false);
            sounding = -1;
        }
        if (down && keysActive.load())
        {
            const int pitch = keysPitch[(size_t) id].load();
            const int ch    = keysChannel.load();
            if (pitch >= 0)
            {
                processor.injectLiveNote (ch, pitch, vel, true);
                sounding = (ch << 8) | pitch;
            }
        }
    }

    const auto scope = padFifo.write (1);
    if (scope.blockSize1 + scope.blockSize2 == 0) return;
    padBuf[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)] = { id, down, vel };
}

// ---------------------------------------------------------------------------
// Message thread
// ---------------------------------------------------------------------------

void ControllerHub::timerCallback()
{
    if (! isOwner()) return;
    if (tick++ % 45 == 0) housekeeping();   // ~1.5 s: plug / unplug detection
    if (lpOut != nullptr)   updateLaunchpad();
    if (linnOut != nullptr && tick % 6 == 0) updateLinn();
}

launchpad::Context ControllerHub::buildContext()
{
    launchpad::Context c;
    const auto& proj = processor.getProject();
    auto& seq = processor.getSequencer();
    c.focusAct     = juce::jlimit (0, (int) proj.acts.size() - 1, processor.getCurrentActIndex());
    c.focusBlock   = juce::jlimit (0, (int) proj.blocks.size() - 1, processor.getCurrentBlockIndex());
    c.playing      = seq.isPlaying();
    c.playingAct   = seq.getActiveActIndex();
    c.playingBlock = seq.getActiveBlockIndex();
    c.playStep     = (c.playing && c.playingAct == c.focusAct) ? seq.getCurrentActStep() : -1;
    c.recArmed     = seq.isRecordArmed();
    c.muted        = paramValue (processor, "globalMute") > 0.5f;
    c.fill         = paramValue (processor, "fill") > 0.5f;
    c.canUndo      = processor.canUndo();
    c.canRedo      = processor.canRedo();
    c.seqOn        = proj.blockSequencerEnabled;
    c.songOn       = proj.songModeEnabled;

    const int track = proj.chordTrackAct;
    if (c.playing && track >= 0 && track < (int) proj.acts.size())
    {
        const auto ch = chordTrackAt (proj.acts[(size_t) track], seq.getHostPpq());
        c.chordValid = ch.valid;
        c.chordPcs   = ch.pcs;
    }

    // One pulse cycle per two beats at the current tempo.
    const double beats = juce::Time::getMillisecondCounterHiRes() / 60000.0 * seq.getLastKnownBpm();
    c.pulse = (float) std::fmod (beats * 0.5, 1.0);
    return c;
}

void ControllerHub::updateLaunchpad()
{
    // ---- Input: queued pad / button events -> Commands ----
    PadEvent evs[256];
    int n = 0;
    {
        const auto scope = padFifo.read (padFifo.getNumReady());
        for (int i = 0; i < scope.blockSize1; ++i) evs[n++] = padBuf[(size_t) (scope.startIndex1 + i)];
        for (int i = 0; i < scope.blockSize2; ++i) evs[n++] = padBuf[(size_t) (scope.startIndex2 + i)];
    }
    cmds.clear();
    if (n > 0)
    {
        ScopedStateLock sl (processor.getStateLock());
        const auto ctx = buildContext();
        surface.sync (processor.getProject(), ctx);
        for (int i = 0; i < n; ++i)
            surface.handle (processor.getProject(), ctx, evs[i].id, evs[i].pressed, evs[i].velocity, cmds);
    }
    for (const auto& c : cmds) apply (c);

    // ---- Output: render, then send only the LEDs that changed ----
    launchpad::Frame frame;
    {
        ScopedStateLock sl (processor.getStateLock());
        const auto& proj = processor.getProject();
        const auto ctx = buildContext();
        surface.sync (proj, ctx);
        surface.render (proj, ctx, frame);
        lastWindow = surface.window (proj, ctx);

        const bool keys = surface.getView() == launchpad::View::Keys;
        for (int r = 0; r < 8; ++r)
            for (int col = 0; col < 8; ++col)
                keysPitch[(size_t) launchpad::padId (r, col)].store (keys ? surface.keysPitch (proj, ctx.focusAct, r, col) : -1);
        keysChannel.store (juce::jlimit (1, 16, proj.acts[(size_t) ctx.focusAct].midiChannel));
        keysActive.store (keys);
    }
    for (const auto& msg : launchpad::ledUpdateMessages (lpModel, sentFrame, frame, forceFullFrame))
        sendRaw (msg);
    sentFrame = frame;
    forceFullFrame = false;
}

void ControllerHub::updateLinn()
{
    linnstrument::NoteLights next;
    {
        ScopedStateLock sl (processor.getStateLock());
        const auto& proj = processor.getProject();
        const int focus = juce::jlimit (0, (int) proj.acts.size() - 1, processor.getCurrentActIndex());
        const auto& act = proj.acts[(size_t) focus];
        auto& seq = processor.getSequencer();
        const int track = proj.chordTrackAct;
        ChordAt chord;
        if (registry().linnChordAccent && seq.isPlaying() && track >= 0 && track < (int) proj.acts.size())
            chord = chordTrackAt (proj.acts[(size_t) track], seq.getHostPpq());
        next = linnstrument::lightsFor (act.scale, act.key, chord.valid ? &chord.pcs : nullptr);
    }
    if (! linnForce && next == linnSent) return;

    std::vector<linnstrument::Msg> out;
    linnstrument::diffLights (linnSent, next, linnForce, 1, out);
    for (const auto& m : out)
        linnOut->sendMessageNow (juce::MidiMessage (m[0], m[1], m[2]));
    linnSent  = next;
    linnForce = false;
}

// ---------------------------------------------------------------------------
// Commands -> Project, through the editor's undo + lock discipline:
// snapshot OUTSIDE the state lock (pushUndoSnapshot takes it), mutate inside,
// then notify outside (markStateDirty reaches the host).
// ---------------------------------------------------------------------------

void ControllerHub::apply (const Command& c)
{
    using T = Command::Type;
    auto& proj = processor.getProject();
    auto& lock = processor.getStateLock();
    const int act = juce::jlimit (0, (int) proj.acts.size() - 1, c.act);
    const int step = juce::jlimit (0, 63, c.step);

    auto edit = [&] (const char* coalesceTag, auto&& fn)
    {
        if (coalesceTag != nullptr) processor.pushUndoSnapshotCoalesced (coalesceTag);
        else                        processor.pushUndoSnapshot();
        {
            ScopedStateLock sl (lock);
            fn (proj.acts[(size_t) act]);
        }
        processor.markStateDirty();
        processor.bumpControllerEdit();
    };

    switch (c.type)
    {
        case T::AddNote:
            edit (nullptr, [&] (Act& a)
            {
                auto& st = a.steps[(size_t) step];
                if (a.mode == Mode::Mono) st.notes.clear();
                for (const auto& n : st.notes) if (n.pitch == c.pitch) return;
                Note n;
                n.pitch = c.pitch;
                n.velocity = juce::jlimit (0.0f, 1.0f, c.velocity);
                n.gate = 0.95f;        // the editor's click default
                n.lengthSteps = 1;
                st.notes.push_back (n);
                proj.hasInteracted = true;
            });
            break;

        case T::RemoveNote:
            edit (nullptr, [&] (Act& a)
            {
                auto& notes = a.steps[(size_t) step].notes;
                for (size_t i = 0; i < notes.size(); ++i)
                    if (notes[i].pitch == c.pitch) { notes.erase (notes.begin() + (long) i); break; }
            });
            break;

        case T::SetNoteLength:
            edit ("lp-length", [&] (Act& a)
            {
                const int len = juce::jlimit (1, juce::jmax (1, actLength (a) - step), c.value);
                auto& notes = a.steps[(size_t) step].notes;
                for (auto& n : notes) if (n.pitch == c.pitch) { n.lengthSteps = len; return; }
                Note n;
                n.pitch = c.pitch;
                n.velocity = juce::jlimit (0.25f, 1.0f, c.velocity);
                n.gate = 0.95f;
                n.lengthSteps = len;
                notes.push_back (n);
            });
            break;

        case T::ClearStep:
            edit (nullptr, [&] (Act& a) { a.steps[(size_t) step].notes.clear(); });
            break;

        case T::ClearAct:   // same as the editor's Clear > Clear all notes
            edit (nullptr, [&] (Act& a)
            {
                for (auto& s : a.steps)
                {
                    s.notes.clear();
                    s.muted = false;
                    s.chordStab = false;
                    s.ratchetCount = 1;
                    s.pLocks.clear();
                }
            });
            break;

        case T::SetActLength:
            edit ("actLength", [&] (Act& a) { a.length = juce::jlimit (1, 64, c.value); });
            break;

        case T::DuplicateAct:
        {
            if (actLength (proj.acts[(size_t) act]) >= 64) break;
            edit (nullptr, [&] (Act& a)
            {
                const int len = actLength (a);
                const int newLen = juce::jmin (64, len * 2);
                for (int i = len; i < newLen; ++i)
                    a.steps[(size_t) i] = a.steps[(size_t) (i - len)];
                for (auto& lane : a.ccLanes)
                    for (int i = len; i < newLen; ++i)
                        lane.values[(size_t) i] = lane.values[(size_t) (i - len)];
                a.length = newLen;
            });
            break;
        }

        case T::HalveAct:
            edit ("actLength", [&] (Act& a) { a.length = juce::jmax (1, actLength (a) / 2); });
            break;

        case T::SelectAct:
            processor.setCurrentActIndex (juce::jlimit (0, (int) proj.acts.size() - 1, c.value));
            processor.bumpControllerEdit();
            break;

        case T::SelectBlock:
            processor.setCurrentBlockIndex (juce::jlimit (0, (int) proj.blocks.size() - 1, c.value));
            processor.bumpControllerEdit();
            break;

        case T::SetMode:
            processor.setActMode (act, (Mode) juce::jlimit (0, 4, c.value));
            processor.bumpControllerEdit();
            break;

        case T::CopyAct:
        {
            const int to = juce::jlimit (0, (int) proj.acts.size() - 1, c.value);
            if (to == act) break;
            processor.pushUndoSnapshot();
            {
                ScopedStateLock sl (lock);
                const auto name = proj.acts[(size_t) to].name;   // the copy keeps its slot's name
                proj.acts[(size_t) to] = proj.acts[(size_t) act];
                proj.acts[(size_t) to].name = name;
            }
            processor.markStateDirty();
            processor.bumpControllerEdit();
            break;
        }

        case T::ToggleSeq:
        {
            bool on;
            {
                ScopedStateLock sl (lock);
                on = proj.blockSequencerEnabled = ! proj.blockSequencerEnabled;
            }
            if (! on) processor.setCurrentActIndex (processor.getCurrentActIndex());   // re-aim at the focus, like the editor
            processor.markStateDirty();
            processor.bumpControllerEdit();
            break;
        }

        case T::ToggleSong:
        {
            ScopedStateLock sl (lock);
            proj.songModeEnabled = ! proj.songModeEnabled;
        }
            processor.markStateDirty();
            processor.bumpControllerEdit();
            break;

        case T::Undo:
            if (processor.undo()) processor.bumpControllerEdit();
            break;

        case T::Redo:
            if (processor.redo()) processor.bumpControllerEdit();
            break;

        case T::ToggleRec:
            processor.getSequencer().setRecordArmed (! processor.getSequencer().isRecordArmed());
            processor.bumpControllerEdit();
            break;

        case T::ToggleMute:
            setParam (processor, "globalMute", paramValue (processor, "globalMute") < 0.5f);
            break;

        case T::SetFill:
            setParam (processor, "fill", c.flag);
            break;

        case T::Audition:
            processor.auditionNote (juce::jlimit (1, 16, proj.acts[(size_t) act].midiChannel),
                                    c.pitch, c.velocity);
            break;
    }
}

// ---------------------------------------------------------------------------
// Status
// ---------------------------------------------------------------------------

juce::String ControllerHub::getLaunchpadStatus() const
{
    if (! isLaunchpadEnabled()) return "Off";
    if (! isOwner())            return "In use by another Grid Theory window (open this one's Settings > Controllers and press Use here)";
    if (lpOut == nullptr)       return "Not found. Plug in a Launchpad Pro MK3, X or Mini MK3.";
    juce::String s = juce::String (launchpad::modelName (lpModel)) + " on " + lpName;
    if (lpIn == nullptr) s << " (lights only: no input port found)";
    return s;
}

juce::String ControllerHub::getLinnStatus() const
{
    if (! isLinnLightsEnabled()) return "Off";
    if (! isOwner())             return "In use by another Grid Theory window";
    if (linnOut == nullptr)      return "Not found. Connect the LinnStrument over USB.";
    return "Showing the scale on " + linnName;
}
