# Grid Theory

A step sequencer that sequences step sequencers.

Grid Theory is a MIDI FX plugin (AU, macOS/Logic Pro) built for Elektron-grade
step-sequencing depth — conditional trigs, parameter locks, probabilistic
sequencing, ratchets, scene chaining — aimed at driving any synth in any DAW,
rather than being a synth itself.

For build-from-source instructions, see [BUILDING.md](BUILDING.md). This
document covers using the plugin.

## Concept

Three nested sequencer levels share the same grammar (empty-cell
carry-forward, probability, p-locks, transport modes):

    Song > Block > Act > Grid

- **Song** — a sequencer of Blocks.
- **Block** — a sequencer of Acts.
- **Act** — a self-contained 16-step pattern with its own scale, voicing, and
  mode-specific grid. There are 16 Acts (A–P) in a shared pool.
- **Grid** — the per-step data inside an Act (notes, velocity, gate, p-locks).

Chaining Blocks and Acts is how you build a progression, an arrangement, or
an evolving arp pattern out of small, reusable pieces.

## Loading in Logic

Grid Theory is a MIDI FX plugin (`aumi`), not an instrument — it sits
upstream of a synth and drives it.

1. Create a Software Instrument track.
2. In the Instrument slot: your synth (Alchemy, ES2, etc).
3. In the MIDI FX slot: **AMFAS → Grid Theory**.
4. Hit Play. You should hear Grid Theory's sequencer driving your synth.

### Recording Grid Theory's output as a MIDI region

Logic's Cmd+Shift+R (Capture As Recording) does **not** capture MIDI FX
output — Apple's design intent for MIDI FX is "transform what the user
plays", not "generate patterns for recording". For an autonomous sequencer,
route through IAC loopback instead:

1. Open **Audio MIDI Setup** (`/Applications/Utilities`). Double-click the
   IAC Driver, tick "Device is online". Bus 1 is created by default.
2. In Grid Theory: **Tools → MIDI output → Send to device → IAC Driver
   Bus 1**. The plugin now mirrors its output to that virtual MIDI port.
3. Create a second track in Logic, set its input to *IAC Driver Bus 1*, arm
   it, hit record. Notes land as a normal MIDI region.

## Modes

Mode is set per plugin instance and determines what the grid represents:

| Mode  | Row meaning               | Notes per step | Scale constraint | MIDI output              |
|-------|---------------------------|-----------------|-------------------|---------------------------|
| Mono  | Pitch (scale rows)        | 1               | Yes               | Single melodic line       |
| Poly  | Pitch (scale rows)        | 1–16            | Yes               | Polyphonic melody         |
| Drum  | Drum lanes                | Multi-lane      | No                | Per-lane MIDI notes       |
| Arp   | Note-index in held chord  | 1–many          | Optional          | Held-chord arpeggiation   |
| Chord | Scale degree (I–VII)      | 1 (chord)       | Yes               | Chord on scale degree     |

- **Mono** — one note per step; placing a note on a different row in the same
  column replaces it. Supports slide (portamento) between consecutive notes.
- **Poly** — multiple notes per step (default cap 8, max 16). See Chord
  Assist below for building chords quickly.
- **Drum** — rows are lanes, each mapped to a MIDI note (default GM drum
  map). Multiple lanes can fire on the same step. Per-lane mute/solo,
  velocity curve, and channel override. Each lane can also loop over its
  own length (polymeter): see below.
- **Arp** — the grid describes *what to play from the currently-held chord*,
  not fixed pitches. Row 1 plays the 1st held note, row 2 the 2nd, and so
  on; with fewer held notes than rows, higher rows wrap with an octave
  offset. Pattern presets (Up, Down, UpDown, Random, Chord-Hold, Chord-Stab)
  give you a starting pattern to tweak. Latch mode keeps notes held after
  release. A step can be flagged as a chord-stab to play all held notes
  at once instead of the single indexed note.
- **Chord** — rows are scale degrees (I–VII diatonic, plus extended rows for
  borrowed chromatics). Placing a cell fires a full chord on that degree.
  Voicing (triad/7th/9th/11th/13th/sus2/sus4), inversion, and spread are set
  per Act, with per-step p-lock overrides.

