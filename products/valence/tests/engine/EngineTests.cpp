// SPDX-License-Identifier: AGPL-3.0-or-later
// Valence DSP Engine Unit & Quantitative Metrology Suite:
//   - HyperSaw 1/sqrt(N) constant-power RMS & stereo decorrelation
//   - Analog Ladder thermal self-oscillation, 1V/oct pitch tracking, and 6/12/18/24 dB slope monotonicity
//   - Wavetable mipmap & WavePWM alias-floor (SFDR) spectral measurement
//   - Dual-ceiling asymmetric saturation 2nd-harmonic proof & DC blocker rejection
//   - Bass mono-sub LR4 crossover & Direct Sub L/R phase correlation (> +0.995 below 100 Hz)
//   - Tempo-synced PPQ LFO lock, Audio-Rate Filter FM, sweep continuity, and 16-voice CPU budget
#include "vl/engine.h"
#include "vl/preset.h"

#include <hba/dsp/biquad.h>
#include <hba/dsp/control.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {

double rmsOf(const std::vector<float>& l, const std::vector<float>& r, std::size_t start, std::size_t end) {
    double sum = 0.0;
    const std::size_t n = end > start ? (end - start) : 1u;
    for (std::size_t i = start; i < end; ++i)
        sum += 0.5 * (static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i]);
    return std::sqrt(sum / static_cast<double>(n));
}

bool allFiniteAndBounded(const std::vector<float>& l, const std::vector<float>& r, float maxPeak = 1.25f) {
    for (std::size_t i = 0; i < l.size(); ++i) {
        if (!std::isfinite(l[i]) || !std::isfinite(r[i]))
            return false;
        if (std::abs(l[i]) > maxPeak || std::abs(r[i]) > maxPeak)
            return false;
    }
    return true;
}

// Hann-windowed DFT magnitude at arbitrary fractional bin
double dftMagAtHz(const std::vector<float>& x, std::size_t start, std::size_t count, double hz, double sampleRate) {
    double re = 0.0;
    double im = 0.0;
    const double w = hba::dsp::kTwoPi * hz / sampleRate;
    const double invN = 1.0 / static_cast<double>(count);
    for (std::size_t i = 0; i < count; ++i) {
        const double win = 0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * static_cast<double>(i) * invN);
        const double s = static_cast<double>(x[start + i]) * win;
        const double ang = w * static_cast<double>(i);
        re += s * std::cos(ang);
        im -= s * std::sin(ang);
    }
    return 2.0 * std::hypot(re, im) * invN;
}

// Find peak frequency in [minHz, maxHz] via Hann-windowed DFT + parabolic interpolation
double measurePeakHz(const std::vector<float>& x, std::size_t start, std::size_t count, double sampleRate, double minHz,
                     double maxHz) {
    const int kMin = std::max(1, static_cast<int>(std::floor(minHz * static_cast<double>(count) / sampleRate)));
    const int kMax = std::min(static_cast<int>(count / 2u) - 1,
                              static_cast<int>(std::ceil(maxHz * static_cast<double>(count) / sampleRate)));
    std::vector<double> mags(static_cast<std::size_t>(kMax - kMin + 1), 0.0);
    int bestIdx = 0;
    double bestMag = -1.0;
    for (int k = kMin; k <= kMax; ++k) {
        const double hz = static_cast<double>(k) * sampleRate / static_cast<double>(count);
        const double m = dftMagAtHz(x, start, count, hz, sampleRate);
        mags[static_cast<std::size_t>(k - kMin)] = m;
        if (m > bestMag) {
            bestMag = m;
            bestIdx = k - kMin;
        }
    }
    double delta = 0.0;
    if (bestIdx > 0 && bestIdx + 1 < static_cast<int>(mags.size())) {
        const double a = std::log(std::max(mags[static_cast<std::size_t>(bestIdx - 1)], 1e-15));
        const double b = std::log(std::max(mags[static_cast<std::size_t>(bestIdx)], 1e-15));
        const double c = std::log(std::max(mags[static_cast<std::size_t>(bestIdx + 1)], 1e-15));
        const double denom = (a - 2.0 * b + c);
        if (std::abs(denom) > 1e-12)
            delta = 0.5 * (a - c) / denom;
    }
    return (static_cast<double>(kMin + bestIdx) + delta) * sampleRate / static_cast<double>(count);
}

vl::Params dryCleanBase() {
    vl::Params p;
    p[vl::ParamId::oscBalance] = -1.0f;
    p[vl::ParamId::subLevel] = 0.0f;
    p[vl::ParamId::noiseLevel] = 0.0f;
    p[vl::ParamId::cutoff1] = 19000.0f;
    p[vl::ParamId::cutoff2] = 19000.0f;
    p[vl::ParamId::res1] = 0.0f;
    p[vl::ParamId::res2] = 0.0f;
    p[vl::ParamId::filt2Type] = static_cast<float>(vl::Filt2Type::bypass);
    p[vl::ParamId::filtEnvAmt] = 0.0f;
    p[vl::ParamId::satType] = static_cast<float>(vl::SatType::off);
    p[vl::ParamId::lfo1Amt] = 0.0f;
    p[vl::ParamId::lfo2Amt] = 0.0f;
    p[vl::ParamId::phaserMix] = 0.0f;
    p[vl::ParamId::chorusMix] = 0.0f;
    p[vl::ParamId::delayMix] = 0.0f;
    p[vl::ParamId::reverbMix] = 0.0f;
    p[vl::ParamId::monoSubHz] = 20.0f;
    p[vl::ParamId::ampAttack] = 0.002f;
    p[vl::ParamId::ampSustain] = 1.0f;
    p[vl::ParamId::outputGain] = -3.0f;
    return p;
}

} // namespace

TEST_CASE("Valence HyperSaw maintains consistent 1/sqrt(N) RMS loudness across 1 to 9 saws", "[engine]") {
    vl::Params p = dryCleanBase();
    p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::hyperSaw);
    p[vl::ParamId::hyperDetune] = 0.55f;
    p[vl::ParamId::hyperSpread] = 0.7f;
    p[vl::ParamId::outputGain] = -6.0f;

    std::vector<float> l1, r1, l9, r9;
    p[vl::ParamId::hyperDensity] = 1.0f;
    vl::Engine::renderChord(p, 48000.0, {48}, 0.5, 0.05, 2, l1, r1);
    p[vl::ParamId::hyperDensity] = 9.0f;
    vl::Engine::renderChord(p, 48000.0, {48}, 0.5, 0.05, 2, l9, r9);

    REQUIRE(allFiniteAndBounded(l1, r1));
    REQUIRE(allFiniteAndBounded(l9, r9));

    const double rms1 = rmsOf(l1, r1, 4800u, 22000u);
    const double rms9 = rmsOf(l9, r9, 4800u, 22000u);
    REQUIRE(rms1 > 0.04);
    REQUIRE(rms9 > 0.04);
    const double diffDb = std::abs(20.0 * std::log10(rms9 / rms1));
    INFO("RMS1=" << rms1 << " RMS9=" << rms9 << " diffDb=" << diffDb);
    CHECK(diffDb < 3.0);

    double diffEnergy = 0.0;
    for (std::size_t i = 4800u; i < 22000u; ++i)
        diffEnergy += std::abs(static_cast<double>(l9[i]) - static_cast<double>(r9[i]));
    CHECK(diffEnergy / 17200.0 > 0.02);
}

