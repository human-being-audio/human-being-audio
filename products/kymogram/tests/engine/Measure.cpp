// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Reproduce the README's memory and block timings. Run by hand, outside the parallel test suite.
#include "vn/engine.h"

#include <hba/core/test/allocations.h>
#include <hba/dsp/partial_model.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace {
using namespace vn;
using P = ParamId;
using F = hba::core::SampleField;
constexpr double rate = 48000.0;

void memory() {
    std::size_t analysis = 0;
    for (const auto& sample : vault())
        analysis += sample->partials->bytes();
    std::printf("Factory analysis: %zu bytes shared\n", analysis);
    Engine warmup;
    warmup.prepare(rate, 128);
    for (const int hz : {48000, 96000, 192000}) {
        hba::core::test::Allocations counter;
        Engine instance;
        instance.prepare(hz, 128);
        std::printf("%d Hz: %zu bytes requested by construction and prepare\n", hz, counter.bytes());
    }
}

bool timeBlocks(Engine& engine, int voices, SampleEngine which, bool stress) {
    constexpr int blocks = 1000;
    const int frames = stress ? 64 : 128;
    std::array<float, 128> l{}, r{};
    std::array<double, blocks> costs{};
    engine.reset();
    Params p;
    p[P::engine] = static_cast<float>(which);
    p[P::source] = 14; // Jungle Break
    if (stress) {
        p[P::dacClock] = 48000;
        p[P::tune] = 7;
        p[P::loopLength] = 0.8f;
        p[sampleParam(F::taps)] = 7;
        p[sampleParam(F::size)] = 2;
        p[sampleParam(F::spacing)] = 0.8f;
        p[sampleParam(F::density)] = 10;
        p[sampleParam(F::partials)] = 256;
        p[sampleParam(F::shift)] = 270;
        p[sampleParam(F::formant)] = 11;
        p[sampleParam(F::blur)] = 0.7f;
        p[sampleParam(F::sift)] = 0.9f;
        p[sampleParam(F::comb)] = 0.5f;
    }
    engine.setNoteParams(p);
    for (int i = 0; i < voices; ++i)
        engine.noteOn(54 + i, 0.9f);
    using Clock = std::chrono::steady_clock;
    for (int i = 0; i < blocks; ++i) {
        if (stress)
            p[P::start] = static_cast<float>(std::fmod(0.61803398875 * i, 0.99));
        const auto start = Clock::now();
        engine.process(p, {}, {}, l.data(), r.data(), frames);
        const auto elapsed = std::chrono::duration<double>(Clock::now() - start).count();
        costs[static_cast<std::size_t>(i)] = 100.0 * elapsed * rate / frames;
        if (engine.telemetry().activeVoices != voices || engine.telemetry().leadEngine != which)
            return false;
    }
    std::sort(costs.begin(), costs.end());
    const auto mean = std::accumulate(costs.begin(), costs.end(), 0.0) / blocks;
    const auto missed = std::count_if(costs.begin(), costs.end(), [](double d) { return d > 100.0; });
    const auto name = choices::engine[static_cast<std::size_t>(which)];
    std::printf("%-8.*s %2d voices %3d frames %s mean %5.1f%% p99 %5.1f%% max %5.1f%% missed %d/%d\n",
                static_cast<int>(name.size()), name.data(), voices, frames, stress ? "jumps" : "held ", mean,
                costs[blocks * 99 / 100 - 1], costs.back(), static_cast<int>(missed), blocks);
    return true;
}
} // namespace

int main() {
    memory();
    vn::Engine engine;
    engine.prepare(rate, 128);
    engine.setRoutes({});
    for (const bool stress : {false, true})
        for (const int voices : {1, 4, 12})
            for (const auto which : {vn::SampleEngine::classic, vn::SampleEngine::granular, vn::SampleEngine::additive,
                                     vn::SampleEngine::spectral})
                if (!timeBlocks(engine, voices, which, stress)) {
                    std::fprintf(stderr, "Voice count or engine did not match the request.\n");
                    return 1;
                }
}
