// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pictures.h"

#include <hba/core/hash.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace cr::ui {

float gridHz(int index) {
    const float u = static_cast<float>(std::clamp(index, 0, kCurvePoints - 1)) / static_cast<float>(kCurvePoints - 1);
    return kFreqAxis.value(u);
}

std::string hzText(double hz) {
    char buf[24];
    if (hz >= 1000.0)
        std::snprintf(buf, sizeof buf, "%.2gk", hz / 1000.0);
    else
        std::snprintf(buf, sizeof buf, "%.0f Hz", hz);
    return buf;
}

std::string dbText(double db, bool plusSign) {
    char buf[24];
    std::snprintf(buf, sizeof buf, plusSign ? "%+.1f dB" : "%.1f dB", db);
    return buf;
}

std::vector<hba::kit::GridLine> xoverDbLines() {
    return {{-24.0f, "-24", false}, {-12.0f, "-12", false}, {0.0f, "0", true}, {12.0f, "+12", false}};
}

std::vector<hba::kit::GridLine> ottDbLines() {
    return {{-72.0f, "-72", false}, {-48.0f, "-48", false}, {-24.0f, "-24", false}, {0.0f, "0", true}};
}

std::vector<hba::kit::GridLine> horizonDbLines() {
    return {{-48.0f, "-48", false}, {-36.0f, "-36", false}, {-24.0f, "-24", false},
            {-12.0f, "-12", false}, {-6.0f, "-6", false},   {0.0f, "0", true}};
}

float spectrumAt(const std::array<float, Visuals::kSpectrumBands>& spectrum, float hz) {
    const float u = kFreqAxis.unit(hz);
    const float pos = std::clamp(u, 0.0f, 1.0f) * static_cast<float>(Visuals::kSpectrumBands - 1);
    const auto i = static_cast<std::size_t>(std::floor(pos));
    const auto j = std::min(i + 1, spectrum.size() - 1);
    const float f = pos - static_cast<float>(i);
    return spectrum[i] + (spectrum[j] - spectrum[i]) * f;
}

namespace {

std::uint64_t hashParams(const Params& p, double sampleRate) {
    hba::core::Fnv1a h;
    for (const auto id : {
             ParamId::dispersion,     ParamId::chirpFocus,    ParamId::chirpSpread,   ParamId::subAnchor,
             ParamId::chirpOrder,     ParamId::chirpPolarity, ParamId::chirpOn,       ParamId::ottDepth,
             ParamId::ottTilt,        ParamId::lowXover,      ParamId::highXover,     ParamId::lowGain,
             ParamId::midGain,        ParamId::highGain,      ParamId::lowDownThresh, ParamId::midDownThresh,
             ParamId::highDownThresh, ParamId::ottDownRatio,  ParamId::lowUpThresh,   ParamId::midUpThresh,
             ParamId::highUpThresh,   ParamId::ottUpRatio,    ParamId::clipDrive,     ParamId::clipThresh,
             ParamId::clipKnee,       ParamId::clipMasking,   ParamId::clipMode,      ParamId::clipMix,
             ParamId::clipOn,         ParamId::clipPostTilt,  ParamId::ceiling,       ParamId::limRelease,
             ParamId::limitOn,        ParamId::latencyMode,
         })
        h.add(p[id]);
    h.add(static_cast<float>(sampleRate));
    return h.value();
}

} // namespace

