# Algorithmic composition techniques for Grid Theory: an implementation catalogue

Scope: classical, academic and modern algorithmic-composition techniques that Grid Theory does NOT already have (it already has a Turing Machine shift-register melody, diatonic progressions with voice leading, LHL-scored drum styles, the Breakery engine, Euclidean with rotation, Mutate/Evolve and Humanize). Written for a C++/JUCE developer.

How to read this file:
- **Cited Findings** hold only facts confirmed by a source fetched or searched this session.
- **Inferences** hold the implementation sketches (pseudo-code, parameters, Grid Theory mapping). These are my own designs unless a citation says otherwise. Statements marked **[prior knowledge]** are standard results I am confident of but did not re-verify this session; the report writer should treat them as unverified.
- "Bake" means the generator writes steps into an Act on the message thread (the current `Generators.cpp` model). "Live" means the change is applied per loop pass at play time, which needs an allocation-free, deterministic `f(seed, passIndex)` so MIDI export can reproduce it.

Budget note: 15 searches were run, so many classical results rest on prior knowledge and are flagged as such.

---

## 1. Markov chains, style imitation and constrained Markov generation (Pachet's Continuator / Flow Machines line)

### Takeaway
Variable-order Markov models learned from the user's own Acts or from Rec input give "more like this" generation cheaply. Pachet and Roy's key contribution is making Markov generation *steerable*: hard constraints (e.g. "step 16 must be the tonic", "end on beat 1") can be imposed without changing the model. For a 16-64 step grid, that is computationally trivial and fits Grid Theory's seeded, bake-to-steps model well.

