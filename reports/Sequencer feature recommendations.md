# Grid Theory: what to build next

22 December 2026, written against v0.20.0. 68 numbered recommendations, so you can reply with numbers.

**Effort:** S = a small, contained change. M = one normal batch. L = several batches or an engine change.
**↩** = also in the earlier report, `Generative sequencing ideas.md`, repeated here because it still earns its place.
Sources are at the end. Where I couldn't confirm how a machine works, I say so.

---

## Decisions (Steve, 22 December 2026)

**One Act per instance.** It's a MIDI sequencer on a DAW track, so anything that needs several Acts at once waits for a standalone version.

| Status | Items |
|---|---|
| **Built in v0.21.0** | 9 Let MIDI through, 10 Macros (as Logic automation, nothing on screen), 11 Play from a Logic region, 16 Time signature |
| **Built in v0.22.0** | 2 (matches the Launchpad), 3 (about 1.2 seconds), 4, 6 (plus Delete / Backspace), 8 |
| **Built in v0.23.0** | 20 to 31. 28 has five fixed shapes, not free drawing |
| **Built in v0.24.0** | 13, 14, 15. All in the MIDI button's menu, plus dropping a .mid on the grid |
| **Built in v0.25.0** | 33, 34, 35, 36, 38, 39, 40. All in one panel (Move > Develop), except 35 (hold L) and one-lane turns (the lane menu) |
| **Built in v0.26.0** | 41, 42, 43, 44, 45, 46, 47, 49. The Muse, Shapes, Counters and the Style map are choices in the Make panel; tapping, playing new pitches and Continue this are in its Tools menu; Bounce is an ornament in the step menu; P pins a note |
| **Built in v0.27.0** | 50, 51, 52, 53, 54, 55, 56. Chords are typed or picked in the window behind the Chords / Follow chip; own scales are in the scale menu; key changes are in the Block and Song cell menus; the walk is a chord style in the Make panel. |
| **Built in v0.28.0** | 58, 59, 60, 61, 62, 63, 64, 65, 66. What happens next is in the Block cell menu; growing a song and the energy line are in the Song's right-click menu; held effects, scenes and launch timing are in Play > Perform and on the Launchpad (third tap on ACTS); instruments are in Settings > MIDI |
| **Left out** | 57 (microtuning): Logic has project tuning for its own instruments, and tuning over MIDI needs a channel per note, which clashes with slides and note shapes. |
| **Later** | 67 |
| **Yes, but designed for several Acts at once, needs a rethink** | 18, 19, 48 |
| **Pads only** | 1 Hold to edit: on screen, right-click and the Values strip do this. Holding a step to change it is for Launchpad pads |
| **No** | 5 Focus view. 7 Typed commands (handy for bulk edits, but not needed) |
| **Not yet** | 32 Versions of an Act |
| **Parked or skipped** | 12, 17 (only if it can drive separate tracks), 37, 68 |

---

## The short version

Grid Theory already matches or beats most hardware on what a single pattern can do. Three things hold it back:

1. **Only one Act can sound at a time.** Hapax plays two projects of 16 tracks at once. The original OXI One had a mode with four independent tracks. In Grid Theory, a bassline over a beat needs two plugin instances that know nothing about each other.
2. **It is poorly connected to Logic.** The plugin exposes four host parameters (Panic, Mute, Freeze, Fill). It discards incoming mod wheel, pitch bend, sustain and aftertouch. Notes in a region on its track are also dropped, unless you are in Arp mode or have Rec armed.
3. **The depth is spread around the screen.** There are about 39 controls visible before you count the Act, Song and Block cells. More features on that layout would break the "simple" promise.

### My top ten, in order

