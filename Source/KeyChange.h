// KeyChange.h
//
// A Block or Song cell can move everything that plays under it to another key,
// another scale, or both. The change is made at the very end of a note's way
// out, on what would have sounded, so chords, bass and melody stay together.
//
// The notes are read in the key and scale the music is written in: the chord
// track's when there is one, otherwise the Act's own. Pure and allocation-free,
// shared by the Sequencer and the MIDI export.

#pragma once

#include "ScaleUtil.h"
#include "SeqHelpers.h"

namespace gridtheory
{

struct KeyChange
{
    bool  on = false;
    int   fromKey = 0, toKey = 0;
    Scale fromScale = Scale::Major, toScale = Scale::Major;

    // How far the key itself moves: the short way, -5..+6.
    int shift() const
    {
        const int d = ((toKey - fromKey) % 12 + 12) % 12;
        return d > 6 ? d - 12 : d;
    }

    int apply (int pitch) const
    {
        if (! on) return pitch;
        if (toScale == fromScale) return pitch + shift();
        const auto from = scaleDefinition (fromScale), to = scaleDefinition (toScale);
        const int  rel  = ((pitch - fromKey) % 12 + 12) % 12;
        const int  base = pitch - rel + shift();       // the key note below, moved
        if (from.count == to.count)
        {
            // The same step of the other scale; a note between two steps
            // keeps its distance to the one below.
            int d = 0;
            while (d + 1 < from.count && from.steps[d + 1] <= rel) ++d;
            return base + to.steps[d] + (rel - from.steps[d]);
        }
        // Scales of different sizes: the nearest note there is, down on a tie.
        for (int n = 0; n < 12; ++n)
            for (int s : { -n, n })
                for (int i = 0; i < to.count; ++i)
                    if (to.steps[i] == ((rel + s) % 12 + 12) % 12) return base + rel + s;
        return base + rel;
    }
};

inline KeyChange keyChangeFor (const Project& p, const Act& act, const PLockResolved& outer)
{
    KeyChange k;
    if (outer.newKey < 0 && outer.newScale < 0) return k;
    const Act& written = p.chordTrackAct >= 0 && p.chordTrackAct < (int) p.acts.size()
                       ? p.acts[(size_t) p.chordTrackAct] : act;
    k.fromKey   = juce::jlimit (0, 11, written.key);
    k.fromScale = written.scale;
    k.toKey     = outer.newKey   >= 0 ? outer.newKey   : k.fromKey;
    k.toScale   = outer.newScale >= 0 ? (Scale) outer.newScale : k.fromScale;
    k.on = k.toKey != k.fromKey || k.toScale != k.fromScale;
    return k;
}

} // namespace gridtheory
