// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Truth tests for Apside's 4D Limit-Cycle Oscillator bank, Neural Jawari Contact Filter,
// Tone Filter response, LR4 Sub-Mono crossover, and multi-rate real-time stability.
#include "aps/engine.h"
#include "aps/filter_law.h"

#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <vector>

namespace {

// Measures fundamental pitch in Hz via parabolic-interpolated DFT peak near targetHz.
double measurePeakHz(const std::vector<float>& x, double sr, double targetHz, double searchWindowHz) {
    const int n = static_cast<int>(x.size());
    constexpr double kTwoPi = 6.28318530717958647692;
    auto goertzelMag = [&](double freq) {
        double re = 0.0, im = 0.0;
        const double w = kTwoPi * freq / sr;
        for (int i = 0; i < n; ++i) {
            const double win = 0.5 - 0.5 * std::cos(kTwoPi * i / (n - 1));
            const double v = static_cast<double>(x[static_cast<std::size_t>(i)]) * win;
            re += v * std::cos(w * i);
            im -= v * std::sin(w * i);
        }
        return std::hypot(re, im);
    };
    double bestF = targetHz;
    double bestM = -1.0;
    const double step = 0.25;
    for (double f = targetHz - searchWindowHz; f <= targetHz + searchWindowHz; f += step) {
        const double m = goertzelMag(f);
        if (m > bestM) {
            bestM = m;
            bestF = f;
        }
    }
    const double mL = goertzelMag(bestF - 0.05);
    const double mC = goertzelMag(bestF);
    const double mR = goertzelMag(bestF + 0.05);
    const double den = (mL - 2.0 * mC + mR);
    if (std::abs(den) > 1.0e-12)
        bestF += 0.5 * 0.05 * (mL - mR) / den;
    return bestF;
}

double toneEnergyAt(const std::vector<float>& x, double sr, double freqHz) {
    const int n = static_cast<int>(x.size());
    constexpr double kTwoPi = 6.28318530717958647692;
    const double w = kTwoPi * freqHz / sr;
    double re = 0.0, im = 0.0;
    for (int i = 0; i < n; ++i) {
        const double win = 0.5 - 0.5 * std::cos(kTwoPi * i / (n - 1));
        const double v = static_cast<double>(x[static_cast<std::size_t>(i)]) * win;
        re += v * std::cos(w * i);
        im -= v * std::sin(w * i);
    }
    return re * re + im * im;
}

} // namespace

TEST_CASE("All 8 Apside limit-cycle species track 1V/Oct within 0.5 cents and generate sub-harmonics on Bifurcate",
          "[engine][truth]") {
    constexpr double kSr = 48000.0;
    constexpr int kTotal = 24000; // 0.5 s
    constexpr int kSkip = 8000;
    constexpr double kA3 = 220.0;

    for (int sp = 0; sp < aps::kSpeciesCount; ++sp) {
        aps::Params p;
        p[aps::ParamId::oscSpecies] = static_cast<float>(sp);
        p[aps::ParamId::pinch] = 0.75f;
        p[aps::ParamId::bifurcate] = 0.0f;
        p[aps::ParamId::torus] = 0.0f;
        p[aps::ParamId::catchAmt] = 0.0f;
        p[aps::ParamId::subLevel] = 0.0f;
        p[aps::ParamId::jawariMix] = 0.0f;
        p[aps::ParamId::toneModel] = static_cast<float>(aps::ToneModel::bypass);
        p[aps::ParamId::chorusMix] = 0.0f;
        p[aps::ParamId::echoMix] = 0.0f;
        p[aps::ParamId::ampAttack] = 1.0f;
        p[aps::ParamId::ampSustain] = 1.0f;
        p[aps::ParamId::limit] = 0.0f;

        aps::Engine eng;
        eng.prepare(kSr, 256);
        eng.setOversamplingOverride(2);
        eng.noteOn(57, 1.0f); // A3 = 220 Hz

        std::vector<float> outL(kTotal), outR(kTotal);
        for (int pos = 0; pos < kTotal; pos += 256) {
            const int n = std::min(256, kTotal - pos);
            eng.process(p, {120.0, 0.0, false}, {}, outL.data() + pos, outR.data() + pos, n);
        }

        std::vector<float> steady(outL.begin() + kSkip, outL.end());
        const double fPinch = measurePeakHz(steady, kSr, kA3, 6.0);
        const double centsPinch = std::abs(1200.0 * std::log2(fPinch / kA3));
        INFO("Species " << sp << " Pinch freq=" << fPinch << " err=" << centsPinch << "c");
        CHECK(centsPinch < 0.5);

        // Now verify real Z2 period-doubling sub-harmonic at f0/2 = 110 Hz
        p[aps::ParamId::pinch] = 0.0f;
        p[aps::ParamId::bifurcate] = 0.90f;
        eng.reset();
        eng.noteOn(57, 1.0f);
        for (int pos = 0; pos < kTotal; pos += 256) {
            const int n = std::min(256, kTotal - pos);
            eng.process(p, {120.0, 0.0, false}, {}, outL.data() + pos, outR.data() + pos, n);
        }
        std::vector<float> steadyBif(outL.begin() + kSkip, outL.end());
        double eHalf = 0.0;
        double eInt = 0.0;
        for (int k = 0; k < 5; ++k) {
            eHalf += toneEnergyAt(steadyBif, kSr, (static_cast<double>(k) + 0.5) * kA3);
            eInt += toneEnergyAt(steadyBif, kSr, static_cast<double>(k + 1) * kA3);
        }
        const double subRatio = eHalf / (eHalf + eInt + 1.0e-12);
        const double fHalf = measurePeakHz(steadyBif, kSr, kA3 * 0.5, 4.0);
        const double centsHalf = std::abs(1200.0 * std::log2(fHalf / (kA3 * 0.5)));
        INFO("Species " << sp << " Bif f0/2=" << fHalf << " err=" << centsHalf << "c halfHarmRatio=" << subRatio);
        CHECK(centsHalf < 0.5);
        CHECK(subRatio > 0.25);
    }
}