| # | Feature | Why it's here | Effort |
|---|---|---|---|
| 9 | Let MIDI through | Fixes dropped wheel, bend, sustain and aftertouch | S |
| 10 | Eight Macros | Logic can finally automate the sequencer | M |
| 11 | Play it from a Logic region | Your Logic timeline can pick Acts and transpose them | M |
| 1 | Hold a step to edit it | Every deep feature gets a home with no new buttons | M |
| 4 | Tidy the screen | Removes about 8 permanent buttons | M |
| 20 | Accumulator | The classic hardware trick you're missing | M |
| 17 | Layers | Up to four Acts at once, each on its own Logic track | L |
| 13 | Capture the last few bars | Never lose a good random moment | M |
| 32 | Versions of an Act | Automatic variation that's easy to understand | M |
| 38 | Draw the playhead's path | One small editor gives reverses, repeats, stutters and jumps | M |

If you only do one big thing, do **Layers**. If you only do one small thing, do **Let MIDI through**.

---

## The rule that keeps it simple

**No new permanent buttons.** Every feature below goes in one of five existing places:

- **A step:** hold it, and the controls show that step.
- **The Act row:** scale, rate, length, feel.
- **The dock:** one panel at a time under the grid.
- **A Block or Song cell:** right-click, as now.
- **The Pads:** anything you perform.

A beginner should be able to use Grid Theory for a year and see only a grid, a scale and a Dice button. A feature shows itself on the grid only when it's in use.

---

## A. Make it simpler first

**1. Hold a step to edit it** (M). Hold a key and click a step, and the Act row changes to show that step's values: velocity, length, chance, ratchet, condition, transpose. Turn one and you've locked it for that step. This is the Elektron parameter-lock gesture. It would replace most of the nested right-click menus and give every idea in section D somewhere to live.

**2. One value strip under the grid** (M). Today's CC strip draws only CCs. Make it switchable: velocity, length, chance, nudge, ratchet or CC. Drag across to draw. The Launchpad NOTE view already works this way, so the screen would be catching up with the hardware.

**3. Explain this step** (S). Hover over a step and read plain English: "Plays on passes 1 and 3 of 4, 60% of the time, an octave up." Conditional sequencing is hard to read on every machine I looked at. This would be a real advantage.

**4. Tidy the screen** (M).
- Move Channel, Oct −/+, Clear and CC off the Act row and into one Act menu.
- Rename "Chords…" to "Follow chords". It sits by the chord controls and reads like a chord picker.
- Fold the six rail tools into three: **Make** (Gen, Voices), **Move** (MOD, CC) and **Play** (Pads).
- Let Erase become a held key, and open Inspect by selecting a note.

**5. Focus view** (S). One key hides everything except the grid and the Acts.

**6. Let a click select a note** (S). A plain click on a note currently deletes it, so selecting needs Shift. Click to select and double-click to delete would match Logic's piano roll and make 1 easier to learn. It changes a habit you may like, so try it as a setting first.

**7. Type a command** (M). Cmd+K opens a text box: `reverse`, `euclid 5`, `every 4 up 2`, `x..x..x.`. Fast for you, invisible to everyone else.

**8. Checkpoint** (S). One key saves the state and another returns to it, however many edits later. Elektron, Eloquencer (Freeze and Revert) and Octopus (Play takes a snapshot) all have a version. It makes live tweaking fearless in a way step-by-step undo doesn't.

---

## B. Belong in Logic

**9. Let MIDI through** (S). Pass wheel, bend, sustain, aftertouch and program changes to the instrument. Add a choice for notes: ignore, play through, or control (see 11).

**10. Eight Macros** (M). Eight knobs that Logic can automate and map to Smart Controls. Each can drive several things at once, such as density, chance, transpose, swing, a CC or LFO depth. This is the biggest gain in expression for the least screen space.

**11. Play Grid Theory from a Logic region** (M). Notes on the plugin's own track control it instead of being ignored:
- **Transpose:** play a key and the riff moves there, in scale.
- **Choose an Act:** low notes pick Acts A to P, so a region in Logic becomes your arrangement.
- **Restart:** each key restarts the pattern.
- **Step:** each key press moves one step, so your rhythm plays its notes.

The Zyklus MPS did most of this in 1988, including the last one, and it still feels unusual.

**12. Live chords as the chord track** (S, after 11). Chords in a region on the plugin's track become the chord track every Act follows. You'd write harmony in Logic and have Grid Theory obey it.

