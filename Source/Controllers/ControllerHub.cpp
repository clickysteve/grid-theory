// ControllerHub.cpp

#include "../StepValues.h"
#include "../NewMaterial.h"
#include "ControllerHub.h"
#include "PadText.h"
#include "../ActTools.h"
#include "../PatternEdit.h"
#include "../PluginProcessor.h"
#include "../ChordTrack.h"
#include "../SeqHelpers.h"
#include "../ScaleUtil.h"
#include "../Generators.h"
#include "../Breakery.h"
#include "../PatternHelpers.h"
#include "../LFOEngine.h"
#include "../UI/Theme.h"

using namespace gridtheory;
using launchpad::Command;

namespace
{
    // Tests and headless pictures: defaults, and nothing written to the disk.
    bool settingsInMemory = false;

    // Process-wide state: which instance drives the devices, and the
    // machine-level settings every instance shares. The settings are touched
    // on the message thread only. Copies can come and go on other threads
    // (hosts load plugins that way), so the list and the owner need the lock.
    struct Registry
    {
        juce::CriticalSection lock;
        juce::Array<ControllerHub*> hubs;               // under lock
        std::atomic<ControllerHub*> owner { nullptr };  // changed, and followed, under lock

        bool launchpadEnabled = true;
        int  linnMode         = 0;    // ControllerHub::LinnMode
        int  linnSize         = 0;    // linnstrument::Size
        bool linnChordAccent  = true;
        juce::String launchpadChoice;
        launchpad::Model virtualModel = launchpad::Model::MiniMk3;
        std::atomic<int> entryVelocity { launchpad::kDefaultEntryVelocity };   // read on the MIDI thread
        bool scrollNames = true;
        int  brightnessLevel = 0;   // 0 = leave the device's own setting, 1..8
        bool padsMatchTheme = true;
        bool padsFollow = true;
        bool padsHearNotes = true;
        launchpad::KeysLayout keysLayout = launchpad::KeysLayout::InKey;
        bool virtualLinn = false;
        std::unique_ptr<juce::PropertiesFile> props;
        // A MIDI port of our own, which the host listens to for play / stop.
        std::unique_ptr<juce::MidiOutput> transport;

        Registry()
        {
            juce::PropertiesFile::Options o;
            o.applicationName     = "Grid Theory Controllers";
            o.filenameSuffix      = "settings";
            o.folderName          = "AMFAS/Grid Theory";
            o.osxLibrarySubFolder = "Application Support";
            if (settingsInMemory) return;
            props = std::make_unique<juce::PropertiesFile> (o);
            launchpadEnabled = props->getBoolValue ("launchpadEnabled", true);
            // "linnLights" was the on/off switch before the grid surface existed.
            linnMode         = juce::jlimit (0, 2, props->getIntValue ("linnMode", props->getBoolValue ("linnLights", false) ? 1 : 0));
            linnSize         = juce::jlimit (0, 1, props->getIntValue ("linnSize", 0));
            linnChordAccent  = props->getBoolValue ("linnChordAccent", true);
            launchpadChoice  = props->getValue ("launchpadDevice", {});
            const int vm     = props->getIntValue ("virtualModel", (int) launchpad::Model::MiniMk3);
            virtualModel     = (vm == (int) launchpad::Model::X || vm == (int) launchpad::Model::ProMk3)
                                   ? (launchpad::Model) vm : launchpad::Model::MiniMk3;
            entryVelocity.store (juce::jlimit (1, 127, props->getIntValue ("entryVelocity", launchpad::kDefaultEntryVelocity)));
            scrollNames      = props->getBoolValue ("scrollNames", true);
            brightnessLevel  = juce::jlimit (0, 8, props->getIntValue ("brightnessLevel", 0));
            padsMatchTheme   = props->getBoolValue ("padsMatchTheme", true);
            padsFollow       = props->getBoolValue ("padsFollow", true);
            padsHearNotes    = props->getBoolValue ("padsHearNotes", true);
            keysLayout       = (launchpad::KeysLayout) juce::jlimit (0, launchpad::kNumKeysLayouts - 1, props->getIntValue ("keysLayout", 0));
            virtualLinn      = props->getBoolValue ("virtualLinn", false);
        }

