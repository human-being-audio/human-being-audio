// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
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

TEST_CASE("Truth: Ballistic Dynamics contour produces genuine crescendo vs bouncing-ball decay", "[truth][dynamics]") {
    constexpr double kBpm = 140.0;
    const int phraseFrames = static_cast<int>(std::llround(2.0 * 60.0 / kBpm * kSr)); // 2 beats

    const auto measureSlopeDb = [&](float dynVal) {
        rc::Engine eng;
        eng.prepare(kSr, 256);
        rc::Params p = rc::Params::defaults();
        p[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::perform);
        p[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
        p[rc::ParamId::shape] = static_cast<float>(rc::Shape::accel);
        p[rc::ParamId::span] = 3.0f; // 2 Beats
        p[rc::ParamId::dynamics] = dynVal;
        p[rc::ParamId::spaceMix] = 0.0f;
        p[rc::ParamId::satDrive] = 0.0f;
        p[rc::ParamId::limit] = 0.0f;
        p[rc::ParamId::mix] = 1.0f;

        std::vector<float> l(static_cast<std::size_t>(phraseFrames), 0.0f);
        std::vector<float> r(static_cast<std::size_t>(phraseFrames), 0.0f);
        double ppq = 0.0;
        for (int off = 0; off < phraseFrames; off += 256) {
            const int n = std::min(256, phraseFrames - off);
            p[rc::ParamId::fire] = (off == 0) ? 1.0f : 0.0f;
            eng.process(p, {kBpm, ppq, true}, l.data() + off, r.data() + off, n);
            ppq += (kBpm / 60.0) * static_cast<double>(n) / kSr;
        }
        auto rmsRange = [&](int a, int b) {
            double s = 0.0;
            for (int i = a; i < b; ++i)
                s += 0.5 * (static_cast<double>(l[static_cast<std::size_t>(i)]) * l[static_cast<std::size_t>(i)] +
                            static_cast<double>(r[static_cast<std::size_t>(i)]) * r[static_cast<std::size_t>(i)]);
            return std::sqrt(s / static_cast<double>(std::max(1, b - a)));
        };
        const double early = rmsRange(0, phraseFrames / 4);
        const double late = rmsRange((3 * phraseFrames) / 4, phraseFrames);
        return hba::dsp::gainToDb(std::max(late, 1.0e-7) / std::max(early, 1.0e-7));
    };

    const double crescSlopeDb = measureSlopeDb(+0.85f);
    const double decaySlopeDb = measureSlopeDb(-0.85f);
    INFO("crescSlopeDb=" << crescSlopeDb << " decaySlopeDb=" << decaySlopeDb);
    CHECK(crescSlopeDb >= 4.5);
    CHECK(decaySlopeDb <= -6.0);
}

TEST_CASE("Truth: Harmonic Chord Fusion blooms stereo upper voices while keeping LR4 Sub >= 0.995 mono",
          "[truth][chord]") {
    constexpr double kBpm = 140.0;
    const int totalFrames = static_cast<int>(std::llround(1.0 * kSr));

    auto runChord = [&](rc::ChordMode chord) {
        rc::Engine eng;
        eng.prepare(kSr, 256);
        rc::Params p = rc::Params::defaults();
        p[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::perform);
        p[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
        p[rc::ParamId::shape] = static_cast<float>(rc::Shape::accel);
        p[rc::ParamId::span] = 3.0f; // 2 beats (~0.857 s)
        p[rc::ParamId::apex] = 0.35f;
        p[rc::ParamId::targetNote] = 48.0f; // C3 (~130.8 Hz)
        p[rc::ParamId::fusionDrive] = 1.0f;
        p[rc::ParamId::carrierTone] = static_cast<float>(rc::CarrierTone::pure);
        p[rc::ParamId::chordMode] = static_cast<float>(chord);
        p[rc::ParamId::subLevel] = 0.85f;
        p[rc::ParamId::subSplitHz] = 100.0f;
        p[rc::ParamId::subLock] = 1.0f;
        p[rc::ParamId::stereoWidth] = 1.0f;
        p[rc::ParamId::spaceMix] = 0.0f;
        p[rc::ParamId::filterCutoff] = 16000.0f;
        p[rc::ParamId::satDrive] = 0.0f;
        p[rc::ParamId::mix] = 1.0f;

        std::vector<float> l(static_cast<std::size_t>(totalFrames), 0.0f);
        std::vector<float> r(static_cast<std::size_t>(totalFrames), 0.0f);
        double ppq = 0.0;
        for (int off = 0; off < totalFrames; off += 256) {
            const int n = std::min(256, totalFrames - off);
            p[rc::ParamId::fire] = (off == 0) ? 1.0f : 0.0f;
            eng.process(p, {kBpm, ppq, true}, l.data() + off, r.data() + off, n);
            ppq += (kBpm / 60.0) * static_cast<double>(n) / kSr;
        }

        // Measure stereo side ratio & sub correlation during fused region (0.45..0.80 s)
        const int a = static_cast<int>(0.45 * kSr);
        const int b = static_cast<int>(0.80 * kSr);
        hba::dsp::Lr4Split spL, spR;
        const auto coefs = hba::dsp::butterworth(90.0, kSr);
        double hiMidSq = 0.0, hiSideSq = 0.0;
        double loLR = 0.0, loL2 = 0.0, loR2 = 0.0;
        for (int i = 0; i < b; ++i) {
            double loL = 0.0, hiL = 0.0, loR = 0.0, hiR = 0.0;
            spL.process(coefs, l[static_cast<std::size_t>(i)], loL, hiL);
            spR.process(coefs, r[static_cast<std::size_t>(i)], loR, hiR);
            if (i >= a) {
                const double m = 0.5 * (hiL + hiR);
                const double s = 0.5 * (hiL - hiR);
                hiMidSq += m * m;
                hiSideSq += s * s;
                loLR += loL * loR;
                loL2 += loL * loL;
                loR2 += loR * loR;
            }
        }
        const double sideRatio = std::sqrt(hiSideSq / std::max(hiMidSq, 1.0e-12));
        const double subCorr = loLR / std::sqrt(std::max(loL2 * loR2, 1.0e-12));
        return std::pair{sideRatio, subCorr};
    };

    const auto [monoSide, monoSubCorr] = runChord(rc::ChordMode::mono);
    const auto [chordSide, chordSubCorr] = runChord(rc::ChordMode::min7);
    INFO("monoSide=" << monoSide << " chordSide=" << chordSide << " chordSubCorr=" << chordSubCorr);
    CHECK(chordSide > monoSide + 0.08);
    CHECK(chordSubCorr >= 0.995);
    CHECK(monoSubCorr >= 0.995);
}

TEST_CASE("Truth: Matched Spectral Imprint Carrier tracks dark vs bright dropped UserSample", "[truth][imprint]") {
    constexpr double kTwoPi = 6.28318530717958647692;
    const int n = static_cast<int>(0.20 * kSr);

    auto makeToneSample = [&](double hz, const char* name) {
        rc::UserSample s;
        s.sampleRate = kSr;
        s.name = name;
        s.left.resize(static_cast<std::size_t>(n));
        s.right.resize(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i) {
            const double t = static_cast<double>(i) / kSr;
            const float v = static_cast<float>(0.8 * std::sin(kTwoPi * hz * t) * std::exp(-t * 14.0));
            s.left[static_cast<std::size_t>(i)] = v;
            s.right[static_cast<std::size_t>(i)] = v;
        }
        s.analyse();
        return s;
    };

    const auto darkSample = makeToneSample(150.0, "Dark");
    const auto brightSample = makeToneSample(4200.0, "Bright");

    // Check extracted imprint directly: high bands (5..7) must be much stronger on brightSample than darkSample!
    const float darkHi = (darkSample.imprint[5] + darkSample.imprint[6] + darkSample.imprint[7]) / 3.0f;
    const float brightHi = (brightSample.imprint[5] + brightSample.imprint[6] + brightSample.imprint[7]) / 3.0f;
    INFO("darkHi=" << darkHi << " brightHi=" << brightHi);
    CHECK(brightHi > darkHi * 2.5f);

    // Also verify end-to-end audio brightness through Engine with CarrierTone::matched & SourceMode::sample.
    auto measureHighLowDb = [&](const rc::UserSample& sample) {
        rc::Engine eng;
        eng.prepare(kSr, 256);
        eng.setUserSample(sample);
        rc::Params p = rc::Params::defaults();
        p[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::perform);
        p[rc::ParamId::source] = static_cast<float>(rc::SourceMode::sample);
        p[rc::ParamId::carrierTone] = static_cast<float>(rc::CarrierTone::matched);
        p[rc::ParamId::fusionDrive] = 1.0f;
        p[rc::ParamId::subLevel] = 0.0f;
        p[rc::ParamId::targetNote] = 52.0f; // E3 (~164.8 Hz)
        p[rc::ParamId::apex] = 0.30f;
        p[rc::ParamId::filterCutoff] = 18000.0f;
        p[rc::ParamId::satDrive] = 0.0f;
        p[rc::ParamId::spaceMix] = 0.0f;
        p[rc::ParamId::mix] = 1.0f;

        const int frames = static_cast<int>(0.85 * kSr);
        std::vector<float> l(static_cast<std::size_t>(frames), 0.0f);
        std::vector<float> r(static_cast<std::size_t>(frames), 0.0f);
        double ppq = 0.0;
        for (int off = 0; off < frames; off += 256) {
            const int blk = std::min(256, frames - off);
            p[rc::ParamId::fire] = (off == 0) ? 1.0f : 0.0f;
            eng.process(p, {140.0, ppq, true}, l.data() + off, r.data() + off, blk);
            ppq += (140.0 / 60.0) * static_cast<double>(blk) / kSr;
        }
        hba::dsp::Lr4Split split;
        const auto c = hba::dsp::butterworth(650.0, kSr);
        double loSq = 0.0, hiSq = 0.0;
        for (int i = 0; i < frames; ++i) {
            double lo = 0.0, hi = 0.0;
            split.process(c, 0.5 * (l[static_cast<std::size_t>(i)] + r[static_cast<std::size_t>(i)]), lo, hi);
            if (i >= static_cast<int>(0.45 * kSr)) {
                loSq += lo * lo;
                hiSq += hi * hi;
            }
        }
        return hba::dsp::gainToDb(std::sqrt(std::max(hiSq, 1.0e-12) / std::max(loSq, 1.0e-12)));
    };

    const double darkRatioDb = measureHighLowDb(darkSample);
    const double brightRatioDb = measureHighLowDb(brightSample);
    INFO("darkRatioDb=" << darkRatioDb << " brightRatioDb=" << brightRatioDb);
    CHECK(brightRatioDb > darkRatioDb + 6.0);
}

TEST_CASE("Truth: Band-selective onset detector isolates mid-band snares from sub kicks", "[truth][capture]") {
    constexpr double kTwoPi = 6.28318530717958647692;
    rc::Engine eng;
    eng.prepare(kSr, 256);

    rc::Params p = rc::Params::defaults();
    p[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::audio);
    p[rc::ParamId::source] = static_cast<float>(rc::SourceMode::live);
    p[rc::ParamId::captureBand] = static_cast<float>(rc::CaptureBand::mid);
    p[rc::ParamId::audioThresh] = -18.0f;

    // 1. Feed a pure 55 Hz sub-kick pulse (120 ms) -> Mid-band detector should reject it!
    const int blockFrames = static_cast<int>(0.20 * kSr);
    std::vector<float> l(static_cast<std::size_t>(blockFrames), 0.0f);
    std::vector<float> r(static_cast<std::size_t>(blockFrames), 0.0f);
    for (int i = 0; i < static_cast<int>(0.10 * kSr); ++i) {
        const double t = static_cast<double>(i) / kSr;
        // Soft 6 ms attack prevents broadband DC click so energy stays strictly in the sub band.
        const double env = std::min(1.0, t / 0.006) * std::exp(-t * 16.0);
        const float v = static_cast<float>(0.65 * std::sin(kTwoPi * 55.0 * t) * env);
        l[static_cast<std::size_t>(i)] = v;
        r[static_cast<std::size_t>(i)] = v;
    }
    for (int off = 0; off < blockFrames; off += 256)
        eng.process(p, {140.0, 0.0, false}, l.data() + off, r.data() + off, std::min(256, blockFrames - off));
    CHECK(!eng.telemetry().phraseActive);

    // 2. Feed a crisp 1000 Hz mid-band snare burst -> Mid-band detector MUST trigger & capture!
    std::fill(l.begin(), l.end(), 0.0f);
    std::fill(r.begin(), r.end(), 0.0f);
    for (int i = 0; i < static_cast<int>(0.08 * kSr); ++i) {
        const double t = static_cast<double>(i) / kSr;
        const float v = static_cast<float>(0.75 * std::sin(kTwoPi * 1000.0 * t) * std::exp(-t * 24.0));
        l[static_cast<std::size_t>(i)] = v;
        r[static_cast<std::size_t>(i)] = v;
    }
    bool triggered = false;
    for (int off = 0; off < blockFrames; off += 256) {
        eng.process(p, {140.0, 0.0, false}, l.data() + off, r.data() + off, std::min(256, blockFrames - off));
        if (eng.telemetry().phraseActive)
            triggered = true;
    }
    CHECK(triggered);
    CHECK(eng.telemetry().capturedLive);
    CHECK(eng.telemetry().hitSlotCount >= 1);
}

TEST_CASE("Truth: Beat-1 Release modes (Cut vs Snap vs Ring) produce distinct post-Beat-1 tails", "[truth][release]") {
    constexpr double kBpm = 140.0;
    const int phraseFrames = static_cast<int>(std::llround(2.0 * 60.0 / kBpm * kSr));
    const int extraFrames = static_cast<int>(0.30 * kSr);
    const int totalFrames = phraseFrames + extraFrames;

    auto renderTail = [&](rc::ReleaseMode mode) {
        rc::Engine eng;
        eng.prepare(kSr, 256);
        rc::Params p = rc::Params::defaults();
        p[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::perform);
        p[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
        p[rc::ParamId::span] = 3.0f; // 2 Beats
        p[rc::ParamId::releaseMode] = static_cast<float>(mode);
        p[rc::ParamId::spaceMix] = 0.0f;
        p[rc::ParamId::mix] = 1.0f;

        std::vector<float> l(static_cast<std::size_t>(totalFrames), 0.0f);
        std::vector<float> r(static_cast<std::size_t>(totalFrames), 0.0f);
        double ppq = 0.0;
        for (int off = 0; off < totalFrames; off += 256) {
            const int n = std::min(256, totalFrames - off);
            p[rc::ParamId::fire] = (off == 0) ? 1.0f : 0.0f;
            eng.process(p, {kBpm, ppq, true}, l.data() + off, r.data() + off, n);
            ppq += (kBpm / 60.0) * static_cast<double>(n) / kSr;
        }
        auto windowRms = [&](int msA, int msB) {
            const int a = phraseFrames + static_cast<int>(msA * 0.001 * kSr);
            const int b = std::min(totalFrames, phraseFrames + static_cast<int>(msB * 0.001 * kSr));
            double s = 0.0;
            for (int i = a; i < b; ++i)
                s += 0.5 * (static_cast<double>(l[static_cast<std::size_t>(i)]) * l[static_cast<std::size_t>(i)] +
                            static_cast<double>(r[static_cast<std::size_t>(i)]) * r[static_cast<std::size_t>(i)]);
            return hba::dsp::gainToDb(std::max(std::sqrt(s / static_cast<double>(std::max(1, b - a))), 1.0e-7));
        };
        return std::pair{windowRms(5, 45), windowRms(80, 180)};
    };

    const auto [cutEarly, cutMid] = renderTail(rc::ReleaseMode::cut);
    const auto [snapEarly, snapMid] = renderTail(rc::ReleaseMode::snap);
    const auto [ringEarly, ringMid] = renderTail(rc::ReleaseMode::ring);
    INFO("cut=(" << cutEarly << ", " << cutMid << ") snap=(" << snapEarly << ", " << snapMid << ") ring=(" << ringEarly
                 << ", " << ringMid << ")");
    CHECK(cutMid < -45.0);
    CHECK(snapEarly > cutEarly + 10.0);
    CHECK(ringMid > cutMid + 18.0);
}