**13. Capture the last few bars** (M). Grid Theory always remembers what it just played, including chance and LFOs. Drag it out as a region or drop it into an Act. OXI added a similar buffer for played notes in firmware 2.0.

**14. Export what you hear** (M). MIDI export currently ignores conditions, chance and LFOs. Offer "export 4 passes as heard". Locked chance already makes this repeatable. ↩

**15. Import MIDI** (M). Drop a region or .mid onto the grid. You can drag out today but not in.

**16. Respect the time signature** (S to M). Grid Theory never reads Logic's time signature, so a "1 bar" Block cell is always four beats. In 3/4 or 7/8 the arrangement drifts away from Logic's bars. This one is closer to a bug than a feature.

---

## C. Several Acts at once

**17. Layers** (L). Let a Block row hold up to four Acts that play together, each on its own channel. Shift-click Acts in the rail to stack them. The extra rows appear only once you use a second layer, so today's screen is unchanged for everyone else.

Logic already supports the other half. Apple documents that one instrument plug-in can feed several tracks, each listening to its own MIDI channel, and record them all in one pass. That fits the **Grid Theory Capture** version. I haven't tested that route, so check it before starting. The MIDI FX version plays into one instrument, so Layers there suit multi-timbral synths, or a bass and lead sharing one sound.

The engine keeps one copy of its play counters, LFOs and playhead. Those need to become one copy per layer. Do it early, because most of section D adds more of that state.

**18. Leave room** (M, needs 17). A layer goes quiet, or thins out, when another layer plays. Bass ducks under the kick, a lead answers the vocal line. One menu: "Leave room for: A".

**19. Influence** (M, needs 17). One Act pushes another's pitch, velocity or length without being heard itself. This is the Octopus "Effector": some tracks feed, others listen. When the lengths differ, the changes land somewhere new each time.

Two smaller relatives, both ↩: **borrow another Act's rhythm** and keep your own pitches (the Cirklon can grab, swap or push values between tracks), and **lock bass to kick**.

---

## D. Steps that do more

**20. Accumulator** (M). Each time a step plays, add something: +2 scale steps, +10 velocity. Set a limit, then choose whether it wraps, bounces or stops. Four repeats of a bar become a rising line. Cirklon, Octopus, Metropolix, OXI and Notron all have a version, and Grid Theory has none.

**21. Otherwise** (M). When a step's condition fails, play something else instead of silence: another note, a rest or a softer hit. "Every fourth time play the G, otherwise the E." It turns conditions into phrasing.

**22. Listen to a neighbour** (M). New conditions that look at other notes: "only if the kick played", "only if the last step was silent". Elektron has a neighbour condition, but forum threads show people misreading it, because it checks the other track's last *condition* rather than its last note. Yours should mean what it says.

**23. Strum and flam** (S). Spread a chord over time, up or down. Put a soft grace note before a drum hit. Octopus strums chords, and Grid Theory chords always land dead together. A big gain in realism for little work.

**24. Ornaments** (M). Small phrases attached to a step: trill, turn, run-up, drag, echo. The Nemo calls these Step Phrases and can squeeze or stretch them to fit.

**25. Note order as an instrument** (M). Voices can already loop pitches separately from rhythm. Let each step also say how to move through those pitches: next, repeat, back one, skip two, return to start. OXI's new DOMINO mode works along these lines, with triggers moving the position in a separate note layer. A few pitches can then run for minutes without repeating exactly.

**26. Stretchy steps** (L). Drag a column edge to make one step longer than its neighbours. OXI's SAGA mode and the Frap Tools USTA are built on steps of unequal length. Good for speech-like melodies and odd metres.

**27. Skip a step** (S). Not silence: the step is removed and the loop gets shorter. Combine it with a condition and a 16-step loop becomes 15 every fourth pass.

**28. Notes with a shape** (M). Draw a curve that lasts as long as the note and moves pitch bend, aftertouch or a CC. The Notron called these Supersteps. Swells, dives and vibrato without setting up an LFO.

**29. Sliding locks** (M). A lock glides to the next one instead of jumping. Works for CC and velocity.

