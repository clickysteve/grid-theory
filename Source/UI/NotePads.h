// NotePads.h
//
// How every view draws a note: a solid pad as tall as the note is loud, cut
// into one slice per repeat, hollow when it may not play. Also the words that
// go with it.

#pragma once

#include <JuceHeader.h>
#include "../PatternEdit.h"
#include "../StepExplain.h"
#include "Theme.h"

namespace gridtheory::ui
{

struct PadLook
{
    juce::Colour colour;
    bool  hollow = false;
    bool  drum   = true;        // drums: height is the level; else never under a third
    float radius = 0.0f;
};

inline void drawPads (juce::Graphics& g, juce::Rectangle<float> box, const GridStep& s, const Note& n, int total, const PadLook& look)
{
    total = juce::jlimit (1, 64, total);
    const float gap = total > 1 ? juce::jlimit (1.0f, 4.0f, box.getWidth() / (float) total * 0.16f) : 0.0f;
    g.setColour (look.colour);
    for (int i = 0; i < total; ++i)
    {
        const auto  hit = ratchetShapeAt (s, i, total);
        const float amp = juce::jlimit (0.0f, 1.0f, n.velocity * hit.velScale);
        const float h   = juce::jmax (juce::jmin (3.0f, box.getHeight()), box.getHeight() * (look.drum ? amp : 0.35f + 0.65f * amp));
        const float x0  = box.getX() + (float) hit.start * box.getWidth();
        const float x1  = juce::jmax (x0 + 1.0f, x0 + (float) hit.length * box.getWidth() - (i + 1 < total ? gap : 0.0f));
        // Whole pixels: these are solid blocks, a blurred edge would show.
        const auto r = juce::Rectangle<float>::leftTopRightBottom (std::round (x0), std::round (box.getBottom() - h),
                                                                   juce::jmax (std::round (x0) + 1.0f, std::round (x1)), std::round (box.getBottom()));
        const float line = juce::jlimit (1.5f, 4.0f, box.getWidth() / 24.0f);
        if (look.hollow && r.getWidth() > 6.0f && r.getHeight() > 5.0f)
        {
            if (look.radius > 0.0f) g.drawRoundedRectangle (r.reduced (line * 0.5f), look.radius, line);
            else                    g.drawRect (r, std::round (juce::jmax (2.0f, line)));
        }
        else if (look.radius > 0.0f) g.fillRoundedRectangle (r, juce::jmin (look.radius, r.getWidth() * 0.5f));
        else                         g.fillRect (r);
    }
}

// "Kick, step 5: 4 repeats, building up, velocity 80, 50% of the time"
inline juce::String noteWords (const Act& act, int step, int pitch)
{
    const auto& s = act.steps[(size_t) juce::jlimit (0, 63, step)];
    juce::String who;
    if (act.mode == Mode::Drum)
    {
        const int l = drumLaneIndexForPitch (act, pitch);
        who = l >= 0 ? act.drum.lanes[(size_t) l].name : explain::pitchName (pitch);
    }
    else who = explain::pitchName (pitch);
    juce::String t = who + ", step " + juce::String (step + 1) + ": ";
    const int i = noteIndexAt (s, pitch);
    if (i < 0) return t + "empty";
    const auto& n = s.notes[(size_t) i];
    const int r = noteRepeats (act.mode, s, n);
    juce::StringArray w;
    if (r > 1) w.add (juce::String (r) + " repeats");
    if (r > 1 && s.ratchetFade != 0) w.add (s.ratchetFade > 0 ? "building up" : "dying away");
    w.add ("velocity " + juce::String (juce::roundToInt (n.velocity * 127.0f)));
    if (n.lengthSteps > 1 && act.mode != Mode::Drum) w.add (juce::String (n.lengthSteps) + " steps long");
    if (n.probability < 0.995f) w.add (juce::String (juce::roundToInt (n.probability * 100.0f)) + "% of the time");
    if (const auto when = explain::when (s.trig, &act); when.isNotEmpty()) w.add (when);
    if (s.muted) w.add ("muted");
    return t + w.joinIntoString (", ");
}

} // namespace gridtheory::ui
