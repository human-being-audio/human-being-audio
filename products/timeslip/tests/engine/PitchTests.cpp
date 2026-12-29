// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/engine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

namespace {
using P = tl::ParamId;
constexpr double tau = 2.0 * std::numbers::pi;
constexpr int rate = 48000;

tl::Params pitch(float semitones, float size = 42.0f) {
    auto p = tl::Params::defaults();
    p.set(P::limit, 0);
    p.set(P::platterInertia, 0);
    p.set(P::readMode, 1);
    p.set(P::grainSize, size);
    p.set(P::pitchShift, semitones);
    return p;
}

tl::SlotBank straight() {
    auto bank = tl::defaultSlotBank();
    bank[0] = tl::makeSlot("Flat", tl::TimeMove::clean);
    return bank;
}

double amplitude(const std::vector<float>& audio, int sampleRate, double hz) {
    double re = 0.0, im = 0.0;
    const auto first = audio.size() / 2;
    for (std::size_t j = first; j < audio.size(); ++j) {
        const double phase = tau * hz * static_cast<double>(j) / sampleRate;
        re += audio[j] * std::cos(phase);
        im += audio[j] * std::sin(phase);
    }
    return 2.0 * std::hypot(re, im) / static_cast<double>(audio.size() - first);
}
} // namespace

TEST_CASE("A whole bass cycle stays in reach at high sample rates and short grains hold the top end", "[pitch][lock]") {
    tl::Engine engine;
    struct Tone {
        int sr, hz, st, ms;
    };
    for (auto [sr, hz, st, ms] : std::array<Tone, 6>{{{44100, 40, -12, 12},
                                                      {48000, 8552, -24, 12},
                                                      {48000, 997, -12, 42},
                                                      {96000, 40, -12, 42},
                                                      {192000, 55, 24, 42},
                                                      {192000, 40, -12, 140}}}) {
        engine.prepare(sr, 4);
        engine.setRoutes({});
        engine.setSlots(straight());
        auto p = pitch(static_cast<float>(st), static_cast<float>(ms));
        std::vector<float> l(static_cast<std::size_t>(sr));
        for (std::size_t i = 0; i < l.size(); ++i)
            l[i] = static_cast<float>(0.2 * std::sin(tau * hz * static_cast<double>(i) / sr));
        auto r = l;
        engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), sr);
        const double level = amplitude(l, sr, hz * std::exp2(st / 12.0));
        CAPTURE(sr, hz, st, ms, level);
        CHECK(std::abs(level - 0.2) < 0.002);
        CHECK(l == r);
    }
}

TEST_CASE("Pitch moves a note without speeding up or slowing down its vibrato", "[pitch][vibrato]") {
    tl::Engine engine;
    struct Motion {
        int sr, semitones;
        double root;
    };
    for (auto [sr, st, root] : std::array<Motion, 5>{
             {{44100, 7, 220.0}, {48000, 12, 220.0}, {48000, -12, 110.0}, {96000, 12, 440.0}, {192000, -12, 220.0}}}) {
        engine.prepare(sr, 4);
        engine.setRoutes({});
        engine.setSlots(straight());
        constexpr double depth = 40.0, vibrato = 5.0;
        const double target = root * std::exp2(st / 12.0);
        std::vector<float> l(static_cast<std::size_t>(sr * 7 / 5));
        double phase = 0.0;
        for (std::size_t i = 0; i < l.size(); ++i) {
            const double cents = depth * std::sin(tau * vibrato * static_cast<double>(i) / sr);
            phase += tau * root * std::exp2(cents / 1200.0) / sr;
            l[i] =
                static_cast<float>(0.13 * (std::sin(phase) + 0.28 * std::sin(2 * phase) + 0.19 * std::sin(3 * phase)));
        }
        auto r = l;
        engine.process(pitch(static_cast<float>(st)), {120.0, 0.0, true}, l.data(), r.data(),
                       static_cast<int>(l.size()));

        // Measure pitch once per cycle. A correct average note alone misses a change in vibrato rate.
        double last = 0.0, sine = 0.0, cosine = 0.0;
        int cycles = 0;
        for (std::size_t i = static_cast<std::size_t>(sr * 2 / 5); i < l.size(); ++i) {
            if (l[i - 1] >= 0.0f || l[i] < 0.0f)
                continue;
            const double at = (static_cast<double>(i) - l[i] / (l[i] - l[i - 1])) / sr;
            if (last > 0.0) {
                const double cents = -1200.0 * std::log2(target * (at - last));
                const double angle = tau * vibrato * (at + last) * 0.5;
                sine += cents * std::sin(angle);
                cosine += cents * std::cos(angle);
                ++cycles;
            }
            last = at;
        }
        CAPTURE(sr, st, root, cycles);
        REQUIRE(std::abs(cycles - target) < 3.0);
        const double measured = 2.0 * std::hypot(sine, cosine) / cycles;
        CAPTURE(measured);
        CHECK(std::abs(measured - depth) < 0.2 * depth);
        CHECK(2.0 * sine / cycles > 0.55 * depth);
    }
}

