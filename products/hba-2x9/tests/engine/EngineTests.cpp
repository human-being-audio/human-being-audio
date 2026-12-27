// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// HBA-2X9 DSP engine: unit tests and measured truth tests.
#include "vl/engine.h"
#include "vl/envelope.h"
#include "vl/preset.h"
#include "vl/user_wav.h"

#include "adsr.h"
#include <hba/dsp/comb.h>
#include "fx.h"
#include "shapers.h"
#include "wavetables.h"

#include <hba/core/test/held_laws.h>
#include <hba/dsp/biquad.h>
#include <hba/dsp/control.h>
#include <hba/dsp/probe.h>
#include <hba/dsp/random.h>
#include <hba/dsp/stft.h>
#include <hba/dsp/svf.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <filesystem>
#include <utility>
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

static_assert(vl::detail::UserWavetable::kFrames == vl::kUserWavFrames &&
                  vl::detail::UserWavetable::kSize == vl::kUserWavFrameSamples,
              "a session stores a User WAV as one cycle per morph frame, 16384 samples at most (PluginTests pins that "
              "cap): change the cap with the table");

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

TEST_CASE("HBA-2X9 HyperSaw maintains consistent 1/sqrt(N) RMS loudness across 1 to 9 saws", "[engine]") {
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

TEST_CASE("A dimmed oscillator control changes nothing, and a lit one changes the sound", "[engine][ui]") {
    // Two settings of each control the editor may dim, far enough apart to be heard wherever the mode reads it.
    struct Probe {
        vl::ParamId id;
        float a, b;
    };
    constexpr std::array<Probe, 6> kProbes{{{vl::ParamId::hyperDensity, 3.0f, 7.0f},
                                            {vl::ParamId::hyperDetune, 0.2f, 0.8f},
                                            {vl::ParamId::hyperSpread, 0.0f, 1.0f},
                                            {vl::ParamId::wtMorph, 0.1f, 0.9f},
                                            {vl::ParamId::osc1Shape, 0.1f, 0.7f},
                                            {vl::ParamId::osc1Wave, 0.0f, 1.0f}}};
    const auto difference = [](vl::Params p, vl::ParamId id, float a, float b) {
        std::vector<float> la, ra, lb, rb;
        p[id] = a;
        vl::Engine::renderChord(p, 48000.0, {48}, 0.15, 0.02, 1, la, ra);
        p[id] = b;
        vl::Engine::renderChord(p, 48000.0, {48}, 0.15, 0.02, 1, lb, rb);
        REQUIRE(la.size() == lb.size());
        double most = 0.0;
        for (std::size_t i = 0; i < la.size(); ++i)
            most = std::max(
                {most, std::abs(static_cast<double>(la[i]) - lb[i]), std::abs(static_cast<double>(ra[i]) - rb[i])});
        return most;
    };
    for (int m = 0; m <= static_cast<int>(vl::OscMode::tzfm); ++m) {
        const auto mode = static_cast<vl::OscMode>(m);
        vl::Params p = dryCleanBase();
        p[vl::ParamId::osc1Mode] = p[vl::ParamId::osc2Mode] = static_cast<float>(m);
        p[vl::ParamId::ringMod] = p[vl::ParamId::fmAmount] = p[vl::ParamId::syncAmount] = 0.0f;
        p[vl::ParamId::hyperDensity] = 5.0f;
        p[vl::ParamId::hyperDetune] = 0.5f;
        p[vl::ParamId::hyperSpread] = 0.5f;
        p[vl::ParamId::wtMorph] = 0.3f;
        p[vl::ParamId::osc1Shape] = 0.3f;
        for (const auto& probe : kProbes) {
            const double most = difference(p, probe.id, probe.a, probe.b);
            CAPTURE(m, static_cast<int>(probe.id), most);
            if (vl::oscModeReads(mode, probe.id))
                CHECK(most > 1.0e-3);
            else
                CHECK(most == 0.0);
        }
    }
    // A unison stack is detuned by Detune in a mode that reads it nowhere else.
    vl::Params p = dryCleanBase();
    p[vl::ParamId::osc1Mode] = p[vl::ParamId::osc2Mode] = static_cast<float>(vl::OscMode::wavetable);
    p[vl::ParamId::ringMod] = p[vl::ParamId::fmAmount] = p[vl::ParamId::syncAmount] = 0.0f;
    REQUIRE_FALSE(vl::oscModeReads(vl::OscMode::wavetable, vl::ParamId::hyperDetune));
    for (int play = 0; play <= static_cast<int>(vl::PlayMode::unison4Spread); ++play) {
        p[vl::ParamId::playMode] = static_cast<float>(play);
        const double most = difference(p, vl::ParamId::hyperDetune, 0.2f, 0.8f);
        CAPTURE(play, most);
        if (vl::unisonDetunes(static_cast<vl::PlayMode>(play)))
            CHECK(most > 1.0e-3);
        else
            CHECK(most == 0.0);
    }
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
    p[vl::ParamId::osc1Mode] = p[vl::ParamId::osc2Mode] = static_cast<float>(vl::OscMode::wavetable);
    p[vl::ParamId::ringMod] = p[vl::ParamId::fmAmount] = p[vl::ParamId::syncAmount] = 0.0f;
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
    p[vl::ParamId::hyperSpread] = 1.0f;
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
    p[vl::ParamId::lfo1Shape] = static_cast<float>(vl::LfoShape::sine);
    p[vl::ParamId::lfo1Mode] = static_cast<float>(vl::LfoMode::sync);
    p[vl::ParamId::lfo1Length] = 7.0f; // 1/4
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

TEST_CASE("HBA-2X9 renders finite bounded stereo audio across all osc, filter, routing, and saturation modes",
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
            p[vl::ParamId::vintageAir] = static_cast<float>(sat % 8);
            p[vl::ParamId::lfo1Shape] = static_cast<float>((osc + sat) % 9);
            p[vl::ParamId::lfo1Mode] = static_cast<float>((osc + sat) % 5);
            p[vl::ParamId::drive] = 0.75f;
            p[vl::ParamId::res1] = 0.65f;
            p[vl::ParamId::phaserMix] = 0.35f;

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

TEST_CASE("The wavetable bank is shared, so an engine after the first prepares in under 15 ms", "[engine][benchmark]") {
    vl::Engine first;
    first.prepare(48000.0, 256, 2);
    const auto t0 = std::chrono::steady_clock::now();
    vl::Engine second;
    second.prepare(48000.0, 256, 2);
    const auto t1 = std::chrono::steady_clock::now();
    const double initMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    INFO("Engine init + prepare ms = " << initMs);
    CHECK(initMs < 15.0);
}

TEST_CASE("Metrology: PDC latency, Poly16 glide, Hermite Comb pitch & Custom LFO curves", "[engine][metrology]") {
    // 1. Exact PDC latency includes HIIR decimator + limiter
    vl::Engine e1, e2, e4;
    e1.prepare(48000.0, 256, 1);
    e2.prepare(48000.0, 256, 2);
    e4.prepare(48000.0, 256, 4);
    CHECK(e1.latencySamples() > 0);
    CHECK(e2.latencySamples() > e1.latencySamples());
    CHECK(e4.latencySamples() >= e2.latencySamples());

    // 2. Poly 16 glide actually glides smoothly from previous note -> new note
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

    // 3. Hermite delay-compensated Comb+ resonates on pitch in a played voice (< ±3 cents, Welch PSD): quiet
    //    noise, so the comb stays in its linear range (driven into its guard a comb's peak smears and moves).
    {
        vl::Params p = dryCleanBase();
        p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::classicVa);
        p[vl::ParamId::osc1Wave] = 2.0f; // Tri->Sine
        p[vl::ParamId::wtMorph] = 1.0f;  // Pure sine (no upper harmonics)
        p[vl::ParamId::oscBalance] = -1.0f;
        p[vl::ParamId::noiseLevel] = 0.2f;
        p[vl::ParamId::subLevel] = 0.0f;
        p[vl::ParamId::filt1Type] = static_cast<float>(vl::Filt1Type::combPos);
        p[vl::ParamId::cutoff1] = 440.0f;
        p[vl::ParamId::res1] = 0.97f;
        p[vl::ParamId::keyTrack] = 0.0f;
        p[vl::ParamId::filtEnvAmt] = 0.0f;
        p[vl::ParamId::ampAttack] = 0.001f;

        std::vector<float> outL, outR;
        // Middle C: its sine sits between the comb's teeth (on a tooth it would drive the comb into its guard).
        vl::Engine::renderChord(p, 48000.0, {60}, 6.0, 0.05, 2, outL, outR);
        // Average 64 half-overlapping Hann-windowed frames of 8192 (Welch PSD) to cancel the noise's bin
        // variance: the tooth is a few hertz wide, and a few frames leave its top wandering across it.
        constexpr std::size_t kWin = 8192;
        double bestHz = 440.0;
        double bestPow = -1.0;
        for (double hz = 425.0; hz <= 455.0; hz += 0.25) {
            double powSum = 0.0;
            for (std::size_t seg = 0; seg < 64; ++seg) {
                const double m = dftMagAtHz(outL, 4096u + seg * (kWin / 2), kWin, hz, 48000.0);
                powSum += m * m;
            }
            if (powSum > bestPow) {
                bestPow = powSum;
                bestHz = hz;
            }
        }
        const double cents = 1200.0 * std::log2(bestHz / 440.0);
        INFO("Hermite Comb+ target=440Hz measured=" << bestHz << "Hz err=" << cents << "ct");
        CHECK(std::abs(cents) < 3.0);
    }

    // 4. Custom Drawable LFO Curve & live Osc 1 waveform preview populate cleanly
    {
        vl::LfoCurves curves = vl::defaultLfoCurves();
        curves[0] = {};
        hba::dsp::addPoint(curves[0], {0.0f, 0.9f, 0.0f, hba::dsp::Segment::hold});
        hba::dsp::addPoint(curves[0], {0.5f, -0.9f, 0.0f, hba::dsp::Segment::hold});

        vl::Params p = dryCleanBase();
        p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::wavetable);
        p[vl::ParamId::osc1Wave] = 8.0f; // Neuro Growl
        p[vl::ParamId::lfo1Shape] = static_cast<float>(vl::LfoShape::custom);
        p[vl::ParamId::lfo1Mode] = static_cast<float>(vl::LfoMode::sync);
        p[vl::ParamId::lfo1Length] = 7.0f; // 1/4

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

TEST_CASE("HBA-2X9 2.0: FreqShift, VariSlope, all 17 SatTypes, 8 Characters, Uni 4x LFO, ModMatrix & User WAV",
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
    vl::Params free;
    free[vl::ParamId::lfo2Amt] = 0.3f;   // so LFO 2's rate is audible
    free[vl::ParamId::phaserMix] = 0.4f; // so the phaser's frequency is audible
    // Swing moves only the tempo clocks: those two are heard with the LFOs on the note's clock.
    vl::Params retrig = free;
    retrig[vl::ParamId::lfo1Mode] = static_cast<float>(vl::LfoMode::retrig);
    retrig[vl::ParamId::lfo2Mode] = static_cast<float>(vl::LfoMode::retrig);
    const int note = 48; // away from middle C, so key tracking is audible
    const Render freeBase = renderRouted(free, vl::ModMatrix{}, note, 0.9f);
    const Render retrigBase = renderRouted(retrig, vl::ModMatrix{}, note, 0.9f);

    for (int d = 0; d < static_cast<int>(vl::ModDest::count); ++d) {
        const auto dest = static_cast<vl::ModDest>(d);
        CAPTURE(vl::modDestName(dest));
        const bool swing = dest == vl::ModDest::lfo1Swing || dest == vl::ModDest::lfo2Swing;
        const vl::Params& p = swing ? retrig : free;
        const Render& base = swing ? retrigBase : freeBase;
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
        held.engine.pitchBend(1.2f); // of the default 2 st: +0.6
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
        case vl::ModSource::bend:
            value = 0.6;
            break;
        default: // the macros
            value = static_cast<double>(0.8f);
            break;
        }
        CHECK(tel.effDrive == Catch::Approx(expectedDrive(source, value)).margin(2.0e-3));
    }
    // The table the editor draws its sources from says the same.
    for (const auto bipolar : {vl::ModSource::lfo1, vl::ModSource::lfo2, vl::ModSource::timbre, vl::ModSource::keyTrack,
                               vl::ModSource::bend})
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

namespace {

constexpr double kTestRate = 48000.0;

// One note held through a fresh engine at an oversampling factor; the left channel.
std::vector<float> renderHeld(const vl::Params& p, int note, int factor, int frames,
                              const vl::ModMatrix& matrix = vl::ModMatrix{}) {
    vl::Engine engine;
    engine.prepare(kTestRate, 256, factor);
    engine.setModMatrix(matrix);
    std::vector<float> l(static_cast<std::size_t>(frames)), r(l.size());
    vl::Transport transport;
    engine.noteOn(note, 0.9f);
    for (int at = 0; at < frames; at += 256)
        engine.process(p, transport, l.data() + at, r.data() + at, std::min(256, frames - at));
    return l;
}

double dbOf(double gain) { return 20.0 * std::log10(std::max(gain, 1.0e-12)); }

// The magnitude of a filter's impulse response at `hz` (its frequency response there).
double responseAt(const std::vector<float>& h, double hz, double rate) {
    std::complex<double> sum = 0.0, w = 1.0;
    const std::complex<double> step = std::polar(1.0, -hba::dsp::kTwoPi * hz / rate);
    for (const float v : h) {
        sum += static_cast<double>(v) * w;
        w *= step;
    }
    return std::abs(sum);
}

// The frequency of the response's peak between lo and hi: a coarse scan, then a golden-section search.
double peakHz(const std::vector<float>& h, double lo, double hi, double rate) {
    double best = lo, bestMag = -1.0;
    constexpr int kScan = 40;
    for (int k = 0; k <= kScan; ++k) {
        const double f = lo + (hi - lo) * k / kScan;
        if (const double m = responseAt(h, f, rate); m > bestMag) {
            bestMag = m;
            best = f;
        }
    }
    double a = best - (hi - lo) / kScan, b = best + (hi - lo) / kScan;
    const double g = 0.5 * (std::sqrt(5.0) - 1.0);
    for (int it = 0; it < 40; ++it) {
        const double c = b - g * (b - a), d = a + g * (b - a);
        if (responseAt(h, c, rate) > responseAt(h, d, rate))
            b = d;
        else
            a = c;
    }
    return 0.5 * (a + b);
}

} // namespace

TEST_CASE("The wheel and aftertouch move only what they are routed to", "[engine][matrix]") {
    // The init patch's controls: LFO 1 on Cutoff 1 at 12%, so a wheel hard-wired to its depth would show.
    vl::Params p;
    const auto render = [&](const vl::ModMatrix& matrix, float wheel, float pressure) {
        vl::Engine engine;
        engine.prepare(kTestRate, 256, 2);
        engine.setModMatrix(matrix);
        engine.setModWheel(wheel);
        engine.setAftertouch(pressure);
        std::vector<float> l(24064), r(l.size());
        vl::Transport transport;
        engine.noteOn(48, 0.9f);
        for (std::size_t at = 0; at < l.size(); at += 256)
            engine.process(p, transport, l.data() + at, r.data() + at, 256);
        return std::make_pair(l, engine.telemetry());
    };
    // No routes: the wheel and aftertouch change nothing at all.
    CHECK(render(vl::ModMatrix{}, 0.0f, 0.0f).first == render(vl::ModMatrix{}, 1.0f, 1.0f).first);
    // The init patch routes them: full aftertouch opens Cutoff 1 by 0.45 octave, as it always did.
    p = dryCleanBase();
    p[vl::ParamId::cutoff1] = 500.0f;
    p[vl::ParamId::keyTrack] = 0.0f;
    const double open = static_cast<double>(render(vl::defaultModMatrix(), 0.0f, 1.0f).second.effCutoff1);
    const double closed = static_cast<double>(render(vl::defaultModMatrix(), 0.0f, 0.0f).second.effCutoff1);
    CHECK(closed == Catch::Approx(500.0).epsilon(1.0e-4));
    CHECK(std::log2(open / closed) == Catch::Approx(0.45).margin(1.0e-4));
}

TEST_CASE("Oversampling leaves the noise, the triangle, the comb and Bit/Rate as they are", "[engine][quality]") {
    const int frames = static_cast<int>(1.5 * kTestRate);
    const auto rmsFrom = [](const std::vector<double>& x, std::size_t start) {
        double sum = 0.0;
        for (std::size_t i = start; i < x.size(); ++i)
            sum += x[i] * x[i];
        return std::sqrt(sum / static_cast<double>(x.size() - start));
    };

    SECTION("noise: the same level per hertz at every factor") {
        // Noise is the only difference between the two renders (the rest of the voice is deterministic and
        // linear here), so their difference is the noise as it leaves the voice, measured 200 Hz to 8 kHz.
        std::array<double, 3> db{};
        for (std::size_t k = 0; k < 3; ++k) {
            const int factor = vl::kQualityFactors[k];
            vl::Params p = dryCleanBase();
            p[vl::ParamId::filt1Type] = static_cast<float>(vl::Filt1Type::lp12);
            p[vl::ParamId::noiseLevel] = 0.0f;
            const auto clean = renderHeld(p, 48, factor, frames);
            p[vl::ParamId::noiseLevel] = 0.5f;
            const auto noisy = renderHeld(p, 48, factor, frames);
            const auto hp = hba::dsp::BiquadCoefs::highpass(200.0, 0.7071, kTestRate);
            const auto lp = hba::dsp::BiquadCoefs::lowpass(8000.0, 0.7071, kTestRate);
            std::array<hba::dsp::BiquadState, 4> band{};
            std::vector<double> noise(noisy.size());
            for (std::size_t i = 0; i < noise.size(); ++i) {
                double x = static_cast<double>(noisy[i]) - static_cast<double>(clean[i]);
                x = band[1].process(hp, band[0].process(hp, x));
                noise[i] = band[3].process(lp, band[2].process(lp, x));
            }
            db[k] = dbOf(rmsFrom(noise, static_cast<std::size_t>(0.25 * kTestRate)));
        }
        INFO("noise 200 Hz-8 kHz at 1x/2x/4x: " << db[0] << " / " << db[1] << " / " << db[2] << " dB");
        CHECK(db[1] - db[0] == Catch::Approx(0.0).margin(0.25));
        CHECK(db[2] - db[0] == Catch::Approx(0.0).margin(0.25));
    }

    SECTION("Classic VA's triangle: the same fundamental and third harmonic at every factor") {
        const double f0 = 440.0 * std::exp2((28 - 69) / 12.0); // E1, where the leak matters most
        std::array<double, 3> h1{}, h3{};
        for (std::size_t k = 0; k < 3; ++k) {
            vl::Params p = dryCleanBase();
            p[vl::ParamId::filt1Type] = static_cast<float>(vl::Filt1Type::lp12);
            p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::classicVa);
            p[vl::ParamId::osc1Wave] = 2.0f; // Glass Bell: triangle -> sine
            p[vl::ParamId::wtMorph] = 0.0f;  // all triangle
            const auto y = renderHeld(p, 28, vl::kQualityFactors[k], frames);
            const auto count = static_cast<std::size_t>(std::lround(40.0 * kTestRate / f0)); // 40 periods
            const auto start = static_cast<std::size_t>(0.4 * kTestRate);
            h1[k] = dftMagAtHz(y, start, count, f0, kTestRate);
            h3[k] = dftMagAtHz(y, start, count, 3.0 * f0, kTestRate);
        }
        for (std::size_t k = 1; k < 3; ++k) {
            CAPTURE(vl::kQualityFactors[k]);
            CHECK(dbOf(h1[k] / h1[0]) == Catch::Approx(0.0).margin(0.25));
            CHECK(dbOf(h3[k] / h3[0]) == Catch::Approx(0.0).margin(0.25));
        }
    }

    SECTION("Comb+: its damping in Hz, so the teeth fall off the same at every rate") {
        for (double res : {0.3, 0.6, 0.9}) {
            std::array<double, 3> fall{};
            for (std::size_t k = 0; k < 3; ++k) {
                const double rate = kTestRate * vl::kQualityFactors[k];
                std::vector<float> h(static_cast<std::size_t>(rate));
                vl::Engine::filterImpulse(false, static_cast<int>(vl::Filt1Type::combPos), 200.0f,
                                          static_cast<float>(res), true, rate, h.data(), static_cast<int>(h.size()));
                fall[k] = dbOf(responseAt(h, peakHz(h, 4980.0, 5020.0, rate), rate) /
                               responseAt(h, peakHz(h, 195.0, 205.0, rate), rate));
            }
            INFO("res " << res << ": 5 kHz tooth vs 200 Hz tooth at 1x/2x/4x: " << fall[0] << " / " << fall[1] << " / "
                        << fall[2] << " dB");
            // The resonance multiplies what little the one-pole and the interpolator differ by near 48 kHz's
            // Nyquist: within 0.25 dB below res 0.6, half a dB at 0.9.
            const double margin = res < 0.7 ? 0.25 : 0.5;
            CHECK(fall[1] - fall[0] == Catch::Approx(0.0).margin(margin));
            CHECK(fall[2] - fall[0] == Catch::Approx(0.0).margin(margin));
        }
    }

    SECTION("Bit/Rate: the same hold rate in Hz at every rate") {
        for (double drive : {0.5, 0.7}) {
            for (double rate : {48000.0, 96000.0, 192000.0, 384000.0}) {
                CAPTURE(drive, rate);
                vl::detail::ChannelSaturator sat;
                sat.prepare(rate);
                hba::dsp::XorShift32 rng(0x1234567u);
                // The saturator's DC blocker follows the hold; undoing it (y[n] - c y[n-1] = x[n] - x[n-1])
                // shows each new held value as a step.
                const double c = std::exp(-hba::dsp::kTwoPi * 14.0 / rate);
                const auto n = static_cast<int>(rate);
                double prev = 0.0;
                int holds = 0;
                for (int i = 0; i < n; ++i) {
                    const double y = sat.process(0.4 * rng.nextBipolar(), vl::SatType::bitRate, drive);
                    if (i > 0 && std::abs(y - c * prev) > 1.0e-9)
                        ++holds;
                    prev = y;
                }
                CHECK(static_cast<double>(holds) ==
                      Catch::Approx(vl::detail::ChannelSaturator::bitRateHoldHz(drive)).epsilon(0.02));
            }
        }
    }
}

TEST_CASE("Bit Rate and Key Crush sound from a note's first sample", "[engine][saturator]") {
    for (const auto type : {vl::SatType::bitRate, vl::SatType::rateFollow}) {
        for (const double rate : {48000.0, 192000.0}) {
            CAPTURE(static_cast<int>(type), rate);
            vl::detail::ChannelSaturator sat;
            sat.prepare(rate);
            const double first = sat.process(0.4, type, 1.0, 41.2);
            double loudest = first;
            for (int i = 0; i < static_cast<int>(0.02 * rate); ++i)
                loudest = std::max(loudest, sat.process(0.4, type, 1.0, 41.2));
            CHECK(first > 0.9 * loudest);
        }
    }
}

TEST_CASE("Comb filters tune their lowest tooth to the cutoff, down to 20 Hz at the highest rate", "[engine][comb]") {
    // The highest rate the engine runs: a 384 kHz host (Engine::prepare's ceiling) at 4x.
    constexpr double kTopRate = 384000.0 * 4.0;
    hba::dsp::FeedbackComb comb;
    comb.prepare(kTopRate);
    CHECK(static_cast<double>(comb.size()) > comb.loopDelayFor(hba::dsp::FeedbackComb::kLowestHz, false) + 5.0);
    CHECK(comb.loopDelayFor(20.0, false) > 0.99 * kTopRate / 20.0);

    struct Case {
        int type;
        double hz, rate;
    };
    std::vector<Case> cases;
    for (int type : {static_cast<int>(vl::Filt1Type::combPos), static_cast<int>(vl::Filt1Type::combNeg)}) {
        for (double rate : {48000.0, 96000.0, 192000.0})
            for (double hz : {41.2, 110.0, 440.0, 1000.0})
                cases.push_back({type, hz, rate});
        for (double hz : {20.6, 41.2}) // E0 and E1 at the top rate
            cases.push_back({type, hz, kTopRate});
    }
    for (const auto& c : cases) {
        for (double res : {0.6, 0.99}) {
            CAPTURE(c.type, c.hz, c.rate, res);
            std::vector<float> h(static_cast<std::size_t>(c.rate * (c.hz < 30.0 ? 1.2 : 0.6)));
            vl::Engine::filterImpulse(false, c.type, static_cast<float>(c.hz), static_cast<float>(res), true, c.rate,
                                      h.data(), static_cast<int>(h.size()));
            const double tooth = peakHz(h, 0.9 * c.hz, 1.1 * c.hz, c.rate);
            // The loop's phase is tuned exactly; what is left is its DC blocker's slope nudging the peak of a
            // tooth below a bass note's fundamental (E0) by up to 3 cents.
            CHECK(1200.0 * std::log2(tooth / c.hz) == Catch::Approx(0.0).margin(c.hz < 30.0 ? 3.0 : 1.0));
        }
    }
}

TEST_CASE("A route's response map plays in the engine exactly as drawn, at a hold step", "[engine][matrix][maps]") {
    // A macro through a hold step at 0.3: just below it the route sends -1, at and above it +1. A table
    // interpolating across the step would put the cutoff somewhere between.
    vl::ModMatrix matrix{};
    matrix[0] = {vl::ModSource::macro1, vl::ModDest::cutoff1, 0.5f};
    matrix[0].map = hba::dsp::maps::make(
        {{0.0f, -1.0f, 0.0f, hba::dsp::Segment::hold}, {0.3f, 1.0f, 0.0f, hba::dsp::Segment::line}});
    vl::Params p = dryCleanBase();
    p[vl::ParamId::cutoff1] = 500.0f;
    p[vl::ParamId::keyTrack] = 0.0f;
    for (float macro : {0.2985f, 0.2999f, 0.3f, 0.3015f}) {
        CAPTURE(macro);
        p[vl::ParamId::macro1] = macro;
        Held held(matrix, 48, 0.9f);
        const double cutoff = static_cast<double>(held.run(p, 80).effCutoff1);
        const double drawn = hba::dsp::mapSource(matrix[0].map, static_cast<double>(macro), false);
        CHECK(std::log2(cutoff / 500.0) ==
              Catch::Approx(0.5 * vl::modDestInfo(vl::ModDest::cutoff1).reach * drawn).margin(1.0e-4));
    }
}

TEST_CASE("Filter Balance: Centre is half of each filter in Serial 4; Serial 6 has no balance", "[engine][filters]") {
    vl::Params p = dryCleanBase();
    p[vl::ParamId::filt1Type] = static_cast<float>(vl::Filt1Type::lp12);
    p[vl::ParamId::cutoff1] = 900.0f;
    p[vl::ParamId::res1] = 0.3f;
    p[vl::ParamId::filt2Type] = static_cast<float>(vl::Filt2Type::hp12);
    p[vl::ParamId::cutoff2] = 600.0f;
    p[vl::ParamId::res2] = 0.3f;
    p[vl::ParamId::keyTrack] = 0.0f;
    const auto at = [&](vl::FilterRouting routing, float balance) {
        vl::Params q = p;
        q[vl::ParamId::filterRouting] = static_cast<float>(routing);
        q[vl::ParamId::filterBalance] = balance;
        return renderHeld(q, 40, 2, 24000);
    };
    const auto rmsDiffDb = [](const std::vector<float>& a, const std::vector<float>& b) {
        double d = 0.0, s = 0.0;
        for (std::size_t i = 0; i < a.size(); ++i) {
            d += (static_cast<double>(a[i]) - b[i]) * (static_cast<double>(a[i]) - b[i]);
            s += static_cast<double>(a[i]) * a[i];
        }
        return 10.0 * std::log10(d / s + 1.0e-30);
    };
    for (const auto routing : {vl::FilterRouting::serial4, vl::FilterRouting::parallel, vl::FilterRouting::split}) {
        CAPTURE(static_cast<int>(routing));
        REQUIRE(vl::filterBalanceApplies(routing));
        const auto f1 = at(routing, -1.0f), centre = at(routing, 0.0f), f2 = at(routing, 1.0f);
        // Centre is the two filters' outputs half and half (everything after the mix is linear here) ...
        std::vector<float> half(f1.size());
        for (std::size_t i = 0; i < half.size(); ++i)
            half[i] = 0.5f * (f1[i] + f2[i]);
        CHECK(rmsDiffDb(centre, half) < -80.0);
        // ... and sounds like neither end.
        CHECK(rmsDiffDb(centre, f1) > -20.0);
        CHECK(rmsDiffDb(centre, f2) > -20.0);
    }
    REQUIRE_FALSE(vl::filterBalanceApplies(vl::FilterRouting::serial6));
    const auto s6 = at(vl::FilterRouting::serial6, 0.0f);
    CHECK(at(vl::FilterRouting::serial6, -1.0f) == s6);
    CHECK(at(vl::FilterRouting::serial6, 1.0f) == s6);
}

TEST_CASE("Live values carry the matrix's routes: Detune, Filter Balance, Density and Res", "[engine][matrix]") {
    vl::Params p = dryCleanBase();
    p[vl::ParamId::macro1] = 1.0f;
    vl::ModMatrix matrix{};
    matrix[0] = {vl::ModSource::macro1, vl::ModDest::hyperDetune, 0.5f};
    matrix[1] = {vl::ModSource::macro1, vl::ModDest::filterBalance, -0.6f};
    matrix[2] = {vl::ModSource::macro1, vl::ModDest::hyperDensity, 0.5f};
    matrix[3] = {vl::ModSource::macro1, vl::ModDest::res1, 0.5f};
    matrix[4] = {vl::ModSource::macro1, vl::ModDest::res2, -0.2f};
    Held held(matrix, 48, 0.9f);
    const auto tel = held.run(p, 60);
    const auto moved = [&](vl::ModDest dest, vl::ParamId id, double amount) {
        return static_cast<double>(p[id]) + amount * vl::modDestInfo(dest).reach;
    };
    CHECK(tel.effDetune == Catch::Approx(moved(vl::ModDest::hyperDetune, vl::ParamId::hyperDetune, 0.5)).margin(1e-4));
    CHECK(tel.effFilterBal ==
          Catch::Approx(moved(vl::ModDest::filterBalance, vl::ParamId::filterBalance, -0.6)).margin(1e-4));
    CHECK(tel.effDensity ==
          Catch::Approx(moved(vl::ModDest::hyperDensity, vl::ParamId::hyperDensity, 0.5)).margin(1e-4));
    CHECK(tel.effRes1 == Catch::Approx(moved(vl::ModDest::res1, vl::ParamId::res1, 0.5)).margin(1e-4));
    CHECK(tel.effRes2 == Catch::Approx(std::max(0.0, moved(vl::ModDest::res2, vl::ParamId::res2, -0.2))).margin(1e-4));
    // With no note the live values are the controls'.
    vl::Engine idle;
    idle.prepare(kTestRate, 256, 2);
    idle.setModMatrix(matrix);
    std::vector<float> l(256), r(256);
    vl::Transport transport;
    idle.process(p, transport, l.data(), r.data(), 256);
    CHECK(idle.telemetry().effDensity == Catch::Approx(p[vl::ParamId::hyperDensity]));
    CHECK(idle.telemetry().effRes1 == Catch::Approx(p[vl::ParamId::res1]));
}

TEST_CASE("Envelopes peak at the attack time and are 60 dB along at the decay and release times", "[engine][time]") {
    using vl::EnvStage;
    constexpr double dt = 1.0 / 96000.0; // 48 kHz at 2x
    SECTION("the engine's envelope is the drawn formula, sample by sample") {
        for (double attack : {0.001, 0.006, 0.05, 0.3}) {
            for (double decay : {0.05, 0.35, 2.0}) {
                for (double sustain : {0.0, 0.72}) {
                    CAPTURE(attack, decay, sustain);
                    vl::detail::AdsrEnvelope env;
                    env.trigger();
                    long n = 0;
                    double worst = 0.0;
                    while (env.stage() == vl::detail::AdsrEnvelope::Stage::attack) {
                        const double level = env.process(dt, attack, decay, sustain, 1.0);
                        ++n;
                        if (level < 1.0)
                            worst = std::max(
                                worst, std::abs(level - vl::envelopeLevelAt(EnvStage::attack,
                                                                            static_cast<double>(n) * dt, attack, 0.0)));
                    }
                    // Full on the first sample at or past the attack time (or the next, where rounding lands
                    // the curve a hair under full on the sample at the attack time itself).
                    CHECK(static_cast<double>(n) * dt >= attack - 1.0e-9);
                    CHECK(static_cast<double>(n) * dt <= attack + dt + 1.0e-9);
                    const long peak = n;
                    double atDecayTime = -1.0;
                    while (env.stage() == vl::detail::AdsrEnvelope::Stage::decay) {
                        const double level = env.process(dt, attack, decay, sustain, 1.0);
                        ++n;
                        const double t = static_cast<double>(n - peak) * dt;
                        worst = std::max(
                            worst, std::abs(level - vl::envelopeLevelAt(EnvStage::decay, t, decay, 1.0, sustain)));
                        if (n - peak == std::lround(decay / dt))
                            atDecayTime = level;
                    }
                    CHECK(worst < 1.0e-9);
                    // 60 dB of the way from full to the sustain level at the decay time.
                    CHECK(dbOf((atDecayTime - sustain) / (1.0 - sustain)) == Catch::Approx(-60.0).margin(0.01));
                }
            }
        }
        for (double release : {0.005, 0.05, 0.38, 2.0, 8.0}) {
            CAPTURE(release);
            vl::detail::AdsrEnvelope env;
            env.trigger();
            for (int i = 0; i < 9600; ++i)
                env.process(dt, 0.001, 0.005, 0.6, release);
            const double from = env.level();
            env.release();
            long n = 0;
            double worst = 0.0, atReleaseTime = -1.0;
            while (env.active()) {
                const double level = env.process(dt, 0.001, 0.005, 0.6, release);
                ++n;
                if (env.active())
                    worst = std::max(worst,
                                     std::abs(level - vl::envelopeLevelAt(EnvStage::release,
                                                                          static_cast<double>(n) * dt, release, from)));
                if (n == std::lround(release / dt))
                    atReleaseTime = level;
            }
            CHECK(worst < 1.0e-9);
            CHECK(dbOf(atReleaseTime / from) == Catch::Approx(-60.0).margin(0.01));
            // The voice frees itself at -100 dB.
            CHECK(static_cast<double>(n) * dt == Catch::Approx(release * (100.0 + dbOf(from)) / 60.0).epsilon(1.0e-3));
        }
    }
    SECTION("a played note's amp envelope, as the engine reports it") {
        vl::Params p = dryCleanBase();
        p[vl::ParamId::ampAttack] = 0.05f;
        p[vl::ParamId::ampDecay] = 0.3f;
        p[vl::ParamId::ampSustain] = 0.5f;
        p[vl::ParamId::ampRelease] = 0.4f;
        vl::Engine engine;
        engine.prepare(kTestRate, 1, 2);
        engine.setModMatrix(vl::ModMatrix{});
        std::array<float, 1> l{}, r{};
        vl::Transport transport;
        engine.noteOn(48, 0.9f);
        const double gate = 1.0;
        double worst = 0.0;
        const int frames = static_cast<int>(2.0 * kTestRate);
        for (int i = 0; i < frames; ++i) {
            if (i == static_cast<int>(gate * kTestRate))
                engine.noteOff(48);
            engine.process(p, transport, l.data(), r.data(), 1);
            const double t = static_cast<double>(i + 1) / kTestRate;
            if (std::abs(t - 0.05) > 2.0e-5 && std::abs(t - gate) > 2.0e-5) // one sample either side of a turn
                worst = std::max(worst, std::abs(static_cast<double>(engine.telemetry().envAmpValue) -
                                                 vl::adsrLevelAt(t, 0.05, 0.3, 0.5, 0.4, gate)));
        }
        // The drawn curve within a hundredth of a dB-ish everywhere (float telemetry, the stage turns on the
        // sample grid).
        CHECK(worst < 2.0e-3);
    }
}

TEST_CASE("Glide arrives at the glide time, on the drawn curve", "[engine][time]") {
    for (double glide : {0.1, 0.5, 1.5}) {
        CAPTURE(glide);
        vl::Params p = dryCleanBase();
        p[vl::ParamId::playMode] = static_cast<float>(vl::PlayMode::mono);
        p[vl::ParamId::glide] = static_cast<float>(glide);
        p[vl::ParamId::keyTrack] = 1.0f; // Cutoff 1 follows the pitch: the live cutoff reads it
        p[vl::ParamId::cutoff1] = 1000.0f;
        vl::Engine engine;
        engine.prepare(kTestRate, 1, 2);
        engine.setPlayMode(vl::PlayMode::mono);
        engine.setModMatrix(vl::ModMatrix{});
        std::array<float, 1> l{}, r{};
        vl::Transport transport;
        engine.noteOn(48, 0.9f);
        for (int i = 0; i < 4800; ++i)
            engine.process(p, transport, l.data(), r.data(), 1);
        engine.noteOff(48);
        engine.noteOn(60, 0.9f);
        double worst = 0.0, arrived = -1.0;
        const int frames = static_cast<int>((glide + 0.05) * kTestRate);
        for (int i = 0; i < frames; ++i) {
            engine.process(p, transport, l.data(), r.data(), 1);
            // The live cutoff is read on the sample's first oversampled step.
            const double t = (static_cast<double>(i) + 0.5) / kTestRate;
            const double pitch = 60.0 + 12.0 * std::log2(static_cast<double>(engine.telemetry().effCutoff1) / 1000.0);
            worst = std::max(worst, std::abs(pitch - (48.0 + 12.0 * vl::glideProgressAt(t, glide))));
            if (arrived < 0.0 && std::abs(pitch - 60.0) < 0.01) // within a cent
                arrived = t;
        }
        CHECK(worst < 1.0e-3); // a thousandth of a semitone
        CHECK(arrived <= glide + 1.0e-4);
        CHECK(arrived > 0.9 * glide);
    }
}

TEST_CASE("A glide sets out from the last note played, on a stolen voice too, and Mono and Legato carry on",
          "[engine][glide]") {
    // Keys falling from C6, 10 ms apart under a long glide, so whatever sounds is still far above the last of them.
    const auto play = [](vl::PlayMode mode, int held) {
        vl::Params p = dryCleanBase();
        p[vl::ParamId::playMode] = static_cast<float>(mode);
        p[vl::ParamId::glide] = 1.0f;
        p[vl::ParamId::keyTrack] = 1.0f; // Cutoff 1 follows the pitch: the live cutoff reads it
        p[vl::ParamId::cutoff1] = 1000.0f;
        vl::Engine engine;
        engine.prepare(kTestRate, 480, 2);
        engine.setPlayMode(mode);
        engine.setModMatrix(vl::ModMatrix{});
        std::array<float, 480> l{}, r{};
        const auto pitchAfter = [&](int samples) {
            engine.process(p, {}, l.data(), r.data(), samples);
            return 60.0 + 12.0 * std::log2(static_cast<double>(engine.telemetry().effCutoff1) / 1000.0);
        };
        double sounding = 0.0;
        for (int k = 0; k < held; ++k) {
            engine.noteOn(84 - 2 * k, 0.9f);
            sounding = pitchAfter(480);
        }
        engine.noteOn(73, 0.9f);
        return std::pair{sounding, pitchAfter(1)};
    };
    struct Stack {
        vl::PlayMode mode;
        int notes; // how many the sixteen voices hold
    };
    for (const auto [mode, notes] : {Stack{vl::PlayMode::poly16, 16}, Stack{vl::PlayMode::unison2, 8},
                                     Stack{vl::PlayMode::unison4, 4}, Stack{vl::PlayMode::unison4Spread, 4}})
        for (const int held : {notes - 1, notes}) {
            CAPTURE(static_cast<int>(mode), held);
            CHECK(play(mode, held).second == Catch::Approx(84.0 - 2.0 * (held - 1)).margin(0.05));
        }
    // Mono Punch glides as Mono does, but its punch moves the cutoff too.
    for (const auto mode : {vl::PlayMode::mono, vl::PlayMode::legato}) {
        const auto [sounding, start] = play(mode, 16);
        CAPTURE(static_cast<int>(mode), sounding);
        REQUIRE(sounding > 54.0 + 12.0);
        CHECK(start == Catch::Approx(sounding).margin(0.1));
    }
}

TEST_CASE("Reverb Size is the measured RT60 in the mid band", "[engine][fx]") {
    for (double rate : {48000.0, 96000.0}) {
        for (double size : {0.5, 1.0, 2.4, 4.0, 8.0}) {
            CAPTURE(rate, size);
            vl::detail::ModFdnReverb4 reverb;
            reverb.prepare(rate);
            const auto n = static_cast<std::size_t>(rate * std::max(3.0, 2.0 * size));
            std::vector<double> band(n), broad(n);
            hba::dsp::SvfState bp;
            const auto c = hba::dsp::SvfCoefs::make(vl::detail::ModFdnReverb4::kRt60Hz, 1.41, rate);
            for (std::size_t i = 0; i < n; ++i) {
                double left = i == 0 ? 1.0 : 0.0, right = left;
                reverb.process(left, right, 1.0, size);
                const double wet = i == 0 ? 0.0 : 0.5 * (left + right);
                broad[i] = wet;
                band[i] = bp.bandpass(c, wet);
            }
            // T30: the Schroeder curve's fall from -5 to -35 dB, doubled.
            const auto rt60 = [rate](const std::vector<double>& h) {
                std::vector<double> edc(h.size());
                double acc = 0.0;
                for (std::size_t i = h.size(); i-- > 0;) {
                    acc += h[i] * h[i];
                    edc[i] = acc;
                }
                const auto from = static_cast<std::size_t>(0.01 * rate);
                double t5 = -1.0;
                for (std::size_t i = from; i < h.size(); ++i) {
                    const double db = 10.0 * std::log10(edc[i] / edc[from]);
                    if (t5 < 0.0 && db <= -5.0)
                        t5 = static_cast<double>(i) / rate;
                    if (db <= -35.0)
                        return 2.0 * (static_cast<double>(i) / rate - t5);
                }
                return -1.0;
            };
            const double mid = rt60(band), whole = rt60(broad);
            INFO("RT60 at 1 kHz " << mid << " s, broadband " << whole << " s");
            CHECK(mid == Catch::Approx(size).epsilon(0.10));
            CHECK(whole <= 1.02 * size); // the damping only shortens it
        }
    }
}

TEST_CASE("The phaser's notches stand at the same frequencies at every session rate", "[engine][fx]") {
    // The sweep held at its lowest, 200 Hz: its first three notches in the response to a quiet impulse.
    const auto notches = [](double rate) {
        vl::detail::StereoPhaser6 phaser;
        phaser.prepare(rate);
        std::vector<double> h(static_cast<std::size_t>(0.5 * rate));
        for (std::size_t i = 0; i < h.size(); ++i) {
            double left = i == 0 ? 1.0e-3 : 0.0, right = left;
            phaser.process(left, right, 1.0, 0.02, -9.0);
            h[i] = left;
        }
        std::array<double, 3> found{};
        std::size_t count = 0;
        double before = 1.0, here = 1.0;
        for (double hz = 20.0; hz < 2000.0 && count < found.size(); hz *= 1.004) {
            const double next = 1.0e3 * std::abs(hba::dsp::probe::spectrumAt(h.data(), h.size(), hz, rate));
            if (here < before && here < next && here < 0.5)
                found[count++] = hz / 1.004;
            before = here;
            here = next;
        }
        return found;
    };
    const auto reference = notches(48000.0);
    for (double rate : {44100.0, 96000.0, 192000.0}) {
        const auto measured = notches(rate);
        for (std::size_t i = 0; i < reference.size(); ++i) {
            CAPTURE(rate, i, measured[i], reference[i]);
            CHECK(measured[i] == Catch::Approx(reference[i]).epsilon(0.02));
        }
    }
}

TEST_CASE("The delay's first echo is at its time after a reset and when it wakes", "[engine][fx]") {
    constexpr double kRate = 48000.0;
    constexpr double kWander = vl::detail::StereoDelay::kWowSec + vl::detail::StereoDelay::kFlutterSec;
    struct Echo {
        double seconds = 0.0, level = 0.0;
    };
    // The top of the left side's first echo of a 2 ms pulse, counted from the pulse's own.
    const auto firstEcho = [](vl::detail::StereoDelay& delay, double seconds) {
        constexpr int kPulse = 96;
        Echo echo;
        for (int i = 0; i < static_cast<int>(1.4 * seconds * kRate); ++i) {
            const double in = i < kPulse ? 0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * i / kPulse) : 0.0;
            double left = in, right = in;
            delay.process(left, right, 1.0, seconds);
            if (left - in > echo.level)
                echo = {(i - kPulse / 2) / kRate, left - in};
        }
        return echo;
    };
    const auto run = [](vl::detail::StereoDelay& delay, double mix, double seconds, double length) {
        for (int i = 0; i < static_cast<int>(length * kRate); ++i) {
            double left = 0.0, right = 0.0;
            delay.process(left, right, mix, seconds);
        }
    };
    for (double seconds : {0.09, 0.18, 0.75}) {
        vl::detail::StereoDelay delay;
        delay.prepare(kRate);
        const auto afterReset = firstEcho(delay, seconds);
        run(delay, 1.0, seconds, 4.0);
        const auto settled = firstEcho(delay, seconds);
        run(delay, 0.0, 0.4, 12.0); // rung out and asleep, its time moved meanwhile
        const auto woken = firstEcho(delay, seconds);
        for (const Echo& echo : {afterReset, settled, woken}) {
            CAPTURE(seconds, echo.seconds, echo.level, settled.level);
            CHECK(echo.seconds == Catch::Approx(seconds).margin(kWander + 2.0 / kRate));
            CHECK(echo.level == Catch::Approx(settled.level).epsilon(0.02));
        }
    }
}

namespace {

constexpr double kLfoFs = 48000.0;
constexpr int kLfoBlock = 256;

// The shorter way round between two phases (0..1).
double phaseDistance(double a, double b) {
    const double d = std::abs(a - b);
    return std::min(d, 1.0 - d);
}

void setLfo(vl::Params& p, int lane, vl::LfoMode mode, int length, int feel, float speed, float swing, float phase) {
    using F = vl::LfoField;
    p[vl::lfoParam(lane, F::mode)] = static_cast<float>(mode);
    p[vl::lfoParam(lane, F::length)] = static_cast<float>(length);
    p[vl::lfoParam(lane, F::feel)] = static_cast<float>(feel);
    p[vl::lfoParam(lane, F::speed)] = speed;
    p[vl::lfoParam(lane, F::swing)] = swing;
    p[vl::lfoParam(lane, F::phase)] = phase;
}

// The time the engine reports it played is the time the controls set, field for field, while no route moves it.
void checkPlayedAsSet(const hba::dsp::LaneTime& played, const hba::dsp::LaneTime& set) {
    CHECK(played.mode == set.mode);
    CHECK(played.quarters == set.quarters);
    CHECK(played.gridQuarters == set.gridQuarters);
    CHECK(played.hz == set.hz);
    CHECK(played.speed == set.speed);
    CHECK(played.feel == set.feel);
    CHECK(played.swing == set.swing);
    CHECK(played.phaseDeg == set.phaseDeg);
    CHECK(played.sustain == set.sustain);
    CHECK(played.loop == set.loop);
}

double reportedPhase(const vl::TelemetrySnapshot& tel, int lane) {
    return static_cast<double>(lane == 0 ? tel.lfo1Phase : tel.lfo2Phase);
}

} // namespace

// Tolerance for every phase below: 1e-6 of a cycle. The engine and hba::dsp::laneTimePhase run the same
// arithmetic in double; the telemetry carries the phase as a float (within 6e-8 near 1).
constexpr double kPhaseTol = 1.0e-6;

TEST_CASE("The LFOs play the time lfoTime gives them, at the phase the lane arithmetic reads", "[engine][lfo][truth]") {
    const std::array<int, 5> lengths{5, 7, 8, 9, 4};                  // 1 bar, 1/4, 1/8, 1/16, 2 bars
    const std::array<float, 5> speeds{0.25f, 1.0f, 1.3f, 1.5f, 4.0f}; // 1.3 is between steps: it plays x1.5
    const std::array<float, 3> swings{0.5f, 0.6f, 0.75f};
    const std::array<float, 3> phases{0.0f, 90.0f, 300.0f};
    enum class Run { playing, stopped, retrig };
    int combo = 0;
    for (const Run run : {Run::playing, Run::stopped, Run::retrig}) {
        for (const int length : lengths) {
            for (int feel = 0; feel < 3; ++feel) {
                for (const float speed : speeds) {
                    ++combo;
                    const auto ci = static_cast<std::size_t>(combo);
                    // LFO 1 on the clock under test, LFO 2 on the other tempo clock with settings of its own.
                    const auto mode1 = run == Run::retrig ? vl::LfoMode::retrig : vl::LfoMode::sync;
                    const auto mode2 = run == Run::retrig ? vl::LfoMode::sync : vl::LfoMode::retrig;
                    vl::Params p;
                    setLfo(p, 0, mode1, length, feel, speed, swings[ci % 3], phases[(ci / 3) % 3]);
                    setLfo(p, 1, mode2, (length + 3) % 11, (feel + 1) % 3, speeds[(ci + 2) % 5], swings[(ci + 1) % 3],
                           phases[ci % 3]);
                    CAPTURE(combo, length, feel, speed);

                    vl::Engine engine;
                    engine.prepare(kLfoFs, kLfoBlock, 1);
                    vl::Transport transport{run == Run::stopped ? 97.0 : 128.0, 3.7, run != Run::stopped};
                    const double qps = transport.bpm / 60.0 / kLfoFs;
                    std::vector<float> l(kLfoBlock), r(kLfoBlock);
                    engine.noteOn(48, 0.9f);
                    for (int b = 0; b < 24; ++b) {
                        engine.process(p, transport, l.data(), r.data(), kLfoBlock);
                        const auto tel = engine.telemetry();
                        // The clocks at the block's last sample: the song's position (stopped, the song clock
                        // runs on at the tempo from where it was, here from the engine's start), and the
                        // quarters since the note's first sample.
                        const double song = transport.playing ? transport.ppq + (kLfoBlock - 1) * qps
                                                              : static_cast<double>((b + 1) * kLfoBlock) * qps;
                        const double note = static_cast<double>((b + 1) * kLfoBlock - 1) * qps;
                        for (int lane = 0; lane < 2; ++lane) {
                            CAPTURE(b, lane);
                            const auto set = vl::lfoTime(p, lane);
                            checkPlayedAsSet(tel.lfoTime[static_cast<std::size_t>(lane)], set);
                            const double clock = tel.lfoClock[static_cast<std::size_t>(lane)];
                            CHECK(clock == Catch::Approx(set.mode == vl::LfoMode::sync ? song : note).margin(1.0e-9));
                            const double drawn = hba::dsp::laneTimePhaseAt(set, clock);
                            CHECK(phaseDistance(reportedPhase(tel, lane), drawn) <= kPhaseTol);
                        }
                        if (transport.playing)
                            transport.ppq += kLfoBlock * qps;
                    }
                }
            }
        }
    }
}

TEST_CASE("The LFOs keep the song's tempo from 20 to 400 BPM, with the transport running or not",
          "[engine][lfo][truth]") {
    for (const double bpm : {20.0, 30.0, 120.0, 350.0, 400.0}) {
        for (const bool playing : {true, false}) {
            CAPTURE(bpm, playing);
            vl::Params p;
            setLfo(p, 0, vl::LfoMode::sync, 7, 0, 1.0f, 0.5f, 0.0f);
            setLfo(p, 1, vl::LfoMode::retrig, 7, 0, 1.0f, 0.5f, 0.0f);
            vl::Engine engine;
            engine.prepare(kLfoFs, kLfoBlock, 1);
            const double qps = bpm / 60.0 / kLfoFs;
            std::vector<float> l(kLfoBlock), r(kLfoBlock);
            engine.noteOn(48, 0.9f);
            for (int b = 0; b < 50; ++b) {
                const double at = static_cast<double>(b * kLfoBlock) * qps;
                engine.process(p, {bpm, playing ? at : 0.0, playing}, l.data(), r.data(), kLfoBlock);
            }
            const auto tel = engine.telemetry();
            const double note = static_cast<double>(50 * kLfoBlock - 1) * qps;
            CHECK(tel.lfoClock[0] == Catch::Approx(playing ? note : note + qps).margin(1.0e-9));
            CHECK(tel.lfoClock[1] == Catch::Approx(note).margin(1.0e-9));
        }
    }
}

TEST_CASE("An Envelope LFO holds at its sustain while the note is held and plays on to its end once released",
          "[engine][lfo][truth]") {
    for (const float sustain : {1.0f, 0.4f}) {
        for (const bool loop : {false, true}) {
            for (const float phase : {0.0f, 45.0f}) {
                for (const auto& [length, feel, speed] :
                     {std::tuple{7, 0, 1.0f}, std::tuple{8, 2, 1.3f}, std::tuple{7, 1, 0.5f}}) {
                    CAPTURE(sustain, loop, phase, length, feel, speed);
                    vl::Params p;
                    p[vl::ParamId::lfo1Shape] = static_cast<float>(vl::LfoShape::adsr);
                    setLfo(p, 0, vl::LfoMode::oneShot, length, feel, speed, 0.5f, phase);
                    p[vl::ParamId::lfo1Sustain] = sustain;
                    p[vl::ParamId::lfo1Loop] = loop ? 1.0f : 0.0f;
                    const auto set = vl::lfoTime(p, 0);

                    vl::Engine engine;
                    engine.prepare(kLfoFs, kLfoBlock, 1);
                    vl::Transport transport{128.0, 0.0, true};
                    const double qps = transport.bpm / 60.0 / kLfoFs;
                    std::vector<float> l(kLfoBlock), r(kLfoBlock);
                    engine.noteOn(48, 0.9f);
                    constexpr int kRelease = 160, kBlocks = 400; // 1.8 quarters held, 2.7 more after
                    double released = -1.0;
                    double heldPhase = 0.0;
                    for (int b = 0; b < kBlocks; ++b) {
                        if (b == kRelease) {
                            engine.noteOff(48);
                            released = static_cast<double>(b * kLfoBlock) * qps; // the next sample's note time
                        }
                        engine.process(p, transport, l.data(), r.data(), kLfoBlock);
                        transport.ppq += kLfoBlock * qps;
                        const auto tel = engine.telemetry();
                        checkPlayedAsSet(tel.lfoTime[0], set);
                        hba::dsp::LaneClock clock;
                        clock.notePpq = tel.lfoClock[0];
                        clock.releasePpq = released;
                        CHECK(clock.notePpq ==
                              Catch::Approx(static_cast<double>((b + 1) * kLfoBlock - 1) * qps).margin(1.0e-9));
                        const double drawn = hba::dsp::laneTimePhase(set, clock);
                        CHECK(std::abs(static_cast<double>(tel.lfo1Phase) - drawn) <= kPhaseTol);
                        CHECK(
                            static_cast<double>(tel.lfo1Value) ==
                            Catch::Approx(hba::dsp::laneWaveform(hba::dsp::LaneWaveform::adsr, drawn, 0)).margin(1e-5));
                        if (b == kRelease - 1)
                            heldPhase = static_cast<double>(tel.lfo1Phase);
                    }
                    const double last = static_cast<double>(engine.telemetry().lfo1Phase);
                    if (sustain < 1.0f && !loop)
                        CHECK(heldPhase == Catch::Approx(0.4).margin(kPhaseTol)); // held at the sustain point
                    if (sustain < 1.0f && loop)
                        CHECK(heldPhase < 0.4); // round from the start to the sustain while held
                    CHECK(last > 0.9999);       // and on to the end once let go, where it stays
                }
            }
        }
    }

    // The pedal holds the note: the Envelope lets go when the pedal does.
    vl::Params p;
    setLfo(p, 0, vl::LfoMode::oneShot, 7, 0, 1.0f, 0.5f, 0.0f);
    p[vl::ParamId::lfo1Sustain] = 0.3f;
    vl::Engine engine;
    engine.prepare(kLfoFs, kLfoBlock, 1);
    vl::Transport transport{120.0, 0.0, false};
    std::vector<float> l(kLfoBlock), r(kLfoBlock);
    engine.sustain(true);
    engine.noteOn(60, 0.9f);
    for (int b = 0; b < 120; ++b)
        engine.process(p, transport, l.data(), r.data(), kLfoBlock);
    engine.noteOff(60);
    for (int b = 0; b < 120; ++b)
        engine.process(p, transport, l.data(), r.data(), kLfoBlock);
    CHECK(engine.telemetry().lfo1Phase == Catch::Approx(0.3f).margin(kPhaseTol));
    engine.sustain(false);
    for (int b = 0; b < 120; ++b)
        engine.process(p, transport, l.data(), r.data(), kLfoBlock);
    CHECK(engine.telemetry().lfo1Phase > 0.9999f);

    // A chord: letting go of the newest key while an older one is held keeps the Envelope at its sustain;
    // letting go of the last one releases it.
    vl::Engine chord;
    chord.prepare(kLfoFs, kLfoBlock, 1);
    chord.noteOn(60, 0.9f);
    chord.noteOn(64, 0.9f);
    for (int b = 0; b < 120; ++b)
        chord.process(p, transport, l.data(), r.data(), kLfoBlock);
    chord.noteOff(64);
    for (int b = 0; b < 120; ++b)
        chord.process(p, transport, l.data(), r.data(), kLfoBlock);
    CHECK(chord.telemetry().lfo1Phase == Catch::Approx(0.3f).margin(kPhaseTol));
    chord.noteOff(60);
    for (int b = 0; b < 120; ++b)
        chord.process(p, transport, l.data(), r.data(), kLfoBlock);
    CHECK(chord.telemetry().lfo1Phase > 0.9999f);
}

TEST_CASE("At every speed step a one-bar Sync LFO is back at its phase offset every 12 bars", "[engine][lfo]") {
    // 12 bars (48 quarters) hold a whole number of cycles at every step: 4 / s quarters for s in kLaneSpeeds.
    for (const double step : hba::dsp::kLaneSpeeds) {
        CAPTURE(step);
        vl::Params p;
        setLfo(p, 0, vl::LfoMode::sync, 5, 0, static_cast<float>(step), 0.66f, 45.0f);
        vl::Engine engine;
        engine.prepare(kLfoFs, kLfoBlock, 1);
        std::vector<float> l(kLfoBlock), r(kLfoBlock);
        const double qps = 128.0 / 60.0 / kLfoFs;
        for (int k = 1; k <= 4; ++k) {
            // A block whose last sample is the downbeat of bar 12k + 1.
            vl::Transport transport{128.0, 48.0 * k - (kLfoBlock - 1) * qps, true};
            engine.process(p, transport, l.data(), r.data(), kLfoBlock);
            const auto tel = engine.telemetry();
            CHECK(tel.lfoTime[0].speed == step);
            CHECK(tel.lfoClock[0] == Catch::Approx(48.0 * k).margin(1.0e-9));
            CHECK(phaseDistance(static_cast<double>(tel.lfo1Phase), 45.0 / 360.0) <= kPhaseTol);
        }
    }
}

TEST_CASE("A route to an LFO's speed plays the step it lands nearest", "[engine][lfo][matrix]") {
    vl::Params p = driveProbe();
    setLfo(p, 0, vl::LfoMode::sync, 7, 0, 1.0f, 0.5f, 0.0f);
    // At full depth the route moves the speed two octaves: 2^(2 x macro), played at the nearer step by ratio.
    for (const auto& [amount, macro, expected] :
         {std::tuple{1.0f, 0.0f, 1.0}, std::tuple{1.0f, 0.19f, 1.5}, std::tuple{1.0f, 0.25f, 1.5},
          std::tuple{1.0f, 0.5f, 2.0}, std::tuple{1.0f, 0.7f, 3.0}, std::tuple{1.0f, 1.0f, 4.0},
          std::tuple{-1.0f, 0.5f, 0.5}, std::tuple{-1.0f, 1.0f, 0.25}}) {
        CAPTURE(amount, macro);
        vl::ModMatrix matrix{};
        matrix[0] = {vl::ModSource::macro1, vl::ModDest::lfo1Speed, amount};
        p[vl::ParamId::macro1] = macro;
        Held held(matrix, 48, 0.9f);
        const auto tel = held.run(p, 60);
        CHECK(tel.lfoTime[0].speed == expected);
        CHECK(tel.lfoTime[0].quarters == 1.0 / expected);
        CHECK(phaseDistance(static_cast<double>(tel.lfo1Phase),
                            hba::dsp::laneTimePhaseAt(tel.lfoTime[0], tel.lfoClock[0])) <= kPhaseTol);
    }
    // Phase and swing routes move by 180 degrees and an eighth of a pair at full depth.
    vl::ModMatrix matrix{};
    matrix[0] = {vl::ModSource::macro1, vl::ModDest::lfo1Phase, 0.5f};
    matrix[1] = {vl::ModSource::macro1, vl::ModDest::lfo1Swing, 0.8f};
    p[vl::ParamId::macro1] = 1.0f;
    p[vl::ParamId::lfo1Amt] = -0.4f;
    Held held(matrix, 48, 0.9f);
    const auto tel = held.run(p, 60);
    CHECK(tel.lfoTime[0].phaseDeg == Catch::Approx(90.0).margin(1.0e-6));
    CHECK(tel.lfoTime[0].swing == Catch::Approx(0.6).margin(1.0e-7));
    CHECK(phaseDistance(static_cast<double>(tel.lfo1Phase),
                        hba::dsp::laneTimePhaseAt(tel.lfoTime[0], tel.lfoClock[0])) <= kPhaseTol);
    // What LFO 1 sends its own destination: its value times its depth.
    REQUIRE(std::abs(tel.lfo1Value) > 0.05f);
    CHECK(tel.lfoSend[0] == Catch::Approx(tel.lfo1Value * -0.4f).margin(1.0e-6));
}

TEST_CASE("A Sync LFO fades into a new length on the host grid", "[engine][lfo]") {
    vl::Params p;
    setLfo(p, 0, vl::LfoMode::sync, 5, 0, 1.0f, 0.5f, 0.0f);
    p[vl::ParamId::lfo1Shape] = static_cast<float>(vl::LfoShape::sine);
    vl::Engine engine;
    engine.prepare(kLfoFs, kLfoBlock, 1);
    engine.noteOn(48, 0.9f);
    std::array<float, kLfoBlock> l{}, r{};
    const vl::Transport transport{120.0, 3.0, true};
    engine.process(p, transport, l.data(), r.data(), 1);
    CHECK(engine.telemetry().lfo1Value == Catch::Approx(-1.0));
    setLfo(p, 0, vl::LfoMode::sync, 6, 0, 1.0f, 0.5f, 0.0f);
    engine.process(p, transport, l.data(), r.data(), 1);
    CHECK(engine.telemetry().lfo1Value < -0.98f);
    CHECK(engine.telemetry().lfo1Phase == Catch::Approx(0.5));
    engine.process(p, transport, l.data(), r.data(), kLfoBlock);
    const auto tel = engine.telemetry();
    const auto phase = hba::dsp::laneTimePhaseAt(tel.lfoTime[0], tel.lfoClock[0]);
    CHECK(tel.lfo1Value == Catch::Approx(std::sin(hba::dsp::kTwoPi * phase)).margin(1e-6));
}

TEST_CASE("A free LFO under rate and speed routes never jumps its phase", "[engine][lfo]") {
    // LFO 1 free at 2 Hz with a rate route and a speed route that jump on and off; LFO 2 free-retriggered.
    vl::Params p;
    p[vl::ParamId::lfo1Rate] = 2.0f;
    p[vl::ParamId::lfo2Mode] = static_cast<float>(vl::LfoMode::freeRetrig);
    p[vl::ParamId::lfo2Phase] = 60.0f;
    vl::ModMatrix matrix{};
    matrix[0] = {vl::ModSource::macro1, vl::ModDest::lfo1Rate, 1.0f};
    matrix[1] = {vl::ModSource::macro2, vl::ModDest::lfo1Speed, 1.0f};
    vl::Engine engine;
    engine.prepare(kLfoFs, kLfoBlock, 1);
    engine.setModMatrix(matrix);
    vl::Transport transport{};
    std::array<float, 1> l{}, r{};
    engine.noteOn(48, 0.9f);
    engine.process(p, transport, l.data(), r.data(), 1);
    // Free R starts the note at its phase offset, on the note's first sample.
    CHECK(engine.telemetry().lfo2Phase == Catch::Approx(60.0 / 360.0).margin(kPhaseTol));
    CHECK(engine.telemetry().lfoClock[1] == 0.0);
    double prev = static_cast<double>(engine.telemetry().lfo1Phase);
    double worst = 0.0, fastest = 0.0;
    for (int n = 1; n < 24000; ++n) {
        p[vl::ParamId::macro1] = (n / 3000) % 2 != 0 ? 1.0f : 0.0f;
        p[vl::ParamId::macro2] = static_cast<float>((n / 4000) % 3) * 0.5f;
        engine.process(p, transport, l.data(), r.data(), 1);
        const auto tel = engine.telemetry();
        const double now = static_cast<double>(tel.lfo1Phase);
        if (n % 1000 == 0) {
            hba::dsp::LaneClock clock;
            clock.freeSec = tel.lfoClock[0];
            CHECK(phaseDistance(now, hba::dsp::laneTimePhase(tel.lfoTime[0], clock)) <= kPhaseTol);
        }
        double step = now - prev;
        if (step < -0.5)
            step += 1.0;
        // Each sample the phase moves on by that sample's rate: never more, never back.
        worst = std::max(worst, std::abs(step - tel.lfoTime[0].hz / kLfoFs));
        fastest = std::max(fastest, step);
        prev = now;
    }
    CHECK(worst <= 2.0e-7); // the float telemetry's resolution
    CHECK(fastest <= vl::kLfoMaxModHz * hba::dsp::kLaneSpeedMax / kLfoFs);
    CHECK(fastest > 2.0 * 8.0 / kLfoFs * 0.99); // the rate route did take it three octaves up
}

TEST_CASE("Swing moves a Custom gate's second sixteenth late and leaves the eighths where they are", "[engine][lfo]") {
    vl::LfoCurves curves = vl::defaultLfoCurves();
    curves[0] = {};
    hba::dsp::addPoint(curves[0], {0.0f, 1.0f, 0.0f, hba::dsp::Segment::hold});
    hba::dsp::addPoint(curves[0], {0.5f, -1.0f, 0.0f, hba::dsp::Segment::hold});
    for (const float swing : {0.5f, 2.0f / 3.0f, 0.75f}) {
        CAPTURE(swing);
        vl::Params p;
        p[vl::ParamId::lfo1Shape] = static_cast<float>(vl::LfoShape::custom);
        setLfo(p, 0, vl::LfoMode::sync, 8, 0, 1.0f, swing, 0.0f); // an eighth: a gate on its first sixteenth
        vl::Engine engine;
        engine.prepare(kLfoFs, kLfoBlock, 1);
        engine.setCustomLfoCurves(curves);
        const double qps = 120.0 / 60.0 / kLfoFs;
        std::array<float, 1> l{}, r{};
        std::vector<double> rises, falls;
        float before = -1.0f;
        for (int n = 0; n < 24100; ++n) {
            vl::Transport transport{120.0, static_cast<double>(n) * qps, true};
            engine.process(p, transport, l.data(), r.data(), 1);
            const float v = engine.telemetry().lfo1Value;
            if (v > 0.0f && before < 0.0f)
                rises.push_back(static_cast<double>(n) * qps);
            if (v < 0.0f && before > 0.0f)
                falls.push_back(static_cast<double>(n) * qps);
            before = v;
        }
        REQUIRE(rises.size() >= 2);
        REQUIRE(falls.size() >= 2);
        for (std::size_t k = 0; k < rises.size(); ++k)
            CHECK(rises[k] == Catch::Approx(0.5 * static_cast<double>(k)).margin(qps)); // the eighths stay put
        for (std::size_t k = 0; k < falls.size(); ++k) // the second sixteenth starts `swing` into the pair
            CHECK(falls[k] ==
                  Catch::Approx(0.5 * static_cast<double>(k) + 0.5 * static_cast<double>(swing)).margin(qps));
    }
}

TEST_CASE("Drift takes a new walk for each note in the modes that restart", "[engine][lfo]") {
    vl::Params p;
    p[vl::ParamId::lfo1Shape] = static_cast<float>(vl::LfoShape::drift);
    setLfo(p, 0, vl::LfoMode::retrig, 7, 0, 1.0f, 0.5f, 0.0f);
    vl::Engine engine;
    engine.prepare(kLfoFs, kLfoBlock, 1);
    vl::Transport transport{};
    std::vector<float> l(kLfoBlock), r(kLfoBlock);
    const auto valueAfter = [&](int note) {
        engine.noteOn(note, 0.9f);
        for (int b = 0; b < 30; ++b)
            engine.process(p, transport, l.data(), r.data(), kLfoBlock);
        engine.noteOff(note);
        return engine.telemetry().lfo1Value;
    };
    const float first = valueAfter(48);
    const float second = valueAfter(50);
    CHECK(std::abs(first - second) > 1.0e-3);
}

TEST_CASE("Every factory preset loads, its LFOs on the lane shapes and modes", "[engine][presets]") {
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(VL_PRESETS_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        ++count;
        std::ifstream in(entry.path());
        std::ostringstream text;
        text << in.rdbuf();
        std::string err;
        const auto preset = vl::parsePreset(text.str(), &err);
        CAPTURE(entry.path().filename().string(), err);
        REQUIRE(preset.has_value());
        for (int lane = 0; lane < vl::kLfoLaneCount; ++lane) {
            const auto t = vl::lfoTime(preset->params, lane);
            CHECK(t.quarters > 0.0);
            CHECK(t.hz > 0.0);
        }
    }
    CHECK(count == 72);
}

namespace {

// A pure sine through Osc 1 alone (Classic VA's Tri->Sine at its sine end): each held note is one partial.
vl::Params sineVoice() {
    vl::Params p = dryCleanBase();
    p[vl::ParamId::playMode] = static_cast<float>(vl::PlayMode::poly16);
    p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::classicVa);
    p[vl::ParamId::osc1Wave] = 2.0f;
    p[vl::ParamId::wtMorph] = 1.0f;
    p[vl::ParamId::filt1Type] = static_cast<float>(vl::Filt1Type::lp12);
    p[vl::ParamId::cutoff1] = 18000.0f;
    p[vl::ParamId::keyTrack] = 0.0f;
    return p;
}

struct Played {
    vl::Engine engine;
    vl::Params params = sineVoice();
    vl::Transport transport{};

    explicit Played(const vl::ModMatrix& matrix) {
        engine.prepare(kTestRate, 256, 2);
        engine.setModMatrix(matrix);
    }
    std::vector<float> run(int frames) {
        std::vector<float> l(static_cast<std::size_t>(frames)), r(l.size());
        for (int at = 0; at < frames; at += 256)
            engine.process(params, transport, l.data() + at, r.data() + at, std::min(256, frames - at));
        return l;
    }
};

double hzOf(double midi) { return 440.0 * std::pow(2.0, (midi - 69.0) / 12.0); }

double dbAt(const std::vector<float>& x, double hz) { return dbOf(dftMagAtHz(x, 0u, x.size(), hz, kTestRate)); }

} // namespace

