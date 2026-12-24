// SPDX-License-Identifier: GPL-3.0-or-later
// Powers, sines and magnitudes for loops over a spectrum's bins. A call into the C library keeps a loop from being
// vectorised; these are plain arithmetic with no branch and no call. Their error is a few times 1e-15 of the result at
// most (of 1, for the sines), so a value worked out with them and rounded to float is nearly always the C library's.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <bit>
#include <cmath>
#include <cstdint>

namespace hba::dsp::loop {

// Added and taken away, leaves a double under 2^51 at its nearest whole number, whose two's complement is then in the
// sum's low bits.
inline constexpr double kWhole = 6755399441055744.0; // 1.5 * 2^52

// 2^x for x in [-1000, 1000].
inline double exp2(double x) noexcept HBA_NONBLOCKING {
    const double sum = x + kWhole;
    const double t = (x - (sum - kWhole)) * 0.693147180559945309417;
    // e^t for |t| < 0.347; the first term left out is under 2e-16.
    const double t2 = t * t;
    const double t4 = t2 * t2;
    const double p0 = (1.0 + t) + t2 * (0.5 + t * (1.0 / 6.0));
    const double p4 = (1.0 / 24.0 + t * (1.0 / 120.0)) + t2 * (1.0 / 720.0 + t * (1.0 / 5040.0));
    const double p8 = (1.0 / 40320.0 + t * (1.0 / 362880.0)) + t2 * (1.0 / 3628800.0 + t * (1.0 / 39916800.0));
    const double p = p0 + t4 * (p4 + t4 * (p8 + t4 * (1.0 / 479001600.0)));
    return p * std::bit_cast<double>((std::bit_cast<std::uint64_t>(sum) + 1023u) << 52u);
}

// 10^x for x in [-300, 300].
inline double exp10(double x) noexcept HBA_NONBLOCKING { return exp2(x * 3.32192809488736234787); }

// The amplitude gain of `db` decibels.
inline double dbToGain(double db) noexcept HBA_NONBLOCKING { return exp2(db * 0.166096404744368117394); }

// sin(x) and cos(x) for x in [-pi/2, pi/2].
inline double sinQuarter(double x) noexcept HBA_NONBLOCKING {
    const double z = x * x;
    const double z2 = z * z;
    const double z4 = z2 * z2;
    const double p0 = (-1.0 / 6.0 + z * (1.0 / 120.0)) + z2 * (-1.0 / 5040.0 + z * (1.0 / 362880.0));
    const double p4 =
        (-1.0 / 39916800.0 + z * (1.0 / 6227020800.0)) + z2 * (-1.0 / 1307674368000.0 + z * (1.0 / 355687428096000.0));
    const double p8 = -1.0 / 121645100408832000.0 + z * (1.0 / 51090942171709440000.0);
    return x + x * z * (p0 + z4 * (p4 + z4 * p8));
}

inline double cosQuarter(double x) noexcept HBA_NONBLOCKING {
    const double z = x * x;
    const double z2 = z * z;
    const double z4 = z2 * z2;
    const double p0 = (-0.5 + z * (1.0 / 24.0)) + z2 * (-1.0 / 720.0 + z * (1.0 / 40320.0));
    const double p4 =
        (-1.0 / 3628800.0 + z * (1.0 / 479001600.0)) + z2 * (-1.0 / 87178291200.0 + z * (1.0 / 20922789888000.0));
    const double p8 =
        (-1.0 / 6402373705728000.0 + z * (1.0 / 2432902008176640000.0)) + z2 * (-1.0 / 1124000727777607680000.0);
    return 1.0 + z * (p0 + z4 * (p4 + z4 * p8));
}

// sin(x) for |x| up to 1e7. Pi is taken away in three parts, the first two short enough that their products with a
// whole number of half turns are exact.
inline double sin(double x) noexcept HBA_NONBLOCKING {
    const double sum = x * 0.318309886183790671538 + kWhole;
    const double halfTurns = sum - kWhole;
    const double r =
        ((x - halfTurns * 0x1.921fb54p+1) - halfTurns * 0x1.10b4611p-29) - halfTurns * 0x1.4c4c6628b80dcp-58;
    const std::uint64_t sign = std::bit_cast<std::uint64_t>(sum) << 63u;
    return std::bit_cast<double>(std::bit_cast<std::uint64_t>(sinQuarter(r)) ^ sign);
}

// The magnitude of re + j im: std::hypot without its care for values whose squares leave a double's range, which no
// float's do.
inline double magnitude(double re, double im) noexcept HBA_NONBLOCKING { return std::sqrt(re * re + im * im); }
inline float magnitude(float re, float im) noexcept HBA_NONBLOCKING {
    return static_cast<float>(magnitude(static_cast<double>(re), static_cast<double>(im)));
}

} // namespace hba::dsp::loop
