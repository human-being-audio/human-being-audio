// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pictures.h"

#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace rm::ui {

float gridHz(int index) {
    const float u = static_cast<float>(std::clamp(index, 0, kCurvePoints - 1)) / static_cast<float>(kCurvePoints - 1);
    return kFreqAxis.value(u);
}

float dbUnit(float db) { return std::clamp((db - kFloorDb) / (kCeilingDb - kFloorDb), 0.0f, 1.0f); }

std::vector<hba::kit::GridLine> toneDbLines() {
    return {{-18.0f, "-18", false}, {-12.0f, "-12", false}, {-6.0f, "-6", false},
            {0.0f, "0", true},      {6.0f, "+6", false},    {12.0f, "+12", false}};
}

std::string hzText(double hz) {
    char buf[32];
    if (hz >= 1000.0)
        std::snprintf(buf, sizeof buf, "%.2f kHz", hz / 1000.0);
    else
        std::snprintf(buf, sizeof buf, "%.0f Hz", hz);
    return buf;
}

std::string msText(double ms) {
    char buf[32];
    if (ms >= 1000.0)
        std::snprintf(buf, sizeof buf, "%.2f s", ms * 0.001);
    else
        std::snprintf(buf, sizeof buf, "%.0f ms", ms);
    return buf;
}

float spectrumAt(const std::array<float, Visuals::kSpectrumBands>& bands, float hz) {
    const float u = kFreqAxis.unit(hz);
    const float pos = u * static_cast<float>(Visuals::kSpectrumBands - 1);
    const int i0 = std::clamp(static_cast<int>(std::floor(pos)), 0, Visuals::kSpectrumBands - 1);
    const int i1 = std::min(i0 + 1, Visuals::kSpectrumBands - 1);
    const float f = pos - static_cast<float>(i0);
    return bands[static_cast<std::size_t>(i0)] * (1.0f - f) + bands[static_cast<std::size_t>(i1)] * f;
}

Pictures Pictured::compute(const Params& p, double sr, double bpm) {
    Pictures out{};
    out.formulation = static_cast<TapeFormulation>(p.choice(ParamId::formulation));
    out.speed = static_cast<TapeSpeed>(p.choice(ParamId::speed));
    out.pattern = static_cast<HeadPattern>(p.choice(ParamId::headPattern));
    out.routing = static_cast<DubRouting>(p.choice(ParamId::routing));

    out.drive = static_cast<double>(p[ParamId::drive]);
    out.bias = static_cast<double>(p[ParamId::bias]);
    out.headBump = static_cast<double>(p[ParamId::headBump]);
    out.gapLoss = static_cast<double>(p[ParamId::gapLoss]);
    out.wow = static_cast<double>(p[ParamId::wow]);
    out.flutter = static_cast<double>(p[ParamId::flutter]);
    out.feedback = static_cast<double>(p[ParamId::feedback]);
    out.crossFeed = static_cast<double>(p[ParamId::crossFeed]);
    out.dubCutoffHz = static_cast<double>(p[ParamId::dubCutoff]);
    out.dubRes = static_cast<double>(p[ParamId::dubRes]);
    out.dubHpfHz = static_cast<double>(p[ParamId::dubHpf]);
    out.subAnchorHz = static_cast<double>(p[ParamId::subAnchor]);
    out.tiltDb = static_cast<double>(p[ParamId::tilt]);
    out.width = static_cast<double>(p[ParamId::width]);
    out.wear = static_cast<double>(p[ParamId::wear]);
    out.subLock = p.flag(ParamId::subLock);
    out.freeze = p.flag(ParamId::freeze);
    out.sendThrow = p.flag(ParamId::sendThrow);
    out.tapeInDry = p.flag(ParamId::tapeInDry);

    out.headMs = headDelayTimesMs(p, bpm);
    for (std::size_t h = 0; h < kHeadCount; ++h)
        out.headLvl[h] = static_cast<double>(p[headLevelParam(static_cast<int>(h))]);

    // 1. Exact Jiles-Atherton ferromagnetic B-H hysteresis loop
    computeBhLoop(out.formulation, out.drive, out.bias, out.bhH, out.bhM);

    // 2. Exact wet Tape Tone response (Head Bump + Gap Loss + 1 kHz Tilt) & Dub Loop filter response
    const double dubQ = 0.7071067811865475 + 5.8 * out.dubRes * out.dubRes;
    for (int i = 0; i < kCurvePoints; ++i) {
        const double hz = static_cast<double>(gridHz(i));
        const double toneMag = tapeToneMagnitude(hz, out.speed, out.headBump, out.gapLoss, out.wear, out.tiltDb, sr);
        out.toneDb[static_cast<std::size_t>(i)] =
            static_cast<float>(std::clamp(20.0 * std::log10(std::max(toneMag, 1.0e-6)), -48.0, 24.0));

        double dubMag = std::abs(hba::dsp::response::svfLp(hz, out.dubCutoffHz, dubQ, sr));
        dubMag *= std::abs(hba::dsp::response::svfHp(hz, out.dubHpfHz, 0.7071067811865475, sr));
        if (out.subLock)
            dubMag *= std::abs(hba::dsp::response::lr4Hp(hz, out.subAnchorHz, sr));
        out.dubFilterDb[static_cast<std::size_t>(i)] =
            static_cast<float>(std::clamp(20.0 * std::log10(std::max(dubMag, 1.0e-6)), -48.0, 24.0));
    }
    return out;
}

void Pictured::refresh() {
    const Params played = ctx_.model.playedParams();
    const Params& rest = ctx_.model.restParams();
    const double sr = ctx_.model.sampleRate();
    const double bpm = std::clamp(static_cast<double>(ctx_.model.visuals().engine.bpm), 20.0, 300.0);

    Key k;
    for (float v : played.values)
        k(v);
    for (float v : rest.values)
        k(v);
    k(sr)(bpm);
    const std::uint64_t h = k.value();
    if (valid_ && h == lastHash_)
        return;
    lastHash_ = h;
    key_ = k.asFloat();
    now_ = compute(played, sr, bpm);
    rest_ = compute(rest, sr, bpm);
    valid_ = true;
}

const Pictures& Pictured::now() {
    refresh();
    return now_;
}

const Pictures& Pictured::rest() {
    refresh();
    return rest_;
}

float Pictured::key() {
    refresh();
    return key_;
}

} // namespace rm::ui