**30. Lock anything** (M). Steps can lock six things today. Add swing, strum, channel, program change and each Macro.

**31. LFOs that move pitch** (S). LFOs reach velocity, length, chance and CCs, but not pitch. Add pitch in scale steps, plus ratchet, strum and any Macro.

---

## E. Patterns that develop

**32. Versions of an Act** (M). Each Act holds up to four versions: A1 to A4. Set simple rules such as "A2 every fourth pass" or "A3 on Fill". Dice can make a version from the original. It's far easier to understand than conditions on 16 separate steps, and it covers the most common reason people reach for them. ↩ (Torso "Cycles", OXI "Flow")

**33. One Drift knob** (M). At zero the loop is fixed. Turn it up and the pattern starts to wander from what you wrote, then further. Turn it back and the original returns, because nothing was overwritten. A Keep button writes the current state in. ↩ (Marbles, Labyrinth)

**34. Live Density** (M). A knob that thins or fills the pattern while it plays, removing the least important notes first. Thin and Thicken already know roughly how to rank notes, but they rewrite the pattern. This would not. Make it a default Macro.

**35. Loop a few steps** (S). Drag-select steps and hold a key to loop only those. Release and you're back in time. Elektron calls it Page Loop. The Sound On Sound review of the Vector specifically missed it.

**36. Turn on every pass** (S). A lane or Act rotates by one step each time round, so two identical parts drift apart and back together, Steve Reich style. ↩

**37. Groove from a performance** (M). Take the timing and accents from a recording or an imported region and apply them to any Act. Ship a few good ones. ↩

**38. Draw the playhead's path** (M). A small editor: time runs left to right, steps run bottom to top, and you draw the order they play in. A diagonal is normal. A flat line is a stutter. A falling line is reverse. A jump is a jump. Octopus planned user-drawn directions, and I found nothing doing it this plainly. The drawn-LFO editor and the playhead mapping are both already there to build on.

**39. Do something every N passes** (M). "Every 4 passes: reverse the last quarter." Pick when, what and where. ↩ (Tidal)

**40. More directions** (S). Drunk walk, pendulum with repeated ends, pages in random order, and random with no repeats. ↩

---

## F. New ways to make material

**41. Balanced rhythms** (M). Draw a triangle and a square inside a circle, rotate them, and each corner is a hit. XronoMorph does this to make rhythms that feel even but aren't Euclidean. It would also make a beautiful panel.

**42. Counters** (M). Each drum lane counts down and plays at zero, and lanes can change or reset each other. Monome's Meadowphysics. Very little to set up, and it makes patterns no one would program.

**43. The Muse** (S). A melody engine based on the 1970s Triadex Muse by Minsky and Fredkin: eight sliders and a 31-bit register that can run for years without repeating. Close to the engine behind Melody, with a very different character.

**44. Bounce** (S). A note repeats like a dropped ball, faster and softer until it settles. Works across several steps, unlike a ratchet. ↩ (Bitwig Dribble)

**45. Tap the rhythm** (S). Tap any key to replace the rhythm and keep the pitches, or do the reverse: keep the rhythm and play new pitches. Quick, physical and rare.

**46. Continue this** (M). Write one bar and ask for three more that sound related. ↩

**47. Hold some, re-roll the rest** (S). Pin the notes you love and Dice everything else, with the new notes joining up to the pinned ones. Your Dice locks are most of the way there. ↩

**48. Dice the band** (M, needs 17). One button makes chords, bass, drums and a lead as four layers that already follow each other. The best possible first five minutes with the plugin. It stays in the Make panel and never appears by itself.

**49. A pad between styles** (L). Put the drum styles on a square and move between them, with one fill knob per drum. ↩ (Mutable Grids)

---

## G. Harmony

**50. Type a chord progression** (S). `Am F C G` or `i VI III VII` becomes the chord track.

**51. A visible chord lane** (M). A thin strip over the grid showing the current chord, only when a chord track is in use.

**52. Your own scales** (S). Click notes on a small keyboard. There are 13 fixed scales now. Add "learn it from what I play".

