// SPDX-License-Identifier: GPL-3.0-or-later
// Pitch and speed set apart (Pitch Mode's Stretch): a repeat fills its length at its pitch, a halftime bar keeps the
// break's key, hits land where the read puts them, and the cuts themselves are the ones Tape plays.
#include "AllocationCounter.h"
#include "TruthRig.h"

#include "engine/LivePlayer.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <hba/core/test/sweep.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <vector>

using namespace livecut::engine;
using namespace livecut::engine::testing;

namespace {
constexpr double kRate = 48000.0;
using Audio = std::vector<float>;

std::size_t frames(double seconds) { return static_cast<std::size_t>(std::lround(seconds * kRate)); }

Audio sine(double hz, double seconds) {
    Audio x(frames(seconds));
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = static_cast<float>(.5 * std::sin(2 * std::numbers::pi * hz * static_cast<double>(i) / kRate));
    return x;
}

Cut cutOf(double seconds, CutRead read, float cents = 0) {
    Cut cut;
    cut.units = seconds;
    cut.read = read;
    cut.cents = cents;
    return cut;
}

std::unique_ptr<LivePlayer> playerFor(const std::vector<Cut>& cuts) {
    auto player = std::make_unique<LivePlayer>();
    player->prepare(static_cast<int>(8 * kRate), 0, kRate);
    player->setCrossfadeBoundaries(true);
    player->startBlock(cuts, kRate);
    return player;
}

Audio play(LivePlayer& player, const Audio& in, std::size_t count) {
    Audio out(count);
    const AllocationCounter allocations;
    for (std::size_t i = 0; i < count; ++i) {
        out[i] = in[i % in.size()];
        auto right = out[i];
        player.process(out[i], right);
    }
    REQUIRE(allocations.count() == 0);
    REQUIRE_FALSE(player.hasSourceError());
    return out;
}

double rms(const Audio& x, std::size_t from, std::size_t to) {
    double sum = 0;
    for (auto i = from; i < to; ++i)
        sum += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    return std::sqrt(sum / static_cast<double>(to - from));
}

double decibels(double ratio) { return 20 * std::log10(std::max(ratio, 1e-9)); }

// How much of x[from, to) one tone near `hz` leaves over, in dB under it, and how far it is from `hz` in cents.
struct Tone {
    double cents = 0, rest = 0;
};
Tone toneIn(const Audio& x, std::size_t from, std::size_t to, double hz) {
    double best = 0, at = 0;
    for (double cents = -60; cents <= 60; cents += 1) {
        const double turn = 2 * std::numbers::pi * hz * std::exp2(cents / 1200) / kRate;
        double re = 0, im = 0;
        for (auto i = from; i < to; i += 4) {
            re += static_cast<double>(x[i]) * std::cos(turn * static_cast<double>(i));
            im += static_cast<double>(x[i]) * std::sin(turn * static_cast<double>(i));
        }
        if (const double power = 2 * (re * re + im * im) / std::pow(static_cast<double>((to - from) / 4), 2);
            power > best) {
            best = power;
            at = cents;
        }
    }
    return {at, 10 * std::log10(std::max(1e-9, std::pow(rms(x, from, to), 2) / best - 1))};
}

// Four quiet-floored clicks of noise a second, each falling away over 60 ms.
Audio hits(double seconds) {
    Audio x(frames(seconds));
    std::uint32_t state = 7;
    for (std::size_t i = 0; i < x.size(); ++i) {
        state = state * 1664525u + 1013904223u;
        const auto age = static_cast<double>(i % frames(.25)) / kRate;
        x[i] = static_cast<float>(.6 * std::exp(-age / .02) * static_cast<std::int32_t>(state) / 2147483648.0);
    }
    return x;
}
} // namespace