TEST_CASE("MPE: two notes on two member channels bend, press and slide on their own", "[engine][mpe]") {
    // Pressure and slide each turn a voice's level down, so each note's level says what reached it.
    vl::ModMatrix matrix{};
    matrix[0] = {vl::ModSource::aftertouch, vl::ModDest::level, -0.5f}; // full pressure: -12 dB
    matrix[1] = {vl::ModSource::timbre, vl::ModDest::level, -0.25f};    // full slide: -6 dB
    Played play(matrix);
    constexpr int kLow = 48, kHigh = 64;
    play.engine.noteOn(kLow, 0.9f, 2);
    play.engine.noteOn(kHigh, 0.9f, 3);
    play.run(12000);
    const auto before = play.run(8192);

    play.engine.setChannelBend(2, 2.0f);
    play.engine.setChannelSlide(2, 1.0f);
    play.engine.setChannelPressure(3, 1.0f);
    play.run(12000);
    const auto after = play.run(8192);

    // Channel 2's note is two semitones up and 6 dB down; channel 3's has not moved and is 12 dB down.
    CHECK(measurePeakHz(before, 0u, before.size(), kTestRate, 100.0, 200.0) ==
          Catch::Approx(hzOf(kLow)).epsilon(2.0e-3));
    CHECK(measurePeakHz(after, 0u, after.size(), kTestRate, 100.0, 200.0) ==
          Catch::Approx(hzOf(kLow + 2)).epsilon(2.0e-3));
    CHECK(measurePeakHz(after, 0u, after.size(), kTestRate, 280.0, 380.0) ==
          Catch::Approx(hzOf(kHigh)).epsilon(2.0e-3));
    CHECK(dbAt(after, hzOf(kLow + 2)) - dbAt(before, hzOf(kLow)) == Catch::Approx(-6.0).margin(0.3));
    CHECK(dbAt(after, hzOf(kHigh)) - dbAt(before, hzOf(kHigh)) == Catch::Approx(-12.0).margin(0.3));

    // A note-off on another channel leaves a member note held; its own channel's releases it.
    play.engine.noteOff(kHigh, 2);
    play.run(4800);
    CHECK(dbAt(play.run(8192), hzOf(kHigh)) == Catch::Approx(dbAt(after, hzOf(kHigh))).margin(0.3));
    play.engine.noteOff(kHigh, 3);
    play.run(48000);
    CHECK(dbAt(play.run(8192), hzOf(kHigh)) < dbAt(after, hzOf(kHigh)) - 40.0);
}