TEST_CASE("A pitched chord keeps all three notes even when the shared period is longer than a grain", "[pitch][lock]") {
    tl::Engine engine;
    engine.setRoutes({});
    engine.setSlots(straight());
    constexpr std::array<int, 3> notes{80, 100, 120};
    for (int st : {-12, 12, 24}) {
        engine.reset();
        auto p = pitch(static_cast<float>(st));
        std::vector<float> l(rate);
        for (std::size_t i = 0; i < l.size(); ++i)
            for (int note : notes)
                l[i] += static_cast<float>(0.12 * std::sin(tau * note * static_cast<double>(i) / rate));
        auto r = l;
        engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), rate);
        for (int note : notes) {
            const double level = amplitude(l, rate, note * std::exp2(st / 12.0));
            CAPTURE(note, st, level);
            CHECK(std::abs(level - 0.12) < 0.006);
        }
    }
}

TEST_CASE("Live pitch catches a short strike over a held bass note without replaying it a cycle late", "[pitch][hit]") {
    tl::Engine engine;
    engine.setRoutes({});
    engine.setSlots(straight());
    constexpr int spacing = 13833, start = rate / 3, strikes = 4, half = 115;
    constexpr int length = start + strikes * spacing;
    std::vector<float> dry(length);
    for (std::size_t n = 0; n < dry.size(); ++n)
        dry[n] = static_cast<float>(0.13 * std::sin(tau * 40 * static_cast<double>(n) / rate));
    for (int j = 0; j < strikes; ++j)
        for (int k = -half; k <= half; ++k) {
            const double t = tau * k / rate;
            const double hit = std::cos(2800 * t) + 0.4 * std::sin(1933 * t);
            dry[static_cast<std::size_t>(start + j * spacing + k)] +=
                static_cast<float>(0.12 * hit * (1.0 + std::cos(tau * k / (2 * half))));
        }
    for (int st : {-12, 1, 7, 12, 24}) {
        engine.reset();
        auto p = pitch(static_cast<float>(st));
        auto l = dry, r = dry;
        engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), length);
        // A second difference separates the attack from the much slower bass oscillation.
        const double gain = 2.0 - 2.0 * std::cos(tau * 2800 * std::exp2(st / 12.0) / rate);
        for (int j = 0; j < strikes; ++j) {
            const int at = start + j * spacing + engine.latencySamples();
            double early = 0.0, late = 0.0;
            for (int k = -rate / 250; k < rate / 8; ++k) {
                const auto n = static_cast<std::size_t>(at + k);
                const double peak = std::abs(l[n - 1] - 2.0 * l[n] + l[n + 1]) / gain;
                auto& group = k < rate / 80 ? early : late;
                group = std::max(group, peak);
            }
            CAPTURE(st, j, early, late);
            CHECK(early > 0.08);
            CHECK(late < 0.06);
        }
    }
}

