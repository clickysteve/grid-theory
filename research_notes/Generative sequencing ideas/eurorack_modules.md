# Generative / algorithmic sequencing in Eurorack: mechanisms worth mining for Grid Theory

Scope note: Grid Theory already has a TM-style melody generator, chord-progression generator, drum generator (LHL syncopation), a Breakery port, per-lane Euclidean with rotation, Mutate/Evolve, Humanize, Thin/Thicken and Keep/Revert. This file concentrates on mechanisms that are DIFFERENT from or deeper than those. Every claim under "Cited Findings" was read from the linked page during this session. Anything from memory is labelled **[unverified recollection]** and kept under Inferences or Gaps. Plugin-feature translations are always my inferences.

## 1. Turing Machine family, shift registers and the rungler: what Grid Theory's TM generator may be missing

### Takeaway
Grid Theory's TM generator reads the register as one pitch byte plus a gate byte. The hardware ecosystem gets most of its value from reading the SAME register in several ways at once: individual bits as gates, AND-combinations of bits as gates, fader-weighted bit sums as extra CV lines, and slow "slip" behaviour. Those are cheap to add, and they turn one seed into a coherent multi-voice texture.

### Cited Findings
- The Turing Machine is a binary sequencer built on a 16-bit shift register. You can steer it but cannot program exact notes. Big-knob behaviour: noon = random, about 5 o'clock = locked loop of the set length, 7 o'clock = a loop "twice as long as the length setting", 3 or 9 o'clock = "slips", looping but occasionally changing notes. — [Music Thing Turing Machine](https://www.musicthing.co.uk/Turing-Machine/)
- Expanders: **Pulses** "turns the sequence into beats: eleven rhythmic pulse-train outputs". **Voltages** "adds two CV outputs controlled by 8 faders". **Volts** "adds an extra voltage output, with the sequence set by five pots". **Vactrol Mix** is a sequencer-controlled matrix mixer. — [Music Thing Turing Machine](https://www.musicthing.co.uk/Turing-Machine/)
- Pulses: 7 of the 11 outputs are the register's individual bits. The other 4 are AND-combinations (for example "1+2" pulses when bits 1 and 2 are both high). Because the pulses come off the same register, they lock, slip or randomise with the main knob. — [ModularGrid listing / forum](https://modulargrid.net/e/forum/posts/index/13349); [Roemhold Pulses Expander listing](https://modulargrid.net/e/modules/view/54276). These are secondary sources, consistent with each other. The Music Thing page does not give the mapping.
- A Volts-type expander "takes the leftmost five bits of the display" (from a third-party gate-expander listing, so treat it as context only). — [search result summary, ModularGrid](https://modulargrid.net/e/modules/view/16650)
- Ornament & Crime's Quantermain implements a TM as a shift register "right-shifted by one bit at each clock step", with a probability of flipping the LSB. It sits alongside other internal note sources: a **Logistic Map** (r coefficient), **ByteBeat** equations (params P0-P2), and **IntSq** integer sequences (e.g. digits of pi, with modulus wrap and range scaling), all feeding a per-channel scale quantiser. — [O&C user manual v1.3](https://ornament-and-cri.me/user-manual-v1_3/)
- Benjolin rungler: a CMOS shift register clocked by one oscillator, with data input from another. The last 3 stages feed a 3-bit DAC whose 8-level output is fed back to the oscillator frequencies, and that feedback makes it chaotic. Derivative designs XOR incoming data with a gate before the register and use a "loop" control that, when dominant, locks the register into a loop of 8 or 16 clocks. — [search summary citing sdiy.info / cycling74 / Lookmumnocomputer forum](https://sdiy.info/wiki/Special:MobileDiff/8478); [cycling74 rungler thread](https://cycling74.com/forums/sharing-is-rungling-stepped-havoc-in-gen). The XOR wiring comes from a derivative, not from Hordijk's own article.
- Hemisphere Suite includes a "RunglBook" applet and a "ShiftGate" applet (names only on the index page). — [Hemisphere Suite wiki](https://github.com/Chysn/O_C-HemisphereSuite/wiki)

### Inferences
- **Bit-tap drum lanes ("Pulses")**: a Drum-mode option where each lane is driven by one TM bit or an AND of bits (1, 2, 3 ... 7, 1&2, 2&4, 4&7, 1&2&4&7). One CHANGE knob then locks, slips or randomises the whole kit together. Kick, hat and perc derived from one register are rhythmically correlated, which is not true of independent Euclidean lanes. Grid Theory's register and Keep/Revert already exist; this is a new READ of it.
- **Voltages-style weighted sums**: 8 per-bit weights (faders) give a second, independent CC or pitch line from the same register. Model it as a "TM -> CC lane" source, or a second Mono line that harmonises with the first because they share the bits. **[unverified recollection]** On the hardware, each Voltages fader sets the contribution of one bit and the output is the sum of the faders whose bits are 1.
- **Double-length lock (7 o'clock) and slip zones** as explicit positions on the CHANGE knob. Grid Theory's flip probability peaks at fully random, so check whether "locked at 2x length" (inverting the feedback bit) is reachable. On the hardware, locking at the opposite extreme inverts the bit, giving a 2L-period loop.
- **Alternative note sources behind the same quantiser** (Quantermain): logistic map, bytebeat, integer sequences (pi, Fibonacci mod n, Recaman), each with modulus and range. That is a cheap "Source" selector on the Melody generator.
- **Rungler mode**: two internal LFOs (Grid Theory already has 4 per Act). One clocks a register, the other supplies data (via XOR), and a 3-bit DAC of the last bits is fed back to the LFO rates. The result is a stepped chaotic CV/pitch source that can be locked to an 8- or 16-step loop. This is a natural new LFO shape or source, "Rungler", reusing the cross-mod plumbing.

### Gaps
- Official Music Thing docs for the exact Pulses bit-combination list and the Voltages fader-to-bit law were not retrieved. The 1&2 / 2&4 / 4&7 / 1&2&4&7 set is from secondary listings plus recollection.
- Hordijk's primary article ("The Blippoo Box", Leonardo Music Journal 2009) was not retrieved, so the exact Benjolin XOR topology is unverified.

## 2. Mutable Instruments Marbles and Grids: distribution shaping, déjà vu memory, learned scales and drum maps

### Takeaway
Marbles is the richest single source of ideas. It separates "what random distribution" (spread/bias/steps) from "how much memory" (déjà vu with loop length plus a permutation mode), it learns a scale's note-importance ranking from played input, and it offers three rhythmic split methods. Grids shows that a 2D-interpolated map of real patterns, combined with a per-instrument density threshold, gives a far more musical control surface than style presets.

### Cited Findings
- **Marbles t (rhythm) section.** Internal clock 120 BPM at noon. The clock range divides or multiplies by 4. JITTER runs from "perfectly stable" to "complete chaos", with an intermediate zone that simulates an instrumentalist "lagging and catching up", and it also applies to an external clock. — [Marbles manual](https://pichenettes.github.io/mutable-instruments-documentation/modules/marbles/manual/)
- **Marbles t split methods** (button E). (1) Coin toss: "A coin is tossed at every pulse of t2", with BIAS setting how fair it is. (2) Ratio: t1 and t3 are made by multiplying and dividing t2 by a random ratio, and BIAS extremes give "more extreme ratios". (3) Alternating: "the triggers alternate between t1 and t3, following the same kind of regularity as kick/snare drum patterns." Gate length runs 1-99% (E + BIAS) with gate-length randomisation (E + JITTER). — [Marbles manual](https://pichenettes.github.io/mutable-instruments-documentation/modules/marbles/manual/)
- **Marbles Déjà vu.** It can apply to t, X, both or neither (buttons F/G). Knob H: "From 7 o'clock to 12 o'clock, this probability goes from 0 (completely random) to 1 (locked loop)." Past noon, the chance of JUMPING WITHIN the loop rises, and at 5 o'clock "the module thus plays random permutations of the same set of decisions/voltages." There is a virtual notch at noon, which gives a perfect loop. LENGTH (knob I) includes intermediate lengths 5, 7, 10, 14 between the panel graduations. Length 1 freezes. A rapid double press reseeds. There is a CV input. — [Marbles manual](https://pichenettes.github.io/mutable-instruments-documentation/modules/marbles/manual/)
- **Marbles X (voltage) section.** SPREAD: fully CCW gives a constant, noon a bell curve, 2 o'clock uniform, and fully CW "only the minimum and maximum voltages are possible". BIAS "skews the distribution towards low or high voltages", "the probabilistic equivalent of an offset". STEPS: noon is S&H. CCW gives smoother edges, then linear segments, then smooth curves. CW quantises to a scale, "then strips notes until only the root remains". Channel diversity (N) sets how X1/X2/X3 respond to K/L/M, including modes where outputs take opposite values. — [Marbles manual](https://pichenettes.github.io/mutable-instruments-documentation/modules/marbles/manual/)
- **Marbles scale learning.** Patch a keyboard's CV and gate, hold O for 2 s, play about 50 or more notes, then press O. "The least frequently played notes will be the first to be eliminated when STEPS is turned clockwise from 12 o'clock." Playing an ascending scale gives no ranking. There are 6 scale memory slots. — [Marbles manual](https://pichenettes.github.io/mutable-instruments-documentation/modules/marbles/manual/)
- **Marbles external input and Y.** With O on, X samples an external CV whenever it needs a value (BIAS = transpose, SPREAD = range). With an external clock and diversity in position 1, X1->X2->X3 act as a shift register (canon). Y is a smooth full-range random line at 1/16 of X2's rate (adjustable 1/64..1) and is never affected by déjà vu. — [Marbles manual](https://pichenettes.github.io/mutable-instruments-documentation/modules/marbles/manual/)
- **Grids.** The map was "obtained through machine learning techniques" from drum patterns in a large collection of electronic tracks and loops, "spatially organized and compressed into a 2-dimensional map". "Using interpolation techniques, any pair of X/Y coordinates can be translated into a rhythm." FILL per channel (3 channels): CCW simplifies "to the point of muting the channel entirely", CW adds notes until full, and notes are added or removed according to the backbone set by X/Y. CHAOS randomly perturbs the fills, and at high values "rolls/ghost notes will be randomly added". ACC outputs mark "the structurally important steps". A Euclidean mode uses per-channel cycle lengths, with ACC marking each cycle start. Swing applies to the internal clock only. — [Grids manual](https://pichenettes.github.io/mutable-instruments-documentation/modules/grids/manual/)

### Inferences
- **Déjà vu as a universal "memory" knob for ALL generators.** Grid Theory's generators re-render from a seed. Marbles instead keeps a ring buffer of the last N random decisions and has one knob that runs fresh -> locked -> shuffled-within-the-loop. The third zone (permutations of the same notes or decisions) is the key novelty: "same material, new order". Lengths like 5/7/10/14 against a 16-step Act give built-in polymeter. A per-Act "Déjà vu" (probability + length + scope: rhythm / pitch / both) could sit on top of the Melody and Beat generators, applied live at playback rather than baked.
- **Separate rhythm and pitch déjà vu scope** (F/G buttons) means "keep the rhythm, re-roll the notes" and vice versa, as one-click GEN actions. Grid Theory's Keep/Revert works on whole versions. This would make it per-dimension.
- **Spread/Bias/Steps as the melody distribution model.** Replace "uniform over range" with spread (constant -> bell -> uniform -> bimodal extremes), bias (skew) and steps, where steps both quantises and progressively strips the scale to its most important tones. Combined with **learned importance** (from Rec input, or from analysing the existing Acts' notes), STEPS becomes a "consonance" knob that carves the scale toward the tones the user actually uses.
- **"Learn scale from this Act / from the chord track"**: count pitch-class frequencies across Acts and use them as weights, so the least-used notes drop first. This reuses the Rec infrastructure.
- **Channel diversity / canon.** A Poly or companion line that takes the Melody's values one step (or N steps) later, or with inverted spread/bias, the way Marbles' X1->X2->X3 shift register works. A "Canon/Follower Act" option.
- **t split methods for two-lane rhythm**: coin toss (Bernoulli with bias), random ratio (one lane at a random multiple or division of the other), and "alternating" kick/snare regularity. That gives a three-mode rhythm generator distinct from Euclidean or Breakery.
- **Jitter with a "lagging and catching up" mode**: a humanize variant with autocorrelated drift that returns to the grid (Brownian timing that decays), rather than independent per-note nudges. It could drive `timingNudge` live.
- **Grids-style map**: train or hand-curate a small set of reference patterns (Grid Theory already has 11 styles plus Breakery recipes), place them on a 2D XY pad, and bilinear-interpolate per-step "level" values. Each lane gets a FILL threshold, and CHAOS perturbs the thresholds. The XY could be an LFO destination, so the beat morphs over a song. **[unverified recollection]** In pichenettes' source (grids/pattern_generator.cc, resources), the map is a 5x5 grid of nodes. Each node stores, for 3 instruments x 32 steps, a 0-255 "level". Output = bilinear interpolation of the 4 nearest nodes, and a step fires when its level exceeds the inverted fill threshold. Accent = level above a higher threshold. That makes FILL a monotonic, structure-preserving density control. It is worth checking in the GitHub source before building.
- **Per-step importance + threshold as a general Thin/Thicken model.** Instead of random thinning, store an importance per step (from the map, LHL metric weight or user paint) so density moves are deterministic and reversible.

### Gaps
- Marbles' t-section exact random model per mode (and whether t has its own déjà vu internal buffer of 16) was not verified from source. The manual does not name "Markov" or "three states" models. Those were not found.
- Grids' node count and interpolation are from recollection of the open-source code, not verified this session.
- Branches (Bernoulli gate with toggle/latch modes) and Stages (segment generator with sequencer modes) were not fetched.

## 3. Multi-axis / Cartesian / vector traversal: playheads that move in 2D

### Takeaway
Several modules decouple WHAT is stored (a 4x4 or 5x5 grid of values) from HOW a playhead walks it: separate triggers for next / X / Y / random / origin, clocked dx/dy vectors with wrap, and cells that can mutate when visited. Grid Theory's Acts are 1D lines of 64 steps, so 2D traversal of a 16-cell sub-grid is a genuinely new sequencing dimension.

### Cited Findings
- **Noise Engineering Mimetic Digitalis.** 4 CV channels plus trigger out. A 4x4 step display (16 steps), with step 1 the origin. **X** moves the playhead horizontally within the current row, **Y** moves it vertically within the column, **N** advances through all 16. Trigger inputs N, X, Y, R (random step) and O (origin) move the playhead, and you can "Use as many inputs as you like". CV N spans all 16 steps, CV X varies within a row, CV Y within a column. **Shred** assigns random voltage to the current step (hold = several steps, Load+Shred = all 16, Zero+Shred = "Pitch Shred" within one octave). 16 patterns are saved with 8 on-the-fly slots, plus undo. — [MD manual](https://noiseengineering.us/manuals/mimetic-digitalis/); [MD product page](https://www.noiseengineering.us/products/mimetic-digitalis)
- **Make Noise René (Mk2).** "uses the Cartesian coordinate system to unlock the analog step sequencer from the shackles of linearity", "the world's only 3D Cartesian Music Sequencer". The "New Z-Axis allows for modulating through any combination of 64 STOREd STATEs". "Snake and Cartesian patterns available simultaneously". 3 CV and 3 gate outputs, 64 states, real-time programming as performance. — [Make Noise René page](https://www.makenoisemusic.com/modules/rene)
- **O&C Automatonnetz.** A vector sequencer over a 5x5 grid. Each clock adds `dx`/`dy` to the position, and "the position simply wraps around when it reaches the edge of the grid". Each cell holds a (neo-Riemannian) transform, offset, inversion and a MUTATION event, "so the grid can change as it is traversed". — [O&C manual v1.3](https://ornament-and-cri.me/user-manual-v1_3/)
- Hemisphere Suite lists a "Carpeggio Cartesian Arpeggiator", "VectorMod"/"VectMorph" and a retired "Conway's Game of Life" applet (names only). — [Hemisphere wiki](https://github.com/Chysn/O_C-HemisphereSuite/wiki)

### Inferences
- **"Cartesian Act" view/mode**: fold 16 steps into a 4x4. One host clock drives X (every step), and a second clock drives Y (every N steps, or a trig-condition lane, a drum lane, or the Fill button). When X and Y run at coprime rates, the path through 16 notes repeats only after a long cycle. Add a Random and an Origin trigger, with the drum lanes of another Act usable as X/Y/Rand/Origin triggers. That is cross-Act modulation of the playhead, which Grid Theory lacks.
- **Snake patterns**: a list of 1D traversal orders of the 4x4 (row, boustrophedon, column, spiral, diagonal, knight's move ...) selectable per Act. Grid Theory's transport modes (Forward/Reverse/Random) generalise to "path tables". **[unverified recollection]** René Mk1 had 16 snake patterns, and its X and Y each have their own clock input.
- **Automatonnetz-style vector + mutating cells**: each step can carry a "mutation on visit" (transpose ±n, swap with neighbour, re-roll), so the sequence evolves deterministically as it plays. That is a playback-time cousin of Mutate/Evolve, stored as per-step p-locks.
- **Z axis = state/pattern scanning**: René's 64 states scanned by CV map onto Grid Theory's 16 Acts / Blocks. An LFO or Act-lane that scans which Act plays (with crossfade-free switching on step boundaries) is a generative arrangement layer.
- **Game-of-Life drum lanes**: drum lanes x steps as a cellular automaton grid, evolving one generation per bar (rules B3/S23 or 1D elementary CA rules such as 30/90/110 on a 16-step row). This is a classic, understandable generative drum mode.

### Gaps
- The René Mk2 manual (HTML version) returned only images. Snake pattern list, Access/Gate/Mod plane behaviour and per-axis clocking were not verified this session.

## 4. Parameter-lane polymeter and counter networks (Kria, Metropolix, Meadowphysics)

### Takeaway
Kria and Metropolix make each PARAMETER (trigger, note, octave, duration, ratchet, alt-note, glide, probability, mod lanes) its own loop with its own start/end, clock division and probability. Grid Theory already does polymeter per drum LANE, but not per PARAMETER. Separating note-loop from rhythm-loop is the core generative trick of Kria-style music.

### Cited Findings
- **monome Kria (Ansible).** 4 tracks, each with Trigger, Note, Octave and Duration. Extended pages: trigger ratcheting (repeats and subdivisions per step), **Alternate note** (a second note sequence with its OWN probability, clock division and loop, whose scale index ADDS to the main note and wraps within the scale), and Glide (0-120 ms). Each parameter has its own loop start/end (which can wrap around the grid edge), with Loop Sync None/Track/All. Each parameter has its own clock division 1-16 (Division Sync None/Track/All, and "Division Cueing delays division changes until the loop restarts"). Probability is per parameter per step at 100/50/25/0%, where "0% means the step never updates" (the parameter holds its previous value instead of advancing to a new one). Direction modes: forward, reverse, triangle, drunk (random walk), random. "Trigger clocking": non-trigger parameters advance on each TRIGGER instead of each clock. Scales: 16 slots built as intervals. 16 patterns with cueing quantised to a cue clock. **Meta-patterns** sequence up to 64 patterns with per-pattern durations. — [Kria docs](https://monome.org/docs/ansible/kria/)
- **Intellijel Metropolix.** The main pitch/gate sequence is set via "the PITCH sliders, PULSE COUNT and GATE TYPE switches", and each of two tracks reads it differently, with its own ORDER, LENgth and DIVision. Eight mod lanes each have their own ORDER, LENgth, DIVision and 8 stages. Per-stage ratchet lane, PROBability lane, SKIP, slide. The **Accumulator** "Automate[s] pitch movements on a per-track or per-stage basis" (per-stage accumulating transposition). Up to 100 user scales. — [Metropolix product page](https://intellijel.com/shop/eurorack/metropolix/)

### Inferences
- **Per-parameter loops in Mono/Poly**: let the NOTE row (pitch sequence) loop at a different length or start than the TRIGGER row (rhythm), Kria-style. A 5-note pitch loop over a 16-step rhythm gives evolving phrases with tiny data. This is the single most "Kria" feature and fits Grid Theory's existing polymeter machinery (lane length, lane rate) but applied to pitch versus gate.
- **"Trigger clocking"**: pitch advances only when a note fires (pitch list = an ordered note queue, rhythm = when). Generators could output a pitch list plus a rhythm separately.
- **Alt-note lane with own probability/division** that adds scale degrees to the main note: a simple, musical way to create variation while staying in key.
- **Probability = "don't update" semantics** (Kria 0%): a step that fails probability holds the previous pitch rather than going silent, which is distinct from Grid Theory's per-note chance that mutes.
- **Drunk / triangle directions** per Act or per lane: add to transport modes.
- **Pulse count + gate type per stage** (Metropolix): one step holds for N clock pulses, with gate modes (single / every pulse / held / rest). This is an "elastic step" that makes phrase lengths vary without editing 64 steps. Combined with per-stage SKIP, it gives a compact melody grammar.
- **Accumulator**: per-step transposition that accumulates each time the step (or loop) is passed, wrapping at a limit. This is a deterministic evolving melody (Grid Theory has the per-loop counter infrastructure already: trig counters, `lanePlayCount`).
- **Division cueing / quantised pattern cue** maps onto Grid Theory's Act switching, and the meta-pattern with durations is Grid Theory's Song layer, so it is already covered.
- **[unverified recollection] Meadowphysics**: a "rhizomatic cascading counter". Each row is a countdown counter. When a row reaches zero it fires its trigger and can reset, speed up or slow down other rows (rules per row). This could become a "Counter network" drum generator: each lane counts down from N and its firing resets or modifies other lanes, producing interlocked polyrhythms that are neither Euclidean nor random.

### Gaps
- The Metropolix manual (gate-type list, order modes, accumulator parameters) was not read. The product page omits them.
- The Meadowphysics, Earthsea, Levels and Cycles docs were not fetched.

## 5. Rhythm algebra: offsets, products, prime rhythms and rotating divisions

### Takeaway
Noise Engineering's Repetitors derive related rhythms ALGEBRAICALLY from a base pattern (time offsets in Zularic, binary multiplication in Numeric), so child parts are always structurally related to the mother. That differs from Grid Theory's style tables and Euclid: it is a "one rhythm -> family of rhythms" operator.

### Cited Findings
- **Zularic Repetitor**: a rhythmic gate generator based on African music theory. "A core pattern forms the basis and variation is achieved by offsetting this pattern in time relative to the base." A MOTHER channel and 3 CHILD channels: "The CHILD knobs control the offset in beats of each part versus the mother rhythm." 30 rhythms from African, Indian, Latin, Funk and Rock roots in Old World / New World sets. — [search summary of ZR manual](https://manuals.noiseengineering.us/zr/); [NE blog](https://www.noiseengineering.us/blog/pirate-rhythms)
- **Numeric Repetitor**: 32 "prime" rhythms "derived by examining all possible rhythms and weeding out bad ones via heuristic". The 8 criteria include 16 units long, a beat on unit 1, no rotational duplicates, no back-to-back beats, and limits on gap size and beat count, which takes 65,536 candidates down to 32, ordered numerically, with four-on-the-floor as set 1 pattern 0. **Product** outputs treat the prime pattern as a binary number and MULTIPLY it by a factor chosen by knob angle. Factors 2 and 3 first AND the prime with 0x0F0F and 0xF003 respectively. A Measure input resets. — [NR manual](https://noiseengineering.us/manuals/numeric-repetitor/)
- **O&C Piqued**: 4 envelopes, each triggerable by another's end-of-cycle (chains), plus a Euclidean trigger filter ("Bjorklund algorithm"). — [O&C manual](https://ornament-and-cri.me/user-manual-v1_3/)
- Hemisphere lists "Annular Fusion Euclidean Drummer", "Brancher", "Burst", "Palimpsest Accent Sequencer", "Shuffle", "Trigger Sequencer 16", "Enigma" (names only). — [Hemisphere wiki](https://github.com/Chysn/O_C-HemisphereSuite/wiki)

### Inferences
- **"Family" generator for drum lanes**: pick or draw a MOTHER lane, and the other lanes become (a) time-offset copies (Zularic), or (b) the 16-bit pattern x k (mod 2^16), optionally pre-masked (Numeric). Results are related but non-obvious, and deterministic, so they need no seed. Grid Theory's per-lane rotation exists, but multiplication is new.
- **Rhythm search with heuristics**: Grid Theory already scores kicks by LHL syncopation. The NR approach (exhaustively enumerate 2^16, filter by rules such as no adjacent hits, max gap, hit count, unique under rotation) can generate a "browsable library" of all valid rhythms for a lane, steppable with a knob (ordered), instead of random dice. That is deterministic and explorable.
- **Burst / Brancher-style per-step micro-generators** (inferred from names): a step trig that fires a randomised burst (count, spacing, acceleration) is an extension of ratchet with curve and random count.
- **Accent sequencer (Palimpsest, inferred from name)**: an accent pattern on its own length overwriting velocities as an overlay. Grid Theory could add a velocity "accent lane" with its own length (polymetric accents).

### Gaps
- The full ZR manual was not read (exact pattern list, modes "Mother/Child" behaviour with CV). Hemisphere applet mechanisms are inferred from names only, because the wiki index lists no descriptions.
- The 4ms Rotating Clock Divider was not verified. **[unverified recollection]** It outputs /1../8 divisions and a "rotate" CV shifts which division each output gets, so a kit's relationships rotate.

## 6. Harmony generators: neo-Riemannian walks, scale sequencing, quantiser-as-generator

### Takeaway
Grid Theory has a diatonic chord-progression generator. The Eurorack world adds TRANSFORMATIONAL harmony: P/L/R triad moves applied by triggers (Harrington 1200), a Tonnetz grid walked by a vector (Automatonnetz), and scale or mask slots stepped by triggers (Meta-Q). These give chromatic yet smooth-voice-led progressions that a diatonic table cannot.

### Cited Findings
- **Harrington 1200** (O&C): "Trigger inputs TR2, TR3 and TR4 are used to apply the atomic P, L or R transformations", and TR1 resets to the root chord. P, L and R are involutions (applying twice returns the original). Inversion and transposition are set by menu or CV. — [O&C manual](https://ornament-and-cri.me/user-manual-v1_3/)
- **Automatonnetz**: a 5x5 grid of cells, each holding a transform, offset, inversion and mutation event, walked by dx/dy per clock with wrap. — [O&C manual](https://ornament-and-cri.me/user-manual-v1_3/)
- **Meta-Q**: dual quantiser, 4 scale slots per channel (each with scale, MASK, root, transpose). Aux triggers "cycle through either 2, 3, or 4 adjacent scale slots", and CV can select the slot. — [O&C manual](https://ornament-and-cri.me/user-manual-v1_3/)
- **Marbles' learned-importance scale** (see section 2) is another harmony shaper: STEPS strips the least-frequent notes first. — [Marbles manual](https://pichenettes.github.io/mutable-instruments-documentation/modules/marbles/manual/)
- Hemisphere includes "Squanch Shifting Quantizer", "Dual Quantizer" and "Scale Duet Quantizer" (names only). — [Hemisphere wiki](https://github.com/Chysn/O_C-HemisphereSuite/wiki)

### Inferences
- **Neo-Riemannian chord track mode**: the chord track (Poly Act) can be generated as a P/L/R walk. A lane of P/L/R/reset events (or the Drum lanes of a control Act as the three triggers) produces chords each step. Every move changes one note by a semitone or whole tone, giving cinematic, chromatic but smooth progressions. Followers using "snap to chord tones" inherit it for free.
- **Tonnetz XY pad**: a visual 2D lattice (fifths x thirds) where the chord track walks by a vector each bar, with mutation cells. This pairs naturally with the Cartesian idea in section 3.
- **Scale-slot sequencing**: per Block or per bar, the key/scale/mask changes from a short list of slots stepped by a trig lane or Fill button. That gives modal interchange as a sequencing parameter. Grid Theory's Project key is global today, so a "scale lane" would be new.
- **Mask as generator**: a per-Act pitch-class mask (12 toggles) that the Melody generator and live followers respect, animated by an LFO or counter (Squanch-like shifting).

### Gaps
- Instruō Harmonàig and other hardware chord quantisers were not researched (no source fetched). **[unverified recollection]** Harmonàig generates a 4-voice chord from one CV input with selectable chord type and voicing.

## 7. Chaos and stochastic sources as sequencers

### Takeaway
Strange attractors (Lorenz/Rössler), very slow analogue chaos (NLC Sloth) and coupled-oscillator registers (rungler) give bounded, never-repeating but CORRELATED motion. That is ideal for modulating density, pitch centre or scene parameters over minutes, which seeded random dice cannot do.

### Cited Findings
- **Low-rents** (O&C): two generators each compute Lorenz and Rössler "simultaneously", sharing one phase accumulator, with independent speeds. x/y/z map to outputs, and sums or XORs of values are available. rho/c set variability, and extreme values can make the system collapse (a reset pulse recovers it). — [O&C manual](https://ornament-and-cri.me/user-manual-v1_3/)
- **Quantermain Logistic Map** uses the r coefficient to generate values mapped to notes. — [O&C manual](https://ornament-and-cri.me/user-manual-v1_3/)
- Hemisphere includes "LowerRenz", "Neural Net" and "Threshold Logic Neuron" applets (names only). — [Hemisphere wiki](https://github.com/Chysn/O_C-HemisphereSuite/wiki)
- Rungler: see section 1.

### Inferences
- **New LFO shapes**: Lorenz (x/y/z selectable), Rössler, Logistic (r knob that sweeps from fixed point -> period-2 -> period-4 -> chaos, which is musically legible), and Rungler. All are cheap per-sample or per-step iterations and fit `LFOEngine::evaluateShape`. The **logistic map's period-doubling** is a great "complexity" knob: at r=3.2 a 2-note alternation, at 3.5 a 4-note cycle, beyond 3.57 chaos.
- **Slow chaos for arrangement**: an "attractor" driving GEN knobs (density, complexity) or the Grids-style XY, so the music evolves over minutes but stays continuous.
- **Threshold-logic neuron drum lanes** (inferred from name): each lane fires when a weighted sum of other lanes' current states crosses a threshold, a tiny neural or logic network for interdependent rhythms. Pairs with the Meadowphysics counter network.

### Gaps
- NLC Sloth, Wogglebug and the Buchla 266 Source of Uncertainty were not fetched. **[unverified recollection]** Sloth variants have chaotic cycles from seconds (Torpor) to minutes (Apathy) to roughly 15 minutes (Inertia). Wogglebug offers smooth, stepped and "woggle" random outputs from a clock. The 266 offers stored random voltages with adjustable probability distribution and quantised random voltages with 2^n levels.

## 8. Other modules (fragmentary or unverified this session) and a shortlist of plugin features

### Takeaway
Several often-cited modules were not verifiable within this session's budget (Bloom, Pamela's Pro Workout, Teletype, Eloquencer, Varigate, Branches). Their ideas are listed as recollection for follow-up. The strongest, best-sourced ideas for Grid Theory are déjà vu memory, the spread/bias/steps distribution with learned scale importance, per-parameter loops, Cartesian traversal, rhythm algebra, P/L/R chord walks and attractor LFOs.

### Cited Findings
- **Qu-Bit Bloom**: described as a fractal sequencer that uses a user-constructed sequence to recursively generate a tree of related subsequences. Panel labels include ratchets, branches, path, mutation, rate, root. Bloom v2 has 3 channels x 64 steps with "plenty of mutation functionality". — [search summary incl. gearnews](https://gearnews.com/qu-bit-bloom-fractal-sequencer-generates-the-infinite-patterns-of-life); [Synth Anatomy on Bloom v2](https://synthanatomy.com/2025/09/qu-bit-electronix-bloom-v2-three-channel-fractal-sequencer-with-endlessly-evolving-melodies.html)
- **Mimetic Digitalis undo**: edit a pattern and use undo to return to the unedited version (a hardware precedent for Keep/Revert). — [MD product page](https://www.noiseengineering.us/products/mimetic-digitalis)

### Inferences
- **[unverified recollection] Bloom**: a "trunk" sequence (up to 8 steps) spawns up to 8 "branches", each a mutated copy of the trunk. A PATH control selects among play orders through trunk plus branches, and MUTATION sets how far branches drift. Plugin idea: "Branch generator". From a hand-drawn Act, generate N variations at a mutation amount, then play them in a chosen path (A A' A A'' / A A' A'' A'''), which writes Blocks automatically. Grid Theory already has Mutate plus the Block layer, so this is mostly glue: "Grow Block from Act".
- **[unverified recollection] ALM Pamela's Pro Workout**: per-output clock division/multiplication, probability, Euclidean, swing, waveshapes, and "loop" (looped randomness of a set length). Idea: per-lane "loop the random" (a déjà vu per lane).
- **[unverified recollection] Monome Teletype**: event-driven scripts per trigger input, a metro script and 4 pattern tables. Idea: a tiny per-Act script or "rules" lane (e.g. "every 4th bar: transpose +5 and rotate kick by 1"). The trig-condition system already provides a subset of this.
- **[unverified recollection] Winter Modular Eloquencer / Malekko Varigate**: per-step probability on many parameters, plus "variation" or randomness ranges per step (pitch ±range, gate-length range). Idea: per-step RANDOM RANGE p-locks (pitch ±n scale degrees, velocity ±, gate ±), played live. That is distinct from Mutate's baked edits.
- **[unverified recollection] Mutable Branches**: a Bernoulli gate (each trigger goes to output A or B with probability p), with toggle and latch modes. Idea: a "coin-flip router" trig condition that sends a step to lane X or lane Y (kick vs tom, hat vs open hat).

**Shortlist for Grid Theory, ranked by novelty x fit (my judgement):**
1. Déjà vu memory knob (fresh / locked / permuted, length 1-16 incl. odd lengths, scope rhythm/pitch) applied live to Melody and Beat generators. Source: Marbles.
2. Spread / Bias / Steps pitch distribution plus "learn scale importance" from Rec or the existing Acts. Source: Marbles.
3. Per-parameter loop lengths and divisions (note row vs trigger row, alt-note lane, probability = hold value) plus Drunk/Triangle directions. Source: Kria / Metropolix.
4. TM bit-tap drum lanes (single bits and AND combos) plus weighted-bit second line. Source: TM Pulses / Voltages.
5. Cartesian 4x4 traversal with X/Y/Random/Origin triggers drawn from other Acts' lanes, plus snake path tables and mutate-on-visit cells. Source: Mimetic Digitalis / René / Automatonnetz.
6. Rhythm algebra: Mother -> offset children, binary-product children, and a browsable enumerated "prime rhythm" library under rule filters. Source: Zularic / Numeric Repetitor.
7. Neo-Riemannian (P/L/R) and Tonnetz-walk chord track generator, plus scale-slot sequencing per bar. Source: Harrington 1200 / Automatonnetz / Meta-Q.
8. Grids-style 2D XY morph between reference beats with per-lane fill thresholds and chaos, made LFO-modulatable. Source: Grids.
9. Attractor and logistic-map and rungler LFO shapes, and slow chaos driving GEN parameters. Source: Low-rents / Benjolin.
10. Pulse count + gate type per step, plus an accumulator (per-pass transposition). Source: Metropolix.
11. Branch generator: grow a Block of related variations along a path. Source: Bloom.
12. Counter-network or threshold-neuron drum generator. Source: Meadowphysics / Hemisphere neuron (unverified).

### Gaps
- Not researched or verified in this session (budget): Make Noise Wogglebug/Tempi, Intellijel Steppy, Teletype, Ansible Meadowphysics/Earthsea/Levels/Cycles, Pamela's Pro Workout, Disting EX/NT sequencing algorithms, Eloquencer, Squarp Hermod, Varigate, Erica Black Sequencer/Pico Seq, 4ms RCD, Befaco Muxlicer, NLC modules, Bastl Knit Rider/Thyme, Tiptop Circadian Rhythms, Mutable Yarns/Stages/Branches, 1010 Toolbox, Clep Diaz, Joranalogue, Instruō Harmonàig, the Buchla 266. The Hemisphere wiki index gives names only, and per-applet pages (RunglBook, Carpeggio, Palimpsest, Neural Net, Enigma, Darkest Timeline) would give mechanisms. The O&C manual's remaining 57 KB (incl. Sequins) was not read.
- Grids' and Marbles' exact algorithms should be confirmed in pichenettes/eurorack on GitHub before implementation (grids/pattern_generator.cc and resources.cc, marbles/random/t_generator.cc, marbles/random/output_channel.cc, marbles/random/distributions.h, marbles/ramp/ and marbles/random/quantizer.cc are the likely files: path names from recollection).