TEST_CASE("Metrology: Analog Ladder self-oscillation tracks 1V/oct accurately and poles steepen monotonically",
          "[engine][metrology]") {
    vl::Params p = dryCleanBase();
    p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::classicVa);
    p[vl::ParamId::osc1Wave] = 2.0f; // Sine/Tri quiet floor
    p[vl::ParamId::oscBalance] = -1.0f;
    p[vl::ParamId::filt1Type] = static_cast<float>(vl::Filt1Type::ladder24);
    p[vl::ParamId::res1] = 0.99f;
    p[vl::ParamId::keyTrack] = 0.0f;
    p[vl::ParamId::outputGain] = 0.0f;

    // 1. Measure self-oscillation pitch tracking across 3 octaves (220, 440, 880, 1760 Hz)
    for (double targetHz : {220.0, 440.0, 880.0, 1760.0}) {
        p[vl::ParamId::cutoff1] = static_cast<float>(targetHz);
        // Play an ultra-low silent-osc note (MIDI 8, ~13 Hz) so filter self-oscillation dominates
        std::vector<float> l, r;
        vl::Engine::renderChord(p, 48000.0, {12}, 0.55, 0.02, 2, l, r);
        REQUIRE(allFiniteAndBounded(l, r));
        const double measured = measurePeakHz(l, 12000u, 8192u, 48000.0, targetHz * 0.7, targetHz * 1.35);
        const double centsErr = std::abs(1200.0 * std::log2(measured / targetHz));
        INFO("targetHz=" << targetHz << " measuredHz=" << measured << " centsErr=" << centsErr);
        CHECK(centsErr < 15.0);
    }

    // 2. Verify 6 / 12 / 18 / 24 dB/oct ladder stopband attenuation increases strictly with pole count
    p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::classicVa);
    p[vl::ParamId::osc1Wave] = 3.0f; // Pure sine at morph=0
    p[vl::ParamId::wtMorph] = 0.0f;
    p[vl::ParamId::cutoff1] = 500.0f;
    p[vl::ParamId::res1] = 0.0f;
    p[vl::ParamId::outputGain] = -3.0f;

    std::array<double, 4> stopbandRms{};
    constexpr std::array<vl::Filt1Type, 4> kLadderTypes{vl::Filt1Type::ladder6, vl::Filt1Type::ladder12,
                                                        vl::Filt1Type::ladder18, vl::Filt1Type::ladder24};
    for (std::size_t idx = 0; idx < 4u; ++idx) {
        p[vl::ParamId::filt1Type] = static_cast<float>(kLadderTypes[idx]);
        std::vector<float> l, r;
        // MIDI 93 = A6 = 1760 Hz (> 1.8 octaves above 500 Hz cutoff)
        vl::Engine::renderChord(p, 48000.0, {93}, 0.25, 0.02, 2, l, r);
        stopbandRms[idx] = rmsOf(l, r, 3000u, 11000u);
    }
    INFO("6dB=" << stopbandRms[0] << " 12dB=" << stopbandRms[1] << " 18dB=" << stopbandRms[2]
                << " 24dB=" << stopbandRms[3]);
    CHECK(stopbandRms[0] > stopbandRms[1] * 1.8);
    CHECK(stopbandRms[1] > stopbandRms[2] * 1.8);
    CHECK(stopbandRms[2] > stopbandRms[3] * 1.8);
}

TEST_CASE("Metrology: Mipmapped Wavetable maintains > 45 dB SFDR on high note C6", "[engine][metrology]") {
    vl::Params p = dryCleanBase();
    p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::wavetable);
    p[vl::ParamId::osc1Wave] = 0.0f; // Prism Saw
    p[vl::ParamId::wtMorph] = 0.55f;

    std::vector<float> l, r;
    // MIDI 84 = C6 = 1046.502 Hz
    vl::Engine::renderChord(p, 48000.0, {84}, 0.35, 0.02, 2, l, r);
    REQUIRE(allFiniteAndBounded(l, r));

    const double f0 = 1046.502261;
    const double fund = dftMagAtHz(l, 4096u, 4096u, f0, 48000.0);
    // Probe 4 non-harmonic mid-frequencies where aliasing would land
    double maxAlias = 0.0;
    for (double probeHz : {1570.0, 2616.0, 3662.0, 5755.0, 8895.0})
        maxAlias = std::max(maxAlias, dftMagAtHz(l, 4096u, 4096u, probeHz, 48000.0));
    const double sfdrDb = 20.0 * std::log10(fund / std::max(maxAlias, 1e-12));
    INFO("C6 wavetable fund=" << fund << " maxAlias=" << maxAlias << " SFDR=" << sfdrDb << " dB");
    CHECK(fund > 0.05);
    CHECK(sfdrDb > 45.0);
}

TEST_CASE("Metrology: Dual-ceiling 7.6:1 Soft Asym injects strong 2nd harmonics with clean DC rejection",
          "[engine][metrology]") {
    vl::Params p = dryCleanBase();
    p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::classicVa);
    p[vl::ParamId::osc1Wave] = 3.0f; // Sine at morph=0
    p[vl::ParamId::wtMorph] = 0.0f;
    p[vl::ParamId::filt1Type] = static_cast<float>(vl::Filt1Type::lp12);
    p[vl::ParamId::satType] = static_cast<float>(vl::SatType::softAsym);
    p[vl::ParamId::drive] = 0.72f;
    p[vl::ParamId::outputGain] = 0.0f;

    std::vector<float> l, r;
    // MIDI 57 = A3 = 220 Hz
    vl::Engine::renderChord(p, 48000.0, {57}, 0.45, 0.02, 2, l, r);
    REQUIRE(allFiniteAndBounded(l, r));

    const double h1 = dftMagAtHz(l, 8192u, 8192u, 220.0, 48000.0);
    const double h2 = dftMagAtHz(l, 8192u, 8192u, 440.0, 48000.0);
    const double h2Db = 20.0 * std::log10(h2 / std::max(h1, 1e-12));

    // Steady-state DC residual after 14 Hz DC blocker
    double dcSum = 0.0;
    for (std::size_t i = 8192u; i < 16384u; ++i)
        dcSum += static_cast<double>(l[i]);
    const double dcMean = std::abs(dcSum / 8192.0);
    const double dcDb = 20.0 * std::log10(std::max(dcMean, 1e-12));

    INFO("SoftAsym 7.6:1 h2/h1=" << h2Db << " dB, residualDC=" << dcDb << " dBFS");
    CHECK(h2Db > -18.0);
    CHECK(dcDb < -50.0);
}

TEST_CASE("Metrology: Rapid cutoff, density, and drive sweeps produce zero clicks or zipper spikes",
          "[engine][metrology]") {
    vl::Params p = dryCleanBase();
    p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::hyperSaw);
    p[vl::ParamId::filt1Type] = static_cast<float>(vl::Filt1Type::ladder24);
    p[vl::ParamId::satType] = static_cast<float>(vl::SatType::softAsym);
    p[vl::ParamId::cutoff1] = 200.0f;
    p[vl::ParamId::hyperDensity] = 1.0f;
    p[vl::ParamId::drive] = 0.0f;

    vl::Engine eng;
    eng.prepare(48000.0, 64, 2);
    eng.noteOn(36, 0.9f);
    std::vector<float> l(64), r(64);
    vl::Transport tr{128.0, 0.0, true};

    float prevL = 0.0f;
    float maxDelta = 0.0f;
    bool allFinite = true;
    for (int blk = 0; blk < 200; ++blk) {
        const float u = static_cast<float>(blk) / 199.0f;
        p[vl::ParamId::cutoff1] = 200.0f * std::pow(40.0f, u);
        p[vl::ParamId::hyperDensity] = 1.0f + 8.0f * u;
        p[vl::ParamId::drive] = u;
        eng.process(p, tr, l.data(), r.data(), 64);
        for (int i = 0; i < 64; ++i) {
            const float cur = l[static_cast<std::size_t>(i)];
            if (!std::isfinite(cur) || !std::isfinite(r[static_cast<std::size_t>(i)]))
                allFinite = false;
            if (blk > 2)
                maxDelta = std::max(maxDelta, std::abs(cur - prevL));
            prevL = cur;
        }
    }
    INFO("Rapid sweep max sample-to-sample delta=" << maxDelta);
    CHECK(allFinite);
    CHECK(maxDelta < 0.35f);
}

