// ControllerHub.h
//
// The device half of the hardware controller support (the pure half is
// LaunchpadSurface / LinnStrumentLights). One per plugin instance, owned by
// the processor so it works with the editor closed.
//
// Devices are opened DIRECTLY (juce::MidiInput / MidiOutput), not through
// the host: the Launchpad is put in programmer mode on its "MIDI" port and
// lit by SysEx. The LinnStrument either gets note-light NRPNs on its
// output (scale lights) or is put in User Firmware Mode and becomes a 16x8
// step grid (grid surface, LinnStrumentGrid.h). Only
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
#include "HeldPads.h"
#include "LinnStrumentLights.h"
#include "LinnStrumentGrid.h"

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
    // Show the view's name on the pads for a moment when it changes.
    static bool isScrollNamesOn();
    static void setScrollNames (bool);
    // X / Mini MK3 LED brightness while Grid Theory drives it: 0 = leave the
    // device's own setting, 1..8 = the Setup menu's 8 levels.
    static int  getBrightnessLevel();
    static void setBrightnessLevel (int);
    // Pad colours: true = follow the UI theme (Stage: white notes, green
    // playhead, red focus), false = the Classic mode colours.
    static bool isPadsMatchTheme();
    static void setPadsMatchTheme (bool);
    // Whether the pads turn to the page that is playing. One switch for every
    // controller, on the screen or not; the Follow button on one sets it too.
    static bool isPadsFollow();
    // For test programs: call before the first plugin instance is made.
    static void keepSettingsInMemory();
    static void setPadsFollow (bool);
    // Whether a note placed on a controller sounds. Shared like Follow.
    static bool isPadsHearNotes();
    // How the Launchpad's KEYS view lays its notes out (every machine's own).
    static gridtheory::launchpad::KeysLayout getKeysLayout();
    static void setKeysLayout (gridtheory::launchpad::KeysLayout);
    static void setPadsHearNotes (bool);

    // LinnStrument: what Grid Theory does with it.
    enum class LinnMode { Off = 0, ScaleLights = 1, Grid = 2 };
    static LinnMode getLinnMode();
    static void setLinnMode (LinnMode);
    // Grid surface size when the firmware does not report it (2.3.4 does
    // not; 2.4.0 answers NRPN 272 and that wins).
    static gridtheory::linnstrument::Size getLinnSize();
    static void setLinnSize (gridtheory::linnstrument::Size);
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
    // (or the LinnStrument grid's, when no Launchpad window is showing).
    gridtheory::launchpad::Surface::Window getLaunchpadWindow() const { return lastWindow.valid ? lastWindow : lastLinnWindow; }

    // What the editor's grid shows that the pads mirror (message thread, from
    // the editor's timer): the Act it shows, the step-record cursor and the
    // Inspector's note (-1 = none). The editor clears it when it closes.
    void setScreenState (int act, int recCursor, int focusStep, int focusPitch)
    {
        screenAct = act; screenRecCursor = recCursor; screenFocusStep = focusStep; screenFocusPitch = focusPitch;
    }

    // Launchpad outputs found on the system (name, identifier).
    static juce::Array<juce::MidiDeviceInfo> findLaunchpadOutputs();

    // ---- Virtual Launchpad (the editor's on-screen pads) ----
    // Drives the same Surface as the hardware, so both always agree. Works in
    // any instance, owner or not; with a Launchpad connected it mirrors it.
    void setVirtualActive (bool on);
    // One palette refresh + render, for headless snapshots (no timer runs).
    void renderForSnapshot() { refreshPadPalette(); updateLaunchpad(); }
    void virtualPad (int id, bool pressed, float velocity);   // message thread
    const gridtheory::launchpad::Frame& getFrame() const { return lastFrame; }
    const gridtheory::launchpad::Surface& getSurface() const { return surface; }
    gridtheory::launchpad::Model getSurfaceModel() const { return surface.getModel(); }
    // The layout the virtual pads show when no Launchpad is connected.
    static gridtheory::launchpad::Model getVirtualModel();
    static void setVirtualModel (gridtheory::launchpad::Model);

    // ---- On-screen LinnStrument: the grid surface, as above ----
    static bool isVirtualLinn();              // the Pads panel shows it instead of a Launchpad
    static void setVirtualLinn (bool);
    void setVirtualLinnActive (bool on);
    void virtualLinn (const gridtheory::linnstrument::InEvent&);   // message thread
    const gridtheory::linnstrument::LedFrame&    getLinnFrame() const   { return linnFrame; }
    const gridtheory::linnstrument::GridSurface& getLinnSurface() const { return linnSurface; }
    bool isLinnGridConnected() const { return linnOut != nullptr && linnInUfm; }
    void renderLinnForSnapshot() { refreshPadPalette(); updateLinnGrid(); }

