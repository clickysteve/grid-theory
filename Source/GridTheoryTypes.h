// GridTheoryTypes.h
//
// Core data model for Grid Theory. Mirrors the hierarchy in DESIGN.md:
//     Song > Block > Act > Grid
// Five global modes (Mono / Poly / Drum / Arp / Chord).
// Three nested sequencer layers (Song, Block, Act) share grammar:
// empty-cell carry-forward, per-cell trig conditions, probability, p-locks.
//
// This file declares pure data types. Runtime state (playhead positions,
// counters) lives inside Act and Block structs as trailing fields; they are
// mutated during playback but not serialised to presets/session state.

#pragma once

// Only juce_core types are used here (juce::String, juce::jlimit). Including
// juce_core directly instead of the plugin's generated JuceHeader.h keeps the
// unit-test target buildable — tests link only juce_core.
#include <juce_core/juce_core.h>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

// State-lock type aliases — visible to everything that includes this header
// (UI components, context menus, sequencer, processor). A spinlock gives the
// audio thread non-blocking access to project state while the UI performs
// short, guarded mutations.
using StateLockType   = juce::SpinLock;
using ScopedStateLock = juce::SpinLock::ScopedLockType;

namespace gridtheory
{

// ---------------------------------------------------------------------------
// Mode
// ---------------------------------------------------------------------------

enum class Mode
{
    Mono,
    Poly,
    Drum,
    Arp,
    Chord
};

// ---------------------------------------------------------------------------
// Transport mode (shared: Song, Block, Act)
// ---------------------------------------------------------------------------

enum class TransportMode
{
    Forward,
    Reverse,
    PingPong,
    Random,           // a shuffle: every step once per pass
    Drunk,            // these four: see Motion.h
    PendulumEnds,
    RandomPages,
    RandomFree
};

// "Every N passes, do something to part of the pattern" (Motion.h).
enum class PassAction { Backwards, Stutter, Shuffle, Silence, DoubleHits, OctaveUp, OctaveDown, FifthUp };
enum class PassWhere  { All, Half, Quarter, Eighth };      // the last part of the pass
struct PassRule
{
    int        every  = 0;                // 0 = off
    PassAction action = PassAction::Backwards;
    PassWhere  where  = PassWhere::Quarter;
    bool operator== (const PassRule& o) const { return every == o.every && action == o.action && where == o.where; }
};
constexpr int kNumPassRules = 3;

// How an Act develops while it plays. Nothing here changes the notes: at the
// defaults, and again after going back to them, the Act plays as written.
struct ActMotion
{
    float        drift     = 0.0f;        // 0..1, wandering from what was written
    juce::uint32 driftSeed = 1;
    float        density   = 0.0f;        // -1..0 thins, 0..1 fills
    int          turn      = 0;           // steps later (+) or earlier (-) every pass
    bool         pathOn    = false;
    std::array<juce::int8, 64> path = [] { std::array<juce::int8, 64> a {}; a.fill (-1); return a; }();
    std::array<PassRule, kNumPassRules> rules {};
    bool operator== (const ActMotion& o) const
    {
        return drift == o.drift && driftSeed == o.driftSeed && density == o.density && turn == o.turn
            && pathOn == o.pathOn && path == o.path && rules == o.rules;
    }
};

// ---------------------------------------------------------------------------
// Trig condition
// ---------------------------------------------------------------------------

enum class TrigConditionType
{
    None,     // always fires
    Ratio,    // N:M fires on the Nth of every M plays (2:2 = every second time)
    Percent,  // fires with probability p%
    Prev,     // fires if previous play of this step fired
    NotPrev,  // fires if previous play of this step did not fire
    Once,     // fires exactly once per transport session
    // Appended (values are serialised as ints, so order is fixed):
    Fill,     // fires only while Fill is engaged (FILL button / "fill" param)
    NotFill,  // fires only while Fill is NOT engaged
    First,    // fires only on the first pass of the current section
    NotFirst, // fires on every pass except the first
    Recurrence, // fires on the passes ticked in an 8-bit mask over a 1..8 pass cycle
    // What else just played: ratioN = the note to listen for (-1 = any),
    // ratioM = how many steps back to listen (1 = the step before).
    Played,
    NotPlayed
};

// Recurrence reuses the Ratio fields so GridStep does not grow (a Project is
// ~538 KB and every undo snapshot copies it): ratioM = cycle length (1..8),
// ratioN = bitmask, bit i = pass i+1 of the cycle fires.
constexpr int kRecurrenceMaxLength = 8;

struct TrigCondition
{
    TrigConditionType type = TrigConditionType::None;
    int   ratioN  = 1;        // when type == Ratio (Recurrence: pass bitmask)
    int   ratioM  = 1;        //                    (Recurrence: cycle length)
    float percent = 100.0f;   // when type == Percent (0-100)
};

// ---------------------------------------------------------------------------
// Note (one note event — interpretation depends on Act mode)
//
//   Mono/Poly: pitch is MIDI note number
//   Drum:      pitch is the LANE'S MIDI NOTE, not the lane index. A note is
//              drawn on the row whose DrumLane::midiNote matches it exactly,
//              so a pitch that matches no lane is invisible in the grid but
//              still played. (This comment used to say "lane index" — it was
//              wrong; paint, hit-test, the sequencer and MIDI export have
//              always agreed on the MIDI note.)
//   Arp:       pitch is note-index into the held chord
//   Chord:     pitch is scale-degree (1..7 diatonic, higher for extended)
// ---------------------------------------------------------------------------

struct Note
{
    int   pitch       = 60;     // meaning varies by mode (see above)
    float velocity    = 0.8f;   // 0.0 to 1.0
    float gate        = 0.5f;   // fraction of a single step's duration (gate tail)
    bool  slide       = false;  // Mono mode only — legato/portamento to next note
    bool  pinned      = false;  // generators and random tools leave it alone (applyGenLocks)
    // Drum mode only: this drum's own repeats, 0 = as many as the step
    // (GridStep::ratchetCount). Read it through noteRepeats(). Sits in padding.
    juce::int8 repeats = 0;

