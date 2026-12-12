// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pf/cubes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <utility>

namespace pf {

namespace {

double linTrilerp(double c000, double c100, double c010, double c110, double c001, double c101, double c011,
                  double c111, double x, double y, double z) noexcept HBA_NONBLOCKING {
    const double l00 = c000 * (1.0 - x) + c100 * x;
    const double l10 = c010 * (1.0 - x) + c110 * x;
    const double l01 = c001 * (1.0 - x) + c101 * x;
    const double l11 = c011 * (1.0 - x) + c111 * x;
    const double f0 = l00 * (1.0 - y) + l10 * y;
    const double f1 = l01 * (1.0 - y) + l11 * y;
    return f0 * (1.0 - z) + f1 * z;
}

// Fast zero-trig continuous-time L4 passband gain estimator using moderated Q
// (<= 2.2) so passband auto-makeup stays 100% smooth as high-Q poles sweep
// across frequency, while mathematically preventing cumulative dipole shelf blowups.
double estimatePassbandGain(const std::array<SectionSpec, kNumStages>& stages, int activeStages,
                            int topology) noexcept HBA_NONBLOCKING {
    constexpr std::array<double, 13> kProbes{75.0,   115.0,  175.0,  270.0,  415.0,  640.0,  980.0,
                                             1500.0, 2300.0, 3550.0, 5450.0, 8400.0, 12500.0};
    const int n = std::clamp(activeStages, 1, kNumStages);
    const double invSqrtN = 1.0 / std::sqrt(static_cast<double>(n));

    // The thirteen probes share each section's pole, damping and numerator.
    struct Stage {
        double fp, kp, r, norm, kz, g;
    };
    std::array<Stage, kNumStages> coefficients{};
    for (int i = 0; i < n; ++i) {
        const auto& s = stages[static_cast<std::size_t>(i)];
        auto& c = coefficients[static_cast<std::size_t>(i)];
        c.fp = static_cast<double>(s.poleHz);
        c.kp = 1.0 / std::min(static_cast<double>(s.poleQ), 2.2);
        if (topology == 2) {
            c.g = std::sqrt(c.kp);
        } else {
            c.r = static_cast<double>(s.zeroHz) / c.fp;
            c.norm = 1.0 / std::max(0.25, c.r);
            c.kz = 1.0 / std::min(static_cast<double>(s.zeroQ), 2.2);
        }
    }

    auto stageEval = [](double hz, const Stage& c) noexcept HBA_NONBLOCKING {
        const double w = hz / c.fp;
        const double w2 = w * w;
        const double nRe = c.norm * (c.r * c.r - w2);
        const double nIm = c.norm * (c.r * c.kz * w);
        const double dRe = 1.0 - w2;
        const double dIm = c.kp * w;
        const double dMag2 = std::max(dRe * dRe + dIm * dIm, 1.0e-18);
        return std::pair{(nRe * dRe + nIm * dIm) / dMag2, (nIm * dRe - nRe * dIm) / dMag2};
    };

    auto stageBpEval = [](double hz, const Stage& c) noexcept HBA_NONBLOCKING {
        const double w = hz / c.fp;
        const double nIm = c.g * w;
        const double dRe = 1.0 - w * w;
        const double dIm = c.kp * w;
        const double dMag2 = std::max(dRe * dRe + dIm * dIm, 1.0e-18);
        return std::pair{(nIm * dIm) / dMag2, (nIm * dRe) / dMag2};
    };

    double sumMag4 = 0.0;
    for (double hz : kProbes) {
        double tRe = 1.0, tIm = 0.0;
        if (topology == 0) {
            for (int i = 0; i < n; ++i) {
                const auto [hRe, hIm] = stageEval(hz, coefficients[static_cast<std::size_t>(i)]);
                const double nr = tRe * hRe - tIm * hIm;
                const double ni = tRe * hIm + tIm * hRe;
                tRe = nr;
                tIm = ni;
            }
        } else if (topology == 2) {
            tRe = 0.0;
            tIm = 0.0;
            for (int i = 0; i < n; ++i) {
                const auto [hRe, hIm] = stageBpEval(hz, coefficients[static_cast<std::size_t>(i)]);
                const double sgn = (i & 1) == 0 ? invSqrtN : -invSqrtN;
                tRe += sgn * hRe;
                tIm += sgn * hIm;
            }
        } else {
            double aRe = 1.0, aIm = 0.0, bRe = 1.0, bIm = 0.0;
            for (int i = 0; i < n; ++i) {
                const auto [hRe, hIm] = stageEval(hz, coefficients[static_cast<std::size_t>(i)]);
                if ((i & 1) == 0) {
                    const double nr = aRe * hRe - aIm * hIm;
                    const double ni = aRe * hIm + aIm * hRe;
                    aRe = nr;
                    aIm = ni;
                } else {
                    const double nr = bRe * hRe - bIm * hIm;
                    const double ni = bRe * hIm + bIm * hRe;
                    bRe = nr;
                    bIm = ni;
                }
            }
            tRe = 0.5 * (aRe + bRe);
            tIm = 0.5 * (aIm + bIm);
        }
        const double mag2 = tRe * tRe + tIm * tIm;
        sumMag4 += mag2 * mag2;
    }
    const double meanMag4 = sumMag4 / static_cast<double>(kProbes.size());
    return std::pow(std::max(meanMag4, 1.0e-16), 0.25);
}

} // namespace

ResolvedLattice resolveLattice(int cubeIndex, float morphX, float morphY, float morphZ, float freqSemitones,
                               float resAmount, float transform, float stereoOffsetSt, const ImprintData* imprint,
                               int activeStages, int topology) noexcept HBA_NONBLOCKING {
    PreparedCube cube;
    cube.prepare(cubeIndex, imprint);
    return cube.resolve(morphX, morphY, morphZ, freqSemitones, resAmount, transform, stereoOffsetSt, activeStages,
                        topology);
}

void PreparedCube::prepare(int cubeIndex, const ImprintData* imprint) noexcept HBA_NONBLOCKING {
    const int ci = std::clamp(cubeIndex, 0, kNumCubes - 1);
    const CubeSpec& cube = cubeAt(ci);
    for (int i = 0; i < kNumCorners; ++i) {
        const auto index = static_cast<std::size_t>(i);
        const auto& src = ci == kNumCubes - 1 && imprint != nullptr && imprint->slotEnabled(i) ? imprint->slotCorner(i)
                                                                                               : cube.corners[index];
        auto& dst = corners_[index];
        dst.makeupDb = src.makeupDb;
        for (std::size_t stage = 0; stage < kNumStages; ++stage) {
            const auto& s = src.stages[stage];
            dst.stages[stage] = {std::log(static_cast<double>(s.poleHz)), std::log(static_cast<double>(s.poleQ)),
                                 std::log(static_cast<double>(s.zeroHz)), std::log(static_cast<double>(s.zeroQ))};
        }
    }
}

ResolvedLattice PreparedCube::resolve(float morphX, float morphY, float morphZ, float freqSemitones, float resAmount,
                                      float transform, float stereoOffsetSt, int activeStages, int topology,
                                      ResolvedLattice* opposite) const noexcept HBA_NONBLOCKING {
    const double x = std::clamp(static_cast<double>(morphX), 0.0, 1.0);
    const double y = std::clamp(static_cast<double>(morphY), 0.0, 1.0);
    const double z = std::clamp(static_cast<double>(morphZ), 0.0, 1.0);

    const double clampedRes = std::clamp(static_cast<double>(resAmount), 0.0, 1.0);
    // Smooth resonance span from broad (0.30x) up to singing self-oscillating Q (4.6x, clamped <= 45).
    const double resScale = 0.30 * std::pow(15.3, clampedRes);
    const double xform = std::clamp(static_cast<double>(transform), -1.0, 1.0);

    ResolvedLattice out;
    const double cornerMakeupDb =
        linTrilerp(corners_[0].makeupDb, corners_[1].makeupDb, corners_[2].makeupDb, corners_[3].makeupDb,
                   corners_[4].makeupDb, corners_[5].makeupDb, corners_[6].makeupDb, corners_[7].makeupDb, x, y, z);

    const double xformExp = 1.0 + 0.85 * xform;
    const double xformPow = std::exp2(0.35 * xform);
    const double freqMulEven =
        std::exp2((static_cast<double>(freqSemitones) + static_cast<double>(stereoOffsetSt)) / 12.0);
    const double freqMulOdd =
        std::exp2((static_cast<double>(freqSemitones) - static_cast<double>(stereoOffsetSt)) / 12.0);

    for (std::size_t s = 0; s < kNumStages; ++s) {
        const auto interpolate = [&](double Section::* field) noexcept HBA_NONBLOCKING {
            return std::exp(linTrilerp(corners_[0].stages[s].*field, corners_[1].stages[s].*field,
                                       corners_[2].stages[s].*field, corners_[3].stages[s].*field,
                                       corners_[4].stages[s].*field, corners_[5].stages[s].*field,
                                       corners_[6].stages[s].*field, corners_[7].stages[s].*field, x, y, z));
        };
        const auto pf = interpolate(&Section::poleHz);
        const auto pq = interpolate(&Section::poleQ);
        const auto zf = interpolate(&Section::zeroHz);
        const auto zq = interpolate(&Section::zeroQ);

        // Alternating binaural spread: even stages shift +stereoOffsetSt, odd stages -stereoOffsetSt,
        // creating balanced L/R spectral energy and wide 3D Z-plane immersion.
        const bool even = (s & 1u) == 0u;
        const double ratio = zf / std::max(pf, 20.0);
        const double warpedRatio = std::pow(ratio, xformExp) * xformPow;
        const double finalPoleQ = std::clamp(pq * resScale, 0.55, 45.0);
        const double finalZeroQ = std::clamp(zq * (0.55 + 0.75 * clampedRes), 0.55, 24.0);

        const auto section = [&](double freqMul) noexcept HBA_NONBLOCKING {
            const double finalPoleHz = std::clamp(pf * freqMul, 30.0, 18500.0);
            const double finalZeroHz = std::clamp(finalPoleHz * warpedRatio, 30.0, 19500.0);
            return SectionSpec{static_cast<float>(finalPoleHz), static_cast<float>(finalPoleQ),
                               static_cast<float>(finalZeroHz), static_cast<float>(finalZeroQ)};
        };
        out.stages[s] = section(even ? freqMulEven : freqMulOdd);
        if (opposite != nullptr)
            opposite->stages[s] = section(even ? freqMulOdd : freqMulEven);
    }

    // Analytical passband auto-makeup keeps every cube, corner, topology, stage count,
    // and user WAV imprint loudness-calibrated without high-Q sweep ripple.
    const double maxBoost = (topology == 2) ? 3.2 : 2.0; // +10 dB cap for Parallel bandpass, +6 dB Serial/Hybrid
    const double resTrimDb = (topology == 2 ? -2.2 : -4.8) * std::max(0.0, clampedRes - 0.38);
    const double fineTrim = std::pow(10.0, (std::clamp(cornerMakeupDb, -6.0, 6.0) + resTrimDb) / 20.0);
    const auto makeup = [&](ResolvedLattice& channel) noexcept HBA_NONBLOCKING {
        const double passbandEst = estimatePassbandGain(channel.stages, activeStages, topology);
        const double autoGain = std::clamp(1.0 / std::max(passbandEst, 1.0e-5), 1.0e-5, maxBoost);
        channel.makeupLinear = static_cast<float>(autoGain * fineTrim);
    };
    makeup(out);
    if (opposite != nullptr)
        makeup(*opposite);
    return out;
}

} // namespace pf