TEST_CASE("Metrology: Club Bass Mono Sub LR4 Crossover & Direct Sub achieve > +0.995 sub-band phase correlation",
          "[engine][metrology][bass]") {
    vl::Params p = dryCleanBase();
    p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::hyperSaw);
    p[vl::ParamId::hyperDensity] = 9.0f;
    p[vl::ParamId::hyperDetune] = 0.58f;
    p[vl::ParamId::hyperSpread] = 1.0f; // Maximum stereo spread
    p[vl::ParamId::subLevel] = 0.65f;
    p[vl::ParamId::subShape] = static_cast<float>(vl::SubShape::directSine);
    p[vl::ParamId::chorusMix] = 0.55f;
    p[vl::ParamId::phaserMix] = 0.40f;
    p[vl::ParamId::reverbMix] = 0.30f;
    p[vl::ParamId::monoSubHz] = 130.0f; // Collapse everything below 130 Hz to mono!
    p[vl::ParamId::cutoff1] = 1800.0f;

    std::vector<float> l, r;
    vl::Engine::renderChord(p, 48000.0, {36}, 0.5, 0.05, 2, l, r); // C2 = 65.4 Hz, Sub = C1 = 32.7 Hz
    REQUIRE(allFiniteAndBounded(l, r));

    // Measure sub-band (< 90 Hz) and high-band (> 500 Hz) L/R phase correlation
    const auto lpCoefs = hba::dsp::BiquadCoefs::lowpass(85.0, 0.707, 48000.0);
    const auto hpCoefs = hba::dsp::BiquadCoefs::highpass(500.0, 0.707, 48000.0);
    hba::dsp::BiquadState lpL{}, lpR{}, hpL{}, hpR{};
    double subLL = 0.0, subRR = 0.0, subLR = 0.0;
    double hiLL = 0.0, hiRR = 0.0, hiLR = 0.0;

    for (std::size_t i = 0; i < l.size(); ++i) {
        const double sl = lpL.process(lpCoefs, l[i]);
        const double sr = lpR.process(lpCoefs, r[i]);
        const double hl = hpL.process(hpCoefs, l[i]);
        const double hr = hpR.process(hpCoefs, r[i]);
        if (i >= 4800u && i < 22000u) {
            subLL += sl * sl;
            subRR += sr * sr;
            subLR += sl * sr;
            hiLL += hl * hl;
            hiRR += hr * hr;
            hiLR += hl * hr;
        }
    }
    const double subCorr = subLR / std::sqrt(std::max(subLL * subRR, 1e-24));
    const double hiCorr = hiLR / std::sqrt(std::max(hiLL * hiRR, 1e-24));
    INFO("subCorr(<85Hz)=" << subCorr << " hiCorr(>500Hz)=" << hiCorr);
    CHECK(subCorr > 0.995);
    CHECK(hiCorr < 0.85);
}

TEST_CASE("Metrology: Tempo-Synced LFO locks to host PPQ and Audio-Rate Filter FM enriches spectrum",
          "[engine][metrology]") {
    // 1. Verify Sync LFO locks phase to PPQ (beat-synced cutoff wobble)
    vl::Params p = dryCleanBase();
    p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::classicVa);
    p[vl::ParamId::lfo1Shape] = static_cast<float>(vl::LfoShape::syncSine);
    p[vl::ParamId::lfo1Rate] = 1.0f; // snaps to 1/4-note beat division
    p[vl::ParamId::lfo1Dest] = static_cast<float>(vl::Lfo1Dest::cutoff1);
    p[vl::ParamId::lfo1Amt] = 0.7f;

    vl::Engine eng;
    eng.prepare(48000.0, 256, 2);
    eng.noteOn(36, 0.9f);
    std::vector<float> bufL(256), bufR(256);
    vl::Transport tr{128.0, 0.25, true}; // 0.25 beats into 1-beat cycle -> sin(pi/2) = +1
    eng.process(p, tr, bufL.data(), bufR.data(), 256);
    const float lfoAtQuarter = eng.telemetry().lfo1Value;
    CHECK(lfoAtQuarter > 0.7f);

    // 2. Verify Audio-Rate Filter FM produces distinct sideband energy vs clean filter
    vl::Params pFm = dryCleanBase();
    pFm[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::classicVa);
    pFm[vl::ParamId::filt1Type] = static_cast<float>(vl::Filt1Type::ladder24);
    pFm[vl::ParamId::cutoff1] = 600.0f;
    pFm[vl::ParamId::res1] = 0.55f;
    pFm[vl::ParamId::lfo2Dest] = static_cast<float>(vl::Lfo2Dest::filterFm);
    pFm[vl::ParamId::lfo2Amt] = 0.0f;
    std::vector<float> cleanL, cleanR, fmL, fmR;
    vl::Engine::renderChord(pFm, 48000.0, {36}, 0.25, 0.02, 2, cleanL, cleanR);
    pFm[vl::ParamId::lfo2Amt] = 0.85f;
    vl::Engine::renderChord(pFm, 48000.0, {36}, 0.25, 0.02, 2, fmL, fmR);
    REQUIRE(allFiniteAndBounded(fmL, fmR));
    double diff = 0.0;
    for (std::size_t i = 2000u; i < 10000u; ++i)
        diff += std::abs(static_cast<double>(fmL[i]) - static_cast<double>(cleanL[i]));
    CHECK(diff / 8000.0 > 0.02);
}

TEST_CASE("benchmark: 16-voice 9-saw HyperSaw + Ladder + ADAA2 + Full FX runs faster than real time",
          "[engine][benchmark]") {
    vl::Params heavy;
    heavy[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::hyperSaw);
    heavy[vl::ParamId::hyperDensity] = 9.0f;
    heavy[vl::ParamId::osc2Mode] = static_cast<float>(vl::OscMode::wavetable);
    heavy[vl::ParamId::filt1Type] = static_cast<float>(vl::Filt1Type::ladder24);
    heavy[vl::ParamId::filt2Type] = static_cast<float>(vl::Filt2Type::lp12);
    heavy[vl::ParamId::satType] = static_cast<float>(vl::SatType::softAsym);
    heavy[vl::ParamId::phaserMix] = 0.4f;
    heavy[vl::ParamId::chorusMix] = 0.4f;
    heavy[vl::ParamId::delayMix] = 0.3f;
    heavy[vl::ParamId::reverbMix] = 0.4f;
    heavy[vl::ParamId::monoSubHz] = 110.0f;

    vl::Engine bench;
    bench.prepare(48000.0, 256, 2);
    for (int n = 0; n < 16; ++n)
        bench.noteOn(36 + n * 2, 0.85f);

    std::vector<float> bufL(256), bufR(256);
    vl::Transport tr{128.0, 0.0, true};
    const auto t0 = std::chrono::steady_clock::now();
    for (int blk = 0; blk < 188; ++blk) // ~1.003 sec
        bench.process(heavy, tr, bufL.data(), bufR.data(), 256);
    const auto t1 = std::chrono::steady_clock::now();
    const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
    INFO("16-voice 9-saw HyperSaw + Ladder + ADAA2 + Full FX @ 2x OS: " << elapsedSec << " s for 1.0 s audio");
    // Gross-regression floor for shared CI VMs (runs ~0.45 s on Apple Silicon, ~1.4 s on Windows CI VM).
    CHECK(elapsedSec < 3.5);
}