    // How many grid columns this note OCCUPIES. 1 = a single step, N = spans
    // N steps with no retrigger — note-on at the starting step, note-off
    // after (lengthSteps * stepSamples * gate). Drawn as one wide rectangle.
    int   lengthSteps = 1;

    // Per-note probability (0..1). Rolled once each time the note would fire.
    // 1.0 = always fires (default). Lets a single step have a 100% kick AND
    // a 30% snare flam — the per-step Percent trig was column-wide which
    // didn't fit Poly/Drum where a step is multiple independent notes.
    float probability = 1.0f;

    // Chord-mode per-note overrides. -1 / sentinel = use the Act-level
    // ChordSettings.voicing / rootOctave. Lets a progression mix triads,
    // 7ths, sus chords, octave hops without forcing the whole Act to one
    // voicing.
    int   chordVoicingOverride = -1;   // -1 = inherit; else cast<ChordVoicing>
    int   chordOctaveOverride  = -99;  // -99 = inherit; else absolute octave 1..7
};

// ---------------------------------------------------------------------------
// P-lock (per-cell parameter override at any sequencer layer)
// ---------------------------------------------------------------------------

struct PLock
{
    juce::String paramID;       // matches a plugin parameter ID
    float        value = 0.0f;
};

// ---------------------------------------------------------------------------
// LFO
// ---------------------------------------------------------------------------

enum class LFOShape
{
    Sine,
    Triangle,
    Saw,
    Square,
    SampleHold,
    AHDEnvelope,
    VelocityFollower,
    Drawn             // appended (serialised as an int): LFOConfig::drawn, 16 points
};

// A hand-drawn LFO cycle: this many points, evenly spaced across one cycle.
constexpr int kLfoDrawPoints = 16;

struct LFOConfig
{
    LFOShape shape           = LFOShape::Sine;
    bool     synced          = true;
    float    rateHz          = 1.0f;      // when !synced
    int      rateDivision    = 16;        // when synced (1/16 etc.)
    float    depth           = 0.0f;      // bipolar -1..1
    bool     resetOnSwitch   = true;      // reset phase when Act becomes active
    int      crossModTarget  = -1;        // other LFO slot index (0..3) or -1
    float    crossModAmount  = 0.0f;      // bipolar -1..1
    int      crossModParam   = 0;         // 0 = modulate target's rate, 1 = its depth

    // Destinations — can target internal param, MIDI CC, or both
    juce::String internalTargetParamID;   // empty = no internal target (see lfo_target)
    int          midiCCNumber   = -1;     // -1 = no CC output, else 0..127
    int          midiCCChannel  = 1;      // 1..16

    // Drawn shape: one value per point (-1..1), drawn in the MOD panel or on
    // a Launchpad. Stepped by default (each point holds for 1/16 of the
    // cycle); smooth glides linearly to the next point, wrapping round.
    std::array<float, kLfoDrawPoints> drawn {};
    bool         drawnSmooth    = false;
};

// Value of a drawn cycle at phase 0..1 (bipolar, before depth).
inline float drawnLfoValue (const LFOConfig& cfg, double phase01)
{
    phase01 -= std::floor (phase01);
    const double pos = phase01 * kLfoDrawPoints;
    const int    i   = juce::jlimit (0, kLfoDrawPoints - 1, (int) pos);
    const float  a   = juce::jlimit (-1.0f, 1.0f, cfg.drawn[(size_t) i]);
    if (! cfg.drawnSmooth) return a;
    const float  b   = juce::jlimit (-1.0f, 1.0f, cfg.drawn[(size_t) ((i + 1) % kLfoDrawPoints)]);
    return a + (b - a) * (float) (pos - i);
}

inline bool drawnLfoIsEmpty (const LFOConfig& cfg)
{
    for (auto v : cfg.drawn) if (std::abs (v) > 1.0e-4f) return false;
    return true;
}

// Well-known internal LFO destination IDs. The Sequencer consumes these at
// step-fire time: velocity and gate are additive bipolar offsets on the final
// 0..1 values; probability biases each note's per-note probability roll.
namespace lfo_target
{
    constexpr const char* velocity    = "velocity";
    constexpr const char* gate        = "gate";
    constexpr const char* probability = "probability";
    constexpr const char* pitch       = "pitch";       // up to 7 scale steps either way
    constexpr const char* ratchet     = "ratchet";     // up to 7 repeats more or fewer
    constexpr const char* strum       = "strum";       // up to a step, up or down
}

// ---------------------------------------------------------------------------
// Velocity curve + scale
// ---------------------------------------------------------------------------

enum class VelocityCurve
{
    Linear,
    Soft,
    Hard,
    AccentOdd,
    AccentEven,
    AccentDownbeat
};

enum class Scale
{
    Chromatic,
    Major,
    NaturalMinor,
    HarmonicMinor,
    MelodicMinor,
    Dorian,
    Phrygian,
    Lydian,
    Mixolydian,
    Locrian,
    PentatonicMajor,
    PentatonicMinor,
    Blues
};

// ---------------------------------------------------------------------------
// Mode-specific Act settings
// ---------------------------------------------------------------------------

struct DrumLane
{
    int          midiNote        = 36;            // default kick (C1, GM)
    juce::String name            = "Lane";
    float        velocityScale   = 1.0f;
    int          channelOverride = -1;            // -1 = inherit Act channel
    bool         muted           = false;
    bool         soloed          = false;

