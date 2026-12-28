# Grid Theory — Project Context

AMFAS MIDI sequencer plugin. JUCE 8 / C++. Pre-release, actively in development. No git repo yet.
Global memory: `/Users/steve/Library/CloudStorage/Dropbox/Scripts/claude-mem/CLAUDE.md`

## Session Start
1. Check `_local/build.log` for last build errors
2. Confirm current focus from global memory (Active Session Handoff): `/Users/steve/Library/CloudStorage/Dropbox/Scripts/claude-mem/CLAUDE.md`
3. Run `./go.sh --logic` to verify current state loads cleanly in Logic

---

## Status
Pre-release. Actively iterating.
LFO page implemented (2026-07-10): engine fully wired (per-Act phase runtime,
cross-mod, CC out with change detection, reset-on-Act-switch, velocity
follower), internal destinations velocity/gate/probability applied at step-fire
time, Settings > LFOs tab rebuilt as 4 animated strips (Act tabs A-P, shape /
rate / sync / free-Hz / depth / internal target / CC out / reset toggle,
cross-mod on right-click). LFO + arp + chord settings now serialised (they were
silently dropped from session state before).
Song layer completed + formats/CI (2026-07-10, second batch): Song cell trig
conditions/probability with the Block counter rule, Song transport modes
within the loop region, explicit bar counts per cell (overrides cycles),
robust cycle counting (old wrap-detect burned a cycle per cell under Reverse
Block transport), song starts at the loop-start cell's stamp (incl. toggled
on mid-play), Block/Song cell p-locks + explicitBars now serialised, BLANK
block cells now survive save/load. CMake: aumi target is APPLE-gated, Inst
target adds VST3 (all platforms) + CLAP (clap-juce-extensions, pinned SHA).
CI: 3-platform workflow (macOS AU/VST3/CLAP + Linux/Windows VST3/CLAP),
unit tests on mac+linux, pluginval strictness 5 on the VST3.
UI polish batch (2026-07-12): global UI scale 100/115/130/150% (Settings >
Display — scales EVERYTHING incl. fonts via a content transform, window
grows with it), vertical zoom for Mono/Poly/Arp grids (8..21 visible rows;
+/- buttons under the scroll arrows, Cmd+scroll on grid), smooth 60fps
playhead sweep (fractional step phase from the sequencer, region-only
repaints), hold-to-repeat scroll arrows, bigger settings/menu/combo fonts,
rounded button styling, styled combos/sliders, note-cell top highlight.
Undo no longer reverts view prefs; length-stepper undo snapshots coalesce.
UX-fixes batch (2026-07-12, second): CRITICAL fix — the processor re-asserted
setCurrentBlockIndex every processBlock, clobbering song-driven Block
switches (song mode Block switching simply never worked through the plugin;
regression-tested by mirroring the processor's per-block calls in the test
harness). Freeze now targets the song-ACTIVE block, clears stale flags on
other blocks, greys out when SEQ is off, and paints a FROZEN badge on the
Block strip. Inline ARP bar (pattern/rate/octaves/latch strip below the chip
row, Arp mode only) replaces the Arp... dropdown. Top bar grouped with
MODE/ARRANGE/GLOBAL captions + dividers; chip row gets dividers; richer
tooltips for Song/Block/SEQ/Freeze. Grid nav arrows + zoom are vector
GlyphButtons (UI/GlyphButton.h) with disabled states; zoom greys at 8/21.
UI mockups for 3 layout directions + 3 Chord-mode concepts delivered in
chat (gridtheory-ui-directions.html); Steve picked Chord Concept 3 (assist
inside Poly) + Direction B (left rail) — both implemented 2026-07-12:
Chord-assist + left-rail batch (2026-07-12, third): Chord assist lives
INSIDE Poly now — Assist toggle + voicing (Triad/7th/9th/Sus2/Sus4) +
inversion (Root/1st/2nd) on an inline CHORD bar (same strip the ARP bar
uses; Poly shows chord, Arp shows arp). Assist on: a grid click stamps the
whole diatonic stack as REAL Poly notes (WYSIWYG — each tone editable
after), hover shows a dashed ghost of where tones land, re-click clears the
whole step (works with inversions via the nothing-to-add -> clear rule).
Range checks use unclamped rawSemitoneForRow/rawPitchAtRow so top-of-grid
chords skip overflowing tones instead of stamping bogus pitch-127 notes.
Chord mode is retired from the UI (chordBtn hidden, '5' shortcut removed;
engine keeps Mode::Chord for old sessions). chordAssist* fields serialised
+ treated as view/tool prefs in undo()/redo(). Left rail (96px): MODE stack
(4 buttons), ActsPanel (moved from the right side), VIEW 2x2 scroll/zoom
cluster; top bar is now logo + ARRANGE (Song/Block/SEQ/Freeze) + GLOBAL
(Settings/Mute). Undo/redo now refreshes mode-dependent chrome (rail
buttons, chip labels, ARP/CHORD strip) — it previously left them stale.
Export/engine/tools batch (2026-07-30): MIDI DRAG-EXPORT — new MIDI chip in
the top bar (GLOBAL cluster): drag it onto a DAW track to drop the current
Act as a .mid, click for Act/Block/Song Save As. Source/MidiExport.h/.cpp
renders offline, deterministic (fixed-seed RNG; trigs/probability/LFO not
baked), mirrors playback timing incl. swing, per-step nudge, ratchets,
p-locks (all 3 layers), drum lanes, legacy Chord voicings, and the arp walk
via new shared Source/ArpHelpers.h (extracted from Sequencer::fireStep —
one walk implementation for live + export). Project snapshot is copied under
the state lock, rendered OUTSIDE it. Tempo meta from Sequencer::getLastKnownBpm.
Tests/MidiExportTests.cpp (11 scenarios) + CI target added.
PPQ-ANCHOR FIX — the documented "song-driven Block switches cannot retrigger
playheads" limitation is FIXED: per-layer anchors (blockAnchorPpq/actAnchorPpq)
make positions derive from (ppq - anchor); a Song switch or Block-cell
retrigger re-anchors at the boundary so the new section starts at cell 0 /
step 0 even with odd act lengths. Boundary walk REWRITTEN: inclusive-left
carried windows [lastWindowEnd, hostPpq+est) tile the timeline exactly —
fixes swung notes silently dropped at buffer edges (old strictly-after scan),
host-jitter double-fires, MIDI-slave clock-quantised ppq re-fire storms, and
spurious resets on tempo ramps (rewind now compared against last block START).
Indices derived at EXECUTION time from anchors; act boundaries after a
mid-buffer act SWITCH are dropped (rescan next block) rather than mistimed.
Per-step GridStep::timingNudge (-0.5..0.5 step, serialised as "nudge") applied
at boundary time on top of swing. Tests 8 (odd-length retrigger) + 9 (swing
buffer-edge) added to SequencerSongTests.
CREATIVE TOOLS — Euclidean now length-aware + rotation + per-drum-lane
(applyEuclideanLane leaves other lanes alone); Mutate/Evolve (bounded random
tweaks: velocity wobble, in-scale pitch moves, nudge/echo/drop with a
structural budget); Humanize (bakes velocity + timingNudge, reset item);
all reachable from the left rail's GEN button (see below). Multi-step
SELECTION in the grid: Cmd+drag marquee selects a column range, right-click
inside it for copy/cut/paste-at-click/nudge L-R/reverse/scale-velocity/clear
(clipboard survives Act switches; menu items no-op if focus moved while open
— the follow-active-act timer can switch acts under an open menu).
Rail-tools batch (2026-07-30, second — v0.2.0): the rail grew a TOOLS group
under VIEW holding three buttons. **MOD** promotes the four per-Act LFO slots
out of the Settings modal onto the main UI: it swaps LfoPanel in over the Act
grid (Block/Song strips stay visible), and the slot strips now live in a
Viewport so slots 3/4 are still reachable at the 820x560 minimum. The 30fps
preview timer is driven from `LfoPanel::visibilityChanged` — JUCE only fires
that on the component whose own flag changed, so the old Body-level override
never ran and the timer burned for the whole life of the editor.
**ERASE** arms a rub-out drag: left-drag over the grid removes notes, one
undo snapshot per gesture (lazily taken, so a stroke that hits nothing pushes
nothing). The snapshot has to be taken OUTSIDE the state lock — `onBeginEdit`
lands in `pushUndoSnapshot`, which takes the same non-recursive SpinLock — so
`eraseAt` goes probe-under-lock, snapshot, re-find-under-lock, mutate, and
trusts the second find. Page auto-flip and Act-follow are both suppressed
while a gesture is in flight.
**GEN** — CRITICAL RECOVERY: the whole `Source/PatternHelpers.cpp` library
(Euclidean, per-lane Euclidean, randomise-in-scale, mutate/evolve, humanize,
pattern presets, reverse, invert, transpose, rotate) had ZERO call sites. It
had only ever been built into `showToolsMenu()`, which was never wired to any
button, so every creative tool shipped completely unreachable. It now has its
own rail button. The dead `showToolsMenu()` is deleted; while porting, its
latent dangling-`Act*` bug was fixed (async menu callbacks now capture the Act
INDEX and re-resolve under the lock, because undo() reallocates the acts
vector and the follow-active-act timer can move focus under an open menu).
Version now bumps every handoff batch (`CMakeLists.txt` project VERSION,
rendered top-left as "GRID THEORY vX.Y.Z"). No v1.0 until Steve says release.
Deep review batch (2026-07-31 — v0.3.0): six parallel adversarial reviews
(RT safety, UI paint/timers, state/serialisation, memory/algorithms, plus a
verification pass over the fixes themselves). No new features; this batch is
entirely correctness and performance. Highlights:

**A Project is ~538 KB, not "sub-4KB".** Measured: GridStep 80 B, Act 31,072 B
(82% of which is the five-deep modeStash), Project 550,624 B. Every undo
comment and design decision that assumed "cheap snapshot" was wrong by ~135x.
Consequences fixed: undoStack/redoStack are now `std::deque` (the old
`vector::erase(begin())` move-assigned 63 half-megabyte Projects down one
slot, measured at 5.1-5.6 ms, ON EVERY EDIT once the stack filled, inside the
audio-thread spinlock); the depth trim, the redo teardown and the stack push
all moved OUTSIDE the lock (only the read of `project` needs it); undo/redo
merged into `swapProjectFromStack`, which swaps instead of copying so an undo
now makes zero Project copies; kUndoDepth 64 -> 32 (70 MB -> 35 MB per
instance); a 4-deep `snapshotPool` recycles buffers so the copy reuses vector
capacity. `swapProjectsViaHeap` exists because `std::swap` on a Project
instantiates the generic three-move template and puts a 550 KB temporary on
the STACK, which with the caller's own local was >1 MB in one frame, i.e. the
whole default thread stack on Windows.
**Stuck notes fixed (two paths).** `reset()` ends with
`pendingNoteOffs.clear()` and runs on host loop rewind while isPlaying is
still true, so the transport-stop flush never fired: any note whose gate
straddled the loop point rang for the whole next pass. Now
`emitAllNoteOffsNow` runs before `reset()`. `prepareToPlay` arms
`pendingPanic` for the same reason (sample-rate/buffer change mid-play).
**Sub-step MIDI events past the end of the block.** Ratchet and arp sub-fires
are spaced by a MUSICAL step (5512 samples for a 1/16 at 120 BPM / 44.1k),
routinely longer than the buffer, and the offset was clamped at 0 but not at
numSamples-1. Hosts assert or silently drop those, and the surviving note-off
could be consumed BEFORE its note-on, hanging the voice forever. Same bug in
the mono-slide pitch-bend ramp. New `Sequencer::currentBlockNumSamples`
clamps both. Three `jlimit(0, numSamples-1, x)` sites became
`jlimit(0, jmax(0, numSamples-1), x)`: on a zero-sample render call (pluginval
strictness 5 makes them) that was `jlimit(0,-1,x)`, which asserts and returns
-1 into MidiBuffer::addEvent.
**Audio-thread allocation removed.** `buildArpPools` was being rebuilt inside
the ratchet loop (scans 64 steps, allocates per step, three sorts, plus a
`std::mutex` acquire via heldChord.snapshot()) - roughly 1000 heap ops and 4
mutex acquires per step at 1/16 grid + 1/32 arp + ratchet 2. Now built once
per fireStep. `resolvePitches` filled a member scratch instead of returning a
vector (was a malloc+free per note per ratchet). `boundaries` is a member
(was a malloc/free per audio callback). `applyTransportMode(Random)` used a
heap vector and a FULL Fisher-Yates per call, 4 call sites, several per block:
now a stack `int[64]` with a partial shuffle (proven bit-identical; iteration
i finalises perm[i], so stopping at i>=idx is safe).
`juce::Random::getSystemRandom()` on the audio thread replaced with the
Sequencer's own `random` (JUCE's is a plain function-local static, NOT
thread_local, and its header says it is not thread-safe).
`incoming.swapWith(midiMessages)` stole the wrapper's persistent MidiBuffer
storage and freed it every block; now member scratch buffers + clear().
`sendBlockOfMessagesNow` (one blocking OS syscall per message, on the audio
thread, inside a lock) -> `sendBlockOfMessages`, which is what the already
started-and-idle background thread exists for, and which also preserves each
event's sample offset instead of flattening everything to block start.
Added `ScopedNoDenormals` (the LFO velocity-follower decays into denormals).
**Priority inversion on state load.** `setStateInformation` parsed 6144
`<Step>` elements INSIDE the spinlock the audio thread spins on; loading a
session or switching presets during playback was a guaranteed dropout. Both
it and `loadPreset` now parse into a fresh heap Project outside the lock and
swap it in. The fresh target also fixes stale-`modeStash` leakage, because
`projectFromXml` MERGES rather than replaces.
**Data loss fixed.** `blockSequencerEnabled` was never serialised, so SEQ
silently reverted to OFF on every reload and a saved arrangement came back
playing only the focused Act on loop. (`blockRegionVisible` too.) Pasting an
Act, pasting a Block and switching an Act's mode pushed NO undo snapshot, so
each destroyed data irrecoverably. `setStateInformation` now clears the undo
stacks (Cmd+Z used to restore the previous session over a freshly loaded one).
The coalesce tag is cleared on undo/redo (an edit within 600 ms of an undo
pushed nothing and left a stale redo branch). `blockRegionVisible` joined the
preserved view prefs.
**Races.** `setCurrentActIndex`/`setCurrentBlockIndex` mutated Sequencer
runtime state (stepPlayCount, stepPrevFired, arpFireCounter) from the message
thread with no lock, racing the audio thread's increments so Ratio and ONCE
trigs fired on the wrong pass; now locked. Undo containers got their own
`undoLock` (NOT the audio spinlock): the refactor removed the incidental
serialisation between `pushUndoSnapshot` and a host streaming state on a
loader thread.
**Clamps.** `Act::seqRateDivision`, `Block::seqRateDivision` and
`Block::length` are now clamped on read; the two rate divisions become loop
bounds in the boundary walk, so a corrupt value pushed half a million
boundaries per block.
**UI performance.** `paint()` runs its whole body even for a region repaint
(JUCE clips rasterisation, not the paint call, and fillRect/drawLine do not
clip-test), so the 60fps playhead was paying for everything: the Arp banner
rebuilt the entire note pool with two sorts EVERY FRAME (now cached with a
dirty flag plus a cheap pitch signature); the row-label loop constructed ~21
juce::Strings and ~21 Fonts per paint (JUCE 8 `Font(FontOptions)` heap
allocates every time) and is now clip-guarded with static Fonts; clip guards
added for the banner, label column and page-tab strip. Hover repainted the
WHOLE grid per cell crossed (now a region). Block/Song/Acts timers repainted
unconditionally at 30/30/15 Hz drawing identical pixels (now change-gated with
a 30-tick safety net). All four grid-ish components `setOpaque(true)` (each
genuinely fillAll's an opaque colour first), removing a parent repaint per
child repaint. The MIDI LED forced a full `paintContent()` every frame during
playback (now transition-gated). `refreshArpBar` called `layoutContent()` +
full repaint unconditionally from the 60Hz timer path. The LFO preview rebuilt
and stroked a 65-point Path 4x per frame with nothing moving (path cached,
repaint skipped when phase/value unchanged). The 60Hz timer pulled
`getHeldChordSnapshot()` in EVERY mode, taking a `std::mutex` the audio thread
also holds; now Arp-only.
**Lifetime.** Five `juce::AlertWindow` modal callbacks captured a raw `this`
(close the plugin window with a rename dialog open, click OK, dereference
freed memory); all now use `Component::SafePointer`. The state spinlock was
held across `repaint()` and `updateHostDisplay()` during note drags, i.e. an
unbounded host callback up to 60x/sec with the audio thread spinning.
**Cross-page notes.** A note spanning the 32-step page boundary was invisible
and un-clickable on the following page while still playing. Paint and
`findCoveringNote` now both look back into the previous page; `NoteRef` grew
an `isValid()` because originStep can legitimately be negative now.
Verification pass found and fixed 4 real defects in the above (the stack
temporary, a dead `outgoing` local, the undo-container race, and one missed
zero-sample clamp in the MIDI-clock emitter).
**Next:** Build + test in Logic (`./go.sh --logic`). Everything in this batch
is invisible if it worked, so what to watch for is the ABSENCE of problems:
no stuck notes on loop rewind, no clicks when loading presets during
playback, SEQ staying ON across a save/reload, Cmd+Z undoing a mode switch
and an Act paste, and a smoother UI while the transport runs. Then `git init`
+ push. Live MIDI recording + CC lanes still queued.
Polymeter + condition strip batch (2026-12-19, v0.4.0): **POLYMETER**:
`DrumLane::length` (0 = follow the Act, clamped to the Act length at play
time; serialised as `length` on `<Lane>`, absent when 0). Every reader goes
through `laneLength()` / `actIsPolymetric()` / `laneStepGroups()` in
SeqHelpers.h. The boundary walk emits one act boundary PER LANE GROUP (lanes
on the same step at the same raw counter), each with its own step's nudge,
tagged with a `laneMask`; `onActStepAdvance` now takes the RAW counter and
regroups at execution time. Non-polymetric Acts yield one all-lanes group, so
that path is the original code. Polymeter trig history is per (lane, step)
(`lanePlayCount` / `lanePrevFired`, reset with the column arrays via
`clearStepPlayCounts` / `clearStepPrevFired`): Ratio and PRE count each
lane's own visits, Percent rolls once per group, ONCE stays per column.
Orphan notes (pitch matches no lane) follow the Act and carry
`kOrphanLaneBit`, which is how a non-polymetric executor picks the primary
group after a mid-buffer length change. `fireStep` takes the step index and
lane mask explicitly. MIDI export renders the same groups; an Act drag of a
polymetric Act exports the full LCM cycle (capped at `kMaxExportSteps` =
1024 steps, then whole Act passes). Per-lane Euclidean uses the lane length;
Reverse/Rotate move polymetric lanes within their own loop
(`transformPolymeterAware`). UI: lane menu "Loop length", length tag on the
label, shaded steps past the lane end + end bar, per-lane playhead outline
from `Sequencer::getCurrentActRaw` (repaints only the lane cells that move).
**CONDITION STRIP**: 14px strip under every grid (inside `gridArea()`'s
bookkeeping, above the page tabs) with a coloured pill per step condition;
click a column to set it (value-based `addTrigConditionItems`, undoable,
re-resolves by Act index). Compact labels below 26px columns. Per-note
chance < 100% shows its percentage (or a corner notch) on the note. Trig
conditions no longer trigger the "customised" hue shift (it turned every
conditioned kick orange). Tests: SeqHelpersTests (groups/masks/clamp),
SequencerSongTests 10-15 (polymeter firing, clamp, per-lane Ratio, nudge,
GEN transforms), MidiExportTests 12 (LCM export + cap). pluginval 5 passes
on Linux VST3.
**Next:** check both in Logic.
Polyrhythm + fills + variations batch (2026-12-19, v0.5.0): **LANE END
DRAG**: grab a drum lane's end boundary (within ~5px, `laneEndHandleAt`)
and drag to set `DrumLane::length` (Act length stores 0 = follow). Lazy
undo snapshot per gesture, `laneDragIdx` joins `gestureInFlight`, hover
bar + live length tag; follow-Act lanes have a handle at the grid's right
edge on their last page. It wins over the note-resize hover where they
overlap. **MORE CONDITIONS**: `TrigConditionType` gained Fill, NotFill,
First, NotFirst (appended: serialised as ints). FILL reads
`Sequencer::setFillActive`, fed each block from the new host param
`fill` (AudioParameterBool) driven by the top-bar FillButton (tap =
latch, hold > 250 ms = momentary). In polymeter, Fill/NotFill are group
rolls and 1ST/!1ST use the per-lane counters. Ratio menu: any N:M up to 8.
Step, Block-cell and Song-cell menus all share `addTrigConditionItems`.
MIDI export renders as heard with Fill OFF. **PER-LANE RATE**:
`DrumLane::rateNum/rateDen` (1..4, reduced by `laneRate()`, serialised as
`rateNum`/`rateDen` on `<Lane>` only when not 1/1). A rate makes the Act
polymetric. The boundary walk runs ONE WALK PER DISTINCT LANE CLOCK
(`actLaneClocks`, unity first), each on its own step grid
(Act step * den/num) from the same `actAnchorPpq`, with swing/nudge in
clock steps; `Boundary::clock` carries it and `laneStepGroups(...,
clock)` filters lanes by clock (orphans ride unity only). Only the unity
clock publishes `currentActStep/Raw`. `fireStep`/`fireLaneGroup` take a
`stepScale` (gate + ratchet spacing). UI lane playheads for rate lanes
come from the new `Sequencer::getActStepPos()` (continuous Act steps).
Export: `renderRateLanes` walks non-unity clocks per window
(`FlattenState::actAnchorPpq/windowFrom`); `polymeterCycleSteps` is the
rational LCM of lane periods (L*den/num) in units of 1/lcm(nums).
**KEEP / REVERT (GEN variations)**: Mutate/Evolve, Humanize and
Randomise go through `applyVariation`, which records before/after
`StepsBank`s (copies made OUTSIDE the lock) into `VariationRun` (cap 12
incl. original). `VariationBar` (UI/VariationBar.h) floats over the grid:
prev/next (one undo snapshot per move), Again (re-runs the stored fn from
the version showing; branching drops later versions), Keep, Revert. The
run ends when the live steps' FNV signature (`stepsSignature`) stops
matching what we last put there (any other edit, undo, Act/mode change),
checked at ~6 Hz in the timer and on project swap. All GEN items share
`transformAct` (the old withAct body). Tests: SeqHelpersTests
(lane clocks), SequencerSongTests 16-19 (conditions, x2 / x1/2 / x3/4,
mid-play rate change), MidiExportTests 13 (rate export + rational LCM).
**Next:** check in Logic: drag a lane end, try a x3/4 hat against a
straight kick, play a FILL with the Fill button, run Mutate a few times
and Revert.
Cycle-wrap fix (2026-12-19, v0.5.1): Logic does NOT split buffers at the
cycle end, so a buffer straddles it and the next one reports the wrapped
ppq. That was detected as a REWIND: all-notes-off (CC123 on 16 channels),
`pendingNoteOffs` dropped, full reset, chopping the downbeat note started at
the loop point to ~1 buffer on every pass (Steve: "it jumps at the end of
the loop"). Now the host loop points are read (`getIsLooping` /
`getLoopPoints`); a buffer crossing the cycle end is rendered in two
`renderWindow` stretches (the old walk body, now a member) with
`resetPlayState()` between them (reset() minus the sample clock and the
scheduled note-offs) and a shifted sample origin for the second stretch;
`lastBlockWrappedLoop` makes the next buffer a continuation. A host that
DOES split at the cycle end gets the same soft restart (`loopWrapAtEdge`).
Real rewinds/relocates keep the hard flush. Test 20 in SequencerSongTests
(both host shapes; fails on the old engine).
Lane swing + loop counting batch (2026-12-20, v0.6.0): **PER-LANE SWING**:
`DrumLane::swing` (< 0 = follow `Act::microTiming`, 0..1 = own; serialised
as `swing` on `<Lane>` only when >= 0). Read through `laneSwing()` /
`laneHasOwnSwing()`; an own swing makes the Act take the per-lane path
(`actIsPolymetric`). `LaneStepGroup` carries `swing` and lanes merge only
when step AND swing match, so the walk applies each group's own swing.
Consequences: Percent rolls once per group, and ONCE moved from a column
flag to per-lane `laneOnceFired[act][laneBit][step]` (the column flag let
the first swing group through and silenced the second forever). Export uses
the group swing; `polymeterCycleSteps` doubles odd periods when swung.
UI: lane menu "Swing" (Follow Act / Straight / 10..80%), label tag `S50`.
**LOOP COUNTING**: `Project::loopRestartsTrigs` (default true, serialised).
Soft cycle-wrap resets call `resetPlayState(! loopRestartsTrigs)`;
`keepTrigHistory` skips clearing play counts, PRE flags, ONCE flags and
Act/Block playCount. Hard rewinds still clear everything. Settings > Clock
row "Host loop: step conditions". **FIX found by the new tests**: with a
host that splits buffers at the cycle end, float drift put the loop-end
boundary a hair inside the previous buffer and the wrapped window started a
hair after the loop start, so the downbeat of a restarted pass could be
skipped (and the next pass's first step fired a sample early with the old
counters). The at-edge window now starts at the cycle start and a window
overshooting the cycle end by <= 1e-9 ppq is trimmed back to it. Tests
21-23 in SequencerSongTests (lane swing timing both ways, per-lane ONCE,
loop counting in both modes and both host shapes).
**Next:** check in Logic: swing a hat lane against a straight kick, and
cycle a bar with a 1:2 step under both loop-counting settings.
Generator batch (2026-12-20, v0.7.0): **GEN PANEL** (`UI/GeneratorPanel.h`)
docks under the grid (78px, `layoutContent`), toggled by the rail's Gen
button; right-click Gen or the panel's Tools button opens the old
`showPatternToolsMenu`. Engine: `Source/Generators.h/.cpp`, pure + seeded
(SplitMix64), settings per Act in `Act::gen` (`GenSettings`, serialised as
`<Gen>`). MELODY = Turing Machine: 16-bit register, feedback bit L-1,
flip probability 0.5*change^2 (peaks at fully random), 16 priming clocks
(the upper bits hold the seed until flushed, so a locked loop would not yet
repeat), NEXT = generation*len extra clocks. Pitch = low byte over the
range in scale rows; gate = bit-reversed register byte vs density plus a
metric bias and a downbeat anchor; SMOOTH = octave folding (keeps pitch
class) then a hard step limit above 0.75; chord follow snaps on-beat notes
to the chord's pitch classes (`ChordMap`, gaps inherit the last chord);
BASS = root/fifth/octave on the chord root. BEAT = The Breakery's layered
method (11 styles: kick weights/counts/sync ranges ported from its table,
plus House/Techno/Electro): backbeat with displacement, 40 kick candidates
scored against a target LHL syncopation, hats by mode (8/16/offbeat/
shuffle), ghosts around backbeats, phrase form A / A2 / T with a fill.
Writes only to lanes it owns by GM role (48 counts as a tom only when the
lane is named Tom, because the default kit calls it FX); respects lane
length. THIN / THICKEN (`thinDrums`/`fillDrums`) are DOWNBEAT's density
moves. Editor: knob = `GenAction::Tweak` re-renders the showing version in
place (coalesced undo "gen-tweak") when it is a generator version, else
starts a run; DICE / NEXT add a version via `applyVariation`, whose
`VariationRun` now carries per-version `gens` (browsing restores the
knobs) and an `again` override (Again = Dice). `scrollToShowNotes` brings
a generated line into view. Tests: `Tests/GeneratorTests.cpp` (new CI
target GeneratorTests).
Start / Inspector / CC / Rec / chord track batch (2026-12-20, v0.8.0):
**CHORDS role**: `generateChords` (Poly): 4-chord diatonic progression
(major/minor tables), stacked thirds, voice leading over inversions when
smooth > 0.3, rhythm from density. `chordMapFromAct(src, targetRate)` maps
by TIME across Acts of different rates. Chord roots come from
`chordRootOf` (ChordTrack.h): the pc the most chord tones stack on, so
inversions do not put the bass on the wrong note (the old code took the
lowest note: Em/B gave a B bass). **START CARD** (`UI/StartCard.h`): over an
empty Act (checked at ~6 Hz + refreshModeButtons); Beat/Bassline/Chords/
Melody = `startFrom` (mode, role, follow the chord track first, match the
chord Act's length in time, Chords 16 -> 64 steps, first Chords Act becomes
the chord track, then Dice). The old `hasInteracted` banner is gone.
**INSPECTOR** (`UI/InspectorPanel.h`, rail **Inspect**, docked right of the
grid, 190px): grid owns the focus (`ActGridComponent::Focus`, stored as
step/index/pitch and re-resolved by pitch), set by placing, edge-grab,
right-click and **Shift-click** (plain click on a note REMOVES it, so it
cannot select). `applyInspectorEdit` uses `pushUndoSnapshotCoalesced`
per field+note (one undo per drag) or a plain snapshot for discrete edits.
White outline on the focused note while open. **CC LANES**: `Act::ccLanes`
(4 x `CcLane`: cc -1 = unset, int16 values[64], -1 = none), Act-level (NOT
in modeStash), serialised sparsely as `<CCLanes><CC lane cc values="s:v,..">`.
Sequencer `emitCcLanes` from the UNITY-clock branch of `onActStepAdvance`,
once per raw (`ccLastRaw`, polymetric Acts have several unity groups),
change-only per lane, re-sent on Act switch (`ccLastAct`) and after
`resetPlayState`. Export: `renderCcLanes` (straight-grid time). UI: a 60px
strip inside the grid (`ccStripHeight`/`ccStripArea`, carved in
`gridArea()` between the page tabs and the condition strip), CC chip in the
Act row, label click = lane/controller menu. **REC**: top-bar Rec arms
`Sequencer::recordArmed`; processBlock captures note events into
`recPending` (fixed array), then pushes `RecordEvent`s through a
`juce::AbstractFifo` (512): live with the Act step position of each event's
own sample at the publish point, or as step input from the stop branch /
next block. Armed input is echoed to the output (not in Arp). The EDITOR
writes notes in `drainRecording` (60 Hz): live = nearest step, overdub,
note-off sets lengthSteps; stopped = step input at `stepRecCursor` (red
column, `setRecordCursor`), advancing when all keys are released; one undo
snapshot per take (take restarts when the playing flag flips). If the editor
is closed, events are dropped when the FIFO fills. **CHORD TRACK**
(`Source/ChordTrack.h`, shared by Sequencer + export, allocation-free):
`Project::chordTrackAct` (Poly Act) + `Act::chordFollow` (0 off, 1
transpose in key = shift by the root's scale degree, 2 snap to chord
tones). Read at `fireBoundaryPpq` (host ppq of the boundary, unswung), so
the progression runs on the host timeline across Act/Block switches; a gap
holds the last chord. Act drag of a following Act exports the LCM of the
Act and track durations. UI: Follow chip (hidden in Drum). Tests:
GeneratorTests (chords, inversion roots, chord track helpers),
SequencerSongTests 24-26, MidiExportTests 14-15.
**Next:** check in Logic: start an empty Act from each card button; Rec a
riff while playing and step-record a few chords while stopped; draw a CC 74
ramp into a synth; make A the chord track and set a Mono riff to Transpose.
Breakery batch (2026-12-21, v0.9.0): **BREAKERY** = second Drum engine in
the GEN panel (`GenSettings::drumEngine` 1; 0 = BEAT). `Source/Breakery.h/
.cpp` ports The Breakery's (MIT) groove engine from TS: foundation
(backbeat displacement, kick generate-and-test vs LHL syncopation, floor
kick), support (hat/ride timekeeper, accent cycles, open lifts, ghosts,
32nd drags, perc), phrase plan A / A2 / B / T (chop recipes), fills (run,
displace, drop, stutter, chop, roll), toms, velocity performance. Own RNG
(Mulberry32 + FNV-named streams), so it is deterministic per seed. 11
recipes (`brkRecipe`) with knobs brkDensity/Complexity/Sync/Ghosts/
Variation/Fills/Toms, all in `<Gen>`. Recipe picks live in the Beat role
box under a "Breakery" heading (ids 100+); picking one loads its default
knobs. **Doesn't take over**: `brkLayers` bitmask (kick/snare/cymbals/
toms/perc, Drums button menu, at least one stays on); writes only owned
lanes the kit has, never lane 48 unless named Tom, never touches length,
lane length/rate/swing or unknown lanes. Sub-step strokes become a ratchet
(2..4) only when that drum is the step's only note, otherwise dropped
(ratchet is per step, not per lane). Bars = (len+15)/16 clamped 1..4,
laneLength respected. Tests in GeneratorTests (determinism, every recipe x
24 seeds, phrase plans, fills, layers, ratchet rule, short lanes).
Grid Theory stays MIDI only; drum SOUNDS = a separate Breakery/Clatter
instrument plugin later (Steve, 2026-12-21).
**Next:** check in Logic: pick a Breakery recipe on a Drum Act, Dice a few,
turn Drums to cymbals only over a hand-played kick, try Breakcore rolls.

