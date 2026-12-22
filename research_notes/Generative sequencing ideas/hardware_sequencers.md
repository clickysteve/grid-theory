# Hardware sequencers and grooveboxes: generative and performance features to mine for Grid Theory

Scope note: Grid Theory already has a Turing Machine melody generator, chord progressions, drum styles with syncopation scoring, a breakbeat engine (Breakery), Euclidean, Mutate/Evolve, Humanize, Thin/Thicken, KEEP/REVERT variation history, Elektron-style trig conditions (Fill / First / Ratio / PRE), per-step probability, ratchet, nudge and slide, p-locks, polymeter with per-lane rate and swing, 4 LFOs per Act, CC lanes and a chord track. Its generators are OFFLINE: Dice/Next write notes into the grid. These notes look for what is different: generation at play time, macro controls, transformations, and how hardware makes generative control tactile.

Each "Inferences" bullet that starts with **GT idea:** is a design suggestion for Grid Theory. It is my synthesis, not a vendor claim. "Documented" means a vendor manual or guide says it; "review" means a press review; "forum" means a user report.

---

## Q1. Torso T-1: what does a knob-per-dimension algorithmic sequencer do, parameter by parameter?

### Takeaway
The T-1 treats each track as a Euclidean rhythm (Steps / Pulses / Rotate) with every other musical dimension (repeats, repeat pace, timing, accent groove, voicing, phrase contour, random) on its own dedicated knob. Its two big ideas for Grid Theory are **Cycles** (alternate parameter sets that apply on successive loops of a track) and **per-parameter Random sequences** (each parameter gets its own 16-step random modulation loop). Hardware makes it tactile through a hold-to-preview, release-to-revert **Temp** button.

