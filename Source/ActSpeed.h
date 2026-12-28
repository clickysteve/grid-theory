// ActSpeed.h
//
// Half speed, double speed: the same steps at another step rate, so nothing in
// the pattern changes and going back is exact. Pure.

#pragma once

#include "SeqHelpers.h"

namespace gridtheory
{

struct ActSpeedChoice { const char* name; int num, den; };
constexpr ActSpeedChoice kActSpeeds[] = { { "Double x2", 2, 1 }, { "Normal", 1, 1 }, { "Half /2", 1, 2 }, { "Quarter /4", 1, 4 } };
constexpr int kNumActSpeeds = 4;

// The step rates the plugin offers (1/n notes; the ones with a 3 are triplets).
inline bool isActRate (int division)
{
    for (int d : { 4, 6, 8, 12, 16, 24, 32, 48 }) if (d == division) return true;
    return false;
}

// Normal is 1/16 (or 1/16T); splitting the steps does not make an Act faster.
inline int rateForSpeed (const Act& act, int choice)     // 0 = there is no such rate
{
    if (choice < 0 || choice >= kNumActSpeeds) return 0;
    const int normal = (act.seqRateDivision % 3 == 0 ? 24 : 16) * gridSplitOf (act);
    const int rate = normal * kActSpeeds[choice].num / kActSpeeds[choice].den;
    return isActRate (rate) ? rate : 0;
}

inline int actSpeed (const Act& act)
{
    for (int i = 0; i < kNumActSpeeds; ++i) if (rateForSpeed (act, i) == act.seqRateDivision) return i;
    return -1;
}

} // namespace gridtheory
