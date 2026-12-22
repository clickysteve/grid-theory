# Live-coding pattern languages and meta-sequencing: transformations a grid sequencer can steal

Scope: TidalCycles / Strudel, Sonic Pi, SuperCollider Patterns, ORCA, Mercury / total-serialism, hex/binary rhythm notation, plus DAW/hardware meta-sequencing (Bitwig Operators, Ableton Follow Actions, Dirtywave M8). Every catalogue entry has: semantics (with a tiny example), the tool that has it, and a one-line non-code UI idea for Grid Theory (GT). Documented = taken from the fetched official docs (cited). Inferred = my own reasoning or training knowledge, always marked.

GT baseline (from project CLAUDE.md, so not repeated as "new"): Elektron trig conditions incl. Fill/NotFill/First/NotFirst/PRE/Ratio N:M up to 8, per-step probability/ratchet/nudge/slide, polymeter + per-lane rate and swing, transport modes incl. Random (`applyTransportMode`), per-layer ppq anchors (Act/Block can be re-anchored mid-play), Euclidean with rotation, reverse/invert/rotate/transpose, Mutate/Evolve with KEEP/REVERT, Humanize, Turing Machine melody, BEAT + Breakery drum engines, Song cells and Block cells with trig conditions.

---

## Q1. Tidal/Strudel mini-notation: what structural grammar could become per-step grid features?

### Takeaway
The mini-notation's power is that a single step slot can hold *structure over time*: subdivision `[]`, per-cycle alternation `<>`, random choice `|`, probability `?`, replication `!`, elongation `@`/`_`, Euclid `(k,n,rot)` and polymeter `{}`/`{}%n`. GT already has polymeter, Euclid, probability and ratchet; the missing big ones are **per-step alternation (`<a b c>`)**, **per-step random choice (`a|b|c`)** and **weighted elongation**.