**53. Chords as a palette** (M). Pads for the chords in key, plus held modifiers for 7th, sus, spread and inversion. Hapax stacks up to eight at once. A natural Launchpad view.

**54. Smoother chord following** (M). Following parts move to the nearest chord tone instead of jumping, and bass can hold a pedal note.

**55. Key changes in the Song** (S). Song cells can already transpose. Let one change the key or scale too, so a chorus can lift.

**56. Chord walks** (M). Progressions that move by changing one note at a time, giving the film-score shifts that ordinary diatonic tables never reach. ↩ (Harrington 1200)

**57. Microtuning** (L). OXI added microtonal scales this year. Interesting, but most Logic users won't need it. Leave it until someone asks.

---

## H. Arranging and performing

**58. What happens next** (M). A Block cell can say: play twice, then go to B, or C one time in three. Hapax added these follow actions in 2.0. ↩

**59. Record a performance** (L). Press record, then launch Acts, mute lanes and turn Macros. It all lands in the Song, still editable. The Zyklus recorded performances this way. It could replace drawing arrangements by hand.

**60. Song energy curve** (M, needs 10 and 34). Draw one line over the Song. Low is sparse and quiet, high is full and busy. It drives density, velocity and chance together. I didn't find this on any hardware I looked at.

**61. Grow a song from one Block** (M). Turn a loop into intro, build, drop, break and outro by removing and varying what's there. You edit from a draft, not a blank strip.

**62. Launch timing** (S). Switch Acts now, next beat, next bar or at the end of the pattern, and choose whether the new one restarts or carries on from the same position. Hermod+ offers both choices.

**63. Hold-down effects** (M). On the Pads: repeat, reverse, half speed, double speed, octave up, thin out, freeze. Let go and you're back exactly where you would have been. ↩ (TR-8 Scatter)

**64. Scenes and a crossfader** (M). Save two sets of Macros and mutes and glide between them. ↩ (Octatrack)

**65. Mute like a performer** (S). Hold several mutes and drop them together on the next bar.

---

## I. Around the edges

**66. Instrument profiles** (M). Choose "TD-3" or "Digitakt" and get the right channel, drum notes, CC names and slide style. Cirklon handles this with instrument definitions. "Cutoff" is a much better label than "CC 74".

**67. Articulation lane** (M). Draw legato, staccato or pizzicato per step and send the right keyswitch. Few step sequencers care about orchestral libraries, and plenty of Logic users have them.

**68. A library** (M). Save single Acts and Blocks with tags, and audition them in time before loading. Ship 50 excellent ones. Good starting points will teach the deep features better than a manual.

---

## What I'd leave out

- **A node or code view** (Nodal, Orca). Wonderful tools, but a different product.
- **A full MIDI effects rack.** Hapax and Hermod+ have one, but Logic already has MIDI FX slots, and it would double the interface. Items 21, 24, 33 and 39 cover most of the value.
- **More modes.** Four is right. New ideas should be things an Act can do.
- **Neural generation.** Heavy, hard to repeat exactly, and against the character of the plugin.
- **Full MPE editing**, for now. Item 28 gives most of the expression.
- **More condition types on the main menu.** It's long already. Items 21, 22 and 32 do more with less.

---

## Suggested order

| Release | Theme | Items |
|---|---|---|
| 1 | **Belongs in Logic** | 9, 10, 11, 12, 16 |
| 2 | **Simple surface** | 1, 2, 3, 4, 8 |
| 3 | **Layers** | 17, 18, 65 |
| 4 | **Steps that move** | 20, 21, 23, 25, 31 |
| 5 | **Nothing gets lost** | 13, 14, 15 |
| 6 | **Patterns that develop** | 32, 34, 35, 38 |
| 7 | **Arrange and perform** | 58, 60, 62, 63 |

Release 1 comes first because it's mostly small and fixes real gaps. Release 2 comes before the big features so they have somewhere to go. Layers comes before the step features because it changes where the engine keeps its counters, and doing it afterwards would mean doing that work twice.

### Technical notes for whoever builds it

