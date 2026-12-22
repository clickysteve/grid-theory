// LinnStrumentLights.h
//
// Shows the focused Act's scale on a LinnStrument: its "main" note lights
// get the scale's pitch classes and its "accent" lights the key's root, or,
// while a chord track plays, the current chord's tones. You play the
// LinnStrument into Grid Theory as usual (through the host); this only
// drives its lights, through a direct MIDI output to the device.
//
// From the LinnStrument firmware's midi.md: settings are NRPNs sent as six
// CCs (99 param MSB, 98 param LSB, 6 value MSB, 38 value LSB, then 101/100
// = 127 to deselect). NRPN 203..214 = Global Main Note Light C..B and
// 215..226 = Global Accent Note Light C..B, value 0 off / 1 on. These write
// into the LinnStrument's ACTIVE note-lights preset, replacing whatever it
// showed; the Settings tab says so.
//
// Pure: plain bytes, unit tested with juce_core.

#pragma once

#include <array>
#include <cstdint>
#include <vector>
#include "../GridTheoryTypes.h"
#include "../ScaleUtil.h"

namespace gridtheory::linnstrument
{

using Msg = std::array<uint8_t, 3>;   // one CC: status, number, value

constexpr int kNrpnMainNoteLightC   = 203;
constexpr int kNrpnAccentNoteLightC = 215;

inline bool isLinnStrumentPort (const juce::String& name)
{
    return name.containsIgnoreCase ("linnstrument");
}

inline void appendNrpn (std::vector<Msg>& out, int channel, int param, int value)
{
    const uint8_t st = (uint8_t) (0xB0 | (juce::jlimit (1, 16, channel) - 1));
    out.push_back ({ st, 99, (uint8_t) ((param >> 7) & 0x7F) });
    out.push_back ({ st, 98, (uint8_t) (param & 0x7F) });
    out.push_back ({ st, 6,  (uint8_t) ((value >> 7) & 0x7F) });
    out.push_back ({ st, 38, (uint8_t) (value & 0x7F) });
    out.push_back ({ st, 101, 127 });
    out.push_back ({ st, 100, 127 });
}

struct NoteLights
{
    std::array<bool, 12> main {};
    std::array<bool, 12> accent {};
    bool operator== (const NoteLights& o) const { return main == o.main && accent == o.accent; }
    bool operator!= (const NoteLights& o) const { return ! (*this == o); }
};

// chordPcs: the chord to accent instead of the root, or nullptr.
inline NoteLights lightsFor (Scale scale, int key, const std::array<bool, 12>* chordPcs)
{
    NoteLights l;
    const auto def = scaleDefinition (scale);
    for (int i = 0; i < def.count; ++i)
        l.main[(size_t) (((def.steps[i] + key) % 12 + 12) % 12)] = true;
    if (chordPcs != nullptr) l.accent = *chordPcs;
    else                     l.accent[(size_t) ((key % 12 + 12) % 12)] = true;
    return l;
}

// NRPNs for every light that differs (all 24 when force).
inline void diffLights (const NoteLights& prev, const NoteLights& next, bool force, int channel,
                        std::vector<Msg>& out)
{
    for (int pc = 0; pc < 12; ++pc)
    {
        if (force || prev.main[(size_t) pc] != next.main[(size_t) pc])
            appendNrpn (out, channel, kNrpnMainNoteLightC + pc, next.main[(size_t) pc] ? 1 : 0);
        if (force || prev.accent[(size_t) pc] != next.accent[(size_t) pc])
            appendNrpn (out, channel, kNrpnAccentNoteLightC + pc, next.accent[(size_t) pc] ? 1 : 0);
    }
}

} // namespace gridtheory::linnstrument