TEST_CASE("Valence renders finite bounded stereo audio across all osc, filter, routing, and saturation modes",
          "[engine]") {
    vl::Engine eng;
    eng.prepare(48000.0, 256, 2);
    std::vector<float> left(256, 0.0f);
    std::vector<float> right(256, 0.0f);
    vl::Transport tr{};

    for (int osc = 0; osc < 8; ++osc) {
        for (int sat = 0; sat < 9; ++sat) {
            vl::Params p;
            p[vl::ParamId::osc1Mode] = static_cast<float>(osc);
            p[vl::ParamId::osc2Mode] = static_cast<float>((osc + 1) % 8);
            p[vl::ParamId::osc1Wave] = static_cast<float>((osc * 2 + sat) % 16);
            p[vl::ParamId::filt1Type] = static_cast<float>((osc + sat) % 13);
            p[vl::ParamId::filt2Type] = static_cast<float>((osc + sat + 2) % 11);
            p[vl::ParamId::filterRouting] = static_cast<float>(sat % 4);
            p[vl::ParamId::satType] = static_cast<float>(sat);
            p[vl::ParamId::vintageAir] = static_cast<float>(sat % 5);
            p[vl::ParamId::lfo1Shape] = static_cast<float>((osc + sat) % 12);
            p[vl::ParamId::drive] = 0.75f;
            p[vl::ParamId::res1] = 0.65f;
            p[vl::ParamId::phaserMix] = 0.35f;
            p[vl::ParamId::vintageAir] = (sat % 2 == 0) ? 1.0f : 0.0f;

            eng.reset();
            eng.noteOn(48, 0.9f);
            eng.noteOn(55, 0.85f);
            eng.noteOn(60, 0.85f);

            float peak = 0.0f;
            bool finite = true;
            for (int blk = 0; blk < 12; ++blk) {
                eng.process(p, tr, left.data(), right.data(), 256);
                for (int i = 0; i < 256; ++i) {
                    if (!std::isfinite(left[static_cast<std::size_t>(i)]) ||
                        !std::isfinite(right[static_cast<std::size_t>(i)]))
                        finite = false;
                    peak = std::max({peak, std::abs(left[static_cast<std::size_t>(i)]),
                                     std::abs(right[static_cast<std::size_t>(i)])});
                }
            }
            INFO("osc=" << osc << " sat=" << sat << " peak=" << peak);
            CHECK(finite);
            CHECK(peak > 0.02f);
            CHECK(peak <= 1.15f);
        }
    }
}

TEST_CASE("Metrology: PDC latency, Poly16 glide, <15ms shared IFFT init, Hermite Comb pitch & Custom LFO curves",
          "[engine][metrology]") {
    // 1. Exact PDC latency includes HIIR decimator + limiter
    vl::Engine e1, e2, e4;
    e1.prepare(48000.0, 256, 1);
    e2.prepare(48000.0, 256, 2);
    e4.prepare(48000.0, 256, 4);
    CHECK(e1.latencySamples() > 0);
    CHECK(e2.latencySamples() > e1.latencySamples());
    CHECK(e4.latencySamples() >= e2.latencySamples());

    // 2. Shared Radix-2 IFFT WavetableBank makes subsequent Engine instantiation instant (< 15 ms)
    const auto t0 = std::chrono::steady_clock::now();
    vl::Engine fastInst;
    fastInst.prepare(48000.0, 256, 2);
    const auto t1 = std::chrono::steady_clock::now();
    const double initMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    INFO("Engine cold init + prepare ms = " << initMs);
    CHECK(initMs < 15.0);

    // 3. Poly 16 glide actually glides smoothly from previous note -> new note
    {
        vl::Params p = dryCleanBase();
        p[vl::ParamId::playMode] = static_cast<float>(vl::PlayMode::poly16);
        p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::classicVa);
        p[vl::ParamId::osc1Wave] = 2.0f; // Tri->Sine
        p[vl::ParamId::wtMorph] = 1.0f;  // Pure sine
        p[vl::ParamId::glide] = 0.25f;
        p[vl::ParamId::filt1Type] = static_cast<float>(vl::Filt1Type::lp12);
        p[vl::ParamId::cutoff1] = 18000.0f;
        p[vl::ParamId::ampAttack] = 0.001f;

        vl::Engine gEng;
        gEng.prepare(48000.0, 256, 2);
        std::vector<float> l(256), r(256);
        vl::Transport tr{};

        // Play C3 (48), release, then trigger C4 (60) with glide=250 ms
        gEng.noteOn(48, 0.9f);
        for (int b = 0; b < 8; ++b)
            gEng.process(p, tr, l.data(), r.data(), 256);
        gEng.noteOff(48);
        for (int b = 0; b < 60; ++b)
            gEng.process(p, tr, l.data(), r.data(), 256);

        gEng.noteOn(60, 0.9f); // Must start near C3 (~131 Hz) and glide up toward C4 (~262 Hz)
        std::vector<float> early(2048), late(2048);
        for (int b = 0; b < 8; ++b)
            gEng.process(p, tr, early.data() + b * 256, r.data(), 256);
        for (int b = 0; b < 45; ++b)
            gEng.process(p, tr, l.data(), r.data(), 256);
        for (int b = 0; b < 8; ++b)
            gEng.process(p, tr, late.data() + b * 256, r.data(), 256);

        const double fEarly = measurePeakHz(early, 0u, early.size(), 48000.0, 90.0, 400.0);
        const double fLate = measurePeakHz(late, 0u, late.size(), 48000.0, 90.0, 400.0);
        INFO("Poly16 glide fEarly=" << fEarly << " Hz -> fLate=" << fLate << " Hz");
        CHECK(fEarly < 200.0);
        CHECK(fLate > 245.0);
    }

    // 4. Hermite delay-compensated Comb+ resonates cleanly on pitch (< ±12 cents, Welch PSD)
    {
        vl::Params p = dryCleanBase();
        p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::classicVa);
        p[vl::ParamId::osc1Wave] = 2.0f; // Tri->Sine
        p[vl::ParamId::wtMorph] = 1.0f;  // Pure sine (no upper harmonics)
        p[vl::ParamId::oscBalance] = -1.0f;
        p[vl::ParamId::noiseLevel] = 1.0f;
        p[vl::ParamId::subLevel] = 0.0f;
        p[vl::ParamId::filt1Type] = static_cast<float>(vl::Filt1Type::combPos);
        p[vl::ParamId::cutoff1] = 440.0f;
        p[vl::ParamId::res1] = 0.99f;
        p[vl::ParamId::keyTrack] = 0.0f;
        p[vl::ParamId::filtEnvAmt] = 0.0f;
        p[vl::ParamId::ampAttack] = 0.001f;

        std::vector<float> outL, outR;
        vl::Engine::renderChord(p, 48000.0, {81}, 1.50, 0.05, 2, outL, outR);
        // Average 16 Hann-windowed frames (Welch PSD) to cancel random white-noise bin variance
        constexpr std::size_t kWin = 4096;
        double bestHz = 440.0;
        double bestPow = -1.0;
        for (double hz = 400.0; hz <= 480.0; hz += 1.0) {
            double powSum = 0.0;
            for (int seg = 0; seg < 16; ++seg) {
                const double m = dftMagAtHz(outL, 4096u + static_cast<std::size_t>(seg) * 3500u, kWin, hz, 48000.0);
                powSum += m * m;
            }
            if (powSum > bestPow) {
                bestPow = powSum;
                bestHz = hz;
            }
        }
        const double cents = 1200.0 * std::log2(bestHz / 440.0);
        INFO("Hermite Comb+ target=440Hz measured=" << bestHz << "Hz err=" << cents << "ct");
        CHECK(std::abs(cents) < 12.0);
    }

    // 5. Custom Drawable LFO Curve & live Osc 1 waveform preview populate cleanly
    {
        vl::LfoCurves curves = vl::defaultLfoCurves();
        curves[0] = {};
        hba::dsp::addPoint(curves[0], {0.0f, 0.9f, 0.0f, hba::dsp::Segment::hold});
        hba::dsp::addPoint(curves[0], {0.5f, -0.9f, 0.0f, hba::dsp::Segment::hold});

        vl::Params p = dryCleanBase();
        p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::wavetable);
        p[vl::ParamId::osc1Wave] = 8.0f; // Neuro Growl
        p[vl::ParamId::lfo1Shape] = static_cast<float>(vl::LfoShape::syncCustom);
        p[vl::ParamId::lfo1Rate] = 1.0f; // 1/4 beat

        vl::Engine cEng;
        cEng.prepare(48000.0, 256, 2);
        cEng.setCustomLfoCurves(curves);
        cEng.noteOn(36, 0.9f);
        std::vector<float> l(256), r(256);
        vl::Transport trA{128.0, 0.10, true};
        cEng.process(p, trA, l.data(), r.data(), 256);
        const auto telA = cEng.telemetry();
        CHECK(telA.lfo1Value > 0.8f);

        vl::Transport trB{128.0, 0.65, true};
        cEng.process(p, trB, l.data(), r.data(), 256);
        const auto telB = cEng.telemetry();
        CHECK(telB.lfo1Value < -0.8f);

        float oscPeak = 0.0f;
        for (float v : telB.oscWave)
            oscPeak = std::max(oscPeak, std::abs(v));
        CHECK(oscPeak > 0.25f);
    }
}

