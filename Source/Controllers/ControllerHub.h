// ControllerHub.h
//
// The device half of the hardware controller support (the pure half is
// LaunchpadSurface / LinnStrumentLights). One per plugin instance, owned by
// the processor so it works with the editor closed.
//
// Devices are opened DIRECTLY (juce::MidiInput / MidiOutput), not through
// the host: the Launchpad is put in programmer mode on its "MIDI" port and
// lit by SysEx; the LinnStrument gets note-light NRPNs on its output. Only
// one Grid Theory instance in the process drives them at a time: the "owner"
// is the instance whose editor was opened most recently (or the first one
// loaded). Opening another instance's window hands the Launchpad over.
//
// Threads:
//   - MIDI input thread: handleIncomingMidiMessage. KEYS pads become notes
//     right there (processor.injectLiveNote, lock-free) so playing has no
//     UI latency; every event is also queued for the message thread.
//   - Message thread: timerCallback (30 Hz). Drains the queue into the
//     Surface, applies its Commands (undo snapshot outside the state lock,
//     mutation inside, exactly like the editor), renders and sends only the
//     LEDs that changed.
// The audio thread never touches any of this.
//
// Settings that belong to the machine rather than the song (enabled,
// device choice) are stored in a small global properties file, not the
// session, so turning the Launchpad on once applies to every project.

#pragma once

#include <JuceHeader.h>
#include "LaunchpadSurface.h"
#include "LinnStrumentLights.h"

class GridTheoryProcessor;

