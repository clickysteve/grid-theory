# Grid Theory — v0.1 Design Reference

Living source-of-truth design document for the Grid Theory plugin. Captures every decision locked during the design phase. Updated whenever a decision changes.

---

## 1. Concept

Grid Theory is a step sequencer plugin — AU MIDI Effect (macOS) for the initial v0.1 build; VST3 and Windows support to follow in later versions. It chases the empty square in the plugin market: Elektron-grade step depth (conditional trigs, parameter locks, probabilistic sequencing, ratchets, scene chaining) focused on MIDI output to drive any synth in any DAW. Sits between Sugar Bytes Thesys (dated, shallow) and hardware like Hapax / Oxi One / Digitakt (great but external).

**One-line pitch:** *A step sequencer that sequences step sequencers.*

---

## 2. Build target

- **Format:** AU MIDI Effect (`aumi`) — macOS-native, loads in Logic Pro's MIDI FX slot.
- **Platform:** macOS 10.13+.
- **Signing:** ad-hoc / self-signed for v0.1 development (`codesign --force --deep -s -`). Developer ID signing and notarisation come at v0.1 ship time.
- **Later versions:** VST3 Instrument + AU Instrument variants for cross-DAW compatibility. Windows via GitHub Actions. See Loop Saboteur's existing release pipeline for reference.
- **Build system:** CMake 3.22+, JUCE 8, C++17.

---

## 3. Global modes

Five modes, selectable per plugin instance. Mode determines what the grid represents and how notes are placed.

| Mode  | Row meaning           | Notes per step | Scale constraint | MIDI output                |
|-------|----------------------|----------------|------------------|----------------------------|
| Mono  | Pitch (scale rows)   | 1              | Yes              | Single melodic line        |
| Poly  | Pitch (scale rows)   | 1–16           | Yes              | Polyphonic melody          |
| Drum  | Drum lanes           | Multi-lane     | No               | Per-lane MIDI notes        |
| Arp   | Note-index in held chord | 1–many    | Optional         | Held-chord arpeggiation    |
| Chord | Scale degree (I–VII) | 1 (chord)      | Yes              | Chord on scale degree      |

Mode is an instance-level setting, stored in project state.

---

## 4. Hierarchy

Four conceptual levels. The first three are user-visible; `Grid` is engineering-internal.

    Song > Block > Act > Grid

- **Song** — a step sequencer of Blocks. Sparse; each cell stamps a Block reference.
- **Block** — a step sequencer of Acts. Sparse; each cell stamps an Act reference.
- **Act** — a self-contained 16-step pattern with its own scale, voicing, mode-specific grid.
- **Grid** — the per-step data inside an Act.

Three nested sequencers sharing identical grammar: empty-cell carry-forward, probability, p-locks, transport modes. Recursive design.

---

## 5. Project data model

Project contains:

- **16 Acts** — indexed A–P. Shared pool.
- **16 Blocks** — numbered 1–16. Each Block references Acts from the pool.
- **1 Song** — references Blocks from the pool.

A project file serialises all of the above plus plugin-instance settings (mode, preview routing, clock source, etc.) as XML.

---

## 6. Song

The outermost sequencer. Arranges Blocks over time.

### 6.1 Structure

- Up to **4 pages × 16 cells = 64 cells** maximum.
- Each cell has:
  - Optional Block stamp (which Block plays at this cell)
  - Optional cycle count (default 1 — Block plays one full cycle of its own cells before Song advances)
  - Optional explicit bar count alternative (per-cell override of cycle count)
  - Trig condition (ratios, PREV, !PREV, ONCE, percentage)
  - Probability
  - Optional p-locks on Block-level parameters (global transpose, Block SEQ rate override, etc.)
- Empty cells carry forward the previously-active Block.

### 6.2 Transport modes

Forward, Reverse, Ping-Pong, Random. Same set as Block and Act.

### 6.3 Loop behaviour

- **Default:** wrap at end of the 16-cell row.
- **User-configurable loop start/end markers** on the Song row. When set, transport loops between those markers ignoring cells outside.

### 6.4 Counter rule at Song level