TEST_CASE("Both grain clocks rejoin after Stereo Slip or Flutter is released", "[pitch][link]") {
    tl::Engine engine;
    engine.setRoutes({});
    auto bank = straight();
    auto& path = bank[0].timeCurve;
    path = {};
    hba::dsp::addPoint(path, {0.0f, 1.0f, 0.0f, hba::dsp::Segment::line});
    hba::dsp::addPoint(path, {0.75f, 0.84f, 0.0f, hba::dsp::Segment::line});
    engine.setSlots(bank);
    constexpr int change = rate / 8;
    for (auto id : {P::stereoSlip, P::tapeFlutter}) {
        engine.reset();
        auto p = pitch(-12);
        p.set(P::cycleLen, 4);
        p.set(id, id == P::stereoSlip ? 0.035f : 1.f);
        std::vector<float> l(rate);
        for (std::size_t i = 0; i < l.size(); ++i) {
            const double t = tau * static_cast<double>(i) / rate;
            l[i] = static_cast<float>(0.12 * std::sin(317 * t) + 0.07 * std::sin(823 * t));
        }
        auto r = l;
        engine.process(p, {120., 0., true}, l.data(), r.data(), change);
        p.set(id, 0.f);
        engine.process(p, {120., 2. * change / rate, true}, l.data() + change, r.data() + change, rate - change);
        float before = 0.f, after = 0.f;
        for (std::size_t i = 0; i < l.size(); ++i) {
            if (i < change)
                before = std::max(before, std::abs(l[i] - r[i]));
            if (i >= rate / 2)
                after = std::max(after, std::abs(l[i] - r[i]));
        }
        CAPTURE(id, before, after);
        CHECK(before > 0.01f);
        CHECK(after < 1.e-6f);
    }
}

TEST_CASE("Tape Hit follows a delayed or reversed head through a shut gate and decays inside an offline block",
          "[tapehit]") {
    using S = tl::ModSource;
    tl::Engine engine;
    tl::ModRoutes routes{};
    routes[0] = tl::makeRoute(S::tapeHit, P::airEdge, -0.25f);
    routes[1] = tl::makeRoute(S::macro1, P::tilt, 0.5f, {}, S::tapeHit);
    engine.setRoutes(routes);
    auto p = pitch(0);
    p.set(P::readMode, 0);
    p.set(P::cycleLen, 1);
    p.set(P::macro1, 1.0f);
    p.set(P::gateDepth, 1.0f);
    constexpr int cycle = rate / 2;
    const auto value = [&](P id) { return engine.telemetry().played[static_cast<std::size_t>(id)]; };
    const auto hit = [&] { return engine.telemetry().source[static_cast<std::size_t>(S::tapeHit)]; };
    for (bool reverse : {false, true}) {
        for (int tail : {48, 180}) {
            CAPTURE(reverse, tail);
            auto bank = straight();
            auto& path = bank[0].timeCurve;
            path = {};
            hba::dsp::addPoint(path, {0.f, reverse ? 1.f : 0.75f, 0.f, hba::dsp::Segment::line});
            if (reverse)
                hba::dsp::addPoint(path, {0.25f, 0.f, 0.f, hba::dsp::Segment::hold});
            auto& gate = bank[0].gateCurve;
            gate = {};
            hba::dsp::addPoint(gate, {0.f, -1.f, 0.f, hba::dsp::Segment::hold});
            engine.setSlots(bank);
            engine.reset();
            p.set(P::hitTail, static_cast<float>(tail));
            const int source = reverse ? cycle - 2300 : 2100;
            const int arrives = reverse ? cycle + 2300 : source + 3000;
            const int duration = tail * rate / 1000;
            // After the reverse quarter, the flat path plays the same attack again going forward.
            const int returns = reverse ? source + cycle / 2 : arrives;
            std::vector<float> l(static_cast<std::size_t>(returns + duration + 160)), r(l.size());
            r[static_cast<std::size_t>(source)] = 0.7f;
            int start = 0;
            const auto runTo = [&](int end) {
                engine.process(p, {120., 2. * start / rate, true}, l.data() + start, r.data() + start, end - start);
                start = end;
            };
            runTo(arrives - 1);
            CHECK(hit() == 0.f);
            runTo(arrives + 64);
            CHECK(hit() > 0.93f);
            CHECK(value(P::airEdge) < 4300.0f);
            CHECK(value(P::tilt) > 5.f);
            runTo(arrives + duration / 2);
            CHECK(std::abs(hit() - 0.25f) < 0.02f);
            if (reverse) {
                runTo(returns - 1);
                const double remaining = std::max(0.0, 1.0 - static_cast<double>(returns - arrives) / duration);
                CHECK(std::abs(hit() - remaining * remaining) < 0.01);
                runTo(returns + 64);
                CHECK(hit() > 0.93f);
                CHECK(value(P::tilt) > 5.0f);
            }
            runTo(returns + duration + 96);
            CHECK(hit() == 0.f);
            CHECK(value(P::tilt) == 0.f);
            CHECK(std::all_of(r.begin(), r.end(), [](float x) { return std::abs(x) < 0.00001f; }));
        }
    }
}