- `GridStep` is fixed at 80 bytes and a Project is about 538 KB. Items 20 to 28 need sparse side tables per Act, not new step fields.
- Items 20, 27, 36 and 39 depend on the pass count. Decide once how they behave when Logic's cycle wraps, using the existing `loopRestartsTrigs` choice.
- Item 38 extends `applyTransportMode` and must go through `actTransport`, so split steps keep working.
- Every playback feature needs a case in `checkExportMatches`.
- For 17, turn the single-copy state in `Sequencer.h` (anchors, step counters, arp position, CC history) into one struct per layer first, with no change in behaviour, and let the existing tests prove it.

---

## Sources and confidence

**Read directly**
- Logic routing: [Apple, Route MIDI internally](https://support.apple.com/en-gb/guide/logicpro/lgcp1efa7c4d/mac)
- Cirklon: [aux event list](http://wiki.sequentix.com/index.php?title=Aux_events), [manual v1.08](https://archive.org/stream/synthmanual_Cirklon_owners_manual_V1.08/Cirklon_owners_manual_V1.08_djvu.txt) (an older version, read in part)
- Hapax: [manual](https://squarp.net/hapax/manual/), [patterns and follow actions](https://squarp.net/hapax/manual/modepattern/), [chords](https://squarp.net/hapax/manual/modelive/), [firmware 2.0](https://synthanatomy.com/2024/01/squarp-instruments-hapax-2-0-new-firmware-with-a-creative-feature-boost.html) (search summary only)
- Hermod+: [sequences](https://squarp.net/hermodplus/manual/modesequence/), [effects](https://squarp.net/hermodplus/manual/modeeffects/)
- OXI One MKII: [firmware 2.0](https://synthanatomy.com/2026/05/oxi-one-mkii-hardware-sequencer-gets-major-feature-upgrade.html), [October 2026 update](https://www.matrixsynth.com/2026/10/oxi-one-and-coral-updates-brooklyn.html)
- [Latronic Notron](https://www.soundonsound.com/reviews/latronic-notron), [Genoqs Octopus](https://www.soundonsound.com/reviews/genoqs-octopus), [Genoqs Nemo](https://www.soundonsound.com/reviews/genoqs-nemo), [Five12 Vector](https://www.soundonsound.com/reviews/five12-vector-mkii-jack-expander), [Zyklus MPS](https://www.muzines.co.uk/articles/zyklus-midi-performance-system/1058)

**From search summaries only, so check before copying details**
- [Metropolix](https://intellijel.com/shop/eurorack/metropolix/), [Frap Tools USTA](https://kmraudio.com/products/frap-tools-usta), [Eloquencer](https://www.perfectcircuit.com/winter-modular-eloquencer-sequencer.html), [Digitone II](https://www.soundonsound.com/reviews/elektron-digitone-ii), [Elektron neighbour condition](https://www.elektronauts.com/t/trying-to-wrap-my-head-around-nei-trig-conditions/173080)
- [Triadex Muse](https://till.com/articles/muse/), [XronoMorph](https://nime.org/proc/milne2016), [Meadowphysics](https://monome.org/docs/meadowphysics/), [Nodal](https://en.wikipedia.org/wiki/Nodal_(software)), [Orca](https://github.com/hundredrabbits/Orca), [Bitwig Dribble](https://www.bitwig.com/stories/bitwig-studio-4-1-166/), [original OXI One, firmware 3](https://www.synthanatomy.com/2022/11/oxi-instruments-one-3-0-new-firmware-turns-the-sequencer-in-a-generative-playground.html)

**From general knowledge, not looked up:** Elektron's parameter-lock gesture and its save-and-reload.

**Not confirmed:** Cirklon's accumulator limits came from a summary, and I found no probability feature in the parts of its manual I read. OXI doesn't explain exactly how DOMINO's triggers map to notes. I found nothing usable on the NDLR, NerdSEQ or Schrittmacher.

**About Grid Theory itself:** the limits described here come from reading the v0.20.0 source and rendering the interface. I haven't run it in Logic. Sources for ↩ items are in the earlier report.