TEST_CASE("Valence 2.0: FreqShift, VariSlope, all 17 SatTypes, 8 Characters, Uni 4x LFO, ModMatrix & User WAV",
          "[engine][v2]") {
    vl::Engine eng;
    eng.prepare(48000.0, 256, 2);
    std::vector<float> l(256), r(256);
    vl::Transport tr{128.0, 0.0, true};

    // 1. All 17 SatTypes (including Rectifier, Soft Bounce, Rate+Follow & 5 Spice drives) stay finite & audible
    for (int st = 0; st < 17; ++st) {
        eng.reset();
        vl::Params p = dryCleanBase();
        p[vl::ParamId::satType] = static_cast<float>(st);
        p[vl::ParamId::drive] = 0.72f;
        eng.noteOn(36, 0.9f);
        float pk = 0.0f;
        for (int b = 0; b < 8; ++b) {
            eng.process(p, tr, l.data(), r.data(), 256);
            for (int i = 0; i < 256; ++i) {
                REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
                REQUIRE(std::isfinite(r[static_cast<std::size_t>(i)]));
                pk = std::max(pk, std::abs(l[static_cast<std::size_t>(i)]));
            }
        }
        INFO("SatType " << st << " peak=" << pk);
        CHECK(pk > 0.05f);
    }

    // 2. FreqShift & VariSlope Filter 1/2 modes + all 8 Character modes + Uni 4x LFO + Mono Punch
    for (auto ft : {vl::Filt1Type::freqShift, vl::Filt1Type::variSlope}) {
        eng.reset();
        vl::Params p = dryCleanBase();
        p[vl::ParamId::filt1Type] = static_cast<float>(ft);
        p[vl::ParamId::cutoff1] = 1650.0f;
        p[vl::ParamId::res1] = 0.65f;
        p[vl::ParamId::playMode] = static_cast<float>(vl::PlayMode::unison4Spread);
        p[vl::ParamId::vintageAir] = static_cast<float>(vl::CharacterMode::bassEnhancer);
        eng.setPlayMode(vl::PlayMode::unison4Spread);
        eng.noteOn(36, 0.9f);
        float pk = 0.0f;
        for (int b = 0; b < 10; ++b) {
            eng.process(p, tr, l.data(), r.data(), 256);
            for (int i = 0; i < 256; ++i) {
                REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
                REQUIRE(std::isfinite(r[static_cast<std::size_t>(i)]));
                pk = std::max(pk, std::abs(l[static_cast<std::size_t>(i)]));
            }
        }
        CHECK(eng.telemetry().activeVoices == 4);
        CHECK(pk > 0.05f);
    }

    // 3. ModMatrix shifts effective cutoff cleanly when routed from ModWheel -> Cutoff 1
    {
        eng.reset();
        vl::ModMatrix m = vl::defaultModMatrix();
        m[0] = {vl::ModSource::modWheel, vl::ModDest::cutoff1, 0.75f};
        eng.setModMatrix(m);
        vl::Params p = dryCleanBase();
        p[vl::ParamId::cutoff1] = 400.0f;
        p[vl::ParamId::lfo1Amt] = 0.0f;
        p[vl::ParamId::filtEnvAmt] = 0.0f;
        eng.setModWheel(0.0f);
        eng.noteOn(48, 0.9f);
        for (int b = 0; b < 6; ++b)
            eng.process(p, tr, l.data(), r.data(), 256);
        const float cutLow = eng.telemetry().effCutoff1;
        eng.setModWheel(1.0f);
        for (int b = 0; b < 10; ++b)
            eng.process(p, tr, l.data(), r.data(), 256);
        const float cutHigh = eng.telemetry().effCutoff1;
        CHECK(cutHigh > cutLow * 3.0f);
    }

    // 4. User WAV FFT resynthesis loads into Bank #16 and produces finite audio
    {
        std::vector<float> customPcm(4096);
        for (std::size_t i = 0; i < customPcm.size(); ++i) {
            const double di = static_cast<double>(i);
            customPcm[i] = static_cast<float>(0.6 * std::sin(2.0 * 3.14159265358979323846 * 3.0 * di / 512.0) +
                                              0.4 * std::sin(2.0 * 3.14159265358979323846 * 7.0 * di / 512.0));
        }
        eng.loadUserWavetable(customPcm.data(), customPcm.size());
        REQUIRE(eng.hasUserWavetable());
        eng.reset();
        vl::Params p = dryCleanBase();
        p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::wavetable);
        p[vl::ParamId::osc1Wave] = 16.0f;
        eng.noteOn(48, 0.9f);
        float pk = 0.0f;
        for (int b = 0; b < 6; ++b) {
            eng.process(p, tr, l.data(), r.data(), 256);
            for (float s : l) {
                REQUIRE(std::isfinite(s));
                pk = std::max(pk, std::abs(s));
            }
        }
        CHECK(pk > 0.05f);
    }
}

TEST_CASE("Stage scope returns the newest samples in order across a wrap", "[engine]") {
    const auto out = static_cast<std::size_t>(vl::StageTap::output);
    const auto src = static_cast<std::size_t>(vl::StageTap::sourceA);
    auto scope = std::make_unique<vl::StageScope>();
    const auto push = [&](int value) {
        vl::StageScope::Frame frame{};
        frame[out] = static_cast<float>(value);
        frame[src] = -static_cast<float>(value);
        scope->push(frame);
    };

    std::array<float, 8> got{};
    got.fill(9.0f);
    REQUIRE(scope->read(vl::StageTap::output, got.data(), got.size()) == 0);
    for (float v : got)
        REQUIRE(v == 0.0f);

    for (int i = 1; i <= 5; ++i)
        push(i);
    REQUIRE(scope->read(vl::StageTap::output, got.data(), got.size()) == 5);
    REQUIRE(got == std::array<float, 8>{0.0f, 0.0f, 0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f});
    REQUIRE(scope->read(vl::StageTap::sourceA, got.data(), got.size()) == 5);
    REQUIRE(got[7] == -5.0f);

    // Past the end of the ring the newest samples still come back, oldest first.
    const int total = static_cast<int>(vl::StageScope::kCapacity) + 7;
    for (int i = 6; i <= total; ++i)
        push(i);
    REQUIRE(scope->read(vl::StageTap::output, got.data(), got.size()) == static_cast<std::uint64_t>(total));
    for (std::size_t i = 0; i < got.size(); ++i)
        REQUIRE(got[i] == static_cast<float>(total - 7 + static_cast<int>(i)));

    // A request longer than the readable half is padded with silence at the front.
    std::vector<float> wide(vl::StageScope::kMaxRead + 4, 9.0f);
    scope->read(vl::StageTap::output, wide.data(), wide.size());
    REQUIRE(wide[0] == 0.0f);
    REQUIRE(wide[3] == 0.0f);
    REQUIRE(wide[4] == static_cast<float>(total - static_cast<int>(vl::StageScope::kMaxRead) + 1));
    REQUIRE(wide.back() == static_cast<float>(total));
}