TEST_CASE("Tape Hit traverses single sample boundaries once in each direction and forgets the previous take",
          "[tapehit]") {
    tl::TapeHits tape;
    tape.prepare(65536, 48000);
    for (int n = 0; n <= 70000; ++n)
        tape.push(n == 68000 ? 0.6 : 0.0, 0.0);
    CHECK(tape.crossed(2000., 1.));
    CHECK_FALSE(tape.crossed(1999., 1.));
    CHECK(tape.crossed(2000., -1.));
    CHECK_FALSE(tape.crossed(2001., -1.));
    CHECK_FALSE(tape.crossed(2000., 0.));
    CHECK_FALSE(tape.contains(2000.1, 3000.));
    CHECK_FALSE(tape.contains(1200., 1999.9));
    CHECK(tape.contains(2000., 2000.));
    tape.clear();
    for (int n = 0; n < 1200; ++n)
        tape.push(n == 0 ? 0.1 : n >= 1152 ? 0.5 : 0.0, 0.);
    CHECK_FALSE(tape.contains(0., 48.));
    CHECK(tape.contains(1199., 1199.));
    tape.clear();
    for (int n = 0; n < 70001; ++n)
        tape.push(0., 0.);
    CHECK_FALSE(tape.contains(0., 65530.));
}

TEST_CASE("Reset and bypass silence Tape Hit and drop every stored attack", "[tapehit]") {
    tl::Engine e;
    e.setRoutes({});
    e.setSlots(straight());
    auto p = pitch(12.f);
    for (bool bypass : {false, true}) {
        std::array<float, 512> l{}, r{};
        l[3] = 0.75f;
        const auto source = static_cast<std::size_t>(tl::ModSource::tapeHit);
        e.process(p, {120., 0., true}, l.data(), r.data(), 64);
        e.process(p, {120., 128. / rate, true}, l.data() + 64, r.data() + 64, 448);
        const double remaining = 1.0 - (511 - 3) / (0.180 * rate);
        CHECK(std::abs(e.telemetry().source[source] - remaining * remaining) < 1.0e-6);
        if (bypass)
            e.clearAudio();
        else
            e.reset();
        CHECK(e.telemetry().source[source] == 0.f);
        const auto& history = e.telemetry().tapeHit;
        CHECK(std::all_of(history.begin(), history.end(), [](float v) { return v == 0.f; }));
        l = {};
        r = {};
        e.process(p, {120., 0., true}, l.data(), r.data(), 512);
        CHECK(std::all_of(l.begin(), l.end(), [](float x) { return x == 0.f; }));
    }
}