private:
    struct PadEventV { int id = 0; bool pressed = false; float velocity = 0.0f; };
    void timerCallback() override;
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void handleLinnMidi (const juce::MidiMessage&);   // MIDI thread

    void housekeeping();
    void openLaunchpad (const juce::MidiDeviceInfo& out, gridtheory::launchpad::Model);
    void closeLaunchpad();
    void openLinn (const juce::MidiDeviceInfo& out, bool grid);
    void closeLinn();
    void releaseDevices();

    gridtheory::launchpad::Context buildContext();   // call under the state lock
    void refreshPadPalette();                         // message thread, outside the lock
    void apply (const gridtheory::launchpad::Command&);
    // Copy the Act's steps out, run fn on them unlocked, swap them back, with
    // an undo snapshot first (coalesced when tag is given). Like the editor's
    // transformAct. `gen` (optional) is stored with the result.
    void transformSteps (int act, const std::function<void (gridtheory::Act&)>& fn,
                         const char* coalesceTag, const gridtheory::GenSettings* gen = nullptr);
    void regenerate (int act, const gridtheory::GenSettings& g, const char* coalesceTag);
    // The pattern the generator locks protect during a fader sweep.
    std::unique_ptr<std::array<gridtheory::GridStep, 64>> genBase;
    gridtheory::GenSettings genBaseGen;
    int              genBaseAct  = -1;
    gridtheory::Mode genBaseMode = gridtheory::Mode::Poly;
    juce::uint64     genBaseKey  = 0, genBaseSig = 0;
    void startFrom (int act, gridtheory::launchpad::StartKind);
    int  chordSourceFor (int act) const;   // chord track, else the first Poly Act with notes; -1 = none
    void updateLaunchpad();
    void updateLinn();
    void updateLinnGrid();
    void sendLinn (const std::vector<gridtheory::linnstrument::Msg>&);
    void setupLinnGrid();   // row setup + model query + full LED refresh
    void sendRaw (const std::vector<uint8_t>& bytes);   // SysEx (F0..F7) or a 3-byte message
    static void openTransportPort();
    void toggleHostPlay();
    void applyBrightness();
    void letGoOfPads();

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
    std::string padText;                  // the name crossing the pads (PadText.h), empty = none
    double padTextStart = 0.0;
    // Shift held, for the KEYS fast path's velocity picker.
    std::atomic<bool> hwShiftDown { false };     // written on the MIDI thread
    bool virtualShiftDown = false;               // message thread
    std::atomic<bool> velocityPicker { true };   // mirrors Context::velocityPicker
    juce::Random                   rng;   // message thread: generator seeds, mutate, humanize
    gridtheory::launchpad::PadPalette padPalette;   // from the UI theme, each tick
    int screenAct = -1, screenRecCursor = -1, screenFocusStep = -1, screenFocusPitch = -1;

    // Virtual pads (message thread only).
    bool virtualActive = false;
    std::vector<PadEventV> virtualEvents;
    // What each pad has started, so its note-offs match even if the layout
    // moved while it was held.
    gridtheory::launchpad::HeldPads virtualSounding;
    auto sendLive (float velocity = 0.0f)
    {
        return [this, velocity] (int channel, int note, bool on) { liveNote (channel, note, on ? velocity : 0.0f, on); };
    }
    void liveNote (int channel, int note, float velocity, bool on);

    // MIDI thread -> message thread
    struct PadEvent { int id = 0; bool pressed = false; float velocity = 0.0f; };
    std::array<PadEvent, 256> padBuf {};
    juce::AbstractFifo        padFifo { 256 };

    // KEYS fast path, written on the message thread, read on the MIDI thread.
    std::atomic<bool> keysActive { false };
    std::atomic<int>  keysChannel { 1 };
    std::array<std::atomic<juce::uint64>, gridtheory::launchpad::kNumIds> keysNotes;   // packNotes
    std::atomic<bool> chordKeys { false };       // CHORDS: a chord takes over from the one held to be replaced
    gridtheory::launchpad::HeldPads keysSounding;   // MIDI thread only

    // LinnStrument
    std::unique_ptr<juce::MidiOutput> linnOut;
    juce::String linnName;
    gridtheory::linnstrument::NoteLights linnSent;
    bool linnForce = true;

    // LinnStrument grid surface (User Firmware Mode)
    std::unique_ptr<juce::MidiInput> linnIn;
    std::atomic<juce::MidiInput*> linnInPtr { nullptr };   // read on the MIDI thread
    bool linnGrid = false;        // the open connection is in grid mode
    bool linnInUfm = false;       // we believe the LinnStrument is in UFM
    bool linnUserLeft = false;    // the player left UFM on the device
    int  linnModel = 0;           // 128 / 200 as the firmware reported it, 0 = not reported
    int  linnRefreshCol = 0;
    gridtheory::linnstrument::GridSurface linnSurface;
    gridtheory::linnstrument::LedWriter   linnWriter;
    gridtheory::launchpad::Surface::Window lastLinnWindow;
    gridtheory::linnstrument::InputDecoder linnDecoder;           // MIDI thread only
    std::array<gridtheory::linnstrument::InEvent, 256> linnBuf {};
    juce::AbstractFifo linnFifo { 256 };
    // KEYS fast path: written on the message thread, read on the MIDI thread.
    static constexpr int kLinnCells = gridtheory::linnstrument::kRows * gridtheory::linnstrument::kMaxCols;
    std::atomic<bool> linnKeysLive { false };
    std::atomic<int>  linnKeysChannel { 1 };
    std::array<std::atomic<int>, kLinnCells> linnKeysPitch;
    // MIDI thread only: switch-column rows held (bit = row), and the note
    // each cell started, so its release matches.
    std::atomic<int> linnSwitchMask { 0 };
    std::array<int, kLinnCells> linnSounding;
    // Starts and ends the KEYS notes of one event; `sounding` belongs to
    // whichever side (device or screen) the event came from.
    void playLinn (const gridtheory::linnstrument::InEvent&, bool live, std::array<int, kLinnCells>& sounding);
    void endLinn (int& sounding);
    // On the screen (message thread only).
    bool virtualLinnActive = false;
    int  virtualLinnSwitches = 0;
    std::vector<gridtheory::linnstrument::InEvent> virtualLinnEvents;
    std::array<int, kLinnCells> virtualLinnSounding;
    gridtheory::linnstrument::LedFrame linnFrame {};

    int tick = 0;
    std::vector<gridtheory::launchpad::Command> cmds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ControllerHub)
};