        void save()
        {
            if (props == nullptr) return;
            props->setValue ("launchpadEnabled", launchpadEnabled);
            props->setValue ("linnMode",         linnMode);
            props->setValue ("linnSize",         linnSize);
            props->setValue ("linnChordAccent",  linnChordAccent);
            props->setValue ("launchpadDevice",  launchpadChoice);
            props->setValue ("virtualModel",     (int) virtualModel);
            props->setValue ("entryVelocity",    entryVelocity.load());
            props->setValue ("scrollNames",      scrollNames);
            props->setValue ("brightnessLevel",  brightnessLevel);
            props->setValue ("padsMatchTheme",   padsMatchTheme);
            props->setValue ("padsFollow",       padsFollow);
            props->setValue ("padsHearNotes",    padsHearNotes);
            props->setValue ("keysLayout",       (int) keysLayout);
            props->setValue ("virtualLinn",      virtualLinn);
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
ControllerHub::LinnMode ControllerHub::getLinnMode() { return (LinnMode) registry().linnMode; }
linnstrument::Size ControllerHub::getLinnSize()     { return (linnstrument::Size) registry().linnSize; }
bool ControllerHub::isLinnChordAccent()           { return registry().linnChordAccent; }

void ControllerHub::setLaunchpadEnabled (bool on)
{
    auto& r = registry();
    r.launchpadEnabled = on;
    r.save();
    const juce::ScopedLock rl (r.lock);
    if (auto* o = r.owner.load()) o->housekeeping();
}

void ControllerHub::setLaunchpadChoice (const juce::String& id)
{
    auto& r = registry();
    if (r.launchpadChoice == id) return;
    r.launchpadChoice = id;
    r.save();
    const juce::ScopedLock rl (r.lock);
    if (auto* o = r.owner.load()) { o->closeLaunchpad(); o->housekeeping(); }
}

void ControllerHub::setLinnMode (LinnMode m)
{
    auto& r = registry();
    if (r.linnMode == (int) m) return;
    r.linnMode = (int) m;
    r.save();
    // Reopen in the new mode (closing leaves User Firmware Mode cleanly).
    const juce::ScopedLock rl (r.lock);
    if (auto* o = r.owner.load()) { o->closeLinn(); o->housekeeping(); }
}

void ControllerHub::setLinnSize (linnstrument::Size sz)
{
    auto& r = registry();
    r.linnSize = (int) sz;
    r.save();
    const juce::ScopedLock rl (r.lock);
    for (auto* h : r.hubs)
        if (h->linnModel == 0)   // a size the firmware reported wins
        {
            h->linnSurface.setSize (sz);
            h->linnWriter.invalidate();
        }
}

void ControllerHub::setLinnChordAccent (bool on)
{
    auto& r = registry();
    r.linnChordAccent = on;
    r.save();
}

int  ControllerHub::getEntryVelocity()   { return registry().entryVelocity.load(); }
bool ControllerHub::isScrollNamesOn()    { return registry().scrollNames; }
int  ControllerHub::getBrightnessLevel() { return registry().brightnessLevel; }
bool ControllerHub::isPadsMatchTheme()   { return registry().padsMatchTheme; }

void ControllerHub::keepSettingsInMemory() { settingsInMemory = true; }
bool ControllerHub::isPadsFollow()   { return registry().padsFollow; }
bool ControllerHub::isVirtualLinn()  { return registry().virtualLinn; }

bool ControllerHub::isPadsHearNotes() { return registry().padsHearNotes; }

launchpad::KeysLayout ControllerHub::getKeysLayout() { return registry().keysLayout; }

void ControllerHub::setKeysLayout (launchpad::KeysLayout l)
{
    auto& r = registry();
    if (r.keysLayout == l) return;
    r.keysLayout = l;
    r.save();
}

void ControllerHub::setPadsHearNotes (bool on)
{
    auto& r = registry();
    if (r.padsHearNotes == on) return;
    r.padsHearNotes = on;
    r.save();
}

void ControllerHub::setPadsFollow (bool on)
{
    auto& r = registry();
    if (r.padsFollow == on) return;
    r.padsFollow = on;
    r.save();
}

void ControllerHub::setVirtualLinn (bool on)
{
    auto& r = registry();
    if (r.virtualLinn == on) return;
    r.virtualLinn = on;
    r.save();
}

void ControllerHub::setPadsMatchTheme (bool on)
{
    auto& r = registry();
    r.padsMatchTheme = on;
    r.save();
}

void ControllerHub::setEntryVelocity (int v)
{
    auto& r = registry();
    v = juce::jlimit (1, 127, v);
    if (r.entryVelocity.load() == v) return;
    r.entryVelocity.store (v);
    r.save();
}

void ControllerHub::setScrollNames (bool on)
{
    auto& r = registry();
    r.scrollNames = on;
    r.save();
    const juce::ScopedLock rl (r.lock);
    if (auto* o = r.owner.load(); o != nullptr && ! on) o->padText.clear();
}

void ControllerHub::setBrightnessLevel (int level)
{
    auto& r = registry();
    r.brightnessLevel = juce::jlimit (0, 8, level);
    r.save();
    const juce::ScopedLock rl (r.lock);
    if (auto* o = r.owner.load()) o->applyBrightness();
}

launchpad::Model ControllerHub::getVirtualModel() { return registry().virtualModel; }

void ControllerHub::setVirtualModel (launchpad::Model m)
{
    auto& r = registry();
    r.virtualModel = m;
    r.save();
    const juce::ScopedLock rl (r.lock);
    for (auto* h : r.hubs)
        if (h->lpOut == nullptr) { h->surface.setModel (m); h->forceFullFrame = true; }
}

// ---------------------------------------------------------------------------
// Lifetime and ownership
// ---------------------------------------------------------------------------

ControllerHub::ControllerHub (GridTheoryProcessor& p) : processor (p)
{
    for (auto& k : keysNotes) k.store (kNoNotes);
    for (auto& k : linnKeysPitch) k.store (-1);
    linnSounding.fill (-1);
    virtualLinnSounding.fill (-1);
    linnSurface.setSize (getLinnSize());
    virtualEvents.reserve (64);
    surface.setModel (registry().virtualModel);
    cmds.reserve (1024);   // surface.handle appends under the state lock: never grow there

    auto& r = registry();
    {
        const juce::ScopedLock rl (r.lock);
        r.hubs.add (this);
        if (r.owner == nullptr) r.owner = this;
    }
    startTimerHz (30);
}

ControllerHub::~ControllerHub()
{
    stopTimer();
    releaseDevices();
    auto& r = registry();
    const juce::ScopedLock rl (r.lock);
    r.hubs.removeAllInstancesOf (this);
    if (r.owner == this)
        r.owner = r.hubs.isEmpty() ? nullptr : r.hubs.getLast();   // most recently loaded takes over
    if (r.hubs.isEmpty()) r.transport.reset();   // not at process exit, when CoreMIDI may be gone
}

bool ControllerHub::isOwner() const { return registry().owner == this; }

void ControllerHub::claim()
{
    auto& r = registry();
    const juce::ScopedLock rl (r.lock);
    if (r.owner == this) return;
    if (auto* o = r.owner.load()) o->releaseDevices();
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
    if (r.linnMode == (int) LinnMode::Off)
    {
        closeLinn();
    }
    else
    {
        const bool grid = r.linnMode == (int) LinnMode::Grid;
        const auto outs = juce::MidiOutput::getAvailableDevices();
        if (linnOut != nullptr)
        {
            bool present = false;
            for (const auto& d : outs) present |= d.name == linnName;
            if (! present || linnGrid != grid) closeLinn();
        }
        if (linnOut == nullptr)
            for (const auto& d : outs)
                if (linnstrument::isLinnStrumentPort (d.name)) { openLinn (d, grid); break; }
    }
}

void ControllerHub::openLaunchpad (const juce::MidiDeviceInfo& outInfo, launchpad::Model model)
{
    auto out = juce::MidiOutput::openDevice (outInfo.identifier);
    if (out == nullptr) return;
    openTransportPort();   // now, so the host knows it before PLAY is pressed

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
    keysSounding.forget();
    padFifo.reset();

    for (const auto& msg : launchpad::openMessages (model))
        sendRaw (msg);
    forceFullFrame = true;
    deviceBrightness.store (-1);
    brightnessSent = -1;
    padText.clear();

    if (inInfo.identifier.isNotEmpty())
    {
        lpIn = juce::MidiInput::openDevice (inInfo.identifier, this);
        if (lpIn != nullptr) lpIn->start();
    }
    applyBrightness();   // after the input opens, so the readback reply is heard
}

void ControllerHub::applyBrightness()
{
    if (lpOut == nullptr || ! launchpad::supportsBrightness (lpModel)) return;
    const int level = registry().brightnessLevel;
    if (level <= 0)
    {
        // Back to the device's own setting, if we changed it and heard it.
        if (brightnessSent >= 0 && deviceBrightness.load() >= 0)
            sendRaw (launchpad::brightnessSysex (lpModel, deviceBrightness.load()));
        brightnessSent = -1;
        return;
    }
    // Ask first (once per connection) so closing can put it back: the reply
    // is the device's own Setup-menu value.
    if (brightnessSent < 0 && deviceBrightness.load() < 0)
        sendRaw (launchpad::brightnessReadbackSysex (lpModel));
    brightnessSent = launchpad::brightnessForLevel (level);
    sendRaw (launchpad::brightnessSysex (lpModel, brightnessSent));
}

void ControllerHub::letGoOfPads()
{
    surface.letGo();
    processor.getSequencer().setHoldFx (0, 1);
    processor.getSequencer().setMutesWait (false, 1);
}

void ControllerHub::closeLaunchpad()
{
    if (lpIn != nullptr)
    {
        lpIn->stop();
        lpIn.reset();
    }
    keysActive = false;
    hwShiftDown = false;
    // The input is closed, so keysSounding is ours now: end any KEYS notes
    // still held so nothing hangs.
    keysSounding.endAll (sendLive());

    if (lpOut != nullptr)
    {
        // Hand the device back (MK3: Live mode, which redraws its own LEDs;
        // older models: LEDs off and their default layout), with its own
        // brightness.
        padText.clear();
        if (brightnessSent >= 0 && deviceBrightness.load() >= 0)
            sendRaw (launchpad::brightnessSysex (lpModel, deviceBrightness.load()));
        brightnessSent = -1;
        for (const auto& msg : launchpad::closeMessages (lpModel))
            sendRaw (msg);
        lpOut.reset();
    }
    letGoOfPads();
    lpModel = launchpad::Model::None;
    lpModelAtomic.store (launchpad::Model::None);
    lpName.clear();
    sentFrame = {};
    surface.setModel (registry().virtualModel);   // the virtual pads carry on
    if (! virtualActive) lastWindow = {};
}

void ControllerHub::openLinn (const juce::MidiDeviceInfo& outInfo, bool grid)
{
    linnOut = juce::MidiOutput::openDevice (outInfo.identifier);
    if (linnOut == nullptr) return;
    linnName  = outInfo.name;
    linnForce = true;
    linnGrid  = grid;
    if (! grid) return;

    // Grid surface: the input first, so the model reply and the UFM
    // announcement are heard, then User Firmware Mode.
    linnDecoder.reset();
    linnFifo.reset();
    linnSounding.fill (-1);
    linnSwitchMask.store (0);
    linnModel = 0;
    linnUserLeft = false;
    linnSurface.setSize (getLinnSize());
    juce::MidiDeviceInfo inInfo;
    const auto ins = juce::MidiInput::getAvailableDevices();
    for (const auto& d : ins)
        if (d.name == outInfo.name) { inInfo = d; break; }
    if (inInfo.identifier.isEmpty())
        for (const auto& d : ins)
            if (linnstrument::isLinnStrumentPort (d.name)) { inInfo = d; break; }
    if (inInfo.identifier.isNotEmpty())
    {
        linnIn = juce::MidiInput::openDevice (inInfo.identifier, this);
        if (linnIn != nullptr)
        {
            linnInPtr.store (linnIn.get());
            linnIn->start();
        }
    }

    std::vector<linnstrument::Msg> msgs;
    linnstrument::appendEnterUserFirmware (msgs);
    sendLinn (msgs);
    linnInUfm = true;
    setupLinnGrid();
}

void ControllerHub::setupLinnGrid()
{
    std::vector<linnstrument::Msg> msgs;
    linnstrument::appendRowSetup (msgs, true);
    linnstrument::appendQuery (msgs, linnstrument::kNrpnModel);
    sendLinn (msgs);
    linnWriter.invalidate();
}

void ControllerHub::sendLinn (const std::vector<linnstrument::Msg>& msgs)
{
    if (linnOut == nullptr) return;
    for (const auto& m : msgs)
        linnOut->sendMessageNow (juce::MidiMessage (m[0], m[1], m[2]));
}

void ControllerHub::closeLinn()
{
    if (linnIn != nullptr)
    {
        linnInPtr.store (nullptr);
        linnIn->stop();
        linnIn.reset();
    }
    linnKeysLive.store (false);
    linnSwitchMask.store (0);
    // The input is closed, so linnSounding is ours now: end held KEYS notes.
    for (auto& k : linnSounding)
        if (k >= 0)
        {
            processor.injectLiveNote ((k >> 8) & 0x1F, k & 0x7F, 0.0f, false);
            k = -1;
        }
    if (linnOut != nullptr && linnGrid && linnInUfm)
    {
        // Back to the normal firmware: this also clears our LED layer.
        std::vector<linnstrument::Msg> msgs;
        linnstrument::appendLeaveUserFirmware (msgs);
        sendLinn (msgs);
    }
    linnOut.reset();
    linnName.clear();
    linnGrid = false;
    linnInUfm = false;
    linnUserLeft = false;
    linnModel = 0;
    linnSurface.setSize (getLinnSize());
    if (! virtualLinnActive) lastLinnWindow = {};
}

void ControllerHub::openTransportPort()
{
   #if JUCE_MAC || JUCE_LINUX
    auto& r = registry();
    if (r.transport == nullptr && ! settingsInMemory)
        r.transport = juce::MidiOutput::createNewDevice ("Grid Theory Transport");
   #endif
}

// Start or stop the host. Its own transport comes back to us as usual, so
// nothing here assumes that the host listened.
void ControllerHub::toggleHostPlay()
{
    openTransportPort();
    if (auto* out = registry().transport.get())
    {
        const auto m = launchpad::mmcTransport (! processor.getSequencer().isPlaying());
        out->sendMessageNow (juce::MidiMessage::createSysExMessage (m.data() + 1, (int) m.size() - 2));
    }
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

void ControllerHub::handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& m)
{
    if (source != nullptr && source == linnInPtr.load())
    {
        handleLinnMidi (m);
        return;
    }
    int id = -1;
    bool down = false;
    float vel = 0.0f;
    const bool isNote = m.isNoteOnOrOff();
    const auto model  = lpModelAtomic.load();
    if (m.isSysEx())
    {
        const int b = launchpad::parseBrightnessReply (model, m.getRawData(), m.getRawDataSize());
        if (b >= 0) deviceBrightness.store (b);
        return;
    }
    if (isNote)
    {
        id   = launchpad::idFromWire (model, false, m.getNoteNumber());
        down = m.isNoteOn();
        vel  = launchpad::padsSendVelocity (model) ? m.getFloatVelocity()
                                                   : (float) registry().entryVelocity.load() / 127.0f;
    }
    else if (m.isController())
    {
        id   = launchpad::idFromWire (model, true, m.getControllerNumber());
        down = m.getControllerValue() > 0;
        vel  = 1.0f;
    }
    else return;   // aftertouch, clock
    if (id < 0 || id >= launchpad::kNumIds) return;
    if (launchpad::buttonForId (model, id).button == launchpad::Button::Shift)
        hwShiftDown.store (down);

    if (isNote && launchpad::isGridPad (id))
    {
        keysSounding.end (id, sendLive());   // a release, or a retrigger: end the old note first
        // Shift + pad on a pad without dynamics picks the entry velocity.
        if (down && keysActive.load() && ! (hwShiftDown.load() && velocityPicker.load()))
        {
            if (chordKeys.load() && launchpad::padRow (id) >= 2)
                for (int c = 0; c < 8; ++c) keysSounding.end (launchpad::padId (1, c), sendLive());
            keysSounding.start (id, keysChannel.load(), keysNotes[(size_t) id].load(), sendLive (vel));
        }
    }

    const auto scope = padFifo.write (1);
    if (scope.blockSize1 + scope.blockSize2 == 0) return;
    padBuf[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)] = { id, down, vel };
}

// Switches that turn a KEYS press into something other than a note.
static constexpr int kLinnModifiers = (1 << linnstrument::kSwitch2Row) | (1 << linnstrument::kSwitch1Row)
                                    | (1 << linnstrument::kOctaveRow) | (1 << linnstrument::kVolumeRow);

void ControllerHub::endLinn (int& s)
{
    if (s >= 0) processor.injectLiveNote ((s >> 8) & 0x1F, s & 0x7F, 0.0f, false);
    s = -1;
}

void ControllerHub::playLinn (const linnstrument::InEvent& e, bool live, std::array<int, kLinnCells>& sounding)
{
    using T = linnstrument::InEvent::Type;
    const auto cell = (size_t) linnstrument::cellIndex (e.col, e.row);
    if (e.type == T::Slide && e.fromCol >= 0 && e.fromCol < linnstrument::kMaxCols)
        endLinn (sounding[(size_t) linnstrument::cellIndex (e.fromCol, e.row)]);
    endLinn (sounding[cell]);
    if (e.type == T::Release || ! live) return;
    const int pitch = linnKeysPitch[cell].load();
    if (pitch < 0) return;
    const int ch = linnKeysChannel.load();
    processor.injectLiveNote (ch, pitch, juce::jlimit (1, 127, e.velocity) / 127.0f, true);
    sounding[cell] = (ch << 8) | pitch;
}

void ControllerHub::handleLinnMidi (const juce::MidiMessage& m)
{
    using T = linnstrument::InEvent::Type;
    if (m.getRawDataSize() != 3) return;
    const auto e = linnDecoder.decode (m.getRawData(), 3);
    if (e.type == T::None) return;

    if (e.type == T::Press || e.type == T::Release || e.type == T::Slide)
    {
        // Switch column: track what is held, so a KEYS press made while a
        // modifier (UNDO / CLEAR / NAV / MENU) is down never sounds, even
        // before the message thread has seen the switch.
        if (e.col == 0)
        {
            const int bit = 1 << e.row;
            if (e.type == T::Release) linnSwitchMask.fetch_and (~bit);
            else                      linnSwitchMask.fetch_or (bit);
        }
        else
        {
            playLinn (e, linnKeysLive.load() && (linnSwitchMask.load() & kLinnModifiers) == 0, linnSounding);
        }
    }

    const auto scope = linnFifo.write (1);
    if (scope.blockSize1 + scope.blockSize2 == 0) return;
    linnBuf[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)] = e;
}

// ---------------------------------------------------------------------------
// Message thread
// ---------------------------------------------------------------------------

void ControllerHub::timerCallback()
{
    const bool owner = isOwner();
    if (owner && tick % 45 == 0) housekeeping();   // ~1.5 s: plug / unplug detection
    ++tick;
    processor.applyPendingState();      // one that came in on another thread
    refreshPadPalette();
    if (lpOut != nullptr || virtualActive) updateLaunchpad();
    // With no window open, a recording into the Song still ends with the transport.
    auto& seq = processor.getSequencer();
    if (seq.isBarLogOn() && ! seq.isPlaying() && seq.getBarLogCount() > 0 && processor.getActiveEditor() == nullptr)
        processor.toggleSongRecording();
    if (virtualLinnActive || (owner && linnOut != nullptr && linnGrid)) updateLinnGrid();
    if (owner && linnOut != nullptr && ! linnGrid && tick % 6 == 0)     updateLinn();
}

void ControllerHub::setVirtualLinnActive (bool on)
{
    if (virtualLinnActive == on) return;
    virtualLinnActive = on;
    if (on) return;
    for (auto& s : virtualLinnSounding) endLinn (s);
    // Deliver what was let go of just before, as setVirtualActive does.
    if (! virtualLinnEvents.empty()) updateLinnGrid();
    virtualLinnSwitches = 0;
    if (! isLinnGridConnected()) lastLinnWindow = {};
}

void ControllerHub::virtualLinn (const linnstrument::InEvent& e)
{
    using T = linnstrument::InEvent::Type;
    if (e.col < 0 || e.col >= linnstrument::kMaxCols || e.row < 0 || e.row >= linnstrument::kRows) return;
    if (e.col == 0)
    {
        if (e.type == T::Release) virtualLinnSwitches &= ~(1 << e.row);
        else                      virtualLinnSwitches |= 1 << e.row;
    }
    else
        playLinn (e, linnSurface.keysLive() && ((virtualLinnSwitches | linnSwitchMask.load()) & kLinnModifiers) == 0, virtualLinnSounding);
    if (virtualLinnEvents.size() < 256) virtualLinnEvents.push_back (e);
}

void ControllerHub::liveNote (int channel, int note, float velocity, bool on)
{
    processor.injectLiveNote (channel, note, velocity, on);
}

void ControllerHub::setVirtualActive (bool on)
{
    if (virtualActive == on) return;
    virtualActive = on;
    if (! on && lpOut == nullptr) letGoOfPads();
    if (! on)
    {
        // End anything the mouse was holding in KEYS.
        virtualSounding.endAll (sendLive());
        // Deliver what is queued (the panel releases its latched pads just
        // before this): dropping it would leave SHIFT / CLEAR / a hold stuck
        // in the surface, which the hardware shares.
        if (! virtualEvents.empty()) updateLaunchpad();
        if (lpOut == nullptr) lastWindow = {};
    }
}

void ControllerHub::virtualPad (int id, bool down, float vel)
{
    if (id < 0 || id >= launchpad::kNumIds) return;
    if (launchpad::buttonForId (surface.getModel(), id).button == launchpad::Button::Shift)
        virtualShiftDown = down;
    if (launchpad::isGridPad (id))
    {
        // A mouse click has no dynamics: the entry velocity, like a Mini MK3.
        vel = down ? (float) registry().entryVelocity.load() / 127.0f : 0.0f;
        virtualSounding.end (id, sendLive());
        const bool picking = (virtualShiftDown || hwShiftDown.load()) && velocityPicker.load();
        if (down && keysActive.load() && ! picking)
        {
            if (chordKeys.load() && launchpad::padRow (id) >= 2)
                for (int c = 0; c < 8; ++c) virtualSounding.end (launchpad::padId (1, c), sendLive());
            virtualSounding.start (id, keysChannel.load(), keysNotes[(size_t) id].load(), sendLive (vel));
        }
    }
    if (virtualEvents.size() < 256) virtualEvents.push_back ({ id, down, vel });
}

void ControllerHub::refreshPadPalette()
{
    // The theme is per machine and lives in the UI layer; reading a dozen
    // colours per tick is cheap, and frames are diffed, so a theme change
    // reaches the LEDs on the next tick without any notification.
    namespace ui = gridtheory::ui;
    ui::loadSavedThemeOnce();
    const auto& t = ui::theme();
    if (! registry().padsMatchTheme || ! t.oneBit) { padPalette = {}; return; }   // Classic: mode colours
    padPalette = launchpad::padPaletteFromRoles (t.gridBg.getARGB(), t.text.getARGB(),
                                                 t.playheadFill.getARGB(), t.actCurrent.getARGB());
    // The Custom palette's mode and drum-sound colours. A token that is just
    // the theme's ink (every preset) leaves the slot to the note colour,
    // which is the lighter of ink / paper; one too dark to light does too.
    const auto ink = t.text.getARGB();
    auto own = [ink] (juce::uint32 v) -> juce::uint32
    {
        const int mx = juce::jmax ((int) ((v >> 16) & 0xFF), (int) ((v >> 8) & 0xFF), (int) (v & 0xFF));
        return (v != ink && mx >= 0x40) ? v : 0u;
    };
    using gridtheory::Mode;
    padPalette.modes[(size_t) Mode::Mono]  = own (t.noteMono.getARGB());
    padPalette.modes[(size_t) Mode::Poly]  = own (t.notePoly.getARGB());
    padPalette.modes[(size_t) Mode::Drum]  = own (t.noteDrum.getARGB());
    padPalette.modes[(size_t) Mode::Arp]   = own (t.noteArp.getARGB());
    padPalette.modes[(size_t) Mode::Chord] = own (t.noteChord.getARGB());
    for (size_t i = 0; i < padPalette.lanes.size(); ++i)
        padPalette.lanes[i] = own (t.lanes[i]);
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
    c.playRaw      = c.playStep >= 0 ? seq.getCurrentActRaw() : -1;
    c.playPos      = c.playStep >= 0 ? seq.getActStepPos()    : -1.0;
    c.queuedAct    = seq.getQueuedAct();
    c.holdFx       = seq.getHoldFx();
    c.scene        = paramValue (processor, "scene") / 100.0f;
    c.songRec      = seq.isBarLogOn();
    c.recArmed     = seq.isRecordArmed();
    c.muted        = paramValue (processor, "globalMute") > 0.5f;
    c.fill         = paramValue (processor, "fill") > 0.5f;
    c.hearNotes    = registry().padsHearNotes;
    c.canUndo      = processor.canUndo();
    c.canRedo      = processor.canRedo();
    c.seqOn        = proj.blockSequencerEnabled;
    c.songOn       = proj.songModeEnabled;
    c.seqView      = proj.seqView;
    c.playBlockCell = (c.playing && c.seqOn && c.playingBlock == c.focusBlock) ? seq.getCurrentBlockCell() : -1;
    c.lfoLive      = c.playing && c.playingAct == c.focusAct;
    for (int i = 0; i < 4; ++i)
    {
        c.lfoPhase[(size_t) i] = seq.getLFOEngine().displayPhase (c.focusAct, i);
        c.lfoValue[(size_t) i] = seq.getLFOEngine().displayValue (c.focusAct, i);
    }

    const int track = proj.chordTrackAct;
    if (c.playing && track >= 0 && track < (int) proj.acts.size())
    {
        const auto ch = chordTrackAt (proj.acts[(size_t) track], seq.getHostPpq());
        c.chordValid = ch.valid;
        c.chordPcs   = ch.pcs;
        c.chordIndex = chordIndexAt (proj.acts[(size_t) track], seq.getHostPpq());
    }

    // Pads without dynamics: the hardware's model, or the mouse when none.
    c.entryVelocity  = registry().entryVelocity.load();
    c.velocityPicker = lpOut == nullptr || ! launchpad::padsSendVelocity (lpModel);

    c.palette = padPalette;
    if (screenAct == c.focusAct)
    {
        c.recCursor  = screenRecCursor;
        c.focusStep  = screenFocusStep;
        c.focusPitch = screenFocusPitch;
    }

    // One pulse cycle per two beats at the current tempo.
    const double beats = juce::Time::getMillisecondCounterHiRes() / 60000.0 * seq.getLastKnownBpm();
    c.pulse = (float) std::fmod (beats * 0.5, 1.0);
    c.nowMs = juce::Time::getMillisecondCounterHiRes();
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
    for (const auto& v : virtualEvents)
        if (n < 256) evs[n++] = { v.id, v.pressed, v.velocity };
    virtualEvents.clear();
    cmds.clear();
    surface.setFollowing (registry().padsFollow);
    surface.setKeysLayout (registry().keysLayout);
    bool anyPress = false;
    if (n > 0)
    {
        ScopedStateLock sl (processor.getStateLock());
        const auto ctx = buildContext();
        surface.sync (processor.getProject(), ctx);
        for (int i = 0; i < n; ++i)
        {
            anyPress |= evs[i].pressed;
            surface.handle (processor.getProject(), ctx, evs[i].id, evs[i].pressed, evs[i].velocity, cmds);
        }
    }
    setPadsFollow (surface.isFollowing());      // its own button was pressed
    setKeysLayout (surface.getKeysLayout());    // or a SCALE pad
    for (const auto& c : cmds) apply (c);
    processor.getSequencer().setHoldFx (surface.heldFx(), 1);
    processor.getSequencer().setMutesWait (surface.holdsMutes(), 1);

    // ---- Text: name what changed ----
    // A press ends it, so it never sits over the pads being used; the press
    // that changed the view then brings up the new one.
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (anyPress) padText.clear();
    if (auto said = surface.takeAnnouncement(); ! said.empty() && registry().scrollNames)
    {
        padText = std::move (said);
        padTextStart = now;
    }

    // ---- Output: render, then send only the LEDs that changed ----
    launchpad::Frame frame;
    {
        ScopedStateLock sl (processor.getStateLock());
        const auto& proj = processor.getProject();
        const auto ctx = buildContext();
        surface.sync (proj, ctx);
        surface.render (proj, ctx, frame);
        lastWindow = surface.window (proj, ctx);

        const bool keys = surface.playsNotes();
        for (int r = 0; r < 8; ++r)
            for (int col = 0; col < 8; ++col)
                keysNotes[(size_t) launchpad::padId (r, col)].store (keys ? surface.padNotes (proj, ctx.focusAct, r, col) : kNoNotes);
        chordKeys.store (surface.getView() == launchpad::View::Chords);
        keysChannel.store (juce::jlimit (1, 16, proj.acts[(size_t) ctx.focusAct].midiChannel));
        keysActive.store (keys);
        velocityPicker.store (ctx.velocityPicker);
    }
    lastFrame = frame;   // the on-screen pads: they have the name above them
    if (lpOut == nullptr) return;
    if (! launchpad::drawText (frame, padText, now - padTextStart, { 127, 127, 127 })) padText.clear();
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

void ControllerHub::updateLinnGrid()
{
    using T = linnstrument::InEvent::Type;
    linnstrument::InEvent evs[256];
    int n = 0;
    {
        const auto scope = linnFifo.read (linnFifo.getNumReady());
        for (int i = 0; i < scope.blockSize1; ++i) evs[n++] = linnBuf[(size_t) (scope.startIndex1 + i)];
        for (int i = 0; i < scope.blockSize2; ++i) evs[n++] = linnBuf[(size_t) (scope.startIndex2 + i)];
    }

    // Device announcements first.
    int touches = 0;
    for (int i = 0; i < n; ++i)
    {
        const auto& e = evs[i];
        if (e.type == T::ModeChanged)
        {
            if (e.value == 0)
            {
                // The player held OS Update in Global Settings: hands off
                // until they come back (or the setting is turned off and on).
                linnInUfm = false;
                linnUserLeft = true;
            }
            else if (! linnInUfm || linnUserLeft)
            {
                linnInUfm = true;
                linnUserLeft = false;
                setupLinnGrid();   // UFM starts from a clean slate
            }
        }
        else if (e.type == T::ModelReply && (e.value == 128 || e.value == 200))
        {
            if (linnModel != e.value)
            {
                linnModel = e.value;
                linnSurface.setSize (linnstrument::sizeForModel (e.value));
                linnWriter.invalidate();
            }
        }
        else ++touches;
    }
    const bool device = linnOut != nullptr && linnGrid && linnInUfm;
    if (! device) { linnKeysLive.store (false); n = touches = 0; }      // not our touches
    for (const auto& e : virtualLinnEvents)
        if (n < 256) { evs[n++] = e; ++touches; }
    virtualLinnEvents.clear();
    if (! device && ! virtualLinnActive && touches == 0)
    {
        lastLinnWindow = {};
        return;
    }

    cmds.clear();
    linnSurface.setFollowing (registry().padsFollow);
    if (touches > 0)
    {
        ScopedStateLock sl (processor.getStateLock());
        const auto ctx = buildContext();
        linnSurface.sync (processor.getProject(), ctx);
        for (int i = 0; i < n; ++i)
            linnSurface.handle (processor.getProject(), ctx, evs[i], cmds);
    }
    setPadsFollow (linnSurface.isFollowing());
    for (const auto& c : cmds) apply (c);

    linnstrument::LedFrame frame;
    {
        ScopedStateLock sl (processor.getStateLock());
        const auto& proj = processor.getProject();
        const auto ctx = buildContext();
        linnSurface.sync (proj, ctx);
        linnSurface.render (proj, ctx, frame);
        lastLinnWindow = linnSurface.window (proj, ctx);
        const bool keys = linnSurface.getView() == linnstrument::GridView::Keys;
        for (int r = 0; r < linnstrument::kRows; ++r)
            for (int col = 0; col < linnstrument::kMaxCols; ++col)
                linnKeysPitch[(size_t) linnstrument::cellIndex (col, r)].store (keys ? linnSurface.keysPitch (proj, ctx.focusAct, r, col) : -1);
        linnKeysChannel.store (juce::jlimit (1, 16, proj.acts[(size_t) ctx.focusAct].midiChannel));
        linnKeysLive.store (device && linnSurface.keysLive());
    }
    linnFrame = frame;
    if (! device) return;

    // A slow rolling refresh (one column every 4th tick, the whole 128 in
    // ~2 s) repairs LEDs the firmware ignored while a settings panel was
    // showing: CC 22 only draws in its normal display mode, and nothing
    // tells us when a panel opens or closes.
    if (tick % 4 == 0)
    {
        linnWriter.invalidateColumn (linnRefreshCol);
        linnRefreshCol = (linnRefreshCol + 1) % linnstrument::numCols (linnSurface.getSize());
    }
    // At most ~100 cells (~250 CCs) per tick: a full redraw spreads over a
    // couple of ticks rather than flooding the LinnStrument's MIDI input.
    std::vector<linnstrument::Msg> msgs;
    msgs.reserve (320);
    linnWriter.update (frame, linnSurface.getSize(), 100, msgs);
    sendLinn (msgs);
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
    auto editProject = [&] (const char* coalesceTag, auto&& fn)
    {
        if (coalesceTag != nullptr) processor.pushUndoSnapshotCoalesced (coalesceTag);
        else                        processor.pushUndoSnapshot();
        {
            ScopedStateLock sl (lock);
            fn (proj);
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
                // An arp's trigger goes, its key stays, as on the screen.
                if (a.mode == Mode::Arp && ! isArpKey (a, c.pitch)) a.arp.setExtraKey (c.pitch, true);
            });
            break;

        case T::ToggleArpKey:
        {
            auto work = std::make_unique<Act>();
            const auto& from = proj.acts[(size_t) act];
            work->mode = from.mode; work->arp = from.arp; work->steps = from.steps;
            if (from.mode != Mode::Arp || ! toggleArpKey (*work, c.pitch)) break;      // it needs at least one
            edit (nullptr, [&] (Act& a) { std::swap (a.arp, work->arp); std::swap (a.steps, work->steps); });
            if (isPadsHearNotes() && isArpKey (proj.acts[(size_t) act], c.pitch))
                processor.auditionNote (juce::jlimit (1, 16, proj.acts[(size_t) act].midiChannel), c.pitch, 0.8f);
            break;
        }

        case T::SetSeqView:
        {
            ScopedStateLock sl (lock);
            proj.seqView = juce::jlimit (0, kNumSeqViews - 1, c.value);
        }
            processor.markStateDirty();
            processor.bumpControllerEdit();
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
                    s.ratchetSpan  = 1;
                    s.pLocks.clear();
                }
                a.arp.extraKeys = {};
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

        case T::ToggleLaneMute:
        {
            auto toggle = [&] (Act& a)
            {
                if (c.value < 0 || c.value >= (int) a.drum.lanes.size()) return;
                auto& l = a.drum.lanes[(size_t) c.value];
                if (c.flag) l.muteQueued = ! l.muteQueued;
                else        { l.muted = ! l.muted; l.muteQueued = false; }
            };
            if (c.flag)
            {
                processor.getSequencer().setMutesWait (true, 1);
                ScopedStateLock sl (lock);
                toggle (proj.acts[(size_t) act]);
            }
            else edit ("lp-mute", toggle);
            processor.bumpControllerEdit();
            break;
        }

        case T::SetSceneFader:
            if (auto* p = processor.parameters.getParameter ("scene"))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (0.0f, 1.0f, c.f) * 100.0f));
                p->endChangeGesture();
            }
            break;

        case T::SetLaunch:
        {
            {
                ScopedStateLock sl (lock);
                proj.launch = (Project::Launch) juce::jlimit (0, 3, c.value);
                proj.launchCarryOn = c.flag;
            }
            processor.markStateDirty();
            break;
        }

        case T::RecordSong:
            processor.toggleSongRecording();
            processor.bumpControllerEdit();
            break;

        case T::ToggleMute:
            setParam (processor, "globalMute", paramValue (processor, "globalMute") < 0.5f);
            break;

        case T::TogglePlay:
            toggleHostPlay();
            break;

        case T::SetFill:
            setParam (processor, "fill", c.flag);
            break;

        case T::ToggleHear:
            setPadsHearNotes (! isPadsHearNotes());
            break;

        case T::Audition:
            if (! isPadsHearNotes()) break;
            processor.auditionNote (juce::jlimit (1, 16, proj.acts[(size_t) act].midiChannel),
                                    c.pitch, c.velocity);
            break;

        case T::StampChord:
        {
            // Same rules as the grid's chord assist: every tone is a real
            // Poly note, overflowing tones are skipped, no duplicates, and a
            // stamp that adds nothing clears the step instead. Pitches are
            // worked out here, outside the lock (the offsets allocate).
            const auto& a0 = proj.acts[(size_t) act];
            if (a0.mode != Mode::Poly) break;
            std::vector<int> pitches;
            for (int off : chordAssistRowOffsets (proj.chordAssistVoicing, proj.chordAssistInversion, a0.scale))
            {
                const int p = rawSemitoneForRow (a0.scale, a0.key, c.value + off, 0);
                if (p >= 0 && p <= 127) pitches.push_back (p);
            }
            edit (nullptr, [&] (Act& a)
            {
                auto& notes = a.steps[(size_t) step].notes;
                bool placed = false;
                for (int p : pitches)
                {
                    bool dupe = false;
                    for (const auto& n : notes) dupe = dupe || n.pitch == p;
                    if (dupe) continue;
                    Note n;
                    n.pitch = p;
                    n.velocity = juce::jlimit (0.01f, 1.0f, c.velocity);
                    n.gate = 0.95f;
                    n.lengthSteps = 1;
                    notes.push_back (n);
                    placed = true;
                }
                if (! placed) notes.clear();
                proj.hasInteracted = true;
            });
            break;
        }

        case T::SetStepTrig:
            edit ("lp-note", [&] (Act& a) { a.steps[(size_t) step].trig = c.trig; });
            break;

        case T::SetStepParam:
            edit ("lp-note", [&] (Act& a)
            {
                applyNoteParam (a.steps[(size_t) step], (launchpad::NoteParam) c.value, c.pitch, c.f, c.flag);
            });
            break;

        case T::SetCc:
            edit ("lp-cc", [&] (Act& a)
            {
                const int laneIdx = juce::jlimit (0, kNumCcLanes - 1, c.value);
                auto& lane = a.ccLanes[(size_t) laneIdx];
                const int v = c.arg < 0 ? -1 : juce::jlimit (0, 127, c.arg);
                lane.values[(size_t) step] = (juce::int16) v;
                if (v >= 0 && lane.cc < 0) lane.cc = defaultCcForLane (laneIdx);
            });
            break;

        case T::ClearCcLane:
            edit (nullptr, [&] (Act& a)
            {
                a.ccLanes[(size_t) juce::jlimit (0, kNumCcLanes - 1, c.value)].values.fill (-1);
            });
            break;

        case T::SetLfo:
            edit ("lp-lfo", [&] (Act& a)
            {
                auto& l = a.lfos[(size_t) juce::jlimit (0, 3, c.value)];
                auto makeDrawn = [&]
                {
                    if (l.shape == LFOShape::Drawn) return;
                    if (drawnLfoIsEmpty (l)) LFOEngine::seedDrawnFrom (l, l.shape);
                    l.shape = LFOShape::Drawn;
                };
                switch ((launchpad::LfoField) c.arg)
                {
                    case launchpad::LfoField::Shape:
                    {
                        const auto shape = (LFOShape) juce::jlimit (0, (int) LFOShape::Drawn, c.step);
                        if (shape == LFOShape::Drawn) makeDrawn();
                        else                          l.shape = shape;
                        break;
                    }
                    case launchpad::LfoField::Rate:
                        l.rateDivision = juce::jlimit (1, 64, c.step);
                        l.synced = true;
                        break;
                    case launchpad::LfoField::Synced: l.synced = c.step != 0; break;
                    case launchpad::LfoField::Depth:  l.depth  = juce::jlimit (-1.0f, 1.0f, c.f); break;
                    case launchpad::LfoField::Target:
                    {
                        static const char* ids[] { "", lfo_target::velocity, lfo_target::gate, lfo_target::probability,
                                                    lfo_target::pitch, lfo_target::ratchet, lfo_target::strum };
                        l.internalTargetParamID = ids[juce::jlimit (0, 6, c.step)];
                        // A target with no depth does nothing: give it some.
                        if (l.internalTargetParamID.isNotEmpty() && std::abs (l.depth) < 1.0e-4f) l.depth = 0.5f;
                        break;
                    }
                    case launchpad::LfoField::Cc:
                    {
                        const int cc = juce::jlimit (0, 127, c.step);
                        if (l.midiCCNumber == cc) { l.midiCCNumber = -1; break; }
                        l.midiCCNumber  = cc;
                        l.midiCCChannel = juce::jlimit (1, 16, a.midiChannel);
                        if (std::abs (l.depth) < 1.0e-4f) l.depth = 1.0f;
                        break;
                    }
                    case launchpad::LfoField::Reset:  l.resetOnSwitch = c.step != 0; break;
                    case launchpad::LfoField::Smooth: l.drawnSmooth   = c.step != 0; break;
                    case launchpad::LfoField::Point:
                        makeDrawn();
                        if (c.step < 0) l.drawn.fill (0.0f);
                        else l.drawn[(size_t) juce::jlimit (0, kLfoDrawPoints - 1, c.step)]
                                 = std::round (juce::jlimit (-1.0f, 1.0f, c.f) * 100.0f) / 100.0f;
                        break;
                    case launchpad::LfoField::Draw: makeDrawn(); break;
                }
            });
            break;

        case T::SetGen:
        {
            const auto& a0 = proj.acts[(size_t) act];
            GenSettings g = a0.gen;
            const bool drum = a0.mode == Mode::Drum;
            const float f = juce::jlimit (0.0f, 1.0f, c.f);
            switch ((launchpad::GenField) c.arg)
            {
                case launchpad::GenField::Role:    
                {
                    const int role = juce::jlimit (0, 5, c.value);
                    if (role == (a0.mode == Mode::Poly ? (int) kRoleAcid : (int) kRoleChords)) return;
                    if (role == kRoleAcid && g.melRole != kRoleAcid) applyAcidDefaults (g);
                    g.melRole = role;
                    break;
                }
                case launchpad::GenField::Density: (drum ? g.drumDensity : g.melDensity) = f; break;
                case launchpad::GenField::Change:  g.melChange = f; break;
                case launchpad::GenField::Smooth:  g.melSmooth = f; break;
                case launchpad::GenField::Length:  g.melLength = juce::jlimit (2, 16, c.value); break;
                case launchpad::GenField::Range:   g.melRange  = juce::jlimit (1, 3, c.value); break;
                case launchpad::GenField::Octave:  g.melOctave = juce::jlimit (1, 7, c.value); break;
                case launchpad::GenField::Follow:  g.melFollowAct = c.value != 0 ? chordSourceFor (act) : -1; break;
                case launchpad::GenField::Style:   // a BEAT style pad: back to the BEAT engine
                    g.drumStyle  = juce::jlimit (0, numDrumStyles() - 1, c.value);
                    g.drumEngine = 0;
                    break;
                case launchpad::GenField::Sync:    g.drumSync   = f; break;
                case launchpad::GenField::Ghosts:  g.drumGhosts = f; break;
                case launchpad::GenField::Hats:    g.drumHats   = f; break;
                case launchpad::GenField::Fills:   g.drumFills  = f; break;
                case launchpad::GenField::Phrase:      g.melPhrase   = f; break;
                case launchpad::GenField::AcidSlide:   g.acidSlide   = f; break;
                case launchpad::GenField::AcidAccent:  g.acidAccent  = f; break;
                case launchpad::GenField::AcidJump:    g.acidJump    = f; break;
                case launchpad::GenField::AcidColour:  g.acidColour  = f; break;
                case launchpad::GenField::ChordStyle:  g.chordStyle  = juce::jlimit (0, numChordStyles() - 1, c.value); break;
                case launchpad::GenField::ChordColour: g.chordColour = juce::jlimit (0, 3, c.value); break;
                case launchpad::GenField::ChordCount:  g.chordCount  = juce::jlimit (1, 8, c.value); break;
                case launchpad::GenField::Engine:  g.drumEngine = juce::jlimit (0, 4, c.value); break;
                case launchpad::GenField::ListItem:
                {
                    const auto i = (size_t) juce::jmax (0, c.value / 32);
                    const int  v = c.value % 32;
                    if (! drum || g.drumEngine == kEngineShapes) { if (i < g.shapes.size())   g.shapes[i].sides   = (juce::int8) juce::jmin (v, kMaxShapeSides); }
                    else if (g.drumEngine == kEngineCounters)    { if (i < g.counters.size()) g.counters[i].count = (juce::int8) juce::jmin (v, kMaxCounter); }
                    else if (i < g.mapFill.size())               g.mapFill[i] = f;
                    break;
                }
                case launchpad::GenField::Keep:
                    // A lock changes what the next roll does, not the notes.
                    edit ("lp-keep", [&] (Act& a) { a.gen.lockRhythm = c.value == 1; a.gen.lockPitch = c.value == 2; });
                    return;
            }
            regenerate (act, g, "lp-gen");
            break;
        }

        case T::Gen:
        {
            const auto& a0 = proj.acts[(size_t) act];
            GenSettings g = a0.gen;
            switch ((launchpad::GenAction) c.value)
            {
                case launchpad::GenAction::Dice:
                    g.seed = (juce::uint32) rng.nextInt() | 1u;
                    g.generation = 0;
                    rollGenSettings (g, a0);
                    regenerate (act, g, nullptr);
                    break;
                case launchpad::GenAction::Next:
                    g.generation = juce::jmin (100000, g.generation + 1);
                    regenerate (act, g, nullptr);
                    break;
                case launchpad::GenAction::Thin:
                case launchpad::GenAction::Thicken:
                {
                    if (a0.mode != Mode::Drum) break;
                    const bool thin = (launchpad::GenAction) c.value == launchpad::GenAction::Thin;
                    const auto seed = (juce::uint32) rng.nextInt();
                    transformSteps (act, [thin, seed] (Act& a)
                    {
                        if (thin) thinDrums (a, 0.35f, seed);
                        else      fillDrums (a, 0.35f, seed);
                    }, nullptr);
                    break;
                }
                case launchpad::GenAction::OctDown:
                case launchpad::GenAction::OctUp:
                {
                    if (! (a0.mode == Mode::Mono || a0.mode == Mode::Poly)) break;
                    const int semis = (launchpad::GenAction) c.value == launchpad::GenAction::OctUp ? 12 : -12;
                    transformSteps (act, [semis] (Act& a) { transposeGrid (a, semis); }, nullptr);
                    break;
                }
                case launchpad::GenAction::Mutate:
                    transformSteps (act, [this] (Act& a) { mutateGrid (a, 0.35f, rng); }, nullptr);
                    break;
                case launchpad::GenAction::Humanize:
                    transformSteps (act, [this] (Act& a) { humanizeGrid (a, 0.6f, 0.6f, rng); }, nullptr);
                    break;
                case launchpad::GenAction::RotLeft:
                    transformSteps (act, [] (Act& a) { rotateGrid (a, -1); }, nullptr);
                    break;
                case launchpad::GenAction::RotRight:
                    transformSteps (act, [] (Act& a) { rotateGrid (a, 1); }, nullptr);
                    break;
            }
            break;
        }

        case T::StartFrom:
            startFrom (act, (launchpad::StartKind) juce::jlimit (0, 3, c.value));
            break;

        case T::SetKey:
            edit ("lp-scale", [&] (Act& a) { a.key = juce::jlimit (0, 11, c.value); });
            break;

        case T::SetScale:
            edit ("lp-scale", [&] (Act& a) { a.scale = scaleFromInt (c.value); });
            break;

        case T::SetAssist:
        {
            {
                ScopedStateLock sl (lock);   // a tool pref, like the editor's CHORD bar: no undo
                switch ((launchpad::AssistField) c.arg)
                {
                    case launchpad::AssistField::On:        proj.chordAssistOn        = c.value != 0; break;
                    case launchpad::AssistField::Voicing:   proj.chordAssistVoicing   = juce::jlimit (0, 4, c.value); break;
                    case launchpad::AssistField::Inversion: proj.chordAssistInversion = juce::jlimit (0, 2, c.value); break;
                }
            }
            processor.markStateDirty();
            processor.bumpControllerEdit();
            break;
        }

        case T::ToggleCanon:
            edit (nullptr, [&] (Act& a) { auto& v = a.canon[(size_t) juce::jlimit (0, kNumCanonVoices - 1, c.value)]; v.on = ! v.on; });
            break;

        case T::PutChord:
        {
            const auto& seq = processor.getSequencer();
            const double bar = barGridFor (seq.getTimeSigNumerator(), seq.getTimeSigDenominator()).barPpq;
            if (processor.editChordTrack (act, [&] (Act& a) { return putChord (a, c.value, unpackNotes (c.notes), bar); }))
            {
                processor.markStateDirty();
                processor.bumpControllerEdit();
            }
            break;
        }

        case T::SetChordFollow:
            edit ("lp-follow", [&] (Act& a) { a.chordFollow = juce::jlimit (0, kNumFollowModes - 1, c.value); });
            break;

        case T::ToggleChordTrack:
            if (proj.acts[(size_t) act].mode != Mode::Poly && proj.chordTrackAct != act) break;
            editProject (nullptr, [&] (Project& p) { p.chordTrackAct = p.chordTrackAct == act ? -1 : act; });
            break;

        case T::SetOctave:
            edit ("lp-octave", [&] (Act& a) { a.octaveTranspose = juce::jlimit (-3, 3, c.value); });
            break;

        case T::SetActRate:
            edit ("lp-rate", [&] (Act& a) { a.seqRateDivision = juce::jlimit (1, 64, c.value); });
            break;

        case T::SetBlockCell:
        {
            const int b    = juce::jlimit (0, (int) proj.blocks.size() - 1, c.value);
            const int cell = juce::jlimit (0, 63, c.step);
            const int to   = juce::jlimit (kBlockCellBlank, (int) proj.acts.size() - 1, c.arg);
            editProject ("lp-block", [&] (Project& p)
            {
                if (c.flag) removeBlockCell (p.blocks[(size_t) b], cell);
                else        p.blocks[(size_t) b].cells[(size_t) cell].actIndex = to;
            });
            break;
        }

        case T::SetBlockLength:
        {
            const int b = juce::jlimit (0, (int) proj.blocks.size() - 1, c.value);
            const int n = juce::jlimit (1, 64, c.arg);
            editProject ("lp-block", [&] (Project& p)
            {
                p.blocks[(size_t) b].length    = n;
                p.blocks[(size_t) b].pageCount = juce::jmax (1, (n + 15) / 16);
            });
            break;
        }
        case T::SetEntryVelocity:   // a machine preference, not project state: no undo
            setEntryVelocity (c.value);
            break;
    }
}