## Working the grid

Interaction patterns are consistent across Act, Block, and Song panels:

- **Click** to place or toggle a step.
- **Shift-click** a note to show it in the Inspector (see below) without
  changing anything.
- **Right-click** for context menu (trig conditions, ratchet count, etc).
- **Drag-select** (Cmd+drag) across step columns for range operations —
  right-click inside the selection for copy / cut / paste / nudge / reverse
  / clear.
- **Click-and-drag on a placed note**: vertical drag adjusts velocity,
  horizontal drag adjusts gate length. Grabbing the right edge of a note and
  dragging extends its length across multiple steps.

### Start from...

An empty Act shows a card over the grid: **Beat**, **Bassline**, **Chords**
or **Melody**. Each one picks the mode, writes a first pattern with the
generator and opens the GEN panel so you can steer it. A bassline or melody
follows the song's chord track (or the first Poly Act with chords) and takes
its length, so the two loop together. Starting from Chords also makes that
Act the chord track if there is none yet. Clicking the grid anywhere else
still draws notes as usual.

### Inspector

**Inspect** on the left rail docks a column beside the grid showing one note
and its step, every setting editable: pitch up or down (Shift for an
octave), velocity, length, gate, chance, slide (Mono), delete, and for the
step its ratchet, nudge, condition and mute. Placing a note, grabbing its
edge or right-clicking it shows it there; **Shift-click** shows a note
without changing it (a plain click on a note removes it). Each slider drag
is one undo step.

### CC lanes

The **CC** chip opens a strip under the grid where you draw a controller
value per step: drag to paint (a fast stroke ramps between points),
right-click or Alt-drag to clear. Click the lane label for the menu: four
lanes per Act, the controller for each (common ones by name, or any CC
number) and clear. A lane you draw in before choosing takes cutoff,
resonance, mod wheel or expression. Values go out on the Act's channel when
the step plays, only when they change, and are included in the MIDI
drag-export. Lanes belong to the Act, so they survive a mode switch.

### Recording

**Rec** in the top bar records from your MIDI keyboard (the Arp input
channel setting filters it). While the transport runs, each note lands on
the nearest step of the Act that is playing, overdubbed, with the length you
held it for. While stopped it is step input: each note or chord fills the
red cursor column and the cursor moves on when you let go (it starts at the
note you last inspected). Mono replaces the step, Drum keeps notes that
match a lane. One undo step per take. While armed, what you play is passed
through so you can hear it.

### Chord track

Pick one Poly Act as the song's chord track with the **Follow** chip (or let
the start card do it). Mono, Poly and Arp Acts can then follow it as they
play: **Transpose in key** moves a riff by each chord's root, counted in the
Act's scale, so it stays in key; **Snap to chord tones** pulls each note to
the nearest note of the chord. The notes you wrote stay as they are. The
progression runs against the song's timeline, so it carries on across Act
and Block switches, and a gap in the track holds the last chord.

### Step conditions

The strip under the grid (labelled COND) shows each step's trig condition:
`1:4` fires on the first pass of every four, `50%` is a coin flip, `PRE`
fires only if that step fired last time, `!PRE` only if it did not, and
`ONCE` fires once per transport run, `1ST` fires on the step's first pass
and `!1ST` on every pass after it. `FILL` plays only while the **Fill**
button in the top bar is on and `!FILL` drops out while it is, so you can
build a fill into the pattern and perform it. Tap Fill to latch it, hold it
for a fill that lasts as long as you hold. Fill is also a host parameter, so
it can be automated or mapped to a controller. Ratios go up to 8: pick
**Every M passes** to fire on any N of every M (1 to 8). Click a column in
the strip to set or clear its condition. A condition on an empty step is
drawn faint. Notes with their own chance below 100% show the percentage in
their corner.