Each Block has its own play counter. Increments every Song cell where the Block is active (stamped or carried forward). Resets only when a *different* Block interrupts. Song-level trig conditions and probability evaluate against this counter. Same rule as Block counter, one level up.

---

## 7. Block

The middle sequencer. Arranges Acts.

### 7.1 Structure

- Up to **4 pages × 16 cells = 64 cells** maximum.
- Per-Block properties:
  - SEQ rate (1/32, 1/16, 1/8, 1/4, 1/2, 1 bar, 2 bars)
  - Transport mode (Forward / Reverse / Ping-Pong / Random)
  - Length (active cell count)
  - Page count (1–4)
- Per-cell properties:
  - Optional Act stamp
  - Trig condition (ratios, PREV, !PREV, ONCE, percentage)
  - Probability (percentage)
  - Optional retrigger override (default ON; opt-out makes that cell free-run)
  - Optional p-locks on Act parameters for that cell — priority list:
    1. Octave transpose
    2. Semitone transpose
    3. Scale override
    4. Velocity curve override
    5. Gate length override
    6. MIDI channel override
    7. Act SEQ rate override
- **No ratchets at Block level** (deliberately excluded — ratcheting between Acts is semantically muddy).
- Empty cells carry forward the previously-active Act.

### 7.2 Counter rule at Block level

Each Act has its own play counter. Increments every Block cell where the Act is active (stamped or carried forward). Resets only when a *different* Act interrupts. Act-level trig conditions (probability, PREV, !PREV, ONCE) evaluate against this counter.

---

## 8. Act

A self-contained 16-step pattern. Always exactly 16 steps — no pagination within an Act; longer phrases come from Block chaining.

### 8.1 Per-Act properties

- Scale + key + octave transpose
- Velocity curve (Linear / Soft / Hard / Accent-Odd / Accent-Even / Accent-Downbeat)
- Velocity jitter (0–100% humanisation around placed value)
- Default gate length
- MIDI output channel (1–16)
- Act SEQ rate
- LFO configurations (four slots, see §11)
- Micro-timing humanisation (0–100%)
- Mode-specific settings (chord voicing defaults, arp octave range, drum lane map, etc.)

### 8.2 Grid structure

The grid inside an Act is a rectangular array of cells. Rows depend on mode:

- **Mono / Poly:** 21 scale-constrained rows (3 octaves × 7 notes) by default. Chromatic toggle reveals 36 semitone rows. Range configurable (user picks octaves visible).
- **Drum:** 8 lanes by default, configurable 4–16. Each lane maps to a MIDI note (default GM drum map; user-reassignable per lane).
- **Arp:** 8 rows by default (8-note chord), configurable up to 12. Each row = a note-index into the held chord. Octave range (1–4) stretches the held chord across the rows.
- **Chord:** 7 rows (scale degrees I, ii, iii, IV, V, vi, vii°), optional extended row for borrowed/chromatic degrees.

### 8.3 Per-step grid data

Identical across all modes:

- Note(s) — pitch, drum-lane, note-index, or scale-degree depending on mode
- Velocity per note (0–127)
- Gate length per note (step-fractional)
- Ratchet count (1, 2, 3, 4, 6, 8)
- Trig condition (ratios, PREV, !PREV, ONCE, percentage)
- Probability (percentage)
- Optional p-locks on voicing parameters
- Mute flag
- Slide flag (Mono mode only)
- Chord-stab override (Arp mode only — play all held notes simultaneously on this step)

---

## 9. Sequencer semantics

### 9.1 Empty-cell carry-forward

Applies at Block and Song level. An empty cell means "no change — whatever was active keeps playing." Enables sparse authoring where cells mark transitions, not per-beat states.

### 9.2 Retrigger on switch

- **Default on.** When a Block switches to a new Act (or Song switches to a new Block), the incoming unit's playhead resets to step 1.
- **Per-cell opt-out.** A cell can be flagged free-run, so its target Act/Block keeps its own playhead wherever it was paused.

### 9.3 Counter rule (unified)

Every sequenced unit (Act, Block) maintains its own play counter. The counter increments every parent-cell where the unit is active (stamped directly or carried forward). It resets only when a *different* unit of the same type interrupts on the parent sequencer. Probability, PREV, !PREV, ONCE evaluate against this counter.