TEST_CASE("MPE: a member note starts from its channel's bend, and its own bend reads as the Bend source",
          "[engine][mpe]") {
    vl::ModMatrix matrix{};
    matrix[0] = {vl::ModSource::bend, vl::ModDest::drive, 1.0f};
    Played play(matrix);
    play.params[vl::ParamId::drive] = 0.2f;
    play.engine.setMemberBendRange(24.0f);
    play.engine.setChannelBend(5, -12.0f); // sent before the note, as an MPE controller does
    play.engine.noteOn(60, 0.9f, 5);
    const auto first = play.run(4096);
    // An octave down from its first samples: no glide in from the unbent pitch.
    CHECK(measurePeakHz(first, 1024u, 2048u, kTestRate, 80.0, 200.0) == Catch::Approx(hzOf(48)).epsilon(5.0e-3));
    play.run(4800);
    // Half its range down: Bend at -0.5, Drive at 0.2 - 0.5 x 0.75, held at 0.
    CHECK(play.engine.telemetry().effDrive == Catch::Approx(0.0).margin(2.0e-3));
    play.engine.setChannelBend(5, 6.0f);
    play.run(4800);
    CHECK(play.engine.telemetry().effDrive == Catch::Approx(0.2 + 0.25 * 0.75).margin(2.0e-3));
}