### Cited Findings
- **Core rhythm.** The Steps knob sets the cycle length, Pulses places the notes, and Rotate offsets the cycle's start. Holding the knob while turning shows the pulses, which the reviewer calls "an ideal visualisation of how Euclidean rhythms work." — [MusicRadar review](https://www.musicradar.com/reviews/torso-electronics-t-1-algorithmic-sequencer)
- **Repeats.** Sets the "number of note repeats added after each pulse." Its secondary function "applies velocity ramp for repeats." — [manuals.online T-1 quick reference](https://manuals.online/torso-electronics/recording-equipment/t-1/user-manual/11d0p)
- **Pace.** "Adjusts time interval of the note repeats." Its secondary function "adjusts repeat acceleration / deceleration in a 'bouncing ball' style effect." — [manuals.online T-1](https://manuals.online/torso-electronics/recording-equipment/t-1/user-manual/11d0p)
- **Offset / Timing.** "Asymmetrical stretch across the beat grid", with a secondary "+/- track 'delay' offset". OS 2.0 wording calls the primary "Microtiming asymmetrical stretch". The descriptions differ between manual versions. — [manuals.online T-1](https://manuals.online/torso-electronics/recording-equipment/t-1/user-manual/tr76)
- **Phrase.** "Modulates pitch of notes using the LFO or cadence shapes"; the secondary function selects the shape. — [manuals.online T-1](https://manuals.online/torso-electronics/recording-equipment/t-1/user-manual/11d0p)
- **Accent.** Adds an amount of velocity variation; the secondary function "selects the velocity groove character." — [manuals.online T-1](https://manuals.online/torso-electronics/recording-equipment/t-1/user-manual/11d0p)
- **Voicing.** "Adjusts the pitch order of inserted notes, similar to an arpeggiator". A review says it can invert chords and melody lines. — [manuals.online T-1](https://manuals.online/torso-electronics/recording-equipment/t-1/user-manual/11d0p); [Perfect Circuit](https://www.perfectcircuit.com/signal/torso-t-1)
- **Melody.** Notes lock to musical scales, and melodies come from "modulating the pitch with different melody phrases and looping random sequences." — [Reverb manufacturer description](https://reverb.com/item/69141279-torso-t1-algorithmic-sequencer-white)
- **Random.** "Add random modulation to every parameter of each track. The randomness can be locked into loops." You hold Random and turn a parameter knob to randomise it, and turn Random itself for the amount. — [Reverb manufacturer description](https://reverb.com/item/69141279-torso-t1-algorithmic-sequencer-white); [manuals.online](https://manuals.online/torso-electronics/recording-equipment/t-1/user-manual/11d0p)
- **Random mechanism.** The manual says Random "modulates and changes the behaviour of various parameters over a 16 step modulation sequence," and each parameter runs its own sequence. It applies to the primary (white-labelled) parameters. — [T-1 manual p.143 via manualsdir](https://www.manualsdir.com/manuals/856318/torso-electronics-t-1-16-track-algorithmic-desktop-sequencer.html?page=143)
- **Cycles.** "Groups combinations of parameter settings that are applied on each loop of the track sequence." There are 16 cycles, 4 per track by default. "Think of a cycle as a parameter automation lane." You assign a change to one cycle in edit mode; a change made outside edit mode applies to all cycles. — [T-1 manual p.143](https://www.manualsdir.com/manuals/856318/torso-electronics-t-1-16-track-algorithmic-desktop-sequencer.html?page=143)
- **Cycles chain.** "Up to 16 Euclidean cycles can be chained and will play one after the other." — [MusicRadar](https://www.musicradar.com/reviews/torso-electronics-t-1-algorithmic-sequencer)
- **Temp button.** Hold it while moving knobs for temporary changes that "are then undone once you release the button"; the reviewer calls it "very neat for live performance." — [MusicRadar](https://www.musicradar.com/reviews/torso-electronics-t-1-algorithmic-sequencer)
- **OS 2.0** added per-step editing (parameter locks), FX tracks, and real-time MIDI FX processing of incoming notes (arpeggiators, MIDI looping). — [Synth Anatomy](https://synthanatomy.com/2022/12/torso-electronics-t-1-2-0-new-firmware-update-brings-per-step-algorithmic-editing.html)
- **Manual table of contents** (230 pp.) lists Groove Templates, Micro-Timing, Note Delay, Probability, Note Repeat Time / Offset Velocity / Pace / Stop, Voicing / Phrase / Range / Performance Buttons, Random Selectable Parameters, and "FX Track as a MIDI Effect Processor". — [manualsdir T-1 manual](https://www.manualsdir.com/manuals/856318/torso-electronics-t-1-16-track-algorithmic-desktop-sequencer.html)
- **Reception.** Praise: "Intuitive design, great hands-on feel", "a highly creative instrument". Criticism: no MIDI-controller functionality, and the price. — [MusicRadar](https://www.musicradar.com/reviews/torso-electronics-t-1-algorithmic-sequencer). Forum: Cycles is "massive" after 2.0, though one user reports freezes while editing cycles. — [Elektronauts thread](https://www.elektronauts.com/t/torso-t1-algorithmic-sequencer/115770/1192)

### Inferences
- The T-1 makes every musical dimension a single continuous knob that re-renders the pattern in real time. Grid Theory's GEN panel already re-renders when a knob is tweaked (`GenAction::Tweak`), but only through destructive writes.
- **GT idea — Note Repeats with Pace + Accel:** Grid Theory's ratchet only divides a step evenly. Add a "repeat" mode: N repeats after the note, a repeat interval that may be longer than a step, a bouncing-ball acceleration curve, and a velocity ramp. It is a superset of ratchet and could be a per-step p-lock or an Act-level knob.
- **GT idea — Cycles:** let an Act (or a drum lane) hold 2-4 alternate p-lock sets that apply on successive passes (pass 1 = A, 2 = B, ...). This generalises trig conditions from "fire or not" to "which values". It fits alongside `lanePlayCount`.
- **GT idea — Per-parameter random loops:** "Random: Velocity 30%, Gate 10%, Pitch 0%", each a 16-step seeded random sequence that loops, with a "lock" toggle (loop the same 16 values) versus "free" (re-roll each pass). It is a Turing-Machine-style register on any parameter, applied live and non-destructively.
- **GT idea — Temp / hold-to-preview:** hold a key (or a Launchpad Shift pad); every knob and GEN move is provisional and reverts on release. Implement it as a snapshot taken on press and swapped back on release (reuse `swapProjectsViaHeap`), with "latch" committing the changes.
- **GT idea — Phrase contours:** apply a cadence or LFO shape to pitch across the Act, scale-quantised. This is distinct from Grid Theory's LFOs, which modulate velocity, gate and probability, not pitch.

### Gaps
- The exact list of T-1 accent "groove characters", phrase/cadence shapes and voicing orders could not be retrieved; the manual pages were not readable via fetch.
- I could not confirm how T-1 Random's "lock into loops" is toggled.

---

## Q2. Conditional and probabilistic step logic beyond Elektron trig conditions (Elektron, OP-Z / OP-XY, Deluge, Polyend Play, Dirtywave M8)

### Takeaway
Elektron gives each step separate Probability, Fill and Condition slots that stack. Teenage Engineering's "step components" go further: a step can carry per-step behaviours (pulse/hold without advancing, ramp up or down the scale, random note, jump the playhead, bend shapes), and separate "spark" counters gate the note, the component or the p-lock independently. Polyend pairs Chance with an **Action** (humanize, random sample start, random note, random repeat). The M8's CHA puts chance on individual FX commands and table rows. Grid Theory's conditions only decide fire or don't; the hardware frontier is **conditional behaviours and conditional locks**.

### Cited Findings
- **Elektron Digitakt II:** each step has separate Probability, Fill and Condition slots, "a first for Elektron sequencers", so a snare can play "only during Fill, on every second bar, 70% of the time." Conditional Locks can produce different sequences in Fill mode. The reviewer's criticism: conditions are still trigger-or-not, and he wants generative operations such as random or set pitch changes and retriggers. — [Sound On Sound Digitakt II review](https://www.soundonsound.com/reviews/elektron-digitakt-ii)
- **Digitakt II Euclidean mode:** two separate layers can be phase-adjusted and combined in different ways, and the result can be written to the track. — [SOS](https://www.soundonsound.com/reviews/elektron-digitakt-ii). Forum: the combining operator is a boolean (OR, XOR, AND, SUB), where SUB plays PL1 wherever PL2 has no hit. That thread is not clearly about DT2. — [Elektronauts](https://www.elektronauts.com/t/euclidean-mode-rhythms/51170)
- **Digitakt II OS 1.10:** lock a parameter on all active trigs on a page or track by holding a trig and then [PAGE] or [TRK]. Fixes include Euclidean conversions writing incorrect locks. — [Elektronauts OS 1.10 thread](https://www.elektronauts.com/t/digitakt-ii-digitone-ii-os-1-10/230650/1)
- **OP-XY step components (14):** Pulse (repeat the step 1-9 times without advancing), Hold (hold for 1-9 steps without advancing), Multiply (divide into 1-8 trigs), Velocity, Ramp Up / Ramp Down (step up or down the scale each time the step triggers; 2-6 steps over 1 or 3 octaves), Random (random note in scale within that range), Portamento, Bend (10 shapes, e.g. spring out/in, bump), Tonality (ignore chord progression, transpose only, octave/fifth/third up, chromatic, quantize 33/66/100%), Jump (to step 1/5/9/13, forward, back, stay, align, random), Skip parameter lock / Skip step component / Skip trigger (every 1-9 repetitions, or random). A step can combine several components. — [teenage.engineering OP-XY guide](https://teenage.engineering/guides/op-xy/step-components)
- **OP-Z step components** include Pulse, Pulse Hold, Multiply, Velocity, Ramp up/down/random, Portamento, Sweep (filter / synth / pan, short and long), Tonality, Jump (incl. "align to global track", "gate step"), and three Sparks (parameter, component and trigger spark) with settings 1, 1-2 ... 1-8, random and reset counter. — [teenage.engineering OP-Z guide](https://teenage.engineering/guides/op-z/step-components)
- **OP-Z sparks:** trigger spark controls when a step triggers, component spark when a step component triggers, and parameter spark when a p-lock triggers. — [MatrixSynth](https://www.matrixsynth.com/2019/08/op-z-track-from-scratch-spark-components.html?m=0)
- **Deluge:** official firmware 1.4.0 added note probability and iteration dependence ("play on the 3rd of every 4 track iterations"). The community firmware lets probability, iteration (iterance) and FILL / NOT FILL stack on one note. Hold a note and turn the select encoder left for probability, right for iterance. — [Deluge community docs](https://mgabor3141.github.io/DelugeFirmware/features/note_noterow_editor); [Synthstrom forum](https://forums.synthstrom.com/discussion/comment/23501)
- **Polyend Play Chance/Action:** a Chance percentage paired with an Action that fires when the step triggers: Humanize (micro-timing), Random Sample Start / End, Rnd Sample (from a folder), Random Note (scale-filtered; it shifts by an octave), Random Repeat, Play Step. Play/Skip ratios (Play 3 | Skip 1) control repetition across bars. Example: on bar 8 of a 64-step hat, Skip 1 | Play 1 + Random Repeat gives a "different fill" each pass. — [Polyend blog](https://polyend.com/whats-up/polyend-play-10-ways-to-get-creative-using-chance-action/)
- **Polyend Play Randomize vs Chance:** Randomize prints random settings into steps and resets the amount to zero, so later randomisation builds on the altered state. Chance runs generative processes as the pattern plays. — [SOS Polyend Play](https://www.soundonsound.com/reviews/polyend-play?amp). Users complain that only one Chance setting can be active per step. — [Polyend Backstage forum](https://backstage.polyend.com/t/ability-to-combine-multiple-chance-options/2875)
- **Dirtywave M8:** a table is "a parallel sequencer running at tick speed", one per instrument, started on every note. Each column has its own TIC rate: TIC00 = advance once per note, TICFF = 200 Hz; TICFE/FD/FC turn the table into a note, velocity or octave map. HOP with a nonzero first digit loops only that many times. CHA makes starting an aux table probabilistic in a phrase, and makes individual rows or FX probabilistic inside a table. — [M8 Companion, "Working with tables"](https://cs.uwaterloo.ca/~plragde/flaneries/TM8C/Working_with_tables.html)
- **M8 sequencer FX** (firmware v3+) include CHA, RND, RNL and TBL among others. — [m8-file-parser source](https://docs.rs/m8-file-parser/0.6.1/src/m8_file_parser/fx.rs.html)

### Inferences
- The richest pattern is **separating "if" from "what"**: OP-Z/OP-XY separate counters for note, component and lock; Elektron conditional locks; Polyend Chance + Action. Grid Theory has the "if" half fully (trig conditions) but has no conditional "what".
- **GT idea — Conditional p-locks:** let any p-lock carry its own trig condition or probability (e.g. velocity 127 only on 4:4, or pitch +12 only on FILL). The storage could be a condition byte per lock layer.
- **GT idea — Step behaviours ("components"):** a per-step behaviour slot with Ramp Up/Down (the note climbs the scale on each visit, wrapping after N), Random-in-scale (re-rolled live), Hold N (repeat without advancing, which shifts the whole line later), Jump (playhead to step X; with a condition this gives live structural variation), and Bend shape (pitch-bend MIDI). These are live, not baked, so each pass differs. MIDI export would render them for pass 1, or for N passes.
- **GT idea — Chance + Action pairs:** in place of bare probability, "at P%, do X": nudge randomly, random note in scale, random octave, random repeat/ratchet, swap to lane Y (drum), velocity drop. This is a natural extension of `TrigConditionType`.
- **GT idea — Per-step tick tables (M8-style):** a step can launch a micro-sequence (e.g. 4 sub-ticks of pitch offset / velocity / CC) running at its own rate, giving trills, grace notes and 303-style ornaments without new steps.
- **GT idea — Euclidean boolean layering:** two Euclidean generators per lane combined with OR / AND / XOR / SUB, each with its own rotation. This is cheap to add to `applyEuclideanLane` and gives non-Euclidean but structured rhythms.

### Gaps
- No official text on exact Elektron PRE / NEI / LST semantics was retrieved. The Digitakt II manual PDF downloaded but could not be text-extracted on this machine (no poppler). Grid Theory already implements PRE / First / Fill, so this matters little.
- M8 RND / RNL semantics (random FX value, likely ranged) are not described in the sources found. Marked unknown.
- I did not verify Elektron Digitone II's newer features (e.g. per-track Euclidean, new conditions) beyond the release-notes index.

---

## Q3. Squarp Hapax: real-time MIDI-effect racks and offline "Algo" transforms

### Takeaway
The Hapax splits generation into two layers. **Real-time MIDI effects** sit in an 8-slot, order-dependent rack per track and never touch the notes. **Algo** runs offline, destructive transforms on a selected zone. The effect list is a direct menu of live-generation primitives Grid Theory lacks, including a Turing-Machine-like **Register**, a three-loop **Arpoly**, physical-model **Spring** smoothing for CCs, and **Echo** (MIDI delay with pitch drift). The Algo set adds **Curves** (waveform over note properties, including Perlin noise), **Shuffle**, **Symmetry** and **Every N**.

### Cited Findings
- **Rack.** Up to 8 real-time effects per track; "order matters" (Harmonizer before Arpeggiator differs from the reverse); the same engine can appear twice; ModMatrix is always first. Signal path: project transpose → scaler → ModMatrix → FX. Effect parameters can be locked per pattern. — [Hapax manual, FX](https://squarp.net/hapax/manual/modefx/)
- **Arpoly:** an 8-step arpeggiator/sequencer running "three independent loops, each with its own speed and length." Per-step values T1-T8 are transpose, tie, rest, random or jump. — [Hapax manual, FX](https://squarp.net/hapax/manual/modefx/)
- **Chance:** plays or skips notes by probability, optionally grouped into time blocks ("Lot") or synced to the grid; "Use Velocity" lets velocity scale the chance. — [Hapax manual](https://squarp.net/hapax/manual/modefx/)
- **Echo:** repeats incoming notes with decaying velocity and gate; parameters Repeats, Voices, Velocity/Gate Curve, "Note +/-" (pitch target per repeat), Velocity End, Gate End. — [Hapax manual](https://squarp.net/hapax/manual/modefx/)
- **Envelope:** an AHDSR triggered by notes, assignable to any destination, with Sidechain (all notes or one note). — [Hapax manual](https://squarp.net/hapax/manual/modefx/)
- **Harmonizer:** adds up to 7 intervals (±36 semitones) to each note, keeping or dropping the original. — [Hapax manual](https://squarp.net/hapax/manual/modefx/)
- **Randomizer:** "Randomly alters notes velocity/pitch/octave" per note with CHANCE; NOTE± and OCTAVE± ranges, VELO±, LENGTH, USE VELOCITY. — [Hapax manual](https://squarp.net/hapax/manual/modefx/)
- **Register:** a 16-bit feedback shift register: "Generates a free running random looping sequence of notes." A note sounds when the leftmost bit is 1, and the pitch comes from the first 8 bits. Parameters: SEED, RATE, BITS (loop length), TOGGLE (flip chance; ~50% = most random), CENTER / SPAN (pitch range), GATE, STEADY (a note on every step). — [Hapax manual](https://squarp.net/hapax/manual/modefx/)
- **Spring:** "models a physical system processing and smoothing incoming MIDI to control signals". FREQUENCY, DAMPING (low = overshoot and oscillate), PRESHOT (anticipation or pullback), SCALE. — [Hapax manual](https://squarp.net/hapax/manual/modefx/)
- **Shaper:** a non-linear (EXP / SIGMO) curve on keys, velocity, pitchbend, aftertouch or CC. **Mono:** poly→mono with FIRST / LAST / RANDOM / LOW / HIGH priority. **Swing:** GROOVE, ACCENT on swung notes, HUMAN. **Project LFO A+B:** two global LFOs as mod-matrix sources. — [Hapax manual](https://squarp.net/hapax/manual/modefx/)
- **Algo (offline, applied "directly on the sequences", zone-selectable):**
  - **Generator:** a random pattern with quantize, min/max length, min/max velocity, density, polyphony, and a pitch range.
  - **Curves:** a waveform (sine / tri / ramp / square / random / **Perlin**) applied to Keys, Velocity, Length, Chance, Roll, Math condition or Micro-timing, with repeat ×1-128, phase, downsampling steps, seed, and Perlin "Valleys".
  - **Shuffle:** STEP (shuffle notes or single parameters) or PART (shuffle equal segments, 8 bars to 1/64) with probability.
  - **Symmetry:** flip in TIME or KEYS, optionally overlaid as a duplicate.
  - **Every N:** evenly spaced drum notes with accent every Nth and ghost velocity ranges.
  — [Hapax manual, Algo](https://squarp.net/hapax/manual/modealgos/)
- **Effect list history:** the Hapax launched with 11 effects (Mod Matrix, Arp, Chance, Euclid, Note Filter, Harmonizer, LFO, Randomizer, Scaler, Swing, Envelope); firmware 3.00 (April 2026) is referenced in a blog. — [search summary of Perfect Circuit and Synth Anatomy](https://synthanatomy.com/tag/hapax-2-0) (the Perfect Circuit review returned 403, so this is a secondary summary)

### Inferences
- **GT idea — Act FX rack:** an ordered, non-destructive per-Act chain of MIDI processors applied at fire time: Chance, Randomizer, Harmonizer, Echo, Scaler, Mono, Register. This is the single biggest structural gap versus Hapax. The "live" versions of existing generators (Turing Machine as **Register**) would make Grid Theory generative during playback, not only at Dice time. RT constraints: fixed-size state, no allocation; this fits the `resolveScratch` pattern.
- **GT idea — Curves transform:** "draw a waveform over a property" (velocity / gate / nudge / chance / ratchet / pitch) with Perlin noise and phase. This is an offline GEN tool, trivial with the existing `transformAct` and a natural partner to Humanize.
- **GT idea — Shuffle PART:** cut the Act into equal segments and permute them with probability. It is a "beat-slicer for MIDI" and an instant fill and variation maker.
- **GT idea — Symmetry with Duplicate:** a pitch mirror overlaid on the original makes contrary-motion counterlines in one click.
- **GT idea — Echo with pitch drift:** MIDI delay whose repeats walk in-scale (e.g. +2 degrees each), giving cascades from a single note.
- **GT idea — Spring on CC lanes:** smooth or overshoot stepped CC values with a damped spring per CC lane, so stepped CC becomes organic motion.

### Gaps
- The full Hapax Euclid effect parameters were documented, but I found no reviewer critique of the Algo tools specifically.
- I did not verify Hapax 3.00's new features beyond the effect names.

---

## Q4. Multi-mode generative sequencers: OXI One MKII and the open-source Performer forks

### Takeaway
The OXI One MKII bundles several generative engines as track *modes* (Stochastic, Matriceal, Euclid in Gen, a Random generator, Random Perform, an X/Y drum generator, Flow). Its standout ideas are **pitch-class probability weights with freezable states**, **Accumulators**, **Repeats with acceleration**, a **"Flow" super-fill**, and harmonised generative tracks following a chord track. The Westlicht Performer forks add a **Stochastic track** (12 pitch-class probability blocks plus loop / reseed), a **Logic track** (boolean combining of two tracks' gates and notes), and generator **A/B compare / cancel / apply** with explicit reroll.

### Cited Findings
- **OXI Stochastic:** choose scale notes with relative probabilities, set octave and rhythm ranges; pitch-change and rhythm-change probabilities control how fast it evolves, and zero locks it. Frozen states can be saved to pattern slots. — [Sound On Sound OXI One MKII review](https://www.soundonsound.com/reviews/oxi-one-mkii)
- **OXI Matriceal:** four sequencers per track, each a 4x4 area with parameter layers (trigger, note, probability, glide). The Pulse layer extends triggers, the Intervals layer shifts notes like an accumulator, and layers can run out of phase. — [SOS](https://www.soundonsound.com/reviews/oxi-one-mkii)
- **OXI Random / Random Perform:** a pattern generator within user-set limits, and non-destructive randomisation of sequence parameters at adjustable amounts. — [SOS](https://www.soundonsound.com/reviews/oxi-one-mkii)
- **OXI drum generator:** populates the first three tracks from an X/Y pattern space with per-track density and "chaos", generated in real time. — [SOS](https://www.soundonsound.com/reviews/oxi-one-mkii)
- **OXI Accumulators:** "ramp selected note values on each pattern cycle." **Repeats:** ratchets with a time range, velocity ramps and an Acceleration option for nonlinear retriggers. — [SOS](https://www.soundonsound.com/reviews/oxi-one-mkii)
- **OXI Flow:** "a super-fill that activates variations you set up in advance, linked to probability settings." Performance mode offers real-time transpose, mutes, roller fills and a 1-4 step looper. — [SOS](https://www.soundonsound.com/reviews/oxi-one-mkii)
- **OXI Harmoniser:** a track's scale can follow another track's harmony. The reviewer calls following a chord track a "cheat code" that makes generative sequencing usable, and calls the chord sequencer "simply brilliant". Criticisms: encoder/screen mismatch, save/load friction, the Arranger off by default, groove templates limited to Matriceal. — [SOS](https://www.soundonsound.com/reviews/oxi-one-mkii)
- **Performer (mebitek fork) Stochastic track:** shows 12 blocks, one per chromatic semitone; each has gate probability, retrigger (up to 8) probability, length probability and range, note probability, octave-shift probability and range, and slide. Rest probability can be set every 2, 4 or 8 steps. PAGE+S7 loops the output, S6 clears the loop, S5 reseeds and picks a random note-probability bias. — [mebitek Performer manual](https://mebitek.github.io/performer/manual)
- **Performer Logic track:** takes two Note tracks as inputs, with a per-step Gate Logic (boolean operator on both gates) and Note Logic (operation on both notes). — [mebitek manual](https://mebitek.github.io/performer/manual)
- **Performer (Vinx Scorza fork) generators:** Random (Seed, Smooth, Bias, Range, Variation = how many steps keep their values); Acid (Layer / Phrase / Eucl Phrase: writes gate + note + slide together with Seed, Density, Slide, Range, Var); Euclidean; Chaos ("Vandalize Sequence" or "Wreck Pattern" across all tracks via a 14-layer target matrix); Entropy. Workflow: F1 toggles A/B between original and preview, F4 cancels, F5 applies; reset and reroll are separate; Chaos needs an explicit reroll before Apply. — [Vinx Scorza Performer manual](https://vinxscorza.github.io/performer/manual/index.html)
- **Performer fill modes:** Note tracks: None / Gates / Next Pattern / Condition, with a per-track Fill Amount probability. Curve tracks: None / Variation / Next Pattern / Invert. Hold S9-S16 for momentary per-track fills; Shift latches. — [Vinx Scorza manual](https://vinxscorza.github.io/performer/manual/index.html)

### Inferences
- **GT idea — Stochastic mode for Mono/Poly:** a 12-pitch-class probability "piano" (weights per degree) plus octave range, density, a rhythm-change rate and a pitch-change rate. At 0 the line loops (frozen); above 0 it drifts live each pass. "Freeze → write to grid" bakes the current loop. This complements the Turing Machine with a weighted-scale engine rather than a bit register.
- **GT idea — Accumulator:** a per-step or per-Act transpose that adds +N degrees each pass, wrapping within a range (classic Cirklon/OXI/Intellijel idea), driven by `actPlayCount`.
- **GT idea — Flow / prepared variations:** pre-arm a variation (from the KEEP/REVERT run) as the Fill target, so the Fill button plays "version 3" instead of only Fill-conditioned steps. This links the existing variation history to performance.
- **GT idea — Logic lanes:** a drum lane or Act whose gate is A AND / OR / XOR / NOT B of two other lanes. Cheap, deterministic, and it creates interlocking parts.
- **GT idea — Generator A/B audition:** Grid Theory has KEEP/REVERT, but the Vinx pattern (preview with an A/B toggle, explicit reroll separate from parameter edit) is a useful refinement: a quick "hold to hear the original" key.
- **GT idea — Acid phrase generator:** jointly generate gate + note + slide + accent with a 303 grammar, a natural GEN role ("Acid") next to Bass and Melody.

### Gaps
- No official OXI MKII manual page was retrieved; all OXI details are from the SOS review and retailer listings.
- OXI Coral was not researched.

---

## Q5. Per-parameter polymetric lanes and loop-length games (Korg wavestate, Cirklon, Awake, Arpoly)

### Takeaway
Korg's Wave Sequencing 2.0 is the clearest example of **splitting one sequence into independent per-parameter lanes**: timing, sample, pitch, shape, gate and a modulation step lane, each with its own length, loop points and direction, plus a Master lane that resets them all. Grid Theory has per-lane (per-drum) polymeter but not per-PARAMETER polymeter. Norns' Awake and Hapax's Arpoly use the same "lanes of different lengths drift" idea for melody.

### Cited Findings
- **Wave Sequencing 2.0** separates "the timing, the sequence of samples, and the melody" so each can be manipulated independently; each Lane can have its own number of steps and start, end and loop points. — [Korg wavestate product page](https://www.korg.com/sg/products/synthesizers/wavestate)
- **Lanes:** Sample (up to 64 waves, forward / backward / fwd-bwd loop), Timing (step durations; different length from Sample so they "shift against each other"), Pitch (own length, loop and direction), Shape (contour within a step), Gate (how long the step sounds), Step Seq (a modulator routable to hundreds of destinations), and a **Master Lane that "reinitialises the other six lanes after a chosen time"**. Xfade sets step-to-step morph. Each step has a Probability. — [Sound On Sound wavestate review](https://www.soundonsound.com/reviews/korg-wavestate)
- **Wavestate step skipping:** steps can be randomly skipped with a modulatable probability from 0 to 100%. — [Korg / SOS summary](https://www.soundonsound.com/reviews/korg-wavestate)
- **Awake (norns):** "the top loop plays notes that the bottom loop transposes"; the example has loop one at length 8 and loop two at length 7, so they drift in and out of phase. — [awake source gist](https://gist.github.com/justmat/5c3415d03d9c6883c3132c14ba9fc49d)
- **Hapax Arpoly:** three independent loops with their own speed and length driving an 8-step arp. — [Hapax manual](https://squarp.net/hapax/manual/modefx/)
- **Cirklon P3 aux rows:** each step in the aux rows holds a value plus an on/off status. Forum recipes combine "random mask" aux events with relative offsets ("Pattern Evolve") and last-step / direction events ("Random Reset", "Semi Random direction"). — [Gearspace Cirklon tips](https://gearspace.com/threads/cirklon-tips-tricks.1265210/); [Cirklon manual reference](https://manualmachine.com/sequentix/cirklon/20322629-operation-manual)

### Inferences
- **GT idea — Parameter lanes (wavestate-style) for Mono/Poly Acts:** split an Act into a rhythm lane (gates / lengths), a pitch lane (scale degrees) and a velocity / accent lane, each with its own length (e.g. 16 / 7 / 5) and direction, plus an optional "Master reset every N bars". This is the most musically powerful idea in the set for melodic generation, and it maps directly onto the existing polymeter machinery (lane clocks, `laneLength`), only applied to parameters rather than drum notes.
- **GT idea — Transpose Act (Awake-style):** let one Act be a transpose source for another (an offset sequence with a different length), as a generalised chord-track "Transpose in key" with any length. Grid Theory's chord track already does this on host time; letting a *Mono* Act be the source is a small generalisation.
- **GT idea — Master reset lane:** a Block-level "reset all polymetric lanes every N bars" setting, so polymeter resolves predictably at phrase boundaries (important for song arrangement).

### Gaps
- I could not obtain the Cirklon manual text (the Sequentix PDF link 404'd), so its aux event list is unverified.
- Wavestate Randomize and arpeggiator-to-lane interaction were not covered by the sources.

---

## Q6. Unusual generator mechanisms: shift registers, cellular automata, physics, spatial and gestural sequencers (Moog Labyrinth, Less Concepts, Arcologies, OP-1, Dreamsequence)

### Takeaway
The most inventive generators replace "random with a knob" with a **system**: a bit register whose CORRUPT knob separately degrades pitch and then rhythm (Labyrinth); an elementary cellular automaton whose 8-bit row is read at chosen bit positions by two voices (Less Concepts); signal-passing cells on a grid (Arcologies); physics (OP-1 Tombola's spinning, bouncing notes) and gesture (OP-1 Sketch drawing pitch; Finger's key-held pattern layering).

### Cited Findings
- **Moog Labyrinth:** two 8-step regenerative sequencers based on shift registers. Each step is a "Bit" that is on or off; when on, it generates a trigger and a random voltage. A bit-flip button and patch inputs toggle bits. **CORRUPT:** at minimum the sequence repeats exactly; toward noon each step's CV increasingly updates randomly; past noon steps start flipping on/off, so the rhythm changes; at maximum every repetition is unpredictable. Sequence 2 can flip the bits of sequence 1. Tip: set Corrupt to zero once you like it, and record it. — [Perfect Circuit Labyrinth](https://www.perfectcircuit.com/signal/moog-labyrinth-review); [Synthtopia in-depth review](https://www.synthtopia.com/content/2024/07/12/moog-labyrinth-in-depth-review/). Sources differ on the exact breakpoints (about 50%). — [MusicRadar](https://musicradar.com/reviews/moog-labyrinth-review)
- **Less Concepts (norns, dan_derks):** an 8-bit seed (0-255) evolves by an elementary-CA rule (0-255) on every clock step. The seed value is scaled into a low/high scale range for pitch; voice 1 and voice 2 each fire only if their chosen bit is 1. Per-voice gate probability, transpose probability and amount (±24), global transpose, 17 scales, "Olafur mode" (the pitch pool is notes you play in), 8 snapshot slots of the "maths" (seed, rule, bits, low/high, octaves), and per-control randomisers. — [Less Concepts source gist](https://gist.github.com/dndrks/cff11153bcf493239ef939b421bc8108)
- **Arcologies (norns):** cells on a grid, each with four open/closed ports. Signals travel between cells like Max "bangs". Structures include hive (emits signals on a timer, its "metabolism"), gate (splits and redirects), shrine (plays a note when hit), mirage (drifts). "Entire songs can emerge and be replayed note-for-note from a relatively simple set of rules." — [arcologies docs](https://northern-information.github.io/arcologies-docs); [CDM](https://cdm.link/2020/09/arcologies-is-wonderfully-archaic-music-art-for-monome-norns/)
- **Dreamsequence (norns):** chord-based sequencer / arpeggiator / harmoniser with a song arranger of chord patterns A-D, an Events system (change parameters, CV, program changes along the arrangement), algorithmic chord and sequence generation, and three grid sequencers that can turn incoming CV (LFOs, S&H) into in-key sequences. — [dreamsequence GitHub](https://ithub.global.ssl.fastly.net/dstroud/dreamsequence)
- **OP-1 Tombola:** drop played notes into a rotating container; Mass (bounciness), Gravity (heaviness), Release (open the Tombola), Spin speed and direction; harder bounces play louder. — [teenage.engineering OP-1 sequencers](https://teenage.engineering/guides/op-1/original/sequencers). High spin speed gives "a random type of echo effect". — [search summary of TE guide](https://teenage.engineering/guides/op-1/original/reference)
- **OP-1 Sketch:** freeform drawing where the drawn shape controls pitch; a speed divider runs from /4 to x16. **Finger:** each white key holds a pattern; holding a second key applies join (layer), replace or fill-in. **Endless:** up to 128 steps entered by keys, transposed by the played key, with a dot trigger pattern, rotation, direction (Fwd / Rev / Random) and swing. **Arpeggio:** trigger modes (none / once / each / all / trig), a dot-dash trigger pattern (dash = skip or pause), and a "type" that adds intervals. — [teenage.engineering OP-1 sequencers](https://teenage.engineering/guides/op-1/original/sequencers)

### Inferences
- **GT idea — CORRUPT knob (two-stage):** a single live knob per Act: 0-50% = probability that a step's pitch re-rolls in scale on this pass; 50-100% = probability a step's gate flips. Includes a "write current pass" capture. It is cheaper and more immediate than Mutate, and it is live. It maps nicely onto Launchpad faders.
- **GT idea — Cellular-automaton generator (GEN role "Automaton"):** an 8- or 16-cell row evolves by Wolfram rule R each step (or each bar, for drums: each generation = next bar). Drum lanes or Mono voices read chosen bit positions. The rule and seed are two knobs with clear names; snapshots fit the variation run. Seeded and deterministic, so it fits `Generators.h`.
- **GT idea — Olafur mode:** generators draw their pitch pool from notes played in live (Rec input / held notes) rather than the scale, reusing the Arp held-chord machinery.
- **GT idea — Physics view (Tombola-like):** a playful "drop notes into a spinning box" generator for the Arp/Poly modes, with velocity from collision speed. Probably a novelty, but distinctive; it could render to grid as a GEN result.
- **GT idea — Finger-style pattern keys on the Launchpad:** hold a pad to play pattern variant N; hold two to layer, replace or fill-in. This is a performance layer over the variation run.
- **GT idea — CV/LFO-to-sequence (Dreamsequence):** quantise Grid Theory's own LFO (or an incoming CC) into in-key notes at each step, so an LFO becomes a melody generator.

### Gaps
- I could not find the arcologies v1/v2 status or Less Concepts "refrain" library behaviour.
- Other inventive norns scripts (Kria's per-parameter loop lengths, Meadowphysics' rule-based countdown rows, Cheat Codes, Orca) were not researched in this pass. Kria in particular has per-parameter independent loop lengths (my unverified recollection), which would reinforce Q5.

---

## Q7. Performance macros and non-destructive randomisation (Octatrack, Digitakt II, MicroFreak, Roland TR-8S, Novation Circuit, Arturia BeatStep/KeyStep Pro)

### Takeaway
Hardware makes generative control tactile by offering one big gesture with a defined home position: a crossfader between two parameter snapshots (Octatrack scenes), a touch-strip Spice/Dice with capture-to-pattern (MicroFreak), a Scatter type plus depth dial (TR-8S), hold-to-apply-to-all-tracks (Digitakt Control All), hold-to-temp (T-1), and amount knobs that are non-destructive until printed (OXI Random Perform, Polyend Randomize). The common design rule: **live, reversible, then optionally commit**.

### Cited Findings
- **Octatrack scenes:** each part holds 16 scenes (sets of locked parameter values). Scene A is fully applied at the crossfader's left, B at its right, and positions in between interpolate. If only one scene locks a parameter, the fader interpolates between that value and the part's normal value. — [Octatrack manual p.74 via manualsdir](https://www.manualsdir.com/manuals/657165/elektron-octatrack.html?page=74). The Arranger loads scenes but "you still need to move the fader". — [Elektronauts](https://www.elektronauts.com/t/arranger-as-alternative-pattern-play-mode/557)
- **Digitakt II Control All:** hold the Track button to apply parameter changes to all tracks (build-ups / breakdowns), with Temp Save / Reload and per-track exclusion (e.g. keep the kick). **Kit Perform:** patterns change without reloading sounds. **Page Loop:** pick pages of a multi-page pattern to loop and park fills and variations. — [SOS Digitakt II](https://www.soundonsound.com/reviews/elektron-digitakt-ii)
- **MicroFreak Spice & Dice:** Dice randomises the gates, triggers, velocity, decay and release of the current arp or sequence; Spice sets how much Dice can deviate. Touching further right on the touch strip gives a stronger effect. Requires Arp/Seq on; not saved, but Shift+A/B freezes Spice/Dice into the sequence (cheat sheet). Sources conflict on whether octave/pitch is affected. — [SOS MicroFreak](https://www.soundonsound.com/reviews/arturia-microfreak?page=2); [Arturia details page](https://arturia.com/products/hardware-synths/microfreak/details); [cheat sheet](https://dbroesch.github.io/cheat-sheets/microfreak-cheatsheet.pdf)
- **Roland TR-8 / TR-8S Scatter:** 10 Scatter types with a "Scatter Depth" dial; on/off, type and depth over MIDI CC (TR-8 v1.20: CC70 / 68 / 69). — [Roland TR-8 page](https://roland.com/us/products/tr-8/); [TR-8 v1.20 notes](https://cdn.roland.com/assets/media/pdf/TR-8_v120_e01_W.pdf). On the P-6, Scatter "swaps the sound played back by a loop in steps, altering its playback direction and gate length". — [Roland P-6 manual](https://static.roland.com/manuals/p-6/en-US/119759755144754443.html)
- **TR-8S:** sub-steps (1/2, 1/3, 1/4 per step), flams, A/B variations (both lit = A then B), and a random pattern generator (PTN SELECT + SCATTER ON). — [TR-8S Reference](https://static.roland.com/assets/media/pdf/TR-8S_Reference_eng04_W.pdf); [manualslib TR-8S](https://www.manualslib.com/manual/1378261/Roland-Tr-8s.html?page=12)
- **Novation Circuit Tracks:** per-step probability and 6 micro-steps between steps (the Rhythm manual documents micro-steps). Mutate "destructively alters the currently selected pattern in subtle ways" (SOS); sources disagree on whether it touches the pattern or the patch; users find uncontrolled pitch a limit. — [SOS Circuit Tracks](https://www.soundonsound.com/reviews/novation-circuit-tracks?amp); [Circuit Rhythm guide](https://fael-downloads-prod.focusrite.com/customer/test/s3fs-public/downloads/Circuit%20Rhythm%20User%20Guide%20v1.0%20English%20-%20EN.pdf); [Elektronauts](https://www.elektronauts.com/t/novation-circuit-rhythm-and-circuit-tracks/145048/364)
- **Arturia:** the KeyStep Pro has a single Randomness knob that in Drum mode sets per-event probability; the BeatStep Pro has Randomness and Probability knobs that affect the whole track. — [SOS KeyStep Pro](https://www.soundonsound.com/reviews/arturia-keystep-pro); [Elektronauts](https://www.elektronauts.com/t/strategies-for-randomness-on-elektron-sequencer/180936)
- **OXI Random Perform** (non-destructive amounts) and **Flow** (prepared-variation super-fill) — see Q4. — [SOS OXI One MKII](https://www.soundonsound.com/reviews/oxi-one-mkii)

### Inferences
- **GT idea — Scenes + crossfader:** store 2+ "scenes" per Block (sets of Act-level overrides: velocity scale, gate scale, swing, probability scale, LFO depth, CC lane offsets, transpose) and a host-automatable crossfader parameter that interpolates. It makes a DAW-automatable macro and a Launchpad fader. Snap-at-50% for discrete values (mode, pattern) answers the Elektronauts question.
- **GT idea — Spice / Dice for any Act:** a touch-strip-like "Dice amount" that applies live, non-destructive per-pass deviations (gate, velocity, nudge, ratchet) scaled by Spice, with "Capture" writing the current pass to the grid (into the KEEP/REVERT run). This is effectively a live Mutate.
- **GT idea — MIDI Scatter:** a performance FX with types (repeat last beat, reverse half bar, stutter 1/16, gate-shorten, half-time, step-shuffle) and depth, applied on top of the playing Acts, momentary from the Fill button family. It would become the MIDI-plugin equivalent of TR Scatter and is very DAW-friendly as host parameters.
- **GT idea — Control All:** hold a modifier while turning any Act-level knob (swing, gate, density) to apply it to all Acts in the Block, with exclusions. Also a "Temp" mode that reverts.
- **GT idea — Page Loop:** loop a subset of pages of a 64-step Act live (park fills on page 4, jump to them). This is close to Grid Theory's existing pagination.

### Gaps
- I did not retrieve a per-type description of TR-8S Scatter.
- Ableton Move / Push 3 standalone generators, Synthstrom Deluge's newer community generators, Social Entropy Engine, Elektron Syntakt and Analog Four specifics, Erica Synths sequencers, Five12 Vector, Teenage Engineering EP-133 punch-in FX, and Polyend Tracker master FX were NOT researched in this pass because of tool budget. They remain open leads.
- Torso S-4's sequencing (it is mainly a sculpting sampler) was not researched.

---

## Summary catalogue (one line per device, with the Grid Theory idea)

| Device | Distinctive generative or performance feature | Grid Theory idea (inference) |
|---|---|---|
| Torso T-1 | Euclid + Repeats / Pace (bouncing ball) / Accent groove / Phrase / Voicing; per-parameter 16-step Random; Cycles; Temp | Repeats-with-accel, Cycles (alternate p-lock sets per pass), per-param random loops, hold-to-preview |
| Elektron DT II | Separate Prob / Fill / Condition slots, conditional locks, dual-layer boolean Euclid, Control All, Kit Perform, Page Loop | Conditional p-locks, Euclid boolean layers, Control All with exclusions |
| Octatrack | 16 scenes, crossfader interpolation | Block scenes + crossfader host parameter |
| OP-Z / OP-XY | Step components (ramp, random, hold, jump, bend, tonality) + separate spark counters for trig / component / lock | Per-step behaviours; independent counters for note vs lock |
| Deluge | Stackable probability + iterance + fill per note | Already largely in GT; confirms the stacking direction |
| Polyend Play | Chance + Action (humanize, random note, random repeat, random sample start) | "At P%, do X" step actions |
| Dirtywave M8 | Per-instrument tick-rate tables; CHA on rows / FX; HOP-loop counts | Per-step micro-tables for ornaments |
| Squarp Hapax | 8-slot ordered live MIDI FX rack (Register, Arpoly, Echo, Spring, Randomizer, Harmonizer); Algo (Curves w/ Perlin, Shuffle PART, Symmetry, Every N) | Act FX rack; Curves, Shuffle-PART, Symmetry GEN tools |
| OXI One MKII | Stochastic (weighted pitch classes, change rates, freeze), Matriceal, Accumulators, Flow super-fill, X/Y drum generator, chord-track harmoniser | Stochastic mode, Accumulator, Flow = Fill plays a prepared variation |
| Performer forks | Stochastic track, Logic track, Acid / Chaos generators, A/B compare-apply, per-track fill modes | Logic lanes, Acid GEN role, A/B audition |
| Korg wavestate | Independent timing / pitch / shape / gate / mod lanes with own lengths + Master reset | Per-parameter polymeter lanes + phrase reset |
| Moog Labyrinth | Shift-register bits; CORRUPT degrades pitch, then rhythm | Two-stage live CORRUPT knob with capture |
| Less Concepts (norns) | 8-bit elementary CA, two voices read bit positions, snapshots | Automaton GEN role |
| Arcologies (norns) | Spatial signal-passing cells (hive / gate / shrine) | (Long-shot) node / spatial generator view |
| Awake (norns) | Two loops of different length: notes × transpose | Mono Act as transpose source |
| Dreamsequence (norns) | Chord arranger + events + CV-to-in-key sequences | LFO-to-melody quantiser |
| OP-1 | Tombola physics, Sketch drawing, Finger key-held pattern layering, Arpeggio trig patterns | Finger-style variation pads on Launchpad |
| MicroFreak | Spice / Dice on touch strip, freeze to sequence | Live Spice / Dice with capture |
| Roland TR-8S | Scatter type + depth, sub-steps, flams, A/B variation | MIDI Scatter performance FX |
| Novation Circuit | Mutate (destructive, subtle), probability, micro-steps | Already covered by Mutate; note the user critique (uncontrolled pitch) |
| Arturia KSP / BSP | Track-level Randomness / Probability knobs | Act-level live "randomness amount" macro |
