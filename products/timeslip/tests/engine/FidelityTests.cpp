// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/engine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace {
using P = tl::ParamId;
constexpr int rate = 48000;
constexpr int period = rate / 2;
constexpr int count = 2400;
constexpr double tau = 2.0 * std::numbers::pi;

tl::Params clean() {
    auto p = tl::Params::defaults();
    p.set(P::cycleLen, 1);
    p.set(P::limit, 0);
    p.set(P::platterInertia, 0);
    return p;
}

tl::SlotBank ramp(double speed) {
    auto bank = tl::defaultSlotBank();
    bank[0] = tl::makeSlot("Ramp", tl::TimeMove::clean);
    auto& path = bank[0].timeCurve;
    path = {};
    const float start = speed > 1.0 ? -0.5f : 1.0f;
    hba::dsp::addPoint(path, {0.0f, start, 0.0f, hba::dsp::Segment::line});
    hba::dsp::addPoint(path, {0.25f, start + static_cast<float>(0.5 * (speed - 1.0)), 0.0f, hba::dsp::Segment::hold});
    return bank;
}

struct Level {
    double rms = 0.0;
    double tone = 0.0;
    double residual = 0.0;
};

// Measure inside a straight section, clear of the splice and after a full turn of preroll.
Level measure(tl::Engine& engine, const tl::Params& p, double speed, double hz, double listenHz) {
    engine.reset();
    engine.setRoutes({});
    engine.setSlots(ramp(speed));
    const int first = period + period / 16 + engine.latencySamples();
    const int size = first + count;
    std::vector<float> l(static_cast<std::size_t>(size));
    for (int i = 0; i < size; ++i)
        l[static_cast<std::size_t>(i)] = static_cast<float>(0.25 * std::sin(tau * hz * i / rate));
    auto r = l;
    for (int n = 0; n < size; n += 128)
        engine.process(p, {120.0, 2.0 * n / rate, true}, l.data() + n, r.data() + n, std::min(128, size - n));

    double sum = 0.0, re = 0.0, im = 0.0;
    for (int i = 0; i < count; ++i) {
        const double value = 4.0 * l[static_cast<std::size_t>(first + i)];
        re += value * std::cos(tau * listenHz * i / rate);
        im += value * std::sin(tau * listenHz * i / rate);
        sum += value * value;
    }
    const double tone = 2.0 * std::hypot(re, im) / count;
    const double power = 2.0 * sum / count;
    return {std::sqrt(power), tone, std::sqrt(std::max(0.0, power - tone * tone))};
}
} // namespace

TEST_CASE("Tape follows speed in both directions without folding treble into the audible band", "[fidelity]") {
    tl::Engine engine;
    for (const int quality : {2, 4, 8}) {
        engine.prepare(rate, quality);
        const auto p = clean();
        CAPTURE(quality);
        CHECK(measure(engine, p, 2.0, 18000, 12000).rms < 0.001);
        CHECK(measure(engine, p, -2.0, 18000, 12000).rms < 0.001);
        CHECK(measure(engine, p, 4.0, 9000, 12000).rms < 0.001);
        CHECK(measure(engine, p, 1.5, 20000, 18000).rms < 0.02);
        CHECK(std::abs(measure(engine, p, 2.0, 7500, 15000).tone - 1.0) < 0.003);
        const auto slow = measure(engine, p, 0.5, 17000, 8500);
        CHECK(std::abs(slow.tone - 1.0) < 0.005);
        CHECK(slow.residual < 0.002);
    }
}

TEST_CASE("Pitch grains filter out of band energy at their own playback speed", "[fidelity]") {
    tl::Engine engine;
    auto p = clean();
    p.set(P::readMode, 1);
    p.set(P::pitchShift, 12);
    CHECK(measure(engine, p, 1.0, 15000, 18000).rms < 0.002);
    CHECK(measure(engine, p, 1.0, 6000, 12000).rms > 0.9);
}

TEST_CASE("Parallel Mix keeps the centre level from the Sub Mono split through the top octave", "[fidelity]") {
    tl::Engine engine;
    for (const int quality : {2, 4, 8}) {
        engine.prepare(rate, quality);
        auto p = clean();
        p.set(P::mix, 0.5f);
        CAPTURE(quality);
        CHECK(std::abs(measure(engine, p, 1.0, 17000, 17000).tone - 1.0) < 0.001);
        p.set(P::subMono, 1);
        CHECK(std::abs(measure(engine, p, 1.0, 140, 140).tone - 1.0) < 0.001);
        p.set(P::subMono, 0);
        p.set(P::readMode, 1);
        CHECK(std::abs(measure(engine, p, 1.0, 6000, 6000).tone - 1.0) < 0.001);
    }
}

TEST_CASE("A straight tape and unpitched grains null against the host delay at any Mix", "[fidelity]") {
    tl::Engine engine;
    for (const int quality : {2, 4, 8}) {
        engine.prepare(rate, quality);
        for (const int mode : {0, 1, 2, 3}) {
            engine.reset();
            engine.setRoutes({});
            engine.setSlots(ramp(1.0));
            auto p = clean();
            p.set(P::readMode, static_cast<float>(mode));
            p.set(P::mix, 0.7f);
            std::array<float, 512> l{}, r{};
            l[40] = 0.25f;
            r[50] = -0.5f;
            engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), static_cast<int>(l.size()));
            l[40 + static_cast<std::size_t>(engine.latencySamples())] -= 0.25f;
            r[50 + static_cast<std::size_t>(engine.latencySamples())] += 0.5f;
            float peak = 0.0f;
            for (std::size_t i = 0; i < l.size(); ++i)
                peak = std::max(peak, std::max(std::abs(l[i]), std::abs(r[i])));
            CAPTURE(quality, mode);
            CHECK(peak < 1.0e-6f);
        }
    }
}