Hardware controllers batch (2026-12-20, v0.9.0): **LAUNCHPAD** (Pro MK3,
X, Mini MK3) driven directly in programmer mode, no DAW routing. Layers:
`Source/Controllers/LaunchpadProtocol.h` (pure bytes: SysEx header
F0 00 20 29 02 <0E Pro|0C X|0D Mini>, cmd 0E = programmer/live, cmd 03 type
3 = RGB LED specs, diffed per frame and split at 106/81 specs per message;
port-name detection rejects the DAW/DIN ports; per-model button tables),
`LaunchpadSurface.h/.cpp` (pure model: STEP / KEYS / ACTS views, `handle()`
turns pad events into `Command`s, `render()` builds a 110-LED frame; no
JUCE devices, fully unit-tested in `Tests/LaunchpadTests.cpp`, CI target
LaunchpadTests), `ControllerHub.h/.cpp` (owned by the processor: 30 Hz
message-thread timer, hot-plug scan every ~1.5 s, MIDI-thread input pushes
into an AbstractFifo; commands applied OUTSIDE the state lock with the
usual undo snapshot first, frame rendered under it). KEYS pads are played
straight from the MIDI thread through `processor.injectLiveNote` (lock-free
fifo drained at the top of processBlock into `incoming`, so Rec and Arp see
them exactly like keyboard input; echoed to the output unless muted, armed
or in Arp). One instance owns the hardware at a time (process-wide
registry; the editor that opens last claims it; Settings > Controllers
moves it). Device prefs are machine-level (PropertiesFile "Grid Theory
Controllers"), not project state. Editor polls
`getControllerEditVersion()` to refresh after hardware edits and draws the
pad window on the grid (`ActGridComponent::setControllerWindow`). Mode
colours moved to `Source/Palette.h` so grid and pads match.
**LINNSTRUMENT**: optional scale lights via NRPN 203..226 (main / accent
note lights per pitch class) on channel 1, diffed, accent = root or the
chord track's chord while playing. Off by default (overwrites the user's
LinnStrument note-light preset).
Untested on real hardware at the time of writing.
Older Launchpads + Pro MK3 map fix (2026-12-21, v0.10.0): **RULE: every
controller byte and button label comes from the vendor's manual, never
from memory.** The v0.9.0 Pro MK3 map was written from memory and had its
two bottom rows swapped (Track Select is CC 101..108, the row touching the
grid; Record Arm..Stop Clip is CC 1..8 below it), so Track Select 1 toggled
Rec and Record Arm picked Act A. Fixed by pairing each user guide's hardware
photo with the programmer's reference layout figure; the per-model sources
are listed in the LaunchpadProtocol.h header and button-map comment.
**NEW MODELS**: `Model::ProMk1` (2015 Pro: header 02 10, Programmer layout
2C 03, RGB 0B groups 0..63 x78, side LED 99, Standalone port preferred via
`preferredPortIndex`), `Model::Mk2` (header 02 18, Session layout 22 00,
grid/right column are notes 11..89, top row CC 104..111, RGB 0B x80),
`Model::Legacy` (original Launchpad, S, Mini MK1/MK2: no SysEx; reset
B0 00 00, X-Y layout B0 00 01, note = 16*row + col with row 0 at the top,
colour byte 16*green + red + 12). Internal ids stay the MK3 programmer
numbering; `idFromWire` / `legacyNoteForId` / the MK2 104..111 offset
translate at the edge. `openMessages` / `closeMessages` /
`ledUpdateMessages` return raw messages (SysEx or 3-byte), sent by
`ControllerHub::sendRaw`. `buttonTable(model)` is the single per-model
button map; every labelled duplicate lights with its function. MK2 and
Legacy pads always send velocity 127 per their manuals, so the hub
substitutes `kFixedPadVelocity` (100). Settings device menu labels each
port with its detected model. Tests use the manuals' worked examples as
byte vectors (e.g. S: `90 60 0F`, `B0 6A 3C`; MK2 Session select; Pro 2015
Programmer select, "cursor left = CC 93").
**PLINKY** (researched, nothing built): its firmware (plinky_public) has no
host-controlled LED or grid mode; touches always go out as notes on the
MIDI Out channel plus poly aftertouch and CC 32+string (position) / CC
40+string (pressure). Incoming notes light the pads where they land and are
dropped when all 8 strings are busy. So it works today as a sound module
or as a note source for Rec; a Launchpad-style integration is not possible.
**Next:** plug in a Launchpad in Logic; untick it in Settings > MIDI >
Inputs; check programmer mode engages, STEP entry, KEYS + Rec, ACTS copy.
Controller views batch (2026-12-21, v0.11.0): the Launchpad grew from 3
views to 8, plus on-screen pads. **VIEWS** (`LaunchpadSurface`): view
buttons cycle (STEP -> NOTE, Shift+STEP = MOD; ACTS -> ARRANGE, Shift+ACTS
= GEN; KEYS -> SCALE); Pro MK3 Chord/Custom/Projects (95/96/98) and 2015
Pro User (98) are direct GEN/MOD/ARRANGE buttons (`Button::ViewGen` etc.,
labels from the manuals' layout figures as before). NOTE = per-step
VEL/GATE/CHANCE/NUDGE/RATCHET/COND/SLIDE/MUTE bars (levels 1..7 via
`noteLevelValue`, hold+tap ramps, Drum edits `noteLane`). MOD = CC lanes
(7 levels, ramps at full res) and LFO settings + a 16-point DRAW page.
GEN = generator faders/styles/roles + DICE/NEXT/THIN/THICKEN/OCT/MUTATE/
HUMANIZE/ROTATE. SCALE = key/scale/chord assist/follow/chord track/octave.
ACTS gained START pads, a view launcher and the step rate. ARRANGE paints
Act brushes into Block cells (BLANK/ERASE brushes, lengths, playhead from
`Context::playBlockCell`). STEP + chord assist stamps chords
(`chordAssistRowOffsets` moved to ScaleUtil.h, shared with the grid).
**HUB** (`ControllerHub::apply`): every new Command goes through the usual
snapshot-outside / mutate-inside discipline; tags `lp-note` / `lp-cc` /
`lp-lfo` / `lp-gen` / `lp-scale` / `lp-block` coalesce drags.
`transformSteps` = the editor's transformAct (heap Act, steps swapped back,
gen stored with the result); `regenerate` / `startFrom` / `chordSourceFor`
port the editor's generator + START logic. Hardware generation does NOT
join the editor's KEEP/REVERT run (the run just ends when the steps change);
UNDO steps back through takes. **DRAWN LFO**: `LFOShape::Drawn` (appended),
`LFOConfig::drawn[16]` + `drawnSmooth` (serialised as `drawn` / `drawnSmooth`
on `<LFO>` when set), `LFOEngine::evaluateShape` / `seedDrawnFrom` (picking
Drawn starts from the old shape). LfoPanel previews are drawable with the
mouse (crosshair; right-click menu: Smooth, Draw from, Clear).
**PADS** (`UI/VirtualLaunchpad.h`, rail Pads button, 250px dock right of the
grid, mutually exclusive with the Inspector): drives the same Surface via
`ControllerHub::virtualPad` / `setVirtualActive`; the hub renders whenever
hardware OR the panel is active (any instance, not just the owner).
Right/Cmd-click latches a pad (hold gestures with a mouse). Layout
(Mini MK3 / X / Pro MK3) is a machine-level pref (`virtualModel`); with
hardware connected it mirrors that model. `injectLiveNote` now has a
producer SpinLock (two producers: MIDI thread + message thread). Rail TOOLS
buttons shrank to 20px so five fit in the old 128px. Grid outline gained
`columnsOnly` (NOTE / MOD outline the steps, every row).
Headless render tip: `createComponentSnapshot` of the whole editor crashes
in JUCE text shaping in the cloud container; snapshotting a child component
(e.g. the pads panel) works.
**Next:** check in Logic with the Pads panel before buying hardware: GEN
DICE/faders on a Drum and a Mono Act, NOTE ramps, MOD drawing an LFO into a
CC, ARRANGE painting a Block with SEQ on.
Mini MK3 batch (2026-12-21, v0.12.0): **NO VELOCITY ON THE MINI MK3**,
from the documents (not memory): novationmusic.com/launchpad's comparison
table lists "Expressive Grid Control" as none for the Mini vs "Velocity &
Pressure Sensitive" for X / Pro MK3; the Mini programmer's reference has no
velocity-curve or aftertouch command (the X's has both); the Mini user
guide documents no Velocity / Aftertouch settings page (its one sentence
listing four Settings pages is copied word for word from the X guide). No
document says what velocity a Mini press carries, so it is ignored:
`padsSendVelocity(MiniMk3) = false`. **ENTRY VELOCITY**: pads without
dynamics (Mini MK3, MK2, Legacy, the on-screen pads) use a machine-level
entry velocity (`ControllerHub::get/setEntryVelocity`, prefs key
`entryVelocity`, default 100, atomic: the MIDI thread reads it). Shift +
grid pad in STEP / KEYS (unused before) shows a picker: 8 columns =
`kEntryVelocities` {16,32,48,64,80,100,112,127} drawn as a staircase,
`Command::SetEntryVelocity` (no undo: a pref). Only when
`Context::velocityPicker` (no hardware, or hardware without velocity). The
KEYS fast path on the MIDI thread skips playing while Shift is down
(`hwShiftDown`, `virtualShiftDown`) and the picker is enabled.
**TEXT SCROLL** (X + Mini MK3 only: both references p.20/p.23 document 07h
identically; the Pro MK3's has none): `Surface::takeAnnouncement()` names
view changes ("NOTE B": view + Act letter for Act views), NOTE params and
MOD targets; the hub scrolls it once, white, 20 pads/s, and sends the empty
07h stop on the next press (`scrollingUntil` estimate only avoids needless
stops; the font width is not documented). Settings > Controllers toggle,
prefs `scrollNames`. **BRIGHTNESS** 08h (X + Mini MK3): Settings level
0 = device, 1..8 (`brightnessForLevel` spreads 0..127; the Setup menu has
8 levels). On open the hub sends the readback request (header 08 F7; reply
header 08 <b> F7 per the references' general readback rule, parsed on the
MIDI thread by `parseBrightnessReply`, allocation-free) and restores that
value on close. Tests use the manuals' "Hello World" example bytes for
both models.
LinnStrument grid batch (2026-12-21, v0.13.0): **GRID SURFACE** for the
LinnStrument (built for the 128), using User Firmware Mode (UFM).
Settings > Controllers > LinnStrument has three modes: Off, Scale lights
(the old NRPN 203/215 note lights; the old `linnLights` pref migrates) and
Grid surface. Size is set in Settings (128 or 200). Prefs `linnMode` and
`linnSize`.
SOURCES: rogerlinndesign/linnstrument-firmware tag 2.3.4 (the release).
Facts taken from `user_firmware_mode.md`, `midi.md` and the source
(`ls_midi.ino`, `ls_settings.ino`, `ls_handleTouches.ino`):
- NRPN 245 = 1/0 enters and leaves UFM. Every change is announced as NRPN
  245 on channel 9. Re-sending the current state is a no-op.
- Entering clears the LEDs and turns X/Y/Z/slide off.
- CC 9 per row channel turns slide on.
- CC 20 / 21 / 22 set an LED on LED_LAYER_CUSTOM2, which is cleared when
  UFM ends. They work only while no settings panel is showing, and they
  lose to CC fader assignments that use those numbers.
- Switches 1-7 report as note 0 on their row's channel. Global Settings
  keeps its job.
- A release is a Note Off carrying the strike velocity.
- A slide is CC 119 (from column), then Note On (to column), then a Note
  Off of the from column whose velocity is the to column.
- NUMCOLS is 17 on the 128 and 26 on the 200.
- NRPN 272 (model) is queryable only in the unreleased 2.4.0. We ask
  anyway, and a reply sets the size.
CODE:
- `Source/Controllers/LinnStrumentGrid.h/.cpp`, all pure:
  - message builders;
  - `LedWriter`, which diffs frames, tracks the CC 20/21 cursor
    (re-sent every update), never writes (0,0), caps cells per update and
    has `invalidateColumn`;
  - `InputDecoder`: NRPN state per channel, slide pairing (the slide's
    Note Off is swallowed), runs on the MIDI thread without allocating;
  - `GridSurface`, which reuses `launchpad::Command` / `Context`.
- Views:
  - STEP: 16 steps x 8 rows. Press = add at the strike velocity.
    Press-and-slide = length.
  - NOTE: rows 0-6 = levels, row 7 = parameter.
  - KEYS: chromatic, +5 per row. The base is C2 + key, which is OUR
    choice, not the firmware's. Drum = lane per row.
- Switch column:
  - Split = REC;
  - Switch 2 = UNDO (held + cell = REDO);
  - Switch 1 = CLEAR;
  - Octave/Transpose = NAV hold overlay (pages / follow / scroll /
    recentre / length);
  - Volume = MENU (tap latches, hold is momentary);
  - Preset = KEYS;
  - Per-Split = STEP/NOTE.
  The MENU overlay holds everything else.
- rowBase recentres when an Act's MODE changes. A test caught Drum
  inheriting a Poly row offset.
- LEDs have 10 colours and no brightness, so a note's start and its tail
  are different colours (`tailFor`). The guide is blue and the playhead
  white.
- HUB:
  - Opens the Linn input too. `handleIncomingMidiMessage` routes by
    `linnInPtr`.
  - The MIDI thread tracks held switches (`linnSwitchMask`) so a KEYS
    press under a modifier never sounds. It plays KEYS through
    `injectLiveNote` (slides = off + on) and queues events.
  - `updateLinnGrid` runs at 30 Hz. ModeChanged 0 means the player left
    UFM, so we go hands off. ModeChanged 1 re-runs the setup. The model
    reply sets the size.
  - Render: at most 100 cells per tick, plus a rolling one-column refresh
    every 4th tick. The refresh repairs LEDs dropped while a panel was
    open, because nothing reports panels.
  - `closeLinn` ends held notes and sends 245 = 0.
  - The editor outline uses the Linn window when the Launchpad has none.
- Tests: `Tests/LinnStrumentTests.cpp` (CI target LinnStrumentTests) uses
  the docs' bytes as vectors, including the slide example from
  user_firmware_mode.md.
- Untested on hardware.
**Next:** in Logic, set LinnStrument to Grid surface, untick its port, draw
a riff with slides, try NOTE > VEL, play KEYS into Rec, then hold OS Update
in Global Settings and check that Grid Theory lets go.

Steve's UX fixes batch (2026-12-21, v0.14.0): **START CARD REMOVED** — an
empty Act opens to a blank grid (StartCard.h deleted; the Launchpad's own
START pads are untouched). This also retires "Poly + Start Melody switched
the Act to Mono". **VARIATION BAR REMOVED** — no Keep/Revert/Again overlay
(VariationBar.h deleted); the `VariationRun` stays, UI-less, only so a GEN
knob turn re-renders a generator take in place (coalesced undo). Cmd+Z is
the way back. **Block length -> "acts #"**: chip label and menu header
("Number of Acts"); new Blocks default to 1 cell (struct + fresh-project
init; the XML fallback stays 16 for old sessions). **Gate tail** is drawn
as a soft same-colour tail, not a near-black block over the note (generated
notes use gate 0.4-0.85, so they all had one). **Mode buttons** light in
their palette colour (Mono cyan, Poly yellow, Drum red, Arp orange) instead
of the accent orange. **GEN Range** hidden in the Bass role (bass is pinned
to one octave, so it was a dead control). **Playhead** only drawn when the
open Act is the one playing (`seq.getActiveActIndex()`), lane playheads too.
Steve dislikes overlays that appear uninvited: keep the grid clean.
Seeded chance + Recurrence batch (2026-12-22, v0.15.0): first quick win
from the generative research (`reports/Generative sequencing ideas.md`,
notes in `research_notes/`). **RECURRENCE** trig
(`TrigConditionType::Recurrence`, appended): tick any passes of a 1..8 pass
cycle (Bitwig's Recurrence). Stored in the Ratio fields so GridStep does not
grow: `ratioM` = cycle length, `ratioN` = pass bitmask (bit i = pass i+1);
`recurrenceFires()` in ChanceHash.h, same play counter as Ratio (per lane in
polymeter, Block/Song cells too). Menu: "Recurrence (pick passes)" = an
in-menu editor (`RecurrenceEditor`, a non-auto-triggered
`PopupMenu::CustomComponent`: Length row + Plays-on row, applies per click,
menu stays open) + presets. Strip pill is purple with one dot per pass
(filled = plays), text "1,3/4" elsewhere. **SEEDED CHANCE**: `Act::chanceSeed`
/ `Act::chanceLoop` (Act-level, not in modeStash; serialised as
`chanceSeed` / `chanceLoop` on `<Act>` when non-zero). 0 = free (exactly the
old `random` draws). 1/2/4/8/16 = locked: the Chance trig, per-note
probability (per ratchet sub-fire) and velocity jitter roll from
`chanceKey(seed, act, step, sub, pass mod loop, salt)` (SplitMix64,
`Source/ChanceHash.h`), so the variation repeats every N passes; pass = the
step's play counter, so a locked Act plays the same each time its section
starts. `Sequencer::lockRandom` is re-seeded per roll (setSeed only, no
allocation). Polymetric groups key on the step only (no lane bit) with the
lowest lane's pass: keying by lane made a hat roll differently on visits
where it shared the column with the kick. UI: click the COND strip label
(reads "LOCK n" when locked) or the condition menu's "Chance rolls for this
Act": Free / Lock N / Re-roll (new seed, drawn on the message thread). Not
done: MIDI export still ignores trigs + probability (baking them needs
multi-pass rendering: render N passes using the same keys), no "will play
this pass" preview, Block/Song cell Chance stays free. Tests 27-32 in
SequencerSongTests.
**Fixes in the same batch:** (1) PAINTING PAST THE END GROWS A BLOCK. v0.14.0
made new Blocks 1 cell long ("number of Acts"), and the Launchpad ARRANGE
view ignored every pad past the end, so with a fresh Block it could paint
exactly one cell (3 LaunchpadTests failed). Now an Act / BLANK / empty brush
painted past the end emits `SetBlockLength(cell + 1)` before the cell (drag
ranges grow to their far end; CLEAR past the end does nothing; a stale
stamp past the end is replaced, not toggled off). The on-screen Block strip
does the same (it used to stamp a dead cell that never played) and bumps
`pageCount` to fit. (2) DEBUG TEST CRASHES: SequencerSongTests,
MidiExportTests and LaunchpadTests all segfaulted in a local Debug build:
a Debug build gives every local in main() its own stack slot, and dozens of
~538 KB Projects by value blew the 8 MB main-thread stack (Release reuses
slots, so CI never saw it). Harness / Rig / per-test Projects are now heap
allocated (`freshProject()` returns a unique_ptr). RULE: test code never
holds a Project by value either. (3) BUILD PIPELINE: `_local/clean-build.sh`
was gitignored, so this checkout had none and `./go.sh` died with exit 127.
It now lives in `tools/clean-build.sh` (copied from the Dropbox
`Grid-Theory/_local/` original, only paths changed); logs still go to
`_local/build.log`.
**Next:** check in Logic: tick "last of 4" on a fill step, lock a 50% hat
lane to 4 passes and hear it repeat, Re-roll; on the Pads panel's ARRANGE
view paint Acts across a fresh Block and watch it grow.

UI themes batch (2026-12-20, v0.7.0): a real theme layer
(`Source/UI/Theme.h/.cpp`): ~100 colour tokens + geometry (radii, NoteStyle
Gloss/Flat/Outline, ButtonStyle Chip/Key/Outline/Tonal) + type roles
(`ui::font(Role, size)`, cached, rebuilt on theme change). Every paint path
reads tokens via `ui::ThemeColour` file-scope proxies. Five themes: Classic
(default, renders identical to the pre-theme UI), Instrument, Paper,
Phosphor, Studio. Switch live from Settings > Display > Theme; the choice is a
per-machine pref (`ui-theme.txt` in the AMFAS app-data folder), not session
state. Fonts (Barlow Condensed, IBM Plex Mono/Sans Condensed, DM Mono, VT323,
Instrument Serif; all OFL, licences beside them) are embedded via the
`GridTheoryFonts` binary-data target (~1.3 MB). Gotchas: a Font resolved
through the default-sans name caches its typeface PER FONT OBJECT, so the
LookAndFeel font getters return `ui::uiFont(...)` (explicit typeface) on
non-Classic themes, and `Typeface::clearTypefaceCache()` runs after
`setDefaultLookAndFeel` and on every theme change. Factory drum lane colours
map to the theme's lane slots (`ui::laneColour`); user-picked colours are kept.
`tools/ui-snapshot` (target `UISnapshot`, EXCLUDE_FROM_ALL) renders the real
editor headlessly to PNG: `UISnapshot out.png poly|drum|mod|arp [theme]
[scale]`; env `GT_SWITCH_TO=n` exercises a live switch. Use it to diff UI
changes against a baseline.
**Next:** try each theme in Logic, pick a default.
Atari theme (2026-12-21, v0.7.1): the Slop Factory 1-bit look (from
clickysteve/slopfactory-core's palette module + The Breakery's CSS).
`Theme::oneBit` turns on: `paintOneBitDesktop` (black desktop, top bar as a
menu bar, rail + Act area as framed paper windows; `actWindowR` set in
layoutContent), GEM title bars on Song/Block (`ui::drawTitleBar`), dither
fills (`ui::fillDither`, 4x4 tiles cached per pattern+colour) for the
playhead (25%), muted steps (hatch), past-lane-end cells (dots), dotted
step/row lines, `NoteStyle::Dither` (velocity as solid/50%/25% fill). Pixel
faces Tiny5 (static instances cut from the Google Fonts variable font,
subset to Latin + symbols) and Silkscreen; `ui::font` snaps their size to
whole font pixels at 2x (em in steps of 4). (Disabled combos fixed in 0.8.0.)
Slop Factory themes (2026-12-22, v0.8.0): Instrument/Paper/Phosphor/Studio
are RETIRED (and their 13 font files, ~1.1 MB; the VST3 is 7.0 MB now). The
theme list is Classic + the nine slopfactory-core shared palettes (Atari,
Dark, Amber, Green Screen, C64, Phosphor, Pink Noise, Rave, Paper), each one
`SlopPalette` row of six roles (desktop/paper/ink/dim/activity/selection,
copied from core's `presets.ts`) fed through `makeSlop`, which maps roles to
tokens: dim = guide lines / tiny labels / empty cells / disabled, activity =
playheads + LEDs, selection = current Act + menu highlight + accent. All are
`oneBit`. A saved "Paper"/"Phosphor" pref now opens the Slop palette of that
name; "Instrument"/"Studio" fall back to Classic. DEFINED STEPS: in oneBit
the Act grid draws every step as its own box (1px dim frame, 2px gap),
alternate beat groups on a 25% dither ground, tonic rows ruled in the gap,
playhead dither inside the boxes only; the cell loop is clip-limited to the
repainted columns (the 60fps playhead path). Notes sit inside the box with a
1px paper ring. `ButtonStyle` is now Chip (Classic) / Outline (GEM button:
square frame, inverted on/held, dotted frame when disabled); `NoteStyle` is
Gloss / Dither. Disabled combos draw a dotted frame and dim-role text (no
alpha greys). Settings > Display > Theme opens a menu (was click-to-cycle).
Block LEN/RATE chips shorten the label to its initial when a wide face
would overprint the value. Classic renders identical to 0.7.x apart from
the version string (checked with UISnapshot at 2x, all three scenes).
**Next:** pick a default in Logic (Classic is still the default).
Bold grid + Custom palette (2026-12-22, v0.9.0): Steve rejected the boxed
steps and the dither ("shades of grey, the dotted things, lots of bits in
between ... I want contrast", think Launchpad). The oneBit grid is a RULED
SHEET again: solid 1px step/row rules (dim), 2px beat and octave rules and a
2px frame (ink), no beat-group ground. Notes are `NoteStyle::Block`: solid
pads, velocity < 0.5 a hollow 2px frame, 2px gate stem. Playhead = a solid
lit column in the activity colour (no sweep line); notes under it are
redrawn clipped to the column in paper-on-activity (`oneBitPlayheadCol`),
i.e. they invert. Muted steps and past-lane-end cells use
`drawOneBitHatch` (solid 45-degree rules). `fillDither`/`Dither` are DELETED;
there is no dither left anywhere. Disabled controls lose their frame (no
dotted frames). Buttons, combos, tabs, windows and Song/Block frames are 2px.
Settings in oneBit: no grey backdrop, a GEM dialog (2px frame + 4px solid
shadow); flat inverted tabs (`drawTabButton`). CUSTOM PALETTE: last theme
"Custom", built by `makeSlop` from a user palette saved per machine in
`ui-custom-palette.txt` (six "role #rrggbb" lines, Atari default). The
theme table is now mutable (`allThemes()` non-const); `setCustomColour` /
`copyPaletteToCustom` rebuild that slot in place, and `ThemeColour` proxies
pick it up live. UI: Settings > Display > "Custom palette" row: six
swatches open a `juce::ColourSelector` in a CallOutBox parented to the
editor window (so it cannot outlive the plugin UI); "from" copies a preset;
an ink-on-paper contrast note (WCAG ratio, aim 4.5:1). Editing switches to
Custom. UISnapshot gained a `settings` scene (Display tab).
**Next:** try it in Logic; pick a default.
Stage default + theme merge (2026-12-22, v0.16.0): the theme work above
(v0.7.0 to v0.9.0) was built on a branch cut at v0.6.0, in parallel with the
generator / controller batches, so its version numbers overlap theirs; this
batch merges main (v0.15.0) into it. **STAGE** is a named built-in palette
(desktop #000000, paper #111111, ink #F2F2F2, dim #5A5A5A, activity
#00E05A, selection #FF3B5C: white pads on near-black, green playhead, red
selection) and the DEFAULT theme for a fresh install (`currentIndex` =
`stageThemeIndex()`). It also seeds the Custom palette and is what
`paletteColour(Classic)` returns. Theme table order: Classic, the nine Slop
palettes, Stage, Custom (saved by name, so order is free); the Settings menu
lists Stage first, then Classic, the Slop Factory section, Custom. Steve:
keep the 1-bit playhead STEPPED (lit column, no sweep). MERGE NOTES: main's
Palette.h mode colours lost to the theme proxies on screen (Launchpad LEDs
still use Palette.h); main's soft gate tail lives in the Gloss branch,
Block keeps the stem; new theme tokens `condRecurrence` / `chanceLock` /
`trigMark`; the Recurrence pill honours `condOutlined`. Main's new UI got
1-bit treatment: GEN / Inspector / Pads docks (panel ground, 2px frame,
pixel fonts; the Pads keep real LED colours because they mirror hardware),
the CC strip (solid ink bars, hatch past the end), the step-record cursor
(2px selection frame, no tint), inactive Block cells (dim frame + dim
letter, no fades) and inert Block tabs. GEN faders (LinearBar) draw an ink
fill with the value text inverted over it (`drawLinearSlider` /
`drawLabel` in SimpleButtonLF). UISnapshot scenes `gen` (GEN + Inspector)
and `pads`. Classic matches main's look.
**Next:** check Stage in Logic, then Launchpad / LinnStrument with the
Pads panel.
Pads follow the theme (2026-12-22, v0.17.0): **PAD PALETTE**:
`launchpad::PadPalette` (themed, note, guide, playhead, current, playing as
ARGB) travels in `Context::palette`; every STEP / NOTE / KEYS / SCALE /
ACTS / ARRANGE / logo / Track Select colour goes through it
(`modeRgb` / `laneRgb` / `currentRgb` / `playingMix` / `guidesFor` in
LaunchpadSurface.cpp). An unthemed palette (default) IS the old code, so
Classic is unchanged. Mode-select pads, START pads and GEN role pads keep
the true mode colours (they name a mode). `padPaletteFromRoles(paper, ink,
activity, selection)` builds it: note = the lighter of ink / paper (white
if both are dark), playhead / current = the role colour if it lights
(max channel >= 0x70) and sits >= 110 RGB apart from the colours already
taken, else Stage's green / red, then blue / amber. That is the guard for
Atari (every role ink) and Green Screen (activity = ink). Themed drum lanes
are all the note colour unless the user picked a lane colour. ControllerHub
`refreshPadPalette()` reads `ui::theme()` each tick OUTSIDE the lock (Classic
theme, or Settings > Controllers > "Controller colours: Mode colours"
(machine pref `padsMatchTheme`) = unthemed). LinnStrument: `linnRoles` snaps
the roles to its 10 colours and moves one that lands on the note's head or
tail colour to the next free one (Stage red = Pink LED).
**SCREEN STATE ON PADS**: `Context` gained `playRaw` / `playPos` (from the
Sequencer when the focused Act plays), `recCursor`, `focusStep` /
`focusPitch`. The editor publishes the last three via
`ControllerHub::setScreenState` from its 60 Hz timer
(`publishScreenStateToPads`; focus only while the Inspector is open, rec
cursor only when armed and stopped; cleared in the editor destructor) and
the hub applies them only when they name the focused Act. STEP view:
`lanePlayStep` (same sums as `ActGridComponent::setPlayheadRaw`) gives each
polymeter / rate lane its own playhead; pads past a lane's length are dark;
muted steps dim to 0.1; a note with a step condition or chance < 100%
breathes (0.55..1 on the hub's pulse); the step-record cursor lights empty
cells red (themed: the current colour); the Inspector's note pulses towards
white (themed: the current colour). Themed playhead = the activity colour,
and a note under it stays at full note colour. LinnStrument has no
brightness, so the same states BLINK (pulse) or use the tail colour
(muted). No new MIDI / SysEx bytes. UISnapshot: `pads` / `padsdrum` scenes
now light the pads (`renderPadsForSnapshot`: one hub render, no timers
headless). Tests: LaunchpadTests (palette fallbacks, themed render, lane
playheads incl. x2 rate, lane end, mute, chance pulse, rec cursor, focus),
LinnStrumentTests (Stage roles, muted tail, rec cursor, short lane).
**Next:** check in Logic with the Pads panel on Stage and Classic: run a
polymetric Drum Act and watch each lane's playhead, open the Inspector on
a note, step-record with Rec armed and the transport stopped.
Mode + drum colours (2026-12-22, v0.18.0): the Custom palette grew two
optional rows (Settings > Display, `PaletteRow`, now 120px): a colour per
MODE (Mono / Poly / Drum / Arp: the rail button and the notes) and per DRUM
SOUND (Kick, Snare, HH-C, HH-O, Tom-L, Tom-R, FX, Clap, Crash, Ride: that
lane's notes and its label). 0 = not set: a mode follows ink, a drum sound
follows the Drum colour, then ink (an unset swatch is drawn with a slash).
Click = colour picker, right-click = follow again, "set" = Classic colours
for every slot / clear all. Stored in `ui-custom-palette.txt` as extra
"key #rrggbb" lines (mono, poly, drum, arp, kick .. ride), only when set;
the loader now reads every line BY KEY (position only as a fallback for the
six roles), so old files still load. Theme: `CustomStore` (roles + extras),
`makeCustom()` = makeSlop + the extras (noteChord follows Poly); new token
`noteDrum` (Classic = Palette.h kDrum, 1-bit = ink). A drum slot is the
FACTORY slot the lane's stored colour names (`ui::laneColour` already worked
that way), so a lane keeps its sound's colour when reordered; a colour
picked in the lane menu still wins. Rail mode buttons carry the property
`gtModeTint`: `applyModeButtonColours()` (ctor + applyTheme) sets their
on-colour from the theme's note tokens, and the Outline (1-bit) button draws
frame / text / fill in it, text over a fill in paper or black / white by
contrast. With nothing set every token is ink, so presets look unchanged;
Classic's tokens ARE Palette.h's colours. 1-bit lane names use the lane
colour when it differs from ink. CONTROLLERS: `PadPalette::modes[5]` (by
Mode) and `lanes[10]` (factory slots), 0 = note colour; `laneARGB` mirrors
`ui::laneColour` (user pick kept, else slot, else Drum colour, else note).
`refreshPadPalette` fills them from the theme tokens, skipping a token equal
to ink or too dark to light (max channel < 0x40), and now passes `t.text`
(not noteMono) as the ink role. LinnStrument snaps them via `nearestColour`.
Tests: LaunchpadTests (mode colour on a note, slot / Drum / note fallbacks,
slot rides on the factory colour, lane-menu colour kept, Classic ignores
slots), LinnStrumentTests (yellow Poly -> Yellow LED).
**Next:** in Logic, Settings > Display: give Mono / Poly / Arp colours and
a few drum sounds theirs, check the rail, grid and Pads panel follow.
Themes + generation merged (2026-12-22, v0.19.0): the theme work (v0.16.0 to
v0.18.0 on main) and the generation batch below are one tree now. The Voices
panel, voice / loop marks and the transpose tags are themed (new token
`cellLock`; 1-bit: steps past the rhythm loop hatched UNDER the notes, canon
voices outlined columns, marks on stamped Song / Block cells in paper). **Gates**:
a short note's pad stops where the sound does and the rest of the step is
left EMPTY (Steve: silence is space, not a line). Settings > Display > "Mark
the silence after short notes" (machine pref `ui-note-gaps.txt`, default off,
`ui::showNoteGaps()`) brings back the 1-bit line / Classic faded tail. Mono
slides draw full (they hold to the next note).
DRUM notes are always one full pad in every theme (Steve: drums are triggers).
UISnapshot scenes `mono` (every gate length + slides) and `voices`.
Generation batch (2026-12-22, v0.19.0; built as v0.16.0 beside the themes, renumbered in the merge), picked by Steve from the review:
**EVENT QUEUE (bug fix)**: ratchet and arp repeats that belonged to a later
buffer were clamped into the current one, so they bunched up (x4 at 512
samples: 500 / 511 / 511 / 511 ms). `Sequencer::schedule` now books them in
a fixed `pendingEvents[512]` and each block plays what is due; stop, panic,
mute and relocate empty it. The bend sweep is queued too.
**`Source/ActVoices.h`** = pure functions shared by the Sequencer and the
MIDI export: ratchet shape, separate loops, canon voices, slide hold.
Anything that changes what a Mono / Poly step plays goes there, never into
one of the two callers. SequencerSongTests `checkExportMatches` plays an Act
live at two buffer sizes and compares it with the exported file: add a case
there for every new playback feature.
**SHAPED RATCHETS**: `GridStep::ratchetCurve / Fade / Pitch` (int8, sit in
the padding after `trig`; GridStep is still 80 bytes, static_asserted).
**SEPARATE LOOPS**: `Act::loops` (rhythm / pitch / velocity length, per
note or per step). The published `currentActStep` is the rhythm's step; CC
lanes follow the Act's own step. **CANON VOICES**: `Act::canon[3]` (delay,
rate, reverse, invert, transpose, level, channel), type-3 boundaries.
**SLIDES** hold until the next onset (swing and nudge included);
`Act::slideStyle` Bend (default) or Legato (overlap only, for 303s).
**CELL TRANSPOSE**: `plock_id::degree` (scale steps) plus the existing
p-locks, one shared menu (`addLockSubmenu`) for steps, Block and Song cells;
`lockSummary` draws the corner tag.
**GEN**: `generateAct` is the one entry point (editor, hub, tests).
ACID role (`kRoleAcid`, Mono only; CHORDS is Poly only), PHRASE
(`melPhrase`, 0 in old sessions = the raw Turing machine), five chord
styles with colour and count. **DICE LOCKS**: `applyGenLocks` (keep rhythm /
keep pitches / padlocked drum lanes / selected steps) runs after every
generator or random tool. During a knob sweep it protects the pattern from
BEFORE the take (`variation.versions[index-1]` in the editor, `genBase` in
the hub), or density down and up again would lose notes.
**UI**: rail Voices button -> `UI/VoicesPanel.h` (shares GEN's dock, one at
a time), GEN Keep... menu, Inspector shape sliders, voice / loop markers in
the grid (`setVoiceMarks`, repaints only the columns that moved).
**CONTROLLERS**: Launchpad GEN view has Acid / Chords pages, keep pads and
phrase (row 1); ACTS row 1 cols 5-7 toggle canon voices. LinnStrument goes
through the same commands.
**TD-3**: accent (velocity > ~96) and slide (overlap) facts come from user
forums, not a manual. Untested on hardware.
**Next:** in Logic: Acid on a TD-3 (accents, slides), a x4 ratchet with
Speed up + Climb, Pitch loop 5 over 16 steps, Voice 2 three steps late a
third up, one Act stamped four times with cell transposes.
Finer steps batch (2026-12-22, v0.20.0): **LINES INSIDE STEPS** (Settings >
Display, `ui::stepLines()`, machine pref `ui-step-lines.txt`, off / 2 / 3 / 4):
ticks on the row rules in 1-bit themes, faint lines in Classic, not in Drum.
Mono / Poly note ends snap to them (`endSnapParts`), Alt = free. **NOTE ENDS
ARE DRAWN WHERE THEY SOUND**: the engine plays `lengthSteps * gate`, but the
grid used to draw `lengthSteps - 1 + gate`, so long notes with a short gate
looked longer than they were. Playback is unchanged; the drawing is fixed, and
an edge drag now sets the gate too so the note ends in the step you drag to.
**SPLIT STEPS** (rate menu, `Source/GridSplit.h`, `splitCurrentAct`): doubles
steps, length and rate, same sound. What is measured in steps doubles there;
what COUNTS steps (swing, transport modes, accents, locked chance, nudge
range) reads `Act::gridSplit` through `actTransport` / `actSwingPpq` /
`accentStep` / `chanceStep` / `stepNudge` in SeqHelpers.h. RULE: never call
`applyTransportMode` or `swingOffsetPpq` directly for an Act. Split ratchets
keep their timing through `GridStep::ratchetSpan` (still 80 bytes). Drum pads
stay one step wide, so their note-off comes sooner. Not split: Arp (columns
are triggers), over 32 steps, finer than 1/32T. The other modes' stashed
patterns split too (a stashed Arp pattern only sounds the same if it fired an
even number of times per step); steps past 32 that were not playing are lost
(undo brings them back). SequencerSongTests 41 splits 240 random Acts (twice
where possible) and compares every note.
**Next:** in Logic: Lines at 4, drag note ends; split a swung bassline, add
notes in between.

Logic integration batch (2026-12-22, v0.21.0; items 9, 10, 11, 16 of
`reports/Sequencer feature recommendations.md`, where Steve's decisions on all
68 items are logged). No new main-screen controls. **MIDI THROUGH**: CC, bend,
pressure and program change always pass (not the mapped Act-select CC, CC120 /
123+, clock or sysex). **NOTES FROM LOGIC** (Settings > MIDI,
`Project::noteInput`, serialised, kept across undo): Ignore (default) / Play
through / Transpose / Transpose in key / Choose Act (MIDI 36..51 = Acts A..P)
/ Restart / Step (transport must run). `renderStretch` splits `renderWindow` at
each key. The latest key holds after release; drums are not transposed.
**AUTOMATION**: host params transpose, transposeInKey, density, chance,
velocity, noteLength, swing ("Added Swing"), playAct -> `LiveMods`, applied at
play time, never written to the pattern; a Settings row shows and clears what
is active. **TIME SIGNATURE**: `BarGrid` / `barGridFor` / `blockCellPpq`; Block
rate 1 = one host bar, other rates stay note values; MIDI export follows it.
RULE: never assume a bar is 4 quarters.
**LATE KEYS (found in Logic, not by tests)**: Logic's ppq runs up to 2 samples
ahead of where it puts a region's notes, so a step could end one buffer and its
key open the next. While `awaitsKeys()` (key control, or an Arp Act) the window
stops 0.25 ms (`keyMargin`) before the buffer end; the step then plays at
sample 0 of the next one. Test 51 sweeps buffers 32..300 with late keys.
**TESTING IN LOGIC**: a track's regions play back AFTER a "Record MIDI to
Track Here" marker, so with that marker below Grid Theory its own region never
reaches it. To capture and control at once, record on a second track with
Internal MIDI In > Instrument Input > (the Grid Theory track). Logic keeps the
plugin in an AUHostingServiceXPC helper that outlives closing the project:
check the loaded binary's inode (`lsof`) before trusting a retest.
Checked in Logic (3/4, 120 BPM, buffer 128, MIDI FX version): Transpose from a
region, Transpose automation, Block cells on 3/4 bars, setting kept in the
saved project. The other note choices and parameters are covered by tests
42-51 only. UISnapshot scenes: `midi`, `state`.
**Known:** Song mode always starts at its first cell, wherever Logic's
playhead is.

Simple surface batch (2026-12-22, v0.22.0; items 2, 3, 4, 6, 8 of the report).
**SELECT**: Shift-click or right-click selects a note. (A plain click selected
in this version; since v0.24.0 it REMOVES the note again, see below.) Up / down
drag = velocity, end drag = length. Settings > Display "Click on a note" switches (`ui::clickSelects`, machine pref
`ui-click-note.txt`). The undo snapshot is lazy (`dragNeedsSnapshot`): a click
that only selects pushes nothing. `getFocus()` returns nothing once the selected
note has gone, or Delete would take the rest of its step.
**KEYS**: Delete = selected steps, else note, else step (ALWAYS swallowed, or
Logic would delete a region); Return = Inspector; Escape = deselect; hold E =
erase (timer sees the key come up); K / R = save / return to the checkpoint.
The Inspector opens only on Return or from the note menu (no uninvited panels).
**VALUE STRIP** (Values chip; replaces the CC strip): tabs VEL .. MUTE + CC under
the grid, in the Launchpad NOTE view's order. `Source/StepValues.h`
`applyNoteParam` is the ONE writer for strip and pads: change step values there.
Drum edits one lane (the selected note's; label menu). Right-click / Alt =
default. It needs 228px of grid: `showValueStrip` offers to hide Block if not.
**EXPLAIN**: `Source/StepExplain.h` `describeStep`, pure, shown after about 1.2 s
at rest (Settings > Display to turn off). A new step feature needs a line there.
**RAIL** = Make (Generator, Voices, tools) / Move (LFOs, CC lanes) / Play (pads).
Act row: octave, channel, clear and checkpoint live in Act...; the chip shows
the octave when it is not 0.
**CHECKPOINT**: whole Project, in memory only, undoable, dropped on session load.
`swapInKeepingView` is shared with undo / redo.
**FIX**: Launchpad / LinnStrument condition "2:2" played EVERY pass (Ratio N:M =
the first N of M). It is now a Recurrence on pass 2 of 2.
**TESTS**: UISnapshot scene `clicks` drives the real editor with mouse and key
events (run it after any grid or key change); scenes `values`, `drumvalues`
(`GT_TAB=n`); StepExplain + StepValues in LaunchpadTests.
Checked in Logic with the mouse: select, hover text, strip, menus. NOT checked
there: the keys (automation cannot type into Logic's plugin process).
**Next:** try the keys in Logic (Delete, hold E, Return, K / R).

Step features batch (2026-12-22, v0.23.0; items 20-31 of the report). No new
buttons: everything is in the step menu (right-click), the condition row, or a
submenu that already existed.
**STORAGE**: all of it is entries in `GridStep::pLocks` (ids in `plock_id`,
SeqHelpers.h), so it copies, splits, undoes and saves with the step.
`isPlainLock` = "Lock a setting"; the rest are extras with their own submenus.
**`Source/StepFx.h`** (pure, shared by Sequencer and export): build-up
(`acc.*`), otherwise (`else.*`), ornaments (`orn*`), strum, note shapes
(`shape*`, sent as `Sweep`s on bend / pressure / CC), velocity slide (`glide`).
**STEP LENGTH / SKIP** (`ticks` 1..8, `skip` every Nth pass, 1 = always):
`stepTimes` / `stepPosAt` map a raw counter to a step; RULE: never do
`raw % length` for an Act, use `rhythmPosAt` / `laneStepAt`. Whole passes go
through `walkPass`: asking step by step was far too slow for the audio thread
(Random reshuffles per call). SequencerSongTests 59 times the worst Act.
**NOTE ORDER** (`move`): the pitch position is `pitchOrdinalAt`.
**CONDITIONS**: `Played` / `NotPlayed` (ratioN = MIDI note or -1, ratioM = how
many steps back) read what really sounded (`Sequencer::wasHeard`). Steps only.
**WINDOW**: `renderWindow` cuts at every Block cell, so an early note (nudge,
grace note) of a new Act keeps its beat instead of being lost.
Grace notes are left out on the very first step after a hard start.
**LFO** targets pitch (scale steps), ratchet, strum (Launchpad MOD: row 3, pads
4-6). **CC lanes** glide (lane menu). Block / Song cells also lock swing, strum,
channel, program, chance.
**UI**: drag a column edge in the condition row = step length. All step menu
edits go through `ActGridComponent::stepEditor` (copy, edit, snapshot, swap);
before, they took NO undo snapshot and held a `GridStep*` while open.
**FIX**: an echo and a new note on one key at the same moment: the new note now
wins (`emitScheduledNoteOffs (.., andNow)`).
**EXPORT**: Fill steps with an Otherwise export the otherwise version; other
conditions and chance still export as "plays".
**TESTS**: SequencerSongTests 52-59 (58 = 150 random Acts, live vs export at
two buffer sizes; the random split test uses the new locks too), UISnapshot
`clicks` picks every step menu item in every mode, scene `stepfx`.
NOT checked in Logic, and pluginval was not run.
**Next:** in Logic: a flam on a snare, a +1 build-up on a bassline, skip step 16
every 4th pass, a hat that only plays after the kick. Then report items 13-15.

MIDI in and out batch (2026-12-22, v0.24.0; items 13-15 of the report).
**CLICK REMOVES** a note again (Steve: click-to-select "feels counter
intuitive"). It happens on mouse UP if the mouse did not move (`clickRemoves`),
so dragging a note still changes velocity / length and selects it. The whole
chord goes with Assist on. `ui::clickSelects` (default false) = the other way.
**ONE TYPE**: `Source/MidiTake.h` `Take` = MIDI plus its bars. Three sources
(`PlayedLog`, `renderAsHeard`, `takeFromMidiFile`), two ends (`takeToMidiFile`,
`importTake`). `cutTake` pairs notes, so no hanging notes at either end.
**LAST BARS**: `Sequencer::played` (a ring of 32768 events, in memory only)
holds what the pattern played. `processBlock` renders through `playBlock` into
`playScratch`, logs that, then merges it: RULE: pattern output goes to the
buffer `playBlock` gets, input echo and auditions stay outside it. Read it
under the state lock. A host cycle keeps counting bars; a stop, jump or new time
signature starts a new run; a run under a bar is passed over for the one before.
**AS HEARD** (`Source/AsHeard.h`): runs the REAL Sequencer offline, so new
playback features are in it for free. Free chance rolls anew every time, locked
chance repeats. Notes-from-Logic control is ignored. `MidiExport` stays the
pattern as drawn.
**IMPORT** (`Source/MidiImport.h`, pure): picks the step rate, off-grid timing
becomes a nudge, even rolls a ratchet (found BEFORE notes are given to steps),
overlaps in Mono legato slides, controllers CC lanes. Resets swing, loops,
canon voices, note order; keeps LFOs. Chords into a Mono Act make it Poly (the
Mono line stays in the stash). Over 64 steps: asks, whole bars per Act.
**UI** (`Source/PluginEditorMidi.cpp`): all in the MIDI chip's menu, which also
sets what dragging it gives (the chip then reads "MIDI x4" / "Last 4"). Drop a
.mid on the grid, or on an Act's letter. `ActGridComponent::flash` = one line
over the grid for 4 s, ONLY in answer to something the user did.
**TESTS**: SequencerSongTests 60-64 (63 = 120 random Acts out to a file and
back in, compared by ear-time), UISnapshot `clicks` (drops, undo, capture through
the processor), scenes `drop`, `message`.
**Next:** in Logic: drag a REGION straight onto the grid (Finder files work; not
known whether Logic hands plugins a file for a region), drag "Last 4" out.

Readable text batch (2026-12-22, v0.24.1): Steve found the text too small and
hard to read. Tiny5 capitals are only 5/8 of the em, so "14.5" drew 7.5px
letters, and captions sat at 5px in a 2.6:1 grey.
**RULES**: all UI text goes through `ui::font` / `ui::uiFont` (never raw
`FontOptions`; the on-screen pads are the one exception, they use a system
face). Ask for 12 or more: Tiny5 draws at em 16 (its reading size); less than 10 gets
the small cut (em 12), meant only for tight spots. Text in a fixed box uses
`ui::fontToFit`, and is left out when even the small cut does not fit.
Grey TEXT uses textMuted / textDim / caption (`readableDim` lifts the palette's
dim to at least 4.5:1); `dim` itself is for lines only. Tiny5 has one weight:
its bold cut smeared and is deleted. Silkscreen is only for the wordmark.
Hover text is drawn by our own `drawTooltip`.
Rows under 10px (smallest window) name only the Cs; the Pads hint moves to the
hover text in a short panel. Check text changes with `GT_SMALL=1` too.
UISnapshot scenes added: `presets`, `clock`, `ctrl`, `tip`.
**Next:** look at it in Logic.

Patterns that develop batch (2026-12-22, v0.25.0; items 33-36, 38-40 of the
report). One new docked panel, **Develop** (rail Move menu, `UI/DevelopPanel.h`,
shares the dock with GEN and Voices via `closeDock`); no new buttons.
**TIMING vs CONTENT**: the plain transport decides how long each step lasts;
`Source/Motion.h` only decides WHICH step's notes are heard there. `StepPos.step`
= the step heard. Order in `movePass`: rule -> path or direction -> canon reverse
-> turn -> drift swap -> held loop. All of it counts ORIGINAL steps (gridSplit).
**`Source/Develop.h`** changes notes at fire time (drift, density, the rules that
do not move steps) through `developStep`, called by Sequencer AND MidiExport.
**PASS NUMBER** = `StepPos.pass + Act::passBase`. The Sequencer banks passes into
`passBase` when a section restarts (Block cell, song, key, host cycle wrap), so a
one-bar cycle still develops; a hard reset zeroes it. Pass 0 is as written.
`passBase`, `driftLive`, `holdFrom/Len` are RUNTIME fields in the Act: never
saved, `clearRuntime` for offline renders, `keepRuntime` on undo / paste.
**DIRECTIONS**: one shared table `kDirections` for Act, Block and Song menus.
Picking one turns the drawn path off. Drum lanes turn on their own
(`DrumLane::turn`, lane menu, label tag `T+1`).
**HOLD L** = loop the selected steps, or the beat playing, until it comes up.
**KEEP** = `developedSteps` for the pass heard, then `settleMotion`. Direction,
path and rules stay settings. Host parameter "Drift" (adds to the knob).
**EXPORT** runs until path, turns and rules come round (`motionCycle`), at most
1024 steps; drift never does, so it gets one cycle.
**FIXES**: a slid ratchet's last repeat due after the note it slides to played
for one sample and cut that note short (found by Linux CI: GCC evaluates
arguments in another order, so its random Acts differ; RULE: in tests, never
draw two random numbers in one argument list). An echo due within 2 samples of a
new note on its key no longer takes it over.
**TESTS**: SequencerSongTests 65-70. `SequencerSongTests <part> <parts> [times]`
splits the random tests over processes and runs more seeds (0..5 6 8 = 2400
random Acts). UISnapshot scenes `develop`, `path`; `clicks` and `state` extended.
NOT checked in Logic, and pluginval was not run locally.
**Next:** in Logic: Drift 40% on a bassline, then Keep; Turn +1 on a hat lane;
"every 4 passes, backwards, last quarter"; hold L while it plays. Then items
41-47 and 49.

New material batch (2026-12-22, v0.26.0; items 41-47 and 49 of the report). No
new buttons: the GEN panel's own menus, its Tools menu, the step menu, two keys.
**`Source/NewMaterial.h`** (pure, seeded) holds all of it; `generateAct` calls it.
Roles (Mono / Poly): `kRoleMuse` (Triadex Muse: 40 positions, 31-bit register),
`kRoleShapes`. `GenSettings::drumEngine`: Beat, Breakery, Map, Shapes, Counters
(`DrumEngine`). Editors with a picture open from the panel's `extraBtn`
(`UI/GenEditors.h`: "Draw...", "Rules...", "Map...").
**DICE** goes through `rollGenSettings`: for these engines it changes the
settings, not only the seed. **BASE**: engines for which `generatorNeedsBase` is
true write over the pattern from BEFORE the take, so a knob sweep must restore
those steps AND their gen settings (editor: `variation`; hub: `genBase` /
`genBaseGen`).
**PINS**: `Note::pinned` (saved as `pin`; key P, step menu, Keep menu unpins all).
`keepPinned` runs inside `applyGenLocks`, so every generator and random tool
respects them.
**TAP** (T, Tools > By hand): `Source/PluginEditorPlay.cpp`. It uses the record
queue (`recordArmed`), and `drainRecording` hands over to `drainTaps` while it
runs. T or any note is a tap, Return / a pause ends it, Escape drops it; one undo
step. "Play new pitches" is the reverse. **CONTINUE THIS** = `continuePattern`.
**BOUNCE** = `Ornament::Bounce` in StepFx.h, so live and export share it.
**FIX (older than this batch)**: an Echo due just as its step slides on to the same
key could replace the note it slid to. While a slid note is held, echoes of that
or an earlier step on its key are now silent, in playback and export. RULE:
MidiExport renders canon voices one after another, so its `fireId`s are NOT in
time order; compare `RenderedNote::fired` first.
**TESTS**: `GT_SEED=n SequencerSongTests 0 6 8` runs one random seed. UISnapshot
scenes `muse`, `shapes`, `pins`, `drumshapes`, `counters`, `map`. Do not run two
`clicks` at once: they share a temp .mid.
Launchpad pads for the new choices are tested in code only. NOT tried in Logic,
and pluginval was not run locally.
**Next:** in Logic: Shapes with a triangle and a square on kick and clap, drag a
corner; Muse for a few minutes; T over a bassline; pin two notes and Dice. Then
harmony (items 50-57).

Harmony batch (2026-12-22, v0.27.0; items 50-56 of the report). No new buttons:
the Follow chip (reads "Chords..." until there are chords), the scale menu, the
Block / Song cell menu and one Launchpad view.
**`Source/Progression.h`** (pure): `readProgression` ("Am F C G", "i VI III VII",
"C | Dm G", `.` = hold, P / L / R moves), `nameChord`, `progressionText`,
`writeProgression`, `putChord`, `paletteChord`. The song's chords are the notes of
the chord track Act and nothing else; the text is read back from them.
`processor.editChordTrack` is the ONE way to change them (editor and hub): it picks
or makes the Act (`chordHome`), copies, edits outside the lock, one undo step.
**CHORD STRIP** in ActGridComponent (`chordStripArea`, carved in `gridArea()` AND
`stripHeight()`): only when the open Act is the chord track or follows it.
**WINDOWS** (`UI/HarmonyEditors.h`, `Source/PluginEditorHarmony.cpp`): chords
(typing + palette) and scale editor, call-outs parented to the editor.
**OWN SCALES**: `Scale` values with `kCustomScaleBit` are a 12-bit set of notes
above the key (`scaleForMask`, `scaleFromInt` checks what is read). RULE: never
switch over Scale or cast an int to it; use `scaleDefinition` / `scaleFromInt`.
Sessions store `notes:<mask>`; names are per machine (`scales.txt`, ScaleNames.h).
**FOLLOWING** has six ways (`kFollowModes`, ChordTrack.h); saved as ints, append only.
**KEY CHANGES**: cell locks `plock_id::key` / `scale` -> `KeyChange.h`, applied to
the final pitch in Sequencer AND MidiExport, relative to the chord track's key when
there is one. Drums are left alone.
**WALK** = the last chord style in GEN: each chord moves one note of the last.
**LAUNCHPAD** Shift + KEYS = CHORDS. Pads carry up to eight notes (`packNotes`),
played on the MIDI thread. SCALE row 5 = the ways of following (was row 1). The
LinnStrument has no chord view; its follow pads step through the ways.
**LEFT OUT**: microtuning (57): Logic tunes its own instruments (Project Settings),
and doing it over MIDI needs a channel per note, which slides and shapes use.
**TESTS**: GeneratorTests (reading, naming, palette, following, scales, walk),
SequencerSongTests 71-72 (and the random Acts of 70 follow chords), LaunchpadTests
CHORDS, UISnapshot scenes `chords`, `chordstrip`, `chordtrack`, `scale`,
`padschords`; `clicks` and `state` extended.
NOT tried in Logic or on hardware, and pluginval was not run locally.
**Next:** in Logic: type "Am F C G" over a Mono riff, try the ways of following,
put a key change on a Song cell. Then arranging and performing (items 58-66).

Arranging and performing batch (2026-12-22, v0.28.0; items 58-66 of the report).
No new permanent buttons: cell menus, a menu on the Song's title row, and one
docked panel, **Perform** (rail Play menu: Pads / Perform, `UI/PerformPanel.h`,
`Source/PluginEditorPerform.cpp`).
**`Source/BlockWalk.h`** = which Block cell sounds after n arrivals. A cell's
`CellFollow` (plays, then, orElse one time in oneIn) and the Block direction both
go through it. RULE: never `raw % block.length`; ask BlockWalk. A Song cell lasts
until the walk is back at its first cell (`blockPassArrivals`).
**`Source/Perform.h`** `playMods` = scenes, fader, cell locks, energy, held effects
and automation in ONE `LiveMods` at fire time; nothing is written to a pattern.
Export has the cell locks and energy, but neither the fader nor held effects.
**SCENES**: `Project::scenes[2]` + host param `scene` (0..100). Whole steps and
mutes change over in the middle.
**HELD EFFECTS** (`HoldFx`): `setHoldFx (mask, from)`, from 0 = screen, 1 = pads,
both count; they take hold on a step line. Same for `setMutesWait`. Whoever holds
one must let go: `PerformPanel::letGo`, `ControllerHub::letGoOfPads`.
**LAUNCHING**: `Project::launch` / `launchCarryOn`; `setCurrentActIndex` ->
`Sequencer::launchAct`; the queued Act blinks. Works with SEQ off.
**MUTES**: Shift-click a drum's name queues (`DrumLane::muteQueued`, runtime only);
they land on the bar after Shift comes up.
**TO SONG**: the Sequencer logs bars, `processor.toggleSongRecording()` (screen and
pads) turns them into Blocks and Song cells (`SongTools.h` `songFromBars`).
`growSong` = the draft from one Block. `processor.editProject` = one undoable edit
of the whole Project on a copy: use it for anything this size.
**ENERGY**: `Song::energy` 0..100, 50 = as written; its strip has room only while on.
**INSTRUMENTS** (`InstrumentProfiles.h`): channel, drum notes, CC names, slide style,
from the vendors' manuals only; own profiles are files in a folder. Changing a lane's
note goes through `setLaneNote`, which moves its hits.
**LAUNCHPAD** 10th view PERFORM (third tap on ACTS). The LinnStrument has none.
**TESTS**: SequencerSongTests 73-79, LaunchpadTests PERFORM, UISnapshot `arrange`
(picks every cell menu item, draws, records, uses the pads), scenes `performdrum`,
`energy`, `padsperform`.
NOT tried in Logic or on hardware, and pluginval was not run locally.
**Next:** in Logic: grow a song from a Block, draw its energy, launch Acts on the
next bar and send that to the Song, hold Reverse, set the TR or Digitakt profile.

Logic fixes batch (2026-12-23, v0.29.0): Steve's points from testing v0.28.0.
**START MID-SONG**: `joinBlock` enters the Block cell already under way and
`publishJoined` publishes the step, so the first buffer shows (and plays) what a
run from the top would. SequencerSongTests 80 compares the two.
**`Source/ActTools.h`** (pure): `removeBlockCell` (an Act taken off either end
shortens the Block; RULE: never just set a cell empty), `setKeyAndScale`,
`emptyAct`. Act copy / cut / paste / duplicate, "Use X in every Act", "Notes move
along when I change it" (machine pref, off): `PluginEditorActs.cpp`, scale menu.
**KEYS**: Logic keeps most of them. RULE: every key needs a mouse route
(Option-drag erases, tapping = clicking the grid with right-click to stop, loop
steps and undo in menus).
**REDRAWS**: the grid repaints only when `ActGridComponent::lookSignature` changes.
RULE: anything new the grid draws must be in it. `UISnapshot x cpu <theme>
<copies>` measures; build that one Release and outside `build/`.
**RAIL** = Generator / Pattern / Move (LFOs, CC lanes, Voices, Develop) / Play.
GEN: **Generate** (was Dice) and **Vary** (was Next); seven new sliders (Note
length, Off-beat, Accents, Repeats, Shape, Notes; Movement for bass), whose
defaults give the old output bit for bit. Acid / Chords switch the mode.
**`Source/MelodyTools.h`** (pure, seeded) = the Pattern menu's tools for lines.
**DIRECT MIDI OUT** can be sent later (`midiOutDelayMs`, 0..500, saved): Logic's
delay compensation does not reach a device the plugin sends to itself.
**PADS**: one Follow switch for every controller (`ControllerHub::setPadsFollow`,
machine pref; their own Follow buttons set it). **ON-SCREEN LINNSTRUMENT**:
`UI/VirtualLinnStrument.h` inside the Pads panel, same `GridSurface` and frame as
the device (`virtualLinn`, `setVirtualLinnActive`, `getLinnFrame`).
**TESTS**: UISnapshot scene `tools` (Act and scale menus, every Pattern item in
every mode, mouse tapping, pads, LinnStrument); scenes `padslinn`,
`padslinnmenu` (`GT_LINN200=1`). Test programs call
`ControllerHub::keepSettingsInMemory()` first, or they write to the user's prefs.
NOT tried in Logic or on hardware.
**Next:** in Logic: stop and start mid-song, tap a rhythm with the mouse, the
on-screen LinnStrument, "Send later" if drums on a device drift.

Launchpad buttons batch (2026-12-23, v0.30.0): from Steve's first session on a real
Mini MK3. Right column, every Launchpad: 7th = **HEAR** (does a placed note sound;
`ControllerHub::setPadsHearNotes`, machine pref, also covers the LinnStrument), Shift
+ it = FILL while held; 8th = **PLAY** (host start / stop), Shift + it = MUTE.
**PLAY**: a plugin cannot move Logic's transport, so `toggleHostPlay` sends MMC on our
own virtual port "Grid Theory Transport" (made when a Launchpad opens). Logic needs
"Listen to MMC Input" (Project Settings > Synchronization > MIDI), per project.
**VIEW NAMES** are drawn by us (`Source/Controllers/PadText.h`, pure): letters five
pads high, there at once, over in 0.7 to 1.2 s, any press ends them; every Launchpad.
The device's own text scroll (07h) is no longer used: too big and slow for Steve.
"Show view names on the pads" (Settings > Controllers, pref `scrollNames`).
**KEYS**: a colour per octave (counted from the key note, five in turn), and pads with
the same note as a held one light dark green. `KeysLayout` (append only, machine pref
`keysLayout`): In key, Octaves, Fourths, Wicki, Thirds, Piano; all in `keysPitch`. SCALE
row 1: assist, six layouts, chord track (moved from pad 7 to pad 8).
`Source/Controllers/HeldPads.h` (pure): a note ends when the LAST pad holding it comes
up, and its twin plays it again. The LinnStrument's KEYS is unchanged.
**GUIDE**: `docs/launchpad-mini-guide.html`, an interactive picture of every view.
RULE: change it with any pad or button change.
PLAY is NOT tried in Logic yet.

STEP on the Launchpad batch (2026-12-23, v0.31.0). **LENGTH + Left / Right** = 8 steps
fewer / more, page follows. **HOLD A NOTE** alone for `kHoldMenuMs` (350): three rows
clear of its own offer chance (the note's) and conditions (the step's), `holdChoice` ->
`SetStepTrig` / `SetStepParam`; the hold then keeps the note. The surface has no clock:
`Context::nowMs`, and only `sync` opens the menu. **LONG NOTES**: Left / Right keep the
hold, so a note (or an assisted chord) can end on a later page. With chord assist a tap
on a chord now clears on RELEASE, like any note. LinnStrument: none of this yet.

Four views batch (v0.32.0): the tabs above the grid show ONE sequence as **Grid /
Orbit / Dive / Ahead**, in every mode (`Project::seqView`, a view pref). Steve
picked all four; the folding "Tall steps" idea was rejected, so Grid is a plain grid
in the new style (`UI/NotePads.h`: repeats, chance and shape drawn in the note).
**`Source/PatternEdit.h`** (pure) = what a click or drag does. RULE: every view and
the pads edit through it (or `applyNoteParam`), never with code of their own.
**`UI/SequenceViews.h/.cpp`** = Orbit, Dive and Ahead, one component over the grid's
area; the editor calls `tick()`. Dive hides the Song / Block strips.
**`Source/Forecast.h/.cpp`** runs a real Sequencer ahead for the Ahead view, so new
playback features are in it for free.
**DRAG chip** = what an up / down drag changes: `dragPitched` (Pitch by default) and
`dragDrum`.
**REPEATS PER DRUM**: `Note::repeats`; `ratchetCount` is still the step's. RULE: read
with `noteRepeats` / `mostRepeats`, write with `setRepeats` (never `ratchetCount`).
**ARP KEYS**: `ArpSettings::extraKeys` = keys in the arpeggio without a trigger
(`arpKeys`, `toggleArpKey`, `toggleArpTrigger`). Removing a trigger keeps its key.
**CONTROLLERS** (every Launchpad, LinnStrument, on-screen ones): NOTE > RATCHET is the
chosen drum's own; NOTE > SLIDE is KEYS on an Arp Act (`noteParamAvailable`,
`arpKeyPitch`); the screen's view = ACTS row 3, pads 3-4 (Launchpad) or the bottom
MENU row, cells 6-9 (LinnStrument). Commands `ToggleArpKey`, `SetSeqView`.
**TESTS**: UISnapshot scene `views`; pictures take `GT_VIEW=0..3`, `GT_DEPTH=0..3`,
`GT_PLAY=<steps>`, `GT_RICH=1`. NOT tried in Logic or on hardware.

Bold look batch (v0.33.0): v0.32.0 had the four views but kept the pixel lettering
and window frames; Steve expected the MOCKUP's look. Now the default for every theme
but Classic: `Theme::bold` / `ui::boldLook()`, faces ArchivoBold + ArchivoWide (OFL, cut
from Google Fonts' variable font), no frames, captions or title bars, buttons of a group
joined, view names as big words in the top bar (`layoutBoldTopBar`, all of it fits 820),
Drag chip in the Act row, no second row in Mono / Drum. `oneBit` stays true, so its
colour rules still apply. Settings > Display "Lettering and frames" = Bold / Pixel
(`ui::setPixelLook`, machine pref `ui-look.txt`). RULE: after a look or theme change
call `applyLook()` (colours AND layout). Panels draw their ground with `ui::drawPanel`.
RULE: when a mockup is approved, its look is part of the job, not only what it does.
UISnapshot: `GT_PIXEL=1` for the old look.

Two instances crash batch (v0.33.1): Logic hosts every copy in one process and asks for
a copy's state on a WORKER thread (512 KB of stack) when the main thread is held up (the
mouse in a plugin window is enough). `getStateInformation` had a Project on the stack:
all five crash reports, v0.28.0 to v0.33.0. RULES: `getStateInformation` /
`setStateInformation` run on ANY thread; never a Project, Act or processor on the stack
(`-Wframe-larger-than` warns, at link time with LTO). A state set off the message thread
while a window is open waits in `pendingState` until `applyPendingState` (hub timer); a
save in between returns it. Never wait for the message thread there.
Blank steps are no longer written (`isBlankStep`): a full Project saves as about 290 KB,
not 930. The controller registry's list and owner are under a lock, the default
LookAndFeel goes with the LAST window, and a theme change reaches every open window
(`lookVersion`).
**TESTS**: UISnapshot scene `instances` (two copies, small-stack threads, saves, loads,
edits and windows at once); also run it built with `-fsanitize=thread`. A host must call
`editorBeingDeleted` before deleting an editor, and so must tests.

Simpler menus batch (2026-12-28, v0.34.0), from Steve: "It's too complex now".
**N:M = the Nth pass of every M** (was "the first N of M", so 2:2 always played);
old sessions change with it. `passMask` (ChanceHash.h) compares Ratio and Recurrence.
**COUNTING GOES ON**: a Block cell that repeats its Act no longer restarts the step
conditions, and a host cycle does not either by default (`loopRestartsTrigs` false,
saved as `cycleRestartsTrigs`; the old attribute is ignored because it held the old
default). The counts belong to one Act at a time: `Sequencer::countFor`. A Block that
alternates two Acts still restarts each one's count.
**CONDITIONAL** = one flat list in the note's right-click menu, beside Probability; the
same list (`addTrigConditionItems`) for steps, the condition row, Block and Song cells.
**CHORDS**: right-click a note or an empty cell in Poly > "Add chord on C4"
(`addChordSubmenu`); a new pick replaces the last, other notes on the step stay. The
bar's Assist switch is gone: "Click adds" = Single notes / Triads / 7th chords...
**SHIFT** (left rail): a step left / right round the end (`nudgeSteps`, the selected
steps only if there are any, every mode) and Oct- / Oct+ (`octaveTranspose`, at play
time; the caption shows it). The octave left the Act... menu. Scroll and zoom share a row.
**DRUM SPEED**: a box in the drum generator (Double / Normal / Half / Quarter) and Half /
Double speed in the rate menu (every mode). `Source/ActSpeed.h`: only the Act's step rate
changes, so the steps stay and it is exact both ways; every rate change goes through
`setActRate` (undoable; says so when a slower Act outgrows its Block cell).
RULE: a common edit is one right-click and one list, or a visible button.
**TESTS**: SequencerSongTests 23b, UISnapshot scenes `condmenu`, `chordmenu`; `clicks`
and `tools` extended. NOT tried in Logic.

### LFO architecture notes
- `LFOEngine` runtime is per (Act, slot); only the ACTIVE Act's LFOs advance.
  The Sequencer advances them boundary-by-boundary inside `processBlock` so CC
  output is sample-ordered and `fireStep` reads values sampled at its own
  boundary (`internalModValue`).
- CC emits only when the 7-bit value changes; act switches force a re-send.
- Internal targets are additive bipolar offsets applied AFTER p-locks:
  velocity, gate, probability (see `lfo_target` in GridTheoryTypes.h).
- Cross-mod: source slot's depth-scaled value from the previous advance
  modulates target's rate (2^(v*amt*2)) or depth (additive). One control
  period of delay by design.
- UI previews read lock-free `uiPhase`/`uiValue` atomics at 30fps.
- Vel Follow slots are fed the PRE-modulation note velocity — feeding the
  post-LFO value creates a feedback loop that pins velocity at the clamp rail.
- Cross-mod sources do NOT need a destination of their own (value computed
  whenever effective depth is nonzero).
- Tests: `Tests/LFOEngineTests.cpp` (regression tests for all of the above).
  Build+run: `cmake --build build --target LFOEngineTests` then run the binary.
  Separate from GridTheoryTests because it links juce_audio_basics.

### Song layer notes (v0.1 semantics now real)
- Cell duration = `block.length * cycleCount` cell ARRIVALS (not wrap
  detection — arrival counting is transport-mode-proof), or `explicitBars`
  when set (rounded up to whole Block cells; a bar follows the host's time
  signature since v0.21.0). Explicit bars beat cycles.
- Song transport mode maps a raw advance counter through
  `applyTransportMode` across the loop region [loopStart, loopEnd] clamped
  to song.length.
- Song cell trigs evaluate against the stamped Block's play counter
  (increments every song cell where active incl. carry-forward; resets when
  a different Block interrupts). Failed trig = carry forward.
- Song-driven Block switches cannot retrigger the Block/Act playhead —
  positions derive from host ppq, not internal counters. Known limitation;
  a per-layer ppq anchor would be the structural fix.
- Tests: `Tests/SequencerSongTests.cpp` — fake-playhead harness driving the
  full Sequencer; run via `cmake --build build --target SequencerSongTests`.

### Formats / CI
- `Grid Theory` (aumi) = macOS-only. `Grid Theory Capture` (aumu) = AU + VST3 +
  CLAP on macOS, VST3 + CLAP on Windows/Linux. VST3 program list needs a
  non-empty program name (pluginval/Steinberg validator fails otherwise) —
  `getProgramName` returns "Default".
- clap-juce-extensions pinned to SHA 16e9d4c; update deliberately.
- **GitHub Actions is manual only (2026-12-22).** The repo is now
  public, so standard runners cost no minutes; builds stay manual by choice
  (they were turned off when it was private and used up the allowance). Do not add `push`
  or `pull_request` triggers, and do not start a workflow or push a `v*` tag
  unless asked. Day to day: commit, then build and test locally on the Mac.
  Before a release, `build.yml` can be run by hand to check Linux + Windows.
- CI = `.github/workflows/build.yml`: manual run; Linux + Windows, macOS
  optional (tick box). Tests on mac+linux, pluginval strictness 5. JUCE_REF pinned 8.0.4 (matches local checkout).
- `JUCE` (local symlink) is gitignored — CI clones it fresh.
- RELEASE = `.github/workflows/release.yml` (2026-12-21): tag `vX.Y.Z[-beta.N]`
  (numbers must match CMake VERSION) -> notarised universal
  `Grid_Theory_<ver>.pkg` (all four plugins, one installer choice each) +
  Windows/Linux VST3/CLAP zips -> GitHub (pre-)release. Manual run with no
  tag = pkg artifact only. Pipeline lives in `tools/package-macos.sh` (same
  script runs locally with `GT_NOTARY_PROFILE=GRIDTHEORY_NOTARY`). Secrets
  are listed in the workflow header. Component pkgs are forced
  non-relocatable (else Installer "upgrades" a dev copy in ~/Library).
- CI was red on every push until 2026-12-21: `macos-14` runners are gone
  (now `macos-15`) and Linux `--parallel` with no N = unlimited make jobs =
  OOM kill (now `--parallel 2`).

### Performance invariants (established 2026-07-31 — do not regress)
- **A Project is ~538 KB.** Never copy one under `stateLock`, never put one on
  the stack, never assume a snapshot is cheap. Use `swapProjectsViaHeap`.
- **The state lock is a SpinLock the audio thread busy-waits on.** Under it:
  bounded, allocation-free work only. XML parsing, `repaint()`,
  `updateHostDisplay()`, host callbacks and container churn all go outside.
  `pushUndoSnapshot` takes it internally, so it can never be called from
  inside a `ScopedStateLock` (non-recursive: self-deadlock).
- **No allocation on the audio thread.** `Sequencer` keeps `boundaries` and
  `resolveScratch` as reserved members; `applyTransportMode` uses a stack
  array; `buildArpPools` is hoisted out of the ratchet loop. Check any new
  `std::vector`, `std::function`, `juce::String` or return-by-value in
  `processBlock`'s call tree.
- **`juce::Random::getSystemRandom()` is NOT thread-safe** and is not
  thread_local. The audio thread uses `Sequencer::random`.
- **Sub-step event offsets must be clamped to `currentBlockNumSamples - 1`.**
  Ratchet spacing is a musical step and is usually longer than the buffer.
  Use `jlimit(0, jmax(0, numSamples - 1), x)`, never `jlimit(0, numSamples-1, x)`
  (zero-sample render calls happen and make that `jlimit(0,-1,x)`).
- **`paint()` runs in full even for a region repaint.** JUCE clips
  rasterisation, not the paint call, and `fillRect`/`drawLine`/
  `fillRoundedRectangle` do not clip-test. Guard expensive sections on
  `g.getClipBounds()`; the 60fps playhead repaint pays for everything else in
  the function otherwise.
- **`juce::Font(FontOptions)` heap-allocates on every construction** in JUCE 8.
  Hoist to a static rather than constructing per row/cell, and never let it be
  destroyed: `static const auto& f = *new juce::Font (...)`. A static Font torn
  down at process exit aborts the host as it quits (mutex lock failed in
  `~CoreTextTypeface`; found 2026-12-22 in the theme font cache).
- **Timers must be change-gated.** An unconditional `repaint()` in a
  `timerCallback` draws identical pixels forever. Keep a low-frequency safety
  net (~every 30th tick) rather than repainting every tick.
- **Async callbacks (menus, AlertWindows) need `Component::SafePointer`** and
  must re-resolve by Act INDEX, never hold an `Act*` or a `GridStep*`.

### UI architecture notes (scale / playhead)
- ALL editor children live inside a `content` holder scaled by
  AffineTransform (Project::uiScale, persisted). The ResizableCorner grip
  stays on the editor in physical coords. New editor-level children must be
  added to `content`, not the editor, or they won't scale.
- Editor paint body lives in paintContent() (drawn by the holder); layout
  lives in layoutContent() using content.getLocalBounds().
- ActGrid paint geometry MUST come from gridArea() (it subtracts the
  Arp/Chord banner AND the page-tab strip) — recomputing from local bounds
  desyncs paint vs cellBounds/rowAtY on paginated Acts.
- Playhead: Sequencer publishes atomic actStepPhase (0..1) per audio block;
  ActGrid repaints only the playhead region at 60fps + a full repaint every
  8th tick. Anything that changes grid content outside user interaction
  must call repaint() itself (page flips do; see setPlayheadStep).
- Project::uiScale / pitchedVisibleRows are VIEW prefs: undo()/redo()
  deliberately preserve them across project swaps.

## Formats
Dual AU from one source:
- `Grid Theory.component` — aumi (MIDI FX), `JucePlugin_IsSynth = 0`
- `Grid Theory Capture.component` — aumu (Software Instrument), `JucePlugin_IsSynth = 1`. Renamed from "Grid Theory Inst" 2026-07-12 (name now says what it is for: capturing generated MIDI as regions + the cross-DAW VST3/CLAP vehicle). PLUGIN_CODE stays GrdI; bundle id is now com.amfas.gridtheory.capture; clean-build purges the legacy Inst bundles.

## Build
```bash
./go.sh --logic       # configure + build + install both components + bounce Logic
tools/clean-build.sh  # purge both bundles, run preflight, build, install, auval
```
Preflight (`tools/preflight.py`) runs automatically before build — catches common issues (see below).

## Architecture
- **Grid:** 16 Acts × 64 steps (paginated at 32 steps/page)
- **Sequencer layers:** Song > Block > Act
- **Modes:** Mono / Poly / Drum / Arp / Chord
- **Settings modal tabs:** Presets / MIDI / Clock / Display / Controllers
- **Controllers:** Launchpad (10 views + on-screen Pads), LinnStrument (scale lights or 16x8 UFM grid)
- **Left rail:** MODE stack / ActsPanel / VIEW row / SHIFT / TOOLS (Generator, Pattern, Move, Play)
- **LFOs:** rail Move menu, not a Settings tab
- **LFOs:** 4 per Act

### Arp v2
Pattern: AsPlaced / Up / Down / UpDown / Random / RandomWalk / Pedal / Converge / Diverge.
Independent rate division (1/2–1/32T incl. triplets). Octave range 1–4. Pool walks across step boundaries.

### Chord mode (RETIRED from UI 2026-07-12)
Replaced by chord assist inside Poly (Project::chordAssistOn/Voicing/
Inversion + ActGridComponent::chordAssistRowOffsets). The engine keeps
Mode::Chord for legacy sessions: per-row chord names via `chordNameFor()`,
root octave selector, per-note voicing/octave overrides via right-click.
No UI entry point creates new Chord acts (button hidden, shortcut removed).

## Key Gotchas

### Build & CMake
- CMake product names: **no parentheses** — shell quoting breaks in post-build scripts. `"Grid Theory Capture"` not `"Grid Theory (Capture)"`
- `COPY_PLUGIN_AFTER_BUILD` is unreliable for multiple targets — always also `cp -R` explicitly in build script
- `auval` on aumi (MIDI FX) fails with "Cannot get Component's Name strings" — cosmetic only, Logic loads fine, ignore it
- `isBusesLayoutSupported` on aumu: return **stereo only** — accepting mono makes Logic show duplicate Mono/Stereo entries

### C++ / JUCE
- **Floor-modulo:** C++ `%` is sign-of-dividend — use explicit floor-mod for `pitchForRow`/`rowForPitch` on negative values
- **`\x` hex escapes:** `"\xc2\xb11"` parses as `\xb11` (3-digit, overflows). Split: `"\xc2\xb1" "1"`
- **`setTooltip()`** needs `juce::SettableTooltipClient` not `juce::TooltipClient` — for per-cell hover, append inside `getTooltip()` instead
- **Non-ASCII:** all non-ASCII bytes must be inside `juce::String::fromUTF8(...)` — preflight enforces this

### Logic / Transport
- `reset()` on Logic loop rewind: preserve `editorFocusActIndex`, don't snap back to Act 0

## Preflight Script (`tools/preflight.py`)
Moved from `_local/` so CI can run it (`_local/` is gitignored). The copy at
`_local/preflight.py` is now redundant — safe to delete. `clean-build.sh`
moved to `tools/` too (2026-12-22) and calls this one.
Catches before build:
- Ambiguous `\x` hex escapes (3+ hex digits)
- Brace imbalance
- `setTooltip` on TooltipClient-only types
- Non-ASCII outside `fromUTF8` / comments

## Release Checklist (when ready)
1. Create git repo: `git init && git remote add origin <url>`
2. Bump version in `CMakeLists.txt`
3. Run `tools/clean-build.sh` — verify both AU components load cleanly in Logic
4. `auval` on aumu: failures on aumi are cosmetic, ignore them
5. Set up GitHub Actions workflows for Windows + Linux CI (copy from Loop-Saboteur)
6. Push the tag: `release.yml` builds + notarises the macOS pkg and publishes the release (or locally: `tools/package-macos.sh`)
7. Test on clean macOS — check both aumi (MIDI FX) and aumu (Instrument) slots in Logic
8. Tag: `git tag vX.Y.Z && git push origin vX.Y.Z`
9. Download Windows/Linux artefacts, attach to GitHub Release

---

## Repo Layout
```
Source/          — plugin source
Source/UI/       — all UI components
Tests/           — unit tests (SeqHelpersTests.cpp)
tools/           — clean-build.sh (full build pipeline), preflight.py,
                   package-macos.sh (notarised pkg)
_local/          — gitignored: build logs (+ old release.sh in the Dropbox copy)
Resources/       — entitlements, pkg resources
build/           — cmake build output (gitignored)
go.sh            — top-level convenience build entry point
```