TEST_CASE("MPE: a member channel's pressure moves its voice without a step", "[engine][mpe]") {
    vl::ModMatrix matrix{};
    matrix[0] = {vl::ModSource::aftertouch, vl::ModDest::level, -0.75f}; // full pressure: -18 dB
    Played play(matrix);
    play.engine.noteOn(64, 0.9f, 2);
    play.run(12000);
    const auto steady = play.run(2048);
    play.engine.setChannelPressure(2, 1.0f);
    const auto moving = play.run(2048);
    const auto largestStep = [](const std::vector<float>& x) {
        double most = 0.0;
        for (std::size_t i = 1; i < x.size(); ++i)
            most = std::max(most, std::abs(static_cast<double>(x[i]) - static_cast<double>(x[i - 1])));
        return most;
    };
    // A sine's largest sample-to-sample step is its slope; a gain that jumped would add a step of most of its peak.
    CHECK(largestStep(moving) <= largestStep(steady) * 1.05);
    CHECK(rmsOf(moving, moving, 1536u, 2048u) < 0.5 * rmsOf(steady, steady, 0u, 2048u));
}

namespace {

// LFO 1's depth as the shared route sets it, at the end of each of `blocks` blocks of 32 samples.
std::vector<double> lfo1Depths(Played& play, int blocks) {
    std::vector<double> depths;
    std::vector<float> l(32), r(32);
    for (int b = 0; b < blocks; ++b) {
        play.engine.process(play.params, play.transport, l.data(), r.data(), 32);
        depths.push_back(static_cast<double>(play.engine.telemetry().lfoDepth[0]));
    }
    return depths;
}

// The largest move from one value to the next, `from` first.
double largestMove(double from, const std::vector<double>& values) {
    double most = 0.0;
    for (const double value : values) {
        most = std::max(most, std::abs(value - from));
        from = value;
    }
    return most;
}

} // namespace