TEST_CASE("Returning Pitch to zero rejoins a straight tape at half Mix", "[fidelity][unison]") {
    tl::Engine engine;
    engine.setRoutes({});
    constexpr int change = rate / 4;
    constexpr int length = change + 6000;
    std::vector<float> input(length);
    for (int i = 0; i < length; ++i)
        input[static_cast<std::size_t>(i)] = static_cast<float>(0.21 * std::sin(tau * 530 * i / rate));
    for (int mode : {1, 2}) {
        for (int delay : {0, period / 8}) {
            engine.reset();
            auto bank = ramp(1.0);
            auto& path = bank[0].timeCurve;
            path.points[0].y = path.points[1].y = delay == 0 ? 1.0f : 0.75f;
            engine.setSlots(bank);
            auto p = clean();
            p.set(P::readMode, static_cast<float>(mode));
            p.set(P::pitchShift, delay == 0 ? -12.0f : 7.0f);
            p.set(P::mix, 0.5f);
            p.set(P::grainSize, 42.0f);
            auto l = input, r = input;
            engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), change);
            p.set(P::pitchShift, 0.0f);
            engine.process(p, {120.0, 2.0 * change / rate, true}, l.data() + change, r.data() + change,
                           length - change);
            const auto error = [&](int start) {
                float peak = 0.0f;
                for (int i = start; i < start + 1024; ++i) {
                    const auto at = static_cast<std::size_t>(i - engine.latencySamples());
                    const auto tape = at - static_cast<std::size_t>(delay);
                    const float expected = 0.5f * (input[at] + input[tape]);
                    peak = std::max(peak, std::abs(l[static_cast<std::size_t>(i)] - expected));
                }
                return peak;
            };
            CAPTURE(mode, delay);
            CHECK(error(change - 1024) > 0.02f);
            CHECK(error(length - 1024) < 1.0e-5f);
        }
    }
}

TEST_CASE("Passing through zero for one control step leaves the grain match intact", "[fidelity][crossing]") {
    tl::Engine engine;
    engine.setRoutes({});
    constexpr int edge = 6 * 2016 - 16;
    const auto sweep = [&](float centre) {
        engine.reset();
        auto p = clean();
        p.set(P::readMode, 1);
        p.set(P::grainSize, 42.0f);
        p.set(P::pitchShift, -12.0f);
        std::vector<float> l(edge + 2048);
        for (std::size_t i = 0; i < l.size(); ++i)
            l[i] = static_cast<float>(0.2 * std::sin(tau * 530 * static_cast<double>(i) / rate));
        auto r = l;
        engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), edge);
        p.set(P::pitchShift, centre);
        engine.process(p, {120.0, 2.0 * edge / rate, true}, l.data() + edge, r.data() + edge, 32);
        p.set(P::pitchShift, 7.0f);
        engine.process(p, {120.0, 2.0 * (edge + 32) / rate, true}, l.data() + edge + 32, r.data() + edge + 32, 2016);
        return l;
    };
    // At the live edge the window shortens. Leave the head room for the full
    // 42 ms grain too, where the centre step coincides with the next launch.
    for (float position : {1.0f, 0.75f}) {
        CAPTURE(position);
        auto bank = ramp(1.0);
        bank[0].timeCurve.points[0].y = bank[0].timeCurve.points[1].y = position;
        engine.setSlots(bank);
        const auto zero = sweep(0.0f);
        const auto near = sweep(-0.0001f);
        float error = 0.0f;
        for (std::size_t i = edge; i < zero.size(); ++i)
            error = std::max(error, std::abs(zero[i] - near[i]));
        CHECK(error < 1.0e-4f);
    }
}

TEST_CASE("Releasing Stereo Slip keeps the right head on its own inertial path", "[fidelity][relink]") {
    tl::Engine engine;
    engine.setRoutes({});
    engine.setSlots(ramp(0.5));
    constexpr int change = 3200;
    const auto render = [&](bool slip) {
        engine.reset();
        auto p = clean();
        p.set(P::platterInertia, 18.0f);
        // Slip spans a quarter cycle. Keep the move just below the jump threshold so the heads coast separately.
        constexpr float offset = 1.0f / 32.0f;
        p.set(slip ? P::stereoSlip : P::cyclePhase, slip ? offset : 90.0f * offset);
        std::vector<float> l(change + 1024), r(l.size());
        for (std::size_t i = 0; i < r.size(); ++i)
            r[i] = static_cast<float>(0.25 * std::sin(tau * 877 * static_cast<double>(i) / rate));
        engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), change);
        p.set(slip ? P::stereoSlip : P::cyclePhase, 0.0f);
        engine.process(p, {120.0, 2.0 * change / rate, true}, l.data() + change, r.data() + change, 1024);
        return r;
    };
    const auto independent = render(true);
    const auto together = render(false);
    float peak = 0.0f, difference = 0.0f;
    for (std::size_t i = change; i < together.size(); ++i) {
        peak = std::max(peak, std::abs(together[i]));
        difference = std::max(difference, std::abs(together[i] - independent[i]));
    }
    CHECK(peak > 0.2f);
    CHECK(difference < 1.0e-6f);
}

