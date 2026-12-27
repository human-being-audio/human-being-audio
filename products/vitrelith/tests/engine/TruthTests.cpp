// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Empirical DSP truth tests: <= 1 cent waveguide pitch C1..C6, <= 0.05 dB Formant/Filter/Modal analytical vs probe,
// ADAA2 shaper match, passivity/fuzz across sample rates, MPE, Free EG, Morph, and real-time benchmark.
#include "vt/engine.h"
#include "vt/formant_law.h"
#include "vt/preset.h"
#include "vt/resonator_law.h"

#include <hba/core/test/click.h>
#include <hba/core/test/held_laws.h>
#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <span>
#include <utility>
#include <vector>

TEST_CASE("Dispersive Waveguide fundamental pitch tracks within 1 cent across C1-C6 for all 6 models with dispersion "
          "and damping",
          "[truth]") {
    constexpr double kSr = 96000.0; // Default 2x oversampling at 48 kHz
    // C1 (32.703 Hz) through C6 (1046.502 Hz)
    constexpr std::array<int, 6> kNotes{24, 36, 48, 60, 72, 84};

    for (int m = 0; m < static_cast<int>(vt::WaveguideModel::count); ++m) {
        const auto model = static_cast<vt::WaveguideModel>(m);
        for (int midi : kNotes) {
            const double targetHz = 440.0 * std::exp2((static_cast<double>(midi) - 69.0) / 12.0);
            const double measuredHz = vt::Engine::measureWaveguideFundamentalHz(model, targetHz, kSr, 2.5, 0.45, 0.55);
            const double centsErr = 1200.0 * std::log2(measuredHz / targetHz);
            INFO("Model=" << vt::choices::wgModel[static_cast<std::size_t>(m)] << " midi=" << midi
                          << " target=" << targetHz << " meas=" << measuredHz << " centsErr=" << centsErr);
            CHECK(std::abs(centsErr) <= 1.0);
        }
    }
}

TEST_CASE("3-Band Formant Skirt Cavity matches analytical bilinear response within 0.05 dB across vowels and skirts",
          "[truth]") {
    constexpr double kSr = 48000.0;
    constexpr int kLen = 4096;
    std::vector<double> impulse(kLen, 0.0);
    std::vector<double> out(kLen, 0.0);
    impulse[0] = 0.01;

    constexpr std::array<double, 8> kTestHz{120.0, 310.0, 620.0, 1180.0, 2150.0, 3400.0, 5800.0, 11000.0};
    const vt::PostFilterSpec bypassFilt{vt::FilterModel::bypass, 8500.0, 0.0, 0.0};

    for (double vowel : {0.0, 0.33, 0.66, 1.0}) {
        for (double skirt : {0.15, 0.78}) {
            const vt::FormantSpec fs{0.85, vowel, 3.0, skirt};
            vt::Engine::measureFormantFilterBlock(fs, bypassFilt, kSr, impulse.data(), out.data(), kLen);
            for (double hz : kTestHz) {
                const auto measured =
                    hba::dsp::probe::spectrumAt(out.data(), static_cast<std::size_t>(kLen), hz, kSr) / 0.01;
                const double measDb = hba::dsp::probe::toDb(std::abs(measured));
                const double predDb = vt::formantMagnitudeDb(fs, hz, kSr);
                if (predDb < -55.0)
                    continue;
                INFO("vowel=" << vowel << " skirt=" << skirt << " hz=" << hz << " meas=" << measDb
                              << " pred=" << predDb);
                CHECK(std::abs(measDb - predDb) <= 0.05);
            }
        }
    }
}

TEST_CASE("All 8 Post-Filter topologies match analytical response within 0.05 dB across spectrum", "[truth]") {
    constexpr double kSr = 48000.0;
    constexpr int kLen = 4096;
    std::vector<double> impulse(kLen, 0.0);
    std::vector<double> out(kLen, 0.0);
    impulse[0] = 0.01;

    constexpr std::array<double, 8> kTestHz{80.0, 220.0, 550.0, 1400.0, 2800.0, 5600.0, 9600.0, 15000.0};
    const vt::FormantSpec dryForm{0.0, 0.35, 0.0, 0.5};

    for (int m = 0; m < static_cast<int>(vt::FilterModel::count); ++m) {
        const auto model = static_cast<vt::FilterModel>(m);
        const double drv = (model == vt::FilterModel::morph12) ? 0.35 : 0.0;
        const vt::PostFilterSpec pf{model, 1400.0, 0.42, drv};
        vt::Engine::measureFormantFilterBlock(dryForm, pf, kSr, impulse.data(), out.data(), kLen);

        for (double hz : kTestHz) {
            const auto measured =
                hba::dsp::probe::spectrumAt(out.data(), static_cast<std::size_t>(kLen), hz, kSr) / 0.01;
            const double measDb = hba::dsp::probe::toDb(std::abs(measured));
            const double predDb = vt::postFilterMagnitudeDb(pf, hz, kSr);
            if (predDb < -55.0)
                continue;
            INFO("Model=" << vt::choices::filtModel[static_cast<std::size_t>(m)] << " hz=" << hz << " meas=" << measDb
                          << " pred=" << predDb);
            CHECK(std::abs(measDb - predDb) <= 0.05);
        }
    }
}

TEST_CASE("16-Mode Modal Body matches analytical transfer function within 0.05 dB across all 8 materials", "[truth]") {
    constexpr double kSr = 48000.0;
    constexpr int kLen = 16384;
    std::vector<double> impulse(kLen, 0.0);
    std::vector<double> out(kLen, 0.0);
    impulse[0] = 0.01;

    constexpr std::array<double, 6> kTestHz{180.0, 440.0, 920.0, 1850.0, 3600.0, 7200.0};
    for (int mat = 0; mat < static_cast<int>(vt::BodyMaterial::count); ++mat) {
        const vt::ModalSpec ms{static_cast<vt::BodyMaterial>(mat), 0.32, 0.15, 0.18, 0.10, 0.0, 260.0, 0.28};
        const auto bank = vt::resolveModalBank(ms, kSr);
        vt::Engine::measureModalBlock(ms, kSr, impulse.data(), out.data(), kLen);

        for (double hz : kTestHz) {
            const auto measured =
                hba::dsp::probe::spectrumAt(out.data(), static_cast<std::size_t>(kLen), hz, kSr) / 0.01;
            const double measDb = hba::dsp::probe::toDb(std::abs(measured));
            const double predDb = vt::modalBankMagnitudeDb(bank, hz, kSr);
            if (predDb < -55.0)
                continue;
            INFO("Material=" << vt::choices::bodyMaterial[static_cast<std::size_t>(mat)] << " hz=" << hz
                             << " meas=" << measDb << " pred=" << predDb);
            CHECK(std::abs(measDb - predDb) <= 0.05);
        }
    }
}

TEST_CASE("ADAA2 asymmetric stage shaper matches static display transfer curve at low frequency", "[truth]") {
    constexpr int kN = 1024;
    std::vector<double> ramp(kN);
    std::vector<double> out(kN);
    for (int i = 0; i < kN; ++i)
        ramp[static_cast<std::size_t>(i)] = -1.0 + 2.0 * static_cast<double>(i) / static_cast<double>(kN - 1);

    vt::Engine::measureStageShaperBlock(0.75, ramp.data(), out.data(), kN);
    for (int i = 6; i < kN - 6; i += 16) {
        // ADAA2 has ~1 sample group delay relative to instantaneous ramp[i].
        const double xCenter = ramp[static_cast<std::size_t>(i - 1)];
        const double pred = vt::evalStageShaper(xCenter, 0.75);
        CHECK(out[static_cast<std::size_t>(i)] == Catch::Approx(pred).margin(0.004));
    }
}