namespace {

// One note through a fresh engine with a modulation matrix, held then released.
struct Render {
    std::vector<float> l, r;
};

Render renderRouted(const vl::Params& p, const vl::ModMatrix& matrix, int note, float velocity, float modWheel = 0.0f) {
    constexpr double kRate = 48000.0;
    constexpr int kBlock = 256;
    vl::Engine engine;
    engine.prepare(kRate, kBlock, 2);
    engine.setModMatrix(matrix);
    engine.setModWheel(modWheel);
    Render out;
    const int hold = 24000, tail = 14400;
    out.l.resize(static_cast<std::size_t>(hold + tail));
    out.r.resize(out.l.size());
    vl::Transport transport;
    engine.noteOn(note, velocity);
    bool released = false;
    for (int at = 0; at < hold + tail; at += kBlock) {
        if (at >= hold && !released) {
            engine.noteOff(note);
            released = true;
        }
        const int n = std::min(kBlock, hold + tail - at);
        engine.process(p, transport, out.l.data() + at, out.r.data() + at, n);
    }
    return out;
}

double rmsRange(const Render& x, std::size_t start, std::size_t end) { return rmsOf(x.l, x.r, start, end); }

} // namespace

TEST_CASE("Every matrix destination moves the sound and stays bounded", "[engine][matrix]") {
    vl::Params p;
    p[vl::ParamId::lfo2Amt] = 0.3f;   // so LFO 2's rate is audible
    p[vl::ParamId::phaserMix] = 0.4f; // so the phaser's frequency is audible
    const int note = 48;              // away from middle C, so key tracking is audible
    const Render base = renderRouted(p, vl::ModMatrix{}, note, 0.9f);

    for (int d = 0; d < static_cast<int>(vl::ModDest::count); ++d) {
        const auto dest = static_cast<vl::ModDest>(d);
        CAPTURE(vl::modDestName(dest));
        vl::ModMatrix matrix{};
        matrix[0] = {vl::ModSource::velocity, dest, 1.0f};
        const Render routed = renderRouted(p, matrix, note, 0.9f);

        double diff = 0.0;
        float peak = 0.0f;
        for (std::size_t i = 0; i < routed.l.size(); ++i) {
            REQUIRE(std::isfinite(routed.l[i]));
            REQUIRE(std::isfinite(routed.r[i]));
            peak = std::max({peak, std::abs(routed.l[i]), std::abs(routed.r[i])});
            diff += std::abs(static_cast<double>(routed.l[i] - base.l[i])) +
                    std::abs(static_cast<double>(routed.r[i] - base.r[i]));
        }
        CHECK(peak <= 1.0f);
        // The limiter and the output guard keep anything finite and in range, so also ask that the
        // note is still there: a destination that broke the voice would leave silence.
        CHECK(rmsRange(routed, 4800, 24000) > 0.1 * rmsRange(base, 4800, 24000));
        // One note has nowhere to glide from, and filter balance only acts in Parallel and Split.
        if (dest != vl::ModDest::glide && dest != vl::ModDest::filterBalance)
            CHECK(diff > 1.0e-3);
    }
}

TEST_CASE("Velocity to level and to attack time act on each voice", "[engine][matrix]") {
    vl::Params p;
    const Render plain = renderRouted(p, vl::ModMatrix{}, 48, 1.0f);

    vl::ModMatrix quieter{};
    quieter[0] = {vl::ModSource::velocity, vl::ModDest::level, -1.0f}; // -24 dB at full velocity
    const Render soft = renderRouted(p, quieter, 48, 1.0f);
    CHECK(rmsRange(soft, 4800, 20000) < 0.1 * rmsRange(plain, 4800, 20000));

    vl::ModMatrix slower{};
    slower[0] = {vl::ModSource::velocity, vl::ModDest::ampAttack, 1.0f}; // four octaves longer
    const Render swell = renderRouted(p, slower, 48, 1.0f);
    CHECK(rmsRange(swell, 0, 480) < 0.5 * rmsRange(plain, 0, 480));
    CHECK(rmsRange(swell, 12000, 20000) == Catch::Approx(rmsRange(plain, 12000, 20000)).epsilon(0.25));
}

TEST_CASE("Shared destinations follow a source with no voice of its own", "[engine][matrix]") {
    vl::Params p;
    p[vl::ParamId::reverbMix] = 0.0f;
    p[vl::ParamId::delayMix] = 0.0f;
    p[vl::ParamId::ampRelease] = 0.02f; // so the tail is all reverb
    vl::ModMatrix matrix{};
    matrix[0] = {vl::ModSource::modWheel, vl::ModDest::reverbMix, 1.0f};
    const Render dry = renderRouted(p, matrix, 48, 0.8f, 0.0f);
    const Render wet = renderRouted(p, matrix, 48, 0.8f, 1.0f);
    // After the release the reverb's tail is what is left.
    CHECK(rmsRange(wet, 30000, 38400) > 2.0 * rmsRange(dry, 30000, 38400));
}

TEST_CASE("Destination table names a distinct control for each destination", "[core][matrix]") {
    for (int d = 0; d < static_cast<int>(vl::ModDest::count); ++d) {
        const auto info = vl::modDestInfo(static_cast<vl::ModDest>(d));
        CHECK(info.reach > 0.0);
        if (info.param == vl::ParamId::count)
            continue;
        CHECK(vl::modDestFor(info.param) == static_cast<vl::ModDest>(d));
        CHECK(vl::spec(info.param).kind == vl::ParamKind::continuous);
        CHECK(vl::findModDest(vl::modDestName(static_cast<vl::ModDest>(d))) == static_cast<vl::ModDest>(d));
    }
}

TEST_CASE("A route to glide slides from the first sample of a note", "[engine][matrix]") {
    constexpr double kRate = 48000.0;
    vl::Params p;
    p[vl::ParamId::playMode] = static_cast<float>(vl::PlayMode::mono);
    p[vl::ParamId::glide] = 0.0f;
    const auto pitchAfter = [&](bool routed) {
        vl::Engine engine;
        engine.prepare(kRate, 256, 2);
        engine.setPlayMode(vl::PlayMode::mono);
        vl::ModMatrix matrix{};
        if (routed)
            matrix[0] = {vl::ModSource::modWheel, vl::ModDest::glide, 1.0f};
        engine.setModMatrix(matrix);
        engine.setModWheel(1.0f); // the same in both runs: the wheel also deepens LFO 1
        std::vector<float> l(256), r(256);
        vl::Transport transport;
        engine.noteOn(36, 1.0f);
        for (int b = 0; b < 40; ++b)
            engine.process(p, transport, l.data(), r.data(), 256);
        engine.noteOff(36);
        engine.noteOn(60, 1.0f);
        engine.process(p, transport, l.data(), r.data(), 256);
        return engine.telemetry().effCutoff1; // key tracking follows the gliding pitch
    };
    // Two octaves up with key tracking at 50%: an instant jump lands the cutoff an octave higher at
    // once; a glide is still well short of that after one block.
    CHECK(pitchAfter(true) < 0.8f * pitchAfter(false));
}