TEST_CASE("Unslipped stereo grains do not move a centre tone into the sides when side detail changes", "[fidelity]") {
    tl::Engine engine;
    engine.setSlots(ramp(0.5));
    engine.setRoutes({});
    for (const int mode : {1, 2}) {
        engine.reset();
        auto p = clean();
        p.set(P::readMode, static_cast<float>(mode));
        p.set(P::grainSize, 22);
        std::vector<float> l(period * 2), r(period * 2);
        for (std::size_t i = 0; i < l.size(); ++i) {
            const double t = static_cast<double>(i) / rate;
            const float centre = static_cast<float>(0.25 * std::sin(tau * 317 * t));
            const float side = static_cast<float>(0.005 * std::sin(tau * 1211 * t));
            l[i] = centre + side;
            r[i] = centre - side;
        }
        engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), static_cast<int>(l.size()));
        float peak = 0.0f;
        for (std::size_t i = 0; i < l.size(); ++i)
            peak = std::max(peak, std::abs(l[i] - r[i]));
        CAPTURE(mode);
        CHECK(peak < 0.0101f);
    }
}

TEST_CASE("Air Return puts back original treble only on the slowed tape, before its gate", "[fidelity][air]") {
    tl::Engine engine;
    auto p = clean();
    CHECK(measure(engine, p, 0.5, 16000, 16000).tone < 0.001);
    p.set(P::airReturn, 1);
    const auto air = measure(engine, p, 0.5, 16000, 16000);
    CHECK(air.tone > 0.95);
    CHECK(std::abs(air.residual - 1.0) < 0.01);
    CHECK(measure(engine, p, 0.5, 200, 200).tone < 0.0001);
    CHECK(std::abs(measure(engine, p, 1, 16000, 16000).tone - 1.0) < 0.0001);
    CHECK(std::abs(measure(engine, p, -1, 16000, 16000).tone - 1.0) < 0.0001);
    p.set(P::airEdge, 12000);
    CHECK(std::abs(measure(engine, p, 0.5, 12000, 12000).tone - std::sqrt(0.5)) < 0.01);
    p.set(P::airEdge, 16000);
    CHECK(measure(engine, p, 0.5, 8000, 8000).tone < 0.02);
    p.set(P::airEdge, 6000);
    p.set(P::multiband, 1);
    CHECK(measure(engine, p, 0.5, 16000, 16000).tone > 0.92);
    p.set(P::highTime, 0);
    CHECK(std::abs(measure(engine, p, 0.5, 16000, 16000).tone - 1.0) < 0.01);
    p.set(P::multiband, 0);
    p.set(P::readMode, 1);
    p.set(P::pitchShift, -12);
    CHECK(measure(engine, p, 1.0, 16000, 16000).tone > 0.95);
    p.set(P::pitchShift, 0);
    CHECK(std::abs(measure(engine, p, 1.0, 16000, 16000).tone - 1.0) < 0.0001);
}

TEST_CASE("Brake follows slowing in either direction independent of Air Return and can route via a macro",
          "[fidelity][air]") {
    tl::Engine engine;
    const auto brake = static_cast<std::size_t>(tl::ModSource::brake);
    const auto edge = static_cast<std::size_t>(P::airEdge);
    tl::ModRoutes routes{};
    routes[0] = tl::makeRoute(tl::ModSource::brake, P::airEdge, -0.25f, {}, tl::ModSource::macro1);
    engine.setRoutes(routes);
    auto p = clean();
    p.set(P::macro1, 1.0f);
    for (const double speed : {0.5, -0.5, 0.0, 0.75, -1.0, 1.0, 2.0}) {
        engine.reset();
        engine.setSlots(ramp(speed));
        std::array<float, 4096> l{}, r{};
        engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), static_cast<int>(l.size()));
        const double expected = std::abs(speed) >= 1.0 ? 0.0 : speed == 0.75 ? 0.5 : 1.0;
        CAPTURE(speed);
        CHECK(std::abs(engine.telemetry().source[brake] - expected) < 0.001);
        CHECK(std::abs(engine.telemetry().played[edge] - 8000.0 * std::exp2(-expected)) < 1.0);
        CHECK(engine.telemetry().airGain == 0.0f);
        engine.clearAudio();
        CHECK(engine.telemetry().source[brake] == 0.0f);
    }
}

TEST_CASE("Air follows a delayed attack on the tape, respects the gate and clears on bypass", "[fidelity][air]") {
    tl::Engine engine;
    engine.setRoutes({});
    auto bank = ramp(0.5);
    auto p = clean();
    p.set(P::airEdge, 6000);
    auto render = [&](float air, bool closed) {
        engine.reset();
        if (closed) {
            auto& gate = bank[0].gateCurve;
            gate = {};
            hba::dsp::addPoint(gate, {0.0f, -1.0f, 0.0f, hba::dsp::Segment::hold});
        }
        engine.setSlots(bank);
        p.set(P::airReturn, air);
        p.set(P::gateDepth, closed ? 1.0f : 0.0f);
        std::vector<float> l(6400), r(6400);
        for (int i = 0; i < 384; ++i) {
            const double window = 0.5 - 0.5 * std::cos(tau * i / 384);
            l[static_cast<std::size_t>(2100 + i)] = static_cast<float>(0.25 * window * std::sin(tau * i / 3));
        }
        engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), static_cast<int>(l.size()));
        CHECK(std::all_of(r.begin(), r.end(), [](float x) { return x == 0.0f; }));
        return l;
    };
    const auto base = render(0, false);
    const auto withAir = render(1, false);
    const auto silent = render(1, true);
    double total = 0.0, moment = 0.0, early = 0.0, leak = 0.0;
    for (std::size_t i = 0; i < base.size(); ++i) {
        const double delta = withAir[i] - base[i];
        total += delta * delta;
        moment += delta * delta * static_cast<double>(i);
        if (i < 3300)
            early += delta * delta;
        leak += silent[i] * silent[i];
    }
    REQUIRE(total > 0.1);
    CHECK(early < 1.0e-9);
    CHECK(leak < 1.0e-9);
    CHECK(std::abs(moment / total - engine.latencySamples() - 4584.0) < 144.0);
    engine.reset();
    p.set(P::gateDepth, 0.0f);
    std::vector<float> fill(4096);
    for (std::size_t i = 0; i < fill.size(); ++i)
        fill[i] = static_cast<float>(0.25 * std::sin(tau * static_cast<double>(i) / 3.0));
    auto right = fill;
    engine.process(p, {120, 0, true}, fill.data(), right.data(), static_cast<int>(fill.size()));
    REQUIRE(engine.telemetry().airGain > 0.9f);
    REQUIRE(engine.telemetry().outPeakL > 0.05f);
    engine.clearAudio();
    CHECK(engine.telemetry().airGain == 0.0f);
    std::array<float, 1024> l{}, r{};
    engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), 1024);
    CHECK(std::all_of(l.begin(), l.end(), [](float x) { return x == 0.0f; }));
}