// ---------------------------------------------------------------------------
// Generators and transforms from the pads
// ---------------------------------------------------------------------------

void ControllerHub::transformSteps (int actIdx, const std::function<void (Act&)>& fn,
                                    const char* coalesceTag, const GenSettings* gen)
{
    auto& proj = processor.getProject();
    if (actIdx < 0 || actIdx >= (int) proj.acts.size()) return;

    // takes the lock itself: must stay outside ours
    if (coalesceTag != nullptr) processor.pushUndoSnapshotCoalesced (coalesceTag);
    else                        processor.pushUndoSnapshot();

    // Copy out, transform UNLOCKED, swap back (the editor's transformAct).
    // Only the fields the helpers read; never the modeStash.
    auto work = std::make_unique<Act>();
    {
        ScopedStateLock sl (processor.getStateLock());
        const auto& src = proj.acts[(size_t) actIdx];
        work->mode            = src.mode;
        work->scale           = src.scale;
        work->key             = src.key;
        work->length          = src.length;
        work->seqRateDivision = src.seqRateDivision;
        work->octaveTranspose = src.octaveTranspose;
        work->midiChannel     = src.midiChannel;
        work->drum            = src.drum;
        work->chord           = src.chord;
        work->steps           = src.steps;
        work->gen             = src.gen;
        work->arp             = src.arp;
    }

    if (gen != nullptr) fn (*work);     // regenerate applies the locks itself
    else
    {
        const auto before = work->steps;
        fn (*work);
        applyGenLocks (*work, before, work->gen, {}, false);   // padlocked drums stay put
    }

    {
        ScopedStateLock sl (processor.getStateLock());
        std::swap (proj.acts[(size_t) actIdx].steps, work->steps);
        proj.acts[(size_t) actIdx].arp.extraKeys = work->arp.extraKeys;
        if (gen != nullptr) adoptGenSettings (proj.acts[(size_t) actIdx], *gen);
        proj.hasInteracted = true;
    }
    work.reset();   // frees the old note vectors, outside the lock
    processor.markStateDirty();
    processor.bumpControllerEdit();
}

