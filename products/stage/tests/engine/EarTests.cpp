// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the ear says about sounds whose answer is known: tones, noise, clicks and silence, at every rate a host uses.
#include "st/ear.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <numbers>
#include <vector>

namespace {
using st::Ear;
using st::Heard;

struct Listener {
    explicit Listener(double sampleRate) : rate(sampleRate), ear(std::make_unique<Ear>()) { ear->prepare(rate); }

    // Plays `signal(seconds)` for `seconds` in blocks of 256 and returns each new analysis frame, with the time it
    // came.
    std::vector<std::pair<double, Heard>> play(double seconds, const std::function<double(double)>& signal) {
        std::vector<std::pair<double, Heard>> frames;
        std::vector<float> block(256);
        const auto total = static_cast<long>(seconds * rate);
        for (long at = 0; at < total; at += 256) {
            for (std::size_t i = 0; i < block.size(); ++i)
                block[i] = static_cast<float>(signal(static_cast<double>(time++) / rate));
            const auto before = ear->heard().frame;
            ear->listen(settings, block.data(), block.data(), static_cast<int>(block.size()));
            if (ear->heard().frame != before)
                frames.emplace_back(static_cast<double>(time) / rate, ear->heard());
        }
        return frames;
    }

    double rate;
    std::unique_ptr<Ear> ear;
    Ear::Settings settings{};
    long time = 0;
};

auto sine(double hz, double amplitude) {
    return [=](double t) { return amplitude * std::sin(2.0 * std::numbers::pi * hz * t); };
}

// A repeatable white noise, uniform over -amplitude..amplitude.
auto noise(double amplitude) {
    return [amplitude, state = 0x2545F491u](double) mutable {
        state = state * 1664525u + 1013904223u;
        return amplitude * (static_cast<double>(state) / 2147483648.0 - 1.0);
    };
}
} // namespace

TEST_CASE("A frame comes about every 11 ms at every rate", "[ear]") {
    const double rate = GENERATE(44100.0, 48000.0, 96000.0, 192000.0);
    Listener listener(rate);
    const auto frames = listener.play(1.0, sine(440.0, 0.5));
    CAPTURE(rate, frames.size());
    CHECK(frames.size() >= 84);
    CHECK(frames.size() <= 96);
}

TEST_CASE("A steady tone reads its own pitch", "[ear][pitch]") {
    const double rate = GENERATE(44100.0, 48000.0, 96000.0);
    // The low end of a drum and bass sub up to a lead: MIDI 28 (E1, 41 Hz) to 81 (A5, 880 Hz).
    const double note = GENERATE(28.0, 33.0, 45.0, 57.5, 69.0, 81.0);
    Listener listener(rate);
    const auto heard = listener.play(0.5, sine(440.0 * std::exp2((note - 69.0) / 12.0), 0.5)).back().second;
    CAPTURE(rate, note, heard.pitch);
    CHECK(std::abs(static_cast<double>(heard.pitch) - note) < 0.25);
}

TEST_CASE("A saw reads its fundamental, not a harmonic or an octave below", "[ear][pitch]") {
    const double hz = GENERATE(55.0, 110.0, 220.0, 440.0);
    Listener listener(48000.0);
    const auto heard = listener
                           .play(0.5,
                                 [hz](double t) {
                                     double x = 0.0;
                                     for (int k = 1; k * hz < 12000.0; ++k)
                                         x += std::sin(2.0 * std::numbers::pi * hz * k * t) / k;
                                     return 0.3 * x;
                                 })
                           .back()
                           .second;
    CAPTURE(hz, heard.pitch);
    CHECK(std::abs(static_cast<double>(heard.pitch) - (69.0 + 12.0 * std::log2(hz / 440.0))) < 0.25);
}

TEST_CASE("Noise has no pitch and reads noisy; a tone reads clean", "[ear]") {
    Listener hiss(48000.0), tone(48000.0);
    const auto noisy = hiss.play(1.0, noise(0.5));
    const auto clean = tone.play(1.0, sine(440.0, 0.5)).back().second;
    int pitched = 0;
    for (const auto& [at, heard] : noisy)
        pitched += heard.pitch >= 0.0f ? 1 : 0;
    CAPTURE(noisy.back().second.noise, clean.noise, pitched);
    CHECK(pitched <= static_cast<int>(noisy.size()) / 20);
    CHECK(noisy.back().second.noise > 0.8f);
    CHECK(clean.noise < 0.2f);
}

