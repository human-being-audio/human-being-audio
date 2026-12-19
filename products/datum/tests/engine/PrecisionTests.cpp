// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// DSP that does what its controls say (the precision review's classes): Quality runs the factor it names,
// the latency reported is the latency played, levels and times hold at every host rate, decays are times to
// -60 dB, velocity acts only through the routes the matrix shows, and the meter falls the same at any block
// size or rate.
#include "body_shaper.h"
#include "dt/kick.h"
#include "helpers.h"

#include <hba/dsp/svf.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

using namespace dt;
using namespace dt::test;
using Catch::Approx;

namespace {
constexpr std::array<double, 6> kRates{44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0};

// The impact layer's noise alone.
Setup noiseOnly(double fs) {
    Setup s;
    s.fs = fs;
    s.patch.routes = {};
    auto& p = s.params;
    p[ParamId::subLevel] = 0.0f;
    p[ParamId::bodyLevel] = 0.0f;
    p[ParamId::clickLevel] = 1.0f;
    p[ParamId::fmDepth] = 0.0f;
    p[ParamId::beaterType] = static_cast<float>(BeaterType::dirac);
    p[ParamId::beaterHard] = 1.0f;
    p[ParamId::beaterTone] = 250.0f;
    p[ParamId::noiseLevel] = 1.0f;
    p[ParamId::noiseMode] = static_cast<float>(NoiseMode::bp);
    p[ParamId::noiseHz] = 3000.0f;
    p[ParamId::noiseQ] = 0.6f;
    p[ParamId::noiseDecayMs] = 100.0f;
    p[ParamId::airWidth] = 0.0f;
    p[ParamId::disperseAmt] = 0.0f;
    p[ParamId::limitOn] = 0.0f;
    p[ParamId::outputDb] = -6.0f;
    p[ParamId::humanize] = 1.0f; // a new noise seed per hit
    return s;
}

// Mean energy of the noise in `frames` windows of `windowSec` from each of `hits` hits.
std::vector<double> noiseEnergy(double fs, int hits, double windowSec, int frames, double dirac = 0.0) {
    Setup s = noiseOnly(fs);
    const int spacing = static_cast<int>(0.2 * fs);
    std::vector<Hit> list;
    for (int h = 0; h < hits; ++h)
        list.push_back({h * spacing, 0, 1.0f});
    Engine eng;
    const auto out = render(s, list, hits * spacing, &eng);
    const auto latency = static_cast<std::size_t>(eng.latencySamples());
    const auto window = static_cast<std::size_t>(windowSec * fs);
    // The audible band: a 4th-order Butterworth low-pass at 16 kHz.
    std::vector<float> band(out.left.size());
    {
        hba::dsp::SvfState a, b;
        const auto ca = hba::dsp::SvfCoefs::make(16000.0, 0.5412, fs);
        const auto cb = hba::dsp::SvfCoefs::make(16000.0, 1.3066, fs);
        for (std::size_t i = 0; i < band.size(); ++i)
            band[i] = static_cast<float>(b.lowpass(cb, a.lowpass(ca, static_cast<double>(out.left[i]))));
    }
    std::vector<double> energy(static_cast<std::size_t>(frames), 0.0);
    for (int h = 0; h < hits; ++h)
        for (int f = 0; f < frames; ++f) {
            const std::size_t from = static_cast<std::size_t>(h * spacing) + latency +
                                     static_cast<std::size_t>(dirac * fs) + static_cast<std::size_t>(f) * window;
            double e = 0.0;
            for (std::size_t i = from; i < from + window; ++i)
                e += static_cast<double>(band[i]) * static_cast<double>(band[i]);
            energy[static_cast<std::size_t>(f)] += e / static_cast<double>(window) / hits;
        }
    return energy;
}
} // namespace

TEST_CASE("Quality runs the factor it names at every host rate", "[engine][precision]") {
    for (const double fs : kRates) {
        for (std::size_t q = 0; q < kQualityFactors.size(); ++q) {
            Engine eng;
            eng.prepare(fs, 256, kQualityFactors[q]);
            CHECK(eng.oversamplingFactor() == kQualityFactors[q]);
            CHECK(choices::quality[q] == std::to_string(kQualityFactors[q]) + "\xc3\x97");
        }
    }
}

TEST_CASE("The latency reported is the latency played, within half a sample", "[engine][precision]") {
    for (const int factor : {4, 8, 16}) {
        engine_detail::BodyShaper sh;
        sh.prepare(factor, 48000.0);
        // DC group delay of the dry path (sub and impact) and the body path (drive 0 and drive 0.5).
        const auto groupDelay = [](auto&& process) {
            double moment = 0.0, sum = 0.0;
            for (int n = 0; n < 4096; ++n) {
                const double y = process(n == 0 ? 1.0e-3 : 0.0);
                moment += n * y;
                sum += y;
            }
            return moment / sum;
        };
        const double dry = groupDelay([&](double x) { return engine_detail::BodyShaper::passThrough(sh.dryL, x); });
        const double body0 = groupDelay([&](double x) { return sh.shape(x, 0.0, 0.0, 0); });
        const double body1 = groupDelay([&](double x) { return sh.shape(x, 0.0, 0.5, 0); });
        CAPTURE(factor, dry, body0, body1, sh.latencySamples());
        CHECK(dry == Approx(sh.os.latencyExact()).margin(0.01));
        CHECK(body0 == Approx(dry).margin(1.0e-6));
        // The shaper's ADAA2 adds one oversampled sample to the driven body.
        CHECK(body1 - dry == Approx(1.0 / factor).margin(0.01));
        CHECK(std::abs(dry - sh.latencySamples()) < 0.5);
    }
    // The ceiling itself adds none: it is memoryless (a static soft clip, no look-ahead).
    for (double x = -2.0; x <= 2.0; x += 0.25) {
        double l = x, r = x;
        hba::dsp::softClipLinked(l, r, 0.85, 1.0);
        CHECK(l == Approx(hba::dsp::softClip(x, 0.85, 1.0)).margin(1.0e-12));
    }
}

