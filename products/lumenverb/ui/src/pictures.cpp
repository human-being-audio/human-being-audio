// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pictures.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ap::ui {

float gridHz(int i) {
    const float t = static_cast<float>(i) / static_cast<float>(kCurvePoints - 1);
    return kLowHz * std::pow(kHighHz / kLowHz, t);
}

std::uint64_t Pictured::keyOf(const Params& params) const {
    Key k;
    for (int id = static_cast<int>(ParamId::dvnLength); id <= static_cast<int>(ParamId::subLock); ++id)
        k(static_cast<double>(params[static_cast<ParamId>(id)]));
    k(ctx_.model.sampleRate())(static_cast<double>(ctx_.model.visuals().engine.bpm));
    return k.value();
}

const Pictures& Pictured::get(const Params& params, Cached& cached) {
    const std::uint64_t key = keyOf(params);
    if (cached.valid && key == cached.key)
        return cached.p;
    cached.key = key;
    cached.valid = true;
    const double bpm = std::max(20.0, static_cast<double>(ctx_.model.visuals().engine.bpm));
    fillPictures(cached.p, params, ctx_.model.sampleRate(), bpm);
    return cached.p;
}

void fillPictures(Pictures& out, const Params& p, double sampleRate, double bpm) {
    const double sr = std::max(sampleRate, 8000.0);
    const double safeBpm = std::isfinite(bpm) ? std::clamp(bpm, 20.0, 400.0) : 172.0;
    const auto [gDvn, gFdn] = chamberGains(static_cast<double>(p[ParamId::balance]));
    out.geometry = static_cast<FdnGeometry>(p.choice(ParamId::geometry));
    out.bpm = safeBpm;
    out.gDvn = gDvn;
    out.gFdn = gFdn;
    out.dvnSync = p.flag(ParamId::dvnSync);
    out.dvnLengthSec = effectiveDvnLengthMs(p, safeBpm) * 0.001;
    out.preDelaySec = effectivePreDelayMs(p, safeBpm) * 0.001;
    out.decaySec = static_cast<double>(p[ParamId::decay]) * 0.001;
    out.decayTilt = static_cast<double>(p[ParamId::decayTilt]);
    out.size = static_cast<double>(p[ParamId::size]);
    out.shape = static_cast<double>(p[ParamId::shape]);
    out.darkness = static_cast<double>(p[ParamId::darkness]);
    out.density = static_cast<double>(p[ParamId::dvnDensity]);
    out.diffusion = static_cast<double>(p[ParamId::diffusion]);
    out.shimmer = static_cast<double>(p[ParamId::shimmer]);
    out.drive = static_cast<double>(p[ParamId::drive]);
    out.lowCutHz = static_cast<double>(p[ParamId::lowCut]);
    out.highCutHz = static_cast<double>(p[ParamId::highCut]);
    out.tiltDb = static_cast<double>(p[ParamId::tilt]);
    out.subLock = p.flag(ParamId::subLock);
    out.freeze = p.flag(ParamId::freeze);
    out.choke = p.flag(ParamId::choke);

    const double pulseW = dvnPulseWidthSamples(out.darkness, sr);
    constexpr double kRt60RefDelay = 0.05;
    const auto rt60Shelf = JotShelfCoefs::make(kRt60RefDelay, out.decaySec, out.decayTilt, out.freeze, sr);

    for (int i = 0; i < kCurvePoints; ++i) {
        const auto idx = static_cast<std::size_t>(i);
        const float u = static_cast<float>(i) / static_cast<float>(kCurvePoints - 1);

        const double tSec = static_cast<double>(kTimeAxis.value(u));
        const double tRel = tSec - out.preDelaySec;
        double dvn = 0.0;
        if (tRel >= 0.0 && tRel <= out.dvnLengthSec && out.dvnLengthSec > 1.0e-5)
            dvn = dvnContour(tRel / out.dvnLengthSec, out.shape);
        const double fdn = tRel >= 0.0 ? fdnEnvelopeAt(tRel, out.decaySec, out.freeze) : 0.0;
        const double dvnScaled = dvn * gDvn;
        const double fdnScaled = fdn * gFdn;
        out.dvnEnv[idx] = static_cast<float>(dvnScaled);
        out.fdnEnv[idx] = static_cast<float>(fdnScaled);
        out.totalEnv[idx] = static_cast<float>(std::min(1.05, std::hypot(dvnScaled, fdnScaled)));

        const double hz = static_cast<double>(gridHz(i));
        out.toneDb[idx] = static_cast<float>(wetToneDb(hz, p, sr));
        const double dvnMag = hba::dsp::dvnPulseMagnitude(hz, pulseW, sr);
        out.dvnSpecDb[idx] = static_cast<float>(20.0 * std::log10(std::max(dvnMag, 1.0e-5)));
        if (out.freeze) {
            out.rt60Hz[idx] = 24.0f;
        } else {
            const double mag = std::clamp(rt60Shelf.magnitudeAt(hz, sr), 1.0e-5, 0.99999);
            out.rt60Hz[idx] = static_cast<float>(std::clamp(-3.0 * kRt60RefDelay / std::log10(mag), 0.04, 30.0));
        }

        const double x = -1.0 + 2.0 * static_cast<double>(u);
        out.driveTransfer[idx] = static_cast<float>(evalBusDrive(x, out.drive));
    }
}