TEST_CASE("A stopped tape lets go of a held sample without leaving DC under the next beat", "[fidelity][stop]") {
    tl::Engine engine;
    engine.setRoutes({});
    engine.setSlots(ramp(0));
    const auto p = clean();
    std::array<float, 5600> l{}, r{};
    for (std::size_t i = 0; i < l.size(); ++i)
        l[i] = r[i] = static_cast<float>(0.25 * std::cos(tau * 330 * static_cast<double>(i) / rate));
    engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), static_cast<int>(l.size()));
    double mean = 0.0;
    for (int i = 4900; i < 5500; ++i)
        mean += l[static_cast<std::size_t>(i)] / 600.0;
    CHECK(std::abs(mean) < 0.0005);
}

TEST_CASE("Switching the band split reads the same history and cannot replay audio from the previous switch",
          "[fidelity][bands]") {
    tl::Engine engine;
    engine.setRoutes({});
    auto bank = ramp(1);
    bank[0].timeCurve.points[0].y = bank[0].timeCurve.points[1].y = 0.75f;
    engine.setSlots(bank);
    auto p = clean();
    constexpr int block = 6000;
    for (bool startSplit : {false, true}) {
        for (bool soundInMiddle : {false, true}) {
            engine.reset();
            std::array<float, block> l{}, r{};
            for (int n = 0; n < 3; ++n) {
                const bool middle = n == 1;
                const bool tone = soundInMiddle ? middle : n == 0;
                for (int i = 0; i < block; ++i)
                    l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] =
                        tone ? static_cast<float>(0.25 * std::sin(tau * 80 * i / rate)) : 0.0f;
                p.set(P::multiband, startSplit != middle ? 1.0f : 0.0f);
                engine.process(p, {120.0, 2.0 * n * block / rate, true}, l.data(), r.data(), block);
            }
            double power = 0.0;
            for (int i = 800; i < 2600; ++i) {
                const double v = l[static_cast<std::size_t>(i)];
                power += v * v;
            }
            const double peak = std::sqrt(2 * power / 1800);
            CAPTURE(startSplit, soundInMiddle, peak);
            CHECK(std::abs(peak - (soundInMiddle ? 0.25 : 0.0)) < 0.001);
        }
    }
}

TEST_CASE("Pitch grips an already delayed attack at the centre of the grain", "[fidelity][grains]") {
    tl::Engine engine;
    engine.setRoutes({});
    auto bank = ramp(1.0);
    bank[0].timeCurve.points[0].y = bank[0].timeCurve.points[1].y = 0.5f;
    engine.setSlots(bank);
    auto p = clean();
    p.set(P::cycleLen, 4);
    p.set(P::readMode, 1);
    p.set(P::grainSize, 42);
    constexpr int attack = 3840;
    constexpr int delay = 24000;
    for (int pitch : {-12, -7, 7, 12, 24}) {
        engine.reset();
        p.set(P::pitchShift, static_cast<float>(pitch));
        std::vector<float> l(rate, 0.0f);
        for (int i = -576; i <= 576; ++i)
            l[static_cast<std::size_t>(attack + i)] =
                static_cast<float>(0.12 * std::cos(tau * 750 * i / rate) * (1.0 + std::cos(tau * i / 1152)));
        auto r = l;
        engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), rate);
        double energy = 0.0, centre = 0.0;
        for (std::size_t i = 0; i < l.size(); ++i) {
            const double power = l[i] * l[i];
            energy += power;
            centre += power * static_cast<double>(i);
        }
        CAPTURE(pitch, energy);
        REQUIRE(energy > 0.01);
        const double slip = centre / energy - (attack + delay + engine.latencySamples());
        CAPTURE(slip);
        CHECK(std::abs(slip) < 0.005 * rate);
    }
}

TEST_CASE("Fast narrow Splice slopes still reject input above the moving Nyquist frequency", "[fidelity][fast]") {
    tl::Engine engine;
    engine.setRoutes({});
    auto p = clean();
    p.set(P::cycleLen, 4);
    auto bank = ramp(1.0);
    auto& path = bank[0].timeCurve;
    path.points[0].y = -0.5f;
    path.points[1].x = 1.0f / 32;
    path.points[1].y = 1.0f;
    engine.setSlots(bank);
    for (const int hz : {240, 1200}) {
        engine.reset();
        std::vector<float> l(96000 + 3000, 0.0f);
        for (std::size_t i = 0; i < l.size(); ++i)
            l[i] = static_cast<float>(0.25 * std::sin(tau * hz * static_cast<double>(i) / rate));
        auto r = l;
        engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), static_cast<int>(l.size()));
        double sum = 0.0;
        for (int i = 0; i < 1600; ++i) {
            const double sample = 4.0 * l[static_cast<std::size_t>(96600 + engine.latencySamples() + i)];
            sum += sample * sample;
        }
        const double gain = std::sqrt(2 * sum / 1600);
        CAPTURE(hz, gain);
        if (hz == 240)
            CHECK(std::abs(gain - 1.0) < 0.01);
        else
            CHECK(gain < 0.025);
    }
}