When the DAW is cycling, **Settings > Clock > Host loop: step conditions**
decides what each pass of the cycle means. **Restart each pass** (the
default) counts every pass from the loop start, so ratios, `PRE`, `1ST` and
`ONCE` behave the same on every pass. **Count across passes** keeps
counting, so a `1:2` step in a one-bar cycle plays every other pass and
`1ST` plays only on the first.

### Polymeter (Drum mode)

Right-click a lane name and pick **Loop length** to make that lane loop
over fewer steps than the Act, for example a 12-step hat or a 5-step perc
against a 16-step kick. You can also grab the end of a lane (the boundary
after its last step) and drag it left or right; a tag shows the length as
you drag, and dragging back to the Act length makes the lane follow the
Act again. The lanes drift against each other and only line
up again after the least common multiple of their lengths. A polymetric
lane shows its length next to its name, steps past its end are shaded,
and it gets its own playhead outline. The Act length is always the
longest loop, so lengthen the Act if you want a lane longer than 16.
Trig conditions count each lane's own visits, per-lane Euclidean fills a
lane across its own length, Reverse and Rotate keep each lane inside its
loop, and dragging the Act out as MIDI exports the full cycle (up to 64
bars).

**Rate** (in the same lane menu) runs a lane at its own speed for true
polyrhythm: x1/2, x2/3, x3/4, x4/3, x3/2 or x2. At x3/4 a lane plays three
of its steps in the time of four Act steps, so a 16-step hat at x3/4
against a straight kick is a 3-over-4 feel. Gates and ratchets stretch with
the lane step. Rate and loop length combine, the lane label shows both
(`5 x2`), and the lane gets its own playhead.

**Swing** (same menu) lets a lane follow the Act's swing or set its own:
Straight, 10, 25, 50, 66 or 80%. Swing a hat while the kick stays straight,
or swing the Act and set the kick lane to Straight. A lane with its own
swing shows it on its label (`S50`). Lanes that share a step but swing
differently fire as separate hits, so a percentage condition on that step
rolls once for each of them.

### Chord Assist (Poly mode)

With Chord Assist on, placing a single note in Poly mode stamps a full
chord — the root plus the chord tones implied by the current voicing and
inversion settings — instead of just one note. A dashed ghost preview shows
what will be stamped before you click. Useful for sketching chord-based
parts without switching to Chord mode.

### Generator (GEN)

Click **Gen** on the left rail to open the generator under the grid. It
writes the current Act from a handful of knobs, and every knob re-renders
the pattern as you move it, so you can steer it while it plays. **Dice**
rolls a new seed (same knobs, new pattern); the bar over the grid lets you
step back through the seeds you have tried, keep one or revert to what you
had. Undo works throughout. Settings are saved with each Act.

**Melody and Bass (Mono and Poly)** work like a Turing Machine: a loop of
**Length** steps that repeats, with **Change** deciding how often a note
flips as it goes round. At 0 the phrase is locked and repeats exactly; a
little drifts it slowly; all the way up is a new note every step. **Next**
turns the loop one more pass, so with a bit of Change you can nudge a phrase
along until it says what you want. Notes always sit in the Act's scale.
**Density** sets how many steps play, **Range** and **Octave** where it
sits, and **Smooth** keeps it moving by step instead of leaping. Pick a Poly
Act under **Chords** and the melody lands chord tones on the beats, or, in
**Bass**, plays roots, fifths and octaves that follow the chords.

**Chords (Poly)** writes a four-chord progression in the Act's key (one
chord per quarter of the Act), stacked in thirds, with **Smooth** choosing
inversions that move as little as possible and **Density** setting the
rhythm from held chords to stabs and pushes. **Next** picks the next
progression.

**Beat (Drum)** writes a groove in a style (House, Techno, Electro, Funk,
Hip-hop, Boom bap, Garage, D&B, Jungle, Half-time, Broken): backbeat first,
kicks picked for the amount of **Syncopation** you ask for, hats with
accents, ghost notes around the snare (**Ghosts**), and over a 2 to 4 bar
Act an answer bar and a turnaround fill into the top (**Fills**). It only
writes to the kit's own lanes and leaves lanes it does not know alone.
**Thin** strips the weakest hits (never the downbeat) and **Thicken** adds
hits where each drum suggests. The beat ideas come from The Breakery,
DOWNBEAT and Clatter.