TEST_CASE("A formant learnt on a high note cannot swell the next low strike", "[pitch][body]") {
    for (int sampleRate : {44100, 48000, 96000}) {
        for (int shift : {-12, 12}) {
            CAPTURE(sampleRate, shift);
            tl::Body body;
            body.prepare(sampleRate);
            double peak = 0.0, level = 0.0, power = 0.0, dry = 0.0, stereoError = 0.0;
            for (int i = -sampleRate / 4; i < sampleRate / 20; ++i) {
                const double t = static_cast<double>(i) / sampleRate;
                const double carrier = shift > 0 ? 6000.0 : 2000.0;
                const double x =
                    i < 0 ? 0.075 * std::sin(tau * carrier * t)
                          : 0.3 * std::sin(tau * 1200 * t) * std::exp(-t / 0.006) * std::min(1.0, t / 0.0003);
                double l = x, r = -0.5 * x;
                body.process(l, r, shift > 0 ? 2.0 : 0.5);
                if (i >= 0) {
                    level = std::max(level, std::abs(x));
                    peak = std::max(peak, std::abs(l));
                    power += l * l;
                    dry += x * x;
                    stereoError = std::max(stereoError, std::abs(l * 0.5 + r));
                }
            }
            CHECK(peak < 1.43 * level);
            CHECK(peak > 0.70 * level);
            CHECK(power < 2.0 * dry);
            CHECK(power > 0.5 * dry);
            CHECK(stereoError < 1.0e-7);
        }
    }
}

TEST_CASE("A mono bass interval keeps two pitches through the quiet part of each beat", "[pitch][interval][mono]") {
    tl::Engine engine;
    engine.setRoutes({});
    engine.setSlots(straight());
    struct Interval {
        int root, distance, transpose;
    };
    for (auto [root, distance, transpose] :
         std::array<Interval, 5>{{{33, 2, 12}, {40, 1, 7}, {36, 2, -5}, {33, 3, -12}, {38, 1, 12}}}) {
        CAPTURE(root, distance, transpose);
        engine.reset();
        const auto hz = [](int note) { return 440.0 * std::exp2((note - 69) / 12.0); };
        const auto p = pitch(static_cast<float>(transpose));
        std::vector<float> l(rate * 3 / 2);
        for (std::size_t n = 0; n < l.size(); ++n) {
            const double t = tau * static_cast<double>(n) / rate;
            l[n] =
                static_cast<float>(0.119 * (std::sin(t * hz(root) + 0.72) + std::sin(t * hz(root + distance) + 1.74)));
        }
        auto r = l;
        engine.process(p, {120., 0., true}, l.data(), r.data(), static_cast<int>(l.size()));
        CHECK(l == r);
        const double a = hz(root + transpose);
        const double b = hz(root + distance + transpose);
        const double lower = amplitude(l, rate, a);
        const double upper = amplitude(l, rate, b);
        const double centre = amplitude(l, rate, (a + b) * 0.5);
        CAPTURE(lower, upper, centre);
        CHECK(std::abs(lower - 0.119) < 0.024);
        CHECK(std::abs(upper - 0.119) < 0.024);
        CHECK(centre < 0.040);
    }
}