TEST_CASE("ADAA2 uses the first divided difference at startup and either repeated input", "[truth][engine]") {
    // At index 3 the preceding pair is equal. At 4 the outer pair is equal.
    constexpr std::array<double, 5> input{-0.14, 0.08, 0.08, -0.34, 0.08};
    for (double drive : {0.12, 0.9}) {
        const double g = vt::stageDriveGain(drive);
        const double b = vt::stageAsymBias(drive);
        const double zero = std::tanh(g * b);
        const double slope = std::max(0.25, g * (1.0 - zero * zero));
        std::array<double, input.size()> out{};
        vt::Engine::measureStageShaperBlock(drive, input.data(), out.data(), static_cast<int>(input.size()));
        for (std::size_t i : {1u, 3u, 4u}) {
            CAPTURE(drive, i);
            const double u = g * (input[i] + b);
            const double prev = g * (input[i - 1] + b);
            const double avg = (vt::tanhAntideriv1(u) - vt::tanhAntideriv1(prev)) / (u - prev);
            const double dry = i == 1 ? 0.5 * (input[0] + input[1]) : input[i - 1];
            CHECK(out[i] == Catch::Approx(dry * (1.0 - drive) + (avg - zero) / slope * drive).margin(1.0e-12));
        }
    }
}

TEST_CASE("Engine polyphonic rendering, Coupled Resonators, VPM, Formant, and Chamber are finite and RTSan-clean",
          "[engine]") {
    vt::Engine engine;
    engine.prepare(48000.0, 256);
    vt::Params params;
    params[vt::ParamId::quality] = 1.0f; // 2x OS
    params[vt::ParamId::resRouting] = static_cast<float>(vt::ResRouting::coupled);
    params[vt::ParamId::wgCoupling] = 0.65f;
    params[vt::ParamId::formantMix] = 0.45f;
    params[vt::ParamId::roomMix] = 0.25f;
    params[vt::ParamId::tankMix] = 0.25f;
    params[vt::ParamId::tankGlide] = 12.0f;

    vt::Transport tr{128.0, 0.0, true};
    vt::Expression expr{};
    std::array<float, 256> outL{}, outR{};

    for (int n : {53, 56, 60, 67})
        engine.noteOn(n, 0.85f, 1);

    double energy = 0.0;
    double diffEnergy = 0.0;
    for (int b = 0; b < 44; ++b) {
        tr.ppq = static_cast<double>(b * 256) / 48000.0 * (128.0 / 60.0);
        if (b == 24) {
            for (int n : {53, 56, 60, 67})
                engine.noteOff(n, 1);
        }
        engine.process(params, tr, expr, outL.data(), outR.data(), 256);
        for (int i = 0; i < 256; ++i) {
            REQUIRE(std::isfinite(outL[static_cast<std::size_t>(i)]));
            REQUIRE(std::isfinite(outR[static_cast<std::size_t>(i)]));
            energy += static_cast<double>(outL[static_cast<std::size_t>(i)]) * outL[static_cast<std::size_t>(i)];
            const double d = static_cast<double>(outL[static_cast<std::size_t>(i)] - outR[static_cast<std::size_t>(i)]);
            diffEnergy += d * d;
        }
    }
    CHECK(energy > 0.5);
    CHECK(diffEnergy > 0.02);
    CHECK(engine.tailSeconds(params, vt::defaultRoutes()) > 0.4);
}

TEST_CASE("A route that lengthens the release lengthens the tail, with its source at rest", "[engine][tail]") {
    vt::Engine engine;
    engine.prepare(48000.0, 256);
    vt::Params p;
    const double plain = engine.tailSeconds(p, vt::defaultRoutes());
    const auto release = vt::Matrix::destFor(vt::ParamId::ampRelease);
    REQUIRE(release.has_value());
    vt::ModRoutes routes = vt::defaultRoutes();
    routes[0].source = vt::ModSource::mod1;
    routes[0].dest = *release;
    routes[0].amount = 0.8f;
    // The route's top end: the release moved 0.8 of its reach in octaves, as the engine plays it.
    const double rest = p[vt::ParamId::ampRelease];
    const double top = rest * std::exp2(0.8 * vt::Matrix::destInfo(*release).reach);
    INFO("resting, the tail is " << plain << " s; the route takes the release from " << rest << " to " << top << " ms");
    CHECK(engine.tailSeconds(p, routes) - plain ==
          Catch::Approx((top - rest) * 0.001 * 1.333).epsilon(1.0e-4)); // the envelope idles 1.333 releases on
    routes[0].amount = -0.8f;
    CHECK(engine.tailSeconds(p, routes) >= plain);
}

TEST_CASE("The reported tail covers the chamber tank at every size, at the pitches it holds longest",
          "[engine][tail]") {
    constexpr double kSr = 48000.0;
    vt::Params p;
    for (const auto id : {vt::ParamId::tankMix, vt::ParamId::roomMix, vt::ParamId::ampSustain, vt::ParamId::filtCutoff,
                          vt::ParamId::outputGain})
        p[id] = vt::spec(id).max;
    p[vt::ParamId::tankDamp] = p[vt::ParamId::tankGlide] = p[vt::ParamId::tankSpin] = 0.0f;
    p[vt::ParamId::ampRelease] = 10.0f;
    // A macro at rest that can open Tank Decay from halfway to the top tells the host the longest tail too.
    const auto decay = vt::Matrix::destFor(vt::ParamId::tankDecay);
    REQUIRE(decay.has_value());
    vt::ModRoutes opened{};
    opened[0].source = vt::ModSource::macro1;
    opened[0].dest = *decay;
    opened[0].amount = 1.0f;
    for (const float size : {0.0f, 0.25f, 1.0f}) {
        for (const float decays : {0.0f, 0.96f}) {
            for (const int note : {45, 57, 70}) {
                CAPTURE(size, decays, note);
                p[vt::ParamId::tankSize] = size;
                p[vt::ParamId::tankDecay] = decays;
                vt::Engine engine;
                engine.prepare(kSr, 256);
                engine.setOversamplingOverride(1);
                engine.setRoutes({});
                std::array<float, 256> l{}, r{};
                const auto loudest = [&](double seconds) {
                    float most = 0.0f;
                    for (int pos = 0; pos < static_cast<int>(seconds * kSr); pos += 256) {
                        engine.process(p, {120.0, 0.0, false}, {}, l.data(), r.data(), 256);
                        for (std::size_t i = 0; i < 256u; ++i)
                            most = std::max({most, std::abs(l[i]), std::abs(r[i])});
                    }
                    return most;
                };
                engine.noteOn(note, 1.0f, 1);
                loudest(1.5);
                const float held = loudest(0.5);
                REQUIRE(held > 0.05f);
                engine.allNotesOff();
                const double tail = engine.tailSeconds(p, {});
                loudest(tail);
                CHECK(loudest(0.25) < 1.0e-3f * held);
                if (decays > 0.0f) {
                    auto rest = p;
                    rest[vt::ParamId::tankDecay] = 0.5f;
                    CHECK(engine.tailSeconds(rest, opened) == Catch::Approx(tail));
                }
            }
        }
    }
}

TEST_CASE("Acoustic Chamber flushes stale diffusion feedback when muted and re-enabled", "[engine]") {
    vt::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);
    vt::Params p;
    p[vt::ParamId::roomMix] = 0.65f;
    p[vt::ParamId::tankMix] = 0.80f;
    p[vt::ParamId::tankDecay] = 0.88f;
    p[vt::ParamId::tankGlide] = 7.0f;
    p[vt::ParamId::ampAttack] = 1.0f;
    p[vt::ParamId::ampRelease] = 15.0f;

    eng.noteOn(60, 0.90f, 1);
    std::array<float, 256> l{}, r{};
    for (int b = 0; b < 48; ++b)
        eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);

    eng.noteOff(60, 1);
    double tailPeak = 0.0;
    for (int b = 0; b < 32; ++b) {
        eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
        if (b >= 12) {
            for (float s : l)
                tailPeak = std::max(tailPeak, static_cast<double>(std::abs(s)));
        }
    }
    REQUIRE(tailPeak > 0.015);

    // Mute Room + Tank long enough for mix ramp + O(1) scrub across full ring!
    p[vt::ParamId::roomMix] = 0.0f;
    p[vt::ParamId::tankMix] = 0.0f;
    for (int b = 0; b < 48; ++b)
        eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);

    // Re-enable with silent input -> zero stale burst!
    p[vt::ParamId::roomMix] = 0.65f;
    p[vt::ParamId::tankMix] = 0.80f;
    double burstPeak = 0.0;
    for (int b = 0; b < 16; ++b) {
        eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
        for (int i = 0; i < 256; ++i) {
            burstPeak = std::max(burstPeak, static_cast<double>(std::abs(l[static_cast<std::size_t>(i)])));
            burstPeak = std::max(burstPeak, static_cast<double>(std::abs(r[static_cast<std::size_t>(i)])));
        }
    }
    CHECK(burstPeak < 1.0e-4);
}

