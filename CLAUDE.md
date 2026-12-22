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
  when set (1 cell = 1/seqRateDivision bars). Explicit bars beat cycles.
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
- CI = `.github/workflows/build.yml`: 3 platforms, tests on mac+linux,
  pluginval strictness 5. JUCE_REF pinned 8.0.4 (matches local checkout).
- `JUCE` (local symlink) is gitignored — CI clones it fresh.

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
  Hoist to `static const juce::Font` rather than constructing per row/cell.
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
_local/clean-build.sh # purge both bundles, run preflight, build, install, auval
```
Preflight (`tools/preflight.py`) runs automatically before build — catches common issues (see below).

## Architecture
- **Grid:** 16 Acts × 64 steps (paginated at 32 steps/page)
- **Sequencer layers:** Song > Block > Act
- **Modes:** Mono / Poly / Drum / Arp / Chord
- **Settings modal tabs:** Presets / MIDI / Clock / Display
- **Left rail:** MODE stack / ActsPanel / VIEW 2x2 / TOOLS (Erase, Gen, MOD)
- **LFOs:** rail MOD button, not a Settings tab (moved out 2026-07-30)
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
already points at the new path.
Catches before build:
- Ambiguous `\x` hex escapes (3+ hex digits)
- Brace imbalance
- `setTooltip` on TooltipClient-only types
- Non-ASCII outside `fromUTF8` / comments

## Release Checklist (when ready)
1. Create git repo: `git init && git remote add origin <url>`
2. Bump version in `CMakeLists.txt`
3. Run `_local/clean-build.sh` — verify both AU components load cleanly in Logic
4. `auval` on aumu: failures on aumi are cosmetic, ignore them
5. Set up GitHub Actions workflows for Windows + Linux CI (copy from Loop-Saboteur)
6. Run `_local/release.sh` for macOS pkg (signs + notarises, uses LOOPSAB_NOTARY)
7. Test on clean macOS — check both aumi (MIDI FX) and aumu (Instrument) slots in Logic
8. Tag: `git tag vX.Y.Z && git push origin vX.Y.Z`
9. Download Windows/Linux artefacts, attach to GitHub Release

---

## Repo Layout
```
Source/          — plugin source
Source/UI/       — all UI components
Tests/           — unit tests (SeqHelpersTests.cpp)
_local/          — local build scripts + logs
  clean-build.sh — full clean build pipeline
  preflight.py   — static checks
  release.sh     — release build
Resources/       — entitlements, pkg resources
build/           — cmake build output (gitignored)
go.sh            — top-level convenience build entry point
```