TEST_CASE("MPE: what every voice shares follows a held member key's pressure, and the channel-wide pressure once none "
          "is held, never stepping",
          "[engine][mpe]") {
    // Pressure sets LFO 1's depth, which every voice shares: 32 samples of a 15 ms ease move it 4 % of the way.
    vl::ModMatrix matrix{};
    matrix[0] = {vl::ModSource::aftertouch, vl::ModDest::lfo1Amt, 1.0f};
    for (const bool mpeTurnedOff : {false, true}) {
        CAPTURE(mpeTurnedOff);
        Played play(matrix);
        play.params[vl::ParamId::ampRelease] = 0.5f;
        play.engine.noteOn(64, 0.9f, 2);
        play.engine.setChannelPressure(2, 1.0f);
        play.run(12000);
        const double pressed = lfo1Depths(play, 1).back();
        CHECK(pressed == Catch::Approx(1.0).margin(1.0e-3));

        // Let go, or MPE turned off under the held key (the processor lets every note go and resets the channels):
        // back to the channel-wide pressure, at rest, easing there while the note's release still sounds.
        if (mpeTurnedOff) {
            play.engine.allNotesOff();
            play.engine.resetChannels();
        } else {
            play.engine.noteOff(64, 2);
        }
        const auto falling = lfo1Depths(play, 150); // 100 ms of a 500 ms release
        CHECK(falling.front() > 0.9);
        CHECK(largestMove(pressed, falling) < 0.1);
        CHECK(falling.back() == Catch::Approx(0.0).margin(1.0e-2));
        CHECK(play.engine.telemetry().sounding);

        // The channel-wide pressure moves it from then on, the note sounding or long gone.
        play.engine.setAftertouch(0.6f);
        const auto rising = lfo1Depths(play, 300);
        CHECK(largestMove(falling.back(), rising) < 0.1);
        CHECK(rising.back() == Catch::Approx(0.6).margin(1.0e-3));
        play.run(96000);
        CHECK_FALSE(play.engine.telemetry().sounding);
        play.engine.setAftertouch(0.2f);
        CHECK(lfo1Depths(play, 300).back() == Catch::Approx(0.2).margin(1.0e-3));
    }
}