Worked examples (at Block level, but same rule at Song level):

    Block row: (A, A, A, A)         → Act A counter: 1, 2, 3, 4
    Block row: (A, nowt, nowt, nowt) → Act A counter: 1, 2, 3, 4 (equivalent — empty carries)
    Block row: (A, A, A, B, A)      → Act A counter: 1, 2, 3 | reset by B | counter 1
    Block row: (A, nowt, B, nowt, A) → A: 1, 2 | reset by B | B: 1, 2 | A: 1

Counter resets on transport rewind-to-zero. Counter pauses on transport stop. On counter = 1 after interruption, PREV evaluates as false (no history within the new section).

### 9.4 Rate interaction

Each sequencer layer has its own SEQ rate. All tempo-synced to host. If a child sequencer's cycle exceeds its parent cell's duration, it's interrupted mid-cycle on parent advance. Counter still increments once per parent-cell activation (not per child cycle completion). Keeps probability behaviour predictable regardless of rate-mismatch choices.

### 9.5 ONCE semantics

ONCE fires once per transport session — first time the step evaluates after transport start, then never until transport is stopped and restarted. Preliminary rule; revisit during implementation if testing shows "once per containing-unit section" is more musical.

---

## 10. Mode-specific details

### 10.1 Mono mode

One note per step. Placing a note on a second row in the same column replaces the existing note. Enables slide/glide (portamento) between consecutive notes via a per-step slide flag.

### 10.2 Poly mode