TEST_CASE("The noise holds its level at every host rate", "[engine][precision]") {
    const auto reference = noiseEnergy(48000.0, 24, 0.02, 2, 0.003);
    for (const double fs : kRates) {
        const auto e = noiseEnergy(fs, 24, 0.02, 2, 0.003);
        CAPTURE(fs);
        CHECK(10.0 * std::log10(e[0] / reference[0]) == Approx(0.0).margin(0.5));
    }
}

TEST_CASE("Decay times are times to -60 dB", "[engine][precision]") {
    // The noise falls 60 dB over its decay time (100 ms): 27 dB between 2.5 and 47.5 ms, and stops at 100 ms.
    const auto e = noiseEnergy(48000.0, 32, 0.005, 24);
    CHECK(10.0 * std::log10(e[9] / e[0]) == Approx(-60.0 * 45.0 / 100.0).margin(1.5));
    CHECK(10.0 * std::log10(e[19] / e[0]) == Approx(-60.0 * 95.0 / 100.0).margin(2.0));
    // ...and is gone after it (what is left is the 16 kHz measuring filter's ring).
    CHECK(e[21] < 1.0e-9 * e[0]);
}

TEST_CASE("A kick plays the same at every host rate", "[engine][precision]") {
    // Membrane with a deep cavity (its feedback delay is half a period of 45 Hz: 2133 samples at 192 kHz).
    std::vector<double> reference;
    for (const double fs : {48000.0, 96000.0, 192000.0}) {
        Setup s;
        s.fs = fs;
        s.patch.routes = {};
        s.params[ParamId::coreTopology] = static_cast<float>(CoreTopology::membrane);
        s.params[ParamId::cavityQ] = 0.8f;
        s.params[ParamId::cavityHz] = 45.0f;
        s.params[ParamId::clickAmt] = 0.0f;
        s.params[ParamId::limitOn] = 0.0f;
        s.params[ParamId::outputDb] = -6.0f;
        const auto out = render(s, {{0, 0, 1.0f}}, static_cast<int>(0.12 * fs));
        std::vector<double> frames;
        const auto window = static_cast<std::size_t>(0.005 * fs);
        for (std::size_t from = 0; from + window <= out.left.size(); from += window)
            frames.push_back(toDb(rmsOf(out.left, from, from + window)));
        if (reference.empty()) {
            reference = frames;
            continue;
        }
        for (std::size_t f = 1; f < std::min(frames.size(), reference.size()); ++f) {
            CAPTURE(fs, f);
            CHECK(frames[f] == Approx(reference[f]).margin(0.3));
        }
    }
}

TEST_CASE("Sub-Link finds a low root at every host rate", "[engine][precision]") {
    for (const double fs : kRates) {
        Engine eng;
        eng.prepare(fs, 512, 4);
        std::vector<float> l(512), r(512), sc(512);
        double ph = 0.0;
        for (int b = 0; b < static_cast<int>(0.4 * fs / 512.0); ++b) {
            for (auto& x : sc) {
                x = static_cast<float>(0.5 * std::sin(ph));
                ph += 2.0 * kick::kPi * 38.0 / fs;
            }
            eng.process(Params::defaults(), {172.0, 0.0, false}, l.data(), r.data(), 512, sc.data(), sc.data());
        }
        CAPTURE(fs);
        CHECK(eng.telemetry().scRootHz == Approx(38.0f).margin(1.5f));
    }
}

TEST_CASE("Velocity moves only the level unless a route says otherwise", "[engine][precision]") {
    // No routes, a linear chain: a half-velocity hit is the full one at half the level, sample for sample.
    Setup s;
    s.patch.routes = {};
    s.params[ParamId::coreTopology] = static_cast<float>(CoreTopology::sine);
    s.params[ParamId::drive] = 0.0f;
    s.params[ParamId::limitOn] = 0.0f;
    s.params[ParamId::outputDb] = -12.0f;
    s.params[ParamId::noiseLevel] = 0.0f;
    s.params[ParamId::cavityQ] = 0.0f;
    // Tension's Berger glide raises the pitch with the level (the drum's own nonlinearity): off here.
    s.params[ParamId::tension] = 0.0f;
    const auto full = render(s, {{0, 0, 1.0f}}, 7200);
    const auto half = render(s, {{0, 0, 0.5f}}, 7200);
    double err = 0.0;
    for (std::size_t i = 0; i < full.left.size(); ++i)
        err = std::max(err, std::abs(static_cast<double>(half.left[i]) - 0.5 * static_cast<double>(full.left[i])));
    CHECK(err < 1.0e-6 * peakOf(full.left));
}

TEST_CASE("The meter falls at its stated rate whatever the block size or host rate", "[engine][precision]") {
    std::vector<double> held;
    for (const double fs : {48000.0, 96000.0}) {
        for (const int block : {32, 512}) {
            Setup s;
            s.fs = fs;
            s.block = block;
            Engine eng;
            const int hitEnd = static_cast<int>(0.2 * fs);
            render(s, {{0, 0, 1.0f}}, hitEnd + static_cast<int>(0.5 * fs), &eng);
            const auto& t = eng.telemetry();
            held.push_back(toDb(t.peakL));
            CHECK_FALSE(t.sounding);
        }
    }
    for (const double h : held)
        CHECK(h == Approx(held[0]).margin(0.2));
}