class ControllerHub : private juce::Timer,
                      private juce::MidiInputCallback
{
public:
    explicit ControllerHub (GridTheoryProcessor&);
    ~ControllerHub() override;

    // ---- Settings (global: shared by every instance, saved per machine) ----
    static bool isLaunchpadEnabled();
    static void setLaunchpadEnabled (bool);
    // Device identifier of the Launchpad output to use; empty = first found.
    static juce::String getLaunchpadChoice();
    static void setLaunchpadChoice (const juce::String& outputIdentifier);

    // Velocity for pads without dynamics (Mini MK3, MK2, the older models,
    // the on-screen pads): 1..127. Shift + pad in STEP / KEYS picks it too.
    static int  getEntryVelocity();
    static void setEntryVelocity (int);
    // Scroll the view name across X / Mini MK3 pads when it changes.
    static bool isScrollNamesOn();
    static void setScrollNames (bool);
    // X / Mini MK3 LED brightness while Grid Theory drives it: 0 = leave the
    // device's own setting, 1..8 = the Setup menu's 8 levels.
    static int  getBrightnessLevel();
    static void setBrightnessLevel (int);

    static bool isLinnLightsEnabled();
    static void setLinnLightsEnabled (bool);
    static bool isLinnChordAccent();
    static void setLinnChordAccent (bool);

    // ---- Ownership ----
    // Make this instance the one driving the devices (the editor calls this
    // when its window opens).
    void claim();
    bool isOwner() const;

    // ---- Status (message thread) ----
    juce::String getLaunchpadStatus() const;
    juce::String getLinnStatus() const;
    bool isLaunchpadConnected() const    { return lpOut != nullptr; }
    // The STEP view's window on the focused Act, for the grid outline.
    gridtheory::launchpad::Surface::Window getLaunchpadWindow() const { return lastWindow; }

    // Launchpad outputs found on the system (name, identifier).
    static juce::Array<juce::MidiDeviceInfo> findLaunchpadOutputs();

    // ---- Virtual Launchpad (the editor's on-screen pads) ----
    // Drives the same Surface as the hardware, so both always agree. Works in
    // any instance, owner or not; with a Launchpad connected it mirrors it.
    void setVirtualActive (bool on);
    void virtualPad (int id, bool pressed, float velocity);   // message thread
    const gridtheory::launchpad::Frame& getFrame() const { return lastFrame; }
    const gridtheory::launchpad::Surface& getSurface() const { return surface; }
    gridtheory::launchpad::Model getSurfaceModel() const { return surface.getModel(); }
    // The layout the virtual pads show when no Launchpad is connected.
    static gridtheory::launchpad::Model getVirtualModel();
    static void setVirtualModel (gridtheory::launchpad::Model);

private:
    struct PadEventV { int id = 0; bool pressed = false; float velocity = 0.0f; };
    void timerCallback() override;
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;

    void housekeeping();
    void openLaunchpad (const juce::MidiDeviceInfo& out, gridtheory::launchpad::Model);
    void closeLaunchpad();
    void openLinn (const juce::MidiDeviceInfo& out);
    void closeLinn();
    void releaseDevices();

    gridtheory::launchpad::Context buildContext();   // call under the state lock
    void apply (const gridtheory::launchpad::Command&);
    // Copy the Act's steps out, run fn on them unlocked, swap them back, with
    // an undo snapshot first (coalesced when tag is given). Like the editor's
    // transformAct. `gen` (optional) is stored with the result.
    void transformSteps (int act, const std::function<void (gridtheory::Act&)>& fn,
                         const char* coalesceTag, const gridtheory::GenSettings* gen = nullptr);
    void regenerate (int act, const gridtheory::GenSettings& g, const char* coalesceTag);
    void startFrom (int act, gridtheory::launchpad::StartKind);
    int  chordSourceFor (int act) const;   // chord track, else the first Poly Act with notes; -1 = none
    void updateLaunchpad();
    void updateLinn();
    void sendRaw (const std::vector<uint8_t>& bytes);   // SysEx (F0..F7) or a 3-byte message
    void applyBrightness();
    void stopTextScroll();

    GridTheoryProcessor& processor;

    // Launchpad
    std::unique_ptr<juce::MidiInput>  lpIn;
    std::unique_ptr<juce::MidiOutput> lpOut;
    juce::String lpName;
    gridtheory::launchpad::Model  lpModel = gridtheory::launchpad::Model::None;
    std::atomic<gridtheory::launchpad::Model> lpModelAtomic { gridtheory::launchpad::Model::None };   // read on the MIDI thread
    gridtheory::launchpad::Surface surface;
    gridtheory::launchpad::Frame   sentFrame {};
    bool forceFullFrame = true;
    gridtheory::launchpad::Surface::Window lastWindow;
    gridtheory::launchpad::Frame   lastFrame {};
    // Brightness: the device's own value (from its readback reply, MIDI
    // thread) and what we set it to (-1 = untouched), so closing restores it.
    std::atomic<int> deviceBrightness { -1 };
    int    brightnessSent = -1;
    double scrollingUntil = 0.0;          // ms counter; 0 = no scroll running
    static constexpr int kScrollSpeed = 20;   // pads per second
    // Shift held, for the KEYS fast path's velocity picker.
    std::atomic<bool> hwShiftDown { false };     // written on the MIDI thread
    bool virtualShiftDown = false;               // message thread
    std::atomic<bool> velocityPicker { true };   // mirrors Context::velocityPicker
    juce::Random                   rng;   // message thread: generator seeds, mutate, humanize

    // Virtual pads (message thread only).
    bool virtualActive = false;
    std::vector<PadEventV> virtualEvents;
    std::array<int, gridtheory::launchpad::kNumIds> virtualSounding;

    // MIDI thread -> message thread
    struct PadEvent { int id = 0; bool pressed = false; float velocity = 0.0f; };
    std::array<PadEvent, 256> padBuf {};
    juce::AbstractFifo        padFifo { 256 };

    // KEYS fast path, written on the message thread, read on the MIDI thread.
    std::atomic<bool> keysActive { false };
    std::atomic<int>  keysChannel { 1 };
    std::array<std::atomic<int>, gridtheory::launchpad::kNumIds> keysPitch;
    // MIDI thread only: the pitch each pad started, so its note-off matches
    // even if the layout moved while it was held.
    std::array<int, gridtheory::launchpad::kNumIds> keysSounding;

    // LinnStrument
    std::unique_ptr<juce::MidiOutput> linnOut;
    juce::String linnName;
    gridtheory::linnstrument::NoteLights linnSent;
    bool linnForce = true;

    int tick = 0;
    std::vector<gridtheory::launchpad::Command> cmds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ControllerHub)
};