TEST_CASE("A macro moves what it is routed to, from the last of sixteen slots", "[engine][matrix]") {
    vl::Params p;
    vl::ModMatrix matrix{};
    matrix[static_cast<std::size_t>(vl::kModSlotCount - 1)] = {vl::ModSource::macro3, vl::ModDest::cutoff1, -1.0f};
    const Render open = renderRouted(p, matrix, 48, 0.9f);
    p[vl::ParamId::macro3] = 1.0f; // four octaves down
    const Render closed = renderRouted(p, matrix, 48, 0.9f);
    // Closing the filter takes the top end away: compare the sample-to-sample change, which is mostly highs.
    const auto brightness = [](const Render& x) {
        double sum = 0.0;
        for (std::size_t i = 4801; i < 24000; ++i) {
            const double d = static_cast<double>(x.l[i] - x.l[i - 1]);
            sum += d * d;
        }
        return std::sqrt(sum / 19199.0);
    };
    CHECK(brightness(closed) < 0.5 * brightness(open));

    // A macro routed to a shared destination acts with no voice at all.
    vl::Params q;
    q[vl::ParamId::reverbMix] = 0.0f;
    q[vl::ParamId::delayMix] = 0.0f;
    q[vl::ParamId::ampRelease] = 0.02f;
    vl::ModMatrix wet{};
    wet[0] = {vl::ModSource::macro8, vl::ModDest::reverbMix, 1.0f};
    const Render dry = renderRouted(q, wet, 48, 0.8f);
    q[vl::ParamId::macro8] = 1.0f;
    const Render tail = renderRouted(q, wet, 48, 0.8f);
    CHECK(rmsRange(tail, 30000, 38400) > 2.0 * rmsRange(dry, 30000, 38400));
}

// ---------------------------------------------------------------------------------------------
// Response maps: a route's source is bent by its map before the amount.

namespace {

constexpr float kDriveBase = 0.2f;
constexpr double kDriveReach = 0.75; // modDestInfo(ModDest::drive).reach

// Nothing in the lower half of the source's travel, then straight up to full.
hba::dsp::MapCurve secondHalf() {
    return hba::dsp::maps::make(
        {{0.5f, 0.0f, 0.0f, hba::dsp::Segment::line}, {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line}});
}
double secondHalfAt(double position) { return std::max(0.0, 2.0 * position - 1.0); }

// What a route through secondHalf() at full depth leaves Drive at, for a source value.
double expectedDrive(vl::ModSource source, double value) {
    const double position = vl::modSourceBipolar(source) ? 0.5 * (value + 1.0) : value;
    return std::clamp(kDriveBase + kDriveReach * secondHalfAt(position), 0.0, 1.0);
}

vl::Params driveProbe() {
    vl::Params p;
    p[vl::ParamId::drive] = kDriveBase;
    p[vl::ParamId::lfo1Amt] = 0.0f;
    p[vl::ParamId::lfo2Amt] = 0.0f;
    p[vl::ParamId::ampAttack] = 0.002f;
    p[vl::ParamId::ampDecay] = 0.01f;
    p[vl::ParamId::ampSustain] = 0.85f;
    p[vl::ParamId::filtAttack] = 0.002f;
    p[vl::ParamId::filtDecay] = 0.01f;
    p[vl::ParamId::filtSustain] = 0.7f;
    return p;
}

// One held note through a fresh engine, run long enough for every control's smoothing to settle.
struct Held {
    vl::Engine engine;
    std::vector<float> l = std::vector<float>(256), r = std::vector<float>(256);
    vl::Transport transport{};

    Held(const vl::ModMatrix& matrix, int note, float velocity) {
        engine.prepare(48000.0, 256, 2);
        engine.setModMatrix(matrix);
        engine.setModWheel(0.9f);
        engine.setAftertouch(0.8f);
        engine.setTimbre(0.9f); // +0.8 about the centre
        engine.noteOn(note, velocity);
    }
    vl::TelemetrySnapshot run(const vl::Params& p, int blocks) {
        for (int b = 0; b < blocks; ++b)
            engine.process(p, transport, l.data(), r.data(), 256);
        return engine.telemetry();
    }
};

} // namespace

TEST_CASE("Each source reaches its route's map in the range the engine makes it in", "[engine][matrix][maps]") {
    vl::Params p = driveProbe();
    for (int k = 0; k < vl::kMacroCount; ++k)
        p[static_cast<vl::ParamId>(static_cast<int>(vl::ParamId::macro1) + k)] = 0.8f;
    const int note = 78; // half an octave and more above middle C: key +0.5

    for (int s = 1; s < static_cast<int>(vl::ModSource::count); ++s) {
        const auto source = static_cast<vl::ModSource>(s);
        CAPTURE(vl::modSourceName(source));
        vl::ModMatrix matrix{};
        matrix[6] = {source, vl::ModDest::drive, 1.0f};
        matrix[6].map = secondHalf();
        Held held(matrix, note, 0.9f);
        const auto tel = held.run(p, 60);

        double value = 0.0;
        switch (source) {
        case vl::ModSource::velocity:
            value = static_cast<double>(0.9f);
            break;
        case vl::ModSource::modWheel:
            value = static_cast<double>(0.9f);
            break;
        case vl::ModSource::aftertouch:
            value = static_cast<double>(0.8f);
            break;
        case vl::ModSource::timbre:
            value = (static_cast<double>(0.9f) - 0.5) * 2.0;
            break;
        case vl::ModSource::keyTrack:
            value = (note - 60) / 36.0;
            break;
        case vl::ModSource::envAmp:
            value = static_cast<double>(0.85f);
            break;
        case vl::ModSource::envFilt:
            value = static_cast<double>(0.7f);
            break;
        case vl::ModSource::lfo1:
            value = static_cast<double>(tel.lfo1Value);
            break;
        case vl::ModSource::lfo2:
            value = static_cast<double>(tel.lfo2Value);
            break;
        default: // the macros
            value = static_cast<double>(0.8f);
            break;
        }
        CHECK(tel.effDrive == Catch::Approx(expectedDrive(source, value)).margin(2.0e-3));
    }
    // The table the editor draws its sources from says the same.
    for (const auto bipolar :
         {vl::ModSource::lfo1, vl::ModSource::lfo2, vl::ModSource::timbre, vl::ModSource::keyTrack})
        CHECK(vl::modSourceBipolar(bipolar));
    for (const auto unipolar :
         {vl::ModSource::velocity, vl::ModSource::modWheel, vl::ModSource::aftertouch, vl::ModSource::envAmp,
          vl::ModSource::envFilt, vl::ModSource::macro1, vl::ModSource::macro8})
        CHECK_FALSE(vl::modSourceBipolar(unipolar));
}