void setWindowAt(Context& ctx, float x, const std::function<float(double ms)>& xOfMs, double ms) {
    if (!flagOf(ctx, ParamId::dvnSync)) {
        ctx.model.set(ParamId::dvnLength, ctx.model.throughRoutes(ParamId::dvnLength, ms));
        return;
    }
    Params p = Params::defaults();
    p[ParamId::dvnSync] = 1.0f;
    const double bpm = static_cast<double>(ctx.model.visuals().engine.bpm);
    const auto distance = [&](int beats) {
        p[ParamId::dvnBeats] = static_cast<float>(beats);
        return std::abs(xOfMs(effectiveDvnLengthMs(p, bpm)) - x);
    };
    const int set = choiceOf(ctx, ParamId::dvnBeats);
    int nearest = set;
    for (int i = 0; i < static_cast<int>(choices::dvnBeats.size()); ++i)
        if (distance(i) < distance(nearest))
            nearest = i;
    if (nearest != set)
        ctx.model.set(ParamId::dvnBeats, static_cast<float>(nearest));
}

std::vector<hba::kit::GridLine> timeLines() {
    return {
        {0.0f, "0", true},  {0.1f, "100m", false}, {0.25f, "250m", false}, {0.5f, "500m", false},
        {1.0f, "1s", true}, {2.0f, "2s", false},   {3.0f, "3s", false},
    };
}

std::vector<hba::kit::GridLine> toneDbLines() {
    std::vector<hba::kit::GridLine> ys;
    for (const float db : {-30.0f, -18.0f, -12.0f, -6.0f, 0.0f, 6.0f, 12.0f}) {
        char buf[8];
        std::snprintf(buf, sizeof buf, "%+.0f", static_cast<double>(db));
        ys.push_back({db, db == 0.0f ? "0" : buf, db == 0.0f});
    }
    return ys;
}

float spectrumAt(const std::array<float, Visuals::kSpectrumBands>& bands, float hz) {
    if (hz < 20.0f || hz > 20000.0f)
        return -120.0f;
    const float pos = std::clamp(std::log(hz / 20.0f) / std::log(1000.0f), 0.0f, 1.0f) *
                      static_cast<float>(Visuals::kSpectrumBands - 1);
    const auto i = static_cast<std::size_t>(pos);
    const std::size_t j = std::min(i + 1, static_cast<std::size_t>(Visuals::kSpectrumBands - 1));
    return lerp(bands[i], bands[j], pos - static_cast<float>(i));
}

std::string hzText(double hz) {
    char buf[24];
    if (hz >= 1000.0)
        std::snprintf(buf, sizeof buf, hz >= 10000.0 ? "%.1f kHz" : "%.2f kHz", hz / 1000.0);
    else
        std::snprintf(buf, sizeof buf, "%.0f Hz", hz);
    return buf;
}

std::string timeText(double seconds) {
    char buf[24];
    if (seconds >= 1.0)
        std::snprintf(buf, sizeof buf, "%.2f s", seconds);
    else
        std::snprintf(buf, sizeof buf, "%.0f ms", seconds * 1000.0);
    return buf;
}

} // namespace ap::ui