TEST_CASE("Brightness rises with frequency across its range", "[ear]") {
    float last = -1.0f;
    for (const double hz : {150.0, 400.0, 1000.0, 2500.0, 7000.0}) {
        Listener listener(48000.0);
        const auto heard = listener.play(0.4, sine(hz, 0.5)).back().second;
        CAPTURE(hz, heard.bright, last);
        CHECK(heard.bright > last + 0.1f);
        last = heard.bright;
    }
}

TEST_CASE("Low, Mid and High each hear their own side of the splits", "[ear]") {
    const auto at = [](double hz) {
        Listener listener(48000.0);
        return listener.play(1.0, sine(hz, 0.5)).back().second;
    };
    const auto sub = at(60.0), body = at(800.0), air = at(7000.0);
    CHECK(sub.low > 0.7f);
    CHECK(sub.high < 0.05f);
    CHECK(body.mid > 0.7f);
    CHECK(body.low < 0.05f);
    CHECK(air.high > 0.7f);
    CHECK(air.low < 0.05f);
}

TEST_CASE("A full-scale tone lights its own band of the spectrum to the top", "[ear]") {
    for (const double hz : {60.0, 440.0, 5000.0}) {
        Listener listener(48000.0);
        const auto heard = listener.play(0.4, sine(hz, 1.0)).back().second;
        const auto top = std::max_element(heard.spectrum.begin(), heard.spectrum.end());
        const double unit = std::log2(hz / 30.0) / std::log2(16000.0 / 30.0);
        CAPTURE(hz, *top, top - heard.spectrum.begin());
        CHECK(*top == Catch::Approx(1.0f).margin(0.02));
        CHECK(std::abs(static_cast<double>(top - heard.spectrum.begin()) - unit * 64.0) < 2.0);
    }
}

TEST_CASE("Sens moves what is heard by its own decibels", "[ear]") {
    Listener plain(48000.0), raised(48000.0);
    raised.settings.gain = 3.981072f; // +12 dB
    const auto quiet = plain.play(0.5, sine(440.0, 0.1)).back().second;
    const auto loud = raised.play(0.5, sine(440.0, 0.1)).back().second;
    CHECK(loud.level - quiet.level == Catch::Approx(12.0 / 36.0).margin(0.01));
}

TEST_CASE("Each hit is one onset, heard within a video frame and a half", "[ear][onset]") {
    const double rate = GENERATE(44100.0, 48000.0, 96000.0);
    Listener listener(rate);
    // A decaying noise burst every 0.4 s over a quiet held tone, from 0.5 s.
    auto hiss = noise(1.0);
    const auto frames = listener.play(4.5, [&hiss](double t) mutable {
        const double since = t < 0.5 ? 1.0 : std::fmod(t - 0.5, 0.4);
        return 0.02 * std::sin(2.0 * std::numbers::pi * 110.0 * t) + 0.5 * std::exp(-since * 40.0) * hiss(t);
    });
    std::vector<double> hits;
    float before = 0.0f;
    for (const auto& [at, heard] : frames) {
        if (at > 0.4 && heard.onset > before + 0.2f)
            hits.push_back(at);
        before = heard.onset;
    }
    CAPTURE(rate, hits.size());
    REQUIRE(hits.size() == 10);
    for (std::size_t i = 0; i < hits.size(); ++i) {
        const double late = hits[i] - (0.5 + 0.4 * static_cast<double>(i));
        CAPTURE(i, late);
        CHECK(late >= 0.0);
        CHECK(late < 0.025);
    }
}

TEST_CASE("A steady tone or steady noise fires no onset once it has begun", "[ear][onset]") {
    for (const bool noisy : {false, true}) {
        Listener listener(48000.0);
        auto hiss = noise(0.5);
        const auto frames = listener.play(4.0, [&](double t) mutable { return noisy ? hiss(t) : sine(220.0, 0.5)(t); });
        int fired = 0;
        float before = 1.0f;
        for (const auto& [at, heard] : frames) {
            fired += at > 0.5 && heard.onset > before + 0.2f ? 1 : 0;
            before = heard.onset;
        }
        CAPTURE(noisy);
        CHECK(fired == 0);
    }
}