**Breakery (Drum)** is a second drum engine in the same style menu, under
its own **Breakery** heading. It is a port of the groove engine from
[The Breakery](https://github.com/clickysteve/the-breakery) and writes
whole breaks: a kick and snare foundation scored for syncopation, a hat or
ride timekeeper with accent cycles and open lifts, ghost figures and drags,
and a phrase plan (groove, variation, answer, turnaround) with fills,
stutters, chops, snare rolls and tom runs. Pick a recipe (Funk, Hip-hop,
Jungle, Broken, Boom bap, Hardcore, D&B, Half-time, Garage, Electro,
Breakcore) and steer it with **Density**, **Complexity**, **Syncopation**,
**Ghosts**, **Variation**, **Fills** and **Toms**.
It is a helper, not a takeover. The **Drums** button picks which parts it
may write (kick, snare, cymbals, toms, perc); everything else in the Act is
left exactly as you had it, so you can keep a hand-played kick and let
Breakery write the hats. It never changes the Act length, lane loop lengths,
swing or rate, never touches lanes it does not recognise (the default kit's
FX lane included), and only turns a stroke into a ratchet when that drum is
alone on its step. Dice, Next and Keep / Revert work as for every other
generator. The Breakery is MIT licensed.

Right-click **Gen** (or press **Tools** in the panel) for the transforms
below.

### Note entry helpers

Available from the rail's Gen button (right-click, or Tools in the panel):

- **Euclidean** — distribute N notes evenly across M steps.
- **Randomise-within-scale** — fill empty cells with random in-scale notes.
- **Musical pattern presets** — four-on-floor, syncopated, Latin, breakbeat,
  etc. (especially useful in Drum mode).
- **Invert** — flip grid content vertically (pitch mirror).
- **Reverse** — flip grid content horizontally (step mirror).
- **Transpose** — shift all notes ±N semitones or ±N scale degrees.

### Keep or revert a variation

The generator's Dice and Next, and Mutate, Evolve, Humanize and Randomise
(in the Tools menu), open a small bar over the grid. **Again** rolls another variation from the one showing,
the arrows step back and forth through the versions made so far, **Keep**
closes the bar on the current one and **Revert** goes back to the pattern
as it was before the first variation. Any other edit to the Act ends the
run, and every step is undoable with Cmd+Z.

### Preview / audition

Hovering or clicking a step auditions it by sending a real MIDI note to
whatever synth is routed downstream — no separate built-in sound, so preview
always matches playback. Modifier-click auditions a step without the
sequencer running.

## LFOs

Four LFO slots per Act (sine, triangle, saw, square, sample-and-hold, AHD
envelope, velocity follower, or a shape you draw: 16 points, stepped or
smoothed, drawn with the mouse in the MOD panel or on a Launchpad; choosing
Drawn starts from the shape you were on), tempo-synced or free-rate. Each can target an
internal parameter (velocity, gate length, swing offset, probability bias,
Act rate, any p-lockable parameter) and/or emit as MIDI CC output — so an
LFO can modulate Grid Theory's own playback and drive an external synth's
mod wheel or filter cutoff simultaneously.

## MIDI I/O

- **Note out** — each Act has its own MIDI channel, so different Acts can
  drive different synths.
- **CC out**: from LFOs configured with a CC destination, from CC lanes,
  or from p-locks targeting CC parameters.
- **Note in**: recording into the grid with **Rec** (overdub while
  playing, step input while stopped; see Recording). In Arp mode, Note In
  is the held-chord source.
- **CC in** — MIDI Learn: right-click any knob/parameter → "MIDI Learn" →
  move your hardware controller.
- **Program Change in** — switches Acts (PC 0–15 → Act A–P).

### DAW routing recipes

- **Logic Pro** — target synth on the channel strip, Grid Theory in the
  MIDI FX slot above it. Single track, no routing needed.
- **Ableton Live / Bitwig / Studio One / Cubase / Reaper** (VST3, v0.2+) —
  Grid Theory on one MIDI track, target synth on another, with the synth
  track's MIDI input set to Grid Theory's track output.

## Hardware controllers

Grid Theory can drive a Novation Launchpad directly, and can either light up
a LinnStrument's scale or turn it into a 16 x 8 step grid. Both are for sketching: tap a pattern in, hear it,
record the result into your DAW. Settings > Controllers turns each one on
or off and shows whether it is connected. Devices are picked up when you
plug them in; there is nothing to configure in your DAW.

### Launchpad

Works with every grid Launchpad: Pro MK3, X, Mini MK3, the original
Launchpad Pro (2015), MK2, and the original Launchpad, Launchpad S and
Launchpad Mini (MK1 / MK2). The Launchpad goes into programmer mode (or its
plain grid layout on the older models) while Grid Theory has it, and back
when you close the plugin. A dashed box on the grid
shows which steps and rows the pads are showing.

Eight views. The view buttons cycle: tap STEP for STEP, again for NOTE,
Shift + STEP for MOD; tap ACTS for ACTS, again for ARRANGE, Shift + ACTS for
GEN; tap KEYS for KEYS, again for SCALE. The ACTS view also has a launcher
row, and the Pro MK3 and 2015 Pro have direct buttons (table below).

- **STEP**: 8 steps x 8 rows of the current Act, in the Act's scale (drum
  lanes in Drum mode). Tap an empty pad to add a note at the pad's
  velocity, tap a note to remove it, hold a note and tap further right on
  its row to set its length. Hold LENGTH and tap a pad to set the Act
  length. Arrows page through steps and scroll rows; with Shift they jump
  an octave or to the first or last page. FOLLOW makes the pages chase the
  playhead. In Poly with Chord Assist on, a tap stamps the whole chord
  (and plays it); a tap on a chord clears the step.
