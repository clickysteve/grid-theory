# Generative / algorithmic MIDI plugins, DAW devices and apps — ideas for Grid Theory

Scope note: about 17 searches and fetches (Dec 2026). Each item under "Cited Findings" has a source. Items marked **[unverified, prior knowledge]** come from the researcher's background knowledge and were NOT confirmed this session. They are kept in Inferences/Gaps so the writer can choose whether to verify or drop them. Grid Theory (GT) already has: a Turing Machine melody generator, chords, BEAT + Breakery drum engines, Euclidean, Mutate/Evolve, Humanize, Thin/Thicken, Keep/Revert with Dice/Next, trig conditions, polymeter, per-lane rate/swing, LFOs, CC lanes, chord track, and multi-step selection.

---

## 1. Ableton Live 12 MIDI Tools (Generators + Transformations): the best-documented "generate into the timeline" model

### Takeaway
Live 12 treats generation as *non-destructive, parameterised operations on a time range*. You get an Auto Apply / Apply toggle, scale-aware pitch, and an Apply that rolls a new random result. Most of the value is in small, separable **transformations** (permute one dimension, fill gaps, ornaments, strum, time warp), not in big "make me a song" generators. Many map directly onto GT's grid and selection model.

### Cited Findings
- **Application model:** Auto Apply is on by default, so changes appear immediately. With it off, changes apply only on **Apply** or Cmd+Enter, and turning it off restores the original notes. **Reset** restores parameters without touching notes. Undo/Redo covers note changes only, not parameter changes. — [Ableton Live 12 manual, MIDI Tools](https://www.ableton.com/en/live-manual/12/midi-tools/)
- **Scope:** Transformations act on the note selection, else the time selection, else the clip loop, and replace the affected notes. Generators take no input and act on the time selection or clip loop. The manual is inconsistent on overlap: one passage says generated notes replace existing ones, another says they are added unless they overlap. — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
- **Scale awareness:** with a clip scale enabled, pitch parameters use scale degrees instead of semitones. Stacks sets its root to the scale root. Seed and Shape turn purple when a scale is active. — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
- **Re-roll semantics:** reapplying gives different results for several tools. Recombine's Shuffle makes a new permutation on each Apply, Span's Variation makes new lengths, Ornament adds more flams or graces each time, Connect's placement is random, LFO Random has a Reseed button, and Euclidean has a randomise button for voice rotations. — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
- **Generators:**
  - **Rhythm:** a repeating pattern of up to 16 steps on one pitch or pad. Controls: Steps, Pattern (placement shape), Density, Step Duration, **Split (chance a step halves)**, Shift, Velocity, **Accent / Accent Frequency / Accent Offset**. — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
  - **Seed:** random notes within pitch, duration and velocity ranges, plus Voices (max simultaneous notes) and Density (notes as a % of the pitch range). — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
  - **Shape:** distributes notes across a pitch range following a **drawn or preset contour**. Controls: Min/Max Pitch, Rate (minimum note length), Tie (chance a note extends to the next), Density (% of the shape populated), Jitter (pitch randomisation inside the range). — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
  - **Stacks:** chords or progressions picked on a **Tonnetz-based Chord Selector Pad**, with add/delete chord buttons. Per chord: Root, Inversion (positive cycles inversions up, negative an octave down), Duration and Offset in eighths of the chord length. Custom banks are .stacks JSON files. — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
  - **Euclidean** (M4L): up to 4 voices, per-voice rotation plus randomise, per-voice pitch/velocity, shared Steps/Density/Division. — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
- **Transformations:**
  - **Arpeggiate:** bakes the Arpeggiator's 18 styles into notes. Controls: Style, Distance, Steps, Rate, Gate. — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
  - **Chop:** divides notes into 2–64 parts, with Gaps (positive values gap after N notes, negative insert N gaps after each), pattern toggles, Emphasis plus Stretch Chunks 2–8x, and Variation (random start/end jitter). — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
  - **Connect:** fills gaps between notes with random notes. Controls: Spread (max pitch deviation), Density (% of gaps filled), Rate, Tie (chance to extend to the next original note). — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
  - **Ornament:** Flam (one note before each note: position, velocity) or Grace Notes (Pitch High/Low/Same, Position, Velocity, **Chance**, Amount). Negative position prepends. — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
  - **Quantize:** with Amount (partial quantise) and start/end/both. — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
  - **Recombine:** **permutes ONE dimension** (Position, Pitch, Duration or Velocity) across the selected notes with Shuffle, Mirror or Rotate, applied in that order. — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
  - **Span:** Legato, Tenuto or Staccato (half the smallest gap), plus Offset and Variation. — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
  - **Strum:** Strum Low / Strum High (each up to one grid step) plus **Tension** (exponential spacing). — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
  - **Time Warp:** a speed curve with 1–3 breakpoints mapped onto the selection (accelerando/ritardando), with Quantize and Preserve Time Range options. — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
  - **Velocity Shaper** (M4L): a breakpoint envelope bounded by min/max, with Loop (repetitions) and Rotate. — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
  - **Glissando / LFO:** MPE-only (pitch bend / slide / pressure curves). — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)
