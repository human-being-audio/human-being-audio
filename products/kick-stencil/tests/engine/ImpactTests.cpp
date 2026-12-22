// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The impact's edges: a hit shorter than its noise or FM decay closes them without a step, and a click sample
// recorded at a higher rate than the host's plays without folding its top octave back into the audible band.
#include "dt/engine.h"
#include "dt/hit_render.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstddef>
#include <functional>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;

// The impact alone: no sub, no body, nothing after the bus to smear the end (no disperser, no rotation).
dt::Params impactOnly() {
    dt::Params p = dt::Params::defaults();
    p[dt::ParamId::subLevel] = 0.0f;
    p[dt::ParamId::bodyLevel] = 0.0f;
    p[dt::ParamId::drive] = 0.0f;
    p[dt::ParamId::shaperType] = static_cast<float>(dt::ShaperType::tube);
    p[dt::ParamId::disperseAmt] = 0.0f;
    p[dt::ParamId::phaseRotate] = 0.0f;
    p[dt::ParamId::zeroCross] = 0.0f;
    return p;
}

// One hit through the engine at `fs`, latency removed. `hitSeconds` reports its length as played.
std::vector<float> renderHit(const dt::Params& p, double fs, double seconds, const dt::ClickSample* click = nullptr,
                             double* hitSeconds = nullptr) {
    dt::Engine eng;
    eng.prepare(fs, 256, 4);
    eng.setPatch(dt::Patch{});
    if (click != nullptr)
        eng.publishClickSample(*click);
    eng.triggerSlot(0, dt::kFullVelocity);
    const int latency = eng.latencySamples();
    const int frames = static_cast<int>(seconds * fs) + latency;
    std::vector<float> l(static_cast<std::size_t>(frames) + 256), r(l.size());
    for (int pos = 0; pos < frames; pos += 256) {
        eng.process(p, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, 256);
        if (pos == 0 && hitSeconds != nullptr)
            *hitSeconds = static_cast<double>(eng.telemetry().hit.lengthMs) * 0.001;
    }
    l.erase(l.begin(), l.begin() + latency);
    l.resize(static_cast<std::size_t>(frames - latency));
    return l;
}

// The amplitude of the `hz` component of x[from, to), Hann-windowed.
double toneAmplitude(const std::vector<float>& x, double fs, double hz, std::size_t from, std::size_t to) {
    std::complex<double> acc{};
    double wsum = 0.0;
    const double n = static_cast<double>(to - from);
    for (std::size_t i = from; i < to; ++i) {
        const double k = static_cast<double>(i - from);
        const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * k / n);
        acc += static_cast<double>(x[i]) * w * std::polar(1.0, -2.0 * kPi * hz * static_cast<double>(i) / fs);
        wsum += w;
    }
    return 2.0 * std::abs(acc) / wsum;
}

// A click recorded at `rate`: a steady tone at `hz`, cut and faded as a loaded click is.
dt::ClickSample toneClick(double rate, double hz, float level) {
    dt::ClickSample c;
    c.sampleRate = rate;
    c.mono.resize(static_cast<std::size_t>(rate * dt::ClickSample::kPlayableSeconds));
    for (std::size_t i = 0; i < c.mono.size(); ++i)
        c.mono[i] = level * static_cast<float>(std::sin(2.0 * kPi * hz * static_cast<double>(i) / rate));
    c.trimToPlayable();
    return c;
}

} // namespace

TEST_CASE("A hit shorter than its noise and FM decays closes them without a step", "[engine][impact]") {
    constexpr double fs = 48000.0;
    dt::Params p = impactOnly();
    p[dt::ParamId::lengthMs] = 45.0f;
    p[dt::ParamId::tight] = 1.0f; // the shortest hit: 38 ms
    p[dt::ParamId::noiseLevel] = 0.8f;
    p[dt::ParamId::noiseDecayMs] = 1000.0f;
    p[dt::ParamId::fmDepth] = 0.6f;
    p[dt::ParamId::fmDecayMs] = 500.0f;
    double hitSeconds = 0.0;
    const auto y = renderHit(p, fs, 0.1, nullptr, &hitSeconds);
    REQUIRE(hitSeconds < 0.040);

    double peak = 0.0;
    for (float v : y)
        peak = std::max(peak, static_cast<double>(std::abs(v)));
    REQUIRE(peak > 0.05);
    // The voice renders while its time is short of its length: its last sample is the one before `end`.
    const auto end = static_cast<std::size_t>(std::ceil(hitSeconds * fs));
    double around = 0.0;
    for (std::size_t i = end - 2; i <= end + 2; ++i)
        around = std::max(around, static_cast<double>(std::abs(y[i])));
    const double stepDb = 20.0 * std::log10(std::max(1.0e-12, around / peak));
    INFO("level at the hit's end " << stepDb << " dB under its peak");
    CHECK(stepDb < -60.0);
    // And it falls into that end rather than off it: 8 ms before, the noise and the FM still sound.
    double before = 0.0;
    for (std::size_t i = end - static_cast<std::size_t>(0.010 * fs); i < end - static_cast<std::size_t>(0.008 * fs);
         ++i)
        before = std::max(before, static_cast<double>(std::abs(y[i])));
    CHECK(before > peak * 0.05);
}