TEST_CASE("Free EG 4-lane gesture looper plays One-Shot, Loop, and Ping-Pong synced to host BPM", "[engine]") {
    vt::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);

    vt::FreeCurves fc = vt::defaultFreeCurves();
    fc[0].count = 2;
    fc[0].points[0] = {0.0f, -1.0f, 0.0f, hba::dsp::Segment::line};
    fc[0].points[1] = {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line};
    eng.setFreeCurves(fc);

    vt::Params p;
    p[vt::ParamId::freeEgMode] = static_cast<float>(vt::FreeEgMode::pingPong);
    p[vt::ParamId::freeEgLength] = 0.0f; // 1/2 bar = 1.0 s at 120 BPM
    p[vt::ParamId::freeEgRate] = 1.0f;
    p[vt::ParamId::motion] = 1.0f;

    vt::ModRoutes routes{};
    routes[0] = {vt::ModSource::free1, *vt::Matrix::destFor(vt::ParamId::excPos), 0.5f, {}};
    eng.setRoutes(routes);

    eng.noteOn(60, 0.85f, 1);
    std::array<float, 256> l{}, r{};

    // At t = 0.05 s -> early phase (~ -0.9)
    for (int b = 0; b < 9; ++b)
        eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
    const float earlyVal = eng.telemetry().freeEgValues[0];

    // At t = 0.95 s -> near peak (+0.9)
    for (int b = 0; b < 170; ++b)
        eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
    const float peakVal = eng.telemetry().freeEgValues[0];

    // At t = 1.90 s -> ping-pong folded back down (~ -0.8)
    for (int b = 0; b < 180; ++b)
        eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
    const float backVal = eng.telemetry().freeEgValues[0];

    CHECK(earlyVal < -0.6f);
    CHECK(peakVal > 0.6f);
    CHECK(backVal < -0.4f);
}

TEST_CASE("Polyphonic aftertouch isolates the targeted voice and MPE member bend/pressure work", "[mpe][engine]") {
    vt::Params p;
    p[vt::ParamId::wgLevel] = 0.0f;
    p[vt::ParamId::bodyLevel] = 0.0f;
    p[vt::ParamId::vpmDirect] = 0.90f;
    p[vt::ParamId::vpmIndex] = 0.65f;
    p[vt::ParamId::vpmRatio] = 0.0f;
    p[vt::ParamId::filtModel] = static_cast<float>(vt::FilterModel::warmLp24);
    p[vt::ParamId::filtCutoff] = 180.0f;
    p[vt::ParamId::filtEnvAmt] = 0.0f;
    p[vt::ParamId::filtKeyTrack] = 0.0f;
    p[vt::ParamId::formantMix] = 0.0f;
    p[vt::ParamId::roomMix] = 0.0f;
    p[vt::ParamId::tankMix] = 0.0f;
    p[vt::ParamId::limit] = 0.0f;
    p[vt::ParamId::ampAttack] = 1.0f;

    vt::ModRoutes routes{};
    routes[0] = {vt::ModSource::pressure, *vt::Matrix::destFor(vt::ParamId::filtCutoff), 0.90f, {}};

    auto toneMag = [](const std::vector<float>& sig, double hz, double sr) {
        double re = 0.0, im = 0.0;
        const double w = vt::kTwoPi * hz / sr;
        const double nMinus1 = static_cast<double>(sig.size() - 1u);
        for (std::size_t i = 0; i < sig.size(); ++i) {
            const double win = 0.5 - 0.5 * std::cos(vt::kTwoPi * static_cast<double>(i) / nMinus1);
            const double x = static_cast<double>(sig[i]) * win;
            re += x * std::cos(w * static_cast<double>(i));
            im -= x * std::sin(w * static_cast<double>(i));
        }
        return std::hypot(re, im) * (4.0 / static_cast<double>(sig.size()));
    };

    auto renderPair = [&](float pressOnHigh, bool clearAfter) {
        vt::Engine eng;
        eng.prepare(48000.0, 256);
        eng.setRoutes(routes);
        eng.setOversamplingOverride(1);
        eng.noteOn(48, 0.85f, 1); // C3 (3rd harmonic 392.44 Hz)
        eng.noteOn(72, 0.85f, 1); // C5 (3rd harmonic 1569.75 Hz)
        eng.setNotePressure(72, pressOnHigh);
        eng.setNotePressure(48, 0.0f);
        if (clearAfter)
            eng.clearNotePressures();
        std::array<float, 256> l{}, r{};
        std::vector<float> cap;
        cap.reserve(4096);
        for (int b = 0; b < 24; ++b) {
            eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
            if (b >= 8)
                cap.insert(cap.end(), l.begin(), l.end());
        }
        return std::pair{toneMag(cap, 392.44, 48000.0), toneMag(cap, 1569.75, 48000.0)};
    };

    const auto [lowBase, highBase] = renderPair(0.0f, false);
    const auto [lowPressed, highPressed] = renderPair(1.0f, false);
    const auto [lowCleared, highCleared] = renderPair(1.0f, true);

    const double lowDriftDb = std::abs(20.0 * std::log10(std::max(1.0e-7, lowPressed) / std::max(1.0e-7, lowBase)));
    const double highGainDb = 20.0 * std::log10(std::max(1.0e-7, highPressed) / std::max(1.0e-7, highBase));
    CHECK(lowDriftDb < 0.8);
    CHECK(highGainDb > 10.0);
    CHECK(highCleared < highBase * 1.2);
    CHECK(lowCleared > 0.0);
}

TEST_CASE("Sustain pedal holds Envelope Motion lanes at sustain and releases when lifted", "[engine]") {
    vt::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);

    vt::Params p;
    p[vt::ParamId::mod1On] = 1.0f;
    p[vt::ParamId::mod1Mode] = static_cast<float>(vt::ModMode::oneShot);
    p[vt::ParamId::mod1Shape] = static_cast<float>(vt::ModShape::adsr);
    p[vt::ParamId::mod1Rate] = 7.0f;
    p[vt::ParamId::mod1Sustain] = 0.5f;
    p[vt::ParamId::mod1Depth] = 1.0f;
    p[vt::ParamId::ampRelease] = 2000.0f;

    std::array<float, 256> l{}, r{};
    vt::Expression expr{};
    expr.sustain = true;
    eng.noteOn(60, 0.85f, 1);

    for (int b = 0; b < 60; ++b)
        eng.process(p, {120.0, static_cast<double>(b) * (256.0 / 24000.0), true}, expr, l.data(), r.data(), 256);

    eng.noteOff(60, 1);
    for (int b = 0; b < 60; ++b)
        eng.process(p, {120.0, 0.64 + static_cast<double>(b) * (256.0 / 24000.0), true}, expr, l.data(), r.data(), 256);
    CHECK(eng.telemetry().modPhases[0] == Catch::Approx(0.5f).margin(0.05f));

    expr.sustain = false;
    for (int b = 0; b < 80; ++b)
        eng.process(p, {120.0, 1.28 + static_cast<double>(b) * (256.0 / 24000.0), true}, expr, l.data(), r.data(), 256);
    CHECK(eng.telemetry().modPhases[0] > 0.85f);
}