    // Per-lane display colour (ARGB). 0 = fall back to the palette default.
    // Steve assigns: Kick=red, Snare=green, HH-C=orange, HH-O=yellow, Tom-L=dark
    // blue, Tom-R=purple, FX=pink, Clap=white.
    juce::uint32 colourARGB      = 0;

    // Polymeter: this lane's own loop length in steps. 0 = follow the Act's
    // length (the default, and the only behaviour before polymeter existed).
    // The effective length is clamped to the Act's length at play time, so
    // the Act length is always the longest lane and the stored value survives
    // the Act being shortened and lengthened again. See laneLength() in
    // SeqHelpers.h, which every reader (engine, export, grid) goes through.
    int          length          = 0;

    // Per-lane rate (polyrhythm): this lane advances rateNum steps for every
    // rateDen Act steps, so 2/1 runs twice as fast, 3/4 plays three steps in
    // the time of four. 1/1 is the default and the original behaviour. Each
    // side is clamped to 1..4 and the ratio reduced on read (laneRate() in
    // SeqHelpers.h), so 2/2 and 1/1 are the same clock.
    int          rateNum         = 1;
    int          rateDen         = 1;

    // Steps this lane moves later (+) or earlier (-) every time round.
    int          turn            = 0;

    // Per-lane swing: < 0 follows the Act's swing (Act::microTiming, the
    // default); 0..1 is this lane's own amount, so the hats can swing while
    // the kick stays straight. See laneSwing() in SeqHelpers.h.
    float        swing           = -1.0f;

    // Padlock: the generators (Beat, Breakery, Thin, Thicken, Mutate...)
    // leave this lane's hits exactly as they are.
    bool         genLocked       = false;

    // Runtime: this lane's mute flips on the next bar (not serialised).
    bool         muteQueued      = false;
};

struct DrumSettings
{
    std::vector<DrumLane> lanes;                  // 4..16; populated with GM drum map at init
};

// Arp v2 design: the grid in Arp mode looks like Poly (scale-degree rows).
// User places pitches in the grid — those notes become the "pool". Each
// active step fires one pool note, picked by `pattern`:
//   AsPlaced  — walk pool in PLACEMENT order (left-to-right grid scan).
//   Up        — sort pool ascending; advance one position per fire.
//   Down      — same, descending.
//   UpDown    — triangle wave through the sorted pool.
//   Random    — pick a pool note at random.
//   RandomWalk — random ±1 step from the previous pool index.
//   Pedal     — alternate between root (lowest pool note) and others.
//   Converge  — outside-in (lowest, highest, second-lowest, second-highest...).
//   Diverge   — inside-out (centre outwards).
// Live held-chord input is still tolerated and merged into the pool, but
// is no longer required to drive Arp mode.
enum class ArpPattern { AsPlaced, Up, Down, UpDown, Random, RandomWalk, Pedal, Converge, Diverge };

struct ArpSettings
{
    // Default to 2-octave range so a single placed pitch still produces an
    // audibly walking arp (root → root+12). Users can tighten back to 1 or
    // widen to 4 from the Arp config menu.
    int        octaveRange = 2;                   // 1..4

    // v2 pattern selector. Default is Up so a fresh Arp Act actually
    // arpeggiates the moment the user places a few notes.
    ArpPattern pattern     = ArpPattern::Up;

    // Arp's own rate, expressed in the same encoding as seqRateDivision:
    //   4 = 1/4, 6 = 1/4T, 8 = 1/8, 12 = 1/8T, 16 = 1/16, 24 = 1/16T,
    //   32 = 1/32, 48 = 1/32T.
    // The engine compares this against the active Act's step rate at fire
    // time: arp fires N pool-walks per step where
    //     N = max(1, round(rateDivision / act.seqRateDivision))
    // so a 1/4 grid with 1/16 arp produces 4 arp fires per step, and a
    // 1/16 grid with 1/16 arp produces one fire per step (no sub-stepping).
    // Default 16 (1/16) lines up with the default grid rate for a 1:1 feel.
    int rateDivision       = 16;

