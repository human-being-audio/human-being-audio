// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What reaches the scene's eight controls: the sound, the notes and the Motion lanes, through the matrix.
#include "st/engine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <vector>

namespace {
using st::ModSource;
using st::ParamId;
constexpr double kRate = 48000.0;

st::ModRoutes only(ModSource source, ParamId dest, float amount) {
    st::ModRoutes routes{};
    routes[0] = st::makeRoute(source, dest, amount);
    return routes;
}

std::unique_ptr<st::Engine> make(const st::ModRoutes& routes, double rate = kRate) {
    auto engine = std::make_unique<st::Engine>();
    engine->prepare(rate);
    engine->setRoutes(routes);
    return engine;
}

float knob(const st::Engine& engine, int k) {
    return engine.telemetry().played[static_cast<std::size_t>(st::knobParam(k - 1))];
}

// Plays `seconds` of a tone (amplitude 0: silence at the input) in blocks of `block`, the transport stopped.
void tone(st::Engine& engine, const st::Params& params, double seconds, double hz, double amplitude, int block = 256) {
    static long time = 0;
    std::vector<float> x(static_cast<std::size_t>(block));
    for (long at = 0; at < static_cast<long>(seconds * kRate); at += block) {
        for (auto& s : x)
            s = static_cast<float>(amplitude *
                                   std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(time++) / kRate));
        engine.process(params, {}, x.data(), x.data(), block);
    }
}
} // namespace

TEST_CASE("With no routes the scene's controls play where they are set", "[engine]") {
    auto params = st::Params::defaults();
    params[ParamId::knob3] = 0.8f;
    const auto engine = make({});
    tone(*engine, params, 0.2, 440.0, 0.5);
    CHECK(knob(*engine, 1) == Catch::Approx(0.5f));
    CHECK(knob(*engine, 3) == Catch::Approx(0.8f));
}

TEST_CASE("A louder low end lifts the control Low is routed to, and silence lets it back", "[engine][sound]") {
    const auto params = st::Params::defaults();
    const auto engine = make(only(ModSource::low, ParamId::knob1, 0.5f));
    tone(*engine, params, 0.5, 60.0, 0.7);
    const float loud = knob(*engine, 1);
    tone(*engine, params, 0.5, 5000.0, 0.7);
    tone(*engine, params, 2.0, 5000.0, 0.7);
    const float high = knob(*engine, 1);
    CHECK(loud > 0.9f);
    CHECK(high == Catch::Approx(0.5f).margin(0.02));
}

TEST_CASE("Pitch follows the note heard and stays on it through silence", "[engine][sound]") {
    auto params = st::Params::defaults();
    params[ParamId::glide] = 0.0f;
    const auto engine = make(only(ModSource::pitch, ParamId::knob1, 0.5f));
    tone(*engine, params, 0.4, 440.0, 0.5); // A4, nine semitones up of 48
    CHECK(knob(*engine, 1) == Catch::Approx(0.5 + 0.5 * 9.0 / 48.0).margin(0.005));
    tone(*engine, params, 1.0, 440.0, 0.0);
    CHECK(knob(*engine, 1) == Catch::Approx(0.5 + 0.5 * 9.0 / 48.0).margin(0.005));
}

TEST_CASE("Key and Velocity follow the last note held", "[engine][midi]") {
    auto params = st::Params::defaults();
    params[ParamId::glide] = 0.0f;
    st::ModRoutes routes{};
    routes[0] = st::makeRoute(ModSource::key, ParamId::knob1, 0.5f);
    routes[1] = st::makeRoute(ModSource::velocity, ParamId::knob2, 0.5f);
    const auto engine = make(routes);
    engine->process(params, {}, nullptr, nullptr, 256);
    CHECK(knob(*engine, 1) == Catch::Approx(0.5f));
    engine->noteOn(84, 0.6f);
    engine->process(params, {}, nullptr, nullptr, 256);
    CHECK(knob(*engine, 1) == Catch::Approx(0.75f));
    CHECK(knob(*engine, 2) == Catch::Approx(0.8f));
    engine->noteOn(36, 1.0f);
    engine->process(params, {}, nullptr, nullptr, 256);
    CHECK(knob(*engine, 1) == Catch::Approx(0.25f));
    engine->noteOff(36);
    engine->process(params, {}, nullptr, nullptr, 256);
    CHECK(knob(*engine, 1) == Catch::Approx(0.75f));
}