TEST_CASE("Downward grains cover short hits at every hop phase", "[fidelity][grains]") {
    tl::Engine engine;
    engine.setRoutes({});
    auto bank = ramp(1.0);
    bank[0].timeCurve.points[0].y = bank[0].timeCurve.points[1].y = 0.5f;
    engine.setSlots(bank);
    auto p = clean();
    p.set(P::cycleLen, 4);
    p.set(P::readMode, 1);
    p.set(P::grainSize, 42);
    // Each hit spans 3 ms, and a further sixteenth of a 42 ms grain elapses before the next one.
    constexpr int hits = 16;
    constexpr int spacing = 4 * 2016 + 126;
    constexpr int delay = 24000;
    for (int pitch : {-24, -19, -12}) {
        engine.reset();
        p.set(P::pitchShift, static_cast<float>(pitch));
        const int countFrames = spacing * (hits + 1) + delay;
        std::vector<float> l(static_cast<std::size_t>(countFrames));
        for (int n = 1; n <= hits; ++n) {
            for (int i = -72; i <= 72; ++i)
                l[static_cast<std::size_t>(n * spacing + i)] =
                    static_cast<float>(0.12 * std::cos(tau * 750 * i / rate) * (1.0 + std::cos(tau * i / 144)));
        }
        auto r = l;
        engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), countFrames);
        for (int n = 1; n <= hits; ++n) {
            const int centre = delay + engine.latencySamples() + n * spacing;
            double energy = 0.0;
            for (int i = centre - 1152; i <= centre + 1152; ++i) {
                const float value = l[static_cast<std::size_t>(i)];
                energy += value * value;
            }
            CAPTURE(pitch, n, energy);
            CHECK(energy > 0.08);
        }
    }
}

TEST_CASE("The Air plot predicts the native treble measured above a half-speed head", "[fidelity][air][truth]") {
    tl::Engine engine;
    auto p = clean();
    p.set(P::airReturn, 0.75f);
    for (const int edge : {1000, 4000, 8000, 16000}) {
        p.set(P::airEdge, static_cast<float>(edge));
        for (const int hz : {2000, 4000, 8000, 10000, 12000, 15000}) {
            const double drawn = 0.75 * tl::airFilterGain(hz, edge, rate);
            const double actual = measure(engine, p, 0.5, hz, hz).tone;
            CAPTURE(hz, edge, drawn, actual);
            if (drawn >= 0.005)
                CHECK(std::abs(20.0 * std::log10(actual / drawn)) < 0.05);
            else
                CHECK(actual < 0.005);
        }
    }
}

TEST_CASE("Sync Pitch holds bass and treble in tune between overlapping grains", "[fidelity][grains]") {
    tl::Engine engine;
    engine.setRoutes({});
    auto p = clean();
    p.set(P::readMode, 1);
    p.set(P::grainSize, 42);
    for (const auto& [hz, pitch] : std::array<std::pair<int, int>, 7>{
             {{317, -24}, {80, -12}, {80, 12}, {80, -24}, {440, -7}, {3000, 7}, {12000, -7}}}) {
        engine.reset();
        engine.setSlots(ramp(1.0));
        p.set(P::pitchShift, static_cast<float>(pitch));
        std::vector<float> l(rate * 2);
        for (std::size_t i = 0; i < l.size(); ++i)
            l[i] = static_cast<float>(0.25 * std::sin(tau * hz * static_cast<double>(i) / rate));
        auto r = l;
        engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), rate * 2);
        const double target = hz * std::exp2(pitch / 12.0);
        double re = 0.0, im = 0.0;
        for (int i = 0; i < rate; ++i) {
            const double v = 4.0 * l[static_cast<std::size_t>(i + rate)];
            re += v * std::cos(tau * target * i / rate);
            im += v * std::sin(tau * target * i / rate);
        }
        const double strength = 2.0 * std::hypot(re, im) / rate;
        CAPTURE(hz, pitch, strength);
        CHECK(strength > 0.90);
    }
}

TEST_CASE("Pad changes coast from the audible fluttered position", "[fidelity][jump]") {
    tl::Engine engine;
    engine.setRoutes({});
    auto bank = ramp(1);
    bank[1] = bank[0];
    bank[0].timeCurve.points[0].y = bank[0].timeCurve.points[1].y = 0.5f;
    engine.setSlots(bank);
    constexpr int step = 16000;
    auto atJump = [&](bool jump) {
        engine.reset();
        auto p = clean();
        p.set(P::launchQuant, 0);
        p.set(P::tapeFlutter, 0.82f);
        std::vector<float> l(step + 1024);
        for (std::size_t i = 0; i < l.size(); ++i)
            l[i] = static_cast<float>(0.25 * std::sin(tau * 980 * static_cast<double>(i) / rate));
        auto r = l;
        engine.process(p, {120, 0, true}, l.data(), r.data(), step);
        if (jump)
            p.set(P::slot, 1);
        engine.process(p, {120, 2.0 * step / rate, true}, l.data() + step, r.data() + step, 1024);
        return std::pair{l[static_cast<std::size_t>(step + engine.latencySamples())], l.back()};
    };
    const auto steady = atJump(false);
    const auto changed = atJump(true);
    CHECK(std::abs(steady.first - changed.first) < 0.0001f);
    CHECK(std::abs(steady.second - changed.second) > 0.01f);
}