TEST_CASE("Every way of letting a note go sends an Envelope Motion lane past its sustain point as a note-off does",
          "[engine][motion]") {
    constexpr int kBlock = 256;
    // The lane's phase every eighth of a second from `letGo` on, after `heldBlocks` blocks of a held note.
    const auto phases = [&](int heldBlocks, const auto& letGo) {
        vt::Engine eng;
        eng.prepare(48000.0, kBlock);
        vt::Params p;
        p[vt::ParamId::mod1On] = 1.0f;
        p[vt::ParamId::mod1Mode] = static_cast<float>(hba::dsp::LaneMode::oneShot);
        p[vt::ParamId::mod1Rate] = 6.0f; // half a bar: a second
        p[vt::ParamId::mod1Sustain] = 0.5f;
        p[vt::ParamId::ampRelease] = 4000.0f;
        std::array<float, kBlock> l{}, r{};
        vt::Transport tr{120.0, 0.0, true};
        const auto run = [&](int blocks) {
            for (int b = 0; b < blocks; ++b) {
                eng.process(p, tr, {}, l.data(), r.data(), kBlock);
                tr.ppq += 2.0 * kBlock / 48000.0;
            }
            return eng.telemetry().modPhases[0];
        };
        if (heldBlocks > 0) {
            eng.noteOn(48, 0.9f, 1);
            run(heldBlocks);
        }
        letGo(eng, p);
        std::array<float, 5> out{};
        for (auto& phase : out)
            phase = run(24);
        return out;
    };
    const auto modeChange = [](vt::VoiceMode mode) {
        return [mode](vt::Engine&, vt::Params& p) { p[vt::ParamId::voiceMode] = static_cast<float>(mode); };
    };
    const auto allNotesOff = [](vt::Engine& e, vt::Params&) { e.allNotesOff(); };
    const auto memberNotesOff = [](vt::Engine& e, vt::Params&) { e.allNotesOff(1); };
    for (const int heldBlocks : {20, 120}) { // on the way to the sustain point, and waiting at it
        CAPTURE(heldBlocks);
        const auto lifted = phases(heldBlocks, [](vt::Engine& e, vt::Params&) { e.noteOff(48, 1); });
        REQUIRE(lifted[0] > 0.6f);
        REQUIRE(lifted.back() > 0.95f);
        CHECK(phases(heldBlocks, allNotesOff) == lifted);
        CHECK(phases(heldBlocks, memberNotesOff) == lifted);
        CHECK(phases(heldBlocks, modeChange(vt::VoiceMode::mono)) == lifted);
        CHECK(phases(heldBlocks, modeChange(vt::VoiceMode::legato)) == lifted);
    }
    // With nothing played there is nothing to release.
    const auto unplayed = phases(0, [](vt::Engine&, vt::Params&) {});
    CHECK(phases(0, allNotesOff) == unplayed);
    CHECK(phases(0, memberNotesOff) == unplayed);
    CHECK(phases(0, modeChange(vt::VoiceMode::mono)) == unplayed);
}

TEST_CASE("A Touch Play chord and the keyboard each hold their own notes", "[engine][touch]") {
    using Notes = std::vector<int>;
    constexpr std::array kModes{vt::VoiceMode::poly, vt::VoiceMode::mono, vt::VoiceMode::legato};
    for (const auto mode : kModes) {
        const bool poly = mode == vt::VoiceMode::poly;
        CAPTURE(static_cast<int>(mode));
        vt::Engine eng;
        eng.prepare(48000.0, 256);
        eng.setOversamplingOverride(1);
        vt::Params p;
        p[vt::ParamId::voiceMode] = static_cast<float>(mode);
        p[vt::ParamId::ampRelease] = 20.0f;
        p[vt::ParamId::tankMix] = 0.0f;
        p[vt::ParamId::roomMix] = 0.0f;
        vt::Expression expr{};
        const auto sounding = [&] {
            std::array<float, 256> l{}, r{};
            for (int b = 0; b < 60; ++b)
                eng.process(p, {120.0, 0.0, true}, expr, l.data(), r.data(), 256);
            Notes notes;
            for (const auto& v : eng.telemetry().voices)
                if (v.active)
                    notes.push_back(v.midiNote);
            std::sort(notes.begin(), notes.end());
            return notes;
        };

        // The keyboard plays and lets go of the chord's own note.
        eng.setTouchPlayState(true, 60);
        REQUIRE(sounding() == Notes{60});
        eng.noteOn(60, 0.85f, 1);
        CHECK(sounding() == (poly ? Notes{60, 60} : Notes{60}));
        eng.noteOff(60, 1);
        CHECK(sounding() == Notes{60});

        // The chord ends over a key held at its note.
        eng.noteOn(60, 0.85f, 1);
        sounding();
        eng.setTouchPlayState(false, 60);
        CHECK(sounding() == Notes{60});
        eng.noteOff(60, 1);
        CHECK(sounding() == Notes{});

        // All Notes Off, from one member's channel and from the master's, lets go of the keyboard's notes alone.
        eng.setTouchPlayState(true, 60);
        sounding();
        eng.noteOn(64, 0.85f, 1);
        eng.noteOn(67, 0.85f, 3);
        sounding();
        eng.allNotesOff(3);
        CHECK(sounding() == (poly ? Notes{60, 64} : Notes{64}));
        eng.allNotesOff(1);
        CHECK(sounding() == Notes{60});
        eng.noteOn(64, 0.85f, 1);
        sounding();
        eng.allNotesOff();
        CHECK(sounding() == Notes{60});

        // The pedal is the keyboard's too.
        expr.sustain = true;
        eng.setTouchPlayState(false, 60);
        CHECK(sounding() == Notes{});
        expr.sustain = false;

        // A held chord plays on in whichever mode is chosen next, whole in Poly and its root alone otherwise.
        eng.setTouchPlayState(true, 60, 1);
        for (const auto next : kModes) {
            CAPTURE(static_cast<int>(next));
            p[vt::ParamId::voiceMode] = static_cast<float>(mode);
            sounding();
            p[vt::ParamId::voiceMode] = static_cast<float>(next);
            CHECK(sounding() == (next == vt::VoiceMode::poly ? Notes{60, 63, 67, 70} : Notes{60}));
        }
    }
}