    // Keys that are in the arpeggio without standing on a step: one bit per
    // MIDI note. The notes on the grid are keys too (ArpHelpers.h).
    std::array<juce::uint64, 2> extraKeys { { 0, 0 } };
    bool hasExtraKey (int p) const { return p >= 0 && p < 128 && ((extraKeys[(size_t) (p >> 6)] >> (p & 63)) & 1u) != 0; }
    void setExtraKey (int p, bool on)
    {
        if (p < 0 || p > 127) return;
        const juce::uint64 bit = (juce::uint64) 1 << (p & 63);
        auto& w = extraKeys[(size_t) (p >> 6)];
        w = on ? (w | bit) : (w & ~bit);
    }
};

enum class ChordVoicing   { Triad, Seventh, Ninth, Eleventh, Thirteenth, Sus2, Sus4 };
enum class ChordInversion { Root, First, Second, Third };
enum class ChordSpread    { Close, Open, Drop2, Drop3 };

struct ChordSettings
{
    ChordVoicing  voicing              = ChordVoicing::Triad;
    ChordInversion inversion           = ChordInversion::Root;
    ChordSpread   spread               = ChordSpread::Close;
    bool          includeExtendedDegrees = false;

    // Octave for chord roots (4 = middle-octave). Applies per-Act; users
    // can shift the whole chord progression up/down without changing
    // their grid placements.
    int           rootOctave           = 4;             // 1..7
};

// ---------------------------------------------------------------------------
// Grid step (per-step data inside an Act)
//
// Fields apply in every mode. Interpretation of Note::pitch varies by mode.
// ---------------------------------------------------------------------------

struct GridStep
{
    std::vector<Note>  notes;                     // empty = step inactive
    int                ratchetCount = 1;          // 1, 2, 3, 4, 6, or 8
    TrigCondition      trig;

    // Shape of a ratcheted step's repeats (ActVoices.h: ratchetShapeAt).
    // int8 and placed here so they fill the padding before pLocks: a Project holds 6144 steps
    // and every undo snapshot copies them all.
    juce::int8         ratchetCurve = 0;          // -100 slows down .. 100 speeds up
    juce::int8         ratchetFade  = 0;          // -100 fades out .. 100 builds up
    juce::int8         ratchetPitch = 0;          // scale steps added per repeat, -7..7
    // How many steps the repeats are spread over: 1, or more after the Act's
    // steps were split (GridSplit.h), so a split ratchet keeps its timing.
    juce::int8         ratchetSpan  = 1;

    std::vector<PLock> pLocks;
    bool               muted      = false;
    bool               chordStab  = false;        // Arp mode: play all held notes on this step

    // Per-step timing nudge in fractions of a step (-0.5 .. 0.5, times the
    // Act's gridSplit). Applied on
    // top of the Act's swing at boundary time — the Humanize tool writes
    // small random nudges here so timing feel is baked, visible, and
    // undoable rather than re-rolled every pass.
    float              timingNudge = 0.0f;
};

// How often a note hits in its step, before locks and LFOs. Drums on one step
// can each repeat on their own; everything else repeats as a step.
inline int noteRepeats (Mode mode, const GridStep& step, const Note& n)
{
    return juce::jlimit (1, 8, mode == Mode::Drum && n.repeats > 0 ? (int) n.repeats : step.ratchetCount);
}

inline int mostRepeats (Mode mode, const GridStep& step)
{
    int most = step.notes.empty() || mode != Mode::Drum ? juce::jlimit (1, 8, step.ratchetCount) : 1;
    for (const auto& n : step.notes) most = juce::jmax (most, noteRepeats (mode, step, n));
    return most;
}

// Sets the repeats of one drum (pitch >= 0, Drum mode), or of the whole step.
inline void setRepeats (GridStep& step, int pitch, int count)
{
    count = juce::jlimit (1, 8, count);
    if (pitch >= 0)
        for (auto& n : step.notes) { if (n.pitch == pitch) n.repeats = (juce::int8) count; }
    else
    {
        step.ratchetCount = count;
        for (auto& n : step.notes) n.repeats = 0;
    }
    // A split step's repeats fill more than one column (GridSplit.h), a plain
    // hit does not.
    bool any = step.ratchetCount > 1;
    for (const auto& n : step.notes) any = any || n.repeats > 1;
    if (! any) step.ratchetSpan = 1;
}

// ---------------------------------------------------------------------------
// Act (one 16-step pattern in its chosen mode)
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Generator settings (GEN panel). Kept per Act so reopening the panel shows
// the knobs that made the pattern, and serialised with the session. The
// generators are deterministic: the same settings, seed and generation always
// write the same notes.
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// CC lanes: a value per step for one MIDI controller, sent on the Act's
// channel when the step plays (only when it differs from what the lane last
// sent; re-sent after an Act switch or a transport restart). Act-level, not
// part of the per-mode stash: a filter sweep survives a mode switch.
// ---------------------------------------------------------------------------

constexpr int kNumCcLanes = 4;

struct CcLane
{
    int cc = -1;                              // 0..127, -1 = lane not set up
    std::array<juce::int16, 64> values;       // 0..127, -1 = nothing on this step
    bool glide = false;                       // move smoothly to the next value