- **NOTE**: per-step editing, eight steps at a time. The bottom row picks
  VEL, GATE, CHANCE, NUDGE, RATCHET, COND (step condition), SLIDE (Mono)
  or MUTE; the seven rows above are its value, drawn as a bar per step.
  Hold one column and tap another to ramp between them (VEL, GATE, CHANCE,
  NUDGE). CLEAR + a column resets it. In Drum mode the per-note values
  edit the lane you tapped last in STEP (Up / Down change it).
- **MOD**: the bottom row picks LFO 1-4 or CC lane 1-4.
  - A CC lane: tap a height per step (seven levels; tap the top of a bar to
    clear it; hold + tap ramps at full resolution). Shift + CLEAR clears
    the lane.
  - An LFO: rows for shape, rate (plus a sync toggle), depth, target
    (none / velocity / gate / chance, or CC 1 / 11 / 71 / 74 out), reset on
    Act switch and smooth, with a live phase meter while the Act plays.
    Tap the LFO's pad again (or choose the Drawn shape) to DRAW it: 16
    points, eight at a time (Left / Right), centre line on row 4, hold +
    tap to draw a ramp.
- **GEN**: the generator on the pads. Drum: the top two rows pick the beat
  style, then faders for density, syncopation, ghosts, hats and fills.
  Mono / Poly: role (melody, bass, chords), follow-the-chords and range on
  top, faders for density, change and smooth, then register length and
  octave. Bottom row: DICE, NEXT, then THIN / THICKEN (Drum) or octave
  down / up, then MUTATE, HUMANIZE, rotate left / right. Moving a fader
  re-renders the current take; UNDO steps back through takes. Arp Acts get
  the transforms only.
- **KEYS**: play the Act's scale, rows a fourth apart, root lit and the
  chord track's tones in green. Press REC to record what you play, or put
  the Act in Arp mode to arpeggiate it. Drum Acts get a 4x4 pad block.
- **SCALE**: the key on two piano rows, 13 scales, Chord Assist voicing
  (triad / 7th / 9th / sus2 / sus4) and inversion, Chord Assist on / off,
  chord-track follow (off / transpose / snap), make this Act the chord
  track, and the Act's octave.