TEST_CASE("Bringing the tone controls back after silence cannot release a previous note", "[fidelity][automation]") {
    tl::Engine engine;
    engine.setSlots(ramp(1));
    engine.setRoutes({});
    for (const auto which : {P::filterOn, P::filterModel, P::drive, P::tilt, P::readMode}) {
        CAPTURE(static_cast<int>(which));
        engine.reset();
        auto p = clean();
        auto neutral = p;
        p.set(which, which == P::tilt ? 10 : 1);
        if (which == P::filterModel) {
            p.set(P::filterOn, 1);
            neutral.set(P::filterOn, 1);
            neutral.set(P::filterModel, static_cast<float>(hba::dsp::FilterModel::variLp));
        }
        if (which == P::readMode) {
            p.set(P::readMode, 2);
            p.set(P::pitchShift, -12);
        }
        constexpr int length = 8192;
        std::vector<float> l(length * 3);
        for (int i = 0; i < length; ++i)
            l[static_cast<std::size_t>(i)] = 0.25f;
        auto r = l;
        for (int i = 0; i < 3; ++i)
            engine.process(i == 1 ? neutral : p, {120, 2.0 * i * length / rate, true}, l.data() + i * length,
                           r.data() + i * length, length);
        float peak = 0.0f;
        for (std::size_t i = 2 * length; i < l.size(); ++i)
            peak = std::max(peak, std::abs(l[i]));
        CAPTURE(peak);
        CHECK(peak < 1.0e-5f);
    }
}

TEST_CASE("Automating gains, drive and mix bounds each step and reaches the new level", "[fidelity][automation]") {
    tl::Engine engine;
    engine.setSlots(ramp(1));
    engine.setRoutes({});
    for (const auto which : {P::inputGain, P::outputGain, P::mix, P::drive, P::tilt, P::filterOn, P::filterModel}) {
        engine.reset();
        auto p = clean();
        if (which == P::mix)
            p.set(P::inputGain, -12);
        if (which == P::filterOn)
            p.set(P::filterModel, 2);
        if (which == P::filterModel)
            p.set(P::filterOn, 1);
        constexpr int step = 2048;
        std::array<float, step * 2> l{};
        l.fill(0.25f);
        auto r = l;
        engine.process(p, {120, 0, true}, l.data(), r.data(), step);
        float end = -24;
        if (which == P::mix)
            end = 0;
        if (which == P::drive || which == P::filterOn)
            end = 1;
        if (which == P::filterModel)
            end = 2;
        if (which == P::tilt)
            end = 12;
        p.set(which, end);
        for (int i = step; i < step * 2; i += 7)
            engine.process(p, {120, 2.0 * i / rate, true}, l.data() + i, r.data() + i, std::min(7, 2 * step - i));
        float jump = 0;
        for (std::size_t i = step; i < l.size(); ++i)
            jump = std::max(jump, std::abs(l[i] - l[i - 1]));
        CAPTURE(static_cast<int>(which), jump);
        CHECK(jump < 0.01f);
        CHECK(std::abs(l.back() - l[step - 1]) > 0.075f);
    }
}

TEST_CASE("Formant holds an 800 Hz resonance as the harmonics move, and Body can move it independently",
          "[fidelity][body]") {
    tl::Engine engine;
    engine.setSlots(ramp(1));
    engine.setRoutes({});
    constexpr int length = 24000;
    std::vector<float> vowel(length);
    for (int h = 1; h <= 32; ++h) {
        const double delta = (h * 100 - 800) / 165.0;
        const double level = 0.075 * (0.15 + 1.0 / (1.0 + delta * delta));
        for (int i = 0; i < length; ++i)
            vowel[static_cast<std::size_t>(i)] +=
                static_cast<float>(level * std::sin(tau * 100 * h * i / rate + h * h * 0.691));
    }

    struct Reading {
        double focus, rms;
    };
    const auto play = [&](tl::ReadMode mode, int pitch, int body) {
        auto p = clean();
        engine.reset();
        p.set(P::readMode, static_cast<float>(mode));
        p.set(P::pitchShift, static_cast<float>(pitch));
        p.set(P::bodyShift, static_cast<float>(body));
        auto l = vowel, r = l;
        engine.process(p, {120, 0, true}, l.data(), r.data(), length);
        CHECK(l == r);
        const auto tone = [&](int hz) {
            double re = 0.0, im = 0.0;
            for (int i = length / 2; i < length; ++i) {
                const double v = l[static_cast<std::size_t>(i)];
                re += v * std::cos(tau * hz * i / rate);
                im += v * std::sin(tau * hz * i / rate);
            }
            return std::hypot(re, im);
        };
        double energy = 0;
        for (int i = length / 2; i < length; ++i)
            energy += l[static_cast<std::size_t>(i)] * l[static_cast<std::size_t>(i)];
        return Reading{tone(800) / tone(pitch < 0 ? 400 : 1600), std::sqrt(2.0 * energy / length)};
    };
    for (const int pitch : {-12, 12}) {
        const auto natural = play(tl::ReadMode::syncPitch, pitch, 0);
        const auto held = play(tl::ReadMode::formant, pitch, 0);
        const auto follow = play(tl::ReadMode::formant, pitch, pitch);
        CAPTURE(pitch, natural.focus, held.focus, follow.focus, held.rms, natural.rms);
        CHECK(held.focus > 2 * natural.focus);
        CHECK(std::abs(held.rms / natural.rms - 1.0) < 0.05);
        CHECK(std::abs(follow.focus - natural.focus) < 1.e-5);
    }
    const auto fixed = play(tl::ReadMode::tape, 0, 0);
    const auto raised = play(tl::ReadMode::tape, 0, 12);
    CAPTURE(fixed.focus, raised.focus);
    CHECK(raised.focus < 0.5 * fixed.focus);
}