    CcLane() { values.fill (-1); }
    bool hasAny() const { for (auto v : values) if (v >= 0) return true; return false; }
};

// Default controller for a lane the user starts drawing in before choosing
// one: cutoff, resonance, mod wheel, expression.
inline int defaultCcForLane (int lane)
{
    static const int d[kNumCcLanes] = { 74, 71, 1, 11 };
    return d[juce::jlimit (0, kNumCcLanes - 1, lane)];
}

// ---------------------------------------------------------------------------
// Separate loops (Mono / Poly): the rhythm, the pitches and the velocities of
// an Act can each loop over their own length, so five pitches over a 16-step
// rhythm keep shifting against it. 0 = follow the Act. The notes on the grid
// stay as they are; see ActVoices.h for how a step is assembled.
// ---------------------------------------------------------------------------

struct ParamLoops
{
    int  rhythmLen = 0;        // steps: which steps play, their length, gate, trig...
    int  pitchLen  = 0;        // notes (or steps, see perStep)
    int  velLen    = 0;        // notes (or steps)
    // false: pitch and velocity move on once per NOTE of the rhythm.
    // true:  they move on every step, whether it plays or not.
    bool perStep   = false;

    bool operator== (const ParamLoops& o) const
    { return rhythmLen == o.rhythmLen && pitchLen == o.pitchLen && velLen == o.velLen && perStep == o.perStep; }
};

// ---------------------------------------------------------------------------
// Canon voices (Mono / Poly): extra playheads reading the same Act, each at
// its own speed, direction, delay and transposition (ActVoices.h).
// ---------------------------------------------------------------------------

constexpr int kNumCanonVoices = 3;

struct CanonVoice
{
    bool  on         = false;
    int   delaySteps = 4;      // enters this many Act steps after the lead, 0..64
    int   rateNum    = 1;      // like DrumLane: 1..4 / 1..4
    int   rateDen    = 1;
    bool  reverse    = false;
    bool  invert     = false;  // mirror intervals around the Act's first note
    int   transpose  = 0;      // scale steps, -21..21
    float level      = 0.8f;   // velocity scale
    int   channel    = 0;      // 0 = the Act's own channel

    bool operator== (const CanonVoice& o) const
    {
        return on == o.on && delaySteps == o.delaySteps && rateNum == o.rateNum && rateDen == o.rateDen
            && reverse == o.reverse && invert == o.invert && transpose == o.transpose
            && level == o.level && channel == o.channel;
    }
};

// How a Mono slide reaches the synth.
enum SlideStyle { kSlideBend = 0,     // overlap + a short pitch-bend sweep (small intervals)
                  kSlideLegato = 1 }; // overlap only: a 303 / mono synth does its own glide

enum GenRole { kRoleMelody = 0, kRoleBass = 1, kRoleChords = 2, kRoleAcid = 3, kRoleMuse = 4, kRoleShapes = 5 };
enum DrumEngine { kEngineBeat = 0, kEngineBreakery = 1, kEngineMap = 2, kEngineShapes = 3, kEngineCounters = 4 };

// SHAPES: a polygon in the circle that is one loop. Every corner is a hit.
struct GenShape
{
    juce::int8 sides = 0;      // corners, 0 = off
    juce::int8 turn  = 0;      // steps it is turned by
    juce::int8 lane  = 0;      // Drum: which lane it plays
};
constexpr int kNumGenShapes = 4, kMaxShapeSides = 12;

// COUNTERS: a drum plays, counts down, and plays again at zero. When it plays
// it can also do something to another counter.
enum class CounterRule { None = 0, Restart, Longer, Shorter, Random };
struct GenCounter
{
    juce::int8 count  = 0;     // steps between hits, 0 = off
    juce::int8 rule   = 0;     // CounterRule
    juce::int8 target = 0;     // the lane it acts on
};
constexpr int kNumGenCounters = 12, kMaxCounter = 16;

// MAP: the drum styles laid out on a square, and a fill amount per drum.
enum MapDrum { kMapKick = 0, kMapSnare, kMapHats, kMapOpen, kMapPerc, kNumMapDrums };

constexpr int kNumMusePositions = 40;      // OFF, ON, C1/2, C1, C2, C4, C8, C3, C6, B1..B31

enum MelodyShape { kShapeFree = 0, kShapeRise, kShapeFall, kShapeArch, kShapeDip, kNumMelodyShapes };

struct GenSettings
{
    juce::uint32 seed       = 1;
    int          generation = 0;     // Turing passes since the seed (NEXT)