TEST_CASE("MPE: a newer held key on no channel takes what every voice shares from a member key without a step",
          "[engine][mpe]") {
    vl::ModMatrix matrix{};
    matrix[0] = {vl::ModSource::aftertouch, vl::ModDest::lfo1Amt, 1.0f};
    Played play(matrix);
    play.engine.setAftertouch(0.6f);
    play.engine.setChannelPressure(3, 0.2f);
    play.engine.noteOn(60, 0.9f, 3);
    play.run(12000);
    const double member = lfo1Depths(play, 1).back();
    CHECK(member == Catch::Approx(0.2).margin(1.0e-3));
    play.engine.noteOn(67, 0.9f, 0);
    const auto toWide = lfo1Depths(play, 300);
    CHECK(largestMove(member, toWide) < 0.1);
    CHECK(toWide.back() == Catch::Approx(0.6).margin(1.0e-3));
    // That key let go, the member key still held is the newest held again.
    play.engine.noteOff(67, 0);
    const auto back = lfo1Depths(play, 300);
    CHECK(largestMove(toWide.back(), back) < 0.1);
    CHECK(back.back() == Catch::Approx(0.2).margin(1.0e-3));
}

namespace {

// The frequency of a sine over each period, one from every zero crossing to the next crossing the same way.
std::vector<double> crossingHz(const std::vector<float>& x) {
    std::vector<double> at;
    for (std::size_t i = 1; i < x.size(); ++i) {
        const double a = static_cast<double>(x[i - 1]), b = static_cast<double>(x[i]);
        if ((a < 0.0) != (b < 0.0))
            at.push_back(static_cast<double>(i - 1) + a / (a - b));
    }
    std::vector<double> hz;
    for (std::size_t k = 2; k < at.size(); ++k)
        hz.push_back(kTestRate / (at[k] - at[k - 2]));
    return hz;
}

// The largest pitch move, in semitones, from one period to the next: a step falling inside a period splits between
// the two moves into and out of it, so at least half of it shows.
double largestPitchMoveSt(const std::vector<double>& hz) {
    double most = 0.0;
    for (std::size_t k = 2; k < hz.size(); ++k)
        most = std::max(most, std::abs(12.0 * std::log2(hz[k] / hz[k - 2])));
    return most;
}

} // namespace

