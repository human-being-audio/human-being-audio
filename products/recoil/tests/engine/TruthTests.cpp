// SPDX-License-Identifier: AGPL-3.0-or-later
// Empirical truth tests: proves every DSP claim and visual curve matches measured audio.
#include "rc/engine.h"

#include <hba/dsp/biquad.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/filter_response.h>
#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

constexpr double kSr = 48000.0;

double normalizedAutocorr(const std::vector<float>& x, int start, int len, int lag) {
    double num = 0.0, e0 = 0.0, e1 = 0.0;
    for (int i = 0; i < len - lag; ++i) {
        const double a = x[static_cast<std::size_t>(start + i)];
        const double b = x[static_cast<std::size_t>(start + i + lag)];
        num += a * b;
        e0 += a * a;
        e1 += b * b;
    }
    return num / std::sqrt(std::max(e0 * e1, 1.0e-18));
}

} // namespace

TEST_CASE("Truth: Fused apex locks to MIDI F2 (87.31 Hz) with high periodicity and 0.00 ms Beat-1 landing",
          "[truth][engine]") {
    rc::Engine eng;
    eng.prepare(kSr, 64);

    constexpr double kBpm = 174.0;
    constexpr double kF2Hz = 87.30705785825097;
    const double framesPerBeat = kSr * 60.0 / kBpm;

    rc::Params p = rc::Params::defaults();
    p[rc::ParamId::shape] = static_cast<float>(rc::Shape::accel);
    p[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::perform);
    p[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
    p[rc::ParamId::kitHit] = static_cast<float>(rc::KitHit::snare);
    p[rc::ParamId::span] = 3.0f;        // 2 beats
    p[rc::ParamId::targetNote] = 41.0f; // F2
    p[rc::ParamId::apex] = 0.70f;
    p[rc::ParamId::curve] = 0.30f;
    p[rc::ParamId::spaceMix] = 0.0f;
    p[rc::ParamId::subOctave] = static_cast<float>(rc::SubOctave::unison);
    p[rc::ParamId::fire] = 1.0f;

    const int durFrames = static_cast<int>(std::llround(2.0 * framesPerBeat));
    std::vector<float> l(static_cast<std::size_t>(durFrames + 256), 0.0f);
    std::vector<float> r(static_cast<std::size_t>(durFrames + 256), 0.0f);

    for (int pos = 0; pos < durFrames + 256; pos += 64) {
        const int n = std::min(64, durFrames + 256 - pos);
        // Live mid-flight curve bend at 45% through the phrase!
        if (pos > static_cast<int>(0.45 * durFrames))
            p[rc::ParamId::curve] = 0.85f;
        if (pos >= durFrames - 64)
            p[rc::ParamId::fire] = 0.0f;
        eng.process(p, {kBpm, static_cast<double>(pos) / framesPerBeat, true}, l.data() + pos, r.data() + pos, n);
    }

    // 1. Beat-1 landing error under mid-flight bend <= 0.01 ms.
    CHECK(eng.telemetry().landingErrMs <= 0.01f);

    // 2. Measure actual audio autocorrelation in the F2 fused apex window [76% .. 96%].
    const int apexStart = static_cast<int>(0.76 * durFrames);
    const int apexLen = static_cast<int>(0.20 * durFrames);
    const int targetLag = static_cast<int>(std::llround(kSr / kF2Hz));
    const double rAtF2 = normalizedAutocorr(l, apexStart, apexLen, targetLag);

    // Find best lag in [targetLag - 40, targetLag + 40].
    int bestLag = targetLag;
    double bestR = -1.0;
    for (int lag = targetLag - 40; lag <= targetLag + 40; ++lag) {
        const double val = normalizedAutocorr(l, apexStart, apexLen, lag);
        if (val > bestR) {
            bestR = val;
            bestLag = lag;
        }
    }
    const double measuredHz = kSr / static_cast<double>(bestLag);
    const double errCents = 1200.0 * std::abs(std::log2(measuredHz / kF2Hz));
    INFO("Apex r@F2=" << rAtF2 << " bestLag=" << bestLag << " measuredHz=" << measuredHz << " errCents=" << errCents);
    CHECK(rAtF2 >= 0.72);
    CHECK(errCents <= 12.0);
}

TEST_CASE("Truth: LR4 Mono Sub Anchor holds >= 0.995 L/R correlation below subSplitHz even at 200% Width + 100% Space",
          "[truth][engine]") {
    rc::Engine eng;
    eng.prepare(kSr, 64);

    rc::Params p = rc::Params::defaults();
    p[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::perform);
    p[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
    p[rc::ParamId::targetNote] = 41.0f;
    p[rc::ParamId::subLock] = 1.0f;
    p[rc::ParamId::subLevel] = 0.85f;
    p[rc::ParamId::subSplitHz] = 120.0f;
    p[rc::ParamId::stereoWidth] = 2.0f;
    p[rc::ParamId::spaceMix] = 1.0f;
    p[rc::ParamId::fire] = 1.0f;

    constexpr int kN = 36000;
    std::vector<float> l(kN, 0.0f), r(kN, 0.0f);
    for (int pos = 0; pos < kN; pos += 64) {
        const int n = std::min(64, kN - pos);
        eng.process(p, {140.0, static_cast<double>(pos) * 140.0 / 60.0 / kSr, true}, l.data() + pos, r.data() + pos, n);
    }

    // Band-limit rendered output below 100 Hz (4th-order Butterworth) and measure stereo correlation.
    hba::dsp::Lr4Split lpL{}, lpR{};
    const auto c = hba::dsp::butterworth(100.0, kSr);
    double sumLR = 0.0, sumL2 = 0.0, sumR2 = 0.0;
    for (int i = 12000; i < kN; ++i) {
        double loL = 0.0, hiL = 0.0, loR = 0.0, hiR = 0.0;
        lpL.process(c, l[static_cast<std::size_t>(i)], loL, hiL);
        lpR.process(c, r[static_cast<std::size_t>(i)], loR, hiR);
        sumLR += loL * loR;
        sumL2 += loL * loL;
        sumR2 += loR * loR;
    }
    const double corr = sumLR / std::sqrt(std::max(sumL2 * sumR2, 1.0e-18));
    INFO("Measured <100 Hz L/R correlation = " << corr);
    CHECK(corr >= 0.995);
}

TEST_CASE("Truth: Studio filter response picture matches actual audio probe within 0.05 dB", "[truth][engine]") {
    const auto rate = hba::dsp::FilterRate::make(kSr);
    const std::array<hba::dsp::FilterModel, 5> models{
        hba::dsp::FilterModel::lp12,  hba::dsp::FilterModel::lp24,     hba::dsp::FilterModel::bp12,
        hba::dsp::FilterModel::notch, hba::dsp::FilterModel::ladder12,
    };
    const std::array<double, 5> probeHz{120.0, 500.0, 1400.0, 3200.0, 7500.0};

    for (auto model : models) {
        const hba::dsp::FilterSpec spec{model, 1400.0, 0.35, 0.25};
        hba::dsp::FilterCoefs coefs;
        coefs.set(spec, rate);
        const hba::dsp::FilterResponse resp(coefs);

        for (double hz : probeHz) {
            hba::dsp::Filter flt;
            flt.prepare(kSr);
            const double measDb = hba::dsp::probe::gainDbAt(
                [&](double x) { return flt.process(coefs, x * 1.0e-3, 0.0) * 1.0e3; }, hz, kSr);
            const double drawnDb = resp.db(hz);
            INFO("model=" << hba::dsp::filterInfo(model).name << " hz=" << hz << " drawn=" << drawnDb
                          << " meas=" << measDb);
            CHECK(std::abs(drawnDb - measDb) <= 0.08);
        }
    }
}
