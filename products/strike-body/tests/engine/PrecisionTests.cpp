// SPDX-License-Identifier: AGPL-3.0-or-later
// What the controls say is what the engine does: times are times, and level and tone do not change with the
// host's rate or the Quality factor.
#include "sb/engine.h"

#include <hba/dsp/biquad.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

// A patch with nothing after the layers but the output: no drive, room, scoop, disperser or limiter.
sb::Params bare(sb::LayerSolo solo) {
    auto p = sb::Params::defaults();
    for (const auto id : {sb::ParamId::drive, sb::ParamId::roomAmt, sb::ParamId::scoopAmt, sb::ParamId::disperserAmt,
                          sb::ParamId::limiter, sb::ParamId::humanize, sb::ParamId::subMono})
        p.set(id, 0.0f);
    p.set(sb::ParamId::outputDb, -6.0f);
    p.set(sb::ParamId::layerSolo, static_cast<float>(solo));
    return p;
}

std::vector<double> renderMono(const sb::Params& p, double fs, double seconds, int quality = 2) {
    sb::Engine eng;
    eng.prepare(fs, 256, quality);
    const int lat = eng.latencySamples();
    const int total = static_cast<int>(std::lround(seconds * fs)) + lat;
    std::vector<float> l(256), r(256);
    std::vector<double> out;
    eng.process(p, nullptr, nullptr, 0);
    eng.trigger(sb::Articulation::main, 1.0f, 1.0f);
    for (int pos = 0; pos < total; pos += 256) {
        const int n = std::min(256, total - pos);
        eng.process(p, l.data(), r.data(), n);
        for (int i = 0; i < n; ++i)
            out.push_back(0.5 * (static_cast<double>(l[static_cast<std::size_t>(i)]) + r[static_cast<std::size_t>(i)]));
    }
    out.erase(out.begin(), out.begin() + lat);
    return out;
}

// The audible band only: two 2-pole low-passes at 16 kHz.
std::vector<double> audible(std::vector<double> x, double fs) {
    const auto c = hba::dsp::BiquadCoefs::lowpass(16000.0, 0.7071, fs);
    hba::dsp::BiquadState a, b;
    for (auto& v : x)
        v = b.process(c, a.process(c, v));
    return x;
}

double rmsDb(const std::vector<double>& x, double fs, double from, double to) {
    const auto a = static_cast<std::size_t>(from * fs), b = std::min(x.size(), static_cast<std::size_t>(to * fs));
    double sum = 0.0;
    for (std::size_t i = a; i < b; ++i)
        sum += x[i] * x[i];
    return 10.0 * std::log10(sum / static_cast<double>(b - a) + 1e-30);
}

double peakDb(const std::vector<double>& x, double fs, double from, double to) {
    double peak = 0.0;
    for (auto i = static_cast<std::size_t>(from * fs); i < std::min(x.size(), static_cast<std::size_t>(to * fs)); ++i)
        peak = std::max(peak, std::abs(x[i]));
    return 20.0 * std::log10(peak + 1e-30);
}

// The spectral centroid of a stretch, by a direct DFT at 64 bins up to 16 kHz.
double centroidHz(const std::vector<double>& x, double fs, double from, double to) {
    const auto a = static_cast<std::size_t>(from * fs), b = std::min(x.size(), static_cast<std::size_t>(to * fs));
    double num = 0.0, den = 0.0;
    for (int k = 1; k <= 64; ++k) {
        const double hz = 250.0 * k;
        double re = 0.0, im = 0.0;
        for (std::size_t i = a; i < b; ++i) {
            const double w = hba::dsp::kTwoPi * hz * static_cast<double>(i) / fs;
            re += x[i] * std::cos(w);
            im += x[i] * std::sin(w);
        }
        const double power = re * re + im * im;
        num += hz * power;
        den += power;
    }
    return num / den;
}

} // namespace

TEST_CASE("Body Decay is the body's time to fall 60 dB", "[engine][precision]") {
    for (float decayMs : {300.0f, 1200.0f}) {
        auto p = bare(sb::LayerSolo::body);
        p.set(sb::ParamId::bodyWave, 0.0f); // a pure sine
        p.set(sb::ParamId::pitchDrop, 0.0f);
        p.set(sb::ParamId::bodyFm, 0.0f);
        p.set(sb::ParamId::bodyDecay, decayMs);
        const double fs = 48000.0, t = decayMs * 0.001;
        const auto x = renderMono(p, fs, t + 0.05);
        // Peaks one period wide, 10 ms in and the decay later.
        const double drop = peakDb(x, fs, t + 0.010, t + 0.016) - peakDb(x, fs, 0.010, 0.016);
        CAPTURE(decayMs);
        CHECK(drop == Catch::Approx(-60.0).margin(0.5));
    }
}