- **ACTS**: top two rows pick Acts (hold one and tap another to copy it
  there), next two rows pick Blocks, then Mono / Poly / Drum / Arp and Act
  lengths, SEQ / SONG and the four START pads (Beat, Bass, Chords,
  Melody: they pulse while the Act is empty and do what the START card
  does), a launcher row for GEN / NOTE / MOD / SCALE / ARRANGE, and the
  Act's step rate.
- **ARRANGE**: the focused Block's cells (32 at a time, Left / Right). The
  bottom two rows are Act brushes (default: the Act you have selected);
  tap a cell to paint it, tap it again to empty it, hold one cell and tap
  another to fill the range. Row 3 has the BLANK (silence) and ERASE
  brushes and Block lengths 4 / 8 / 16 / 32; LENGTH + a cell sets any
  length. The playing cell is lit.

Right column, top to bottom: REC, UNDO (Shift: redo), CLEAR (hold + pad:
clear that step; Shift: clear the Act), DUPLICATE (Shift: halve), LENGTH,
FOLLOW, FILL (hold), MUTE.

The other buttons, per model (button names as printed on the hardware):

| | X / Mini MK3 / MK2 / S / Mini / original | Pro MK3 | Pro (2015) |
|---|---|---|---|
| Arrows | top row: Up, Down, Left, Right | Left / Right on top, Up / Down in the left column | top row: Up, Down, Left, Right |
| ACTS view | Session | Session | Session |
| STEP view | Note (X), Drums (Mini MK3), User 1 (MK2, S) | Sequencer | Device |
| KEYS view | Custom (X), Keys (Mini MK3), User 2 (MK2, S) | Note | Note |
| Shift | Capture MIDI (X), User (Mini MK3), Mixer (MK2, S) | Shift | Shift |
| Direct views | | Chord (= GEN), Custom (= MOD), Projects (= ARRANGE) | User (= GEN) |
| Extras | | Clear, Duplicate, Fixed Length (= LENGTH), Record and Record Arm (= REC), Mute; the Track Select row picks Acts A-H (Shift: I-P) | Undo, Delete (= CLEAR), Duplicate, Record and Record Arm (= REC), Mute |

The Mini MK1 / MK2 print 1-8 on the top row instead of names; the order is
the same. The S, Mini and original Launchpad can only show red, amber and
green, so colours are approximated.

**Velocity.** The X and Pro MK3 pads are velocity sensitive and notes go
in as hard as you hit them. The Mini MK3 is not (Novation's own Launchpad
comparison lists no expressive pads for it, and its programmer's reference
has no velocity or aftertouch settings), and the MK2, S, Mini and original
send a fixed 127. Those, and the on-screen pads, enter notes at the
**entry velocity** instead: hold Shift (User on the Mini MK3) in STEP or
KEYS and the grid becomes a staircase of 8 levels (16, 32, 48, 64, 80,
100, 112, 127); tap a column to pick one. It is also in Settings >
Controllers, and NOTE > VEL still reshapes notes afterwards.

**X and Mini MK3 extras.** These two can scroll text, so the view's name
(with the Act letter, e.g. "NOTE B") scrolls across the pads when it
changes, as do NOTE parameters and MOD targets. Any press stops it. They
also take a brightness level from Settings > Controllers (the same 8 steps
as their Setup menu) while Grid Theory drives them, and get their own
setting back when it lets go. The Pro MK3's reference has neither
command, so it gets neither. On the 2015 Pro, Grid Theory uses its Standalone port; if
detection ever picks the wrong one, choose the port in Settings >
Controllers > Launchpad device.

Grid Theory talks to the Launchpad's own MIDI port. Your DAW sees that
port too, so stop it recording from it or every pad press also reaches the
track as a note. In Logic: Settings > MIDI > Inputs, untick the Launchpad.
If several Grid Theory instances are open, the hardware follows the window
you opened last; Settings > Controllers > "Hardware follows this window"
moves it.

### Pads on screen