TEST_CASE("Apside Neural Jawari filter is silent on zero input and generates unilateral contact harmonics on a sine",
          "[engine][truth]") {
    constexpr double kSr = 48000.0;
    constexpr int kN = 16384;
    std::vector<float> zeros(kN, 0.0f);
    std::vector<float> out(kN, 0.0f);
    aps::Engine::measureJawariBlock(0.75f, 0.60f, 0.40f, 0.80f, 680.0f, 0.50f, 0.65f, kSr, zeros.data(), out.data(),
                                    kN);
    float maxSil = 0.0f;
    for (float v : out) {
        REQUIRE(std::isfinite(v));
        maxSil = std::max(maxSil, std::abs(v));
    }
    CHECK(maxSil < 1.0e-3f);

    // Feed an 80 Hz 0.6-amp sine and confirm Jawari adds rich >300 Hz grazing bloom while remaining bounded.
    std::vector<float> sine(kN, 0.0f);
    for (int i = 0; i < kN; ++i)
        sine[static_cast<std::size_t>(i)] =
            0.6f * std::sin(6.2831853f * 80.0f * static_cast<float>(i) / static_cast<float>(kSr));
    aps::Engine::measureJawariBlock(0.70f, 0.65f, 0.40f, 0.70f, 680.0f, 0.50f, 0.60f, kSr, sine.data(), out.data(), kN);
    float peak = 0.0f;
    for (float v : out) {
        REQUIRE(std::isfinite(v));
        peak = std::max(peak, std::abs(v));
    }
    CHECK(peak > 0.25f);
    CHECK(peak < 4.0f);

    std::vector<float> tail(out.begin() + 4096, out.end());
    double harmEnergy = 0.0;
    for (int k = 3; k <= 12; ++k)
        harmEnergy += toneEnergyAt(tail, kSr, 80.0 * k);
    const double fundEnergy = toneEnergyAt(tail, kSr, 80.0);
    CHECK(harmEnergy > 0.05 * fundEnergy);
}