TEST_CASE("Wire Decay is the wire's time to fall 60 dB", "[engine][precision]") {
    auto p = bare(sb::LayerSolo::wire);
    p.set(sb::ParamId::wireBuzz, 0.0f);
    p.set(sb::ParamId::clickAmt, 0.0f);
    p.set(sb::ParamId::wireDecay, 600.0f);
    const double fs = 48000.0;
    const auto x = renderMono(p, fs, 0.95);
    // After the duck has recovered: 0.2 s, and 0.6 s later.
    const double drop = rmsDb(x, fs, 0.79, 0.81) - rmsDb(x, fs, 0.19, 0.21);
    CHECK(drop == Catch::Approx(-60.0).margin(1.5));
}

TEST_CASE("Each layer's level and tone are the same at every host rate", "[engine][precision]") {
    struct Layer {
        sb::LayerSolo solo;
        double toleranceDb;
    };
    for (const auto layer :
         {Layer{sb::LayerSolo::body, 0.1}, Layer{sb::LayerSolo::shell, 0.5}, Layer{sb::LayerSolo::wire, 0.75}}) {
        auto p = bare(layer.solo);
        p.set(sb::ParamId::humanize, 0.0f);
        const auto ref = audible(renderMono(p, 48000.0, 0.3), 48000.0);
        const double refDb = rmsDb(ref, 48000.0, 0.0, 0.3);
        const double refCentroid = centroidHz(ref, 48000.0, 0.0, 0.05);
        for (double fs : {44100.0, 96000.0, 192000.0}) {
            const auto x = audible(renderMono(p, fs, 0.3), fs);
            CAPTURE(static_cast<int>(layer.solo), fs);
            CHECK(rmsDb(x, fs, 0.0, 0.3) == Catch::Approx(refDb).margin(layer.toleranceDb));
            CHECK(centroidHz(x, fs, 0.0, 0.05) == Catch::Approx(refCentroid).epsilon(0.05));
        }
    }
}

TEST_CASE("The Quality factor changes neither the level nor the tone below 8 kHz", "[engine][precision]") {
    auto p = sb::Params::defaults();
    p.set(sb::ParamId::drive, 0.7f);
    p.set(sb::ParamId::humanize, 0.0f);
    p.set(sb::ParamId::limiter, 0.0f); // the limiter's own work follows the peaks, not the factor
    p.set(sb::ParamId::outputDb, -12.0f);
    const auto ref = renderMono(p, 48000.0, 0.3, 2);
    // A band's energy in the hit's first 50 ms: every bin of that window's DFT (20 Hz apart) from lo up to hi.
    const auto band = [](const std::vector<double>& x, double lo, double hi) {
        double total = 0.0;
        for (double hz = lo; hz < hi; hz += 20.0) {
            double re = 0.0, im = 0.0;
            for (std::size_t i = 0; i < 2400; ++i) {
                const double w = hba::dsp::kTwoPi * hz * static_cast<double>(i) / 48000.0;
                re += x[i] * std::cos(w);
                im += x[i] * std::sin(w);
            }
            total += re * re + im * im;
        }
        return 10.0 * std::log10(total);
    };
    for (int q : {4, 8}) {
        const auto x = renderMono(p, 48000.0, 0.3, q);
        CAPTURE(q);
        CHECK(rmsDb(x, 48000.0, 0.0, 0.3) == Catch::Approx(rmsDb(ref, 48000.0, 0.0, 0.3)).margin(0.1));
        // 2x folds a little of the driven body's sweep back below 2 kHz, so this band is 0.2..0.4 dB louder there
        // than at 4x or 8x (the most for the snappiest Drop Curve).
        CHECK(band(x, 250.0, 2000.0) == Catch::Approx(band(ref, 250.0, 2000.0)).margin(0.5));
        CHECK(band(x, 2000.0, 8000.0) == Catch::Approx(band(ref, 2000.0, 8000.0)).margin(0.3));
        // Above 8 kHz the shaped signal is up to ~1.2 dB brighter than at 2x: ADAA2's averaging is a gentle
        // low-pass at the rate it runs (96 kHz at 2x), and 2x folds more back.
        CHECK(band(x, 8000.0, 16000.0) == Catch::Approx(band(ref, 8000.0, 16000.0)).margin(1.3));
    }
    // The factor named is the factor run, at any rate.
    for (double fs : {44100.0, 96000.0, 192000.0})
        for (int q : sb::kQualityFactors) {
            sb::Engine eng;
            eng.prepare(fs, 64, q);
            CHECK(eng.oversamplingFactor() == q);
        }
}