- **Extensibility:** third-party tools are Max .amxd files dropped in `User Library/MIDI Tools/Max Generators|Max Transformations`. The manual documents no programming API beyond Max. — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/)

### Inferences (ideas for GT)
- **Gen into selection:** GT already has Cmd+drag column selection. Make every GEN item and transform respect it, like Live's selection, then time selection, then loop rule (e.g. "Dice the last 4 steps only" = an instant fill).
- **Recombine per dimension:** add "Shuffle / Mirror / Rotate *pitch only*" (keep rhythm), "*velocity only*", "*rhythm only*" (keep pitch order). GT's reverse/rotate currently move whole steps. Separating dimensions is the big win: a Turing riff's rhythm with a rotated pitch order.
- **Connect = passing tones:** fill gaps between Mono notes with in-scale passing or approach notes (Spread, Density, Tie). Pairs well with the chord track (chromatic approach into the next chord root).
- **Ornament:** flam and grace notes as a *pre-step* sub-event (negative offset, lower velocity). GT has ratchets but nothing that lands *before* the beat. A per-note "Flam" field in the Inspector, plus a Grace Chance.
- **Rhythm's Split** = probability that a step ratchets x2, re-rolled per pass rather than baked. A new p-lock: "ratchet chance".
- **Strum with Tension** for Poly/chord-assist chords, baked into per-note nudge (GT has per-step nudge only. Per-note nudge would be needed, or strum as an engine-time parameter).
- **Time Warp:** bake an accelerando/decel curve into `timingNudge` across an Act (bounded to ±0.5 step), giving "drunk drummer" or "rushing fill" shapes. A great fill generator for the last bar.
- **Shape (constraint painting):** let the user *draw a contour* over the grid with the mouse and generate notes along it (Density / Tie / Jitter / Rate). GT's grid is the canvas already. This is the most "GT-native" idea in Live 12.
- **Stacks' Tonnetz pad** as an alternative chord-track editor: neighbouring triads one move away (P/L/R transforms). It makes non-diatonic but smooth progressions discoverable. GT's chord generator is diatonic-table based.
- **Auto Apply vs Apply:** GT's knob = Tweak-in-place already behaves like Auto Apply. Consider a "Preview" mode where generation plays from a shadow buffer and nothing is written until Keep (see XO Playground below).
- **Velocity Shaper with Loop + Rotate:** a bakeable velocity envelope tool. GT's LFOs do this live but cannot be printed into steps.

### Gaps
- No reception data gathered for Live 12 MIDI Tools specifically. **[unverified, prior knowledge]** Users generally praised Recombine, Strum and Stacks and found Seed too random to be useful alone.
- The replace-vs-add behaviour of generators is inconsistent in the manual itself.

---

## 2. DAW-native "session player" and Note-FX generation (Logic, Bitwig)

### Takeaway
Logic's Session Players frame generation as *a performer with a style*. The controls are an intensity/complexity axis, Regenerate for a "subtly different take", and following the chord track AND the rhythm of other tracks. Bitwig's Note FX make generation *live and physical* (bouncing balls, decaying bounces, per-unit chance chord builders) rather than baked.