    // Melody / bass (Mono + Poly): a Turing Machine style shift register.
    int   melRole      = 0;          // GenRole: melody, bass, chords (Poly), acid (Mono)
    int   melLength    = 8;          // register loop length, 2..16 steps
    float melChange    = 0.2f;       // 0 = locked loop .. 1 = new note every step
    float melDensity   = 0.65f;      // how many steps get a note
    int   melRange     = 2;          // octaves spanned, 1..3
    int   melOctave    = 4;          // lowest octave (pitchForRow base)
    float melSmooth    = 0.5f;       // 0 = leaps allowed .. 1 = stepwise
    int   melFollowAct = -1;         // Act whose chords to follow, -1 = none
    float melPhrase    = 0.5f;       // 0 = free-running .. 1 = motif, answer, cadence
    // At these values the line is what the settings above make it.
    float melLong      = 0.5f;       // note length: 0 = short .. 1 = held to the next note
    float melSync      = 0.0f;       // 0 = on the beat .. 1 = off it
    float melAccent    = 0.5f;       // 0 = all as loud .. 1 = strong accents
    float melRepeat    = 0.0f;       // how often a note is played again before moving on
    int   melShape     = 0;          // MelodyShape: where the line heads
    int   melNotes     = 8;          // how many different notes of the scale, 8 = all
    float bassMove     = 0.5f;       // bass: 0 = the root only .. 1 = walks about

    // Acid (Mono): density, range and octave are shared with the melody.
    float acidSlide    = 0.35f;      // how many notes slide into the next
    float acidAccent   = 0.35f;      // how many notes are accented
    float acidJump     = 0.3f;       // octave jumps
    float acidColour   = 0.4f;       // 0 = root and fifth .. 1 = the whole scale

    // Chords
    int   chordStyle   = 0;          // index into chordStyleName()
    int   chordColour  = 0;          // 0 triads (as before), 1 sevenths, 2 ninths, 3 sus
    int   chordCount   = 4;          // changes per Act: 2, 4 or 8

    // Locks: what a re-roll must leave alone (applied by applyGenLocks).
    bool  lockRhythm   = false;      // pitched roles: keep where the notes are
    bool  lockPitch    = false;      // pitched roles: keep the pitches, in order

    // Beat (Drum)
    int   drumStyle    = 0;          // index into the generator's style table
    float drumDensity  = 0.5f;
    float drumSync     = 0.5f;
    float drumGhosts   = 0.4f;
    float drumHats     = 0.5f;
    float drumFills    = 0.4f;

    // Drum engine: 0 = BEAT (above), 1 = BREAKERY (The Breakery's break
    // generator, Breakery.h). Each keeps its own knobs, so switching back
    // and forth loses nothing.
    int   drumEngine    = 0;
    int   brkRecipe     = 0;         // index into Breakery's recipe table
    float brkDensity    = 0.6f;      // Funk's defaults
    float brkComplexity = 0.45f;
    float brkSync       = 0.55f;
    float brkGhosts     = 0.65f;
    float brkVariation  = 0.45f;
    float brkFills      = 0.35f;
    float brkToms       = 0.35f;
    int   brkLayers     = 0x1F;      // BreakeryLayer bits: which drums it writes

    // The Muse: where the sliders A B C D W X Y Z stand (musePositionName).
    // These are the worked example in the Programming the Muse booklet.
    std::array<juce::int8, 8> muse { { 3, 12, 10, 15, 0, 9, 11, 14 } };
    bool  museRest = true;           // its lowest note is a silence

    std::array<GenShape, kNumGenShapes>     shapes   { { { 4, 0, 0 }, { 3, 0, 2 }, {}, {} } };
    std::array<GenCounter, kNumGenCounters> counters { { { 4, 0, 0 }, { 6, 1, 2 }, { 3, 0, 0 } } };

    float mapX = 0.5f, mapY = 0.5f;
    std::array<float, kNumMapDrums> mapFill { { 0.5f, 0.45f, 0.5f, 0.4f, 0.25f } };
    float mapVary = 0.15f;           // how much each bar differs
};

struct Act
{
    juce::String name    = "Act";
    Mode         mode    = Mode::Poly;

    // Voicing / key
    Scale scale             = Scale::Major;
    int   key               = 0;                  // 0 = C .. 11 = B
    int   octaveTranspose   = 0;

    // Dynamics and feel
    VelocityCurve velocityCurve   = VelocityCurve::Linear;
    float         velocityJitter  = 0.0f;         // 0..1 humanisation
    float         defaultGate     = 0.5f;
    float         microTiming     = 0.0f;         // 0..1 timing humanisation

    // Timing
    int           seqRateDivision = 16;           // 16 = 1/16, 8 = 1/8, etc.
    TransportMode transportMode   = TransportMode::Forward;

    // Active step count — step indices 0..length-1 play, the rest are stored
    // but skipped at playback (and visually dimmed). Max 64.
    int           length          = 16;
    int           pageCount       = 1;            // 1..4, derived from length

    // Steps of this grid per step of the pattern as it was written: 1, or
    // 2 / 4 / 8 after "Split steps" (GridSplit.h). Swing, transport modes, accents
    // and locked chance keep counting the original steps.
    int           gridSplit       = 1;

    // Routing
    int           midiChannel     = 1;            // 1..16

    // Data
    //
    // steps[] is the currently-visible pattern. When the user switches modes,
    // we stash the current pattern into modeStash[oldMode] and load
    // modeStash[newMode] into steps[]. This means each Act keeps a separate
    // pattern per mode — flipping Poly -> Drum -> Poly preserves both
    // patterns. Slots are indexed by (int) Mode; 0..4 = Mono,Poly,Drum,Arp,Chord.
    // Up to 64 steps; paged UI shows one page of 16 at a time.
    std::array<GridStep, 64>              steps;
    std::array<std::array<GridStep, 64>, 5> modeStash { {} };
    std::array<LFOConfig, 4>              lfos;