### Cited Findings
Each entry: symbol, semantics, example. All from [Tidal mini-notation reference](https://tidalcycles.org/docs/reference/mini_notation).
- `~` rest. `s "~ hh"`. 
- `[ ]` groups steps into one subdivided slot: `s "[bd sd] hh"` = bd and sd share the first half-cycle.
- `.` shorthand separator for top-level groups: `s "bd sd . hh hh hh"`.
- `,` inside brackets plays patterns simultaneously: `s "[bd sd, hh hh hh]"` (a 2-against-3 polyrhythm inside one cycle).
- `*` repeats a step inside its slot: `s "bd*2 sd"` (ratchet-like, but the slot stays the same length).
- `/` slows a step: `s "bd/2"` (plays every other cycle).
- `|` random choice between events with equal probability: `s "[bd|cp|hh]"`.
- `< >` alternates between events, one per cycle: `s "bd <sd hh cp>"` → cycle 0 "bd sd", cycle 1 "bd hh", cycle 2 "bd cp", then repeats.
- `!` replicates a step as new steps: `s "bd!3 sd"` = 4 steps.
- `_` extends the previous event by one step: `s "bd _ _ ~ sd _"`.
- `@` elongates an event by a weight: `s "superpiano@3 superpiano"` → first note takes 3/4 of the cycle.
- `?` randomly removes an event, default probability 1/2, or a given probability: `s "bd? sd"`, `s "hh?0.8"`.
- `( , )` Euclidean rhythm with optional offset/rotation: `s "bd(3,8)"`, `s "bd(3,8,1)"`.
- `{ }` polymetric sequence where patterns wrap to a shared step length: `s "{bd sd stab, cp arpy cr arpy}"`; `{ }%n` gives the explicit subdivision: `s "{bd hh 808:4}%8"`.
- Euclid arguments can themselves be patterns: `euclid "<3 5>" "[8 16]/4"` — the number of hits alternates per cycle — [Tidal conditions reference](https://tidalcycles.org/docs/reference/conditions).
- Mini-notation `?` is the same operation as `degradeBy`: Strudel documents `s("hh*8").degradeBy(0.2)` alongside the mini-notation `s("[hh?0.2]*8")` — [Strudel random modifiers](https://strudel.cc/learn/random-modifiers/).
- `|` in Strudel is the per-cycle random choice `chooseCycles`/`randcat`: `s("bd | hh | sd").fast(8)` — [Strudel random modifiers](https://strudel.cc/learn/random-modifiers/).

### Inferences
UI translations for GT (all inferred designs):
- **Per-step alternation `<>` = "Alt" layer.** A step can hold 2-4 alternative contents (pitch/velocity/whole note set) that cycle one per Act pass. This is more expressive than Ratio (which only gates on/off): it varies *content*. UI: right-click step > "Alternates: 2/3/4", then small dots on the cell show which alt is being edited; the condition strip shows "A/B/C". Engine: index = `actPlayCount % nAlts`, so it reuses GT's existing play-count machinery.
- **Per-step random choice `|`** = same Alt storage but picked randomly (seeded, see Q3) instead of cyclically. A toggle on the Alt group: "Cycle / Random / Random no-repeat (Pxrand)".
- **`[ ]` subdivision vs `*` ratchet**: GT ratchet = `*`. Add "Tuplet step": a step plays its N notes *with different pitches* evenly across the slot (`[c e g]` in one 1/16) — i.e. a micro-arp inside a step. UI: Inspector "Subdivide: 2/3/4/5" with per-sub pitches.
- **`@` elongation / timeCat**: GT already has note length; but `@` reweights *steps themselves* (a step taking 3 slots, others shrinking). A "Step weights" view would be a non-grid time warp; probably cheaper as a "Groove template" (see swingBy in Q4).
- **`/` per-step slowdown**: equivalent to Ratio 1:2 already in GT; nothing new.
- **Patterned Euclid `"<3 5>"`**: GT Euclid is a one-shot edit; a *live* Euclid lane whose k alternates per pass ("k = 3, 5" list) is a cheap meta-sequencing feature. UI: per-lane "Live Euclid" with up to 4 k values cycling.
- **Text entry box**: a small optional "mini-notation" text field per lane for power users (`x ~ x [x x]`, `x(3,8,2)`) is a known pattern from live coding; low priority, but the parser is small.

### Gaps
- The Tidal mini-notation page does not document `..` ranges or `'` chord syntax; I did not verify their semantics from a primary source (training knowledge: `"0 .. 3"` = `0 1 2 3`; `"c'maj e'min"` = chord names in Tidal, used in the `rolled` example on the time page).

---

## Q2. Time-conditional transformations ("every Nth cycle do X") — exact semantics

### Takeaway
Tidal/Strudel's core meta-sequencing idea is a **transformation gated by the cycle number**: `every N f`, `every' N offset f`, `whenmod M N f`, `foldEvery [5,3] f`, `ifp test f g`, `chunk N f`, `lastOf/firstOf`, `someCyclesBy p f`, `timeLoop`, `loopFirst`. GT already gates *notes* by cycle (Ratio, First, Fill); what it lacks is gating *transformations of the whole Act* by cycle.

### Cited Findings
From [Tidal conditions reference](https://tidalcycles.org/docs/reference/conditions) unless noted.
- **every N f**: applies f every N cycles. `every 3 rev $ n "0 1 [~ 2] 3"` → reversed on cycles 0, 3, 6...; `every 3 (fast 2)` for functions with args.
- **every' N offset f**: offset version; `every' 3 0` = cycles 0,3,6; `every' 3 1` = cycles 1,4,7. `every 3` = `every' 3 0`.
- **foldEvery [5,3] f**: applies f once for each listed period that the cycle number is a multiple of, so on cycle 15 f is applied twice. `foldEvery [5,3] (|+ n 1)`.
- **when test f**: applies f when a test on the integer cycle number is true: `when ((elem '4').show) (striate 4)` = cycles whose decimal representation contains a 4.
- **whenT test f**: same but tests continuous time.
- **whenmod a b f**: applies f when `cycle mod a >= b`. `whenmod 8 4 (fast 2)` → cycles 4-7 of every 8 are double speed (the classic "second half of the phrase" variation).
- **ifp test f g**: if/else on cycle number: `ifp ((== 0).(flip mod 2)) (striate 4) (# coarse "24 48")`.
- **Strudel lastOf(n, f) / firstOf(n, f)**: every n cycles, counting from the last or first cycle of the group: `note("c3 d3 e3 g3").lastOf(4, x=>x.rev())` → reversed on the 4th of every 4 cycles — [Strudel conditional modifiers](https://strudel.cc/learn/conditional-modifiers/).
- **Strudel when(binary_pat, f)**: applies f while a boolean pattern is true: `"c3 eb3 g3".when("<0 1>/2", x=>x.sub("5"))` — [Strudel conditional modifiers](https://strudel.cc/learn/conditional-modifiers/).
- **chunk n f**: divides the cycle into n parts and applies f to one part per cycle, advancing in order and wrapping (`chunk 4 (# speed 2)` → quarter 1 on cycle 0, quarter 2 on cycle 1...). **chunk' n f** walks the parts in reverse — [Tidal alteration reference](https://tidalcycles.org/docs/reference/alteration). Strudel: `chunk`, `chunkBack` (= Tidal `chunk'`), and `fastChunk` (the source pattern's cycles are not repeated for each set of chunks) — [Strudel conditional modifiers](https://strudel.cc/learn/conditional-modifiers/).
- **timeLoop t**: takes the cycle count modulo t: `timeLoop 7` on `"<bd sn cp hh>"` = `"<bd sn cp hh bd sn cp>"` — [Tidal alteration](https://tidalcycles.org/docs/reference/alteration).
- **loopFirst**: loops only the first cycle of a pattern — [Tidal alteration](https://tidalcycles.org/docs/reference/alteration).
- **spread f [a,b,...]**: applies f with each value in turn, one per cycle: `spread fast [2,3]` → cycle 0 fast 2, cycle 1 fast 3. **fastspread** squeezes all of them into one cycle; **spreadChoose / spreadr** picks a random value per cycle — [Tidal alteration](https://tidalcycles.org/docs/reference/alteration).
- **const p**: replaces the pattern entirely: `every 3 (const $ sound "arpy*3")` — [Tidal alteration](https://tidalcycles.org/docs/reference/alteration).
- **within (a,b) f**: applies f only inside an arc of the cycle: `within (0, 0.5) (fast 2)` — [Tidal time reference](https://tidalcycles.org/docs/reference/time).
- **someCyclesBy p f / someCycles f**: applies f to about p of cycles, whole cycles at a time: `someCyclesBy 0.93 (# speed 2)` — [Tidal randomness](https://tidalcycles.org/docs/reference/randomness); Strudel `someCyclesBy(.3, f)` "decided cycle by cycle" — [Strudel random modifiers](https://strudel.cc/learn/random-modifiers/).

### Inferences
- **Per-Act "Transform Chain" (core idea).** A short stack (say 4 slots) under the GEN panel or in the Inspector, each slot = `WHEN` + `DO` + `WHERE`:
  - `WHEN` (cycle gate): Always / Every N (+offset) / Last of N / Mod a>=b (whenmod) / Chunk N / Random p per cycle (someCyclesBy, seeded) / Recurrence mask (Q8) / Fill on / Fill off / Not first.
  - `DO` (transform): any of Q4's list (rev, palindrome, rotate k, iter, ply, linger, trunc, brak, shuffle, scramble, degrade p, off/echo, transpose, scale-degree shift, invert, fast/slow).
  - `WHERE` (scope): whole Act / within arc (first half, last quarter: Tidal `within`) / lanes (drum lane mask) / pitch range (Tidal `fix`/`fixRange`, see Q5).
  - Non-destructive: the steps are untouched, the chain is evaluated at play time. A "Bake" button writes the current-cycle result into the steps via `applyVariation` so KEEP/REVERT works.
- **RT-safety design note (inferred):** most cycle-gated transforms are *index remaps* (rev, palindrome, rotate, iter, chunk-of-rev, linger, trunc, bite, shuffle, scramble) and can be computed allocation-free per boundary exactly like `applyTransportMode` already does (stack `int[64]`). Event-adding transforms (ply, off, echo) map onto ratchet or the existing pending-note-off queue. So the chain needs no per-cycle re-render of the Act.
- **whenmod is the best "phrase" primitive**: `whenmod 8 6` = "last 2 bars of every 8". UI: a 1-8 strip of bar toggles is clearer than two numbers — which is exactly Bitwig's Recurrence UI (Q8). Recommend one visual "cycle mask" control (up to 8 or 16 passes) that covers every/every'/whenmod/lastOf/firstOf in one widget.
- **spread as a "Cycle list" parameter**: any transform parameter can be a list cycled per pass (rotate by 0,1,2,3; transpose 0,+5,+7,0). UI: parameter field with "+" to add per-pass values (like Elektron's p-locks but per pass, not per step).
- **chunk as a performance macro**: "apply X to a moving quarter of the bar" sounds like a deliberate variation and is easy to show on a grid (shade the active chunk).
- **timeLoop for Song layer**: "Song loops the first N cells of a longer sequence"; GT's loop region already does this.

### Gaps
- `while` (Tidal: apply a function where a boolean pattern is true) was not on the fetched conditions page; Strudel's `when(binary_pat, f)` covers the same idea.

---

## Q3. Probability and randomness vocabulary, and deterministic (seeded, repeatable) randomness

### Takeaway
Live-coding languages separate **per-event** randomness (`sometimesBy`, `degradeBy`, `?`) from **per-cycle** randomness (`someCyclesBy`, `randcat`, `cycleChoose`), offer **weighted** (`wchoose`, `wrandcat`, `Pwrand`), **no-repeat** (`Pxrand`, Ableton "Other"), **without/with replacement** (`shuffle` vs `scramble`) and **shaped distributions** (Pbrown, Pexprand, Pgauss, perlin). Sonic Pi, Bitwig and (per training knowledge) Tidal make randomness **repeatable**: the "random" result is the same every playback unless you change a seed. Repeatable randomness is the key UX insight: a random variation that repeats every loop sounds composed.

### Cited Findings
- **Tidal sometimesBy p f**: applies f to about p of events (`sometimesBy 0.93 (# speed 2)`); presets always 100%, almostAlways 90%, often 75%, sometimes 50%, rarely 25%, almostNever 10%, never 0% — [Tidal randomness](https://tidalcycles.org/docs/reference/randomness). Strudel uses the same names and values — [Strudel random modifiers](https://strudel.cc/learn/random-modifiers/).
- **degrade / degradeBy amt / unDegradeBy amt**: remove 50% / amt of events at random; unDegradeBy keeps the given proportion — [Tidal alteration](https://tidalcycles.org/docs/reference/alteration). Strudel `undegradeBy` keeps exactly the events degradeBy would remove ("and vice versa"), demonstrated by splitting one hat pattern into two complementary layers: `s("hh*10").layer(x => x.degradeBy(0.2).pan(0), x => x.undegradeBy(0.8).pan(1))` — [Strudel random modifiers](https://strudel.cc/learn/random-modifiers/).
- **rand / irand n / perlin**: continuous pseudo-random float 0..1, integers 0..n-1, and 1D smooth noise that moves to a new value each cycle — [Tidal randomness](https://tidalcycles.org/docs/reference/randomness).
- **choose / cycleChoose / wchoose / chooseBy / wchooseBy**: random pick from a list (continuous), once per cycle, weighted (weights need not sum to 1 since Tidal 1.0.0), or picked by a 0..1 pattern instead of randomness (`chooseBy "0 0.25 0.5" ["a","b","c","d"]` = `"a b c"`) — [Tidal randomness](https://tidalcycles.org/docs/reference/randomness).
- **markovPat**: generates a pattern from a Markov transition matrix — [Tidal randomness](https://tidalcycles.org/docs/reference/randomness).
- **randcat / wrandcat**: like `cat` but chooses the next pattern at random (weighted: weights 5,2,2,1 → first ~50%, last ~10%) — [Tidal concatenation](https://tidalcycles.org/docs/reference/concatenation); Strudel states `chooseCycles`/`randcat` picks one element per cycle and `wchooseCycles` weights can be patterns — [Strudel random modifiers](https://strudel.cc/learn/random-modifiers/).
- **shuffle n vs scramble n**: both split the cycle into n parts; shuffle plays a random permutation each cycle ("sampling without replacement", no part repeats), scramble picks parts at random ("with replacement", repeats possible) — [Tidal alteration](https://tidalcycles.org/docs/reference/alteration).
- **ribbon start len (rib)**: loops a section of the pattern starting at an offset for a number of cycles — [Tidal alteration](https://tidalcycles.org/docs/reference/alteration). Strudel's docs show it on a random pattern as a "beat generator": `s("bd").segment(16).degradeBy(.5).ribbon(16,1)` — [Strudel random modifiers](https://strudel.cc/learn/random-modifiers/) (behaviour not explained on that page).
- **SuperCollider list randomness**: `Prand` (random pick), `Pxrand` ("never repeats an item in immediate succession"), `Pshuf` (shuffles once and reuses that order `repeats` times), `Pwrand` (weighted) — [SC Pattern Guide 02](https://doc.sccode.org/Tutorials/A-Practical-Guide/PG_02_Basic_Vocabulary.html).
- **SuperCollider distributions**: `Pwhite` uniform, `Pexprand` exponential (favours low), `Pbrown` arithmetic Brownian motion (random step ±step within lo..hi), `Pgbrown` geometric Brownian, `Pbeta`, `Pcauchy`, `Pgauss`, `Phprand`/`Plprand`/`Pmeanrand` (max / min / mean of two uniforms, i.e. skew high / low / centre), `Ppoisson`, `Pprob` (arbitrary table) — [SC Pattern Guide 02](https://doc.sccode.org/Tutorials/A-Practical-Guide/PG_02_Basic_Vocabulary.html).
- **Sonic Pi determinism**: "random is not truly random... it's pseudo-random", the next run "will produce exactly the same sequence of random values and sound exactly the same"; `use_random_seed` picks a different starting point; "The default seed happens to be 0"; also `one_in n` and `dice n` — [Sonic Pi tutorial ch. 4](https://sonic-pi.net/tutorial-04.html).
- **Bitwig Chance**: randomness governed by the clip's Seed parameter; at the start of each clip cycle the event shows whether it will play (full outline = will play), probability shown as die faces with 1-5 dots — [Bitwig Operators](https://www.bitwig.com/userguide/latest/operators/).
- **Mercury / total-serialism stochastic set**: `random`, `coin` (0/1), `clave` (random clave-style binary beats), `DeepMarkov` (n-order Markov chain trained from a pattern, `chain(n)` to generate), plus `drunk`, `urn` (Max-inspired), `dice`, `shuffle`, `twelveTone` — [total-serialism README](https://raw.githubusercontent.com/tmhglnd/total-serialism/master/README.md).

### Inferences
- **Per-Act Seed + "Lock random" (strongest single idea in this section).** GT currently rolls probability fresh every pass from `Sequencer::random`. Add: per-Act seed; mode "Fresh / Locked / Locked for N passes". Locked = the roll for (seed, step, pass mod N) is a hash, so a 50% hat pattern is a *fixed* random pattern that repeats every N passes (Tidal ribbon / Sonic Pi seed / Bitwig clip Seed). UI: a die icon next to the Act with a seed number, a "Re-roll" button (new seed), and "Loop 1/2/4/8" for N. Implementation inferred: replace `random.nextFloat()` at trig time with `hash(seed, actIdx, laneBit, step, passMod) → [0,1)`; allocation-free, deterministic, and makes MIDI export able to bake probability faithfully (export currently skips probability: "trigs/probability/LFO not baked").
- **Preview what will play (Bitwig)**: once randomness is hash-based, the grid can show which notes WILL fire this pass (outline vs filled). Very cheap once Locked mode exists.
- **Complementary layers (undegradeBy)**: with hash-based rolls, "Split by chance" = take one lane and route the notes that fail the roll to another lane/pitch → instant call-and-response hats. UI: lane menu "Split: complementary chance to lane X".
- **Per-cycle vs per-event chance**: GT's probability is per event. Add a per-*step-group* or per-Act "Cycle chance" (someCyclesBy) as a transform-chain WHEN option rather than a step property.
- **Distributions for every random knob**: Humanize, Mutate, LFO S&H and random transport could expose a "Shape" (Uniform / Low-biased Pexprand / High-biased Phprand / Centre Pmeanrand / Gaussian / Brownian walk). Pbrown in particular is the right model for velocity drift ("drunk" velocity across steps).
- **No-repeat random (Pxrand)**: for Random transport and per-step random choice, "no immediate repeat" sounds much less like a glitch. A checkbox.
- **Shuffle (without replacement) vs Scramble (with replacement)** as two distinct transport modes. GT's Random transport is a partial Fisher-Yates (i.e. shuffle-like); scramble is a separate mode where steps can repeat.
- **Markov from existing material**: train a 1st/2nd-order Markov chain on the current Act's pitch sequence (DeepMarkov) and generate a new Act "in the style of" it. Fits GEN as a role "Markov from Act X". Tidal markovPat is the drum-pattern analogue (transition matrix between step states).

### Gaps
- Tidal's determinism was not stated on any fetched Tidal page. Training knowledge (unverified this session): Tidal's `rand` is a pure function of cycle position (xorshift of the time value), so a degraded pattern plays identically every time that cycle is reached, varying from cycle to cycle; `?` without a number uses an incrementing seed per occurrence so two `?` in one pattern are independent; `ribbon` freezes a window of that deterministic randomness into a loop. Verify in Tidal source (`Sound.Tidal.UI`, `timeToRand`) before relying on it.
- Strudel's `seed` behaviour and whether `ribbon` is documented elsewhere in Strudel were not found.

---

## Q4. Structural/time transformations (rev, iter, palindrome, rot, ply, linger, brak, off, echo, bite, inside, swing...)

### Takeaway
These are the "verbs" a transform chain would offer. Most are index remaps or event copies, each with a precise cycle-level meaning. The most grid-friendly and musically effective: **iter, palindrome, rot (rotate values, keep rhythm), linger (beat repeat), ply, brak, off (offset copy), echo/echoWith, bite (reorder slices by index pattern), inside (apply per half/quarter), swingBy, press, rolled (strum), trunc, stripe**.

### Cited Findings
Time page = [Tidal time](https://tidalcycles.org/docs/reference/time); alteration = [Tidal alteration](https://tidalcycles.org/docs/reference/alteration); concatenation = [Tidal concatenation](https://tidalcycles.org/docs/reference/concatenation).
- **fast n / slow n / hurry n**: repeat more/less often per cycle; hurry also multiplies sample speed. Factors can be patterned: `fast "2 4"` — time page.
- **fastGap n**: speeds up but compresses into the start of the cycle, leaving a gap — time page.
- **slowSqueeze / fastSqueeze**: each value of the time pattern sets a speed for its own slot: `slowSqueeze "2 4 8 16" $ s "bd*8"` = `s "bd*4 bd*2 bd bd/2"` (a written-out ritardando) — time page.
- **compress (a,b)**: squeeze a cycle into an arc: `compress (1/4, 3/4) $ s "[bd sn]!"` = `"~ [bd sn]! ~"`. **zoom (a,b)**: play only an arc stretched to a cycle: `zoom (0.25, 0.75)` — time page.
- **rotL / rotR t**: shift in time by t cycles — time page.
- **rot n**: shifts *values* to neighbouring positions while keeping the rhythmic structure: `rot 1 "a ~ b c"` = `"b ~ c a"` — alteration page.
- **rev**: reverses each cycle separately — time page. **palindrome**: reverses every other cycle; equivalent to `every 2 rev` — alteration page.
- **iter n** (Tidal iter not on fetched page; see Gaps).
- **ply n**: repeats each event n times inside its own slot; `ply "2 3"` varies per event. **plyWith n f**: applies f to each repeat (`plyWith "2 3" (# speed "1.2")`) — alteration page.
- **stutter n t**: repeats each event n times spaced t cycles apart (`double`, `triple`, `quad` shorthands) — alteration page.
- **linger t**: repeats the first fraction t of each cycle to fill the cycle (beat-repeat). **trunc t**: plays only the first fraction t, rest silent — alteration page.
- **brak**: on alternate cycles squashes the pattern into half a cycle offset by a quarter cycle (breakbeat feel) — concatenation page.
- **bite n ipat**: slices each cycle into n pieces and plays them in the order given by an index pattern (`bite 4 "0 2 1 3"`) — alteration page.
- **inside n f**: slow by n, apply f, speed back up: `inside 2 rev "0 1 2 3 4 5 6 7"` = `"3 2 1 0 7 6 5 4"` (reverse each half). **outside** is the inverse (apply f across n cycles) — time page.
- **off t f**: layers a transformed copy shifted by t over the original: `off 0.125 (# crush 2)` (in melodic use the classic is `off 0.25 (|+ n 12)`) — time page.
- **press / pressBy x**: delays each event by a fraction of its own slot (`a` → `[~ a]`), patternable `pressBy "<0 0.5>"` — time page.
- **echo count time feedback / echoWith n t f**: delayed repeats with decaying gain, or with f applied cumulatively per repeat (`echoWith 3 (1/3) (|+ n 7)` style); negative time reverses; `stut`/`stutWith` deprecated — time page.
- **swingBy x n**: splits each cycle into n slices and delays the second half of each slice by x; `swing` = `swingBy (1/3)` — time page.
- **ghost / ghostWith**: adds quieter copies after each event (ghost notes) — time page.
- **rolled / rolledBy t**: plays chord notes low-to-high in quick succession instead of together; `rolled` = `rolledBy (1/4)` — time page.
- **spin n**: n copies offset by 1/n cycle each. **weave**: applies a control pattern to several patterns with successive offsets so it "chases" between them — time page.
- **jux f**: applies f to the right channel only (stereo canon `jux rev`) — time page.
- **stretch**: removes silence at the start/end of a cycle (zooms to content) — time page.
- **stripe n**: repeats the pattern over n cycles at random speeds keeping total duration; **slowstripe** keeps every nth stripe on a cycle boundary — alteration page.
- **snowball depth combine f**: repeatedly applies f and combines with the previous result (a feedback delay of transformations). **soak depth f**: applies f cumulatively, one more time each cycle, for up to depth cycles then restarts (`soak 12 (fast 1.2)`) — alteration page.
- **range / rangex / quantise**: map 0..1 to lo..hi (linear or exponential), round to 1/n — alteration page.
- **run n / scan n**: `run 4` = 0 1 2 3; `scan` starts at 1 element and grows by one per cycle up to n — concatenation page.
- **wedge t p1 p2**: squashes two patterns into one cycle, first taking fraction t — concatenation page.
- **permstep**: steps through permutations of a list controlled by a pattern — alteration page.
- **Strudel reset / restart**: reset the pattern to cycle start on each onset of a trigger pattern; `restart` restarts from cycle 0: `s("[<bd lt> sd]*2, hh*8").reset("<x@3 x(5,8)>")` — [Strudel conditional modifiers](https://strudel.cc/learn/conditional-modifiers/).
- **Strudel arp("0 [0,2] 1 [0,2]")**: index pattern selects notes out of stacked chords — [Strudel conditional modifiers](https://strudel.cc/learn/conditional-modifiers/).
- **Sonic Pi ring chains** (immutable, chainable): `.reverse`, `.sort`, `.shuffle`, `.pick(n)`, `.take(n)`, `.drop(n)`, `.butlast`, `.drop_last(n)`, `.take_last(n)`, `.stretch(n)` (each element n times), `.repeat(n)` (whole ring), `.mirror` (ring + reversed copy), `.reflect` (mirror without duplicating the middle value), `.scale(n)` (multiply), `.invert_around(:e3)` (reflect notes around a pitch); chains stack: `(ring 10,20,30,40,50).shuffle.drop(1).take(3)`. Constructors: `ring`, `range`, `bools`, `knit` (repeated values), `spread` (Euclidean bools) — [Sonic Pi tutorial ch. 8](https://sonic-pi.net/tutorial-08.html).

### Inferences
Transform verbs for GT, ranked by value/cost (inferred):
1. **linger 1/2, 1/4, 1/8 as a momentary performance button ("Repeat")** — beat repeat on MIDI; index remap `step % (len*t)`. Hold-to-engage like the existing Fill button. Also as a transform-chain verb.
2. **rot (rotate pitches, keep rhythm)** — distinct from GT's existing Rotate (which moves notes in time). "Rotate pitches" on a Mono/Arp line gives new melodies on the same groove. Great as a per-pass `spread` value (rot 0,1,2,3).
3. **iter n** — start the Act 1/n later each pass (training knowledge, see Gaps). Index remap `(step + pass*len/n) % len`.
4. **palindrome** — trivial (every 2 rev), but GT's Reverse transport is permanent; palindrome is "Ping-pong per pass".
5. **brak** — one-button breakbeat variation, cycle-gated.
6. **off t +transpose (Canon/Echo layer)** — per-Act "Echo": N delayed copies with time offset (in steps or fractions), transpose (semitones or scale degrees), velocity decay, optional per-copy transform (echoWith). Instant harmonised canons and dub echoes in MIDI. Pending-note queue already exists.
7. **ply / plyWith** — ratchet with per-repeat transpose/velocity ramp; GT's ratchet already exists, so add "ratchet pitch step" and "velocity ramp" (also Bitwig Repeat Velocity End, Q8).
8. **bite** — "Slice order" strip: the Act is cut into 4 or 8 slices; a small row of slice numbers sets the play order (`0 2 1 3`). Very visual on a grid. Close to the Octatrack/"slice sequencing" idea.
9. **inside 2 rev / inside 4 rotate** — scope modifier "per half / per quarter" on any transform; one dropdown.
10. **soak/accumulate ("Drift")** — each pass applies the transform once more (rotate +1 per pass, transpose +1 scale degree per pass, up to depth N, then reset). Makes slowly evolving lines from 1 control. Sonic Pi `.mirror/.reflect` are the arc shapes for this (go up N then back down).
11. **scan (grow)** — "Build-up": pass 1 plays only step 1..k, each pass reveals more steps until full. A neat intro/build generator; pairs with Song cells.
12. **stripe / slowSqueeze** — random or ramped tempo per pass (rubato, ritardando into a Block boundary); MIDI-only, needs per-Act rate modulation. Lower priority.
13. **rolled** — "Strum" for Poly chords (up/down, amount in fractions of a step); exists in many DAWs, cheap.
14. **swingBy x n** — GT has swing per Act/lane; `n` (swing at 8ths vs 16ths vs per bar) could be exposed as "swing grid".
15. **reset/restart on a trigger pattern** — "Retrigger Act on Euclid/lane hits": GT already re-anchors Acts mid-play (`actAnchorPpq`), so a per-Act "restart lane" (e.g. restart the melody every kick on lane 36) is a natural, unusual feature.
16. **arp index pattern** — custom arp: a tiny 8-step index row (0, [0,2], 1, ...) as an Arp pattern "Custom".

### Gaps
- `iter`, `iter'`, `segment`, `discretise`, `nudge`, `chop`, `striate`, `superimpose`, `layer`, `euclidOff`, `euclidLegato`, `ncat`, `fit`, `toScale` were not on the fetched Tidal pages (several are sample-oriented: chop/striate slice audio and do not translate to MIDI directly). Training knowledge (unverified): `iter 4 "a b c d"` plays `a b c d`, then `b c d a`, then `c d a b`...; `iter'` goes the other way; `superimpose f p` = `stack [p, f p]`; `layer [f,g]` = stack of each function applied; `euclidOff k n rot`; `fit step list ipat` steps through a list by index with an offset per cycle; `segment n` samples a continuous pattern into n discrete events per cycle.

---

## Q5. Selection, masking and combination of patterns ("patterns of patterns")

### Takeaway
Live coders build arrangements by letting one pattern **select** or **gate** others: `struct`/`mask` (boolean structure), `sew`/`stitch`/`euclidFull` (switch between two patterns by a boolean), `squeeze`/`inhabit`/`pick`/`select`/`pickF` (index pattern picks a pattern or a function), `cat`/`timeCat`/`append`/`wedge` (sequence patterns), `fix`/`contrast` (transform only matching notes). This maps directly onto GT's Act > Block > Song hierarchy, plus a few new combinators.

### Cited Findings
From [Tidal conditions](https://tidalcycles.org/docs/reference/conditions) unless noted.
- **struct boolpat**: imposes a t/f rhythm on a pattern: `struct ("t f t*2 f") $ sound "cp"`; combined with `every 3 inv` the structure inverts every third cycle.
- **mask boolpat**: keeps only events inside true steps: `mask "t t t ~ t t ~ t"`.
- **sew boolpat a b**: switches between two patterns; structure comes from the sources: `sound (sew "t f" "bd*8" "cp*8")`. **stitch boolpat a b**: same, but structure comes from the boolean pattern: `stitch "t(7,16)" 127 0`.
- **euclidFull k n a b**: one pattern on the Euclid onsets, the other on the rests; **euclidInv k n**: plays only the rests (off-beats) of euclid.
- **fix f ctrlpat / unfix**: apply f only to events matching (or not matching) a control pattern: `fix (ply 2) (s "hh")` → only hats get doubled. **contrast f g match**: if/else on matching events (`contrast (|+ n 12) (|- n 12) (n "c")`). **fixRange**: apply to events whose values fall in a range.
- **select fpat [pats] / selectF / pickF / squeeze / inhabit**: choose between patterns (or functions) by a 0..1 or integer pattern; `inhabit` names patterns and calls them from a string pattern.
- **Strudel pick vs inhabit/squeeze**: `pick` keeps the structure of the chosen patterns (`"<0 1 2!2 3>".pick([...])`), `inhabit`/`squeeze` compress the chosen pattern's cycle into the selecting event's duration; `pickmod` wraps indices; `pickF("<0 1 2>", [rev, jux(rev), fast(2)])` cycles *functions*; `pickRestart`/`pickReset` restart the chosen pattern when its index triggers — [Strudel conditional modifiers](https://strudel.cc/learn/conditional-modifiers/).
- **cat / fastcat / timeCat / append / fastAppend / wedge**: sequence patterns one per cycle, squashed into one cycle, weighted share of the cycle (`timeCat [(1, ...), (1, ...), (1, ...)]`), alternate two patterns per cycle, etc. — [Tidal concatenation](https://tidalcycles.org/docs/reference/concatenation).
- **substruct boolpat p**: replaces each true event with the whole pattern compressed to fit (fractal nesting) — [Tidal conditions](https://tidalcycles.org/docs/reference/conditions).
- **SuperCollider Pchain**: chains Pbind-style patterns so all their key/value pairs merge into one event (e.g. one pattern supplies rhythm, another pitch, another velocity); **Pset/Padd/Pmul** override, add to or multiply a key — [SC Pattern Guide 06c](https://doc.sccode.org/Tutorials/A-Practical-Guide/PG_06c_Composition_of_Patterns.html).

### Inferences
- **Splice (sew/euclidFull) as a Block-cell or Act combinator**: "Act C plays A on mask hits and B elsewhere", mask = Euclid(k,n) or a drawn 16-bit row. With a cycle-gated mask (every 4 invert) you get structured call/response from two existing Acts. UI: Block cell right-click > "Splice with Act… using mask…".
- **Separated parameter streams (Pchain / struct)**: let an Act take its *rhythm* from one Act and its *pitches* from another (and velocity from a third). The pitch Act advances only on hits of the rhythm Act (Turing-Machine-style "rhythm/pitch decoupling", a classic modular trick). UI: per-Act "Rhythm source: self / Act X" and "Pitch source: self / Act Y". Since GT stores both in the same GridStep, this is a play-time read redirect.
- **Polymeter of parameters** follows naturally: pitch Act length 5 against rhythm Act length 8 = Cirklon/Kria-style independent parameter loops. GT already has per-lane lengths for drums; this extends it to melodic parameters (pitch/velocity/gate loops of different lengths).
- **Scoped transforms (fix/contrast/fixRange)**: transform chain `WHERE` = "only notes on lane 42" / "only pitches above C4" / "only velocity > 100". Cheap filter.
- **Function sequencing (pickF / spreadf)**: a Block or Song cell could choose a *transform* rather than an Act ("cell 3 = Act A with rev", "cell 4 = Act A with brak"). This is how live coders make an 8-bar phrase from one loop. UI: Block cell gets an optional transform badge.
- **inhabit / squeeze = "Act inside a step"**: a "Meta Act" whose steps each trigger a whole other Act squeezed into that step's duration (or for N steps). This is the fractal/nesting idea (substruct). Probably too deep for v1, but Block cells with explicit lengths already approximate it.
- **pickRestart semantics**: when a Block/Song cell switches Act, choose Restart (from step 0, GT's current re-anchor behaviour) vs Continue (keep position, Ableton Legato, Q8) vs Reset-to-bar. Expose as a per-cell option.

### Gaps
- None material; Tidal `fix` appears twice on the docs page with differing signatures (noted by the fetch), so treat the exact type as unsettled.

---

## Q6. SuperCollider Patterns: interlacing, sliding, walking and finite-state machines

### Takeaway
SC contributes four ideas Tidal lacks in a clean form: **Place/Ppatlace (interlacing)**, **Pslide (overlapping sliding windows)**, **Pwalk/Pbrown (random walks)**, and **Pfsm (finite-state machine over pattern fragments)**. Pfsm is the best model for a "probabilistic arrangement graph" of Acts.

### Cited Findings
- **Pseq / Pser**: play a list `repeats` times vs output exactly `repeats` items — [SC Pattern Guide 02](https://doc.sccode.org/Tutorials/A-Practical-Guide/PG_02_Basic_Vocabulary.html).
- **Pslide(list, repeats, len, step, start, wrapAtEnd)**: plays overlapping segments; `len` = segment length, `step` = offset between segment starts; wraps by default. E.g. len 3, step 1 over 1..8 → 1 2 3, 2 3 4, 3 4 5, ... — [SC Pattern Guide 02](https://doc.sccode.org/Tutorials/A-Practical-Guide/PG_02_Basic_Vocabulary.html).
- **Place(list, repeats, offset)**: "Take one from each item in the main array item in succession": `Place([0, [1, 2], [3, 4, 5]], 3)` → `[0, 1, 3, 0, 2, 4, 0, 1, 5]` (each sub-array is a column advancing one element per visit) — [SC Pattern Guide 02](https://doc.sccode.org/Tutorials/A-Practical-Guide/PG_02_Basic_Vocabulary.html).
- **Ppatlace(list, repeats, offset)**: "Take one value from each sub-pattern in order" (interlaces two Pseries into a Hanon-style exercise) — [SC Pattern Guide 02](https://doc.sccode.org/Tutorials/A-Practical-Guide/PG_02_Basic_Vocabulary.html).
- **Ptuple(list, repeats)**: one value from each item, returned together as an array (builds chords from three sub-patterns) — [SC Pattern Guide 02](https://doc.sccode.org/Tutorials/A-Practical-Guide/PG_02_Basic_Vocabulary.html).
- **Pwalk(list, stepPattern, directionPattern, startPos)**: random walk over a list (details deferred to its help file) — [SC Pattern Guide 02](https://doc.sccode.org/Tutorials/A-Practical-Guide/PG_02_Basic_Vocabulary.html).
- **Pseries / Pgeom**: arithmetic and geometric series — [SC Pattern Guide 02](https://doc.sccode.org/Tutorials/A-Practical-Guide/PG_02_Basic_Vocabulary.html).
- **Pfunc / Pfuncn / Prout**: values from a function / exactly n values / a routine's yields — [SC Pattern Guide 02](https://doc.sccode.org/Tutorials/A-Practical-Guide/PG_02_Basic_Vocabulary.html).
- **Pfsm**: argument is `[ [entry states], item, [next states], item, [next states], ..., end item, nil ]`. The initial state is chosen at random from the entry states; each step outputs the state's item (a value or a whole pattern) and picks the next state at random from that state's next-state list; repeating an index in the list makes it more likely; choosing the end state ends the stream. Example: `Pfsm([ #[0, 1], 67, #[0, 0, 3], 72, #[2], 73, #[0, 2], Pseq([74, 75, 76, 77]), #[2, 3, 3], nil, nil ], inf)` — [SC Pfsm help](https://doc.sccode.org/Classes/Pfsm.html).

### Inferences
- **Act graph / "Pfsm Block mode" (strong idea).** A Block (or Song) mode where each Act has a weighted list of possible next Acts (e.g. A → A,A,B; B → C; C → A,D; D → end/loop). Weighting by repetition, exactly as Pfsm. UI: in the Block strip, a "Graph" mode showing Act letters with arrows; click an Act, then click targets to add arrows (click again to add weight). Combined with GT's Fill/First conditions this becomes a full generative arranger. Ableton Follow Actions (Q8) are a restricted version (only relative/jump targets, 2 actions); Pfsm generalises it.
- **Slide transport mode (Pslide)**: new Act transport mode "Slide len/step": plays steps 1-4, 2-5, 3-6... Grid shows a moving window. Index remap, allocation-free.
- **Walk transport mode (Pwalk/Pbrown)**: playhead moves ±1 (or ±k) randomly with optional direction bias, staying within the Act; GT already has RandomWalk as an *arp* pattern, so promoting it to an Act transport mode reuses code.
- **Interlace (Place) for per-step alternates**: Place's column semantics = Tidal `<>` per step with different-length alternate lists per step (step 2 cycles 2 values, step 3 cycles 3 values → long, non-repeating combined cycle of LCM length). This argues for letting each step's Alt count differ (Q1), which gives polymetric *content* inside a single Act.
- **Interlace two Acts (Ppatlace)**: "Zip" combinator: play step i of A, then step i of B, alternating (A1 B1 A2 B2...) at double rate or across passes.
- **Ptuple = Chord from lanes**: three Mono Acts read in parallel form a Poly voice set; GT's chord track/Poly already covers it.

### Gaps
- Pdfsm, Pswitch/Pswitch1, Pindex, Pn, Pstutter/Pdup, Pfin, Plazy, Pkey's own semantics were not on the fetched pages. Training knowledge (unverified): `Pswitch1(list, which)` returns one value from the pattern selected by `which` each time (fine-grained switching; `Pswitch` plays the whole selected pattern); `Pdfsm` is a deterministic FSM where transitions are keyed by input symbols from another stream; `Pdup/Pstutter(n, pat)` repeats each value n times; `Pn(pat, n)` repeats a pattern n times; `Pkey(\key)` reads another key from the same event (e.g. velocity derived from pitch).

---

## Q7. ORCA, Mercury/total-serialism, hex/binary rhythm notation — algorithmic sources a grid can host

### Takeaway
ORCA proves that a *spatial grid of operators* can itself be the sequencer (clocks, delays, Euclid, random, comparisons, read/write offsets, bangs). Mercury/total-serialism and Tidal supply rhythm *generators from numbers/text* (hex beats, binary, ascii, necklace intervals, L-systems, cellular automata, Markov, Infinity series). These are cheap "rhythm entry" and "evolution" tools for GT.

### Cited Findings
- **ORCA operators** (uppercase operate every frame, lowercase only when banged): A add, B subtract, C clock (frame mod rate/mod), D delay (bangs on frame modulo rate/mod), E/N/S/W move or bang, F if (bangs when inputs equal), G generator (writes operands at offset), H halt, I increment (step, mod), J/Y jumper (copy north/west operand), K konkat (reads multiple variables), L less (min), M multiply, O read at offset, P push (writes eastward operand by key), Q query (reads several operands at offset), R random (min, max), T track (reads eastward operand at key, i.e. a step sequencer row), U uclid (bangs a Euclidean rhythm step/max), V variable, X write at offset, Z lerp toward a target; specials `*` bang neighbours, `#` comment, `:` MIDI note (channel, octave, note, velocity 0..g, length in frames), `%` mono MIDI note (new note stops previous), `!` CC, `?` pitch bend, `;` UDP, `=` OSC, `$` self command — [ORCA README](https://raw.githubusercontent.com/hundredrabbits/Orca/main/README.md).
- **Tidal binary / binaryN / ascii / necklace**: `struct (binary 2946)` = 8-bit boolean rhythm from an integer; `binaryN 12 2946` with explicit bit count; `struct (ascii "x y")` = the binary of the characters as rhythm (`"<x y>"` alternates per cycle); `necklace 12 [4,2]` = rhythm from inter-onset intervals = `"t f f f t f t f f f t f"` — [Tidal conditions](https://tidalcycles.org/docs/reference/conditions).
- **Tidal step / step' / lindenmayer**: `step "sn" "x x 12 "` maps x to a sound and digits to variants; `lindenmayer n rules axiom` generates an L-system string for use with `step'` — [Tidal alteration](https://tidalcycles.org/docs/reference/alteration).
- **Hex beats (Steven Yi, csound-live-code)**: each hex digit = one beat of four 16ths, bits weighted 8-4-2-1 with the leftmost bit first: `8` = 1000 (quarter note), `a` = 1010 (two eighths), `f` = 1111; multi-digit strings index continuously (`"0004"` hits at tick 13); `hexbeat(str, tick)` returns 1/0 for the current tick; multiplying by a value gates pitch/amplitude — [csound-live-code hexadecimal_beats.md](https://github.com/kunstmusik/csound-live-code/blob/master/doc/hexadecimal_beats.md). Mercury's hexBeat generator credits a workshop by Steven Yi — [Mercury search result / docs](https://tmhglnd.github.io/mercury/docs).
- **total-serialism (Mercury's method library)**: Generative `spread(count, lo, hi)`, `binary(358)`, `space` (onset spacing → rhythm); Algorithmic `euclid`, `lsystem`, `Automaton` (1D elementary cellular automaton with a decimal rule number, `next()` per generation, seedable with `coin`), `fibonacci`, `infinitySeries` (Per Nørgård); Stochastic `random`, `coin`, `clave`, `DeepMarkov`, `drunk`, `urn`, `dice`, `shuffle`, `twelveTone`; Transform `clone`, `lookup`, `duplicate`, plus reverse/palindrome/invert/interleave; `stretch` and `expand` inspired by Laurie Spiegel (stretch inserts smooth ramps between values); Translate `chordsFromNumerals`, `toScale`, Scala tunings — [total-serialism README](https://raw.githubusercontent.com/tmhglnd/total-serialism/master/README.md).
- Mercury describes `urn`, `spread` and `spreadInclusive` as inspired by Max/MSP objects — [Mercury docs via search](https://tmhglnd.github.io/mercury/docs).

### Inferences
- **Hex / binary / text rhythm entry**: lane menu "Type rhythm…" accepting hex (`8a2f` → 16 steps), binary (`1010 0110`), a number (`2946` in N bits), text (ascii → rhythm), or intervals (`3 3 2` = tresillo, necklace). Hex is especially good for 16-step drum lanes (4 chars = 1 bar), and it doubles as a compact *display/copy* format ("copy lane as hex" to share grooves). Low cost, high delight.
- **Cellular automaton lane/Act evolution ("Life" GEN role)**: a lane's 16 steps are the CA cells; every pass (or every N passes) applies rule R (e.g. 30, 90, 110) to produce the next generation. With Locked random seeding (Q3) and KEEP/REVERT, users can scrub generations. UI: GEN role "Automaton" with rule number, "Evolve every N bars", "Reset to seed".
- **L-system melody/rhythm**: GEN role: axiom + 2 rules over symbols mapped to steps/intervals (`A→AB, B→A`). Niche; lower priority than CA.
- **Infinity series / Spiegel stretch/expand**: melodic generators: Nørgård series gives self-similar melodies from 2 seed intervals; Spiegel "expand" inserts ramps between notes (passing tones). Could be GEN "Fill in passing tones" tool.
- **ORCA-inspired "Operator cells" (speculative, inferred)**: a small modulation layer where some grid cells are operators instead of notes: a `C`-like counter cell selecting transpose, a `U` cell gating a lane, an `R` cell randomising a neighbour, `D` delays, `F` comparisons (play if two counters match). Too esoteric as a main mode, but two ORCA ideas translate well: (1) **moving playheads that bounce** (E/W/N/S movers = multiple playheads moving in different directions/speeds through the same Act, "Fugue Machine" style); (2) **counters as modulation sources** (C/I: a step-count-driven sequencer of sequencer parameters). Mark as stretch goals.
- **urn (Max) = shuffle without replacement over a list until empty, then refill** — same idea as Pshuf/shuffle; good default for "random Act from a pool" in Song cells so all Acts get played before repeats.

### Gaps
- Mercury's own docs pages for `hexBeat`, `drunk`, `lsystem`, `palindrome` etc. were not retrievable (raw GitHub doc paths 404'd); semantics above come from the total-serialism README, which itself leaves many methods undescribed. Mercury's exact `hexBeat` bit order is assumed to match Steven Yi's (credited), not verified.

---

## Q8. DAW and hardware meta-sequencing: Bitwig Operators, Ableton Follow Actions, Elektron, trackers (M8)

### Takeaway
Bitwig Operators add two things GT lacks: **Recurrence** (an arbitrary on/off mask over up to 8 loop passes, strictly more general than Elektron Ratio) and **Occurrence "with/without Prev Key / Prev Chan."** (note-level PRE scoped to pitch or channel), plus **Repeats with curve and velocity ramp**. Ableton Follow Actions supply a compact, proven vocabulary for **what plays next** (Stop / Play Again / Previous / Next / First / Last / Any / Other / Jump, with A/B chance, linked/unlinked timing, multiplier, scene-level, Legato). Tracker FX (M8) treat randomness/chance/delay/retrigger/jumps as per-row commands.

### Cited Findings
- **Bitwig Chance**: probability per event, default "Always", die-face visual, governed by the clip's Seed; each cycle shows whether the event will play — [Bitwig Operators](https://www.bitwig.com/userguide/latest/operators/).
- **Bitwig Repeats**: Repeat Rate "Off" or whole-number divisions 2..128 of the event (tied to event length) or fractions 1/2..1/128 as beat-time rates; Repeat Curve (negative bunches repeats toward the start, positive toward the end = accelerating/decelerating ratchets); Repeat Velocity End (bipolar target velocity, e.g. 40% note + 50% → ramps toward 70%) and Repeat Velocity Curve; "Slice At Repeats" turns repeats into separate events — [Bitwig Operators](https://www.bitwig.com/userguide/latest/operators/).
- **Bitwig Occurrence** conditions: "Always", "on First", "never First", "with Previous", "without Previous", "with Prev Key" / "without Prev Key" (previous note on this key did / didn't play), "with Prev Chan." / "without Prev Chan." (previous note on this channel), "Fill on", "Fill off" — [Bitwig Operators](https://www.bitwig.com/userguide/latest/operators/).
- **Bitwig Recurrence**: length 1 (Off) to 8 loops per cycle; each loop has a toggle step; enabled = the event triggers on that loop; the current loop is underlined; pattern shown as shaded/empty blocks on the event's right edge — [Bitwig Operators](https://www.bitwig.com/userguide/latest/operators/). All modes can be combined and individually bypassed; expanding a clip "sequences out" the results — [Bitwig Operators search summary](https://www.bitwig.com/userguide/latest/operators/).
- **Ableton Follow Actions (Live 12 manual)**: No Action (blocks other actions even at 100%), Stop, Play Again, Previous, Next (wraps to first), First, Last, Any, Other (like Any but never the same clip twice in a row if others exist), Jump (to a chosen clip slot or scene). Two actions A and B, each with a Chance percentage. Follow Action Time in bars-beats-sixteenths (default 1 bar). Linked (default): fires at the clip end or after the Follow Action Multiplier's number of loops; Unlinked: fires after Follow Action Time. Scene Follow Actions use the same controls (no Linked option) and take precedence once triggered. "Enable Follow Actions Globally" toggle. Follow Actions bypass global quantisation but not clip quantisation — [Ableton Live 12 manual: Launching Clips](https://www.ableton.com/en/manual/launching-clips/).
- **Ableton Legato mode**: a launched clip "takes over the play position from whatever clip was played in that track before" — [Ableton manual](https://www.ableton.com/en/manual/launching-clips/).
- **Ableton launch modes**: Trigger, Gate (plays while held), Toggle, Repeat (retriggers at the quantisation rate while held) — [Ableton manual](https://www.ableton.com/en/manual/launching-clips/).
- **M8 (tracker) commands**: HOP in a phrase jumps to a row in the next phrase; in a table, the second digit is the target row and a non-zero first digit means "jump that many times" (short finite loops); THO jumps all table playheads; CHA makes a row or a table/FX command probabilistic; REP repeats the previous row's value for N repeats; RET retriggers (used for per-note envelope retrigger in arps); TIC sets table tick rate (00 = one step per triggered note) — [The M8 Companion: Working with tables](https://cs.uwaterloo.ca/~plragde/flane/TM8C/Working_with_tables.html). The M8 sequencer command set includes CHA, DEL, GRV, HOP, KIL, RET, REP, RND, RNL, TBL, NXT — [m8-file-parser fx.rs](https://docs.rs/m8-file-parser/0.6.1/src/m8_file_parser/fx.rs.html); the Companion lists RND, RNL, SED (random seed) and NTH as not yet documented — [M8 Companion via search](https://cs.uwaterloo.ca/~plragde/flane/TM8C/To_be_completed.html).

### Inferences
- **Recurrence mask condition** (top recommendation): new `TrigConditionType::Recurrence` with `len 1..8` and an 8-bit mask; plays when `bit[(passCount) % len]`. Covers every Ratio N:M, every/every', whenmod and lastOf/firstOf in one visual widget (a row of 8 tiny toggles on the condition strip and in the Inspector). Fits the existing per-lane counters (`lanePlayCount`). Serialise as int + mask. Also usable on Block/Song cells (they already share `addTrigConditionItems`).
- **Prev Key / Prev Lane variants of PRE**: GT's PRE is "previous condition result"; Bitwig scopes to "previous note on this key" — useful in Poly/Drum (an open hat only if the last hat on this lane played). GT already tracks per-lane `lanePrevFired`, so "PRE (lane)" vs "PRE (step)" is a scope option.
- **Ratchet curve + velocity ramp (Bitwig Repeats)**: add "Ratchet shape" (accelerando/ritardando curve, −100..+100%) and "Ratchet velocity end" per step. Curved ratchets are an instantly recognisable trap/IDM sound. GT spaces ratchet sub-fires by a musical step already; a curve is just a different offset formula.
- **Follow actions for Block/Song cells**: GT Song cells already have trig conditions + carry-forward; add per-cell "Next: Next / Prev / First / Last / Any / Other / Jump→cell / Play again", with A/B + chance and "after N passes" (Multiplier). This turns the Song into a generative arranger without the full Pfsm graph (Q6) — they could share one engine: Follow Actions = Pfsm with a fixed menu of targets.
- **Legato vs Retrigger on Act switch**: GT re-anchors Acts at switch boundaries; add an option (per Song/Block cell or global) "Legato: continue position" (Ableton) vs "Restart". Strudel's pickRestart/pickReset (Q5) is the same distinction.
- **Gate / Repeat launch modes for performance**: the on-screen Pads / Launchpad ACTS view could launch Acts in Gate mode (hold to play variation, release to return = "momentary Act") and Repeat mode (stutter the Act start at quantise rate). This is the natural home for live-coder-style "drop in a variation for one bar".
- **Tracker-style per-step FX column (M8/Renoise idea)**: an optional per-step "FX" slot (one command + value) with a small vocabulary: CHA (chance for this step's FX), HOP (jump playhead to step k, optionally only N times = finite inner loops), RND (randomise this step's pitch/velocity within a range), DEL (delay by ticks = nudge), RET (retrigger = ratchet), KIL (cut after ticks = gate). GT already has most as dedicated fields; the genuinely new ones are **HOP with a count** (finite loops inside an Act: "play steps 1-4 three times then continue" = intra-pattern repeats) and **RND within range** per step.

### Gaps
- Exact M8 semantics for CHA's xy parameter, DEL, KIL, RND, RNL, NXT, NTH and SED could not be verified: the official M8 manual PDF is not text-extractable here and community docs mark several as undocumented. Training knowledge (unverified): DEL = delay note trigger by ticks, KIL = cut note after ticks, RND = randomise the previous command's value, RNL = randomise within a limited range, SED = set random seed, CHA = chance that the row/command executes.
- Five12 Vector and Cirklon "P3" patterns were not researched (no fetch budget). Training knowledge (unverified): Cirklon P3 = separate per-parameter "pattern 3" lanes with independent lengths, step-jump and probability per lane; Vector has per-track "chance/condition" plus pattern-level "logic" to choose the next pattern. Verify before citing.
- Ableton Live 12's MIDI Generators/Transformations (Seed, Rhythm, Stacks, Shape, Euclidean; Arpeggiate, Connect, Ornament, Recombine, Span, Strum, Time Warp, Velocity Shaper) were not fetched; they are destructive clip tools (comparable to GT GEN), not meta-sequencing.

---

## Q9. Synthesis: a prioritised idea list for Grid Theory (all inferred from the above)

### Takeaway
The highest-value steals are (1) **repeatable seeded randomness with Lock/Re-roll**, (2) a **non-destructive, cycle-gated per-Act Transform Chain**, (3) a **Recurrence-mask condition**, (4) **per-step Alternates** (`<>` / `|`), (5) **Follow Actions / Pfsm graph for Block/Song cells**, and (6) **performance momentary transforms** (Repeat/linger, brak, degrade, palindrome, ply). Each sits on infrastructure GT already has (per-lane counters, `applyTransportMode`-style index remaps, ppq re-anchoring, KEEP/REVERT).

### Cited Findings
- Cycle-gated transformation (`every`, `whenmod`, `chunk`) is the central meta-sequencing primitive in Tidal — [Tidal conditions](https://tidalcycles.org/docs/reference/conditions), [Tidal alteration](https://tidalcycles.org/docs/reference/alteration).
- Repeatable pseudo-randomness is a first-class design goal in Sonic Pi ("sound exactly the same" each run, seedable) — [Sonic Pi ch. 4](https://sonic-pi.net/tutorial-04.html) — and in Bitwig (clip Seed, per-cycle preview) — [Bitwig Operators](https://www.bitwig.com/userguide/latest/operators/).
- Recurrence (per-pass toggles, length ≤ 8) and Occurrence conditions exist as note properties in Bitwig — [Bitwig Operators](https://www.bitwig.com/userguide/latest/operators/).
- Probabilistic "what plays next" is standard in Ableton (Follow Actions A/B with chance, Other = no repeat, Jump, Multiplier) — [Ableton manual](https://www.ableton.com/en/manual/launching-clips/) — and generalised by SC's Pfsm — [SC Pfsm](https://doc.sccode.org/Classes/Pfsm.html).

### Inferences
Prioritised roadmap sketch (effort estimates are my judgement):

| # | Feature | Steals from | Grid UI | Engine fit | Effort |
|---|---|---|---|---|---|
| 1 | **Seed + Lock random (N-pass loop), Re-roll, will-play preview** | Sonic Pi seed, Tidal ribbon, Bitwig Seed | die icon + seed per Act, Loop 1/2/4/8, outline notes that will fire | hash(seed, act, lane, step, pass mod N) replaces RNG at trig time; makes export of probability possible | S-M |
| 2 | **Recurrence mask condition** | Bitwig Recurrence (+ every/whenmod) | 8 tiny toggles on condition strip + Inspector | reuse per-lane pass counters; append enum value | S |
| 3 | **Transform Chain (4 slots: WHEN / DO / WHERE)** | Tidal every/whenmod/chunk/within/fix | panel row under GEN; "Bake" → variation run | index-remap transforms allocation-free per boundary; event-adding ones via ratchet/note queue | M-L |
| 4 | **Momentary performance transforms** | Tidal linger/brak/degrade/palindrome/ply, Ableton Repeat launch | top-bar/pad buttons like FILL (tap latch, hold momentary) | same transform code as #3, global override | S once #3 exists |
| 5 | **Per-step Alternates (cycle / random / no-repeat), different counts per step** | Tidal `<>` and `|`, SC Place, Pxrand | step right-click "Alternates 2-4", dots on cell | per-step small array or modeStash-like alt bank; select by pass count or seeded roll | M (Project size! GridStep is 80 B x 6144 steps; alt storage must be sparse) |
| 6 | **Follow Actions on Song/Block cells (+ optional Pfsm graph mode)** | Ableton Follow Actions, SC Pfsm, Max urn | cell menu "Next: …", A/B chance, after N passes; Graph view later | Song engine already evaluates cell trigs and carry-forward | M |
| 7 | **Echo/Canon layer (off/echoWith/jux-as-canon)** | Tidal off, echoWith, spin, weave | per-Act: copies, offset, transpose (scale degrees), vel decay | pending-note queue; must respect Act rate/polymeter | M |
| 8 | **Rhythm/pitch source decoupling (Pchain/struct)** | SC Pchain, Tidal struct/sew, Turing Machine practice | "Rhythm from Act X / Pitch from Act Y" | play-time read redirect; pitch index advances on hits | M |
| 9 | **New transport modes: Slide, Walk(brown), Scramble, Palindrome, iter-per-pass** | SC Pslide/Pwalk/Pbrown, Tidal scramble/iter/palindrome | Act transport menu | extend `applyTransportMode` | S |
| 10 | **Ratchet curve + velocity end; ratchet pitch step** | Bitwig Repeats, Tidal plyWith | Inspector fields | sub-fire offset formula | S |
| 11 | **Hex/binary/text/interval rhythm entry & copy-as-hex** | Steven Yi hex beats, Tidal binaryN/ascii/necklace | lane menu "Type rhythm…" | pure edit tool | S |
| 12 | **Accumulate/Drift (soak), Build-up (scan), Slice order (bite)** | Tidal soak/scan/bite, Sonic Pi mirror/reflect | transform verbs in #3 | index remap with pass count | S each after #3 |
| 13 | **GEN roles: Cellular automaton (rule N, evolve every N bars), Markov-from-Act, L-system** | total-serialism Automaton/DeepMarkov/lsystem, Tidal markovPat | GEN role box | pure seeded generators like Generators.cpp | M |
| 14 | **Restart Act on trigger lane / Legato vs Restart switches** | Strudel reset/restart/pickRestart, Ableton Legato | per-Act "Restart on lane…", per-cell "Legato" | `actAnchorPpq` re-anchoring already exists | M |
| 15 | **Random distributions selector for Humanize/Mutate/LFO S&H** | SC Pwhite/Pexprand/Pbrown/Pgauss/Phprand/Plprand | "Shape" dropdown | pure maths | S |

Design cautions (inferred):
- Keep the "every N" family in *one* visual widget (cycle mask) rather than five separate condition types; Bitwig's Recurrence row is the right UI, live-coding names can be presets ("every 4", "last 2 of 8").
- Live coders hear transforms as variations of a *stable* loop. Non-destructive transforms with Bake/KEEP/REVERT preserve that; destructive GEN tools already exist in GT.
- Any transform that runs per boundary on the audio thread must stay allocation-free and lock-bounded (GT performance invariants); index-remap formulation makes that straightforward.
- Per-step alternates multiply Project size if stored densely (Project is ~538 KB); store them sparsely (side table keyed by act/step) or cap to a few steps per Act.

### Gaps
- No usability evidence was found on how non-coders respond to cycle-gated transform chains in a GUI (e.g. Strudel's visual feedback or hardware equivalents); the UI proposals above are untested design ideas.
- Not researched: FoxDot/Renardo (PGroups, `var`, `linvar`), Gibber, ixi lang, Sardine, Vortex, Glicol, Kabelsalat, Extempore, Renoise pattern commands. Training knowledge (unverified): FoxDot `var([0,3],[4,2])` holds values for given beat durations (a stepped automation lane), `linvar` interpolates between them; `P[...]` patterns support `.rotate`, `.shuffle`, `.palindrome`, `.stutter`, `.trim`, `.offadd` — overlapping with the Tidal/Sonic Pi vocabulary above, suggesting no unique primitives beyond time-held variables (= GT LFO/CC lanes).