TEST_CASE("A Motion pitch and Body sweep keeps playing inside an offline host block", "[fidelity][automation]") {
    tl::Engine engine;
    engine.setSlots(ramp(1));
    auto p = clean();
    p.set(P::readMode, static_cast<float>(tl::ReadMode::formant));
    p.set(P::motion, 1);
    p.set(P::mod1Rate, 6);
    p.set(P::mod1Depth, 1);
    p.set(P::macro1, 1);
    constexpr int length = 8192;
    for (const bool via : {false, true}) {
        tl::ModRoutes routes{};
        for (const auto id : {P::pitchShift, P::bodyShift}) {
            auto& route = routes[id == P::pitchShift ? 0u : 1u];
            route = via ? tl::makeRoute(tl::ModSource::macro1, id, 0.35f, {}, tl::ModSource::mod1)
                        : tl::makeRoute(tl::ModSource::mod1, id, 0.35f);
        }
        engine.setRoutes(routes);
        auto render = [&](int size) {
            engine.reset();
            std::vector<float> l(length);
            for (int i = 0; i < length; ++i)
                l[static_cast<std::size_t>(i)] = static_cast<float>(0.25 * std::sin(tau * 880 * i / rate));
            auto r = l;
            for (int i = 0; i < length; i += size)
                engine.process(p, {120.0, 2.0 * i / rate, true}, l.data() + i, r.data() + i, size);
            const auto& trail = engine.telemetry().trail;
            REQUIRE(trail.count >= 4);
            float pitchTravel = 0, bodyTravel = 0;
            for (std::size_t j = 1; j < trail.count; ++j) {
                pitchTravel += std::abs(trail.points[j].pitch - trail.points[j - 1].pitch);
                bodyTravel += std::abs(trail.points[j].body - trail.points[j - 1].body);
            }
            CAPTURE(size, via, pitchTravel, bodyTravel);
            CHECK(pitchTravel > 0.1f);
            CHECK(bodyTravel > 0.1f);
            return l;
        };
        const auto small = render(32);
        const auto offline = render(length);
        float difference = 0.0f;
        for (std::size_t j = 0; j < small.size(); ++j)
            difference = std::max(difference, std::abs(small[j] - offline[j]));
        CAPTURE(via, difference);
        CHECK(difference < 0.0001f);
    }
}

TEST_CASE("Switching between Tape and pitched grains starts on the outgoing signal", "[fidelity][automation]") {
    tl::Engine engine;
    engine.setSlots(ramp(1));
    engine.setRoutes({});
    constexpr int step = 16012;
    for (const auto mode : {tl::ReadMode::tape, tl::ReadMode::syncPitch, tl::ReadMode::formant}) {
        const auto render = [&](bool change) {
            engine.reset();
            auto p = clean();
            p.set(P::pitchShift, -7);
            p.set(P::readMode, static_cast<float>(mode));
            std::vector<float> l(step + 1024);
            for (std::size_t i = 0; i < l.size(); ++i)
                l[i] = static_cast<float>(0.25 * std::sin(tau * 733 * static_cast<double>(i) / rate));
            auto r = l;
            engine.process(p, {120, 0, true}, l.data(), r.data(), step);
            if (change)
                p.set(P::readMode, mode == tl::ReadMode::tape ? 1.0f : 0.0f);
            engine.process(p, {120, 2.0 * step / rate, true}, l.data() + step, r.data() + step, 1024);
            return l;
        };
        const auto before = render(false);
        const auto changed = render(true);
        const auto start = static_cast<std::size_t>(step + engine.latencySamples());
        CAPTURE(mode);
        CHECK(std::abs(changed[start] - before[start]) < 0.005f);
        float moved = 0;
        for (std::size_t i = start + 400; i < before.size(); ++i)
            moved = std::max(moved, std::abs(changed[i] - before[i]));
        CHECK(moved > 0.25f);
    }
}

TEST_CASE("The first percent of Shimmer above centre fades in from silence", "[fidelity][automation]") {
    tl::Engine engine;
    engine.setSlots(ramp(1));
    engine.setRoutes({});
    auto p = clean();
    p.set(P::readMode, 1);
    const auto render = [&](float shimmer) {
        engine.reset();
        p.set(P::grainDensity, shimmer);
        std::vector<float> l(12000);
        for (std::size_t i = 0; i < l.size(); ++i)
            l[i] = static_cast<float>(0.25 * std::sin(tau * 440 * static_cast<double>(i) / rate));
        auto r = l;
        engine.process(p, {120, 0, true}, l.data(), r.data(), static_cast<int>(l.size()));
        return l;
    };
    const auto base = render(0.5f);
    const auto peak = [&](float position) {
        const auto signal = render(position);
        float difference = 0.0f;
        for (std::size_t i = 5000; i < signal.size(); ++i)
            difference = std::max(difference, std::abs(signal[i] - base[i]));
        return difference;
    };
    const float low = peak(0.51f);
    CHECK(low > 0.0001f);
    CHECK(low < 0.003f);
    CHECK(peak(1) > 0.05f);
}