TEST_CASE("A 192 kHz click played at 44.1 kHz folds nothing back: a 30 kHz tone comes out 80 dB down",
          "[engine][impact][click]") {
    constexpr double fs = 44100.0;
    dt::Params p = impactOnly();
    p[dt::ParamId::lengthMs] = 400.0f; // longer than the click's window
    p[dt::ParamId::tight] = 0.0f;
    p[dt::ParamId::noiseLevel] = 0.0f;
    p[dt::ParamId::fmDepth] = 0.0f;
    p[dt::ParamId::clickWavMix] = 1.0f;

    // The click's part of the output: the hit with it, less the hit without it (the beater is the same in both;
    // the levels stay under the ceiling, so the rest of the chain is linear).
    const auto clickPart = [&](const dt::ClickSample& click) {
        const auto with = renderHit(p, fs, 0.13, &click);
        const auto without = renderHit(p, fs, 0.13);
        std::vector<float> d(with.size());
        for (std::size_t i = 0; i < d.size(); ++i)
            d[i] = with[i] - without[i];
        return d;
    };
    const auto from = static_cast<std::size_t>(0.020 * fs), to = static_cast<std::size_t>(0.110 * fs);
    // A tone inside the band sets the level a tone plays at.
    const double reference = toneAmplitude(clickPart(toneClick(192000.0, 10000.0, 0.5f)), fs, 10000.0, from, to);
    REQUIRE(reference > 1.0e-3);
    // A tone above the host's Nyquist would fold to 44.1 - 30 = 14.1 kHz.
    const double folded = toneAmplitude(clickPart(toneClick(192000.0, 30000.0, 0.5f)), fs, fs - 30000.0, from, to);
    const double db = 20.0 * std::log10(std::max(1.0e-12, folded / reference));
    INFO("30 kHz folds to 14.1 kHz at " << db << " dB");
    CHECK(db < -80.0);

    // In the band, the resampled click is the click: 10 kHz keeps its level within 0.1 dB.
    const auto at441 = dt::resampleClick(toneClick(192000.0, 10000.0, 0.5f), fs);
    REQUIRE(at441.size() > to);
    const double kept = toneAmplitude(at441, fs, 10000.0, from, to);
    CHECK(std::abs(20.0 * std::log10(kept / 0.5)) < 0.1);
}

TEST_CASE("A click at the host's rate plays sample for sample, its offset applied", "[engine][impact][click]") {
    dt::ClickSample c = toneClick(48000.0, 3000.0, 0.5f);
    c.offsetSamples = 37; // skip into it
    const auto same = dt::resampleClick(c, 48000.0);
    REQUIRE(same.size() >= c.mono.size() - 37);
    double worst = 0.0;
    for (std::size_t n = 0; n + 37 < c.mono.size(); ++n)
        worst = std::max(worst, std::abs(static_cast<double>(same[n]) - static_cast<double>(c.mono[n + 37])));
    CHECK(worst < 1.0e-6);
    c.offsetSamples = -100; // a delay: silence first
    const auto delayed = dt::resampleClick(c, 48000.0);
    REQUIRE(delayed.size() > 200);
    CHECK(std::abs(delayed[50]) < 1.0e-6f);
    CHECK(std::abs(static_cast<double>(delayed[150]) - static_cast<double>(c.mono[50])) < 1.0e-6);
}

TEST_CASE("Parallel renders join every thread before anything they throw leaves", "[engine][hit]") {
    std::atomic<int> finished{0};
    const auto slow = [&finished] {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        ++finished;
    };
    CHECK_THROWS_AS(dt::runTogether({slow, [] { throw std::runtime_error("out of memory"); }, slow}),
                    std::runtime_error);
    CHECK(finished.load() == 2);
}