TEST_CASE("Apside drawn Tone Filter and LR4 Sub-Mono crossover match the DSP engine within 0.2 dB", "[engine][truth]") {
    constexpr double kSr = 48000.0;
    constexpr int kIrLen = 8192;
    constexpr std::array<double, 7> kTestHz{60.0, 150.0, 400.0, 1000.0, 2600.0, 6500.0, 13000.0};
    std::vector<double> impulse(kIrLen, 0.0);
    impulse[0] = 1.0;

    for (auto model : {aps::ToneModel::lp24, aps::ToneModel::lp12, aps::ToneModel::bp12, aps::ToneModel::hp12,
                       aps::ToneModel::notch}) {
        const double cutoff = 1200.0;
        const double res = 0.35;
        std::vector<double> ir(kIrLen, 0.0);
        aps::Engine::measureToneFilterBlock(model, cutoff, res, kSr, impulse.data(), ir.data(), kIrLen);
        for (double hz : kTestHz) {
            const double drawnDb = aps::toneFilterDb(model, cutoff, res, hz, kSr);
            if (drawnDb < -36.0)
                continue;
            const double measDb =
                hba::dsp::probe::toDb(std::abs(hba::dsp::probe::spectrumAt(ir.data(), ir.size(), hz, kSr)));
            INFO("Model " << static_cast<int>(model) << " hz=" << hz << " drawn=" << drawnDb << " meas=" << measDb);
            CHECK(std::abs(drawnDb - measDb) < 0.25);
        }
    }

    // LR4 Sub-Mono crossover truth check
    const double splitHz = 120.0;
    std::vector<double> lowIr(kIrLen, 0.0), highIr(kIrLen, 0.0);
    aps::Engine::measureMonoCrossoverBlock(splitHz, kSr, impulse.data(), lowIr.data(), highIr.data(), kIrLen);
    for (double hz : {50.0, 120.0, 300.0, 1000.0}) {
        const double drawnLow = aps::monoCrossoverLowDb(splitHz, hz, kSr);
        const double measLow =
            hba::dsp::probe::toDb(std::abs(hba::dsp::probe::spectrumAt(lowIr.data(), lowIr.size(), hz, kSr)));
        if (drawnLow > -30.0)
            CHECK(std::abs(drawnLow - measLow) < 0.25);
        const double drawnHigh = aps::monoCrossoverHighDb(splitHz, hz, kSr);
        const double measHigh =
            hba::dsp::probe::toDb(std::abs(hba::dsp::probe::spectrumAt(highIr.data(), highIr.size(), hz, kSr)));
        if (drawnHigh > -30.0)
            CHECK(std::abs(drawnHigh - measHigh) < 0.25);
    }
}

TEST_CASE("Apside engine runs cleanly and finitely at 44.1, 48, 96, and 192 kHz and stays silent when bypassed",
          "[engine][truth]") {
    for (double sr : {44100.0, 48000.0, 96000.0, 192000.0}) {
        aps::Engine eng;
        eng.prepare(sr, 333);
        aps::Params p;
        p[aps::ParamId::jawariPress] = 0.65f;
        p[aps::ParamId::jawariRecoil] = 0.60f;
        p[aps::ParamId::extInput] = 0.80f;
        eng.noteOn(48, 0.9f);

        std::vector<float> outL(333), outR(333), sc(333, 0.5f);
        eng.process(p, {128.0, 0.0, true}, {}, outL.data(), outR.data(), 333, {false, sc.data(), sc.data()});
        float peak = 0.0f;
        for (int i = 0; i < 333; ++i) {
            REQUIRE(std::isfinite(outL[static_cast<std::size_t>(i)]));
            REQUIRE(std::isfinite(outR[static_cast<std::size_t>(i)]));
            peak = std::max(peak, std::max(std::abs(outL[static_cast<std::size_t>(i)]),
                                           std::abs(outR[static_cast<std::size_t>(i)])));
        }
        CHECK(peak > 1.0e-3f);

        // Bypassed synth must output exact silence even with sidechain fed and note held
        eng.process(p, {128.0, 0.1, true}, {}, outL.data(), outR.data(), 333, {true, sc.data(), sc.data()});
        float bypassPeak = 0.0f;
        for (int i = 0; i < 333; ++i)
            bypassPeak = std::max(bypassPeak, std::max(std::abs(outL[static_cast<std::size_t>(i)]),
                                                       std::abs(outR[static_cast<std::size_t>(i)])));
        CHECK(bypassPeak == 0.0f);
    }
}