void ControllerHub::regenerate (int actIdx, const GenSettings& g, const char* coalesceTag)
{
    auto& acts = processor.getProject().acts;
    if (actIdx < 0 || actIdx >= (int) acts.size()) return;
    const Mode mode = acts[(size_t) actIdx].mode;
    if (! (mode == Mode::Drum || mode == Mode::Mono || mode == Mode::Poly)) return;

    // Chords to follow, read now, so the generator never touches another Act.
    std::shared_ptr<ChordMap> chords;
    if (mode != Mode::Drum && g.melFollowAct >= 0 && g.melFollowAct < (int) acts.size()
        && g.melFollowAct != actIdx)
    {
        chords = std::make_shared<ChordMap>();
        ScopedStateLock sl (processor.getStateLock());
        *chords = chordMapFromAct (acts[(size_t) g.melFollowAct], acts[(size_t) actIdx].seqRateDivision);
    }

    // A fader sweep keeps protecting the pattern it started from, as long as
    // nothing else touched the steps or the locks (see runGenerator in the
    // editor): otherwise density down and up again would wear it away.
    const auto lockKey = genLockKey (acts[(size_t) actIdx], g, {});
    if (coalesceTag == nullptr || genBase == nullptr || genBaseAct != actIdx || genBaseKey != lockKey
        || genBaseMode != mode || genBaseSig != stepsSignature (acts[(size_t) actIdx].steps))
    {
        genBase = std::make_unique<std::array<GridStep, 64>> (acts[(size_t) actIdx].steps);
        genBaseGen = acts[(size_t) actIdx].gen;
    }
    genBaseAct  = actIdx;
    genBaseKey  = lockKey;
    genBaseMode = mode;

    transformSteps (actIdx, [this, &g, chords] (Act& a)
    {
        if (generatorNeedsBase (a, g)) { a.steps = *genBase; a.gen = genBaseGen; }
        generateAct (a, g, chords.get());
        applyGenLocks (a, *genBase, g);
        genBaseSig = stepsSignature (a.steps);
    }, coalesceTag, &g);
}

