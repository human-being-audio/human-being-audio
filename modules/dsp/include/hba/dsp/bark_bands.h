// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>

namespace hba::dsp {

inline constexpr int kBarkCount = 24;

// Zwicker 24 critical-band edges (Hz) covering 20 Hz .. 20 kHz.
inline constexpr std::array<double, kBarkCount + 1> kBarkEdgesHz{
    20.0,   100.0,  200.0,  300.0,  400.0,  510.0,  630.0,  770.0,  920.0,  1080.0, 1270.0,  1480.0,  1720.0,
    2000.0, 2320.0, 2700.0, 3150.0, 3700.0, 4400.0, 5300.0, 6400.0, 7700.0, 9500.0, 12000.0, 20000.0,
};

// Zwicker 24 critical-band center frequencies (Hz).
inline constexpr std::array<double, kBarkCount> kBarkCentersHz{
    50.0,   150.0,  250.0,  350.0,  450.0,  570.0,  700.0,  840.0,  1000.0, 1170.0, 1370.0,  1600.0,
    1850.0, 2150.0, 2500.0, 2900.0, 3400.0, 4000.0, 4800.0, 5800.0, 7000.0, 8500.0, 10500.0, 15500.0,
};

} // namespace hba::dsp