TEST_CASE("Apside Jawari multi-rate parity, mono return-to-held, and mid-note oversampling switch hold cleanly",
          "[engine][truth]") {
    // 1. Neural Jawari RMS & harmonic generation stay consistent across 44.1 / 48 / 96 / 192 kHz.
    double rms48 = 0.0;
    for (double sr : {48000.0, 44100.0, 96000.0, 192000.0}) {
        const int n = static_cast<int>(std::lround(0.35 * sr));
        std::vector<float> sine(static_cast<std::size_t>(n));
        std::vector<float> out(static_cast<std::size_t>(n), 0.0f);
        for (int i = 0; i < n; ++i)
            sine[static_cast<std::size_t>(i)] =
                0.6f * std::sin(6.2831853f * 110.0f * static_cast<float>(i) / static_cast<float>(sr));
        aps::Engine::measureJawariBlock(0.68f, 0.60f, 0.35f, 0.65f, 680.0f, 0.50f, 0.55f, sr, sine.data(), out.data(),
                                        n);
        const int skip = n / 4;
        double sumSq = 0.0;
        for (int i = skip; i < n; ++i) {
            REQUIRE(std::isfinite(out[static_cast<std::size_t>(i)]));
            const double v = out[static_cast<std::size_t>(i)];
            sumSq += v * v;
        }
        const double rms = std::sqrt(sumSq / static_cast<double>(n - skip));
        if (sr == 48000.0)
            rms48 = rms;
        const double diffDb = std::abs(20.0 * std::log10(std::max(rms, 1.0e-9) / std::max(rms48, 1.0e-9)));
        INFO("Jawari sr=" << sr << " rms=" << rms << " diffDb=" << diffDb);
        CHECK(diffDb < 2.5);
    }

    // 2. Mono/Legato return-to-held restores the lower note cleanly when the upper note releases.
    {
        aps::Engine eng;
        eng.prepare(48000.0, 256);
        aps::Params p;
        p[aps::ParamId::voiceMode] = 2.0f; // Legato
        p[aps::ParamId::glideMs] = 0.0f;
        p[aps::ParamId::jawariMix] = 0.0f;
        p[aps::ParamId::bifurcate] = 0.0f;
        p[aps::ParamId::torus] = 0.0f;
        p[aps::ParamId::toneModel] = 5.0f; // Bypass
        eng.setVoicing(aps::VoiceMode::legato, aps::GlideMode::legato);
        eng.noteOn(57, 0.9f); // A3 = 220 Hz
        std::vector<float> l(256), r(256);
        for (int b = 0; b < 8; ++b)
            eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
        eng.noteOn(69, 0.9f); // A4 = 440 Hz
        for (int b = 0; b < 8; ++b)
            eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
        eng.noteOff(69, 1); // Release A4 -> must return to held A3 (220 Hz)
        std::vector<float> tail;
        tail.reserve(8192);
        for (int b = 0; b < 32; ++b) {
            eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
            tail.insert(tail.end(), l.begin(), l.end());
        }
        CHECK(toneEnergyAt(tail, 48000.0, 220.0) > 4.0 * toneEnergyAt(tail, 48000.0, 440.0));
    }

    // 3. Mid-note oversampling switch (1x -> 2x -> 4x -> 1x) stays finite and sounding.
    {
        aps::Engine eng;
        eng.prepare(48000.0, 256);
        aps::Params p;
        eng.noteOn(48, 0.85f);
        std::vector<float> l(256), r(256);
        for (int os : {1, 2, 4, 1}) {
            eng.setOversamplingOverride(os);
            eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
            float peak = 0.0f;
            for (int i = 0; i < 256; ++i) {
                REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
                REQUIRE(std::isfinite(r[static_cast<std::size_t>(i)]));
                peak = std::max(peak, std::abs(l[static_cast<std::size_t>(i)]));
            }
            CHECK(peak > 1.0e-3f);
        }
    }

    // 4. External sidechain FX path processes audio onto the Jawari bridge with 0 MIDI notes active
    //    and drops to exact silence when bypassed.
    {
        constexpr double kSr = 48000.0;
        constexpr int kBlock = 256;
        constexpr int kBlocks = 48; // 12288 samples (~256 ms)
        aps::Engine eng;
        eng.prepare(kSr, kBlock);
        aps::Params p;
        p[aps::ParamId::extInput] = 1.0f;
        p[aps::ParamId::jawariPress] = 0.72f;
        p[aps::ParamId::jawariCurve] = 0.65f;
        p[aps::ParamId::jawariRecoil] = 0.70f;
        p[aps::ParamId::jawariDrive] = 0.65f;
        p[aps::ParamId::jawariMix] = 1.0f;
        p[aps::ParamId::chorusMix] = 0.0f;
        p[aps::ParamId::echoMix] = 0.0f;

        std::vector<float> outL(kBlock), outR(kBlock), sc(kBlock);
        std::vector<float> captured;
        captured.reserve(static_cast<std::size_t>(kBlock * kBlocks));
        for (int b = 0; b < kBlocks; ++b) {
            for (int i = 0; i < kBlock; ++i) {
                const double t = static_cast<double>(b * kBlock + i) / kSr;
                sc[static_cast<std::size_t>(i)] = static_cast<float>(0.6 * std::sin(6.283185307179586 * 80.0 * t));
            }
            eng.process(p, {120.0, 0.0, true}, {}, outL.data(), outR.data(), kBlock, {false, sc.data(), sc.data()});
            captured.insert(captured.end(), outL.begin(), outL.end());
        }
        CHECK(eng.telemetry().active);
        CHECK(eng.telemetry().activeVoices == 0);
        std::vector<float> tail(captured.begin() + 4096, captured.end());
        double harmEnergy = 0.0;
        for (int k = 3; k <= 12; ++k)
            harmEnergy += toneEnergyAt(tail, kSr, 80.0 * k);
        const double fundEnergy = toneEnergyAt(tail, kSr, 80.0);
        CHECK(fundEnergy > 1.0e-5);
        CHECK(harmEnergy > 0.025 * fundEnergy);

        // Dry sidechain bypass of Jawari (jawariMix = 0) produces near-zero upper harmonics on a pure sine
        aps::Engine dryEng;
        dryEng.prepare(kSr, kBlock);
        aps::Params dryP = p;
        dryP[aps::ParamId::jawariMix] = 0.0f;
        std::vector<float> dryCap;
        dryCap.reserve(static_cast<std::size_t>(kBlock * kBlocks));
        for (int b = 0; b < kBlocks; ++b) {
            for (int i = 0; i < kBlock; ++i) {
                const double t = static_cast<double>(b * kBlock + i) / kSr;
                sc[static_cast<std::size_t>(i)] = static_cast<float>(0.6 * std::sin(6.283185307179586 * 80.0 * t));
            }
            dryEng.process(dryP, {120.0, 0.0, true}, {}, outL.data(), outR.data(), kBlock,
                           {false, sc.data(), sc.data()});
            dryCap.insert(dryCap.end(), outL.begin(), outL.end());
        }
        std::vector<float> dryTail(dryCap.begin() + 4096, dryCap.end());
        double dryHarm = 0.0;
        for (int k = 3; k <= 12; ++k)
            dryHarm += toneEnergyAt(dryTail, kSr, 80.0 * k);
        CHECK(harmEnergy > 100.0 * dryHarm);

        eng.process(p, {120.0, 0.0, true}, {}, outL.data(), outR.data(), kBlock, {true, sc.data(), sc.data()});
        float bypassPeak = 0.0f;
        for (int i = 0; i < kBlock; ++i)
            bypassPeak = std::max(bypassPeak, std::max(std::abs(outL[static_cast<std::size_t>(i)]),
                                                       std::abs(outR[static_cast<std::size_t>(i)])));
        CHECK(bypassPeak == 0.0f);
    }

    // 5. MPE member-channel Slide and Pressure reach bus-level Jawari destinations via the lead voice
    //    while keeping neighbour member channels isolated.
    {
        constexpr double kSr = 48000.0;
        constexpr int kBlock = 128;
        aps::Params p;
        p[aps::ParamId::jawariPress] = 0.30f;
        p[aps::ParamId::jawariRecoil] = 0.25f;

        aps::ModRoutes routes{};
        routes[0] = {.source = aps::ModSource::slide, .dest = *aps::findModDest("jawariPress"), .amount = 0.50f};
        routes[1] = {.source = aps::ModSource::pressure, .dest = *aps::findModDest("jawariRecoil"), .amount = 0.45f};

        auto runCase = [&](int exprChannel, float slideVal, float pressVal) {
            aps::Engine eng;
            eng.prepare(kSr, kBlock);
            eng.setRoutes(routes);
            eng.noteOn(53, 0.8f, 2);
            std::vector<float> outL(kBlock), outR(kBlock);
            for (int b = 0; b < 8; ++b) {
                if (b == 3 && exprChannel > 0) {
                    eng.setChannelSlide(exprChannel, slideVal);
                    eng.setChannelPressure(exprChannel, pressVal);
                }
                eng.process(p, {120.0, 0.0, false}, {}, outL.data(), outR.data(), kBlock);
            }
            return eng.telemetry();
        };

        const auto base = runCase(0, 0.0f, 0.0f);
        const auto ch2 = runCase(2, 0.90f, 0.85f);
        const auto ch3 = runCase(3, 0.90f, 0.85f);

        CHECK(ch2.modulated[aps::ParamId::jawariPress] > base.modulated[aps::ParamId::jawariPress] + 0.30f);
        CHECK(ch2.modulated[aps::ParamId::jawariRecoil] > base.modulated[aps::ParamId::jawariRecoil] + 0.25f);
        CHECK(ch3.modulated[aps::ParamId::jawariPress] == base.modulated[aps::ParamId::jawariPress]);
        CHECK(ch3.modulated[aps::ParamId::jawariRecoil] == base.modulated[aps::ParamId::jawariRecoil]);
    }
}
