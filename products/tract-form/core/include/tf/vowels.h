// Formant data for the tract.
#pragma once

#include <array>

namespace tf {

inline constexpr int kFormantCount = 5;

struct Vowel {
    std::array<float, kFormantCount> hz;
    std::array<float, kFormantCount> gainDb;
    std::array<float, kFormantCount> bandwidthHz;
};

// Order matches choices::vowel: a, æ, e, i, o, u.
// Formant frequencies and bandwidths follow vocal-tract models (Csound / Peterson & Barney);
// upper-formant gains are voiced for bass synthesis so F2-F5 stay present and never hollow out the mids.
inline constexpr std::array<Vowel, 6> kVowels { {
    { { 600, 1040, 2250, 2450, 2750 }, { 0, -4, -5, -6, -11 }, { 60, 70, 110, 120, 130 } },
    { { 660, 1720, 2410, 3300, 3750 }, { 0, -3, -5, -8, -11 }, { 70, 90, 110, 130, 140 } },
    { { 400, 1620, 2400, 2800, 3100 }, { 0, -4, -4, -6, -10 }, { 40, 80, 100, 120, 120 } },
    { { 250, 1750, 2600, 3050, 3340 }, { 0, -8, -5, -8, -12 }, { 60, 90, 100, 120, 120 } },
    { { 400, 750, 2400, 2600, 2900 }, { 0, -5, -9, -10, -13 }, { 40, 80, 100, 120, 120 } },
    { { 350, 600, 2400, 2675, 2950 }, { 0, -8, -11, -11, -13 }, { 40, 80, 100, 120, 120 } },
} };

}
