// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "so/engine.h"
#include "so/preset.h"
#include "so/spectrum.h"

#include <hba/core/test/sweep.h>
#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <memory>
#include <utility>
#include <vector>

namespace {
using namespace so;
using P = ParamId;

Params clearTone() {
    Params p;
    for (const auto id : {P::detune, P::prism, P::stretch, P::breath, P::width, P::chorusMix, P::echoMix, P::fltEnvAmt,
                          P::phaserRate, P::ripple, P::odd, P::quality, P::limit, P::importMix})
        p[id] = 0.f;
    p[P::ampSustain] = 1.f;
    p[P::ampAttack] = 1.f;
    p[P::subLevel] = .6f;
    p[P::shape] = 0.f;
    p[P::tilt] = 1.f;
    return p;
}

TEST_CASE("All 512 physical lines hold pitch to .05 cents and the stage mask to .02 dB", "[truth]") {
    // A0 spans exactly 20 bins. Two consecutive records give sub-bin detuning from phase drift.
    constexpr int n = 32768;
    constexpr double sr = 45056.;
    constexpr double hz = 27.5;
    auto p = clearTone();
    p[P::cutoff] = 9600.f;
    p[P::resonance] = .6f;
    p[P::highpass] = 80.f;
    p[P::formantMix] = .5f;
    p[P::phaserMix] = .78f;
    Engine e;
    e.prepare(sr, n);
    e.noteOn(21, 1.f);
    std::vector<float> re(n), im(n), right(n);
    e.process(p, {}, {}, re.data(), right.data(), n);
    auto fft = std::make_unique<hba::dsp::RealFft<n>>();
    fft->prepare(n);
    std::array<std::complex<double>, 512> previous{};
    const auto predicted = partialFrame(p, hz, sr);
    double worstCents = 0., worstDb = 0.;
    for (int take = 0; take < 2; ++take) {
        e.process(p, {}, {}, re.data(), right.data(), n);
        std::fill(im.begin(), im.end(), 0.f);
        fft->transformComplex(re.data(), im.data(), false);
        const double scale = std::hypot(re[20], im[20]) / p[P::subLevel];
        REQUIRE(scale > 100.);
        for (std::size_t i = 0; i < previous.size(); ++i) {
            const auto bin = 20 * (i + 1);
            const std::complex<double> z{re[bin], im[bin]};
            const double predictedHz = hz * static_cast<double>(i + 1);
            CAPTURE(i);
            REQUIRE(std::abs(z) > .01);
            if (take == 1) {
                const double errorHz = std::arg(z / previous[i]) * (sr / n) / hba::dsp::kTwoPi;
                const double cents = 1200. * std::log2((predictedHz + errorHz) / predictedHz);
                const double db = hba::dsp::probe::toDb(std::abs(z) / (scale * predicted.harmonics[i]));
                worstCents = std::max(worstCents, std::abs(cents));
                worstDb = std::max(worstDb, std::abs(db));
                CHECK(std::abs(cents) < .05);
                CHECK(std::abs(db) < .02);
            }
            previous[i] = z;
        }
    }
    CAPTURE(worstCents, worstDb);
    CHECK(worstDb < .02);
}

TEST_CASE("Pressure, bend and release stay with their own MPE finger", "[engine]") {
    Engine e;
    e.prepare(48000., 128);
    auto p = clearTone();
    p[P::ampRelease] = 10.f;
    ModRoutes routes{};
    routes[0] = {ModSource::pressure, *Matrix::destFor(P::prism), .7f, {}};
    e.setRoutes(routes);
    std::array<float, 128> l{}, r{};
    const auto play = [&] { e.process(p, {}, {}, l.data(), r.data(), 128); };
    e.noteOn(57, .8f, 2);
    e.noteOn(57, .8f, 3);
    e.setChannelPressure(3, .8f);
    e.setChannelPitchBend(3, 12.f);
    play();
    CHECK(e.telemetry().activeVoices == 2);
    CHECK(e.telemetry().modulated[P::prism] > .1f);
    CHECK(e.telemetry().fundamentalHz == Catch::Approx(440.f));
    e.noteOff(57, 3);
    for (int i = 0; i < 8; ++i)
        play();
    REQUIRE(e.telemetry().activeVoices == 1);
    CHECK(e.telemetry().fundamentalHz == Catch::Approx(220.f));
    CHECK(e.telemetry().modulated[P::prism] == 0.f);
}

TEST_CASE(
    "With Always, a Poly note glides from the last one played, on a stolen voice too, and Mono and Legato carry on",
    "[engine][glide]") {
    // Keys falling from C6, 10 ms apart under a 500 ms glide, so whatever sounds is still far above the last of them.
    const auto play = [](VoiceMode mode, int held) {
        Params p;
        p[ParamId::voiceMode] = static_cast<float>(mode);
        p[ParamId::glideMode] = static_cast<float>(GlideMode::always);
        p[ParamId::glideMs] = 500.0f;
        p[ParamId::ampAttack] = 1.0f;
        p[ParamId::ampSustain] = 1.0f;
        Engine engine;
        engine.prepare(48000.0, 480);
        engine.setVoicing(mode, GlideMode::always);
        std::array<float, 480> l{}, r{};
        const auto pitchAfter = [&](int samples) {
            engine.process(p, {}, {}, l.data(), r.data(), samples);
            return 60.0 + 48.0 * engine.telemetry().source[static_cast<std::size_t>(ModSource::key)];
        };
        double sounding = 0.0;
        for (int k = 0; k < held; ++k) {
            engine.noteOn(84 - 3 * k, 0.8f);
            sounding = pitchAfter(480);
        }
        engine.noteOn(73, 0.8f);
        const double start = pitchAfter(1);
        REQUIRE(engine.telemetry().activeVoices == (mode == VoiceMode::poly ? kMaxVoices : 1));
        return std::pair{sounding, start};
    };
    for (const int held : {kMaxVoices - 1, kMaxVoices}) {
        const double last = 84.0 - 3.0 * (held - 1);
        CAPTURE(held, last);
        CHECK(play(VoiceMode::poly, held).second == Catch::Approx(last).margin(0.05));
        for (const auto mode : {VoiceMode::mono, VoiceMode::legato}) {
            const auto [sounding, start] = play(mode, held);
            CAPTURE(static_cast<int>(mode), sounding);
            REQUIRE(sounding > last + 12.0);
            CHECK(start == Catch::Approx(sounding).margin(0.1));
        }
    }
}

TEST_CASE("Host slices cannot retime automated spectra or consume extra breath noise", "[engine]") {
    auto render = [](int block) {
        Engine e;
        e.prepare(48000., block);
        ModRoutes routes{};
        routes[0] = {ModSource::macro1, *Matrix::destFor(P::advection), .6f, {}};
        routes[1] = {ModSource::mod1, *Matrix::destFor(P::prism), .09f, {}};
        e.setRoutes(routes);
        Params p;
        p[P::breath] = .68f;
        p[P::orbit] = .38f;
        std::vector<float> l(4096), r(4096);
        e.noteOn(52, .85f);
        int pos = 0;
        for (int event : {151, 480, 1463, 2257, 4096}) {
            p[P::macro1] = static_cast<float>(event % 13) / 12.f;
            while (pos < event) {
                const int n = std::min(block, event - pos);
                e.process(p, {}, {}, l.data() + pos, r.data() + pos, n);
                pos += n;
            }
            if (event == 480)
                e.noteOn(67, .9f);
            if (event == 1463)
                e.noteOff(52);
        }
        l.insert(l.end(), r.begin(), r.end());
        return l;
    };
    const auto reference = render(256);
    for (int block : {1, 13, 129}) {
        const auto audio = render(block);
        double error = 0.;
        for (std::size_t i = 0; i < audio.size(); ++i)
            error = std::max(error, std::abs(double(audio[i]) - reference[i]));
        CAPTURE(block);
        CHECK(error < 1.e-5);
    }
}

TEST_CASE("Off-grid A sharp and all 511 overtones stay within .05 cents", "[truth]") {
    constexpr int n = 32768;
    constexpr double sr = 48000.;
    const double root = 440. * std::exp2((22. - 69.) / 12.);
    Params p = clearTone();
    p[P::cutoff] = 20000.f;
    p[P::phaserMix] = 0.f;
    p[P::formantMix] = 0.f;
    Engine e;
    e.prepare(sr, n);
    e.noteOn(22, 1.f);
    std::vector<float> re(n), im(n), r(n);
    e.process(p, {}, {}, re.data(), r.data(), n);
    auto fft = std::make_unique<hba::dsp::RealFft<n>>();
    fft->prepare(n);
    std::array<std::complex<double>, 512> previous{};
    double worstCents = 0.;
    for (int take = 0; take < 2; ++take) {
        e.process(p, {}, {}, re.data(), r.data(), n);
        for (std::size_t i = 0; i < re.size(); ++i) {
            re[i] *= static_cast<float>(.5 - .5 * std::cos(double(i) * hba::dsp::kTwoPi / n));
            im[i] = 0.f;
        }
        fft->transformComplex(re.data(), im.data(), false);
        for (std::size_t i = 0; i < previous.size(); ++i) {
            const auto cycles = root * static_cast<double>(i + 1) * n / sr;
            const auto bin = static_cast<std::size_t>(std::lround(cycles));
            const std::complex<double> z{re[bin], im[bin]};
            REQUIRE(std::abs(z) > 1.);
            if (take == 1) {
                const auto drift = std::remainder(std::arg(z / previous[i]) / hba::dsp::kTwoPi - cycles, 1.);
                const auto cents = 1200. * std::log2(1. + drift / cycles);
                worstCents = std::max(worstCents, std::abs(cents));
            }
            previous[i] = z;
        }
    }
    CHECK(worstCents < .05);
}

TEST_CASE("The host tail covers the release and every repeat above -90 dBFS", "[engine]") {
    constexpr int sr = 8000, n = 256;
    auto p = clearTone();
    p[P::chorusMix] = .55f;
    p[P::chorusDepth] = 1.f;
    p[P::subLevel] = 0.f;
    p[P::ampRelease] = 10000.f;
    p[P::echoMix] = 1.f;
    p[P::echoDamp] = 0.f;
    p[P::echoFeedback] = .9f;
    p[P::outputGain] = 12.f;
    p[P::echoSync] = 0.f;
    p[P::echoTime] = 1200.f;
    for (const float diffusion : {0.f, 1.f}) {
        p[P::echoDiffusion] = diffusion;
        Engine e;
        e.prepare(sr, n);
        e.noteOn(36, 1.f);
        std::array<float, n> l{}, r{};
        e.process(p, {}, {}, l.data(), r.data(), n);
        e.noteOff(36);
        const auto tail = e.tailSeconds(p, defaultRoutes());
        REQUIRE(tail < 240.);
        double last = 0.;
        constexpr float threshold = 3.16227766e-5f;
        for (int pos = 0; pos < sr * (tail + 4.); pos += n) {
            e.process(p, {}, {}, l.data(), r.data(), n);
            for (std::size_t i = 0; i < l.size(); ++i)
                if (std::max(std::abs(l[i]), std::abs(r[i])) > threshold)
                    last = (pos + static_cast<int>(i) + 1.) / sr;
        }
        CAPTURE(diffusion, tail, last);
        CHECK(last > 10.);
        CHECK(last <= tail);
    }
}

TEST_CASE("The anchor stays mono and phase locked through automation, noise and both effect sends", "[truth]") {
    const auto silent = std::make_unique<SpectralImage>();
    for (int quality : {0, 1, 2}) {
        const auto render = [&](bool mute) {
            Engine e;
            e.prepare(48000., 256);
            e.setImage(silent.get());
            auto p = clearTone();
            p[P::importMix] = 1.f;
            p[P::quality] = static_cast<float>(quality);
            if (mute) {
                for (const auto id : {P::breath, P::prism, P::advection, P::width, P::chorusMix, P::echoMix})
                    p[id] = 1.f;
                p[P::subLevel] = 0.f;
            }
            e.noteOn(45, 1.f);
            std::array<float, 256> l{}, r{};
            for (int i = 0; i < 30; ++i) {
                if (i == 10)
                    p[P::subLevel] = .6f;
                e.process(p, {}, {}, l.data(), r.data(), 256);
            }
            REQUIRE(l == r);
            REQUIRE(*std::max_element(l.begin(), l.end()) > .1f);
            return l;
        };
        const auto reference = render(false);
        const auto automated = render(true);
        double error = 0.;
        for (std::size_t i = 0; i < reference.size(); ++i)
            error = std::max(error, std::abs(double(automated[i]) - reference[i]));
        CAPTURE(quality);
        CHECK(error < 1.e-6);
    }
}

TEST_CASE("Imported columns move at audio-clock speed and edit the same harmonics as the stage", "[truth]") {
    auto image = std::make_unique<SpectralImage>();
    image->amplitudes.front()[2] = 1.f;
    image->amplitudes.back()[5] = 1.f;
    auto p = clearTone();
    p[P::importMix] = 1.f;
    p[P::advection] = 0.f;
    p[P::viscosity] = 0.f;
    p[P::scanDepth] = 1.f;
    p[P::scanRate] = 1.f;
    Engine e;
    e.prepare(48000., 128);
    e.setImage(image.get());
    e.noteOn(60, 1.f);
    std::vector<float> l(12000), r(12000);
    e.process(p, {}, {}, l.data(), r.data(), 32);
    CHECK(e.telemetry().harmonics[2] > .1f);
    CHECK(e.telemetry().harmonics[5] == 0.f);
    e.process(p, {}, {}, l.data(), r.data(), 12000);
    CHECK(e.telemetry().scanPosition == Catch::Approx(1.f));
    CHECK(e.telemetry().harmonics[2] == 0.f);
    CHECK(e.telemetry().harmonics[5] > .1f);

    // The same key can reuse a voice that is still releasing.
    e.noteOff(60);
    e.process(p, {}, {}, l.data(), r.data(), 32);
    e.noteOn(60, 1.f);
    e.process(p, {}, {}, l.data(), r.data(), 32);
    CHECK(e.telemetry().scanPosition == 0.f);
    CHECK(e.telemetry().harmonics[2] > .1f);
}

TEST_CASE("A front travels upwards while viscosity fills the gaps without touching H1", "[truth]") {
    for (float viscosity : {0.f, .45f, 1.f}) {
        PartialValues pulse{};
        pulse[0] = .7f;
        pulse[10] = 1.f;
        spectral::advect(pulse, pulse.size(), 1.f, viscosity);
        double mass = 0., moment = 0.;
        CHECK(pulse[0] == .7f);
        for (std::size_t i = 1; i < pulse.size(); ++i) {
            REQUIRE(pulse[i] >= 0.f);
            REQUIRE(pulse[i] <= 1.f);
            mass += pulse[i];
            moment += pulse[i] * static_cast<double>(i);
        }
        CHECK(mass == Catch::Approx(1.).margin(1.e-6));
        CHECK(moment > 10.5);
        CHECK((pulse[9] > 0.f) == (viscosity > 0.f));
    }
}

TEST_CASE("Fast fully diffused feedback decays without driving the limiter indefinitely", "[engine]") {
    constexpr int n = 256;
    Engine e;
    e.prepare(48000., n);
    Params p;
    p[P::echoMix] = 1.f;
    p[P::echoDamp] = 0.f;
    p[P::echoSync] = 0.f;
    p[P::echoTime] = 40.f;
    p[P::echoFeedback] = .9f;
    p[P::echoDiffusion] = 1.f;
    p[P::subLevel] = 0.f;
    p[P::ampRelease] = 40.f;
    p[P::outputGain] = 12.f;
    e.noteOn(36, 1.f);
    std::array<float, n> l{}, r{};
    e.process(p, {}, {}, l.data(), r.data(), n);
    CHECK(e.telemetry().peakL > .01f);
    e.noteOff(36);
    float late = 0.f;
    for (int pos = 0; pos < 5 * 48000; pos += n) {
        e.process(p, {}, {}, l.data(), r.data(), n);
        if (pos > 4 * 48000)
            late = std::max(late, std::max(e.telemetry().peakL, e.telemetry().peakR));
    }
    CHECK(late < 3.16227766e-5f);
}

TEST_CASE("Sliced expression keeps per-member values until the next control tick", "[engine]") {
    Engine e;
    e.prepare(48000., 64);
    e.setChannelPressure(3, .8f);
    e.noteOn(57, .9f, 3);
    std::array<float, 64> l{}, r{};
    for (int i = 0; i < 4; ++i) {
        e.process({}, {}, {}, l.data(), r.data(), 9);
        CHECK(e.telemetry().source[static_cast<std::size_t>(ModSource::pressure)] == .8f);
    }
}

TEST_CASE("Twelve moving voices through the wet chain stay finite and within budget", "[benchmark]") {
    constexpr int size = 128, blocks = 150;
    for (const int first : hba::core::test::sweep({48, 21})) {
        Engine e;
        e.prepare(48000., size);
        Params p;
        p[P::quality] = 0.f;
        p[P::breath] = .43f;
        p[P::advection] = .6f;
        p[P::phaserMix] = .7f;
        p[P::formantMix] = .58f;
        p[P::orbit] = .23f;
        for (int k = 0; k < 12; ++k)
            e.noteOn(first + k, .8f, k + 2);
        std::array<float, size> l{}, r{};
        const auto begin = std::chrono::steady_clock::now();
        float peak = 0.f;
        for (int i = 0; i < blocks; ++i) {
            p[P::prism] = static_cast<float>(i) * (.5f / blocks);
            e.process(p, {}, {}, l.data(), r.data(), size);
            peak = std::max(peak, std::max(e.telemetry().peakL, e.telemetry().peakR));
        }
        const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        const auto cost = seconds * 48000. / (size * blocks);
        CAPTURE(first, cost);
        CHECK(e.telemetry().activeVoices == 12);
        CHECK(peak > .1f);
        CHECK(peak < 1.f);
        if (first == 48 && !hba::core::test::sweepsSampled())
            CHECK(cost < 1.);
    }
}

TEST_CASE("Changing quality during a short callback discards the previous sub-sample buffer", "[engine]") {
    Params p;
    Engine e;
    e.prepare(48000., 64);
    e.noteOn(45, .85f);
    std::array<float, 64> l{}, r{};
    for (int os : {1, 4, 2, 4, 1}) {
        e.setOversamplingOverride(os);
        e.process(p, {}, {}, l.data(), r.data(), 11);
        CHECK(e.telemetry().oversampling == os);
        e.process(p, {}, {}, l.data(), r.data(), 64);
        CHECK(e.telemetry().peakL > 0.f);
        for (std::size_t j = 0; j < l.size(); ++j) {
            REQUIRE(std::isfinite(l[j]));
            REQUIRE(std::isfinite(r[j]));
        }
    }
}

TEST_CASE("Flow compares the same note, scan position, filter envelope and notch phase", "[truth]") {
    auto p = clearTone();
    p[P::importMix] = .8f;
    p[P::scanDepth] = 1.f;
    p[P::cutoff] = 980.f;
    p[P::fltEnvAmt] = .55f;
    p[P::phaserMix] = .86f;
    p[P::advection] = .9f;
    p[P::viscosity] = .4f;
    auto image = std::make_unique<SpectralImage>();
    for (std::size_t i = 0; i < image->amplitudes.size(); ++i)
        image->amplitudes[i][11] = static_cast<float>(i) / 128.f;
    const auto played = partialFrame(p, 166.f, 48000.f, image.get(), .37f, .45f, .63f);
    const auto input = beforeFlow(p, played, 48000.f, image.get());
    p[P::advection] = p[P::viscosity] = 0.f;
    const auto expected = partialFrame(p, 166.f, 48000.f, image.get(), .37f, .45f, .63f);
    CHECK(input.harmonics != played.harmonics);
    CHECK(input.harmonics == expected.harmonics);
}
} // namespace