    // Mode-specific
    ArpSettings   arp;
    ChordSettings chord;
    DrumSettings  drum;
    GenSettings   gen;
    std::array<CcLane, kNumCcLanes> ccLanes;
    // Follow the song-wide chord track (ChordTrack.h): 0 off, 1 transpose
    // in key, 2 snap to chord tones. Applied at playback, the notes stay put.
    int           chordFollow = 0;
    // Seeded chance (ChanceHash.h). chanceLoop 0 = free: every Chance / note
    // probability / velocity-jitter roll is fresh, as it always was. 1..16 =
    // locked: rolls are a hash of (chanceSeed, Act, step, note, pass mod
    // chanceLoop), so the variation repeats every chanceLoop passes. Act-level
    // (not in modeStash): it is a property of the Act, not of one mode's notes.
    juce::uint32  chanceSeed = 0;
    int           chanceLoop = 0;

    // Act-level (not in modeStash), used in Mono and Poly.
    ParamLoops    loops;
    std::array<CanonVoice, kNumCanonVoices> canon;
    int           slideStyle = kSlideBend;

    // Act-level (not in modeStash), used in every mode.
    ActMotion     motion;

    // Runtime (not serialised; see keepRuntime / clearRuntime)
    int   passBase  = 0;                          // passes played before the current anchor
    float driftLive = 0.0f;                       // host automation, added to motion.drift
    int   holdFrom  = 0;                          // loop these steps while a key is held
    int   holdLen   = 0;                          // 0 = not held
    bool  reverseLive = false;                    // backwards while an effect is held
    float fillLive  = 0.0f;                       // extra notes, added to motion.density
    int  playCount      = 0;                      // Block counter for this Act
    int  lastFiredStep  = -1;
};

// ---------------------------------------------------------------------------
// Block
// ---------------------------------------------------------------------------

// Sentinel values used for BlockCell::actIndex:
//   ≥ 0 : stamp the given Act (plays it)
//   -1  : empty — carry forward whatever Act is currently active
//   -2  : BLANK — explicit silence; output is suppressed for the cell's duration
constexpr int kBlockCellEmpty = -1;
constexpr int kBlockCellBlank = -2;

// What a Block cell leads to (BlockWalk.h).
constexpr int kFollowOn  = -1;                    // the next one
constexpr int kFollowAny = -2;                    // any other
struct CellFollow
{
    juce::int8 plays  = 1;                        // 1..16 times first
    juce::int8 then   = kFollowOn;                // kFollowOn, kFollowAny or a cell
    juce::int8 orElse = kFollowAny;               // where to go one time in `oneIn` instead
    juce::int8 oneIn  = 0;                        // 0 = never
};

struct BlockCell
{
    int                 actIndex         = kBlockCellEmpty;
    TrigCondition       trig;
    std::optional<bool> retriggerOverride;       // nullopt = use default (true)
    std::vector<PLock>  pLocks;                  // Block-level p-locks on Act params
    CellFollow          follow;
};

struct Block
{
    juce::String   name              = "Block";
    int            seqRateDivision   = 1;         // 1 = 1 bar, 2 = 1/2 bar, etc.
    TransportMode  transportMode     = TransportMode::Forward;
    int            length            = 1;         // active cell count = number of Acts in the sequence
    int            pageCount         = 1;         // 1..4

    std::array<BlockCell, 64> cells;              // 4 pages * 16 cells max

    bool           freeze            = false;     // automatable Block Freeze toggle

    // Runtime (not serialised)
    int  playCount      = 0;                      // Song counter for this Block
    int  lastFiredCell  = -1;
};

// ---------------------------------------------------------------------------
// Song
// ---------------------------------------------------------------------------

struct SongCell
{
    int                 blockIndex    = -1;      // -1 = empty (carry forward)
    int                 cycleCount    = 1;       // how many Block cycles before Song advances
    std::optional<int>  explicitBars;            // alternative to cycleCount
    TrigCondition       trig;
    std::vector<PLock>  pLocks;                  // Song-level p-locks on Block/Act params
};

struct Song
{
    TransportMode transportMode = TransportMode::Forward;
    int           length        = 16;
    int           pageCount     = 1;
    std::array<SongCell, 64> cells;

    // User-configurable loop region
    int loopStart = 0;
    int loopEnd   = 15;

    // Energy line (Perform.h): 0..100 a cell, 50 = as written.
    bool energyOn    = false;
    bool energySteps = false;                     // hold each cell's value instead of gliding
    std::array<juce::int8, 64> energy = [] { std::array<juce::int8, 64> a {}; a.fill (50); return a; }();

