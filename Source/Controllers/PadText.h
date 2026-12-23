// PadText.h
//
// Short words on the 8 x 8 pads, in small letters we draw ourselves: five
// pads high, mostly three wide. The Launchpad's own text scroll fills the
// pads and starts and ends off the edge, so one word took over two seconds.
// Here the word is there at once, waits a moment, slides to its end and is
// gone. Pure, so it is tested without a device (Tests/LaunchpadTests.cpp).

#pragma once

#include <string>
#include "LaunchpadProtocol.h"

namespace gridtheory::launchpad
{

constexpr double kTextHoldMs = 250.0;   // still, at each end
constexpr double kTextPadMs  = 33.0;    // per pad of sliding: one LED refresh

struct Glyph { char ch; int width; const char* rows; };   // five rows, top first

inline const Glyph* glyphFor (char ch)
{
    static const Glyph glyphs[] = {
        { 'A', 3, ".#." "#.#" "###" "#.#" "#.#" }, { 'B', 3, "##." "#.#" "##." "#.#" "##." },
        { 'C', 3, ".##" "#.." "#.." "#.." ".##" }, { 'D', 3, "##." "#.#" "#.#" "#.#" "##." },
        { 'E', 3, "###" "#.." "##." "#.." "###" }, { 'F', 3, "###" "#.." "##." "#.." "#.." },
        { 'G', 3, ".##" "#.." "#.#" "#.#" ".##" }, { 'H', 3, "#.#" "#.#" "###" "#.#" "#.#" },
        { 'I', 1, "#" "#" "#" "#" "#" },           { 'J', 3, "..#" "..#" "..#" "#.#" ".#." },
        { 'K', 3, "#.#" "#.#" "##." "#.#" "#.#" }, { 'L', 3, "#.." "#.." "#.." "#.." "###" },
        { 'M', 5, "#...#" "##.##" "#.#.#" "#...#" "#...#" },
        { 'N', 4, "#..#" "##.#" "#.##" "#..#" "#..#" },
        { 'O', 3, "###" "#.#" "#.#" "#.#" "###" }, { 'P', 3, "##." "#.#" "##." "#.." "#.." },
        { 'Q', 3, "###" "#.#" "#.#" "###" "..#" }, { 'R', 3, "##." "#.#" "##." "#.#" "#.#" },
        { 'S', 3, ".##" "#.." ".#." "..#" "##." }, { 'T', 3, "###" ".#." ".#." ".#." ".#." },
        { 'U', 3, "#.#" "#.#" "#.#" "#.#" "###" }, { 'V', 3, "#.#" "#.#" "#.#" "#.#" ".#." },
        { 'W', 5, "#...#" "#...#" "#.#.#" "##.##" "#...#" },
        { 'X', 3, "#.#" "#.#" ".#." "#.#" "#.#" }, { 'Y', 3, "#.#" "#.#" ".#." ".#." ".#." },
        { 'Z', 3, "###" "..#" ".#." "#.." "###" }, { ' ', 1, "." "." "." "." "." },
        { '1', 2, ".#" "##" ".#" ".#" ".#" },      { '2', 3, "##." "..#" ".#." "#.." "###" },
        { '3', 3, "##." "..#" ".#." "..#" "##." }, { '4', 3, "#.#" "#.#" "###" "..#" "..#" } };
    for (const auto& g : glyphs) if (g.ch == ch) return &g;
    return nullptr;
}

inline int textWidth (const std::string& text)
{
    int w = 0;
    for (char ch : text) if (const auto* g = glyphFor (ch)) w += g->width + 1;
    return juce::jmax (0, w - 1);
}

inline int    textTravel (const std::string& text) { return juce::jmax (0, textWidth (text) - 8); }
inline double textLengthMs (const std::string& text) { return 2.0 * kTextHoldMs + textTravel (text) * kTextPadMs; }

// The word `ms` after it came up, over cleared pads. The buttons round the
// pads keep their lights. False once it is over (the frame is untouched).
inline bool drawText (Frame& f, const std::string& text, double ms, Rgb colour)
{
    if (text.empty() || ms < 0.0 || ms >= textLengthMs (text)) return false;
    const int shift = juce::jlimit (0, textTravel (text), (int) ((ms - kTextHoldMs) / kTextPadMs));
    for (int r = 0; r < 8; ++r)
        for (int c = 0; c < 8; ++c) f[(size_t) padId (r, c)] = {};
    int x = -shift;
    for (char ch : text)
    {
        const auto* g = glyphFor (ch);
        if (g == nullptr) continue;
        for (int r = 0; r < 5; ++r)
            for (int c = 0; c < g->width; ++c)
                if (g->rows[r * g->width + c] == '#' && x + c >= 0 && x + c < 8)
                    f[(size_t) padId (6 - r, x + c)] = colour;
        x += g->width + 1;
    }
    return true;
}

} // namespace gridtheory::launchpad