TEST_CASE("Sync Pitch keeps both notes of a held interval in tune and lets the chord end", "[pitch][interval]") {
    tl::Engine engine;
    engine.prepare(rate, 4);
    engine.setRoutes({});
    engine.setSlots(straight());
    struct Interval {
        int root, distance, transpose;
    };
    for (auto [root, distance, transpose] :
         std::array<Interval, 4>{{{33, 2, -12}, {40, 4, 12}, {48, 10, 24}, {33, 2, 24}}}) {
        CAPTURE(root, distance, transpose);
        engine.reset();
        const auto frequency = [](int note) { return 440.0 * std::exp2((note - 69) / 12.0); };
        const auto p = pitch(static_cast<float>(transpose));
        std::vector<float> l(rate + rate / 5), r(l.size());
        for (int n = 0; n < rate; ++n) {
            const double t = tau * n / rate;
            const double a = 0.119 * std::sin(frequency(root) * t + 0.72);
            const double b = 0.119 * std::sin(frequency(root + distance) * t + 1.74);
            l[static_cast<std::size_t>(n)] = static_cast<float>(a + b);
            r[static_cast<std::size_t>(n)] = static_cast<float>(a - 0.85 * b);
        }
        engine.process(p, {120.0, 0.0, true}, l.data(), r.data(), static_cast<int>(l.size()));
        double peak = 0.0;
        for (std::size_t n = rate + rate / 12; n < l.size(); ++n)
            peak = std::max(peak, static_cast<double>(std::max(std::abs(l[n]), std::abs(r[n]))));
        CHECK(peak < 0.0001);
        l.resize(rate);
        r.resize(rate);
        // Recover the stereo components before measuring. Two nearly adjacent notes
        // on the same channel would otherwise bias each other's level.
        for (std::size_t n = 0; n < l.size(); ++n) {
            const float b = (l[n] - r[n]) / 1.85f;
            l[n] -= b;
            r[n] = b;
        }
        CHECK(std::abs(amplitude(l, rate, frequency(root + transpose)) - 0.119) < 0.012);
        CHECK(std::abs(amplitude(r, rate, frequency(root + distance + transpose)) - 0.119) < 0.012);
    }
}

TEST_CASE("The beat of a quieter neighbour stays two notes when transposed", "[pitch][interval][balance]") {
    tl::Engine engine;
    engine.setRoutes({});
    engine.setSlots(straight());
    for (int st : {12, 24}) {
        CAPTURE(st);
        engine.reset();
        std::vector<float> l(rate);
        for (std::size_t i = 0; i < l.size(); ++i) {
            const double t = tau * static_cast<double>(i) / rate;
            l[i] = static_cast<float>(0.185 * std::sin(144 * t + 0.61) + 0.018 * std::sin(153 * t + 2.44));
        }
        auto r = l;
        engine.process(pitch(static_cast<float>(st)), {120., 0., true}, l.data(), r.data(), rate);
        const double ratio = std::exp2(st / 12.0);
        CHECK(std::abs(amplitude(l, rate, 144 * ratio) - 0.185) < 0.01);
        CHECK(std::abs(amplitude(l, rate, 153 * ratio) - 0.018) < 0.002);
    }
}

TEST_CASE("A quiet high tone holds its pitch over a louder independent bass", "[pitch][interval]") {
    tl::Engine engine;
    engine.setRoutes({});
    engine.setSlots(straight());
    for (int st : {12, 24}) {
        CAPTURE(st);
        engine.reset();
        std::vector<float> l(rate);
        for (std::size_t n = 0; n < l.size(); ++n) {
            const double t = tau * static_cast<double>(n) / rate;
            l[n] = static_cast<float>(0.185 * std::sin(t * 144 + 0.61) + 0.075 * std::sin(t * 1133 + 2.44));
        }
        auto r = l;
        engine.process(pitch(static_cast<float>(st)), {120., 0., true}, l.data(), r.data(), rate);
        const double ratio = std::exp2(st / 12.);
        CHECK(std::abs(amplitude(l, rate, 144 * ratio) - 0.185) < 0.02);
        CHECK(std::abs(amplitude(l, rate, 1133 * ratio) - 0.075) < 0.008);
        CHECK(l == r);
    }
}