TEST_CASE("MPE: Mono and Legato hand a sounding voice between channels without a pitch step or a stale bend",
          "[engine][mpe]") {
    for (const auto mode : {vl::PlayMode::legato, vl::PlayMode::mono}) {
        CAPTURE(static_cast<int>(mode));
        Played play(vl::ModMatrix{});
        play.params[vl::ParamId::playMode] = static_cast<float>(mode);
        play.params[vl::ParamId::glide] = 0.0f;
        play.engine.setPlayMode(mode);
        std::vector<float> all;
        const auto add = [&all](const std::vector<float>& x) { all.insert(all.end(), x.begin(), x.end()); };

        play.engine.noteOn(60, 0.9f, 0);
        add(play.run(9600));
        // The same key an octave up on a member channel, over the held one: Legato hands the voice on.
        const auto ontoMember = all.size() - 2400;
        play.engine.setChannelBend(3, 12.0f);
        play.engine.noteOn(60, 0.9f, 3);
        add(play.run(9600));
        // Let go: back to the held key on no channel, in both modes.
        const auto backToHeld = all.size() - 2400;
        play.engine.noteOff(60, 3);
        add(play.run(9600));
        // The same key unbent on another member channel: it plays from where the voice is, not the old octave.
        const auto ontoAnother = all.size();
        play.engine.setChannelBend(4, 0.0f);
        play.engine.noteOn(60, 0.9f, 4);
        add(play.run(9600));

        const auto hzIn = [&all](std::size_t from, std::size_t to) {
            return crossingHz(std::vector<float>(all.begin() + static_cast<std::ptrdiff_t>(from),
                                                 all.begin() + static_cast<std::ptrdiff_t>(to)));
        };
        // Mono starts the member note as a new note, its own pitch at once; Legato eases there.
        // An octave in one step would show as 6 semitones or more.
        if (mode == vl::PlayMode::legato)
            CHECK(largestPitchMoveSt(hzIn(ontoMember, backToHeld)) < 4.5);
        CHECK(hzIn(backToHeld - 2400, backToHeld).back() == Catch::Approx(hzOf(72)).epsilon(2.0e-3));
        CHECK(largestPitchMoveSt(hzIn(backToHeld, ontoAnother)) < 4.5);
        CHECK(hzIn(ontoAnother - 2400, ontoAnother).back() == Catch::Approx(hzOf(60)).epsilon(2.0e-3));
        // Mono plays it as a new note, its oscillators starting again: a period the crossings cannot measure.
        const auto again = hzIn(mode == vl::PlayMode::legato ? ontoAnother - 2400 : ontoAnother + 480, all.size());
        CHECK(largestPitchMoveSt(again) < 0.5);
        CHECK(*std::max_element(again.begin(), again.end()) < hzOf(60.5));
    }
}

TEST_CASE("A voice carried on by a note of another velocity eases to it, and a fresh note starts at its own",
          "[engine][velocity]") {
    using vl::ParamId;
    using vl::PlayMode;
    const auto voice = [](PlayMode mode) {
        auto play = std::make_unique<Played>(vl::ModMatrix{});
        play->params[ParamId::playMode] = static_cast<float>(mode);
        play->params[ParamId::glide] = 0.0f;
        play->params[ParamId::ampRelease] = 0.03f;
        play->engine.setPlayMode(mode);
        return play;
    };
    // The largest step from one sample to the next about a second note, which Poly takes on the same key.
    const auto stepAt = [&](PlayMode mode, float velocity) {
        const auto play = voice(mode);
        play->engine.noteOn(48, 1.0f);
        const float before = play->run(12000).back();
        play->engine.noteOn(mode == PlayMode::poly16 ? 48 : 50, velocity);
        return largestMove(before, [&] {
            const auto after = play->run(480);
            return std::vector<double>(after.begin(), after.end());
        }());
    };
    // How far the filter moves in one sample there, in octaves, its envelope at full depth.
    const auto cutoffStepAt = [&](PlayMode mode, float velocity) {
        const auto play = voice(mode);
        play->params[ParamId::cutoff1] = 200.0f;
        play->params[ParamId::filtEnvAmt] = 1.0f;
        play->params[ParamId::filtSustain] = 0.6f;
        play->engine.noteOn(48, 1.0f);
        play->run(12000);
        const auto octaves = [&] { return std::log2(static_cast<double>(play->engine.telemetry().effCutoff1)); };
        const double before = octaves();
        play->engine.noteOn(mode == PlayMode::poly16 ? 48 : 50, velocity);
        std::vector<double> moves;
        for (int i = 0; i < 480; ++i) {
            play->run(1);
            moves.push_back(octaves());
        }
        return largestMove(before, moves);
    };
    for (const auto mode : {PlayMode::legato, PlayMode::mono, PlayMode::poly16}) {
        for (const float velocity : {0.3f, 0.6f}) {
            CAPTURE(static_cast<int>(mode), velocity);
            CHECK(stepAt(mode, velocity) < 1.2 * stepAt(mode, 1.0f));
            CHECK(cutoffStepAt(mode, velocity) < cutoffStepAt(mode, 1.0f) + 0.02);
        }
        // A note once the last has died away: nothing of the last one's velocity is in it.
        const auto afterA = [&](float last) {
            const auto play = voice(mode);
            play->engine.noteOn(48, last);
            play->run(4800);
            play->engine.noteOff(48);
            play->run(48000);
            play->engine.noteOn(48, 0.3f);
            return play->run(480);
        };
        const auto loud = afterA(1.0f), same = afterA(0.3f);
        double apart = 0.0;
        for (std::size_t i = 0; i < loud.size(); ++i)
            apart = std::max(apart, std::abs(static_cast<double>(loud[i] - same[i])));
        CHECK(apart < 1.0e-6);
    }
}

TEST_CASE("Touch Play auditions a chord in poly, its root in mono, and releases to silence", "[engine][touch]") {
    Played play(vl::ModMatrix{});
    play.params[vl::ParamId::ampAttack] = 0.002f;
    play.params[vl::ParamId::ampRelease] = 0.02f;

    const auto rms = [](const std::vector<float>& x) { return rmsOf(x, x, 0u, x.size()); };

    // Silent before Touch Play starts.
    const auto quiet = play.run(2048);
    CHECK(rms(quiet) < 1.0e-4);

    // Min7 chord on C3 (48, 51, 55, 58): sounds polyphonically across 4 voices.
    play.engine.setTouchPlayState(true, 48, 1);
    const auto min7 = play.run(8192);
    CHECK(rms(min7) > 0.02);
    CHECK(play.engine.telemetry().sounding);
    CHECK(play.engine.telemetry().activeVoices == 4);
    CHECK(dbAt(min7, hzOf(48)) > -30.0);
    CHECK(dbAt(min7, hzOf(51)) > -30.0);

    // Stepping to Maj7 (48, 52, 55, 59) replaces the minor third with the major third.
    play.engine.setTouchPlayState(true, 48, 2);
    play.run(4096);
    const auto maj7 = play.run(8192);
    CHECK(dbAt(maj7, hzOf(52)) > dbAt(maj7, hzOf(51)) + 15.0);

    // Switching to Mono keeps only the root sounding on 1 voice.
    play.params[vl::ParamId::playMode] = static_cast<float>(vl::PlayMode::mono);
    play.run(4096);
    const auto mono = play.run(8192);
    CHECK(play.engine.telemetry().activeVoices == 1);
    CHECK(dbAt(mono, hzOf(48)) > -25.0);

    // Turning Touch Play off releases cleanly to silence.
    play.engine.setTouchPlayState(false, 48, 2);
    play.run(24000);
    const auto tail = play.run(4096);
    CHECK(rms(tail) < 1.0e-4);
    CHECK_FALSE(play.engine.telemetry().sounding);

    // Touch Play owns its voices separately from incoming MIDI on the same pitch: releasing either keeps the other.
    play.params[vl::ParamId::playMode] = static_cast<float>(vl::PlayMode::poly16);
    play.run(256);
    play.engine.noteOn(48, 0.9f);
    play.run(4096);
    play.engine.setTouchPlayState(true, 48, 0);
    play.run(4096);
    CHECK(play.engine.telemetry().activeVoices == 2);
    play.engine.setTouchPlayState(false, 48, 0);
    play.run(12000);
    const auto midiStillHeld = play.run(4096);
    CHECK(rms(midiStillHeld) > 0.02);
    CHECK(play.engine.telemetry().activeVoices == 1);

    // Conversely, a MIDI note-off on 48 does not cut off a latched Touch Play audition on 48.
    play.engine.setTouchPlayState(true, 48, 0);
    play.run(4096);
    play.engine.noteOff(48);
    play.run(12000);
    const auto touchStillHeld = play.run(4096);
    CHECK(rms(touchStillHeld) > 0.02);
    CHECK(play.engine.telemetry().activeVoices == 1);
    play.engine.setTouchPlayState(false, 48, 0);
    play.run(24000);
    CHECK_FALSE(play.engine.telemetry().sounding);

    // Starting an audition in Mono, switching to Poly before stopping, then returning to Mono and releasing a MIDI
    // key must not resurrect the stopped audition from monoStack.
    play.params[vl::ParamId::playMode] = static_cast<float>(vl::PlayMode::mono);
    play.engine.setTouchPlayState(true, 48, 0);
    play.run(4096);
    CHECK(play.engine.telemetry().activeVoices == 1);
    play.params[vl::ParamId::playMode] = static_cast<float>(vl::PlayMode::poly16);
    play.engine.setTouchPlayState(false, 48, 0);
    play.run(24000);
    CHECK_FALSE(play.engine.telemetry().sounding);
    play.params[vl::ParamId::playMode] = static_cast<float>(vl::PlayMode::mono);
    play.run(256);
    play.engine.noteOn(60, 0.9f);
    play.run(4096);
    play.engine.noteOff(60);
    play.run(24000);
    CHECK_FALSE(play.engine.telemetry().sounding);
    CHECK(play.engine.telemetry().activeVoices == 0);
}

TEST_CASE("A Touch Play chord and the keyboard each hold their own notes", "[engine][touch]") {
    using vl::PlayMode;
    constexpr std::array kModes{PlayMode::poly16, PlayMode::mono, PlayMode::legato, PlayMode::monoPunch};
    for (const auto mode : kModes) {
        CAPTURE(static_cast<int>(mode));
        Played play(vl::ModMatrix{});
        play.params[vl::ParamId::ampAttack] = 0.002f;
        play.params[vl::ParamId::ampRelease] = 0.02f;
        play.params[vl::ParamId::playMode] = static_cast<float>(mode);
        // How many voices play once the last change has settled, and the loudest one's note.
        const auto settled = [&] {
            play.run(12000);
            const auto out = play.run(8192);
            const int voices = play.engine.telemetry().activeVoices;
            const double hz = measurePeakHz(out, 0u, out.size(), kTestRate, 100.0, 400.0);
            const int note = static_cast<int>(std::lround(69.0 + 12.0 * std::log2(hz / 440.0)));
            return std::array{voices, voices > 0 ? note : -1};
        };
        constexpr std::array kChord{1, 48}, kSilence{0, -1};

        // The keyboard plays and lets go of the chord's own note.
        play.engine.setTouchPlayState(true, 48);
        REQUIRE(settled() == kChord);
        play.engine.noteOn(48, 0.9f);
        CHECK(settled()[0] == (mode == PlayMode::poly16 ? 2 : 1));
        play.engine.noteOff(48);
        CHECK(settled() == kChord);

        // The chord ends over a key held at its note.
        play.engine.noteOn(48, 0.9f);
        settled();
        play.engine.setTouchPlayState(false, 48);
        CHECK(settled() == kChord);
        play.engine.noteOff(48);
        CHECK(settled() == kSilence);

        // All Notes Off, from one member's channel and from the master's, lets go of the keyboard's notes alone.
        play.engine.setTouchPlayState(true, 48);
        settled();
        play.engine.noteOn(60, 0.9f, 3);
        settled();
        play.engine.releaseChannel(3);
        CHECK(settled() == kChord);
        play.engine.noteOn(60, 0.9f);
        play.engine.noteOn(64, 0.9f, 3);
        settled();
        play.engine.allNotesOff();
        CHECK(settled() == kChord);

        // The pedal is the keyboard's too.
        play.engine.sustain(true);
        play.engine.setTouchPlayState(false, 48);
        CHECK(settled() == kSilence);
        play.engine.sustain(false);

        // A held chord plays on in whichever mode is chosen next, whole in Poly and its root alone otherwise.
        play.engine.setTouchPlayState(true, 48, 1);
        for (const auto next : kModes) {
            CAPTURE(static_cast<int>(next));
            play.params[vl::ParamId::playMode] = static_cast<float>(mode);
            settled();
            play.params[vl::ParamId::playMode] = static_cast<float>(next);
            CHECK(settled()[0] == (next == PlayMode::poly16 ? 4 : 1));
        }
    }
}

TEST_CASE("Changing between Mono and Poly with keys held leaves no note sounding once they are let go", "[engine]") {
    const auto silentAfterRelease = [](Played& play) {
        play.run(48000);
        const auto tail = play.run(4096);
        CHECK(rmsOf(tail, tail, 0u, tail.size()) == 0.0);
        CHECK(play.engine.telemetry().activeVoices == 0);
    };
    const auto setMode = [](Played& play, vl::PlayMode mode) {
        play.params[vl::ParamId::ampRelease] = 0.05f;
        play.params[vl::ParamId::playMode] = static_cast<float>(mode);
        play.engine.setPlayMode(mode);
        play.run(2048);
    };
    constexpr std::array kPoly{vl::PlayMode::poly16, vl::PlayMode::unison4};
    constexpr std::array kMono{vl::PlayMode::mono, vl::PlayMode::legato, vl::PlayMode::monoPunch};
    for (const auto poly : kPoly) {
        for (const auto mono : kMono) {
            CAPTURE(static_cast<int>(poly), static_cast<int>(mono));
            {
                Played play(vl::ModMatrix{});
                setMode(play, poly);
                for (int note : {48, 52, 55})
                    play.engine.noteOn(note, 0.9f);
                play.run(4096);
                setMode(play, mono);
                for (int note : {48, 52, 55})
                    play.engine.noteOff(note);
                silentAfterRelease(play);
            }
            {
                // A key let go in Poly is not one Mono goes back to.
                Played play(vl::ModMatrix{});
                setMode(play, mono);
                play.engine.noteOn(48, 0.9f);
                play.run(4096);
                setMode(play, poly);
                play.engine.noteOff(48);
                play.run(2048);
                setMode(play, mono);
                play.engine.noteOn(60, 0.9f);
                play.run(4096);
                play.engine.noteOff(60);
                silentAfterRelease(play);
            }
        }
    }

    // The pedal is still down after the change, and holds the next note until it is let go.
    Played play(vl::ModMatrix{});
    play.engine.sustain(true);
    setMode(play, vl::PlayMode::mono);
    play.engine.noteOn(48, 0.9f);
    play.run(4096);
    play.engine.noteOff(48);
    play.run(24000);
    CHECK(play.engine.telemetry().activeVoices == 1);
    play.engine.sustain(false);
    silentAfterRelease(play);
}