The rail's **Pads** button docks an on-screen Launchpad next to the grid.
It drives exactly the same code as the hardware, so with nothing plugged
in it is a full stand-in (pick the Mini MK3 / X or Pro MK3 layout), and
with a Launchpad connected it mirrors it. Click a pad to press it; a
right-click (or Cmd-click) holds it down until you click it again, which
is how SHIFT, CLEAR, LENGTH, copy and ramp gestures work with a mouse.

### LinnStrument

Settings > Controllers > LinnStrument has three settings:

- **Off.**
- **Scale lights.** Play it into Grid Theory like any keyboard. Its note
  lights show the current Act's scale, with the root as the accent colour
  (or, while playing, the chord track's current chord). This overwrites the
  LinnStrument's own note-lights setting.
- **Grid surface.** Grid Theory puts the LinnStrument in its User Firmware
  Mode and it becomes a 16 x 8 step sequencer with real strike velocity.
  This is built for the LinnStrument 128. A 200 uses its left 16 columns
  for the step views and all 25 in KEYS. Untick the LinnStrument's port in
  your DAW (Logic: Settings > MIDI > Inputs), or the grid presses reach the
  track as notes. Turning the setting off, closing the plugin, or holding
  OS Update in the LinnStrument's Global Settings gives it back.

The grid surface has three views:

- **STEP** shows one bar of 16ths by 8 rows: scale rows, or drum lanes in
  Drum. Press a cell to add a note at the velocity you played it. Press a
  note to remove it. Press and slide right to draw the note's length.
- **NOTE** shows the steps as faders, with rows 1-7 as 7 levels. The top
  row picks the parameter: VEL, GATE, CHANCE, NUDGE, RATCHET, COND, SLIDE or
  MUTE. Hold one column and press another to ramp between them.
- **KEYS** is a chromatic keyboard with rows a fourth apart. Scale tones
  are blue, the root green, and chord-track tones yellow. REC records it and
  Arp arpeggiates it. In Drum, each row plays one lane.

The left switches keep their printed order, bottom to top:

| Switch | Grid surface job |
| --- | --- |
| Global Settings | Unchanged (the firmware keeps it) |
| Split | REC |
| Switch 2 | UNDO (hold it and press a cell to redo) |
| Switch 1 | CLEAR (hold it and press a cell) |
| Octave / Transpose | NAV (hold) |
| Volume | MENU (tap: stays open; hold: open only while held) |
| Preset | KEYS |
| Per-Split Settings | STEP / NOTE |

Holding NAV shows, top to bottom:

- pages 1-4 and FOLLOW;
- scroll up an octave, then up a row;
- recentre;
- scroll down a row, then down an octave;
- the Act length (press a column to set it).

MENU rows, top to bottom:

1. Acts A-P (hold one and press another to copy it).
2. Blocks.
3. Mode, length and step rate.
4. Undo, redo, duplicate, halve, SEQ, SONG, FILL, MUTE, clear Act, and the
   four START buttons.
5. GEN (dice, next, thin / thicken or octave, mutate, humanize, rotate),
   chord follow, chord track, and octave.
6. The NOTE parameters and chord assist.
7. Key and scale.
8. The views and FOLLOW.

The LinnStrument's 10 LED colours have no brightness levels, so a note's
start and its tail use two different colours.

Every byte comes from Roger Linn Design's firmware repository (release
2.3.4: `user_firmware_mode.md`, `midi.md` and the firmware source). Firmware
2.3.4 cannot report whether it is a 128 or a 200, so set the size in
Settings. Firmware that answers the model query (NRPN 272, in the
repository's unreleased 2.4.0) sets the size by itself.

## Transport and global controls

- **Clock source** — Host-sync (default), Internal, or MIDI-slave. Tap tempo
  available on Internal clock.
- **Swing** — per-Block.
- **Micro-timing** — per-Act humanisation knob.
- **Panic** (all notes off) and **Global Mute** — top-bar buttons, both
  automatable.
- **Block Freeze** — pauses Block advancement while the current Act keeps
  looping; automatable, so Logic's arrangement can drive it.

## Further reading

[DESIGN.md](DESIGN.md) is the full design reference — every decision behind
the data model, sequencer semantics, and UI is documented there in detail.