TEST_CASE("Adversarial deterministic DSP fuzz across all models, routings, sample rates, prime blocks, and stealing",
          "[engine]") {
    std::uint32_t rng = 0xCA7E9A12u;
    auto nextU = [&]() noexcept -> double {
        rng = rng * 1664525u + 1013904223u;
        return static_cast<double>((rng >> 8) & 0xFFFFFFu) / 16777216.0;
    };

    constexpr std::array<double, 5> kRates{24000.0, 44100.0, 48000.0, 96000.0, 192000.0};
    constexpr std::array<int, 5> kBlocks{37, 67, 113, 197, 256};

    for (std::size_t ri = 0; ri < kRates.size(); ++ri) {
        const double sr = kRates[ri];
        const int bs = kBlocks[ri];
        vt::Engine eng;
        eng.prepare(sr, bs);
        eng.setOversamplingOverride((ri % 3u == 0u) ? 1 : ((ri % 3u == 1u) ? 2 : 4));
        std::vector<float> l(static_cast<std::size_t>(bs), 0.0f);
        std::vector<float> r(static_cast<std::size_t>(bs), 0.0f);

        for (int c = 0; c < 24; ++c) {
            vt::Params p;
            p[vt::ParamId::excModel] = static_cast<float>(c % static_cast<int>(vt::ExciterModel::count));
            p[vt::ParamId::excForce] = static_cast<float>(0.3 + 0.7 * nextU());
            p[vt::ParamId::excPos] = static_cast<float>(0.05 + 0.90 * nextU());
            p[vt::ParamId::excHardness] = static_cast<float>(nextU());
            p[vt::ParamId::excNoiseAmt] = static_cast<float>(nextU());
            p[vt::ParamId::vpmMode] = static_cast<float>(c % static_cast<int>(vt::VpmMode::count));
            p[vt::ParamId::vpmIndex] = static_cast<float>(nextU());
            p[vt::ParamId::vpmFeedback] = static_cast<float>(nextU());
            p[vt::ParamId::vpmShape] = static_cast<float>(nextU());
            p[vt::ParamId::wgModel] = static_cast<float>(c % static_cast<int>(vt::WaveguideModel::count));
            p[vt::ParamId::wgDecay] = static_cast<float>(100.0 + 12000.0 * nextU());
            p[vt::ParamId::wgDamp] = static_cast<float>(nextU());
            p[vt::ParamId::wgDispersion] = static_cast<float>(nextU());
            p[vt::ParamId::wgNonlin] = static_cast<float>(nextU());
            p[vt::ParamId::wgCoupling] = static_cast<float>(nextU() * 2.0 - 1.0);
            p[vt::ParamId::resRouting] = static_cast<float>(c % static_cast<int>(vt::ResRouting::count));
            p[vt::ParamId::bodyMaterial] = static_cast<float>(c % static_cast<int>(vt::BodyMaterial::count));
            p[vt::ParamId::bodyMorph] = static_cast<float>(nextU());
            p[vt::ParamId::bodyInharm] = static_cast<float>(nextU() * 2.0 - 1.0);
            p[vt::ParamId::morph] = static_cast<float>(nextU());
            p[vt::ParamId::formantMix] = static_cast<float>(nextU());
            p[vt::ParamId::formantVowel] = static_cast<float>(nextU());
            p[vt::ParamId::formantSkirt] = static_cast<float>(nextU());
            p[vt::ParamId::filtModel] = static_cast<float>(c % static_cast<int>(vt::FilterModel::count));
            p[vt::ParamId::filtCutoff] = static_cast<float>(20.0 * std::pow(1000.0, nextU()));
            p[vt::ParamId::filtRes] = static_cast<float>(0.5 + 0.5 * nextU());
            p[vt::ParamId::filtDrive] = static_cast<float>(nextU());
            p[vt::ParamId::roomMix] = static_cast<float>(nextU());
            p[vt::ParamId::tankMix] = static_cast<float>(nextU());
            p[vt::ParamId::tankDecay] = static_cast<float>(0.5 + 0.46 * nextU());
            p[vt::ParamId::tankGlide] = static_cast<float>(nextU() * 24.0 - 12.0);
            p[vt::ParamId::freeEgMode] = static_cast<float>(c % static_cast<int>(vt::FreeEgMode::count));
            p[vt::ParamId::limit] = 1.0f;

            // Voice-stealing storm + mid-chord live model/routing switches!
            for (int n = 0; n < 16; ++n)
                eng.noteOn(30 + ((c * 5 + n * 4) % 66), 0.92f, 1);

            for (int b = 0; b < 4; ++b) {
                p[vt::ParamId::filtDrive] = static_cast<float>(std::clamp(0.1 + 0.25 * b, 0.0, 1.0));
                if (b == 2) {
                    p[vt::ParamId::wgModel] = static_cast<float>((c + 2) % static_cast<int>(vt::WaveguideModel::count));
                    p[vt::ParamId::resRouting] = static_cast<float>((c + 1) % static_cast<int>(vt::ResRouting::count));
                    p[vt::ParamId::filtModel] = static_cast<float>((c + 3) % static_cast<int>(vt::FilterModel::count));
                }
                eng.process(p, {128.0, static_cast<double>(b) * 0.02, true}, {}, l.data(), r.data(), bs);
                for (int i = 0; i < bs; ++i) {
                    REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
                    REQUIRE(std::isfinite(r[static_cast<std::size_t>(i)]));
                    REQUIRE(std::abs(l[static_cast<std::size_t>(i)]) < 2.0f);
                    REQUIRE(std::abs(r[static_cast<std::size_t>(i)]) < 2.0f);
                }
            }
            eng.allNotesOff();
        }
    }
}

TEST_CASE("benchmark: 4-voice coupled physical chord at default 2x quality runs well faster than real time",
          "[benchmark]") {
    vt::Engine engine;
    engine.prepare(48000.0, 256);
    vt::Params params;
    params[vt::ParamId::resRouting] = static_cast<float>(vt::ResRouting::coupled);
    params[vt::ParamId::wgCoupling] = 0.5f;
    for (int n : {53, 56, 60, 67})
        engine.noteOn(n, 0.85f, 1);
    std::array<float, 256> outL{}, outR{};
    vt::Transport tr{128.0, 0.0, true};
    vt::Expression expr{};

    constexpr int kBlocks = 375; // 2.0 seconds
    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < kBlocks; ++b)
        engine.process(params, tr, expr, outL.data(), outR.data(), 256);
    const auto t1 = std::chrono::steady_clock::now();
    const double elapsed = std::chrono::duration<double>(t1 - t0).count();
    const double audioSec = static_cast<double>(kBlocks * 256) / 48000.0;
    const double xRealtime = audioSec / std::max(1.0e-6, elapsed);
    INFO("4-voice coupled chord @ 2x OS: " << xRealtime << "x real time (" << (100.0 / xRealtime) << "% of 1 core)");
    CHECK(xRealtime > 1.5);
}