TEST_CASE("A synced modulator follows the host's bar, wherever the block starts", "[engine][motion]") {
    auto params = st::Params::defaults();
    params[ParamId::mod1Shape] = static_cast<float>(st::ModShape::rampUp);
    const auto at = [&](double ppq) {
        const auto engine = make(only(ModSource::mod1, ParamId::knob1, 0.5f));
        engine->process(params, {120.0, ppq, true}, nullptr, nullptr, 32);
        return knob(*engine, 1);
    };
    CHECK(at(1.0) == Catch::Approx(at(9.0)).margin(1e-4));
    CHECK(std::abs(at(1.0) - at(3.0)) > 0.1f);
}

TEST_CASE("With no sound at the input nothing is heard and no analysis frame comes", "[engine][sound]") {
    const auto engine = make(st::defaultRoutes());
    for (int i = 0; i < 100; ++i)
        engine->process(st::Params::defaults(), {}, nullptr, nullptr, 512);
    CHECK(engine->telemetry().heard.frame == 0);
    CHECK_FALSE(engine->telemetry().active);
}

TEST_CASE("The same second plays the same whatever the block size", "[engine]") {
    const auto run = [](int block) {
        const auto engine = make(st::defaultRoutes());
        engine->noteOn(50, 0.7f);
        std::vector<float> x(48000);
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] = static_cast<float>(0.4 * std::sin(0.02 * static_cast<double>(i)) *
                                      std::exp(-std::fmod(static_cast<double>(i), 16000.0) / 4000.0));
        for (std::size_t at = 0; at < x.size();) {
            const auto n = std::min(x.size() - at, static_cast<std::size_t>(block));
            engine->process(st::Params::defaults(), {120.0, static_cast<double>(at) / 24000.0, true}, x.data() + at,
                            x.data() + at, static_cast<int>(n));
            at += n;
        }
        return engine->telemetry().played;
    };
    const auto a = run(64), b = run(333), c = run(4800);
    for (std::size_t i = 0; i < a.size(); ++i) {
        CAPTURE(st::kParams[i].key);
        CHECK(std::abs(a[i] - b[i]) < 1.0e-3f);
        CHECK(std::abs(a[i] - c[i]) < 1.0e-3f);
    }
}

TEST_CASE("A reset forgets the notes, the wheel and the sound", "[engine]") {
    const auto params = st::Params::defaults();
    const auto engine = make(st::defaultRoutes());
    engine->noteOn(90, 1.0f);
    engine->setModWheel(1.0f);
    tone(*engine, params, 0.3, 100.0, 0.8);
    engine->reset();
    CHECK(engine->telemetry().note == -1);
    engine->process(params, {}, nullptr, nullptr, 32);
    const auto& source = engine->telemetry().source;
    for (const auto s : {ModSource::key, ModSource::velocity, ModSource::wheel, ModSource::level, ModSource::pitch})
        CHECK(source[static_cast<std::size_t>(s)] == 0.0f);
}

TEST_CASE("When the host stops and nothing sounds, the modulators hold still, and go on from there",
          "[engine][motion]") {
    const auto params = st::Params::defaults();
    const auto engine = make(only(ModSource::mod1, ParamId::knob1, 0.5f));
    engine->process(params, {120.0, 1.3, true}, nullptr, nullptr, 480);
    engine->process(params, {120.0, 1.32, false}, nullptr, nullptr, 480);
    const float stopped = knob(*engine, 1);
    for (int i = 0; i < 200; ++i)
        engine->process(params, {120.0, 1.32, false}, nullptr, nullptr, 480);
    CHECK(knob(*engine, 1) == stopped);
    CHECK_FALSE(engine->telemetry().active);
    engine->process(params, {120.0, 2.6, true}, nullptr, nullptr, 480);
    CHECK(knob(*engine, 1) != stopped);
    CHECK(engine->telemetry().active);
}