TEST_CASE("Clean mode switches cannot add a shimmer that neither endpoint plays", "[fidelity][automation]") {
    tl::Engine engine;
    engine.setSlots(ramp(1));
    engine.setRoutes({});
    auto p = clean();
    constexpr int step = 4800;
    std::vector<float> l(step * 6);
    for (std::size_t i = 0; i < l.size(); ++i)
        l[i] = static_cast<float>(0.2 * std::sin(tau * 784 * static_cast<double>(i) / rate));
    auto r = l;
    const auto input = l;
    for (int i = 0; i < 6; ++i) {
        p.set(P::readMode, static_cast<float>(i % 3));
        engine.process(p, {120, 2.0 * i * step / rate, true}, l.data() + step * i, r.data() + step * i, step);
    }
    float peak = 0.0f;
    const auto latency = static_cast<std::size_t>(engine.latencySamples());
    for (std::size_t i = latency; i < l.size(); ++i)
        peak = std::max(peak, std::abs(l[i] - input[i - latency]));
    CHECK(peak < 1.0e-6f);
}

TEST_CASE("A reset invalidates every tape before a matching delayed head can reach old audio", "[fidelity][recall]") {
    tl::Engine engine;
    engine.setRoutes({});
    auto bank = ramp(1);
    bank[0].timeCurve.points[0].y = bank[0].timeCurve.points[1].y = 0.5f;
    engine.setSlots(bank);
    auto p = clean();
    constexpr int block = 8192;
    for (int mode = 0; mode < 4; ++mode) {
        for (const bool split : {true, false}) {
            std::vector<float> l(block, 0.25f), r = l;
            engine.process(p, {120, 0, true}, l.data(), r.data(), block);
            engine.clearAudio();
            p.set(P::multiband, split ? 1.0f : 0.0f);
            p.set(P::readMode, static_cast<float>(mode));
            p.set(P::pitchShift, -5);
            p.set(P::bodyShift, 3);
            p.set(P::airReturn, 1);
            for (auto& x : l)
                x = 0.0f;
            r = l;
            engine.process(p, {120, 0, true}, l.data(), r.data(), block);
            CAPTURE(mode, split);
            CHECK(std::all_of(l.begin(), l.end(), [](float x) { return x == 0.0f; }));
            CHECK(std::all_of(r.begin(), r.end(), [](float x) { return x == 0.0f; }));
        }
    }
}

TEST_CASE("A closed fader never bleeds when enabling or disabling the split", "[fidelity][bands]") {
    tl::Engine engine;
    engine.setRoutes({});
    auto slots = ramp(1);
    slots[0].gateCurve.points[0].y = -1.0f;
    engine.setSlots(slots);
    auto p = clean();
    p.set(P::gateDepth, 1.0f);
    p.set(P::gateSmooth, 40.0f);
    for (const bool split : {true, false}) {
        p.set(P::multiband, split ? 1.0f : 0.0f);
        engine.reset();
        std::vector<float> l(rate, 0.25f), r = l;
        engine.process(p, {120, 0, true}, l.data(), r.data(), rate);
        p.set(P::multiband, split ? 0.0f : 1.0f);
        l.assign(2400, 0.25f);
        r = l;
        engine.process(p, {120, 2, true}, l.data(), r.data(), 2400);
        float peak = 0.0f;
        for (const float v : l)
            peak = std::max(peak, std::abs(v));
        CAPTURE(split, peak);
        CHECK(peak < 1.e-6f);
    }
}

TEST_CASE("Filter and drive automation fade the highest octave in and out without a level jump",
          "[fidelity][automation]") {
    tl::Engine engine;
    engine.setSlots(ramp(1));
    engine.setRoutes({});
    for (const int quality : {2, 4, 8}) {
        engine.prepare(rate, quality);
        auto p = clean();
        constexpr int size = 2048;
        std::vector<float> l(3 * size);
        for (std::size_t i = 0; i < l.size(); ++i)
            l[i] = (i % 2 == 0) ? 0.25f : -0.25f;
        auto r = l;
        for (int i = 0; i < 3; ++i) {
            p.set(P::drive, i == 1 ? 0.001f : 0.0f);
            engine.process(p, {120, 2.0 * i * size / rate, true}, l.data() + i * size, r.data() + i * size, size);
        }
        float jump = 0;
        for (std::size_t i = size; i < l.size(); ++i)
            jump = std::max(jump, std::abs(std::abs(l[i]) - std::abs(l[i - 1])));
        CAPTURE(quality, jump);
        CHECK(jump < 0.005f);
        CHECK(std::abs(l.back()) == 0.25f);
    }
}

TEST_CASE("The bright Air response follows the actual moving cutoff inside a 3 ms ramp", "[fidelity][air][truth]") {
    tl::Engine engine;
    engine.setSlots(ramp(0.5));
    engine.setRoutes({});
    auto p = clean();
    p.set(P::airEdge, 1000);
    p.set(P::airReturn, 1);
    std::array<float, 32> l{}, r{};
    engine.process(p, {120, 0, true}, l.data(), r.data(), 32);
    p.set(P::airEdge, 16000);
    const double a = std::tan(0.5 * tau * 1000.0 / rate);
    const double b = std::tan(0.5 * tau * 16000.0 / rate);
    for (int block = 1; block <= 5; ++block) {
        engine.process(p, {120, block / 750.0, true}, l.data(), r.data(), 32);
        const double expected = 2.0 * rate * std::atan(a + (b - a) * std::min(1.0, block * 32 / 144.0)) / tau;
        CHECK(std::abs(engine.telemetry().airHz - expected) < 0.01);
    }
}