TEST_CASE("ADAA2 drive sweep, 1x/2x/4x modal loudness invariance, One-Shot Free EG hold, and C6 1x pitch",
          "[truth][engine]") {
    // 1. Sweeping filtDrive rapidly with limiter OFF must never produce divided-difference spikes!
    {
        vt::Engine eng;
        eng.prepare(48000.0, 128);
        eng.setOversamplingOverride(1);
        vt::Params p;
        p[vt::ParamId::limit] = 0.0f;
        p[vt::ParamId::filtModel] = static_cast<float>(vt::FilterModel::warmLp24);
        p[vt::ParamId::filtCutoff] = 6000.0f;
        p[vt::ParamId::vpmDirect] = 0.60f;
        eng.noteOn(60, 0.90f, 1);
        std::array<float, 128> l{}, r{};
        float peak = 0.0f;
        for (int b = 0; b < 40; ++b) {
            p[vt::ParamId::filtDrive] = static_cast<float>(b) / 39.0f;
            eng.process(p, {128.0, 0.0, true}, {}, l.data(), r.data(), 128);
            for (int i = 0; i < 128; ++i) {
                REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
                peak = std::max(peak, std::abs(l[static_cast<std::size_t>(i)]));
            }
        }
        CHECK(peak < 1.5f);
    }

    // 2. Modal Body impulse loudness stays within 1.5 dB across 1x, 2x, and 4x oversampling!
    {
        auto renderBodyRmsDb = [](int osFactor) {
            vt::Engine eng;
            eng.setOversamplingOverride(osFactor);
            eng.prepare(48000.0, 256);
            vt::Params p;
            p[vt::ParamId::wgLevel] = 0.0f;
            p[vt::ParamId::vpmDirect] = 0.0f;
            p[vt::ParamId::vpmToRes] = 0.0f;
            p[vt::ParamId::bodyLevel] = 0.90f;
            p[vt::ParamId::bodyDecay] = 2400.0f;
            p[vt::ParamId::resRouting] = static_cast<float>(vt::ResRouting::parallel);
            p[vt::ParamId::formantMix] = 0.0f;
            p[vt::ParamId::filtModel] = static_cast<float>(vt::FilterModel::bypass);
            p[vt::ParamId::roomMix] = 0.0f;
            p[vt::ParamId::tankMix] = 0.0f;
            p[vt::ParamId::limit] = 0.0f;
            eng.noteOn(60, 0.90f, 1);
            std::array<float, 256> l{}, r{};
            double sumSq = 0.0;
            int total = 0;
            for (int b = 0; b < 150; ++b) {
                eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
                for (int i = 0; i < 256; ++i) {
                    const double s = l[static_cast<std::size_t>(i)];
                    sumSq += s * s;
                    ++total;
                }
            }
            return 10.0 * std::log10(std::max(1.0e-12, sumSq / static_cast<double>(total)));
        };
        const double db1 = renderBodyRmsDb(1);
        const double db2 = renderBodyRmsDb(2);
        const double db4 = renderBodyRmsDb(4);
        INFO("Modal Body RMS dB: 1x=" << db1 << " 2x=" << db2 << " 4x=" << db4);
        CHECK(std::abs(db2 - db1) < 1.5);
        CHECK(std::abs(db4 - db1) < 1.5);
    }

    // 3. Free EG One-Shot holds final breakpoint value after phase >= 1.0 instead of wrapping to points[0].y!
    {
        vt::Engine eng;
        eng.prepare(48000.0, 256);
        eng.setOversamplingOverride(1);
        vt::FreeCurves fc = vt::defaultFreeCurves();
        fc[0].count = 2;
        fc[0].points[0] = {0.0f, -0.8f, 0.0f, hba::dsp::Segment::line};
        fc[0].points[1] = {0.9f, 0.85f, 0.0f, hba::dsp::Segment::line};
        eng.setFreeCurves(fc);
        vt::Params p;
        p[vt::ParamId::freeEgMode] = static_cast<float>(vt::FreeEgMode::oneShot);
        p[vt::ParamId::freeEgLength] = 0.0f; // 1/2 Bar = 1.0 s @ 120 BPM
        p[vt::ParamId::ampSustain] = 1.0f;
        eng.noteOn(60, 0.85f, 1);
        std::array<float, 256> l{}, r{};
        for (int b = 0; b < 320; ++b) // ~1.7 seconds (past end of 1.0 s one-shot)
            eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
        CHECK(eng.telemetry().freeEgValues[0] > 0.75f);
        CHECK(eng.telemetry().freeEgPhase == Catch::Approx(1.0f).margin(0.01f));
    }

    // 4. High-note C6 (1046.5 Hz) at 48 kHz 1x OS tracks within 1 cent even with full dispersion on Open Bore & Metal
    // Tube!
    {
        const double targetHz = 440.0 * std::exp2((84.0 - 69.0) / 12.0);
        for (auto model : {vt::WaveguideModel::openBore, vt::WaveguideModel::metalTube}) {
            const double meas = vt::Engine::measureWaveguideFundamentalHz(model, targetHz, 48000.0, 2.0, 0.25, 0.90);
            const double cents = 1200.0 * std::log2(meas / targetHz);
            CHECK(std::abs(cents) <= 1.0);
        }
    }

    // 5. ADAA2 second antiderivative is smooth across |u| = 10.0 at max drive (zero seam glitch!).
    {
        double maxJump = 0.0;
        double prev = 0.0;
        const vt::FormantSpec fm{0.0, 0.3, 0.0, 0.5};
        const vt::PostFilterSpec fl{vt::FilterModel::warmLp24, 18000.0, 0.0, 1.0};
        std::vector<double> in(2048, 0.0), out(2048, 0.0);
        for (std::size_t i = 0; i < in.size(); ++i)
            in[i] = 1.6 * std::sin(vt::kTwoPi * 110.0 * static_cast<double>(i) / 96000.0);
        vt::Engine::measureFormantFilterBlock(fm, fl, 96000.0, in.data(), out.data(), static_cast<int>(in.size()));
        for (std::size_t i = 64; i < out.size(); ++i) {
            if (i > 64)
                maxJump = std::max(maxJump, std::abs(out[i] - prev));
            prev = out[i];
        }
        CHECK(maxJump < 0.06);
    }

    // 6. Live Poly -> Mono and Mono <-> Legato transitions never leave stuck voices!
    {
        vt::Engine eng;
        eng.prepare(48000.0, 256);
        eng.setOversamplingOverride(1);
        vt::Params p;
        p[vt::ParamId::ampRelease] = 20.0f;
        p[vt::ParamId::tankMix] = 0.0f;
        p[vt::ParamId::roomMix] = 0.0f;
        std::array<float, 256> l{}, r{};

        eng.noteOn(60, 0.85f, 1);
        eng.noteOn(64, 0.85f, 1);
        eng.noteOn(67, 0.85f, 1);
        eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
        CHECK(eng.telemetry().activeVoices == 3);

        p[vt::ParamId::voiceMode] = static_cast<float>(vt::VoiceMode::mono);
        eng.setVoicing(vt::VoiceMode::mono, vt::GlideMode::legato);
        for (int b = 0; b < 30; ++b)
            eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
        CHECK(eng.telemetry().activeVoices == 0);

        eng.noteOn(53, 0.85f, 1);
        eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
        CHECK(eng.telemetry().activeVoices == 1);
        p[vt::ParamId::voiceMode] = static_cast<float>(vt::VoiceMode::legato);
        eng.setVoicing(vt::VoiceMode::legato, vt::GlideMode::legato);
        eng.noteOff(53, 1);
        for (int b = 0; b < 30; ++b)
            eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
        CHECK(eng.telemetry().activeVoices == 0);
    }
}

TEST_CASE("MPE rubbing and contact position play a picked string after its attack, without a matrix route",
          "[mpe][engine]") {
    auto play = [](int channel, bool slide) {
        vt::Engine e;
        e.prepare(48000.0, 128);
        vt::Params p;
        p[vt::ParamId::excModel] = static_cast<float>(vt::ExciterModel::pick);
        p[vt::ParamId::ampSustain] = 1.0f;
        p[vt::ParamId::roomMix] = 0.0f;
        p[vt::ParamId::tankMix] = 0.0f;
        e.noteOn(52, 0.82f, 2);
        std::array<float, 128> l{}, r{};
        for (int i = 0; i < 94; ++i) {
            if (i == 50) {
                if (slide)
                    e.setChannelSlide(channel, 0.8f);
                else
                    e.setChannelPressure(channel, 0.9f);
            }
            e.process(p, {128.0, 0.0, true}, {}, l.data(), r.data(), 128);
        }
        return l;
    };
    const auto rest = play(3, false);
    CHECK(rest == play(3, true));
    for (bool slide : {true, false}) {
        CAPTURE(slide);
        const auto touched = play(2, slide);
        double change = 0;
        for (std::size_t j = 0; j < rest.size(); ++j)
            change += std::abs(touched[j] - rest[j]);
        CHECK(change > 0.001);
    }
}

TEST_CASE("The output spectrum's bars stand at the frequencies they measure", "[engine][truth][spectrum]") {
    CHECK(vt::spectrumBandHz(0.0) == Catch::Approx(24.0));
    CHECK(vt::spectrumBandHz(vt::kTelemetrySpecBins - 1.0) == Catch::Approx(18000.0));
    // One sine: the VPM oscillator past the resonators, unmodulated and unfolded.
    vt::Params p;
    for (const auto id : {vt::ParamId::excLevel, vt::ParamId::vpmToRes, vt::ParamId::vpmIndex, vt::ParamId::vpmFeedback,
                          vt::ParamId::vpmShape, vt::ParamId::subLevel, vt::ParamId::wgLevel, vt::ParamId::bodyLevel,
                          vt::ParamId::formantMix, vt::ParamId::filtDrive, vt::ParamId::roomMix, vt::ParamId::tankMix})
        p[id] = 0.0f;
    p[vt::ParamId::filtModel] = static_cast<float>(vt::FilterModel::bypass);
    p[vt::ParamId::vpmDirect] = 1.0f;
    p[vt::ParamId::unisonVoices] = 0.0f;
    // From an octave above the analyser's 256-frame resolution up.
    for (const int note : {72, 79, 86, 93, 100, 108}) {
        vt::Engine engine;
        engine.prepare(48000.0, 256);
        engine.setRoutes(vt::ModRoutes{});
        engine.noteOn(note, 0.8f);
        std::array<float, 256> l{}, r{};
        for (int b = 0; b < 150; ++b)
            engine.process(p, {120.0, 0.0, false}, {}, l.data(), r.data(), 256);
        const auto shown = engine.telemetry();
        const auto top = std::distance(shown.spectrum.begin(), std::ranges::max_element(shown.spectrum));
        const double hz = 440.0 * std::exp2((note - 69) / 12.0);
        INFO("MIDI " << note << ", " << hz << " Hz, is highest in band " << top);
        CHECK(vt::spectrumBandHz(static_cast<double>(top) - 0.6) < hz);
        CHECK(vt::spectrumBandHz(static_cast<double>(top) + 0.6) > hz);
    }
}

namespace {

// Only what the exciter puts into the modal body, or only the sub, straight to the output.
vt::Params oneSource(vt::ParamId level) {
    vt::Params p;
    for (const auto id : {vt::ParamId::excLevel, vt::ParamId::vpmToRes, vt::ParamId::vpmDirect, vt::ParamId::subLevel,
                          vt::ParamId::wgLevel, vt::ParamId::formantMix, vt::ParamId::filtDrive, vt::ParamId::roomMix,
                          vt::ParamId::tankMix})
        p[id] = 0.0f;
    p[vt::ParamId::filtModel] = static_cast<float>(vt::FilterModel::bypass);
    p[vt::ParamId::resRouting] = static_cast<float>(vt::ResRouting::parallel);
    p[vt::ParamId::unisonVoices] = 0.0f;
    p[vt::ParamId::ampSustain] = 1.0f;
    p[level] = 0.8f;
    return p;
}

} // namespace

