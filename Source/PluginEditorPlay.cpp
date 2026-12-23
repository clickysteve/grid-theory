// PluginEditorPlay.cpp
//
// The editor's side of putting material in by hand: tapping a rhythm, playing
// new pitches over the one there, and growing an Act from what it holds. The
// musical part is in NewMaterial.h.

#include "PluginEditor.h"
#include "ActVoices.h"
#include "NewMaterial.h"
#include "SeqHelpers.h"

using namespace gridtheory;

// ---------------------------------------------------------------------------
// Tap a rhythm / play new pitches
//
// Both listen to the notes the record button would get (Sequencer::
// recordArmed), so they are heard while you play them. Nothing is written
// until the end, as one undo step.
// ---------------------------------------------------------------------------

void GridTheoryEditor::startTap (Tap::What what)
{
    cancelTap();
    if (isModPageVisible()) return;
    auto& seq = processor.getSequencer();
    if (seq.isRecordArmed()) setRecordArmed (false);
    const int ai = juce::jlimit (0, (int) processor.getProject().acts.size() - 1, processor.getCurrentActIndex());
    const auto& a = processor.getProject().acts[(size_t) ai];
    const bool drum = a.mode == Mode::Drum;
    if (a.mode == Mode::Arp || a.mode == Mode::Chord || (drum && (what == Tap::What::Pitches || a.drum.lanes.empty()))) return;

    tap = {};
    tap.act = ai;
    tap.mode = a.mode;
    juce::String target;
    if (what == Tap::What::Pitches)
    {
        tap.wanted = (int) stepsWithNotes (a).size();
        if (tap.wanted == 0) { actGrid.flash ("There is no rhythm here yet to play new pitches over"); return; }
    }
    else if (drum)
    {
        // The selected note's drum, or the first one.
        const auto f = actGrid.getFocus();
        const auto& lanes = a.drum.lanes;
        size_t li = 0;
        if (f.step >= 0 && f.noteIdx >= 0 && f.noteIdx < (int) a.steps[(size_t) f.step].notes.size())
            for (size_t i = 0; i < lanes.size(); ++i)
                if (lanes[i].midiNote == a.steps[(size_t) f.step].notes[(size_t) f.noteIdx].pitch) li = i;
        tap.drumNote = lanes[li].midiNote;
        target = " for " + lanes[li].name;
    }
    tap.what = what;
    tap.lastInput = juce::Time::getMillisecondCounterHiRes();

    Sequencer::RecordEvent old[128];            // whatever was still waiting is not for us
    while (seq.popRecordEvents (old, 128) > 0) {}
    seq.setRecordArmed (true);
    actGrid.flash (what == Tap::What::Rhythm
                       ? "Tap the rhythm" + target + ": click here in time, or play any MIDI key" + (seq.isPlaying() ? "" : ". The first tap is step 1") + ". Right-click stops."
                       : "Play " + juce::String (tap.wanted) + " new pitches, one after the other. Right-click stops.",
                   true);
    grabKeyboardFocus();
}

void GridTheoryEditor::cancelTap()
{
    if (tap.what == Tap::What::Off) return;
    tap.what = Tap::What::Off;
    processor.getSequencer().setRecordArmed (false);
    actGrid.flash ({});
}

double GridTheoryEditor::tapPosition (double eventPos, bool playing) const
{
    if (playing) return eventPos;
    // Standing still: steps since the first tap, at the last tempo heard.
    const auto& a = processor.getProject().acts[(size_t) tap.act];
    const double msPerStep = 240000.0 / juce::jmax (20.0, processor.getSequencer().getLastKnownBpm()) / juce::jmax (1, a.seqRateDivision);
    return tap.taps.empty() ? 0.0 : (juce::Time::getMillisecondCounterHiRes() - tap.firstMs) / msPerStep;
}

void GridTheoryEditor::tapOnce (double pos, bool playing, float velocity, int pitch)
{
    const auto& a = processor.getProject().acts[(size_t) tap.act];
    tap.lastInput = juce::Time::getMillisecondCounterHiRes();
    if (tap.taps.empty())
    {
        tap.playing  = playing;
        tap.firstPos = pos;
        tap.firstMs  = tap.lastInput;
    }
    const int len  = actLength (a);
    const int near = (int) std::floor (pos + 0.5);
    tap.taps.push_back ({ playing ? juce::jlimit (0, len - 1, rhythmStepAt (a, near)) : near % len, velocity, 0 });
    tap.open.push_back ({ pitch, pos, (int) tap.taps.size() - 1 });
    actGrid.flash (juce::String ((int) tap.taps.size()) + (tap.taps.size() == 1 ? " tap" : " taps")
                       + ". Right-click when you are done.", true);
}