TEST_CASE("Hit Lead rises towards the recorded attack from either direction, with no warning at the live edge",
          "[tapehit][lead]") {
    tl::Engine engine;
    tl::ModRoutes routes{};
    routes[0] = tl::makeRoute(tl::ModSource::tapeHit, P::tilt, 0.5f);
    engine.setRoutes(routes);
    auto p = pitch(0);
    p.set(P::readMode, 0);
    p.set(P::cycleLen, 1);
    p.set(P::hitLead, 40.0f);
    p.set(P::hitTail, 60.0f);
    constexpr int cycle = rate / 2, lead = 40 * rate / 1000;
    for (int direction : {-1, 0, 1}) {
        CAPTURE(direction);
        auto bank = straight();
        auto& path = bank[0].timeCurve;
        path = {};
        hba::dsp::addPoint(path, {0.f, direction == 1 ? 0.75f : 1.f, 0.f, hba::dsp::Segment::line});
        if (direction < 0)
            hba::dsp::addPoint(path, {0.25f, 0.f, 0.f, hba::dsp::Segment::hold});
        engine.setSlots(bank);
        engine.reset();
        const int at = direction < 0 ? cycle - 2300 : 4100;
        const int arrives = direction < 0 ? cycle + 2300 : direction == 1 ? at + 3000 : at;
        std::vector<float> l(static_cast<std::size_t>(arrives + 1500)), r(l.size());
        r[static_cast<std::size_t>(at)] = 0.7f;
        int start = 0;
        const auto runTo = [&](int end) {
            engine.process(p, {120.0, 2.0 * start / rate, true}, l.data() + start, r.data() + start, end - start);
            start = end;
            return engine.telemetry().source[static_cast<std::size_t>(tl::ModSource::tapeHit)];
        };
        CHECK(runTo(arrives - lead) == 0.0f);
        CHECK(std::abs(runTo(arrives - lead / 2) - (direction == 0 ? 0.0f : 0.25f)) < 0.022f);
        const auto before = runTo(arrives - 1);
        if (direction == 0)
            CHECK(before == 0.0f);
        else {
            CHECK(before > 0.95f);
            CHECK(engine.telemetry().played[static_cast<std::size_t>(P::tilt)] > 5.f);
        }
        CHECK(runTo(arrives + 48) > 0.95f);
        CHECK(std::abs(runTo(arrives + 1440) - 0.25f) < 0.02f);
    }
}

TEST_CASE("Hit Lead finds the next recorded edge after seeks and wraps and shortens its rise on short delays",
          "[tapehit][lead]") {
    tl::TapeHits tape;
    constexpr int capacity = 16384;
    tape.prepare(capacity, rate);
    constexpr double duration = rate * 0.25;
    std::vector<int> marks;
    double error = 0.0;
    for (int n = 1; n < 5 * capacity; ++n) {
        const bool strike = n % 5183 == 17;
        if (strike)
            marks.push_back(n);
        tape.push(strike ? 0.6 : 0.0, 0.0);
        if (n % 53 != 0 && !strike)
            continue;
        for (double velocity : {-3.27, 0.0, 0.5, 2.0}) {
            for (double delay : {0.0, 49.875, static_cast<double>((n * 177) % capacity), capacity - 1.25}) {
                double expected = 0.0;
                if (velocity != 0.0) {
                    double time = duration;
                    for (int mark : marks) {
                        const double eta = (mark - (n - delay)) / velocity;
                        if (eta <= 0.0 || eta >= time)
                            continue;
                        time = eta;
                        const double age = n - mark;
                        expected = std::min(1.0 - time / duration, age / (age + time));
                    }
                }
                const double actual = tape.approach(delay, velocity, duration);
                error = std::max(error, std::abs(actual - expected));
            }
        }
    }
    CHECK(error < 1.e-9);
    tape.clear();
    tape.push(0.0, 0.6);
    CHECK(tape.approach(100.0, 1.0, duration) == 0.0);
    for (int n = 0; n < 50; ++n)
        tape.push(0.0, 0.0);
    CHECK(tape.approach(100.0, 1.0, duration) == 0.5);
    CHECK(tape.approach(0.0, 1.0, duration) == 0.0);
}