void fillPictures(Pictures& out, const Params& p, double sampleRate) {
    const double sr = std::max(sampleRate, 8000.0);

    // Stage 1: Dispersive Allpass Chirp
    out.chirpOn = p.on(ParamId::chirpOn);
    out.dispersion = static_cast<double>(p[ParamId::dispersion]);
    out.chirpFocusHz = static_cast<double>(p[ParamId::chirpFocus]);
    out.chirpSpread = static_cast<double>(p[ParamId::chirpSpread]);
    out.subAnchorHz = static_cast<double>(p[ParamId::subAnchor]);
    out.chirpOrderChoice = p.choice(ParamId::chirpOrder);
    out.chirpPlan = law::makeChirpPlan(out.chirpOn, out.dispersion, out.chirpFocusHz, out.chirpSpread, out.subAnchorHz,
                                       out.chirpOrderChoice, p.choice(ParamId::chirpPolarity), sr);

    double peakGd = 0.0;
    for (int i = 0; i < kCurvePoints; ++i) {
        const double hz = static_cast<double>(gridHz(i));
        const double gd = law::chirpGroupDelayMs(hz, out.chirpPlan, sr);
        out.chirpGdMs[static_cast<std::size_t>(i)] = static_cast<float>(gd);
        peakGd = std::max(peakGd, gd);
    }
    out.chirpMaxGdMs = std::max(2.0f, static_cast<float>(std::ceil(peakGd * 1.18)));

    // Stage 2: 3-Band OTT crossovers + upward/downward transfer curves
    out.precisionMode = p.choice(ParamId::latencyMode) == static_cast<int>(LatencyMode::precision);
    out.ottDepth = static_cast<double>(p[ParamId::ottDepth]);
    out.ottTilt = static_cast<double>(p[ParamId::ottTilt]);
    const auto [loHz, hiHz] =
        law::clampCrossovers(static_cast<double>(p[ParamId::lowXover]), static_cast<double>(p[ParamId::highXover]), sr);
    out.lowXoverHz = loHz;
    out.highXoverHz = hiHz;
    out.bandGainDb = {static_cast<double>(p[ParamId::lowGain]), static_cast<double>(p[ParamId::midGain]),
                      static_cast<double>(p[ParamId::highGain])};
    out.bandDownThresh = {static_cast<double>(p[ParamId::lowDownThresh]),
                          static_cast<double>(p[ParamId::midDownThresh]),
                          static_cast<double>(p[ParamId::highDownThresh])};
    out.bandUpThresh = {static_cast<double>(p[ParamId::lowUpThresh]), static_cast<double>(p[ParamId::midUpThresh]),
                        static_cast<double>(p[ParamId::highUpThresh])};
    out.downRatio = static_cast<double>(p[ParamId::ottDownRatio]);
    out.upRatio = static_cast<double>(p[ParamId::ottUpRatio]);

    std::array<double, law::kFirOttTaps> firLow{}, firHigh{};
    if (out.precisionMode) {
        law::designBlackmanHarrisLowpass<law::kFirOttHalf>(firLow, loHz, sr);
        law::designBlackmanHarrisLowpass<law::kFirOttHalf>(firHigh, hiHz, sr);
    }

    for (int i = 0; i < kCurvePoints; ++i) {
        const auto idx = static_cast<std::size_t>(i);
        const double hz = static_cast<double>(gridHz(i));
        for (int b = 0; b < 3; ++b) {
            double mag = 0.0;
            if (out.precisionMode) {
                const double mLo = law::firLowpassMagnitude<law::kFirOttHalf>(firLow, hz, sr);
                const double mHi = law::firLowpassMagnitude<law::kFirOttHalf>(firHigh, hz, sr);
                mag = (b == 0) ? std::abs(mLo) : (b == 1 ? std::abs(mHi - mLo) : std::abs(1.0 - mHi));
            } else {
                mag = law::lr4ThreeBandMag(hz, loHz, hiHz, b, sr);
            }
            const double tiltShift = (b == 0) ? -0.5 * out.ottTilt : (b == 2 ? 0.5 * out.ottTilt : 0.0);
            const double gainDb = out.bandGainDb[static_cast<std::size_t>(b)] + tiltShift;
            const double db = 20.0 * std::log10(std::max(mag, 1.0e-4)) + gainDb;
            out.xoverDb[static_cast<std::size_t>(b)][idx] = static_cast<float>(
                std::clamp(db, static_cast<double>(kXoverFloorDb) - 6.0, static_cast<double>(kXoverCeilDb)));
        }

        const double inDb = static_cast<double>(kOttMinDb) + static_cast<double>(kOttMaxDb - kOttMinDb) *
                                                                 static_cast<double>(i) /
                                                                 static_cast<double>(kCurvePoints - 1);
        for (int b = 0; b < 3; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            const double delta = law::ottBandGainDb(inDb, out.bandDownThresh[ub], out.downRatio, out.bandUpThresh[ub],
                                                    out.upRatio, out.ottDepth, out.bandGainDb[ub], out.ottTilt, b);
            out.ottTransferDb[ub][idx] = static_cast<float>(
                std::clamp(inDb + delta, static_cast<double>(kOttMinDb), static_cast<double>(kOttMaxDb)));
        }
    }

    // Stage 3: 24-Band Bark Perceptual Clipper static transfer
    out.clipOn = p.on(ParamId::clipOn);
    out.clipMode = static_cast<ClipMode>(p.choice(ParamId::clipMode));
    out.clipDriveDb = static_cast<double>(p[ParamId::clipDrive]);
    out.clipThreshDb = static_cast<double>(p[ParamId::clipThresh]);
    out.clipKnee = static_cast<double>(p[ParamId::clipKnee]);
    out.clipMasking = static_cast<double>(p[ParamId::clipMasking]);
    out.clipMix = static_cast<double>(p[ParamId::clipMix]);
    out.clipPostTiltDb = static_cast<double>(p[ParamId::clipPostTilt]);
    for (int i = 0; i < kCurvePoints; ++i) {
        const double x = -1.0 + 2.0 * static_cast<double>(i) / static_cast<double>(kCurvePoints - 1);
        const double wet =
            out.clipOn ? law::evalClipTransfer(x, out.clipMode, out.clipDriveDb, out.clipThreshDb, out.clipKnee) : x;
        const double y = x + (wet - x) * out.clipMix;
        out.clipTransfer[static_cast<std::size_t>(i)] = static_cast<float>(std::clamp(y, -1.0, 1.0));
    }

    // Stage 4: Safety Peak Limiter static transfer
    out.limitOn = p.on(ParamId::limitOn);
    out.ceilingDb = static_cast<double>(p[ParamId::ceiling]);
    out.limReleaseMs = static_cast<double>(p[ParamId::limRelease]);
    for (int i = 0; i < kCurvePoints; ++i) {
        const double inDb = static_cast<double>(kLimMinDb) + static_cast<double>(kLimMaxDb - kLimMinDb) *
                                                                 static_cast<double>(i) /
                                                                 static_cast<double>(kCurvePoints - 1);
        const double outDb = out.limitOn ? law::limiterTransferDb(inDb, out.ceilingDb) : inDb;
        out.limiterTransferDb[static_cast<std::size_t>(i)] =
            static_cast<float>(std::clamp(outDb, static_cast<double>(kLimMinDb), static_cast<double>(kLimMaxDb)));
    }
}

void Pictured::refresh() {
    const double sr = ctx_.model.sampleRate();
    const Params& restP = ctx_.model.restParams();
    const std::uint64_t rh = hashParams(restP, sr);
    if (rh != restHash_) {
        restHash_ = rh;
        fillPictures(rest_, restP, sr);
    }
    const Params playedP = ctx_.model.playedParams();
    const std::uint64_t nh = hashParams(playedP, sr);
    if (nh != nowHash_) {
        nowHash_ = nh;
        fillPictures(now_, playedP, sr);
    }
    Key k;
    k(static_cast<double>(restHash_ % 1000003ull))(static_cast<double>(nowHash_ % 1000003ull));
    key_ = k.asFloat();
}

} // namespace cr::ui