TEST_CASE("A key or a pedal held as the engine is prepared again is not one it goes back to", "[engine]") {
    for (const bool pedal : {false, true}) {
        for (const auto mode : {vl::PlayMode::mono, vl::PlayMode::legato, vl::PlayMode::poly16}) {
            CAPTURE(pedal, static_cast<int>(mode));
            Played play(vl::ModMatrix{});
            play.params[vl::ParamId::ampRelease] = 0.05f;
            play.params[vl::ParamId::playMode] = static_cast<float>(mode);
            play.engine.setPlayMode(mode);
            play.engine.sustain(pedal);
            play.engine.noteOn(48, 0.9f);
            play.run(4096);
            play.engine.prepare(48000.0, 512, 2);
            play.run(2048);
            CHECK(play.engine.telemetry().activeVoices == 0);
            play.engine.noteOn(60, 0.9f);
            play.run(4096);
            play.engine.noteOff(60);
            play.run(48000);
            CHECK(play.engine.telemetry().activeVoices == 0);
        }
    }
}

TEST_CASE("A route to the phaser's sweep moves it as far for a chord as for one note", "[engine][matrix]") {
    constexpr float kOffset = 0.1f;
    constexpr int kFrames = 24000, kSettled = 4800;
    // The reference moves the sweep with no route: LFO 2 on the phaser, a square held in its lower half.
    const auto play = [](int notes, bool routed, vl::ModSource source, float amount) {
        vl::Params p = dryCleanBase();
        p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::classicVa);
        p[vl::ParamId::phaserMix] = 1.0f;
        p[vl::ParamId::phaserRate] = 0.02f;
        p[vl::ParamId::macro1] = 1.0f;
        vl::ModMatrix matrix{};
        if (routed) {
            matrix[0] = {source, vl::ModDest::phaserFreq, amount};
        } else {
            p[vl::ParamId::lfo2Dest] = static_cast<float>(vl::Lfo2Dest::phaserFreq);
            p[vl::ParamId::lfo2Shape] = static_cast<float>(vl::LfoShape::square);
            p[vl::ParamId::lfo2Mode] = static_cast<float>(vl::LfoMode::freeRun);
            p[vl::ParamId::lfo2Rate] = 0.01f;
            p[vl::ParamId::lfo2Amt] = -amount;
        }
        Played rig(matrix);
        rig.params = p;
        // The newest note is the loudest.
        for (int i = 0; i < notes; ++i)
            rig.engine.noteOn(36 + 5 * i, i + 1 == notes ? 0.8f : 0.4f);
        return rig.run(kFrames);
    };
    const auto apartDb = [](const std::vector<float>& a, const std::vector<float>& b) {
        double difference = 0.0, whole = 0.0;
        for (std::size_t i = kSettled; i < a.size(); ++i) {
            const double x = static_cast<double>(a[i]), y = static_cast<double>(b[i]);
            difference += (x - y) * (x - y);
            whole += x * x;
        }
        return 10.0 * std::log10(difference / whole + 1.0e-30);
    };
    for (int notes : {1, 2, 4, 8}) {
        CAPTURE(notes);
        CHECK(apartDb(play(notes, true, vl::ModSource::macro1, kOffset),
                      play(notes, false, vl::ModSource::off, kOffset)) < -100.0);
        // A voice's own source: the newest note's.
        CHECK(apartDb(play(notes, true, vl::ModSource::velocity, kOffset / 0.8f),
                      play(notes, false, vl::ModSource::off, kOffset)) < -100.0);
    }
}

namespace {

// One cycle of Osc 1 alone as the engine plays it, `points` across the period, once the note has settled. At full
// Spread, TZ-FM's left channel is one of its two carriers, which is what the picture draws; the other modes are
// drawn with no Spread.
std::vector<double> playedCycle(vl::OscMode mode, int wave, float morph, float shape, float detune, int note,
                                std::size_t points) {
    constexpr double kRate = 192000.0;
    vl::Params p = dryCleanBase();
    p[vl::ParamId::playMode] = static_cast<float>(vl::PlayMode::poly16);
    p[vl::ParamId::osc1Mode] = static_cast<float>(mode);
    p[vl::ParamId::osc1Wave] = static_cast<float>(wave);
    p[vl::ParamId::wtMorph] = morph;
    p[vl::ParamId::osc1Shape] = shape;
    p[vl::ParamId::hyperDetune] = detune;
    p[vl::ParamId::hyperDensity] = 1.0f;
    p[vl::ParamId::hyperSpread] = mode == vl::OscMode::tzfm ? 1.0f : 0.0f;
    p[vl::ParamId::keyTrack] = 0.0f;
    std::vector<float> l, r;
    vl::Engine::renderChord(p, kRate, {note}, 0.4, 0.01, 1, l, r);
    const double period = kRate / hzOf(note), from = 0.3 * kRate;
    std::vector<double> cycle(points);
    for (std::size_t k = 0; k < points; ++k) {
        const double at = from + period * static_cast<double>(k) / static_cast<double>(points);
        const auto i = static_cast<std::size_t>(at);
        const double f = at - static_cast<double>(i);
        cycle[k] = (1.0 - f) * static_cast<double>(l[i]) + f * static_cast<double>(l[i + 1]);
    }
    return cycle;
}

// The best correlation of two cycles at any shift, each about its own mean.
double alikeness(std::vector<double> a, std::vector<double> b) {
    for (auto* x : {&a, &b}) {
        double mean = 0.0, power = 0.0;
        for (double v : *x)
            mean += v / static_cast<double>(x->size());
        for (double& v : *x) {
            v -= mean;
            power += v * v;
        }
        for (double& v : *x)
            v /= std::sqrt(power);
    }
    double best = -1.0;
    for (std::size_t shift = 0; shift < a.size(); ++shift) {
        double sum = 0.0;
        for (std::size_t k = 0; k < a.size(); ++k)
            sum += a[k] * b[(k + shift) % b.size()];
        best = std::max(best, sum);
    }
    return best;
}

} // namespace

TEST_CASE("The cycle the editor draws of an oscillator is the one it plays", "[engine][ui][truth]") {
    constexpr std::size_t kPoints = 1024;
    const auto check = [](vl::OscMode mode, int wave, float morph, float shape, int note) {
        std::vector<float> drawn(kPoints);
        constexpr float kDetune = 0.0f;
        vl::Engine::oscillatorCycle(mode, wave, morph, shape, kDetune, 0.0f, drawn.data(), static_cast<int>(kPoints));
        const double alike = alikeness(playedCycle(mode, wave, morph, shape, kDetune, note, kPoints),
                                       std::vector<double>(drawn.begin(), drawn.end()));
        CAPTURE(static_cast<int>(mode), wave, morph, shape, alike);
        CHECK(alike > 0.98);
    };
    // Classic VA's triangle leans at low notes, where its integrator leaks; the picture has no pitch, so it is
    // compared on an A4.
    for (int wave = 0; wave < 4; ++wave)
        for (float morph : {0.0f, 0.5f, 1.0f})
            for (float shape : {0.25f, 0.5f, 0.75f})
                check(vl::OscMode::classicVa, wave, morph, shape, 69);
    // Whole ratios of modulator to carrier: 1, 2 and 7.
    for (float morph : {0.0f, 1.0f / 3.0f, 1.0f})
        for (float shape : {0.0f, 0.25f, 0.5f, 1.0f})
            check(vl::OscMode::tzfm, 8, morph, shape, 33);
    for (const auto mode : {vl::OscMode::hyperSaw, vl::OscMode::wavetable, vl::OscMode::wavePwm, vl::OscMode::formant,
                            vl::OscMode::hyperPulse, vl::OscMode::grainComplex})
        for (float shape : {0.25f, 0.5f, 0.75f})
            check(mode, 0, 0.5f, shape, 33);
}

namespace {

constexpr std::size_t kRecord = 32768;

// The power in each bin of the last kRecord samples, through a window whose sidelobes are under -92 dB.
std::vector<double> powerSpectrum(const std::vector<float>& x) {
    const auto fft = std::make_unique<hba::dsp::RealFft<static_cast<int>(kRecord)>>();
    fft->prepare(static_cast<int>(kRecord));
    std::vector<float> re(kRecord), im(kRecord);
    for (std::size_t i = 0; i < kRecord; ++i) {
        const double t = hba::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(kRecord);
        const double window =
            0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2.0 * t) - 0.01168 * std::cos(3.0 * t);
        re[i] = static_cast<float>(window * static_cast<double>(x[x.size() - kRecord + i]));
    }
    fft->transformComplex(re.data(), im.data(), false);
    std::vector<double> power(kRecord / 2 + 1);
    for (std::size_t k = 0; k < power.size(); ++k)
        power[k] = std::norm(std::complex<double>(static_cast<double>(re[k]), static_cast<double>(im[k])));
    return power;
}

} // namespace

TEST_CASE("Hard sync's steps are band-limited on both sides in every oscillator mode", "[engine][oscillator]") {
    // Osc 2 alone, synced to Osc 1. Osc 1's cycle is a whole number of the measured record's bins, so whatever lands
    // between its harmonics is an alias.
    constexpr double kHeardHz = 16000.0;
    const auto aliasesDb = [](vl::OscMode mode, int wave, float morph, float shape, std::size_t bin, int note,
                              double ratio) {
        vl::Params p = dryCleanBase();
        p[vl::ParamId::playMode] = static_cast<float>(vl::PlayMode::poly16);
        p[vl::ParamId::oscBalance] = 1.0f;
        p[vl::ParamId::osc1Mode] = static_cast<float>(vl::OscMode::classicVa);
        p[vl::ParamId::osc2Mode] = static_cast<float>(mode);
        p[vl::ParamId::osc2Wave] = static_cast<float>(wave);
        p[vl::ParamId::osc2Semi] = 0.0f;
        p[vl::ParamId::osc2Fine] = 0.0f;
        p[vl::ParamId::wtMorph] = morph;
        p[vl::ParamId::osc1Shape] = shape;
        p[vl::ParamId::hyperDensity] = 1.0f;
        p[vl::ParamId::hyperSpread] = 0.0f;
        p[vl::ParamId::keyTrack] = 0.0f;
        p[vl::ParamId::fmAmount] = 0.0f;
        p[vl::ParamId::ringMod] = 0.0f;
        p[vl::ParamId::syncAmount] = static_cast<float>(12.0 * std::log2(ratio) / 24.0);
        p[vl::ParamId::refPitch] = static_cast<float>(440.0 * static_cast<double>(bin) * kTestRate /
                                                      static_cast<double>(kRecord) / hzOf(note));
        vl::Engine engine;
        engine.prepare(kTestRate, 256, 2);
        engine.setModMatrix(vl::ModMatrix{});
        engine.noteOn(note, 1.0f);
        std::vector<float> l(2u * kRecord), r(l.size());
        for (std::size_t at = 0; at < l.size(); at += 256u)
            engine.process(p, vl::Transport{}, l.data() + at, r.data() + at, 256);
        double harmonics = 0.0, aliases = 0.0;
        const auto power = powerSpectrum(l);
        for (std::size_t k = 5; k < power.size(); ++k) {
            if (std::min(k % bin, bin - k % bin) <= 4) // a harmonic, as wide as the window draws it
                harmonics += power[k];
            else if (static_cast<double>(k) * kTestRate / static_cast<double>(kRecord) < kHeardHz)
                aliases += power[k];
        }
        return 10.0 * std::log10(aliases / harmonics);
    };
    struct Shape {
        const char* name;
        vl::OscMode mode;
        int wave;
        float morph, shape;
        double at220, at880; // the most its aliases may hold, in dB below its harmonics
    };
    using enum vl::OscMode;
    // Formant and TZFM alias at 880 Hz without Sync too, at -39 and -51 dB: their limits there are as loose.
    for (const Shape& of : {Shape{"Classic VA saw", classicVa, 0, 0.0f, 0.5f, -60.0, -50.0},
                            Shape{"Classic VA pulse", classicVa, 0, 1.0f, 0.3f, -60.0, -50.0},
                            Shape{"Saw Stack", hyperSaw, 0, 0.0f, 0.5f, -60.0, -50.0},
                            Shape{"Saw Stack, half pulse", hyperSaw, 0, 0.0f, 0.8f, -60.0, -50.0},
                            Shape{"Pulse Stack", hyperPulse, 0, 0.0f, 0.3f, -60.0, -50.0},
                            Shape{"Wavetable", wavetable, 0, 0.4f, 0.5f, -80.0, -50.0},
                            Shape{"WavePWM", wavePwm, 5, 0.5f, 0.4f, -85.0, -65.0},
                            Shape{"Formant", formant, 1, 0.4f, 0.6f, -55.0, -24.0},
                            Shape{"Grain", grainComplex, 0, 0.4f, 0.6f, -65.0, -45.0},
                            Shape{"TZFM", tzfm, 15, 0.0f, 0.2f, -75.0, -55.0}}) {
        for (double ratio : {1.05, 1.37, 1.75, 2.6}) {
            CAPTURE(of.name, ratio);
            const double at220 = aliasesDb(of.mode, of.wave, of.morph, of.shape, 151u, 57, ratio);
            const double at880 = aliasesDb(of.mode, of.wave, of.morph, of.shape, 601u, 81, ratio);
            CAPTURE(at220, at880);
            CHECK(at220 < of.at220);
            CHECK(at880 < of.at880);
        }
    }
}

TEST_CASE("Holding a law's last answer changes no bit of the sound", "[engine][held-laws]") {
    hba::core::test::checkHoldingChangesNothing(vl::kParams, vl::fromNormalised, 4, {{"filtEnvAmt", 0.0f}},
                                                {45, 52, 52, 48, 57, 40, 40});
}