TEST_CASE("Each exciter's noise keeps its level and colour at every session rate and Quality",
          "[engine][truth][noise]") {
    const auto levelDb = [](vt::ExciterModel model, float noiseHz, double rate, int oversampling) {
        vt::Params p = oneSource(vt::ParamId::excLevel);
        p[vt::ParamId::excModel] = static_cast<float>(model);
        p[vt::ParamId::excNoiseAmt] = 0.8f;
        p[vt::ParamId::excNoiseFreq] = noiseHz;
        p[vt::ParamId::excNoiseSkirt] = 0.6f;
        p[vt::ParamId::excNoiseKeyTrk] = 0.0f;
        p[vt::ParamId::excHardness] = 0.7f;
        p[vt::ParamId::bodyDecay] = vt::spec(vt::ParamId::bodyDecay).min;
        vt::Engine engine;
        engine.prepare(rate, 1024);
        engine.setOversamplingOverride(oversampling);
        engine.setRoutes(vt::ModRoutes{});
        const int note = static_cast<int>(rate / 8.0);
        std::vector<float> l(static_cast<std::size_t>(note)), r(l.size());
        double power = 0.0;
        constexpr int kNotes = 16;
        for (int k = 0; k < kNotes; ++k) {
            const int key = 41 + 5 * k % 24;
            engine.noteOn(key, 0.8f);
            for (int at = 0; at < note; at += 1000)
                engine.process(p, {120.0, 0.0, false}, {}, l.data() + at, r.data() + at, std::min(1000, note - at));
            engine.noteOff(key);
            for (std::size_t i = 0; i < l.size(); ++i)
                power += static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i];
        }
        return 10.0 * std::log10(power / (kNotes * note));
    };
    for (const auto model :
         {vt::ExciterModel::pick, vt::ExciterModel::bow, vt::ExciterModel::breath, vt::ExciterModel::scrape}) {
        for (const float noiseHz : {700.0f, 5000.0f}) {
            const double here = levelDb(model, noiseHz, 48000.0, 1);
            for (const auto& [rate, oversampling] : {std::pair{48000.0, 4}, std::pair{192000.0, 1}}) {
                const double there = levelDb(model, noiseHz, rate, oversampling);
                CAPTURE(vt::choices::excModel[static_cast<std::size_t>(model)], noiseHz, rate, oversampling, here,
                        there);
                CHECK(std::abs(there - here) < 1.0);
            }
        }
    }
}

TEST_CASE("A voice carried on by a note of another velocity eases to it, and a fresh note starts at its own",
          "[engine][velocity]") {
    const auto play = [](vt::ParamId source, vt::VoiceMode mode, float first, float second, int gapFrames) {
        vt::Params p = oneSource(source);
        p[vt::ParamId::voiceMode] = static_cast<float>(mode);
        p[vt::ParamId::excModel] = static_cast<float>(vt::ExciterModel::bow);
        p[vt::ParamId::excNoiseAmt] = 0.0f;
        p[vt::ParamId::ampRelease] = 20.0f;
        vt::Engine engine;
        engine.prepare(48000.0, 256);
        engine.setVoicing(mode, vt::GlideMode::legato);
        engine.setRoutes(vt::ModRoutes{});
        const auto run = [&](int frames) {
            std::vector<float> l(static_cast<std::size_t>(frames)), r(l.size());
            for (int at = 0; at < frames; at += 256)
                engine.process(p, {120.0, 0.0, false}, {}, l.data() + at, r.data() + at, std::min(256, frames - at));
            return l;
        };
        engine.noteOn(48, first);
        float before = run(12000).back();
        if (gapFrames > 0) {
            engine.noteOff(48);
            before = run(gapFrames).back();
        }
        engine.noteOn(50, second);
        std::vector<float> after = run(480);
        after.insert(after.begin(), before);
        return after;
    };
    const auto largestStep = [](const std::vector<float>& x) {
        double most = 0.0;
        for (std::size_t i = 1; i < x.size(); ++i)
            most = std::max(most, std::abs(static_cast<double>(x[i]) - static_cast<double>(x[i - 1])));
        return most;
    };
    for (const float velocity : {0.2f, 0.6f}) {
        CAPTURE(velocity);
        const auto mode = vt::VoiceMode::legato;
        CHECK(largestStep(play(vt::ParamId::subLevel, mode, 1.0f, velocity, 0)) <
              1.5 * largestStep(play(vt::ParamId::subLevel, mode, 1.0f, 1.0f, 0)));
    }
    // Once the last note has died away, nothing of its velocity is in the next.
    for (const auto mode : {vt::VoiceMode::legato, vt::VoiceMode::mono}) {
        CAPTURE(static_cast<int>(mode));
        const auto loud = play(vt::ParamId::subLevel, mode, 1.0f, 0.3f, 24000);
        const auto same = play(vt::ParamId::subLevel, mode, 0.3f, 0.3f, 24000);
        double apart = 0.0;
        for (std::size_t i = 0; i < loud.size(); ++i)
            apart = std::max(apart, std::abs(static_cast<double>(loud[i]) - static_cast<double>(same[i])));
        CHECK(apart < 1.0e-6);
    }
}

TEST_CASE("A note struck again on a sounding voice is struck at its own velocity", "[engine][velocity]") {
    const auto strikeDb = [](vt::ExciterModel model, float first) {
        vt::Params p = oneSource(vt::ParamId::excLevel);
        p[vt::ParamId::voiceMode] = static_cast<float>(vt::VoiceMode::mono);
        p[vt::ParamId::excModel] = static_cast<float>(model);
        p[vt::ParamId::excNoiseAmt] = 0.0f;
        p[vt::ParamId::velToAmp] = 0.0f;
        p[vt::ParamId::velToExc] = 1.0f;
        p[vt::ParamId::bodyDecay] = vt::spec(vt::ParamId::bodyDecay).min;
        vt::Engine engine;
        engine.prepare(48000.0, 256);
        engine.setVoicing(vt::VoiceMode::mono, vt::GlideMode::legato);
        engine.setRoutes(vt::ModRoutes{});
        std::vector<float> l(24000), r(l.size());
        const auto run = [&](int frames) {
            double power = 0.0;
            engine.process(p, {120.0, 0.0, false}, {}, l.data(), r.data(), frames);
            for (std::size_t i = 0; i < static_cast<std::size_t>(frames); ++i)
                power += static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i];
            return 10.0 * std::log10(power);
        };
        engine.noteOn(48, first);
        run(24000);
        engine.noteOn(50, 0.3f);
        return run(4800);
    };
    for (const auto model : {vt::ExciterModel::mallet, vt::ExciterModel::click}) {
        const double afterLoud = strikeDb(model, 1.0f), afterSoft = strikeDb(model, 0.3f);
        CAPTURE(vt::choices::excModel[static_cast<std::size_t>(model)], afterLoud, afterSoft);
        CHECK(std::abs(afterLoud - afterSoft) < 0.2);
    }
}