### Cited Findings
- Logic's guide lists the Session Player types **Keyboard Player, Bass Player, Drummer and Synth Player** (Synth Bass / Synth Keyboard, with Synth Player styles and **LFO settings**). It also lists topics: Regenerate a performance, Create a custom pattern, "Choose chords a Session Player region follows", "**Follow rhythm of chords and other tracks**", "Analyze the chords in audio or MIDI regions", and "Convert Session Player regions into MIDI or pattern regions". — [Apple Logic Pro User Guide (Mac) index](https://support.apple.com/guide/logicpro/session-players-overview-lpff8a4a3f9b/mac)
- Session Player Editor sliders: higher settings give greater complexity or intensity, and the performance settings are common to all Session Players. — [Apple Logic Pro guide (Mac)](https://support.apple.com/guide/logicpro/lgcp74b34026/mac); [Apple Logic Pro for iPad guide](https://support.apple.com/guide/logicpro-ipad/lpipdc3bba32/ipados)
- **Regenerate** gives "a subtly different version of the performance without editing any settings". It is more noticeable with complex styles or higher complexity/fill settings. — [Apple Logic Pro for iPad guide](https://support.apple.com/guide/logicpro-ipad/lpipdc3bba32/ipados)
- The Arrangement and Chord tracks tell Session Players which section they are in and what notes to play. A player can follow the Chord track or chords embedded in the region. — [Sound On Sound, Logic Pro Session Players](https://www.soundonsound.com/techniques/logic-pro-session-players)
- **Bitwig Note FX** — [Bitwig user guide, Note FX](https://www.bitwig.com/userguide/latest/note_fx/):
  - **Ricochet:** notes become bouncing balls in a polygonal room. Each collision with a ball or wall triggers a note at the collision velocity. Controls: Ball Speed / Radius / Damping, Launch Mode (Random, **Bar Sync** angles tied to bar position, Manual angle), **Room Sides 3.0–8.0 (fractional)**, Room Orientation, Room Spatialization (position to pan/timbre).
  - **Dribble:** each note bounces until its energy runs out (decaying, accelerating repeats). Controls: First Bounce (time or tempo 16ths), Damping (0% = endless equal bounces), Shortest Bounce, Hold Last Note.
  - **Multi-note:** up to 8 note units per incoming note, each a relative pitch/velocity, with **Chance per unit** and Spread (velocity random), plus Learn Chord.
  - **Echo:** a tempo-sync repeater with Repetitions (or infinite), Time with a Random option, Gate, and per-repeat velocity and pitch scaling limited to a range.
  - **Randomize:** randomises pitch (quantisable, bipolar), velocity, timbre, pressure, pan and gain around current values at each note start. **Note Repeats** has Chance. The Arpeggiator has 17 patterns, a global Randomize (velocity/timing/duration) and Octave modes Broad / Thin / 1-by-1. **Stepwise** has Randomize functions.
- Bitwig Grid's **Dice** module is a uniform random generator (a Bipolar option was added in 4.2), used with Probabilities and Sample & Hold modules to build stochastic sequencers. — [Bitwig 4.2 release notes](https://downloads.bitwig.com/4.2/Release-Notes-4.2.html); [Polarity, stochastic sequencer in the Grid](https://polarity.me/posts/polarity-music/2023-11-02-stochastic-sequencer-sig-in-the-bitwig-grid/)
- A forum limitation: Note Echo's delay cannot be modulated per voice in Poly mode, so random delay shifts all simultaneous notes equally. — [KVR Bitwig forum](https://www.kvraudio.com/forum/viewtopic.php?t=517202)

### Inferences (ideas for GT)
- **Follow rhythm of another Act** (Logic): a Bassline generator option "Lock to kick". It reads the chord-track Act's or a Drum Act's kick lane and puts bass notes on (a subset of) those hits. GT already maps chords across Acts by time (`chordMapFromAct`), so a rhythm map is the same plumbing. A very high-value feature for groove coherence.
- **One XY pad per generator: Complexity x Intensity** (Logic's two universal axes). GT's GEN panel has many knobs. A 2-D macro pad mapped per role (Beat: density x syncopation, Melody: change x range) would be faster and pad-controller friendly (Launchpad GEN view).
- **Regenerate = "subtly different"**: GT's Dice re-seeds fully. Add a **"Nudge seed"** (Regenerate) that keeps the structure and only perturbs low-order decisions (e.g. reuse the seed but flip N register bits, or re-roll only ghosts/fills). That gives a middle ground between Dice and Mutate.
- **Dribble as a ratchet shape:** ratchets now are evenly spaced. Add ratchet curves: Bounce (accelerating, decaying velocity), Ramp up, Ramp down. Cheap to implement in `fireStep`, and musically huge for trap, IDM and fills.
- **Ricochet-style "Bounce" generator:** a seeded deterministic physics sim (balls in an N-sided room, fractional sides) rendered *into the 64-step grid*, with wall index mapped to a drum lane or scale degree. "Bar Sync" launch makes it loop-stable. Generate-into-grid keeps GT's WYSIWYG ethos.
- **Per-tone chance on chord assist** (Multi-note): each stacked tone gets its own chance, so voicings breathe. GT has per-note chance already, so this is just a chord-assist stamping default.
- **Echo with pitch-per-repeat** as a GEN transform (repeat count, spacing, velocity decay, pitch step in scale degrees) gives "MIDI delay melodies" baked into steps.

### Gaps
- Could not fetch the Session Player Editor detail pages (only the index). The XY-pad UI, the Drummer's per-kit-piece sliders and the Keyboard Player's voicing controls are **[unverified, prior knowledge]**: Logic Drummer historically used a Loud/Soft x Simple/Complex XY pad, per-instrument pattern sliders, a Fills knob and a Swing knob.
- Logic Step Sequencer "randomise" options were not researched.
- No reception data gathered for Session Players. **[unverified]** Users generally liked them as sketch tools but criticised genre range.

---

## 3. Evolutionary, genetic and crowd UX (Microtonic Patternarium, Synplant)

### Takeaway
Sonic Charge pioneered two generative UX metaphors that no MIDI step sequencer seems to have adopted. The first is **crowd-voted breeding** of patterns: generations of 1000, each child the cross of two random parents, with votes weighting parent selection. The second is **planting a seed and dragging out branches**, where mutation distance is controlled by gesture. Both are natural extensions of GT's existing VariationRun history.

### Cited Findings
- Patternarium is "an online collaborative patch randomizer" for Microtonic: computer-generated patterns created through principles of evolution. — [Synthtopia, 2010](https://www.synthtopia.com/content/2010/06/08/sonic-charge-patternarium/); [Ask.Audio review](https://ask.audio/articles/review-patternarium-by-sonic-charge-how-your-vote-can-change-beats-around-the-world)
- Breeding: the servers regularly spawn new generations of 1000 unique patterns, each the cross product of two other patterns picked at random. Votes up or down make a pattern more likely to be picked as a parent. Voting is only enabled on the latest generation. Output patterns are public domain. — [Synthtopia](https://www.synthtopia.com/content/2010/06/08/sonic-charge-patternarium/); [Ask.Audio](https://ask.audio/articles/review-patternarium-by-sonic-charge-how-your-vote-can-change-beats-around-the-world); [MATRIXSYNTH](https://www.matrixsynth.com/2010/06/microtonic-patternarium-and-tonic-beta.html)
- The current Patternarium page still offers "thousands of computer generated Microtonic presets": listen online, download or copy into Microtonic, and vote in the "rhythm evolution". It does not document the algorithm. — [Sonic Charge Patternarium](https://soniccharge.com/microtonic/patternarium)
- A forum post mentions a Patternarium 2.0 public beta (undated). — [Sonic Charge forum](https://cdn.soniccharge.com/forum/topic/1336)
- Interactive-evolution music research (Dahlstedt) is the academic lineage. — [Dahlstedt, DMU paper](https://www.dmu.ac.uk/documents/technology-documents/research/mtirc/nowalls/mww-dahlstedt.pdf)
- Synplant: instead of oscillator-filter-envelope editing, you start from a seed and pull out branches to evolve the sound. Synplant 2 added Genopatch (ML that analyses an audio sample and generates seeds that approximate it, running locally), a DNA editor, new branch-trigger modes, tempo sync and automatable genes. — [Synthtopia, Synplant 2](https://www.synthtopia.com/content/2023/10/04/synplant-2-lets-you-create-synth-patches-from-samples-using-artificial-intelligence/); [Synplant User Guide (PDF)](https://soniccharge.com/public/Synplant%20User%20Guide.pdf)

### Inferences (ideas for GT)
- **"Breed" in the VariationBar:** pick two versions in a VariationRun (or two Acts) and produce N children by **per-lane or per-step uniform crossover** plus a small mutation. Show them as 8 mini thumbnails, audition one per click, and "heart" ones to weight the next generation. A local, single-user Patternarium. GT's FNV signatures and StepsBank snapshots already exist.
- **Crossover granularity is the design lever:** per drum lane (take the kick from parent A and the hats from B) keeps grooves intact. Per step is wilder. Per bar is phrase-level. Expose it as a control.
- **Synplant "branch length = mutation distance":** a radial "Seed" widget around the current pattern. Drag a branch outward and the farther you drag, the larger the mutation budget (GT's Mutate already has a structural budget). Releasing on a branch auditions it, and double-click adopts it. The gesture is very pad/touch-friendly.
- **Pattern DNA view:** show the Turing register or the Breakery seed/knobs as an editable "gene strip" (Synplant's DNA editor). Locking individual genes = locking individual generator decisions.
- **Audio-to-seed (Genopatch analogue):** "Groove-match". Drop a MIDI (or later audio) loop and search seeds/knobs of the BEAT/Breakery engine for the closest pattern by syncopation/density/onset distance. Offline hill-climb on seeds. Deterministic and explainable.
- **Optional community library** of GT seeds (seed + knobs is tiny and shareable as text) is the cheap path to a crowd element. Privacy and infrastructure make this a later consideration.

### Gaps
- Exact Patternarium crossover and mutation operators are not documented publicly. The Microtonic user guide (PDF) was not read.
- Whether Patternarium is still actively evolving in 2026 is unknown.

---

## 4. Probability / lane / step plugins (Stochas, Thesys, Patterning 3, XO, Playbeat, Riffer, Cthulhu)

### Takeaway
The probability-sequencer field converges on per-step chance, polymetric layers and random note pools. The distinctive ideas are **conditional links between notes** (Stochas Chain), **per-parameter lane lengths with per-lane random/mutate** (Thesys), **non-destructive Playground auditioning with per-drum locks** (XO), **learning from the user's choices** and **"infinity" auto-regeneration** (Playbeat/Riffer), and **chord-memory + tone-index arps** (Cthulhu).

### Cited Findings
- **Stochas:** chance-based triggering. Two or more notes can be chosen at random for the same step. Timing randomness (before/after grid). Velocity and length randomness. **Chain mode** = "if this note plays/doesn't play then always/never play this other note". Up to **4 simultaneous layers**, each with its own time signature, speed and step count. Half/double time. Pattern switching. Swing plus grooves imported from MIDI files. Most features MIDI-controllable (layer mutes, pattern switch, transpose). — [stochas.org](https://stochas.org/)
- **Thesys (Sugar Bytes):** a 32-step MIDI sequencer with **18 sequencer lanes**, independent loop lengths for all 5 sequencers, a "vast randomizer", and random and mutate per sequencer. A reviewer describes a "refined randomizer to mutate existing material". About $99. — [KVR, Thesys](https://www.kvraudio.com/product/thesys-by-sugar-bytes); [Plugin Boutique](https://www.pluginboutique.com/product/2-Effects/24-Sequencer/530-Thesys)
- **Patterning 3 (Olympia Noise Co.):** circular "Rhythmic Rings" for polymeter. Per-track loop lengths. Up to 512 steps. Per-pattern time signatures for a "DIVIDE" polyrhythm mode. **Auto-rotating loops** that shift over time. Per-step probability, velocity, pan, microtiming, pitch, filter. Ratchets with counts **and decay**. Parametric Swing. **Fill Patterns** (alternate one-shot versions for transitions). P-locks. **ALT modifiers** assign an LFO, a **randomisation range** or velocity mapping to most parameters. Trigger conditions added in 3.3. Runs on iPad and Apple Silicon Mac as an app or AUv3. — [Olympia Noise Co., Patterning 3](https://www.olympianoiseco.com/apps/patterning-3/)
- **XLN XO:** sorts one-shot drum samples by similarity. **Playground** mode tries rhythms and sounds "non-destructively and on-the-fly". Per-drum **padlock Lock mode** keeps a drum's pattern unchanged. The **Beat Combiner** enters regularly spaced steps (four-on-floor, 2 and 4, offbeat 8ths). — [Splice blog, How to use XO](https://splice.com/blog/how-to-use-xln-audio-xo/); [Sleepfreaks XO tutorial](https://sleepfreaks-dtm.com/en/softsynth/xln-audio-xo-1/); [Gearspace launch thread](https://gearspace.com/board/product-alerts-older-than-2-months/1260470-xln-audio-releases-xo-revolutionary-new-way-exploring-sounds-making-beats-4.html)
- **Audiomodern Playbeat:** smart randomisation, fine control over which beat elements get randomised, and it is described as one that "learns from your creative decisions". Playbeat and Riffer share an **"infinity" setting that triggers new phrases after a set period**. — [Integraudio, best sequencer plugins 2026](https://integraudio.com/13-best-sequencer-vst-plugins/); [Pluginerds 2026](https://pluginerds.com/12-best-sequencer-plugins/)
- **Cthulhu (Xfer):** a chord memoriser and player (one key triggers a stored chord), with a pattern-based arpeggiator as its other half. — [AlternativeTo listing](https://alternativeto.net/software/captain-chords/?p=2)

### Inferences (ideas for GT)
- **Cross-lane Chain conditions** (Stochas): extend GT's trig conditions with "IF lane X fired on this step then (never/always)". Examples: no open hat when the kick plays, a ghost snare only if the main snare dropped. GT's PRE already references the previous condition result, so a *cross-lane* PRE is a modest engine change (group evaluation order matters in polymeter).
- **Note pools per step** (Stochas): a Mono step holding 2–4 candidate pitches, one chosen per pass (random, cycle, or weighted). Cheap "live variation" that keeps the grid readable (draw candidates as hollow notes).
- **Per-parameter lane lengths** (Thesys, Elektron-style): give velocity, gate, chance and nudge their own loop lengths (e.g. velocity loops every 5 steps against 16 note steps). It is the strongest "endless but structured" variation device and fits GT's polymeter maths (`laneLength` style helpers already exist).
- **Per-lane random/mutate** (Thesys): GEN actions scoped to one parameter lane only ("Mutate velocities", "Dice gates").
- **Auto-rotating loops** (Patterning): a lane setting "rotate by N every M passes". Deterministic evolution that is trivially undoable and keeps the pattern's identity.
- **Random ranges as a live modifier** (Patterning ALT): per-step "±velocity" or "±nudge" rolled each pass, instead of Humanize baking it. Display it as a whisker on the note.
- **Ratchet decay** (Patterning): see the Dribble idea in section 2. Ratchet velocity decay or rise.
- **Fill Patterns** (Patterning): link a companion Act as "this Act's Fill" so that holding the Fill button swaps to it for one pass. GT has a Fill condition already. A whole-Act fill is the coarser, easier tool.
- **XO Playground = Audition before commit:** Dice renders into a shadow pattern that *plays* immediately but is not written until Keep. Also add **per-lane padlocks** on Dice/Next (BEAT/Breakery have `brkLayers`, but a per-lane lock on the grid label is more direct and works for every generator).
- **Learning from Keep/Revert** (Playbeat): log which knob regions and seeds the user Keeps vs Reverts, and bias the next Dice toward them (a simple per-knob running mean with noise). Explainable and local.
- **Infinity / Auto-Dice** (Playbeat/Riffer): "Re-roll every N bars" with an option to only re-roll fills, or to re-roll and then return to the original (an A A A B structure). With a Capture button that writes the current roll as an Act so nothing good is lost. This is GT's answer to "live generating vs generating into the timeline".
- **Tone-index sequencing** (Cthulhu-style arps): a Mono mode where rows are *chord-tone index* (1, 3, 5, 7, 8...) relative to the chord track, not pitch. The pattern survives every chord change. GT's chord-track "snap" mode approximates this. A real tone-index grid is clearer and a classic Cthulhu/Kirnu Cream feature.

### Gaps
- **Riffer** mechanics (rhythm vs melody lock, density/complexity knobs) were not confirmed. **[unverified, prior knowledge]** Riffer generates single-line riffs with separate dice for rhythm and melody, and a "lock" to keep one while re-rolling the other. Worth verifying because "re-roll pitch, keep rhythm" is a key UX pattern.
- **Captain Plugins (Mixed In Key), Instachord, Ripchord, Kirnu Cream, HY-RPE2/HY-SEQ, Hypnus, Robotronic, Consequence, Reason Player devices, FL Riff Machine, Cubase Chord Pads/Logical Editor, Studio One, Reaper ReaScripts:** not researched (budget). **[unverified, prior knowledge]**:
  - Captain Melody builds melodies over Captain Chords' progression with rhythm presets and "mood" controls.
  - Ripchord is a free chord-memory and progression tool with a large preset library.
  - Kirnu Cream is an arpeggiator with per-parameter lanes of independent length.
  - Reason's Player devices (Dual Arpeggio, Note Echo, Scales & Chords, Beat Map) are chainable MIDI FX. Beat Map has a 2-D "map" of drum density/style.
  - FL Riff Machine generates melodies through staged "progression > rhythm > arpeggiate > mirror > groove" pages.
- No user-reception data gathered for these plugins.

---

## 5. ML / "AI" MIDI tools (Magenta Studio, Orb, Instachord, Scaler 3)

### Takeaway
Magenta Studio's five verbs (**Continue, Generate, Interpolate, Groove, Drumify**) remain the clearest *vocabulary* for generative operations on clips. Each has a non-ML equivalent GT could implement deterministically. Commercial AI tools (Orb, Instachord, Scaler) mostly expose Complexity/Density/Polyphony macros plus chord and phrase libraries.

### Cited Findings
- **Magenta Studio v2.0** (Ableton plugin; temperature shared across tools) — [Magenta Studio](https://magenta.tensorflow.org/studio):
  - **Continue:** an RNN predicts the notes that follow your input, extending up to 32 measures. Output goes into the following clip slots.
  - **Generate:** a VAE samples a random point in latent space and decodes a 4-bar phrase. Controls: temperature, number of variations.
  - **Interpolate:** a VAE maps two inputs (same length, under 4 bars) into latent space and returns up to 16 clips along the line between them.
  - **Groove:** trained on about 15 h of drummers on MIDI kits. It restores the timing and velocity that quantisation removes.
  - **Drumify:** extracts the timing of any input (melody, bass, drums) and generates a drum groove for it. Works best with performed rather than quantised input.
- **Orb Producer Suite:** 4 AI MIDI generators (Chords, Melody, Bass, Arpeggio) with quick randomisation and parameters such as Complexity, Density and Polyphony. — [Production Music Live, AI plugins list](https://www.productionmusiclive.com/blogs/news/top-14-ai-plugins-and-tools-for-music-producers-in-2023-for-mixing-mastering-composition-sequencing-more)
- **Instachord 2** creates whole chord progressions (product naming is inconsistent across sites). — [Production Music Live list](https://www.productionmusiclive.com/blogs/news/top-14-ai-plugins-and-tools-for-music-producers-in-2023-for-mixing-mastering-composition-sequencing-more)
- **Scaler 3** is a music-theory app and plugin that now hosts VST/AU instruments and effects and runs standalone. There is also an iPad AUv3 at $14.99 launch. — [Sound On Sound news](https://www.soundonsound.com/news/scaler-music-introduce-scaler-3); [Scaler 3 for iPad](https://scalermusic.com/scaler-3-ipad/)

### Inferences (ideas for GT)
- **Interpolate without ML:** "Morph A to D" fills Acts B and C (or a Block's cells) with intermediate patterns. For drums use a minimum-edit path (add/remove one hit at a time, ordered by metric weight). For melodies, interpolate per step: probability crossfade or contour blend, snapped to scale. Placed in a Block, it yields a *built-in transition*. A strong use of GT's 16-Act / Block structure.
- **Live morph knob:** the same interpolation done at play time (crossfader between two Acts, per-step choose A or B with probability = knob). Performance-friendly on a Launchpad fader.
- **Continue:** extend a 16-step Act to 32/64 by a Markov chain trained on *its own* steps (pitch-interval and rhythm n-grams), with a Temperature knob. Keeps the motif identity, unlike a fresh Turing roll.
- **Drumify:** a GEN item that takes a Mono/Poly Act's onsets and accents and writes a Drum Act (kick on strong accented onsets, snare on backbeat-adjacent onsets, hats filling). This is the reverse of the "bass follows kick" idea in section 2. Together they make the Acts *talk to each other*.
- **Groove:** Humanize from a *groove template* (extract nudge/velocity from a dropped MIDI loop, like Stochas's MIDI-file grooves) rather than random jitter.
- **Temperature as a universal knob:** GT's generators have role-specific knobs. One "Temperature / Wildness" macro shared across roles (Magenta-style) would simplify the Start Card and Launchpad GEN view.
- **Variations count:** Magenta's "Generate N variations into the next slots" maps to GT's "Dice x4 into Acts E–H" for quick A/B picking.

### Gaps
- Lemonaide, BandLab SongStarter, Suno/Udio-adjacent MIDI exporters, Scaler 3's Phrases/Performances/voice-leading details: not researched. **[unverified, prior knowledge]** Scaler offers chord detection from MIDI, "Performances" (rhythmic/arp treatments applied to chords) and voice-leading options.
- No reception data. **[unverified]** Magenta Studio was widely tried but criticised for weak musicality at short lengths and for being Live-only.

---

## 6. Spatial, physical, multi-playhead and rule-based generative apps (Rozeta, Fugue Machine, Orca, Wotja, Bloom)

### Takeaway
The iOS/standalone world contributes *different playback topologies*: several playheads over one sequence (Fugue Machine), particles bouncing off walls (Rozeta Particles, Bitwig Ricochet), a 2-D grid where letters are operators (Orca), declarative rule sets (Wotja/Koan) and tap-to-seed ambient loops (Bloom). Their shared insight is **one small seed played many ways**.

### Cited Findings
- **Rozeta suite (Bram Bos):**
  - **Bassline:** a mono sequencer based on the Troublemaker sequencer, with randomisation and **mutation**, up to 8 patterns, MIDI transpose.
  - **Cells:** a polyphonic step recorder.
  - **Particles:** a MIDI particle generator in which a cloud of notes bounces off the walls, giving pseudo-random patterns.
  - **Collider:** "explore semi-repeating generative patterns and melodies".
  - **Scaler:** a scale quantiser and transposer.
  — [Synthyfrog Rozeta listing](https://synthyfrog.com/app/rozeta-sequencer-suite/)
  - A forum user asked for a range restriction on Bassline's random generator. Collider dots move only while the host transport plays. — [Audiobus forum, Rozeta Collider](https://forum.audiob.us/discussion/23640/rozeta-collider-midi-hadron-collider/p2)
- **Fugue Machine:** a "multi-playhead" iOS sequencer. A sequence plays back with up to **four playheads at once, each at its own speed, direction and pitch**. — [Wikipedia, Fugue Machine](https://en.wikipedia.org/wiki/Fugue_Machine)
- **Orca (Hundred Rabbits):** a 2-D livecoding language in which each letter is an operator. Lowercase operators act on bangs and uppercase operators run every frame. Operators include add, clock, delay, random, uclid (Euclidean), track and query. Values are base-36. — [Orca README, GitHub](https://github.com/hundredrabbits/Orca/blob/main/README.md); [Esolang wiki](https://esolangs.org/wiki/Orca)
- **Wotja (Intermorphic):** a MIDI note composer plus built-in modular synth. Behaviour is set through **Rules**, which a forum user calls "the heaviest lifting". It can auto-generate whole performances ("Mixes"). Its lineage is SSEYO Koan, which Brian Eno used for early generative music. — [Loopy Pro forum, Wotja](https://forum.loopypro.com/discussion/56741/what-stuff-does-wotja-generative-music-system); [KVR forum, Wotja](https://www.kvraudio.com/forum/viewtopic.php?t=616544); [Wikipedia, Generative music](https://en.wikipedia.org/wiki/Generative_music)
- **Bloom (Eno / Chilvers):** a generative app with 12 mood settings. **Bloom: 10 Worlds** is a 10th-anniversary reimagining. — [Wikipedia, Bloom (software)](https://en.wikipedia.org/wiki/Bloom_(software))

### Inferences (ideas for GT)
- **Playheads / Canon mode** (Fugue Machine): any Mono/Poly Act can be read by up to 4 extra playheads, each with a rate (x1/2, x2, x3/4), a direction (fwd/rev/pendulum/random) and a transpose (scale degrees). Output goes to the same or a different channel. GT already runs one walk per distinct lane clock in Drum mode (`actLaneClocks`), so this is the melodic generalisation. Instant canons, rounds and phasing (Reich-style) from one riff. Probably the highest "wow per line of engine code" idea here.
- **Particles / Bounce generator:** see section 2. Render a seeded particle sim into the grid, or run it live as a "physics lane".
- **Orca-style logic steps:** a small set of step *operators* beyond trig conditions: JUMP (playhead goes to step N, with chance), SKIP, REPEAT LAST, COUNTER (fires every Nth visit, which GT has as Ratio), RANDOM-WALK (next step chosen from neighbours). This gives Markov-ish playhead behaviour inside a single Act without new UI paradigms. GT's transport modes (Random etc.) exist at Block/Song level. Per-step operators would bring this down to the Act.
- **Rules panel** (Wotja/Koan): expose the Turing generator's hidden biases as editable rule tables: a *scale-degree weight* histogram, an *interval/next-note* histogram (step vs leap) and a *rhythm-value* histogram. Drawing a histogram is a constraint-painting UX that is musical and explainable.
- **Bloom-style decay loops:** an "ambient" Act mode in which played or recorded notes loop with a per-pass survival chance (fade out over N loops) while the generator occasionally reseeds. Self-playing generative beds; pairs with Rec. Also an "idle autoplay" option.
- **Range limits on random:** the Rozeta Bassline request (restrict the random range) is a reminder that every random operation in GT should respect the visible row window or a user range. (GT's generators already use range-in-scale-rows; make sure Mutate and Randomise do too.)

### Gaps
- Rozeta's official docs site was unreachable (DNS failure for rozeta.bram-bos.com). **[unverified, prior knowledge]**:
  - Collider: dots travel through a grid and trigger notes on collisions.
  - XYZ: 3 overlapping lanes on an XY pad.
  - Rhythm: 8-track drum steps with per-track length and probability.
  - Mozaic: Bram Bos's scripting MIDI FX language.
- Not researched: Polyphase, Gestrument, Atom 2, StepPolyArp, Xequence, Elastic Drums, NodeBeat, Endlesss, Scape/Reflection, Chrome Music Lab. A search returned nothing useful for Polyphase or Elastic Drums.

---

## 7. Cross-cutting UX patterns for generation (synthesis)

### Takeaway
Across tools, the decisive UX choices are:
- **What is locked vs re-rolled:** per lane, per dimension, per gene.
- **Whether generation is previewed live or written into the timeline.**
- **The size of the step between "same" and "new":** Regenerate, Mutate, Dice.
- **Whether two outcomes can be blended or bred.**

GT has strong foundations (seeded generators, VariationRun, Keep/Revert). The gaps are dimension-locks, audition-before-commit, crossover/morph and cross-Act relationships.

### Cited Findings
- Locks: XO's per-drum padlock — [Splice](https://splice.com/blog/how-to-use-xln-audio-xo/). Playbeat's choice of which elements get randomised — [Integraudio](https://integraudio.com/13-best-sequencer-vst-plugins/). Synplant's automatable genes and DNA editor — [Synthtopia](https://www.synthtopia.com/content/2023/10/04/synplant-2-lets-you-create-synth-patches-from-samples-using-artificial-intelligence/).
- Audition vs commit: XO Playground is non-destructive — [Sleepfreaks](https://sleepfreaks-dtm.com/en/softsynth/xln-audio-xo-1/). Live's Auto Apply off restores the originals until Apply — [Ableton manual](https://www.ableton.com/en/live-manual/12/midi-tools/).
- Step size: Logic's Regenerate is "subtly different" — [Apple iPad guide](https://support.apple.com/guide/logicpro-ipad/lpipdc3bba32/ipados). Thesys separates random from mutate — [Plugin Boutique](https://www.pluginboutique.com/product/2-Effects/24-Sequencer/530-Thesys).
- Blend/breed: Magenta Interpolate (up to 16 steps between two clips) — [Magenta](https://magenta.tensorflow.org/studio). Patternarium crossover plus votes — [Synthtopia](https://www.synthtopia.com/content/2010/06/08/sonic-charge-patternarium/).
- Live auto-regeneration: the Playbeat/Riffer "infinity" setting — [Pluginerds](https://pluginerds.com/12-best-sequencer-plugins/). Patterning auto-rotating loops — [Olympia Noise](https://www.olympianoiseco.com/apps/patterning-3/).
- Inter-part following: Logic players follow the chord track and the rhythm of other tracks — [Apple guide index](https://support.apple.com/guide/logicpro/session-players-overview-lpff8a4a3f9b/mac); [Sound On Sound](https://www.soundonsound.com/techniques/logic-pro-session-players).

### Inferences: ranked shortlist for GT (one line each)
1. **Canon / multi-playhead** (Fugue Machine): up to 4 rate/direction/transpose playheads over one Mono/Poly Act. Reuses the lane-clock walk.
2. **Dimension locks on Dice:** lock Rhythm / Pitch / Velocity / per lane (XO padlock, Riffer-style), shown as padlocks on the GEN panel and lane labels.
3. **Morph A to B** (Magenta Interpolate) into intermediate Acts or Block cells, plus a live crossfader version for performance.
4. **Breed** two versions or Acts into a generation of thumbnails with hearts (Patternarium-lite inside VariationBar).
5. **Bass follows kick / Drumify:** cross-Act rhythm following in both directions (Logic "follow rhythm", Magenta Drumify).
6. **Per-parameter lane lengths** for velocity/gate/chance/nudge (Thesys/Kirnu-style), for structured endless variation.
7. **Cross-lane chain conditions** (Stochas): "only if kick didn't fire", etc.
8. **Ratchet shapes:** Bounce (Dribble), ramp up/down, velocity decay (Patterning).
9. **Recombine per dimension:** shuffle/mirror/rotate pitch-only or velocity-only (Live 12).
10. **Draw-a-contour generator** (Live Shape) and **histogram rule painting** (Wotja) as constraint-painting UX.
11. **Audition-before-commit Dice** (XO Playground) plus **Auto-Dice every N bars with Capture** (Playbeat infinity).
12. **Regenerate (small step)** between Dice and Mutate (Logic). **Learn from Keep/Revert** to bias future Dice (Playbeat).
13. **Ornaments:** flam/grace pre-notes, Connect passing tones, Strum with tension, Time Warp accelerando fills (Live 12).
14. **Orca-ish step operators:** Jump/Skip/Random-walk per step for Markov playheads inside an Act.
15. **Tone-index Mono mode** (Cthulhu): rows = chord tones relative to the chord track.
16. **Tonnetz chord-track editor** (Live Stacks) for smooth non-diatonic progressions.
17. **Bloom decay Act:** notes with survival chance per loop plus occasional reseed, for ambient self-play.
18. **Bounce/particle generator** (Ricochet/Particles) rendered deterministically into the grid.
19. **Groove-match:** search generator seeds to match a dropped MIDI loop (Genopatch analogue). Groove templates for Humanize (Magenta Groove, Stochas MIDI grooves).
20. **One XY macro per role** (Logic complexity x intensity), mapped to the Launchpad GEN view.

### Gaps
- Several requested tools were not researched within the call budget (see the gaps in sections 4–6). Reception and criticism data is thin across the board. Most findings are vendor or manual descriptions, not user studies.
- The ranking above is the researcher's judgement of novelty relative to GT's existing feature set and of engine fit (based on GT's CLAUDE.md), not on user data.