Multiple notes per step. Polyphony cap configurable per instance (default 8, max 16). No slide (doesn't meaningfully apply to chords).

### 10.3 Drum mode

Rows = lanes, each mapped to a user-configurable MIDI note. Default GM drum map. Each lane has:
- Assigned MIDI note
- Optional custom name
- Per-lane mute/solo
- Per-lane velocity curve
- Per-lane channel override (default inherits Act channel)

Multiple lanes can fire simultaneously on one step (kick + clap on beat 1).

Per-lane p-locks unlock Rytm-grade drum programming: lane-specific tuning via pitch p-lock, per-hit gate length, per-hit channel routing.

### 10.4 Arp mode

Plugin listens for held MIDI notes on its input. The grid represents a *pattern of what to play from the held chord* in sequencer grammar.

- **Rows = note-index-in-held-chord.** Row 1 plays the 1st held note, row 2 plays the 2nd, etc. With fewer held notes than rows, higher rows wrap or apply octave offsets.
- **Octave range** (1–4) stretches the held chord vertically. Row N at range R = note-index (N-1) mod chord-size, transposed by floor((N-1) / chord-size) octaves, clamped to R octaves.
- **Pattern presets** as a fill generator — one-click Up, Down, UpDown, Random, Chord-Hold, Chord-Stab. Fills the grid with a starter pattern; user tweaks from there.
- **Latch mode** as a global toggle — released notes persist in the held set until a new press begins.
- **Held-chord display strip** in the UI shows the currently-held notes in held order.
- **Scale filter** (optional, off by default) — only notes matching the Act's scale sound.
- **Chord-stab override per step** — flag a step to play all held notes simultaneously instead of the single indexed note. Inline accent stabs inside a running arp.
- **All standard step features apply.** Ratchets, trig conditions, probability, p-locks, per-step velocity. Ratchets on an arp row = stutter a single held note. Probability = sometimes skip that indexed note. P-locks can shift one step up an octave.
- **Arp pattern transforms** (per Act): reverse, invert row indices, rotate/phase-shift, stagger.

Block-level chaining of Arp Acts gives you evolving arpeggiation over a single held chord — arp type changes as the Block advances. Unique to Grid Theory.

### 10.5 Chord mode

Rows = scale degrees. Placing a cell fires a chord built on that degree.

- **Default rows:** 7 (I, ii, iii, IV, V, vi, vii° — diatonic). Extended row(s) available for borrowed chromatics (bII, bIII, bVI, bVII).
- **Voicing per Act:** triad / 7th / 9th / 11th / 13th / sus2 / sus4. Default triad.
- **Inversion per Act:** root / 1st / 2nd / 3rd.
- **Spread:** optional voicing spread (open / close / drop-2 / drop-3).
- **Per-step p-locks** override voicing, inversion, spread for individual steps.

A Chord-mode Act becomes a chord progression. Block chaining lets you alternate verse-chord-progression, chorus-chord-progression, etc. Combined with Poly/Mono Acts, the Block can mix chord-based and note-based Acts in one pattern.

---

## 11. LFOs

Four LFO slots per Act. Accessed via a per-Act LFO page (separate UI surface).

### 11.1 Per-LFO settings

- Shape: sine, triangle, saw, square, sample-and-hold, AHD envelope, velocity follower
- Rate: tempo-synced divisions or free Hz
- Bipolar depth
- Cross-modulation slot (LFO N can modulate LFO M's rate or depth)
- Phase reset on Act switch (default yes, free-run opt-out per LFO)

### 11.2 Destinations

Each LFO targets one or both of:

**Internal parameters:** any automatable plugin parameter — per-note velocity, gate length, swing offset, probability bias, Act SEQ rate, any p-lockable parameter.

**MIDI CC output:** specify CC number (0–127) and MIDI channel. LFO value maps to 0–127 and emits as CC alongside note output. Lets Grid Theory modulate external synths via CC.

An LFO can target both simultaneously — modulate velocity internally *and* emit as MIDI CC 1.

---

## 12. MIDI I/O

### 12.1 MIDI Note OUT

The main output. Each Act configures its MIDI channel, so different Acts can drive different synths. Per-note pitch, velocity, gate-length-as-duration, and ratchets emitted as sample-accurate note-on/note-off events.

### 12.2 MIDI CC OUT

Sources: LFOs (when configured with a CC destination) and p-locks that target CC parameters. Enables automated filter sweeps, mod-wheel, resonance, etc., on target synths.

### 12.3 MIDI Note IN

- **Live recording** into the grid. Record-armed + transport running captures incoming notes at nearest step (snap quantisation configurable — strict or groove-tolerant).
- **Arp mode** takes MIDI Note IN as the held-chord source (see §10.4).
- **Audition mode** (always available) — incoming notes pass through to MIDI out via the preview-audition path without being captured.

### 12.4 MIDI CC IN

Parameter control via CC Learn. Right-click any knob/parameter → "MIDI Learn" → move your hardware controller → mapping stored. Same mechanism Loop Saboteur uses.

### 12.5 Program Change IN

Switches Acts. PC value 0–15 → Act A–P. In v0.2+ with Song Mode live, PC 16–31 could switch Blocks; Song jumps exposed via a separate CC.

### 12.6 DAW routing — concrete recipes

**Logic Pro (primary target for v0.1):** target synth on channel strip, Grid Theory in the MIDI FX slot above it. MIDI flows top-down. Single track, no routing plumbing required.

**Ableton Live (v0.2+ with VST3 variant):** Grid Theory on one MIDI track, target synth on another. On the synth track: MIDI From = Grid Theory track output, Monitor = In.

**Bitwig Studio (v0.2+ with VST3):** drop both into a device chain; Note Router handles MIDI between devices natively.

**Studio One / Cubase / Reaper (v0.2+):** track-to-track MIDI routing, same pattern as Ableton.

---

## 13. Transport and timing

- **Clock source toggle:** Host-sync (default) / Internal / MIDI-slave.
- **Tap tempo:** available when on Internal clock source.
- **Swing:** per-Block (applies to Block cell timing).
- **Micro-timing:** per-Act humanisation knob (0–100%).
- **Sync offset / latency compensation:** exposed in tools overlay for aligning with external gear.
- **Reset-on-stop vs preserve-position:** configurable, default preserve.
- **Panic (all notes off):** top-bar button, also exposed as an automatable parameter.
- **Global mute:** top-bar button, silences MIDI output without stopping the sequencer. Automatable.
- **Block Freeze:** pauses Block advancement while Act continues looping. Toggle in the Block panel header. Exposed as an automatable parameter so Logic can drive it from an arrangement lane.

---

## 14. Note entry helpers

Pattern-generation tools available from the Act editor's toolbar:

- **Euclidean** — distribute N notes across M steps evenly. Classic generative pattern.
- **Randomise-within-scale** — fill empty grid with random in-scale notes.
- **Musical pattern presets** — four-on-floor, syncopated, Latin, breakbeat, etc. (especially for drum mode).
- **Invert** — flip grid content vertically (pitch mirror).
- **Reverse** — flip grid content horizontally (step mirror).
- **Transpose** — shift all notes ±N semitones or ±N scale degrees.

Carries from Loop Saboteur's existing "Pattern tools" implementation.

---

## 15. Preview / audition

- **Preview-as-MIDI-audition:** clicking or hover-auditioning a step emits a MIDI note out to the routed instrument (not a built-in sound). Audition sounds identical to sequencer playback — no tone discrepancy between preview and live play.
- **Modifier-click** to audition an individual step without the sequencer running.
- **Audition pass-through:** incoming MIDI notes can drive the audition path without capturing to the grid, for checking synth tones while composing.

---

## 16. UI structure

### 16.1 Main editor

Three stacked sequencer panels, two always visible:

- **Top panel — Act editor** (majority of screen). The current Act's grid (mode-appropriate rows), glyph strip with trig / ratchet / p-lock / probability icons per step, step-number strip.
- **Middle panel — Block sequencer.** One row of cells with Act stamps, own glyph strip.
- **Bottom panel — Song sequencer** (hideable via tab/toggle). Third nested level, identical grammar to Block.

### 16.2 Side panel

- **Acts list** — 4×4 chip grid, A–P. Current Act highlighted in solid orange, in-use Acts outlined in orange, unused Acts outlined in grey. Monochrome-accented — no per-Act colour palette.
- **Scale / Range / Length** for current Act.
- **Act SEQ rate / MIDI channel / velocity curve** for current Act.
- **Mode switch** (Mono / Poly / Drum / Arp / Chord) — prominent, near the top bar.

### 16.3 Top bar

Grid Theory logo, transport (play/stop), BPM, Sync rate, Swing, Block selector (1–16), Song toggle. Panic and Global Mute buttons sit on the right-hand side.

### 16.4 Footer inspector

Unified strip showing properties of the most recently selected element — Act step, Block cell, or Song cell depending on focus.

### 16.5 Interaction patterns (carried from Loop Saboteur)

- Click to place / toggle
- Shift-click to enter p-lock edit mode
- Right-click for context menu (trig conditions, ratchet count, etc.)
- Drag-select for range operations
- Click-and-drag on a placed note: vertical drag = velocity, horizontal drag = gate length

### 16.6 Tools overlay

Accessible from a settings icon — modelled on Loop Saboteur's SettingsPage pattern. Hosts global options that don't fit the main view: clock source, sync offset, MIDI learn mappings, preview routing, factory preset management, about/version info.

---

## 17. Shipping order

**v0.1 (current dev cycle — prototype).**

- Single project file with 16 Acts + 16 Blocks + 1 Song.
- All five global modes (Mono / Poly / Drum / Arp / Chord).
- Full Block sequencer with probability and p-locks.
- Full Song sequencer (hideable panel).
- LFO system (four per Act) with internal and MIDI CC destinations.
- Note entry helpers (Euclidean, randomise, pattern presets, invert/reverse/transpose).
- Micro-timing per Act.
- Preview-as-MIDI-audition.
- Clock source toggle (host / internal / MIDI slave), tap tempo.
- Panic, Global Mute, Block Freeze (all automatable).
- AU MIDI Effect build, Mac-only, ad-hoc signed.

**v0.2–v0.9 (iteration passes).**

- VST3 Instrument variant for cross-DAW support.
- AU Instrument variant for Mac DAWs outside Logic.
- Windows build via GitHub Actions.
- Full code signing and notarisation.
- Factory preset library.
- Polish passes on UI, testing, performance.

**v1.0 (release).**

- First shippable version. Priced in line with Loop Saboteur (£25) or at a tier that reflects scope — TBD.

**v1.1+ (post-release features).**

- MIDI Clock Out.
- Timing jitter per Act (micro-randomise step timing off grid).
- Pitch jitter per drum lane.
- Favourites / starred presets.

**v2.0 (major future).**

- MPE support (per-note expression for expressive synths).
- Standalone application build.
- Possibly: full DAW-style arrangement timeline for Song Mode.

---

## 18. What carries from Loop Saboteur

Minimal-change reuse from the existing LS codebase at `/Users/steve/Documents/Scripts/Loop-Saboteur/`:

- Sequencer engine core: step advance, trig condition evaluation, PREV/!PREV/ONCE logic, ratchet timing, swing calculation.
- Page system architecture (applies to Block and Song).
- Transport modes: forward, reverse, ping-pong, random.
- Host-sync and BPM-grid alignment logic.
- XML serialization patterns (presets, session state).
- Undo system for grid operations.
- Custom-paint UI patterns (no JUCE look-and-feel).
- Step-cell hit testing and interaction conventions.
- Atomic parameter system for real-time safety.
- Infinite tail time convention for DAW `processBlock` continuity.
- Note entry helper implementations (Euclidean, pattern tools, randomise).
- Tools overlay / SettingsPage pattern.
- LFO engine (shapes, sync, cross-mod).

---

## 19. What's new vs. Loop Saboteur

- No ring buffer capture, no audio input, no FX chain, no character processors — removed entirely.
- MIDI I/O architecture (note out, CC out, note in, CC in, PC in).
- Five-mode system (Mono / Poly / Drum / Arp / Chord) with mode-specific grids.
- Note data model: pitch rows, drum lanes, arp indices, scale degrees depending on mode.
- **Three-sequencer architecture**: Song sequences Blocks sequencing Acts sequencing notes.
- Empty-cell-carry-forward semantics at Block and Song levels.
- Counter reset-on-interruption rule (applied at both Block→Act and Song→Block levels).
- Per-Act scale/key/channel/voicing parameters (LS had per-Act too, but for audio mangling params, not melodic).
- Block-level p-locks for Act-parameter overrides.
- Song-level p-locks for Block-parameter overrides.
- Arp mode's grid-as-arp-pattern architecture (genuinely novel).
- Chord mode with scale-degree rows.
- Drum mode with lane assignment.

---

## 20. Explicitly cut

Not in v0.1, not on the roadmap, not coming back:

- Per-step in-grid Act stamps (the LS "borrow Act B for one beat" feature) — conceptually heavy on top of the Block sequencer, cut.
- MPE support for initial release (deferred to v2 or later).
- Act morphing (crossfade parameters between Acts) — out of scope.
- Macro knobs (assignable multi-parameter controls) — not building.
- Per-Act colour palette — Acts use monochrome orange accent like Loop Saboteur.
- Built-in preview synth — replaced by preview-as-MIDI-audition.

---

## 21. Naming and branding

- **Product name:** Grid Theory.
- **Tagline candidates:**
  - *"A step sequencer that sequences step sequencers."*
  - *"Elektron-grade step theory for your DAW."*
  - *"Probabilistic sequencer of sequences."*
- **Hierarchy names (UI vocabulary):** Song / Block / Act. "Grid" stays engineering-internal.
- **Visual language:** Loop Saboteur dark + orange accent. Yellow for lit note cells (replacing LS cyan). Custom-painted UI, no JUCE look-and-feel.
- **Relationship to Loop Saboteur:** same author, same design DNA, separate product on allmyfriendsaresynths.com.

---

## 22. Open questions

Small items still worth revisiting during implementation:

1. **ONCE semantics:** per transport session (preliminary rule) vs per containing-unit-section. Test both during implementation, pick the one that feels more musical.
2. **Song cell duration default:** cycle count of 1 (Block plays one full loop) is the default — reasonable? Or should default be "play until interrupted"?
3. **LFO phase on Act switch:** reset by default, free-run opt-out — settled. Testing will confirm this reads right.
4. **Drum lane count default:** 8 is the starting point. Might bump to 12 if user feedback says 8 is tight for typical drum patterns.
5. **Arp mode chord-stab override:** settled as a per-step flag, but UI placement (glyph strip? separate toggle?) TBD.
6. **Pricing for v1.0:** £25 like LS, or higher given scope?

---

## 23. Change log

**v0.1 (current)** — initial comprehensive draft. Supersedes the earlier partial design document. Captures all decisions from design phase: five global modes, three-nested-sequencer architecture, counter rules, full feature list, build target, signing. Ready for implementation.