TEST_CASE("A ring that a new strike takes the place of fades out without a click", "[engine][click]") {
    constexpr double kRate = 48000.0;
    // The first strikes ring on; the new one plays nothing itself, so whatever is heard is the old ring's end.
    const auto takeDb = [](vt::ParamId resonator, vt::VoiceMode mode, float attackMs, int held, int struck,
                           vt::GlideMode glide = vt::GlideMode::legato) {
        vt::Params p = oneSource(vt::ParamId::excLevel);
        p[vt::ParamId::voiceMode] = static_cast<float>(mode);
        p[vt::ParamId::glideMode] = static_cast<float>(glide);
        p[vt::ParamId::glideMs] = 200.0f;
        p[vt::ParamId::excModel] = static_cast<float>(vt::ExciterModel::mallet);
        p[vt::ParamId::excHardness] = 0.0f;
        p[vt::ParamId::excNoiseAmt] = 0.0f;
        p[vt::ParamId::wgDamp] = 0.8f;
        p[vt::ParamId::bodyTilt] = -1.0f;
        p[vt::ParamId::wgLevel] = p[vt::ParamId::bodyLevel] = 0.0f;
        p[resonator] = 1.0f;
        p[vt::ParamId::limit] = 0.0f;
        p[vt::ParamId::ampAttack] = attackMs;
        p[vt::ParamId::ampRelease] = 4000.0f;
        vt::Engine engine;
        engine.prepare(kRate, 256);
        engine.setVoicing(mode, glide);
        engine.setRoutes(vt::ModRoutes{});
        std::vector<float> l, r;
        const auto run = [&](int frames) {
            const auto at = l.size();
            l.resize(at + static_cast<std::size_t>(frames));
            r.resize(l.size());
            engine.process(p, {120.0, 0.0, false}, {}, l.data() + at, r.data() + at, frames);
        };
        for (int k = 0; k < held; ++k) {
            engine.noteOn(36 + k, 0.9f);
            run(480);
        }
        run(9600);
        p[vt::ParamId::excLevel] = 0.0f;
        run(2400);
        for (int k = 0; k < held; ++k)
            engine.noteOff(36 + k);
        run(2400);
        const auto from = l.size();
        const double before = hba::core::test::peakAboveDb(std::span(l).last(2400), kRate);
        engine.noteOn(struck, 0.9f);
        run(2400);
        return std::pair{before, hba::core::test::peakAboveDb(std::span(l).subspan(from - 200), kRate)};
    };
    for (const auto resonator : {vt::ParamId::wgLevel, vt::ParamId::bodyLevel})
        for (const float attackMs : {0.5f, 2.0f, 80.0f}) {
            CAPTURE(vt::spec(resonator).name, attackMs);
            const auto [ring, again] = takeDb(resonator, vt::VoiceMode::poly, attackMs, 1, 36);
            CHECK(again < std::max(ring + 3.0, -80.0));
            const auto [mono, monoAgain] = takeDb(resonator, vt::VoiceMode::mono, attackMs, 1, 36);
            CHECK(monoAgain < std::max(mono + 3.0, -80.0));
            const auto [chord, stolen] = takeDb(resonator, vt::VoiceMode::poly, attackMs, vt::kMaxVoices, 60);
            CHECK(stolen < std::max(chord + 3.0, -80.0));
            const auto [gliding, taken] =
                takeDb(resonator, vt::VoiceMode::poly, attackMs, vt::kMaxVoices, 60, vt::GlideMode::always);
            CHECK(taken < std::max(gliding + 3.0, -80.0));
        }
}

TEST_CASE(
    "With Always, a Poly note glides from the last one played, on a stolen voice too, and Mono and Legato carry on",
    "[engine][glide]") {
    // Keys falling from C6, 10 ms apart under a 500 ms glide, so whatever sounds is still far above the last of them.
    const auto play = [](vt::VoiceMode mode, int held) {
        vt::Params p;
        p[vt::ParamId::voiceMode] = static_cast<float>(mode);
        p[vt::ParamId::glideMode] = static_cast<float>(vt::GlideMode::always);
        p[vt::ParamId::glideMs] = 500.0f;
        p[vt::ParamId::ampAttack] = 1.0f;
        p[vt::ParamId::ampSustain] = 1.0f;
        vt::Engine engine;
        engine.prepare(48000.0, 480);
        engine.setVoicing(mode, vt::GlideMode::always);
        std::array<float, 480> l{}, r{};
        const auto pitchAfter = [&](int samples) {
            engine.process(p, {}, {}, l.data(), r.data(), samples);
            return 60.0 + 48.0 * engine.telemetry().source[static_cast<std::size_t>(vt::ModSource::key)];
        };
        double sounding = 0.0;
        for (int k = 0; k < held; ++k) {
            engine.noteOn(84 - 3 * k, 0.8f);
            sounding = pitchAfter(480);
        }
        engine.noteOn(73, 0.8f);
        const double start = pitchAfter(1);
        REQUIRE(engine.telemetry().activeVoices == (mode == vt::VoiceMode::poly ? vt::kMaxVoices : 1));
        return std::pair{sounding, start};
    };
    for (const int held : {vt::kMaxVoices - 1, vt::kMaxVoices}) {
        const double last = 84.0 - 3.0 * (held - 1);
        CAPTURE(held, last);
        CHECK(play(vt::VoiceMode::poly, held).second == Catch::Approx(last).margin(0.05));
        for (const auto mode : {vt::VoiceMode::mono, vt::VoiceMode::legato}) {
            const auto [sounding, start] = play(mode, held);
            CAPTURE(static_cast<int>(mode), sounding);
            REQUIRE(sounding > last + 12.0);
            CHECK(start == Catch::Approx(sounding).margin(0.1));
        }
    }
}

TEST_CASE("A held tone keeps its level when its key is struck again", "[engine][click]") {
    vt::Params p = oneSource(vt::ParamId::vpmDirect);
    p[vt::ParamId::vpmIndex] = p[vt::ParamId::vpmFeedback] = p[vt::ParamId::vpmShape] = 0.0f;
    p[vt::ParamId::ampAttack] = 300.0f;
    vt::Engine engine;
    engine.prepare(48000.0, 480);
    engine.setRoutes(vt::ModRoutes{});
    std::array<float, 480> l{}, r{};
    const auto blockDb = [&] {
        engine.process(p, {120.0, 0.0, false}, {}, l.data(), r.data(), 480);
        double power = 0.0;
        for (const float x : l)
            power += static_cast<double>(x) * x;
        return 10.0 * std::log10(power);
    };
    engine.noteOn(69, 0.8f);
    double before = 0.0;
    for (int b = 0; b < 100; ++b)
        before = blockDb();
    engine.noteOn(69, 0.8f);
    for (int b = 0; b < 6; ++b) {
        CAPTURE(b);
        CHECK(std::abs(blockDb() - before) < 0.5);
    }
}

TEST_CASE("A synced lane runs on while the song is stopped, at any block size", "[engine][motion]") {
    vt::Params p = oneSource(vt::ParamId::subLevel);
    p[vt::ParamId::mod1On] = 1.0f;
    p[vt::ParamId::mod1Mode] = static_cast<float>(hba::dsp::LaneMode::sync);
    vt::ModRoutes routes{};
    routes[0] = {vt::ModSource::mod1, *vt::Matrix::destFor(vt::ParamId::subLevel), -0.6f, {}};
    // The song plays from between two of the lane's cycles and, with `stops`, halts a beat on: the host then reports
    // the place it stopped at.
    const auto take = [&](int block, bool stops) {
        constexpr int kBeat = 24576, kHeard = 24576; // samples: a block of each size starts there
        constexpr double kPerSample = 1.0 / kBeat;
        vt::Engine engine;
        engine.prepare(48000.0, block);
        engine.setRoutes(routes);
        engine.noteOn(48, 0.8f);
        std::vector<float> l(kBeat + kHeard), r(l.size());
        for (int n = 0; n < kBeat + kHeard; n += block) {
            const bool playing = !stops || n < kBeat;
            const vt::Transport song{60.0 * 48000.0 * kPerSample, 1.1 + (playing ? n : kBeat) * kPerSample, playing};
            engine.process(p, song, {}, l.data() + n, r.data() + n, block);
        }
        return std::vector(l.begin() + kBeat, l.end());
    };
    for (const int block : {64, 512, 2048}) {
        CAPTURE(block);
        const auto rolling = take(block, false);
        const auto stopped = take(block, true);
        double loudest = 0.0, apart = 0.0;
        for (std::size_t i = 0; i < rolling.size(); ++i) {
            loudest = std::max(loudest, std::abs(static_cast<double>(rolling[i])));
            apart = std::max(apart, std::abs(static_cast<double>(rolling[i]) - stopped[i]));
        }
        REQUIRE(loudest > 0.05);
        CHECK(apart < 1.0e-4);
    }
}

TEST_CASE("Holding a law's last answer changes no bit of the sound", "[engine][held-laws]") {
    hba::core::test::checkHoldingChangesNothing(
        vt::kParams, vt::fromNormalized, 8, {{"filtEnvAmt", 0.0f}, {"glideMs", 0.0f}}, {45, 52, 52, 48, 57, 40, 40});
}