TEST_CASE("An attack that builds over 80 ms is one onset", "[ear][onset]") {
    Listener listener(48000.0);
    auto hiss = noise(1.0);
    // From -72 dB to full scale, 9 dB a frame, then held.
    const auto frames = listener.play(2.0, [&hiss](double t) mutable {
        const double up = std::clamp((t - 1.0) / 0.080, 0.0, 1.0);
        return hiss(t) * std::pow(10.0, (up - 1.0) * 72.0 / 20.0);
    });
    int fired = 0;
    float before = 0.0f;
    for (const auto& [at, heard] : frames) {
        fired += at > 0.9 && heard.onset > before + 0.02f ? 1 : 0;
        before = heard.onset;
    }
    CHECK(fired == 1);
}

TEST_CASE("A roll fires on every stroke, and steady hiss on none, even at the lowest threshold", "[ear][onset]") {
    const bool roll = GENERATE(true, false);
    Listener listener(48000.0);
    listener.settings.threshold = 0.0f;
    auto hiss = noise(0.5);
    // Thirty-seconds at 100 BPM: 13.3 strokes a second.
    const auto frames = listener.play(4.0, [&hiss, roll](double t) mutable {
        return hiss(t) * (roll ? std::exp(-std::fmod(t, 0.075) * 60.0) : 1.0);
    });
    int fired = 0;
    float before = 1.0f;
    for (const auto& [at, heard] : frames) {
        fired += at > 1.0 && heard.onset > before + 0.02f ? 1 : 0;
        before = heard.onset;
    }
    CAPTURE(roll, fired);
    CHECK((roll ? fired >= 38 && fired <= 41 : fired == 0));
}

TEST_CASE("A sound that cancels in mono is still heard", "[ear]") {
    auto ear = std::make_unique<Ear>();
    ear->prepare(48000.0);
    std::vector<float> l(48000), r(48000);
    for (std::size_t i = 0; i < l.size(); ++i)
        r[i] = -(l[i] = static_cast<float>(sine(440.0, 0.5)(static_cast<double>(i) / 48000.0)));
    ear->listen({}, l.data(), r.data(), 48000);
    CHECK(ear->heard().level > 0.8f);
}

TEST_CASE("Silence falls to nothing and has no pitch", "[ear]") {
    Listener listener(48000.0);
    listener.play(0.5, sine(440.0, 0.5));
    const auto heard = listener.play(3.0, [](double) { return 0.0; }).back().second;
    CHECK(heard.level < 0.001f);
    CHECK(heard.mid < 0.001f);
    CHECK(heard.pitch == st::kNoPitch);
    CHECK(*std::max_element(heard.spectrum.begin(), heard.spectrum.end()) == 0.0f);
}

TEST_CASE("A block that is not a number leaves the ear working", "[ear]") {
    Listener listener(48000.0);
    listener.play(0.2, [](double) { return std::nan(""); });
    const auto heard = listener.play(0.5, sine(440.0, 0.5)).back().second;
    CHECK(std::abs(heard.pitch - 69.0f) < 0.25f);
    CHECK(std::isfinite(heard.level));
}

TEST_CASE("The same sound reads the same however the host cuts its blocks", "[ear]") {
    const auto run = [](int size) {
        auto ear = std::make_unique<Ear>();
        ear->prepare(48000.0);
        std::vector<float> all(48000);
        auto hiss = noise(0.3);
        for (std::size_t i = 0; i < all.size(); ++i)
            all[i] = static_cast<float>(hiss(0.0) * std::exp(-std::fmod(static_cast<double>(i), 12000.0) / 3000.0));
        for (std::size_t at = 0; at < all.size(); at += static_cast<std::size_t>(size))
            ear->listen({}, all.data() + at, all.data() + at,
                        static_cast<int>(std::min(all.size() - at, static_cast<std::size_t>(size))));
        return ear->heard();
    };
    const auto one = run(1), odd = run(333), big = run(4096);
    CHECK(one.frame == odd.frame);
    CHECK(one.level == odd.level);
    CHECK(one.spectrum == odd.spectrum);
    CHECK(one.onset == big.onset);
    CHECK(one.pitch == big.pitch);
}