TEST_CASE("Stretched repeats hold their pitch and sound to their last frame", "[stretch]") {
    const auto hz = HBA_SWEEP(55.0, 110.0, 440.0, 3000.0);
    const auto cents = HBA_SWEEP(-1200.f, -700.f, 300.f, 700.f, 1200.f);
    CAPTURE(hz, cents);
    // The first repeat after as long a first cut: the shortest recording a repeat ever reads.
    const auto player = playerFor({cutOf(.5, CutRead::tape), cutOf(.5, CutRead::keep, cents)});
    const auto out = play(*player, sine(hz, 1), frames(1));
    const auto tone = toneIn(out, frames(.52), frames(.98), hz * std::exp2(cents / 1200));
    CHECK(std::abs(tone.cents) <= 5);
    CHECK(tone.rest < (hz < 100 ? -10 : -20));
    CHECK(std::abs(decibels(rms(out, frames(.94), frames(.99)) / rms(out, frames(.6), frames(.9)))) < 1.5);
}

TEST_CASE("Tape's repeats fall silent early where Stretch's play on", "[stretch]") {
    const auto in = sine(440, 1);
    for (const auto read : {CutRead::tape, CutRead::keep}) {
        const auto player = playerFor({cutOf(.25, CutRead::tape), cutOf(.5, read, 1200)});
        const auto out = play(*player, in, frames(.75));
        const auto end = decibels(rms(out, frames(.6), frames(.74)) / .3535);
        CAPTURE(static_cast<int>(read), end);
        CHECK((read == CutRead::tape ? end < -60 : std::abs(end) < 1.5));
    }
}

TEST_CASE("A halftime bar keeps the break's pitch, its first sound as it arrives", "[stretch]") {
    const auto hz = HBA_SWEEP(55.0, 82.4, 220.0, 1000.0);
    CAPTURE(hz);
    const auto in = sine(hz, 2);
    const auto player = playerFor({cutOf(2, CutRead::half)});
    const auto out = play(*player, in, frames(2));
    const auto tone = toneIn(out, frames(.05), frames(1.95), hz);
    CHECK(std::abs(tone.cents) <= 5);
    CHECK(tone.rest < (hz < 100 ? -15 : -20));
    for (std::size_t i = 0; i < 30; ++i)
        CHECK(out[i] == in[i]);
}

TEST_CASE("Hits land at the read's places, at their own level", "[stretch]") {
    const auto in = hits(2);
    const auto [read, spacing] = GENERATE(std::pair{CutRead::half, .5}, std::pair{CutRead::keep, .25});
    CAPTURE(static_cast<int>(read));
    const bool half = read == CutRead::half;
    const auto player = half ? playerFor({cutOf(2, read)}) : playerFor({cutOf(1, CutRead::tape), cutOf(1, read, -500)});
    const auto out = play(*player, in, frames(2));
    const auto from = half ? 0 : frames(1), step = frames(spacing), attack = frames(.005);
    for (std::size_t at = from + step; at + attack < frames(2); at += step) {
        const auto level = rms(out, at, at + attack), before = rms(out, at - attack, at);
        CAPTURE(at, level, before);
        CHECK(std::abs(decibels(level / rms(in, 0, attack))) < (half ? 1. : 4.));
        CHECK(level > 8 * before);
    }
}

TEST_CASE("A stretched cut fading out goes on as it would have played", "[stretch]") {
    const auto in = hits(2);
    const auto whole = playerFor({cutOf(.3, CutRead::tape), cutOf(.4, CutRead::keep, 700)});
    const auto expected = play(*whole, in, frames(.7));
    const auto cut =
        playerFor({cutOf(.3, CutRead::tape), cutOf(.3, CutRead::keep, 700), cutOf(.3, CutRead::keep, 300)});
    play(*cut, in, frames(.6));
    auto tail = cut->tail(1, static_cast<int>(frames(.3)));
    REQUIRE(tail);
    for (auto i = frames(.6); i < frames(.61); ++i) {
        // The next cut plays on the other voice meanwhile.
        auto left = in[i], right = in[i];
        cut->process(left, right);
        REQUIRE(tail->next(*cut, left, right));
        REQUIRE(left == expected[i]);
    }
}

TEST_CASE("A stretched cut played backward reads its span from the end, at its pitch", "[stretch]") {
    const auto in = sine(220, 1);
    const auto player = playerFor({cutOf(.5, CutRead::tape), cutOf(.4, CutRead::keep, 700)});
    play(*player, in, frames(.5));
    const auto source = player->sourceAtFrame(0);
    REQUIRE(player->setCurrentTransform({source.epoch, 0, static_cast<std::int64_t>(frames(.4))}, true));
    const auto out = play(*player, in, frames(.4));
    const auto tone = toneIn(out, frames(.02), frames(.38), 220 * std::exp2(7. / 12));
    CHECK(std::abs(tone.cents) <= 5);
    CHECK(tone.rest < -20);
}