### Cited Findings
- Pachet and Roy, "Markov constraints: steerable generation of Markov sequences", *Constraints* 16 (2011) 148-172, recast Markov generation as a branch-and-bound constraint satisfaction problem using "elementary Markov constraints". Control requirements are added as extra constraints "without any modification of the generation algorithm". — [Springer](https://link.springer.com/article/10.1007/s10601-010-9101-4)
- The same paper argues that greedy left-to-right generation is computationally cheap but "fundamentally unsuited for interactive control". The CSP formulation costs more but is "naturally steerable". It is demonstrated on chord-sequence and melody generation. — [Springer](https://link.springer.com/article/10.1007/s10601-010-9101-4)
- Follow-up: Pachet, Roy and Barbieri, "Finite-Length Markov Processes with Constraints" (IJCAI 2011), addresses the fact that control constraints induce long-range dependencies that violate the Markov limited-memory hypothesis. — [IJCAI](https://ijcai.org/proceedings/2011/113)
- The line of work is collected in the book *Constrained Markov Sequence Generation: Applications to Music and Text* (Pachet, Papadopoulos, Roy, Springer). — [Springer](https://link.springer.com/978-3-319-43496-4)
- Pearce and Wiggins showed that statistical n-gram induction (the IDyOM line) predicts listeners' melodic expectations as well as or better than Schellenberg's two-factor model. This supports Markov/n-gram models as a *cognitively plausible* basis for "style" rather than a crude hack. — [Pearce & Wiggins, Goldsmiths](https://research.gold.ac.uk/1001/2/COM_2006-Pearce-Wiggins.pdf)
- Pachet also framed 1/f noise generation as a constraint problem ("the Voss constraint", IJCAI 2015), noting that most 1/f music examples in the literature ignore meter, harmony and higher-level structure. — [IJCAI 2015](https://ijcai.org/proceedings/2015/352); [Pachet PDF](https://csl.sony.fr/wp-content/uploads/2022/07/pachet-15a.pdf)

### Inferences
**Tokenisation (the important design decision):**
- Mono: token = (scale degree relative to key, octave offset, duration class {1,2,3,4,6,8 steps}, rest flag). With 7 degrees x 3 octaves x 6 durations plus a rest, about 130 symbols.
- Drum: token = the per-step lane bitmask (uint16 over the owned lanes). Learn the bitmask transitions, conditioned on metric position (step mod 4) to keep the groove's grid. Conditioning on position is a cheap way to keep meter, which the cited 1/f critique says naive models lose.
- Poly: token = chord root degree + quality, plus rhythmic slot.

**Variable-order model (Continuator-style; prefix trees per [prior knowledge] of Pachet 2003):**
```
train(corpus of token sequences, maxOrder K=1..4):
  for each position i, for k in 0..K: counts[context(i-k..i-1)][token(i)]++
  (store contexts in a hash map keyed by a 64-bit FNV of the k tokens; message thread only)
sample(context):
  for k = K down to 0:            // back-off
     if counts[last k tokens] exists and has >= minSupport entries: draw from it with temperature T
  // never stuck: k=0 is the unigram
```
- Knobs: Order (1 = loose, 4 = near quotation), Temperature, "Source" (this Act / all Acts in the Block / Rec buffer), Seed.
- Risk: at order >= 3, a single 16-step source just *copies itself*. Mitigation: cap order by corpus size, or reject outputs whose longest common substring with the source exceeds N tokens (a cheap anti-plagiarism check).

**Steerable/constrained version (fixed length L, unary constraints) [prior knowledge of the 2011 IJCAI result; mechanism re-derived]:**
```
// 1st order, states S, length L, allowed[i] = set of states permitted at position i (unary constraints)
// backward pass: alpha[i][s] = 1 if a valid completion exists from state s at i
alpha[L-1][s] = allowed[L-1][s]
for i = L-2 down to 0: alpha[i][s] = allowed[i][s] && any_t( P(t|s) > 0 && alpha[i+1][t] )
// forward sampling with renormalisation:
s0 ~ prior restricted to alpha[0]
for i in 1..L-1: s_i ~ P(t | s_{i-1}) * alpha[i][t] / Z
```
This is O(L*|S|^2): trivial for L=64, |S|=130. It guarantees "ends on tonic", "beat 1 is a kick", "bar 4 resolves to chord tone" and so on, with no rejection sampling. A weighted version (real-valued backward messages, i.e. the forward-backward algorithm) samples *exactly* from the Markov distribution conditioned on the constraints.

**Feature ideas:**
- **IMITATE**: GEN role that learns from the selected Acts (or the last Rec take) and writes a new Act "in the style of". Knobs: Order, Temperature, Lock-ends (unary constraints: first/last note = root, downbeats in chord).
- **CONTINUE**: Magenta-style "continue": treat the first N steps as given (unary constraints = the existing notes) and fill the rest.
- **Call/response**: constrain the response's last note to resolve and its first note to a chord tone, learned from the call.
- **Pin and regenerate**: the user pins steps in the grid (pinned = unary constraint), and Dice resamples only the rest while keeping the pins musically connected. This is the strongest UX angle because it directly answers "keep this bit, change that bit".

### Gaps
- The exact Continuator data structure (prefix trees with reduction functions) is from prior knowledge; the 2003 paper was not fetched.
- No measured results on how Markov output compares with the existing Turing Machine generator for this product's users.

---

## 2. Cellular automata (elementary rules, Life, Brian's Brain, cyclic CA, Less Concepts, Otomata)

### Takeaway
A CA gives a pattern that *evolves per loop pass* while staying recognisable, which Grid Theory's static generators don't do. A 1D elementary CA over a 16- or 64-cell row maps exactly onto one uint16/uint64 per generation, so it can run live on the audio thread with zero allocation. Less Concepts and Otomata are proven musical precedents.

### Cited Findings
- Less Concepts (dndrks) "uses elementary cellular automata to scan sets of notes and decide which ones to play and when", iterating a seed value through a rule. It creates gates out of the iterating number's binary bits. — [Cycling '74 tutorial](https://cycling74.com/tutorials/algorithms-less-concepts-max-for-live-device-cellular-automata); [maxforlive.com](https://maxforlive.com/library/device.php?id=6167)
- Its core is "adapted from Ezra Buchla's binary-centric implementation of CA in monome's Teletype eurorack module". A norns script version exists (v2.x by dan_derks). — [Cycling '74](https://cycling74.com/tutorials/algorithms-less-concepts-max-for-live-device-cellular-automata); [gist](https://gist.github.com/dndrks/cff11153bcf493239ef939b421bc8108)
- Otomata: each live cell has one of four directions and moves that way every step. A wall hit triggers a note whose pitch depends on the collision position, and the cell reverses. Sources disagree on cell-cell collisions: the original description says the cell turns clockwise, while a SuperCollider port turns agents 90 degrees left. — [Internet Scout](https://archives.internetscout.org/g29041/f4); [AutoMusex](https://github.com/Nimja/AutoMusex); [sccode](https://sccode.org/1-4Xf)
- The Otomata author describes the output as "(practically) never repeating" and gradually evolving, with looping cells ("oscillators") as intended behaviour. — [kottke.org](https://kottke.org/11/04/conways-game-of-music)
- Other CA MIDI sequencers exist as open source, e.g. cellseq (a CA-driven MIDI sequencer). — [GitHub cellseq](https://github.com/huboles/cellseq)

### Inferences
**Elementary CA (Wolfram rule 0..255) [rule semantics: prior knowledge]:**
```
// row = uint64 (or uint16 for 16 steps), cyclic boundary over length L
next = 0
for i in 0..L-1:
   l = bit(row, (i-1) mod L); c = bit(row, i); r = bit(row, (i+1) mod L)
   next |= ((rule >> (l<<2 | c<<1 | r)) & 1) << i
// bitwise form for speed: compute with rotations
```
- Musically useful rules [prior knowledge]: 30 (chaotic, never settles; good hats), 90 (XOR of neighbours, Sierpinski triangles; self-similar fills), 110 (complex, gliders), 184 (traffic flow: hits drift and queue), 150, 105, 45. Many rules die (all 0) or saturate: a "rule browser" should skip rules that die within 4 generations from the current seed.
- Mapping options:
  1. **Gate row**: bits = steps, one generation per bar or per loop pass (Less Concepts style).
  2. **Note scanner**: bits = pitch rows; at each step the CA advances and live bits select which scale degrees sound (Less Concepts' "scan sets of notes").
  3. **Drum kit**: run one CA per lane with different rules and the same seed.
- Live implementation: `gen = f(seed, rule, passIndex)` iterated from the seed, so MIDI export renders pass N identically. Cache the last generation and its index so it is not iterated from 0 each pass. Allocation-free.
- Knobs: Rule, Seed (an editable 16-bit row: let the user draw generation 0 in the grid), Generations-per-bar, Reseed-every-N-passes, Density mask (AND with a Euclidean pattern to keep the groove).

**Game of Life on the Act grid (2D, toroidal: rows = pitch, columns = steps):** B3/S23. Variants [prior knowledge]: HighLife B36/S23 (replicators), Seeds B2/S (explosive, needs damping), Day & Night B3678/S34678. One generation per loop pass. Risk: Life tends to die or freeze into still lifes within ~10-50 generations on small boards. Fixes: inject a glider when the population drops below a threshold, or reseed from the user's original notes ("breathing" back to the source).

**Brian's Brain (3-state) [prior knowledge]:** off -> on if exactly 2 neighbours are on; on -> dying; dying -> off. It never freezes and produces constant gliders. Map on = full velocity, dying = ghost note (low velocity or 50% chance) for built-in dynamics.

**Cyclic CA [prior knowledge]:** n states; a cell advances to (s+1) mod n if any neighbour is already at s+1. It self-organises from noise into rotating spirals. Map the state to velocity or to a scale degree for slowly rotating arpeggio-like waves.

**Otomata-style agents (bouncing arrows):** On a 2D board (rows = scale degrees, columns = steps, or a square 9x9 as in the original), agents move one cell per step. A wall hit plays a note (pitch from the row, or from the column for horizontal walls). On collision, rotate clockwise. This is deterministic and allocation-free (fixed max agents, e.g. 32). It runs live as a "generative Act type", or it can bake N bars.

**Feature ideas:**
- **CA lane**: a drum-lane or Mono gate source "Rule 30 / 90 / 110 / custom", evolving one generation per pass, with an "AND with Euclid" mask.
- **LIFE pass**: each loop pass applies one Life/Brian's Brain generation to the Act's notes, with a "Return to source every N passes" knob.
- **Bouncers**: an Otomata panel that writes into a Mono/Poly Act.

### Gaps
- The norns Less Concepts script's exact feature set was not confirmed (only the gist header and the M4L docs).
- No source compared musical usefulness across Wolfram rules; the rule list above is prior knowledge.

---

## 3. L-systems and generative grammars (Lindenmayer, Prusinkiewicz, Steedman, GTTM-style phrase structure)

### Takeaway
Grammars give *hierarchical* structure (phrase, sub-phrase, motif) that every other technique here lacks. Steedman's jazz-blues grammar is a ready-made, documented chord generator for the chord track. L-systems give self-similar melody with branching (polyphony). Both need a hard length cap because strings grow exponentially.

### Cited Findings
- Steedman, "A Generative Grammar for Jazz Chord Sequences", *Music Perception* 2(1), 1984, pp. 52-77. Recursive rewrite rules generate well-formed jazz variants of the basic I-IV-I-V-I twelve-bar blues and, slightly modified, "rhythm changes". — [Edinburgh PDF](https://homepages.inf.ed.ac.uk/steedman/papers/music/40285282.pdf); [Wikipedia: Chord rewrite rules](https://en.wikipedia.org/wiki/Chord_rewrite_rules)
- One rule expands a chord (other than a dominant seventh) into that chord plus its subdominant. Rules 0-2 alone generate the chord roots of the basic twelve-bar. — [Steedman draft](https://homepages.inf.ed.ac.uk/steedman/papers/music/batat.pdf)
- Terrat (2004) describes the grammar as six context-sensitive rewrite rules, and notes that Marc Chemillier used Steedman's grammar for computer jazz composition. Rule counts differ between sources. — [Terrat, HAL](https://hal-lirmm.ccsd.cnrs.fr/lirmm-00108783/document)
- Steedman: "infinitely many variations" of the primordial twelve-bar blues are recognised as such by jazz musicians. — [Steedman slides](https://homepages.inf.ed.ac.uk/steedman/papers/music/shortslides.pdf)

### Inferences
**Steedman-style rules [prior knowledge of the commonly cited rule set; check the paper for exact numbering]:**
```
Rule 1: x(m)        -> x(m/2) x(m/2)              // split a chord's duration
Rule 2: x(m)        -> x(m/2) x7/IV-of-x(m/2)?    // add the subdominant (the documented rule)
Rule 3: w x7        -> D7-of-x  x7                // dominant (V of x) preparation: secondary dominant
Rule 4: D7 x        -> bII7 x                     // tritone substitution
Rule 5: w x         -> ii-of-x V-of-x x           // ii-V insertion
Rule 6: x x         -> x #x° x                    // passing diminished
```
- Algorithm: start from the 12-bar skeleton (I x4, IV x2, I x2, V, IV, I x2, in bar units), apply N rewrites chosen by seeded RNG with per-rule weights ("Jazziness" knob = rewrite count; "Substitution" weights). Then hand the result to the existing chord voicing / voice-leading code, and write it to the chord track Act.
- Allocation: use a fixed array of 64 chord slots; reject a rewrite that would exceed 64 slots or split below 1 step.

**D0L / stochastic L-system melody (Prusinkiewicz 1986 turtle interpretation [prior knowledge]):**
```
axiom "F", rules F -> "F[+F]F[-F]F" (or user-chosen), iterate n=2..4, cap string at e.g. 512 symbols
interpret: F = play note at current degree for 1 step, advance time
           f = rest 1 step;  + / - = degree up/down by `interval`
           [ = push (degree, time-branch) ; ] = pop    // branches = a second voice: Poly, or a second Mono lane
           > / < = duration x2 / x1/2
truncate to Act length; optionally "read" the string with a window that slides 1 symbol per loop pass (live variation)
```
- Stochastic L-systems (several productions per symbol with probabilities) and parametric L-systems give variety; context-sensitive rules give phrase-ending behaviour.
- Character: strongly self-similar, motif-and-development sounding. Risk: monotone up/down drift. Fix: wrap or fold degrees (reuse Grid Theory's octave folding from SMOOTH).

**GTTM-ish phrase grammar (simplified, inferred):**
```
Phrase(len) -> Antecedent(len/2) Consequent(len/2)
Antecedent ends on a half cadence (degree 2/5/7), Consequent ends on degree 1
each half -> Motif m, Variation(m) where Variation in {repeat, sequence +k, invert, fragment+extend}
```
This is cheap: one motif from the Turing Machine or Markov generator, then structure from the grammar.

**Feature ideas:**
- **BLUES/JAZZ chord track**: Steedman rewrite generator with a "Jazziness" knob for the chord track.
- **GROW**: an L-system melody role with axiom/rule presets ("fern", "Sierpinski", "Cantor") and Iterations, Interval and Branch->Poly knobs.
- **FORM**: an antecedent/consequent wrapper around any melody generator, so 16-step generators produce a 32/64-step period that resolves.

### Gaps
- The exact Steedman rule list was not verified; the rule table above is reconstructed and needs checking against the PDF.
- Prusinkiewicz's 1986 ICMC paper was not fetched.

---

## 4. Fractal and self-similar sequences (1/f, Nørgård, Thue-Morse, Fibonacci/Sturmian, Cantor, Kolakoski, de Bruijn, ruler)

### Takeaway
These are tiny integer sequences, often computable from the step index alone (`f(n)`, no state). That makes them ideal for allocation-free live use and for deterministic export. The most musically useful for a step sequencer are Voss 1/f (pitch and velocity), the Nørgård infinity series (melody), Sturmian/Fibonacci words (non-repeating "irrational Euclid"), Kolakoski (long/short rhythm), the ruler sequence (metric accent) and de Bruijn (exhaustive rhythm cells).

### Cited Findings
- Voss and Clarke (*Nature*, 1975) reported 1/f power spectra in loudness and pitch fluctuations of music and speech. — [Nature](https://www.nature.com/articles/258317a0)
- In their 1978 JASA follow-up, compositions whose note pitch and duration came from 1/f sources sounded pleasing, white-noise sources sounded too random, and 1/f^2 (Brownian) sources sounded too correlated. — [Yale Fractal Geometry: Voss & Clarke](https://gauss.math.yale.edu/fractals/Panorama/Music/VossClarke/VossClarke.html)
- The Voss dice algorithm (popularised by Martin Gardner, *Scientific American*, April 1978) sums several dice, re-rolling only some of them each step: high-order dice change slowly and low-order dice change quickly. — [IJCAI 2015, Pachet et al.](https://ijcai.org/proceedings/2015/352); [Bulmer, UQ](https://people.smp.uq.edu.au/MichaelBulmer/research/papers/fractalmusic.pdf)
- Critique: Voss and Clarke's 1/f evidence was based on audio loudness, and later work argues they failed to find a fractal distribution of notes. Most 1/f music examples ignore meter, harmony and higher-level structure. — [Pachet 2015 PDF](https://csl.sony.fr/wp-content/uploads/2022/07/pachet-15a.pdf)
- Nørgård's infinity series: s(0)=0, s(2n) = -s(n), s(2n+1) = s(n)+1. Equivalently, it is the fixed point of the map a -> (-a, a+1). — [Au, Drexler-Lemire, Shallit, arXiv 1402.3091](https://arxiv.org/pdf/1402.3091)
- Nørgård developed the series in 1959. Rhythmic (golden-section based) and harmonic (overtone/undertone based) infinity series followed in the early 1970s, first combined in his Symphony No. 3. A two-tone variant also exists. — [Lawton Hall](https://www.lawtonhall.com/blog/2019/9/9/per-nrgrds-infinity-series); [Global Musical Modernisms](https://globalmusicalmodernisms.hcommons.org/?p=105)
- Practical caveat: applied chromatically the series does not stay in a diatonic scale, so it must be mapped through scale degrees for tonal use. — [Tables & Waves](https://tablesandwaves.github.io/infinity-series)

### Inferences
**Voss-McCartney pink sequence (bake or live; state = N dice) [algorithm detail: prior knowledge]:**
```
N = 4..6 dice (each uniform 0..R); counter k
step: k++ ; i = count_trailing_zeros(k) ; if i < N: dice[i] = rng()   // exactly one die changes per step
value = sum(dice) (+ an always-rerolled white die for detail)
map: degree = scaleQuantise(value) over Range; or velocity = 60 + value
```
- Knob "Colour": white (N=1) -> pink (N=4..6) -> brown (integrate the white sequence with reflecting walls). This single control spans the Voss/Clarke white / 1/f / 1/f^2 result.
- Risk (cited critique): no meter. Fix: sample the 1/f value only on onsets chosen by an existing rhythm generator, and snap downbeats to chord tones (reuse ChordMap).

**Nørgård infinity series:** compute s(n) by recursion on the binary digits of n (O(log n), no state, so live-safe):
```
s(n): s = 0; walk the bits of n from MSB to LSB:
      bit 1 -> s = s + 1 ; bit 0 -> s = -s      // follows s(2n)=-s(n), s(2n+1)=s(n)+1
pitch = root + scaleDegree(s(n + offset) * intervalMul)
```
- Knobs: Offset (start index, the "where in the infinite melody"), Interval multiplier (1 = steps, 2 = thirds), Two-tone mode (s mod 2), Mirror (negate). The *same* melody recurs at x2, x4, x8 slower tempos (s(2n) = -s(n)), so a "canon at 1/2 speed in inversion" is mathematically built in: an obvious **Nørgård canon** feature using per-lane/voice rate.

**Thue-Morse:** t(n) = popcount(n) & 1 [prior knowledge]. Never repeats a block three times in a row (cube-free). Use as an accent/velocity mask or a two-sound alternation (kick/snare, open/closed hat) that is balanced yet never mechanically periodic.

**Fibonacci word / Sturmian rhythm ("irrational Euclid") [prior knowledge]:**
```
hit(n) = floor((n+1)*a + phi) - floor(n*a + phi)   // a = density in (0,1), phi = rotation
```
- With rational a = k/L this yields a maximally even (Euclidean / Christoffel) rhythm, i.e. Grid Theory's existing Euclid as a special case. With irrational a (golden ratio conjugate 0.618, sqrt2-1) the rhythm never repeats. Continuing n across loop passes (n = pass*L + step) gives a hat/perc line that is always "the same feel" but never literally loops.
- Feature: "Euclid > Irrational" toggle that keeps the phase running across passes.

**Cantor rhythm:** hit if the base-3 representation of n (over 3^k steps: 27 or 81, crop to 64) has no digit 1 [prior knowledge]. Gives clustered, gappy, self-similar fills.

**Kolakoski sequence (1,2,2,1,1,2,1,2,2,1,2,2,...: the sequence describes its own run lengths) [prior knowledge]:**
```
generate: seq=[1,2,2]; i=2; while len<N: append (3 - last) repeated seq[i] times; i++
use as durations: 1 = 1 step, 2 = 2 steps (or 1 = 16th, 2 = 8th) -> long/short rhythm with no period
```
Generalise to alphabets {1,3} or {2,3} for different swing feels.

**Ruler sequence (2-adic valuation) [prior knowledge]:** v(n) = count_trailing_zeros(n) (with n=0 as the maximum). That is exactly a metric-hierarchy weight (beat 1 > beat 3 > beats 2,4 > 8ths > 16ths), as in a Lerdahl-Jackendoff metric grid. Use it as the velocity curve for "accent by metre" or as a probability profile (`chance = base + v(n)*k`).

**de Bruijn sequence B(2,n) [prior knowledge]:** a cyclic binary sequence of length 2^n in which every n-bit window appears exactly once. B(2,4) is 16 steps long and contains every possible 4-step rhythm cell. Generate it with the FKM (Lyndon word concatenation) algorithm. Use it for an "every cell once" practice/variation pattern, or B(k,2) over k drum voices so every ordered pair of drums is adjacent exactly once.

**Feature ideas:**
- **Pink**: a melody/velocity "Colour" knob (white / pink / brown).
- **Infinity**: a Nørgård melody role with Offset and a built-in half-speed inverted canon voice.
- **Irrational Euclid** for perc lanes.
- **Kolakoski / Fibonacci** rhythm presets in the Euclid menu.
- **Metric accent** velocity tool from the ruler sequence.

### Gaps
- Tom Johnson's self-similar melody constructions (1996, *Self-Similar Melodies*) were not researched this session.
- No published comparison of the musical usefulness of Thue-Morse, Kolakoski or Cantor rhythms was found; the claims above are design judgements.

---

## 5. Chaos (logistic map, Hénon, Lorenz, Rössler, Chua) quantised to scales

### Takeaway
Chaotic maps give "structured unpredictability" with a single order-to-chaos control. The logistic map is the best fit: its parameter r passes through fixed point, period 2, period 4, period-doubling cascade, chaos and periodic windows, so one knob produces musically meaningful repetition lengths. Continuous attractors (Lorenz) need fixed-step integration per sequencer step, not per sample, to stay deterministic. Float determinism across platforms is the main engineering risk.

### Cited Findings
- No sources on musical use of chaos maps were fetched this session (budget). All results in this section are prior knowledge.

### Inferences
**Logistic map [prior knowledge]:** x' = r*x*(1-x), x in (0,1).
- r < 3: settles to a fixed point (a single repeated note).
- 3 < r < 3.449: period 2. Up to about 3.544: period 4. Cascade until about 3.5699.
- Above that: chaos, with windows of order (r ~ 3.83: period 3).
- Feature: **"Order" knob = r** mapped 2.9..4.0, with x -> scale degree (quantise x*Range to scale rows) and optional x -> velocity. Dice = new x0. Musically, sweeping r audibly moves from a riff, to 2-note and 4-note figures, to free melody, and back to a 3-note ostinato in the window. That is a unique and easily explained control.

**Hénon [prior knowledge]:** x' = 1 - a*x^2 + y, y' = b*x (classic a=1.4, b=0.3). Two coupled outputs: x -> pitch, y -> velocity or gate.

**Lorenz [prior knowledge]:** dx = s(y-x), dy = x(r-z) - y, dz = xy - b*z, with s=10, r=28, b=8/3. Integrate with RK4 at a fixed dt *per sequencer step* (e.g. 4 substeps of dt=0.01). x -> pitch (lobe switching sounds like register changes), z -> velocity, |dx| -> gate length or ratchet. Rössler (a=0.2, b=0.2, c=5.7) is gentler with a single lobe. Chua's double scroll behaves like Lorenz with sharper switching.

**Engineering:**
- Bake to steps: generate on the message thread, store results. This avoids cross-platform float divergence in live playback and makes export trivially exact.
- If live: use fixed point or `double` with `-ffp-contract=off` (FMA contraction changes chaotic trajectories). Even then, compiler/arch differences can diverge after about 50 iterations. Simplest rule: chaos is baked, never live. **[inferred risk]**
- Quantisation: map continuous output -> scale degrees through the existing scale/chord tooling. Add hysteresis (only change the note if the quantised value moved by >= 1 degree) to avoid jitter between adjacent notes.

**Feature ideas:**
- **CHAOS role** for Mono: Map {Logistic, Hénon, Lorenz}, Order (r/a), Range, Seed (x0).
- **Chaos LFO shape**: Grid Theory's LFOs already have per-Act runtime and a Drawn shape; a "Logistic S&H" shape is a small addition and gives CC modulation that is chaotic but stable in character.

### Gaps
- No sourced examples of commercial sequencers using logistic/Lorenz were gathered this session (eurorack examples may be covered by other researchers).

---

## 6. Stochastic methods: Xenakis sieves, distributions, GENDYN-style walks, Ames constrained search

### Takeaway
Xenakis sieves (unions/intersections/complements of residue classes) are the standout: they describe scales, rhythms and polymeters in one compact algebra, and over 64 steps every residue class is literally a `uint64_t` mask, so sieve evaluation is a handful of bitwise ops. Bounded random walks applied *per step across loop passes* (a MIDI analogue of GENDYN) give slowly evolving loops.

### Cited Findings
- A sieve is built from residual classes (modulus, shift) combined by logic operations. Ariza's object-oriented Python implementation (in athenaCL) argued that no complete implementation had been widely distributed and that Xenakis's published code was incomplete. — [Ariza, *Computer Music Journal* via MUSE](https://muse.jhu.edu/article/184240/pdf)
- Exarchos and Jones frame sieve theory as mainly about creating scales from combined residue-class sets, and describe a Max/MSP instrument built on Ariza's work. — [Exarchos & Jones, Goldsmiths](https://eprints-gro.gold.ac.uk/15753/1/11.2-Dimitris-Exarchos-%26-Daniel-Jones.pdf)
- Xenakis's first published sieve material dates to 1965. He used residue classes for *Akrata*. — [Exarchos SMC07](https://eprints.goldsmiths.ac.uk/15756/1/SMC07%20Paper%2011.pdf)
- The Rust crate `xensieve` parses sieve expressions (a Shunting-yard parser) and supports complement, intersection, symmetric difference and union of residuals. — [docs.rs xensieve](https://docs.rs/crate/xensieve/0.6.0/source)
- An asymmetric sieve cannot be written using union alone (it needs intersection/complement). — [sccode "sieves"](https://sccode.org/1-5fS)
- A teaching/working-group resource on Xenakis sieves exists with worked examples. — [Xenakis workgroup: Sieve Theory](https://capital-g.github.io/xenakis-workgroup/01-sieves.html); [MIT OCW 21M.380 lecture](https://ocw.mit.edu/courses/21m-380-music-and-technology-algorithmic-and-generative-music-spring-2010/a2cee3d433c13ac541764ac0c7802497_MIT21M_380S10_lec13.pdf)

### Inferences
**Sieves as bitmasks (perfect fit for 64 steps):**
```
uint64 rc(m, r, L):  mask = 0; for n = r mod m; n < L; n += m: mask |= 1ull << n
expr AST: Union(a,b) = a|b ; Inter(a,b) = a&b ; Comp(a) = ~a & fullMask(L) ; XOR = a^b
// rhythm: hits = eval(expr) ; "shift the sieve" (add k to every r) = rotation
// pitch: evaluate over 0..127 using two uint64 words; that is the sieve *scale*
```
- Classic examples [prior knowledge]: whole-tone = (2,0); octatonic = (3,0) | (3,1); "son clave over 16" can be written as a sieve; polymeter "3 against 4" = (3,0) | (4,0) within 12 steps.
- UI: an expression text field `3@0 | 4@1 & !8@3` (the athenaCL/xensieve-style notation), or a stack of up to 4 residue rows (modulus/shift spinners) with an op per row. Display the resulting mask live in the grid.
- Sieve scales over a range larger than an octave give *non-octave-repeating scales* (e.g. (13,0)|(13,4)|(7,2)), which is genuinely novel in a MIDI sequencer. Feed them into the pitch quantiser in place of a 12-TET scale.
- Character: rhythmic sieves sound like composite polymeters (Schillinger-like). Long-modulus sieves sound asymmetric but structured.

**Distributions for stochastic choice [prior knowledge of Xenakis's toolkit]:**
- Exponential inter-onset intervals (Poisson process at density lambda), quantised to steps: "Poisson hats".
- Cauchy-distributed melodic intervals (mostly small, occasional huge leaps). Gaussian around a centre pitch. Linear/triangular for velocity.
- Implementation: inverse-CDF on SplitMix64 uniforms (already in Generators.cpp), all deterministic.

**GENDYN-style per-step random walks (MIDI analogue) [inferred design; GENDYN itself is audio-rate waveform synthesis, prior knowledge]:**
```
for each step i: value[i] (pitch degree / velocity / nudge) does a random walk between loop passes:
   delta[i] += rngGauss() * stepSigma ; clamp/mirror delta[i] to +-maxDelta    // 2nd-order walk
   value[i] += delta[i] ; mirror at [lo, hi] barriers ("elastic" walls)
deterministic: value(pass) = walk from seed for `pass` iterations (cache last pass)
```
This is a **"Drift"** process: the loop slowly morphs, pass by pass, but always within bounds. Mirror barriers (reflect) keep it from sticking at the rails. Live-capable: per-step state is 64 floats, no allocation. To make it export-reproducible, derive per-step RNG streams from (seed, step) so pass N can be recomputed.

**Ames-style constrained search [prior knowledge]:** generate note by note. At each step draw candidates in weighted-random order, test them against rules (range, no repeated pitch > 2, leap recovery, chord tone on beat), and backtrack on dead ends. This is the same family as Grid Theory's LHL generate-and-test, applied per decision rather than to whole patterns. Cap the backtracking depth for bounded run time.

**Feature ideas:**
- **SIEVE** in the GEN panel: rhythm sieve for drum lanes and Mono gates, plus "Sieve scale" in the scale menu.
- **DRIFT**: a live process per Act: velocity / pitch / nudge random-walk between passes with Amount, Speed and "Return to home" (an elastic pull toward the original).
- **Poisson** density rhythm for perc.

### Gaps
- Xenakis's *Formalized Music* was not consulted directly; distribution choices are from prior knowledge.

---

## 7. Rhythm theory: Toussaint, necklaces, rhythm distance, timelines/clave, polyrhythm, phasing, tempo canons, isorhythm, tala/tihai, metric modulation

### Takeaway
Grid Theory already has Euclid and polymeter. The most valuable additions are *metrics and transforms over rhythms*: evenness, swap distance, interpolating between two rhythms, necklace enumeration (browse "all rhythms with k hits"), a curated timeline/clave library, tihai fill generation tied to the existing FILL condition, Reich-style phase shifting, isorhythm (talea vs color) and Nancarrow tempo canons using the existing per-lane rate.

### Cited Findings
- Demaine et al., "The Distance Geometry of Music": rhythms are modelled as points on a circle, and Euclidean rhythms are the unique rhythms that maximise evenness. — [arXiv 0705.4085](https://arxiv.org/pdf/0705.4085)
- The same paper characterises deep rhythms (each inter-onset distance occurs a unique number of times). Winograd-deep requires every distance 1..k-1 to appear with distinct multiplicity. Erdős-deep only requires that distances which appear have unique multiplicities. Deep rhythms form a subclass of generated rhythms. — [arXiv 0705.4085](https://arxiv.org/pdf/0705.4085)
- Toussaint's *The Geometry of Musical Rhythm* (CRC 2013; 2nd ed. 2020) includes chapters on Rhythmic Oddity, Deep Rhythms, and Regular and Irregular Rhythms. — [Routledge](https://www.routledge.com/The-Geometry-of-Musical-Rhythm-What-Makes-a-Good-Rhythm-Good-Second-Edition/Toussaint/p/book/9780815370970); [Wikipedia](https://en.wikipedia.org/wiki/The_Geometry_of_Musical_Rhythm)
- Schillinger's rhythms derive from interference of simple periodic motions: two (or more) metronome-like generators at constant intervals produce a resultant attack-duration group, and "fractioning" systematically extends the set of resultants. — [Absil, Schillinger-based rhythm text](https://fransabsil.nl/archpdf/rhythm.pdf); [CORE thesis](https://core.ac.uk/download/215253928.pdf); [SAE: Pulse, Pattern, Permutation](https://creo.sae.edu.au/staffscholarshipnz/6)

### Inferences
**Evenness and oddity metrics (to score or filter generated rhythms):**
- Evenness = sum over pairs of onsets of the chord length 2*sin(pi*d/L) (higher = more even) [the Demaine et al. framework]. Normalise by the Euclidean rhythm's value to get 0..1. Use it as a knob: "Evenness 0..1" in a rhythm generator that searches (generate-and-test, as with LHL) for patterns near a target evenness.
- Rhythmic oddity [prior knowledge of Arom's property, which Toussaint discusses]: no two onsets lie exactly L/2 apart (the cycle is never split into two equal halves). Many African timelines have it. Test: `!(mask & rotl(mask, L/2))` for even L: one instruction.
- Deepness test: histogram of all pairwise circular distances; check uniqueness of the multiplicities.

**Rhythm distance and MORPH:**
- Hamming distance = popcount(a ^ b).
- Swap distance (for equal onset counts k) [prior knowledge, Toussaint]: sort both onset lists; distance = sum |a_i - b_i| minimised over cyclic rotations of the pairing. It equals the minimum number of adjacent swaps.
- **MORPH between two Acts' rhythms**: move one onset one step per interpolation stage along the optimal pairing. That gives a sequence of intermediate rhythms where each differs by one swap. Unequal onset counts: add/remove onsets at the positions of least metric weight first. Feature: a "Morph A->B" slider, or a live process that walks one stage per loop pass.

**Necklace enumeration ("browse every rhythm with k hits in L steps") [prior knowledge]:** binary necklaces = rhythms up to rotation. Enumerate with Sawada's fixed-density necklace algorithm (or brute-force over C(16,k) masks, keeping the lexicographically smallest rotation, which is trivial for L=16). Sort by evenness or by LHL syncopation and expose a "Rhythm index" knob: scrolls from the most even to the most syncopated rhythm with exactly k hits. That is deterministic, seedless, and very playable.

**Timeline / clave library [prior knowledge, Toussaint's "distinguished timelines" paper, 2005]:** over 16 steps, onsets:
- son 3-2 {0,3,6,10,12}; rumba {0,3,7,10,12}; bossa nova {0,3,6,10,13}; gahu {0,3,6,10,14}; shiko {0,4,6,10,12}; soukous {0,3,6,10,11}.
- 12/8 standard bell = E(7,12) {0,2,4,5,7,9,11}.
- 2-3 clave = son rotated by 8.
Provide these as one-click lane patterns plus "clave-aware" generation, i.e. bias bass/chord onsets toward clave onsets.

**Schillinger resultants (well specified, cheap):**
```
resultant(a, b): P = lcm(a,b); onsets = { n in [0,P) : n % a == 0 || n % b == 0 }; IOIs = diffs
r(3,2) over 6 -> onsets 0,2,3,4 -> IOIs 2,1,1,2
r(4,3) over 12 -> onsets 0,3,4,6,8,9 -> IOIs 3,1,2,2,1,3
```
The resultant gives *durations* (feed into Mono note lengths) or onsets (lanes). It is the same as a union sieve (3,0)|(4,0), so it can share the SIEVE implementation. "Fractioning" [prior knowledge]: the secondary resultant built from a and b including their cross-products, e.g. r(3/2) gives the 18-pulse 3:2 pattern; implement with three generators a^2, ab, b^2. **[inferred]**

**Polyrhythm / hemiola generator:** a over b inside one bar: onsets at round(i*L/a) for lane 1 and round(j*L/b) for lane 2 (or use per-lane rate a/b, which Grid Theory already supports). Hemiola preset = 3:2 at the bar level (6/8 vs 3/4 accents via velocity).

**Reich phasing (discrete) [prior knowledge]:** two copies of a pattern; copy B is rotated by one step every N passes. Clapping Music uses a 12-pulse pattern `x x x . x x . x . x x .` with the second part shifting by one pulse per section, returning to unison after 12 shifts. Implementation: a live "Phase" setting on a lane or Act: `rotation = (pass / N) mod L`, applied at fire time (no step editing, so export reproduces it). Continuous phasing (Piano Phase) = a slightly faster rate; on a grid, use nudge accumulation: `nudge = frac(pass * epsilon)`, then wrap and rotate.

**Nancarrow tempo canons [prior knowledge]:** the same line in several voices at tempo ratios (e.g. 3:4:5, or irrational in Study 33), often arranged so the voices converge at a point. Grid Theory already has per-lane rate for drums; extend to "canon voices" for Mono: up to 3 extra playheads reading the same steps at rates {1, 4/3, 3/2, 2} with transposition. Convergence-point option: choose start offsets so all voices meet at step L of the slowest voice: offset_v = L_total - L/rate_v.

**Isorhythm (talea/color) [prior knowledge]:** a rhythm (talea) of T onsets and a pitch list (color) of C notes; note i gets talea[i mod T] and color[i mod C]. The full cycle is lcm(T, C) notes. Feature: in Mono, decouple the pitch sequence from the gate pattern: "Color length" 1..16 independent of the rhythm. This is the classic Eurorack "pitch track vs gate track lengths" trick (cf. Grid Theory's polymeter, which is per drum lane only).

**Tihai and korvai (Indian rhythm) [prior knowledge]:** a tihai = phrase P (length p) played 3 times with 2 gaps g, landing exactly on sam (beat 1). Total length 3p+2g. To land on the downbeat of the next cycle, start at step `L - (3p + 2g)` (mod L). Generator: choose (p, g) such that 3p+2g <= fill length, take P = the last p steps of the current pattern (or a drum roll). Korvai: more complex arithmetic structures (phrases growing or shrinking in arithmetic progression, then a tihai). **Feature: TIHAI fill**: writes a FILL-conditioned tihai into the last 1-2 bars (ties into the existing Fill/NotFill trig conditions).

**Metric modulation generator [inferred]:** re-group the 16th grid in 3s (dotted-8th pulse) for N bars: accents/kicks at every 3rd 16th, then snap back. This produces "implied tempo change" fills. Implementation = the Euclid lane with a grouping parameter plus velocity accents.

**Feature ideas:**
- **Rhythm browser** (necklaces sorted by evenness/syncopation).
- **Morph A->B** (swap-distance interpolation; can be live, one stage per pass).
- **Timeline library** plus clave-aware bass.
- **Phase** (Reich) and **Canon voices** (Nancarrow) as play-time processes.
- **Color/Talea** decoupling for Mono.
- **TIHAI** fill generator.

### Gaps
- The "Rhythmic Oddity" chapter content was not retrieved; the definition above is prior knowledge.
- Pressing's cognitive complexity measure and the full Toussaint timeline list were not verified this session.
- No source was retrieved for the swap-distance interpolation method; it is an inferred design.

---

## 8. Melodic and harmonic devices: tintinnabuli, serialism, Messiaen, canon/fugue, species counterpoint, Schillinger, neo-Riemannian/Tonnetz, Tymoczko voice leading, motif development, contour

### Takeaway
These are mostly *transforms of an existing Act* rather than generators from nothing, which fits Grid Theory's Poly/Mono + chord track architecture. Highest value: a **tintinnabuli T-voice** derived from any Mono line (simple, documented rule, gorgeous result), **neo-Riemannian PLR walks** for the chord track (three involutions, trivially implementable), **motif development operators** as GEN tools, **canon/fugue playheads**, and a **species counterpoint** counter-melody generator.

### Cited Findings
- In tintinnabuli, the T-voice may only use notes of a central triad and is determined by the M-voice through a strict procedure, e.g. always the first triad note above the M-voice. — [arXiv 2603.26989](https://arxiv.org/html/2603.26989v1)
- Positions are encoded as +1, +2, -1, -2 (and alternating): sign = above/below the M-voice, number = nearest (1) or next (2) triad tone. Positions are invariant under octave transposition. — [Tokun, Euromac 2017](https://creaa.unistra.fr/websites/gream/Activites/Euromac_2017_-_Postprint_-_Article_-_TOKUN_Elena.pdf); [arXiv 2603.26989](https://arxiv.org/html/2603.26989v1)
- A formalisation of Pärt's *Summa* as tintinnabuli processes generated a score matching the original in over 93% of notes; only about half of the mismatches (3.5%) needed correcting because of voice interdependencies. — [arXiv 2603.26989](https://arxiv.org/html/2603.26989v1)
- An informal community method: for each M-voice pitch, pick the closest triad pitch below it. — [Opusmodus forum](https://opusmodus.com/forums/topic/2831-parametric-tintinntabuli/)
- Schillinger's two-generator interference (see section 7) is the basis of his entire system. — [Absil PDF](https://fransabsil.nl/archpdf/rhythm.pdf)

### Inferences
**Tintinnabuli T-voice (bake or live: pure function of the M note):**
```
triadPCs = {root, root+3/4, root+7} (from key, or from the chord track's chord at that time: a modern twist)
T(mPitch, pos):
   candidates = all MIDI notes whose pc is in triadPCs, excluding mPitch's own pitch class if pos excludes unison
   above = sorted candidates > mPitch ; below = sorted candidates < mPitch
   +1 -> above[0] ; +2 -> above[1] ; -1 -> below[0] ; -2 -> below[1]
   alternating -> +1 on odd notes, -1 on even notes (or per phrase)
```
Feature: **TINTINNABULI** = select a Mono Act, generate a T-voice into a Poly Act or a second Mono Act (or render it into the same Poly Act as an added voice). Knobs: Position, Triad source (key / chord track), Octave. Live version: a per-Act "T-voice" toggle that adds the note at fire time on another channel. That is cheap and allocation-free.

**Serialism / tone rows [prior knowledge]:** row R of 12 pcs (or a 7-degree "diatonic row"). Forms: P_n = R + n; I_n = (2*R[0] - R) + n (mod 12); R = reversed P; RI = reversed I. The 12x12 matrix is trivially precomputable. Grid feature: "Row" role: pitch order from the row form chosen per bar (P0, I5, R0, ...), rhythm from any rhythm generator. Diatonic rows avoid the atonal sound for most users.

**Messiaen [prior knowledge]:** modes of limited transposition (mode 1 = whole-tone, mode 2 = octatonic, mode 3 = 9-note 2-1-1...) as scale presets. Non-retrogradable rhythms = palindromic durations. Feature: a **Palindrome** constraint for any generator: write steps 0..L/2 and mirror (step i = step L-1-i). Also "added value" (add a 16th to one note of a regular pattern) as a Mutate option.

**Canon / Fugue Machine style [prior knowledge: Fugue Machine (iOS) plays up to 4 playheads over one pattern with independent speed, direction and transposition]:** extra playheads per Mono/Poly Act:
```
voice v: start offset d_v steps, rate r_v in {1/2, 1, 2, 3/2}, direction {fwd, rev}, transposition t_v (diatonic degrees), invert flag
note at step s for voice v = transform(sourceNoteAt( (s*r_v - d_v) mod L or reversed ))
```
Implementation: these are boundary walks on additional clocks, which Grid Theory already does for per-lane rates (`actLaneClocks`). Extending clocks to "canon voices" of Mono/Poly Acts reuses that machinery. Output on the same or separate MIDI channels.

**Species counterpoint generator (Fux rules) [prior knowledge]:** given a cantus (an existing Mono Act, one note per beat), generate a counter-line:
```
first species, per note: interval to cantus must be consonant {P1,m3,M3,P5,m6,M6,P8 (+octaves)}; start/end on perfect consonance
forbid parallel/direct 5ths and 8ves; prefer contrary motion; max leap a 6th (or octave); after a leap > 4th, step back the opposite way
no more than 3 consecutive parallel 3rds/6ths; climax note unique; penultimate = leading tone to the final (cadence)
search: beam search (width ~32) or DFS with backtracking over scale degrees; cost = weighted soft-rule violations
```
Run time: a 16-64 note search is milliseconds on the message thread. Later species (2:1, 4:1 with passing tones; 4th species suspensions) map onto grid subdivisions. Feature: **COUNTER**: generate a counter-melody to the focused Mono Act in a new Act (above or below). This is a very "music theory app" feature but practical for bass lines against a lead.

**Neo-Riemannian PLR and Tonnetz walks [prior knowledge, verified arithmetic]:** triad = (root pc, maj/min).
```
P: (r, maj) <-> (r, min)
R: (r, maj) -> (r+9, min) ; (r, min) -> (r+3, maj)
L: (r, maj) -> (r+4, min) ; (r, min) -> (r+8, maj)
```
Each is an involution moving one voice by a semitone or whole tone (parsimonious voice leading). Compound cycles: PL alternation = hexatonic cycle (6 triads); PR = octatonic cycle (8 triads); LR alternation traverses all 24 triads. Feature: **TONNETZ chord track**: a walk string ("LPRL...") or a weighted random walk (weights for P, L, R, plus "stay") writes the chord track. The voice leading is automatically smooth because each move changes only one tone. This gives cinematic, non-functional progressions, complementary to the existing functional/diatonic generator.

**Tymoczko-style minimal voice leading [prior knowledge]:** for chords of n <= 4 voices, the optimal voice leading from X to Y = min over permutations (and octave shifts) of sum |x_i - y_pi(i)|. Brute force: 4! = 24 permutations x small octave set. Grid Theory already does voice leading over inversions for CHORDS; extending it to *arbitrary* chord sets (PLR output, sieve chords) uses the same minimiser.

**Motif development operators (GEN tools on a selection) [prior knowledge, standard theory]:**
- Sequence: repeat the motif transposed by +k scale degrees, n times.
- Inversion: mirror around an axis degree (diatonic, so intervals stay in key).
- Retrograde: already exists as Reverse; retrograde-inversion combined.
- Augmentation/diminution: durations x2 or x1/2 (step positions scale).
- Fragmentation: repeat only the first/last k notes.
- Extension: append the motif's last interval repeatedly.
- Interval expansion: multiply intervals by 2 (seconds become thirds).
- Ornamentation: add neighbour or passing tones on off-steps (low velocity).
- Rhythmic displacement: rotate by 1 step (exists as Rotate).
- Feature: **DEVELOP**: select a 2-8 step motif in the grid (the existing marquee selection), choose a plan (e.g. "A, seq+1, seq+2, frag x2, cadence"), and it fills the Act. This would use the existing VariationRun Keep/Revert.

**Contour-based generation [inferred]:** the user draws a contour (the LFO panel already has a 16-point draw page) or picks a contour string (U/D/S per note). Then generate pitches with direction from the contour and interval size from a distribution (mostly steps), snapping downbeats to chord tones. "Draw a shape, get a melody" is intuitive, and the infrastructure (`LFOConfig::drawn[16]`) already exists.

**Interval vector constraints [prior knowledge]:** restrict chords/melodies to sets whose interval-class vector matches a target (e.g. all-interval tetrachords, "quartal only"). Useful as a filter on generated Poly chords.

**Feature ideas (summary):** TINTINNABULI, TONNETZ chord track, COUNTER, DEVELOP, CANON voices, Palindrome constraint, Row role, Contour draw.

### Gaps
- Fugue Machine's exact feature set and Tymoczko's geometric framework were not verified this session.
- No open-source tintinnabuli library was found; the arXiv paper is the most rigorous algorithmic source.

---

## 9. Process and systems music: Eno loops, Riley's In C, Glass additive process, Cage chance, Cardew, Lucier, Tom Johnson

### Takeaway
Process music maps directly onto Grid Theory's Song > Block > Act structure and the loop-pass counter. Most processes are deterministic functions of the pass index, which makes them export-safe live transforms ("Process" layer) rather than one-shot generators.

### Cited Findings
- No sources specific to Eno, Riley, Glass, Cage or Cardew were fetched this session (budget). Everything below is prior knowledge and should be verified before being quoted in product copy.

### Inferences
**Eno incommensurable loops [prior knowledge: *Music for Airports* "2/1" used tape loops of different, non-multiple lengths]:** each note (or note group) loops on its own prime-ish length. Grid Theory feature: **"Airport" mode** for Mono/Poly: each placed note gets its own loop length (e.g. lengths drawn from {17, 19, 23, 29, 31} steps). The texture recurs only at the LCM (astronomically long), giving ambient, never-repeating overlap. Implementation = polymeter per note group (Grid Theory has per-drum-lane length; generalise to "loop groups" in Mono/Poly).

**Terry Riley *In C* [prior knowledge: 53 short cells; each performer repeats each cell any number of times before moving on, staying within a few cells of the group]:** map cells -> Acts (or short step ranges), performers -> MIDI channels or lanes. Rule per voice per pass: advance with probability p, unless more than W cells ahead of the slowest voice (wait) or behind the leader by W (must advance). Grid feature: a **Block "Ensemble" mode** in which several voices walk the Block's Act cells independently under the In C rule. Deterministic per seed and pass.

**Philip Glass additive/subtractive process [prior knowledge, e.g. *Music in Fives*-type additive patterns]:** with motif notes a b c d e, play a b, a b c, a b c d, a b c d e, then subtract back. Implementation: a live "Additive" process on an Act: pass k plays the first n(k) notes of the motif, with n following 1..N..1. Also the "add one note per repeat" process on a bar.

**Cage chance / I Ching [prior knowledge: Cage used I Ching hexagrams, i.e. 64 outcomes from 6 binary lines, for chance operations]:** 64 hexagrams = 64 steps. The three-coin method gives the line probabilities: yin 3/8, yang 3/8, changing yin 1/8, changing yang 1/8. That makes a fun, explainable "oracle" generator: cast a hexagram per step or per bar, with changing lines (the second hexagram) as the variation for the next pass. Mostly a novelty, but it brands well.

**Cardew *The Great Learning* Paragraph 7 [prior knowledge: each singer picks a note heard from a neighbour, producing slowly converging/drifting drones]:** voice i at pass k takes the pitch voice i-1 had at pass k-1 (with a small probability of a new note). This gives slowly propagating drones across Poly voices.

**Lucier *I Am Sitting in a Room* (iterative process) [prior knowledge]:** analogue = apply the same transform every pass (e.g. "quantise to chord + smooth + drop the weakest note"), so the loop converges to its "resonant" core. Feature: **ITERATE**: choose a transform and an iteration count; each pass applies it once more (with Keep at any point).

**Tom Johnson counting music / self-similar melodies [prior knowledge: Johnson's music uses explicit counting processes and self-similar melodic structures]:** e.g. "Counting Duets" or the loop structure n, n+1, n+2 ... Implementation: an additive-process family like Glass.

**Feature ideas:**
- A per-Act **Process** slot (live, deterministic from pass index): Phase (Reich), Additive (Glass), Drift (random walk), Iterate (Lucier), Morph A->B (Toussaint), CA generation, Rotate-every-N. Export renders N passes.
- **Ensemble (In C)** at Block level.
- **Airport loops** for Mono/Poly.

### Gaps
- None of the process-music claims were verified this session. Specific cell counts, loop lengths and coin probabilities should be confirmed before use in documentation or marketing.

---

## 10. Optimisation and search: genetic algorithms, interactive evolution, constraint solving, annealing, scoring models (Narmour/Schellenberg, IDyOM, tension)

### Takeaway
Grid Theory already does generate-and-test (LHL syncopation scoring) and already has an interactive variation history (VariationRun Keep/Revert). The natural next steps are (a) **melodic scoring** with Schellenberg's two-factor model (two numbers, cheap, empirically validated) as the melody analogue of LHL, and (b) **interactive evolution**: breed between kept variations. Full GA/annealing is only worth it when there is a good fitness function.

### Cited Findings
- Narmour's Implication-Realization model is a theory of melodic expectation focused on cognitive aspects rather than analysis. — [Wikipedia: Implication-Realization](https://en.wikipedia.org/wiki/Implication-Realization)
- Schellenberg (1997) simplified the I-R model, and later work reduced it to two principles: revised proximity and pitch reversal. — [Wikipedia: I-R](https://en.wikipedia.org/wiki/Implication-Realization)
- In a study with children (ages 5, 8, 11) and adults, Schellenberg's two-factor model equalled or surpassed Narmour's model in predictive accuracy with fewer predictors. — [Schellenberg et al., U Toronto](https://sites.utm.utoronto.ca/sites/sites.utm.utoronto.ca.glenn_website/files/download/JEPGeneral.pdf)
- Pearce and Wiggins argue expectancy can be accounted for entirely by statistical learning of sequential melodic structure, matching or beating the two-factor model. — [Pearce & Wiggins](https://research.gold.ac.uk/1001/2/COM_2006-Pearce-Wiggins.pdf)
- Pachet's IJCAI 2015 work treats even 1/f generation as constraint satisfaction, illustrating constraint programming as a general generation framework. — [IJCAI 2015](https://ijcai.org/proceedings/2015/352)

### Inferences
**Two-factor melodic expectancy score [model structure: prior knowledge of Schellenberg 1997; weights to tune]:**
```
for consecutive intervals (i1 = p1-p0, i2 = p2-p1):
  proximity(i2)  = -|i2| (in semitones)       -> small intervals expected
  reversal(i1,i2) = if |i1| >= 7 (large): +1 if direction(i2) != direction(i1) and |i2| small, else -1
                    if |i1| <= 2 (small): 0 (or weak continuation)
expectancy(melody) = mean over notes of (a*proximity + b*reversal)
```
Use it like LHL: a "Surprise" knob = target expectancy. Generate K candidates (Turing Machine / Markov / chaos) and keep the closest to target. Low target = singable; high target = angular. This gives *every* melody generator a musically meaningful "complexity" control.

**Interactive evolution ("user as fitness", GenJam-style [prior knowledge: Biles's GenJam (1994) used human feedback as GA fitness for jazz solos]):**
```
population = the VariationRun versions the user marked Keep (cap ~8)
BREED: child = crossover(parentA, parentB) at bar boundaries (or per lane for drums), then a light mutation (existing Mutate)
"Like"/"Dislike" buttons adjust selection weights; Dislike culls
```
Grid Theory already stores before/after StepsBanks and per-version GenSettings. Breeding is a new operator on existing data, and per-lane crossover for drums (kick from A, hats from B) is immediately musical. Feature: **BREED** button on the VariationBar.

**Simulated annealing / local search [prior knowledge]:** state = the Act's notes; moves = Mutate operators; cost = weighted sum of (LHL syncopation distance to target) + (expectancy distance) + (chord-tone-on-beat penalty) + (range penalty) + (repetition penalty). Temperature schedule over ~2,000 iterations is a few ms for 64 steps. This could unify all scorers into one "Target" panel.

**Tension curves [prior knowledge: Lerdahl's tonal tension model and Farbood's 2012 tension model combine harmonic distance, melodic attraction, dissonance, onset density and register]:** a cheap proxy per bar = w1*(chord distance from tonic on the circle of fifths) + w2*(fraction of non-chord tones) + w3*(onset density) + w4*(mean register). Feature: the user draws a **tension curve over a Block** (reuse the drawn-LFO UI), and generators pick candidates per Act whose proxy matches the curve. This is how to get "builds" and "drops" from generators.

**Constraint solving:** a small CSP/beam solver (as in COUNTER, section 8) can host all hard rules: range, scale, chord tones on beats, no more than N repeated notes, ends on tonic, pinned steps. Pachet's Markov constraints (section 1) are the probabilistic version.

**Feature ideas:** a **Surprise** knob (two-factor score), **BREED** (interactive GA), a **Tension** curve for Blocks, and a unified **Target** solver.

### Gaps
- GenJam details, Lerdahl's and Farbood's exact formulae and Charles Ames's systems were not fetched; the two-factor coding above is a sketch and the exact quantification should be taken from Schellenberg 1997.

---

## 11. Lightweight machine learning: MusicVAE/GrooVAE, Drumify, small RNNs, on-device inference

### Takeaway
Magenta Studio proved the musical value of VAE-based Generate / Continue / Interpolate / Groove / Drumify. The *interaction ideas* (latent interpolation between two patterns, "groove transfer", "drumify a rhythm") are worth copying even without neural nets: swap-distance morphing (section 7), Markov continuation (section 1) and template-based groove extraction approximate them. Embedding real models is feasible off the audio thread, but model size and licensing were not established this session.

### Cited Findings
- Magenta Studio's first release had five apps: Generate, Continue, Interpolate, Groove and Drumify. Generate uses MusicVAE. — [Magenta Studio announcement](https://magenta.tensorflow.org/studio-announce)
- Groove and Drumify are powered by GrooVAE (Jon Gillick et al.). Drumify generates a score and velocities to fit any rhythmic groove; Groove adds human timing/velocity to an existing score, "similar to humanization functions common in DAWs". — [Magenta GrooVAE](https://magenta.tensorflow.org/groovae)
- GrooVAE models are variants of the recurrent VAE architecture of MusicVAE. — [Magenta GrooVAE](https://magenta.tensorflow.org/groovae); [GrooVAE paper arXiv 1905.06118](https://arxiv.org/pdf/1905.06118v2.pdf)
- MusicVAE's latent space supports interpolation between musical sequences. — [Magenta MusicVAE](https://magenta.tensorflow.org/music-vae); [MusicVAE paper arXiv 1803.05428](https://arxiv.org/html/1803.05428)
- MagentaMusic.js tooling supports shrinking checkpoints by removing training variables and quantising weights; no model sizes were stated. — [npm @magenta/music](https://npmjs.com/package/@magenta/music)

### Inferences
- **Groove extraction without ML [inferred]:** Grid Theory has per-step timingNudge and velocity. "Groove from Act" = average the nudge/velocity per step position (mod 16) over a source (a recorded take or a reference Act), then apply it to the target ("GrooVAE-lite"). This is deterministic, tiny, and directly uses the Rec feature. Groove libraries (MPC-style swing templates) fit the same slot.
- **Drumify without ML [inferred]:** take the onset pattern of a Mono/Poly Act (or a Rec take), place kicks on the strongest-metric onsets, snares on backbeat-adjacent onsets and hats on the rest, then hand off to the BEAT/Breakery engine with the onset pattern as the kick candidate set. That gives "a beat that follows my riff".
- **Embedding real models [inferred, not sourced]:** ONNX Runtime or a small inference library on a background thread, writing results into an Act via the same snapshot-outside / swap-inside discipline as other generators. Concerns: binary size (several MB per model plus runtime), CPU spikes, cross-platform determinism (GPU/threads change floats, so force single-threaded CPU and fixed seeds), and model licence and training data. Small RNNs via a header-only real-time inference library (e.g. RTNeural [prior knowledge]) are an option for tiny models.
- Recommendation: copy the interaction ideas first (Continue, Interpolate, Groove, Drumify) with the deterministic methods above. Revisit neural models only if users ask for "style" beyond what Markov imitation of their own Acts gives.

### Gaps
- No parameter counts or checkpoint sizes for MusicVAE/GrooVAE were found in this session's searches.
- No data on CPU cost of these models in a plugin context.
- Licensing of Magenta checkpoints and training data for commercial embedding was not researched.

---

## 12. Physics and simulation: bouncing balls, pendulum waves, orbits, boids, springs

### Takeaway
Physical models give intuitive, visual, "explainable" generators. Bouncing-ball accelerating ratchets are a particularly good fit because Grid Theory has per-step `timingNudge`, so geometric (non-grid) timing can be baked precisely. Pendulum waves and orbits are just polymeter with a physical story, which Grid Theory's engine already supports.

### Cited Findings
- No sources on physics-based sequencers were fetched this session (budget). The physics below is standard [prior knowledge].

### Inferences
**Bouncing ball [prior knowledge physics]:** with coefficient of restitution e, the bounce height scales by e^2 and the flight time between bounces scales by e. So IOIs form a geometric series t_n = t_0 * e^n, with total time t_0/(1-e).
```
place bounce n at time T_n = t0 * (1 - e^n)/(1 - e); stop when t0*e^n < minIOI (e.g. 1/4 step)
step = floor(T_n), nudge = frac(T_n) (clamped to Grid Theory's -0.5..0.5 by choosing the nearest step)
velocity_n = v0 * e^n   (impact speed scales by e)
```
Multiple notes on one step become a ratchet only if the existing ratchet rule allows; otherwise write individual steps with nudges. Feature: **BOUNCE**: drop a ball on a step (click), with Elasticity and Start-height knobs. The accelerating drum roll and decaying velocity sound strikingly natural. Reverse mode = an "anti-bounce" (accelerando in reverse) build-up into a downbeat.

**Pendulum waves [prior knowledge]:** N pendulums with frequencies (K+k)/T return to alignment every T. On a grid: row k loops every L/(K+k) steps (or with length K+k). Equivalent to polymeter lanes with lengths K, K+1, K+2, ... converging at the LCM. A "Pendulum" preset for per-lane lengths/rates makes a dramatic realignment moment.

**Orbits / planetary sequencer [prior knowledge]:** planets with periods P_i (steps, possibly fractional) fire when crossing angle 0 (or at multiple trigger angles). Kepler-style period ratios such as 2:3:5:8 sound like polyrhythms; eccentricity gives non-uniform timing (fast near periapsis) via nudge. Visual feature first, sound second.

**Boids / flocking [prior knowledge]:** agents in a (step, pitch) plane with separation/alignment/cohesion; each pass, sample the agents' positions as notes. This produces clustered, moving melodic swarms. Deterministic with a fixed number of agents and seeded initial positions. Cost is O(n^2) for n <= 16, trivial.

**Springs / mass-spring per step [inferred]:** treat per-step velocities as masses connected by springs. "Pluck" one step (raise its velocity) and over subsequent passes the energy propagates and damps across neighbouring steps. This gives living velocity contours.

**Newton's cradle [inferred]:** an accent travels through a chain of hits and "pops out" at the far end each pass, i.e. an accent that ping-pongs between the first and last notes of a group.

**Feature ideas:** **BOUNCE** (best fit), **Pendulum** lane-length preset, **Orbits** view, **Swarm** generator.

### Gaps
- No commercial or academic examples were gathered (eurorack/plugin examples may be covered by the other research streams).

---

## 13. Sonification and data-driven seeds: text, numbers, images

### Takeaway
Low effort, high charm. Most valuable as *seed sources* for Grid Theory's existing deterministic generators ("type a word, get a beat"), not as a melodic theory in itself.

### Cited Findings
- No sources were fetched for this section (deliberately brief, per the brief).

### Inferences
- **Text to seed:** FNV-1a hash of a typed word -> 64-bit seed for any generator. It is shareable ("my bassline is called 'Tuesday'") and deterministic. Very cheap to add to the GEN panel.
- **Text to rhythm:** ASCII bits per character -> 8-step gates; or Morse code (dot = 1 step on, dash = 3 on, gaps = 1/3/7 off) -> a rhythm whose density follows the word.
- **Number digits:** pi or e digits in base 7 -> scale degrees; base 2 -> gates. Deterministic and endless; offset = the start digit. A novelty.
- **Image scan:** brightness of an image column -> pitch, width -> steps. Requires image loading UI; low priority.

### Gaps
- None researched; low priority.

---

## 14. Which techniques fit Grid Theory best (synthesis and priorities)

### Takeaway
The strongest additions are those that (a) reuse existing machinery (bitmask lanes, per-lane clocks, VariationRun, ChordMap, drawn-LFO UI, timingNudge), (b) are deterministic per seed and pass, and (c) add a *dimension Grid Theory lacks*: steerable imitation of the user's own material, per-pass evolution, rhythm metrics and morphing, hierarchical form, and voice-derivation transforms.

### Cited Findings
- Steerability (adding constraints without changing the generator) is the key advantage of constraint-based Markov generation. — [Pachet & Roy 2011](https://link.springer.com/article/10.1007/s10601-010-9101-4)
- Euclidean rhythms are exactly the maximally even rhythms, so evenness-based tools generalise the Euclid feature Grid Theory already has. — [Demaine et al.](https://arxiv.org/pdf/0705.4085)
- A simple two-factor expectancy model predicts listeners as well as more complex models, so it is a cheap scorer for melody generation. — [Schellenberg et al.](https://sites.utm.utoronto.ca/sites/sites.utm.utoronto.ca.glenn_website/files/download/JEPGeneral.pdf)
- Tintinnabuli is rule-based enough that an implementation reproduced 93% of *Summa*. — [arXiv 2603.26989](https://arxiv.org/html/2603.26989v1)
- Magenta Studio validated Continue / Interpolate / Groove / Drumify as producer-facing interactions. — [Magenta Studio](https://magenta.tensorflow.org/studio-announce)

### Inferences
**Tier 1: high value, low risk, reuses existing code:**
1. **SIEVE** (rhythm + scale): uint64 residue-class masks; one small expression parser. Rhythm sieves also give Schillinger resultants for free.
2. **Pin + regenerate / IMITATE / CONTINUE** (constrained Markov over the user's Acts or Rec takes). The backward-filter + forward-sample algorithm is O(L*|S|^2).
3. **TINTINNABULI** T-voice from any Mono line (with the chord track as the triad source: a modern twist).
4. **TONNETZ** PLR walk for the chord track (three involutions; voice leading comes free).
5. **BOUNCE** (geometric ratchet via timingNudge).
6. **Rhythm browser** (necklaces by evenness/syncopation) and **MORPH A->B** (swap distance).
7. **TIHAI** fill tied to the existing Fill condition.
8. **Surprise** knob (two-factor expectancy) as generate-and-test for every melody generator, like LHL for drums.

**Tier 2: a new "Process" layer (live, per-pass, deterministic in pass index; export renders N passes):**
- CA generation (Rule 30/90/110, Brian's Brain), Reich Phase, Glass Additive, GENDYN-style Drift, Lucier Iterate, Morph-per-pass, Sturmian/irrational Euclid phase. Design constraint: implement each as a pure transform `apply(steps, seed, passIndex) -> fired notes` evaluated at fire time without mutating the Act. That stays allocation-free, keeps undo out of the audio path, and lets MidiExport reproduce it by passing the pass index. **[inferred architecture]**

**Tier 3: bigger features:**
- **CANON voices / Fugue Machine playheads** for Mono/Poly (extends `actLaneClocks`).
- **COUNTER** (species counterpoint beam search).
- **DEVELOP** (motif plan over a selection) and **FORM** (antecedent/consequent wrapper).
- **Steedman blues/jazz** chord track grammar.
- **BREED** (interactive GA over VariationRun) and a Block-level **Tension curve**.
- **Ensemble (In C)** at Block level; **Airport loops** for Mono/Poly.

**Tier 4: novelty / later:** chaos roles (bake only), L-system GROW, Otomata bouncers, boids, I Ching oracle, text seeds (cheap), neural models (only after the deterministic Continue/Interpolate/Groove/Drumify equivalents ship).

**Cross-cutting engineering rules (inferred from Grid Theory's CLAUDE.md invariants):**
- Every generator = pure function of (settings, seed, source steps) -> steps, built in a heap Act outside the state lock, swapped in, with one undo snapshot (the existing `transformAct` / `applyVariation` path).
- Live processes: fixed-size state only, no `std::vector` growth, no `juce::Random::getSystemRandom()`, per-(seed, step, pass) RNG streams (SplitMix64) so any pass is recomputable for export.
- Chaotic/float-sensitive generators bake only (cross-platform float divergence).
- Hard caps on anything exponential (L-system strings, grammar rewrites, search depth) so worst-case time is bounded on the message thread too.

### Gaps
- No user research on which of these producers actually want; prioritisation is a design judgement.
- Several Tier 2/3 items depend on how the existing Sequencer clock and export code would host a Process layer; that needs a codebase design pass, not covered here.