int ControllerHub::chordSourceFor (int actIdx) const
{
    const auto& proj = processor.getProject();
    auto hasNotes = [] (const Act& a)
    {
        for (int s = 0; s < actLength (a); ++s)
            if (! a.steps[(size_t) s].notes.empty()) return true;
        return false;
    };
    if (const int ct = proj.chordTrackAct; ct >= 0 && ct < (int) proj.acts.size() && ct != actIdx
        && proj.acts[(size_t) ct].mode == Mode::Poly && hasNotes (proj.acts[(size_t) ct]))
        return ct;
    for (int i = 0; i < (int) proj.acts.size(); ++i)
        if (i != actIdx && proj.acts[(size_t) i].mode == Mode::Poly && hasNotes (proj.acts[(size_t) i]))
            return i;
    return -1;
}

void ControllerHub::startFrom (int actIdx, launchpad::StartKind what)
{
    // The START card's four buttons, from the pads (the editor's startFrom).
    using SK = launchpad::StartKind;
    auto& proj = processor.getProject();
    auto& acts = proj.acts;
    if (actIdx < 0 || actIdx >= (int) acts.size()) return;

    const Mode mode = what == SK::Beat ? Mode::Drum : what == SK::Chords ? Mode::Poly : Mode::Mono;
    if (acts[(size_t) actIdx].mode != mode) processor.setActMode (actIdx, mode);

    GenSettings g = acts[(size_t) actIdx].gen;
    g.melRole = what == SK::Bass ? 1 : what == SK::Chords ? 2 : 0;
    g.melFollowAct = -1;

    // A bassline or melody follows the chord track (or the first Poly Act
    // with chords) and takes its length in time, so the two loop together.
    int newLen = acts[(size_t) actIdx].length;
    if (what == SK::Bass || what == SK::Melody)
    {
        g.melFollowAct = chordSourceFor (actIdx);
        if (g.melFollowAct >= 0)
        {
            const auto& src = acts[(size_t) g.melFollowAct];
            const int tgtRate = juce::jlimit (1, 64, acts[(size_t) actIdx].seqRateDivision);
            const int srcRate = juce::jlimit (1, 64, src.seqRateDivision);
            newLen = juce::jlimit (1, 64, juce::jlimit (1, 64, src.length) * tgtRate / srcRate);
        }
    }
    else if (what == SK::Chords && acts[(size_t) actIdx].length == 16)
    {
        newLen = 64;   // four bars, a chord per bar
    }

    // The first chords started become the song's chord track.
    const bool makeTrack = what == SK::Chords && proj.chordTrackAct < 0;
    if (newLen != acts[(size_t) actIdx].length || makeTrack)
    {
        processor.pushUndoSnapshot();
        ScopedStateLock sl (processor.getStateLock());
        acts[(size_t) actIdx].length = newLen;
        if (makeTrack) proj.chordTrackAct = actIdx;
    }

    g.seed = (juce::uint32) rng.nextInt() | 1u;
    g.generation = 0;
    regenerate (actIdx, g, nullptr);
}