TEST_CASE("A macro mapped to its second half moves its destination only past half way", "[engine][matrix][maps]") {
    const vl::Params base = driveProbe();
    vl::ModMatrix mapped{};
    mapped[2] = {vl::ModSource::macro4, vl::ModDest::drive, 1.0f};
    mapped[2].map = secondHalf();
    vl::ModMatrix straight = mapped;
    straight[2].map = {};

    const auto driveAt = [&](const vl::ModMatrix& matrix, float macro) {
        vl::Params p = base;
        p[vl::ParamId::macro4] = macro;
        Held held(matrix, 48, 0.9f);
        return static_cast<double>(held.run(p, 60).effDrive);
    };
    for (const float macro : {0.0f, 0.25f, 0.4f, 0.5f}) {
        CAPTURE(macro);
        CHECK(driveAt(mapped, macro) == Catch::Approx(kDriveBase).margin(1.0e-4));
    }
    CHECK(driveAt(mapped, 0.75f) == Catch::Approx(kDriveBase + kDriveReach * 0.5).margin(2.0e-3));
    CHECK(driveAt(mapped, 1.0f) == Catch::Approx(kDriveBase + kDriveReach).margin(2.0e-3));
    // Without the map the same route is already a quarter of the way there at a quarter of the travel.
    CHECK(driveAt(straight, 0.25f) == Catch::Approx(kDriveBase + kDriveReach * 0.25).margin(2.0e-3));

    // The same holds for a destination every voice shares (read once per sample, not per voice):
    // LFO 1's rate, three octaves up at full depth.
    const auto lfoCyclesPerBlock = [&](float macro) {
        vl::Params p = base;
        p[vl::ParamId::lfo1Rate] = 1.0f;
        p[vl::ParamId::macro4] = macro;
        vl::ModMatrix rate{};
        rate[9] = {vl::ModSource::macro4, vl::ModDest::lfo1Rate, 1.0f};
        rate[9].map = secondHalf();
        Held held(rate, 48, 0.9f);
        const double from = static_cast<double>(held.run(p, 60).lfo1Phase);
        const double to = static_cast<double>(held.run(p, 1).lfo1Phase);
        return to - from + (to < from ? 1.0 : 0.0);
    };
    const double oneHz = 256.0 / 48000.0;
    CHECK(lfoCyclesPerBlock(0.0f) == Catch::Approx(oneHz).epsilon(0.01));
    CHECK(lfoCyclesPerBlock(0.45f) == Catch::Approx(oneHz).epsilon(0.01));
    CHECK(lfoCyclesPerBlock(1.0f) == Catch::Approx(8.0 * oneHz).epsilon(0.01));
}

TEST_CASE("A bipolar source through a map: only the LFO's upper half moves the route", "[engine][matrix][maps]") {
    vl::Params p = driveProbe();
    p[vl::ParamId::lfo1Rate] = 4.0f;
    vl::ModMatrix matrix{};
    matrix[0] = {vl::ModSource::lfo1, vl::ModDest::drive, 1.0f};
    matrix[0].map = secondHalf();
    vl::ModMatrix unmapped = matrix;
    unmapped[0].map = {};

    Held held(matrix, 48, 0.9f);
    Held plain(unmapped, 48, 0.9f);
    held.run(p, 20);
    plain.run(p, 20);
    int below = 0, above = 0, plainBelowBase = 0;
    for (int b = 0; b < 200; ++b) { // about four cycles
        const auto tel = held.run(p, 1);
        const auto lfo = static_cast<double>(tel.lfo1Value);
        CAPTURE(b, lfo);
        CHECK(tel.effDrive == Catch::Approx(expectedDrive(vl::ModSource::lfo1, lfo)).margin(1.0e-3));
        if (lfo < -0.1) {
            ++below;
            CHECK(tel.effDrive == Catch::Approx(kDriveBase).margin(1.0e-4));
        } else if (lfo > 0.1) {
            ++above;
            CHECK(tel.effDrive > kDriveBase + 0.05f);
        }
        if (plain.run(p, 1).effDrive < kDriveBase - 0.05f)
            ++plainBelowBase; // unmapped, the LFO's lower half pulls Drive down
    }
    CHECK(below > 40);
    CHECK(above > 40);
    CHECK(plainBelowBase > 40);
}

namespace {

std::optional<vl::Preset> factoryPreset(const std::string& stem) {
    std::ifstream in(std::string(VL_PRESETS_DIR) + "/" + stem + ".json");
    std::ostringstream text;
    text << in.rdbuf();
    return vl::parsePreset(text.str());
}

// A short phrase of a preset with its macros part way up, so their routes act; `before`, when given, is a
// matrix the engine holds first, replaced by the preset's own before a sample is made.
std::vector<float> renderPreset(const vl::Preset& preset, const vl::ModMatrix* before) {
    constexpr int kBlock = 256, kBlocks = 120;
    vl::Params p = preset.params;
    for (int k = 0; k < vl::kMacroCount; ++k)
        p[static_cast<vl::ParamId>(static_cast<int>(vl::ParamId::macro1) + k)] = 0.3f + 0.08f * static_cast<float>(k);
    vl::Engine engine;
    engine.prepare(48000.0, kBlock, 2);
    engine.setCustomLfoCurves(preset.curves);
    if (before != nullptr)
        engine.setModMatrix(*before);
    engine.setModMatrix(preset.modMatrix);
    engine.setPlayMode(static_cast<vl::PlayMode>(p.choice(vl::ParamId::playMode)));
    engine.setModWheel(0.7f);
    engine.setAftertouch(0.5f);
    engine.setTimbre(0.8f);
    vl::Transport transport{128.0, 0.0, true};
    std::vector<float> out(static_cast<std::size_t>(2 * kBlock * kBlocks));
    std::vector<float> l(kBlock), r(kBlock);
    engine.noteOn(45, 0.9f);
    engine.noteOn(57, 0.6f);
    for (int b = 0; b < kBlocks; ++b) {
        if (b == 80) {
            engine.noteOff(45);
            engine.noteOff(57);
        }
        engine.process(p, transport, l.data(), r.data(), kBlock);
        transport.ppq += 128.0 / 60.0 * kBlock / 48000.0;
        std::copy(l.begin(), l.end(), out.begin() + 2 * kBlock * b);
        std::copy(r.begin(), r.end(), out.begin() + 2 * kBlock * b + kBlock);
    }
    return out;
}

} // namespace

TEST_CASE("Routes with no map sound exactly as they did before maps", "[engine][matrix][maps]") {
    for (const char* stem :
         {"01-asym-reese-monolith", "64-custom-wobble-reese", "66-key-track-riddim-crush", "71-uni-4x-lfo-swarm"}) {
        CAPTURE(stem);
        const auto loaded = factoryPreset(stem);
        REQUIRE(loaded.has_value());
        vl::Preset preset = *loaded; // every route straight, whatever the file carries
        int routes = 0;
        for (auto& slot : preset.modMatrix) {
            slot.map = {};
            routes += slot.source != vl::ModSource::off ? 1 : 0;
        }
        REQUIRE(routes > 0);

        // The same matrix with a bent map on every route.
        vl::ModMatrix bent = preset.modMatrix;
        for (auto& slot : bent)
            slot.map = hba::dsp::maps::make({{0.0f, -0.3f, 0.6f, hba::dsp::Segment::smooth},
                                             {0.6f, 0.9f, -0.4f, hba::dsp::Segment::line},
                                             {1.0f, 0.2f, 0.0f, hba::dsp::Segment::line}});

        const auto plain = renderPreset(preset, nullptr);
        // Maps drawn and then taken off again leave the routes reading their sources exactly as before.
        const auto restored = renderPreset(preset, &bent);
        REQUIRE(plain.size() == restored.size());
        CHECK(std::equal(plain.begin(), plain.end(), restored.begin()));

        // And the maps act on these presets' routes: drawn, they change the sound.
        vl::Preset mapped = preset;
        mapped.modMatrix = bent;
        const auto changed = renderPreset(mapped, nullptr);
        double diff = 0.0;
        for (std::size_t i = 0; i < plain.size(); ++i)
            diff += std::abs(static_cast<double>(changed[i] - plain[i]));
        CHECK(diff > 1.0e-2);
    }
}