// Called from the timer: notes that came in, and the end of the loop.
void GridTheoryEditor::drainTaps()
{
    auto& seq = processor.getSequencer();
    if (processor.getCurrentActIndex() != tap.act || ! seq.isRecordArmed()
        || processor.getProject().acts[(size_t) tap.act].mode != tap.mode) { cancelTap(); return; }

    const double now = juce::Time::getMillisecondCounterHiRes();
    const bool   playing = seq.isPlaying() && seq.getActiveActIndex() == tap.act;
    if (tap.keyDown && ! juce::KeyPress::isKeyCurrentlyDown ('T')) tap.keyDown = false;

    Sequencer::RecordEvent evs[128];
    const int n = seq.popRecordEvents (evs, 128);
    for (int i = 0; i < n; ++i)
    {
        const auto& e = evs[i];
        const int pitch = juce::jlimit (0, 127, e.pitch);
        if (tap.what == Tap::What::Pitches)
        {
            if (! e.noteOn) continue;
            // Keys struck together are one chord.
            const bool together = tap.mode == Mode::Poly && ! tap.groups.empty() && now - tap.lastInput < 60.0;
            if (together) tap.groups.back().push_back (pitch);
            else if ((int) tap.groups.size() < tap.wanted) { tap.groups.push_back ({ pitch }); tap.lastInput = now; }
            actGrid.flash (juce::String ((int) tap.groups.size()) + " of " + juce::String (tap.wanted)
                               + ". Right-click to stop there and keep the rest.", true);
            continue;
        }
        const bool live = e.playing && e.act == tap.act;
        const double pos = tapPosition (e.stepPos, live);
        if (e.noteOn) { tapOnce (pos, live, juce::jlimit (0.05f, 1.0f, e.velocity), pitch); continue; }
        for (auto& o : tap.open)
            if (o.pitch == pitch)
            {
                tap.taps[(size_t) o.tap].length = juce::jlimit (1, 64, (int) std::lround (pos - o.from));
                o.pitch = -2;
            }
    }

    if (tap.what == Tap::What::Pitches)
    {
        if ((int) tap.groups.size() == tap.wanted && now - tap.lastInput > 90.0) finishTap();
        else if (now - tap.lastInput > 30000.0) cancelTap();
        return;
    }
    if (tap.taps.empty()) { if (now - tap.lastInput > 30000.0) cancelTap(); return; }

    // Once round from the first tap, or the transport changed under it.
    const auto& a = processor.getProject().acts[(size_t) tap.act];
    const double pos = tapPosition (seq.getActStepPos(), tap.playing);
    if (tap.playing != playing || pos < tap.firstPos - 0.5 || pos >= tap.firstPos + actLength (a) - 0.5) finishTap();
}

void GridTheoryEditor::finishTap()
{
    const auto done = tap;
    cancelTap();
    if (done.what == Tap::What::Rhythm && ! done.taps.empty())
        transformAct (done.act, guarded ([done] (Act& a) { applyTappedRhythm (a, done.taps, done.drumNote); }, false), nullptr, nullptr);
    else if (done.what == Tap::What::Pitches && ! done.groups.empty())
        transformAct (done.act, guarded ([done] (Act& a) { applyPlayedPitches (a, done.groups); }, false), nullptr, nullptr);
    else return;
    actGrid.scrollToShowNotes();
    refreshInspector();
}

// The mouse does it all too, since the host can keep the keys for itself.
bool GridTheoryEditor::tapMouse (const juce::MouseEvent& e)
{
    if (tap.what == Tap::What::Off) return false;
    if (e.mods.isPopupMenu())
    {
        if (tap.taps.empty() && tap.groups.empty()) cancelTap(); else finishTap();
        return true;
    }
    if (tap.what != Tap::What::Rhythm) return false;
    auto& seq = processor.getSequencer();
    const bool live = seq.isPlaying() && seq.getActiveActIndex() == tap.act;
    tapOnce (tapPosition (seq.getActStepPos(), live), live, 0.8f, -1);
    return true;
}

// T, Return and Escape while tapping. False = not ours.
bool GridTheoryEditor::tapKey (const juce::KeyPress& k)
{
    if (tap.what == Tap::What::Off) return false;
    if (k.isKeyCode (juce::KeyPress::escapeKey)) { cancelTap(); return true; }
    if (k.isKeyCode (juce::KeyPress::returnKey)) { finishTap(); return true; }
    if (k.getKeyCode() == 'T' && tap.what == Tap::What::Rhythm)
    {
        if (tap.keyDown) return true;           // it repeats while it is held
        tap.keyDown = true;
        auto& seq = processor.getSequencer();
        const bool live = seq.isPlaying() && seq.getActiveActIndex() == tap.act;
        tapOnce (tapPosition (seq.getActStepPos(), live), live, 0.8f, -1);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Continue
// ---------------------------------------------------------------------------

void GridTheoryEditor::continueAct (int actIdx, int times)
{
    auto& acts = processor.getProject().acts;
    if (actIdx < 0 || actIdx >= (int) acts.size() || processor.getCurrentActIndex() != actIdx) return;
    auto& act = acts[(size_t) actIdx];
    if (! canContinue (act, times)) return;
    processor.pushUndoSnapshot();

    // Copied and grown outside the state lock, then swapped in, as in
    // splitCurrentAct.
    auto work = std::make_unique<Act>();
    {
        ScopedStateLock sl (processor.getStateLock());
        *work = act;
    }
    const bool ok = continuePattern (*work, times, (juce::uint32) juce::Random::getSystemRandom().nextInt());
    if (ok)
    {
        ScopedStateLock sl (processor.getStateLock());
        std::swap (act.steps, work->steps);
        std::swap (act.drum,  work->drum);
        act.ccLanes   = work->ccLanes;
        act.length    = work->length;
        act.pageCount = work->pageCount;
    }
    actGrid.clearSelection();
    actGrid.clearFocus();
    refreshScaleAndKeyButtons();
    refreshInspector();
    refreshGenPanel();
    actGrid.repaint();
    processor.markStateDirty();
}