// ---------------------------------------------------------------------------
// Status
// ---------------------------------------------------------------------------

juce::String ControllerHub::getLaunchpadStatus() const
{
    if (! isLaunchpadEnabled()) return "Off";
    if (! isOwner())            return "In use by another Grid Theory window (open this one's Settings > Controllers and press Use here)";
    if (lpOut == nullptr)       return "Not found. Plug in a Launchpad (Pro MK3, X, Mini MK3, Pro 2015, MK2, S, Mini or the original).";
    juce::String s = juce::String (launchpad::modelName (lpModel)) + " on " + lpName;
    if (lpIn == nullptr) s << " (lights only: no input port found)";
    return s;
}

juce::String ControllerHub::getLinnStatus() const
{
    const auto mode = getLinnMode();
    if (mode == LinnMode::Off) return "Off";
    if (! isOwner())           return "In use by another Grid Theory window";
    if (linnOut == nullptr)    return "Not found. Connect the LinnStrument over USB.";
    if (mode == LinnMode::ScaleLights) return "Showing the scale on " + linnName;
    if (linnUserLeft)
        return "The LinnStrument left User Firmware Mode. Hold OS Update in its Global Settings to come back.";
    juce::String s = "Grid surface on " + linnName + ": ";
    if (linnModel != 0) s << "LinnStrument " << linnModel << " (reported by its firmware)";
    else s << "LinnStrument " << (getLinnSize() == linnstrument::Size::Linn200 ? "200" : "128") << " (from the size setting)";
    if (linnIn == nullptr) s << ". No input port found: lights only";
    return s;
}