TEST_CASE("Pitch Mode changes how the cuts read and nothing else about them", "[stretch][truth]") {
    const auto procedure = GENERATE(0, 1, 2, 3, 4);
    CAPTURE(procedure);
    Patch patch;
    patch.params.set(lc::ParamId::procedure, static_cast<float>(procedure));
    patch.params.set(lc::ParamId::pitchMin, -700);
    patch.params.set(lc::ParamId::pitchMax, 900);
    patch.params.set(lc::ParamId::rollPitch, 700);
    patch.params.set(lc::ParamId::halftime, 1);
    patch.params.set(lc::ParamId::phraseMin, 4);
    patch.params.set(lc::ParamId::phraseMax, 4);
    auto stretched = patch;
    stretched.params.set(lc::ParamId::pitchMode, 1);
    TruthRig tape(patch), stretch(stretched);
    constexpr double bpm = 172;
    const auto count = static_cast<std::int64_t>(16 * 60 / bpm * kRate);
    tape.play(0, bpm, count, 512);
    stretch.play(0, bpm, count, 77);
    REQUIRE(stretch.cutter->error() == Cutter::Error::none);
    const auto a = tape.phrases(), b = stretch.phrases();
    REQUIRE(a.size() == b.size());
    int moved = 0;
    for (std::size_t p = 0; p < a.size(); ++p) {
        const auto &x = a[p].report, &y = b[p].report;
        REQUIRE(x.cutCount == y.cutCount);
        for (std::size_t c = 0; c < x.cutCount; ++c) {
            const auto &from = x.cuts[c], &to = y.cuts[c];
            CHECK(from.start == to.start);
            CHECK(from.units == to.units);
            CHECK(from.amp == to.amp);
            CHECK(from.pan == to.pan);
            const bool halftime = x.blocks[from.block].kind == lc::BlockKind::halftime;
            CHECK(to.cents == (halftime ? 0 : from.cents));
            CHECK(to.rate == (halftime ? .5f : 1.f));
            moved += from.rate != to.rate || from.cents != to.cents;
        }
        // The editor draws the next phrase from the forecast, which must say the same.
        const auto forecast = forecastPhrase(b[p].input);
        for (std::size_t c = 0; c < y.cutCount; ++c) {
            CHECK(forecast.cuts[c].rate == y.cuts[c].rate);
            CHECK(forecast.cuts[c].cents == y.cuts[c].cents);
        }
    }
    CHECK(moved > 0);
    for (const auto& cut : stretch.playedCuts())
        CHECK((cut.rate == 1 || cut.rate == .5));
}

TEST_CASE("Stretched cuts sound the same in any host buffer", "[stretch][blocksize]") {
    const auto procedure = GENERATE(1, 3, 4);
    CAPTURE(procedure);
    Patch patch;
    patch.params.set(lc::ParamId::procedure, static_cast<float>(procedure));
    patch.params.set(lc::ParamId::pitchMode, 1);
    patch.params.set(lc::ParamId::pitchMin, -700);
    patch.params.set(lc::ParamId::pitchMax, 900);
    patch.params.set(lc::ParamId::rollPitch, 700);
    patch.params.set(lc::ParamId::halftime, 1);
    patch.params.set(lc::ParamId::swing, .6f);
    const auto render = [&](int buffer) {
        TruthRig rig(patch);
        rig.play(0, 172, static_cast<std::int64_t>(12 * 60 / 172. * kRate), buffer);
        REQUIRE(rig.cutter->error() == Cutter::Error::none);
        return rig.outputLeft;
    };
    const auto small = render(61), large = render(1024);
    float worst = 0;
    for (std::size_t i = 0; i < small.size(); ++i)
        worst = std::max(worst, std::abs(small[i] - large[i]));
    CHECK(worst < 1e-5f);
    CHECK(rms(small, 0, small.size()) > .05);
}