    // Runtime
    int  lastFiredCell = -1;
};

// ---------------------------------------------------------------------------
// Project (one per plugin instance)
// ---------------------------------------------------------------------------

// One end of the scene fader: what it adds to the pattern. Defaults add nothing.
struct Scene
{
    float density = 0.0f, chance = 1.0f, velocity = 1.0f, length = 1.0f, swing = 0.0f, drift = 0.0f;
    int   degrees = 0, octave = 0;
    int   lanesOff = 0;                           // drum lanes, a bit each
    bool operator== (const Scene& o) const
    {
        return density == o.density && chance == o.chance && velocity == o.velocity && length == o.length
            && swing == o.swing && drift == o.drift && degrees == o.degrees && octave == o.octave && lanesOff == o.lanesOff;
    }
};

struct Project
{
    std::array<Act,   16> acts;
    std::array<Block, 16> blocks;
    Song                  song;

    // Instance-level settings
    Mode  instanceMode     = Mode::Poly;          // Mono / Poly / Drum / Arp / Chord
    int   polyphonyCap     = 8;                   // Poly mode only
    bool  songModeEnabled  = false;               // hides/shows the Song panel in the editor

    // When false, the Block sequencer is bypassed and only the user's
    // currently-edited Act loops in isolation. Lets the user audition /
    // edit a single Act without the Block driving Act switches. Default
    // OFF — most users start by writing one Act at a time, and turning
    // SEQ ON is the explicit move when they're ready to chain blocks.
    bool  blockSequencerEnabled = false;

    // What a host cycle (Logic's loop) does to trig history when it wraps.
    // false (default): counting carries on across passes, so 2:2 in a one-bar
    // cycle plays every other time round. true: every pass starts fresh, so
    // ratios, PRE, 1ST and ONCE count from the loop start each time (and a
    // condition longer than the cycle never comes round). Positions restart
    // either way.
    bool  loopRestartsTrigs     = false;
    // Song-wide chord track: the Poly Act whose chords other Acts follow
    // (Act::chordFollow), -1 = none. Runs against the host timeline.
    int   chordTrackAct         = -1;

    std::array<Scene, 2> scenes;                  // A and B

    // When an Act you pick starts, with SEQ off and the transport running.
    enum class Launch { Now, Beat, Bar, PatternEnd };
    Launch launch         = Launch::Now;
    bool   launchCarryOn  = false;                // go on from the same step instead of step 1

    juce::String instrument;                      // name of its profile (InstrumentProfiles.h), empty = none
    // UI-only — collapses the Block region in the editor. Doesn't affect
    // the sequencer; just hides the strip so the Act grid takes its room.
    bool  blockRegionVisible    = true;

    // MIDI input filter for the Arp held-chord absorption. 0 = omni (any
    // channel), 1..16 = specific channel.
    int   arpInputChannel  = 0;

    // What notes arriving at the plugin (a region on its own track, or a
    // keyboard) do. Controllers, bend, aftertouch and program changes always
    // pass through to the instrument. An Arp Act takes its chord from the
    // notes whatever this says, except in ChooseAct and Step.
    // Appended only: serialised as an int.
    enum class NoteInput
    {
        Ignore,          // swallowed (the original behaviour)
        PlayThrough,     // passed on to the instrument beside the pattern
        Transpose,       // by semitones, MIDI note 60 = as written
        TransposeInKey,  // by scale steps, the Act's key note nearest 60 = as written
        ChooseAct,       // notes 36..51 start Acts A..P
        Restart,         // every key starts the pattern again
        Step             // every key plays the next step that has notes
    };
    NoteInput noteInput = NoteInput::Ignore;

    // MIDI-learn target: when learnNextCC is true, the next incoming CC on
    // any channel is captured and stored as the "switch to Act" controller.
    // Value 0..127 is scaled to 0..(acts.size()-1).
    bool  learnNextCC      = false;
    int   ccForActSelect   = -1;                  // -1 = unassigned
    int   ccChannelForActSelect = 0;              // 0 = omni

    // Set to true once the user has interacted with the plugin at least once.
    // Drives the first-run onboarding hint overlay.
    bool  hasInteracted    = false;

    // ---- UI preferences (persisted per instance) ----
    // Global UI scale — the editor scales ALL content (fonts included) by
    // this factor via a transform on its content holder. 1.0 .. 1.5.
    float uiScale = 1.0f;
    // Vertical zoom for pitched grids (Mono/Poly/Arp): how many scale rows
    // are visible at once. Fewer rows = taller cells. 8 .. 21.
    int   pitchedVisibleRows = 15;      // two octaves
    // Which view of the sequence is open (SeqView), and what dragging a note
    // up or down changes (DragValue) in Mono / Poly and in Drum / Arp.
    int   seqView     = 0;
    int   dragPitched = 0;
    int   dragDrum    = 1;

    // ---- Chord assist (Poly mode) ----
    // When on, a left-click in Poly stamps a diatonic chord — thirds stacked
    // in the Act's scale from the clicked row — as REAL, individually
    // editable notes. WYSIWYG replacement for the old Chord-mode grid.
    bool chordAssistOn        = false;
    int  chordAssistVoicing   = 0;   // 0 triad, 1 seventh, 2 ninth, 3 sus2, 4 sus4
    int  chordAssistInversion = 0;   // 0 root, 1 first, 2 second

    enum class ClockSource { HostSync, Internal, MidiSlave };
    ClockSource clockSource   = ClockSource::HostSync;
    float       internalBPM   = 120.0f;
};

} // namespace gridtheory
