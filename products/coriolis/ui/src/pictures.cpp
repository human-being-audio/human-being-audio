// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pictures.h"

#include <hba/core/hash.h>
#include <hba/dsp/nonlinear_mod.h>
#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace co::ui {

float gridHz(int index) noexcept {
    const float t = static_cast<float>(std::clamp(index, 0, kCurvePoints - 1)) / static_cast<float>(kCurvePoints - 1);
    return kFreqAxis.value(t);
}

float dbUnit(float db) noexcept { return std::clamp((db - kFloorDb) / (kCeilingDb - kFloorDb), 0.0f, 1.0f); }

std::string hzText(double hz) {
    char buf[32];
    if (hz >= 1000.0)
        std::snprintf(buf, sizeof buf, "%.2fk", hz * 0.001);
    else
        std::snprintf(buf, sizeof buf, "%.0f Hz", hz);
    return buf;
}

std::vector<hba::kit::GridLine> toneDbLines() {
    return {{-18.0f, "-18", false}, {-12.0f, "-12", false}, {-6.0f, "-6", false},
            {0.0f, "0 dB", true},   {6.0f, "+6", false},    {12.0f, "+12", false}};
}

namespace {
std::uint64_t hashParams(const Params& p, double sr, double effMorph, double effSwirl) {
    hba::core::Fnv1a h;
    h(static_cast<float>(sr));
    h(static_cast<float>(effMorph));
    h(static_cast<float>(effSwirl));
    h(p[ParamId::subShieldHz]);
    h(p[ParamId::subLock]);
    h(p[ParamId::filterModel]);
    h(p[ParamId::filterCutoff]);
    h(p[ParamId::filterRes]);
    h(p[ParamId::filterShape]);
    h(p[ParamId::tilt]);
    h(p[ParamId::drive]);
    return h.value();
}
} // namespace

Pictures Pictured::compute(const Params& p, double effMorph, double effSwirl) const {
    Pictures out{};
    out.sr = ctx_.model.sampleRate();
    out.morph = effMorph;
    out.swirl = effSwirl;
    out.subShieldHz = static_cast<double>(p[ParamId::subShieldHz]);
    out.subLock = p.on(ParamId::subLock);
    out.filterModel = static_cast<hba::dsp::FilterModel>(p.choice(ParamId::filterModel));
    out.filterCutoff = static_cast<double>(p[ParamId::filterCutoff]);
    out.filterRes = static_cast<double>(p[ParamId::filterRes]);
    out.filterShape = static_cast<double>(p[ParamId::filterShape]);
    out.tiltDb = static_cast<double>(p[ParamId::tilt]);
    out.drive = static_cast<double>(p[ParamId::drive]);

    const auto satLaw = EspWetDriveLaw::make(out.drive);

    for (int i = 0; i < kCurvePoints; ++i) {
        const auto ui = static_cast<std::size_t>(i);
        const double hz = static_cast<double>(gridHz(i));
        out.postToneDb[ui] =
            static_cast<float>(std::clamp(postToneMagnitudeDb(hz, out.filterModel, out.filterCutoff, out.filterRes,
                                                              out.filterShape, out.tiltDb, out.sr),
                                          static_cast<double>(kFloorDb), static_cast<double>(kCeilingDb)));

        const double hpMag = std::abs(hba::dsp::response::lr4Hp(hz, out.subShieldHz, out.sr));
        const double lpMag = std::abs(hba::dsp::response::lr4Lp(hz, out.subShieldHz, out.sr));
        out.subShieldHpDb[ui] = static_cast<float>(
            std::clamp(20.0 * std::log10(std::max(hpMag, 1.0e-5)), static_cast<double>(kFloorDb), 6.0));
        out.subShieldLpDb[ui] = static_cast<float>(
            std::clamp(20.0 * std::log10(std::max(lpMag, 1.0e-5)), static_cast<double>(kFloorDb), 6.0));

        const double x = -2.0 + 4.0 * static_cast<double>(i) / static_cast<double>(kCurvePoints - 1);
        out.satTransfer[ui] = static_cast<float>(std::clamp(satLaw.transfer(x), -2.0, 2.0));
    }
    return out;
}

const Pictures& Pictured::now() {
    const Params p = ctx_.model.playedParams();
    const auto& eng = ctx_.model.visuals().engine;
    const double effMorph =
        ctx_.model.sounding() ? static_cast<double>(eng.effectiveMorph) : static_cast<double>(p[ParamId::morph]);
    const double effSwirl =
        ctx_.model.sounding() ? static_cast<double>(eng.effectiveSwirl) : static_cast<double>(p[ParamId::swirl]);
    const std::uint64_t h = hashParams(p, ctx_.model.sampleRate(), effMorph, effSwirl);
    if (!nowValid_ || h != nowHash_) {
        now_ = compute(p, effMorph, effSwirl);
        nowHash_ = h;
        nowValid_ = true;
    }
    return now_;
}

const Pictures& Pictured::rest() {
    const Params& p = ctx_.model.restParams();
    const std::uint64_t h = hashParams(p, ctx_.model.sampleRate(), static_cast<double>(p[ParamId::morph]),
                                       static_cast<double>(p[ParamId::swirl]));
    if (!restValid_ || h != restHash_) {
        rest_ = compute(p, static_cast<double>(p[ParamId::morph]), static_cast<double>(p[ParamId::swirl]));
        restHash_ = h;
        restValid_ = true;
    }
    return rest_;
}

float Pictured::key() {
    (void)now();
    return static_cast<float>(nowHash_ % 16777213ull);
}

} // namespace co::ui
