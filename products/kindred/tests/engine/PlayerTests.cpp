// SPDX-License-Identifier: AGPL-3.0-or-later
#include "kd/engine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <thread>
#include <vector>

namespace {

struct Output {
    std::array<float, 512> left{}, right{};

    void render(kd::Engine& player, int frames = 512, float gain = 1.0f) {
        player.process(left.data(), right.data(), frames, gain);
    }
};

std::vector<float> tone(double rate, double frequency, std::size_t frames) {
    std::vector<float> samples(frames);
    for (std::size_t i = 0; i < frames; ++i)
        samples[i] =
            static_cast<float>(0.7 * std::sin(2.0 * std::numbers::pi * frequency * static_cast<double>(i) / rate));
    return samples;
}

} // namespace

TEST_CASE("Idle is silent, stereo preserves channel levels, and the playhead follows the source", "[engine]") {
    kd::Engine player;
    player.prepare(48000);
    Output out;
    out.left.fill(1);
    out.right.fill(1);
    out.render(player);
    CHECK(out.left == Output{}.left);
    CHECK(out.right == Output{}.right);
    CHECK_FALSE(player.playback().playing);
    CHECK(player.playback().token == 0);

    const auto token = player.request();
    std::vector<float> left(1024, 0.4f), right(1024, -0.2f);
    REQUIRE(player.publish(token, left, right, 48000, 2.0f));
    left.clear();
    right.clear();
    player.process(nullptr, nullptr, 0, 1);
    out.render(player);
    CHECK(out.left[0] >= 0.0f);
    CHECK(out.left[0] < 0.2f);
    CHECK(out.left[16] == Catch::Approx(0.8f));
    CHECK(out.right[16] == Catch::Approx(-0.4f));
    CHECK(player.playback().token == token);
    CHECK(player.playback().position == Catch::Approx(0.5f));
    CHECK(player.playback().playing);
    out.render(player);
    CHECK(std::abs(out.left.back()) < 0.03f);
    CHECK_FALSE(player.playback().playing);
    CHECK(player.playback().position == 1.0f);
    out.render(player);
    CHECK(out.left == Output{}.left);
    CHECK(out.right == Output{}.right);
    player.retrigger();
    out.render(player, 128);
    CHECK(out.left[100] == Catch::Approx(0.8f));
    CHECK(player.playback().position == Catch::Approx(0.125f).margin(1e-6));
}

TEST_CASE("A newer selection, Stop, Clear or a rate change cancels stale decodes", "[engine]") {
    kd::Engine player;
    player.prepare(48000);
    const std::vector<float> clip(1024, 0.4f);
    Output out;
    const auto first = player.request();
    const auto second = player.request();
    REQUIRE(player.publish(second, clip, {}, 48000));
    CHECK_FALSE(player.publish(first, clip, {}, 48000));
    out.render(player, 128);
    CHECK(player.playback().token == second);
    CHECK(out.left[100] == 0.4f);
    CHECK(out.left == out.right);
    player.stop();
    out.render(player);
    CHECK_FALSE(player.playback().playing);
    player.retrigger();
    out.render(player, 128);
    CHECK(player.playback().playing);
    CHECK(player.playback().token == second);

    player.clear();
    player.retrigger();
    out.render(player);
    CHECK(player.playback().token == 0);
    CHECK_FALSE(player.playback().playing);
    CHECK(out.left.back() == 0.0f);
    const auto late = player.request();
    player.stop();
    CHECK_FALSE(player.publish(late, clip, {}, 48000));
    const auto unread = player.request();
    REQUIRE(player.publish(unread, clip, {}, 48000));
    player.stop();
    player.retrigger();
    out.render(player);
    CHECK(out.left == Output{}.left);
    CHECK_FALSE(player.playback().playing);

    const auto oldRate = player.request();
    player.prepare(96000);
    CHECK_FALSE(player.publish(oldRate, clip, {}, 48000));
    const auto valid = player.request();
    REQUIRE(player.publish(valid, clip, {}, 48000));
    player.prepare(44100);
    player.retrigger();
    out.render(player);
    CHECK(out.left == Output{}.left);
    CHECK_FALSE(player.playback().playing);
    const auto pending = player.request();
    player.reset();
    CHECK_FALSE(player.publish(pending, clip, {}, 48000));
}

TEST_CASE("Rapid switching, stopping and volume changes are continuous even with one-frame callbacks", "[engine]") {
    kd::Engine player;
    player.prepare(48000);
    Output out;
    const std::vector<float> clip(8192, 1);
    const std::vector<float> inverted(8192, -1);
    REQUIRE(player.publish(player.request(), clip, {}, 48000));
    out.render(player);
    float previous = out.left.back();
    float jump = 0;
    const auto render = [&](float volume = 1.0f) {
        out.render(player, 1, volume);
        jump = std::max(jump, std::abs(previous - out.left[0]));
        previous = out.left[0];
    };
    for (int i = 0; i < 40; ++i) {
        REQUIRE(player.publish(player.request(), i % 2 == 0 ? clip : inverted, {}, 48000));
        for (int j = 0; j < 7; ++j)
            render();
    }
    for (int i = 0; i < 128; ++i)
        render(2);
    CHECK(previous == -1.0f);
    CHECK(jump < 0.1f);
    jump = 0;
    for (int i = 0; i < 512; ++i)
        render(-1);
    CHECK(previous == 0.0f);
    CHECK(jump < 0.02f);
    for (int i = 0; i < 512; ++i)
        render();
    CHECK(previous == -1.0f);
    player.stop();
    jump = 0;
    for (int i = 0; i < 256; ++i)
        render();
    CHECK(previous == 0.0f);
    CHECK(jump < 0.04f);
}

TEST_CASE("Prepared clips preserve pitch and duration and reject out-of-band aliases", "[engine][truth]") {
    kd::Engine player;
    for (const auto& [source, target] : std::array<std::pair<int, int>, 5>{
             {{44100, 48000}, {48000, 44100}, {48000, 192000}, {96000, 48000}, {192000, 48000}}}) {
        CAPTURE(source, target);
        player.prepare(target);
        const auto frames = static_cast<std::size_t>(target / 10);
        const auto input = tone(source, 17000, static_cast<std::size_t>(source / 10));
        const auto right = tone(source, source >= 96000 ? 28000 : 1100, input.size());
        REQUIRE(player.publish(player.request(), input, right, source));
        std::vector<float> outL(frames), outR(frames);
        player.process(outL.data(), outR.data(), static_cast<int>(frames - 1), 1);
        REQUIRE(player.playback().playing);
        player.process(&outL.back(), &outR.back(), 1, 1);
        REQUIRE_FALSE(player.playback().playing);
        const auto expectedL = tone(target, 17000, frames);
        const auto expectedR = tone(target, source >= 96000 ? 0 : 1100, frames);
        float errorL = 0, errorR = 0;
        for (std::size_t i = 512; i < frames - 512; ++i) {
            errorL = std::max(errorL, std::abs(outL[i] - expectedL[i]));
            errorR = std::max(errorR, std::abs(outR[i] - expectedR[i]));
        }
        CHECK(errorL < 0.0002f);
        CHECK(errorR < 0.0002f);
    }
}

TEST_CASE("Invalid clips cannot poison or start playback", "[engine]") {
    kd::Engine player;
    std::vector<float> clip(128, 1);
    CHECK_FALSE(player.publish(player.request(), clip, {}, 48000));
    player.prepare(48000);
    const auto ticket = player.request();
    CHECK_FALSE(player.publish(0, clip, {}, 48000));
    CHECK_FALSE(player.publish(ticket, {}, {}, 48000));
    CHECK_FALSE(player.publish(ticket, clip, std::span(clip).first(10), 48000));
    CHECK_FALSE(player.publish(ticket, clip, {}, 0));
    CHECK_FALSE(player.publish(ticket, clip, {}, std::numeric_limits<double>::infinity()));
    CHECK_FALSE(player.publish(ticket, clip, {}, 48000, -0.5f));
    CHECK_FALSE(player.publish(ticket, clip, {}, 48000, std::numeric_limits<float>::infinity()));
    clip.back() = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(player.publish(ticket, clip, {}, 48000));
    Output out;
    out.render(player);
    CHECK(out.left == Output{}.left);
    CHECK_FALSE(player.playback().playing);
}

TEST_CASE("One decoder can publish while the host switches rate and the UI reads progress", "[engine]") {
    kd::Engine player;
    player.prepare(48000);
    std::atomic<bool> done{}, invalid{};
    const std::vector<float> clip(1024, 0.6f);
    std::thread worker([&] {
        for (int i = 0; i < 1000; ++i) {
            const auto token = player.request();
            if (i % 4 == 0)
                player.stop();
            const bool accepted = player.publish(token, clip, {}, 48000);
            if (accepted && i % 4 == 0)
                invalid = true;
        }
        done = true;
    });
    std::thread reader([&] {
        while (!done.load()) {
            const auto status = player.playback();
            if (status.position < 0 || status.position > 1 || (status.playing && status.token == 0))
                invalid = true;
        }
    });
    Output out;
    for (int i = 0; i < 1000; ++i) {
        if (i % 32 == 0)
            player.prepare(i % 64 == 0 ? 44100 : 48000);
        if (i % 3 == 0)
            player.retrigger();
        if (i % 7 == 0)
            player.clear();
        out.render(player, 7);
        if (!std::isfinite(out.left[6]) || out.left[6] != out.right[6])
            invalid = true;
    }
    worker.join();
    reader.join();
    CHECK_FALSE(invalid.load());
    REQUIRE(player.publish(player.request(), clip, {}, 48000));
    out.render(player);
    CHECK(player.playback().playing);
}

TEST_CASE("A pin and eight nearby sounds can be triggered immediately without starting on publication", "[engine]") {
    kd::Engine player;
    player.prepare(48000);
    const auto generation = player.requestBank();
    std::array<std::vector<float>, kd::kBankSize> clips;
    std::array<kd::Audition, kd::kBankSize> sources;
    Output out;
    for (std::size_t i = 0; i < clips.size(); ++i) {
        clips[i].assign(1024, 0.1f * static_cast<float>(i + 1));
        sources[i] = {clips[i], {}, 48000, 0.5f};
    }
    CHECK_FALSE(player.triggerSlot(generation, 0));
    REQUIRE(player.publishBank(generation, sources));
    CHECK(player.bankGeneration() == generation);
    CHECK_FALSE(player.triggerSlot(generation, -1));
    CHECK_FALSE(player.triggerSlot(generation, kd::kBankSize));
    out.render(player);
    CHECK(out.left == Output{}.left);
    CHECK_FALSE(player.playback().playing);
    for (int slot = 0; slot < kd::kBankSize; ++slot) {
        REQUIRE(player.triggerSlot(generation, slot));
        out.render(player, 128);
        CHECK(player.playback().playing);
        CHECK(player.playback().slot == slot);
        CHECK(player.playback().token == generation);
        CHECK(out.left[100] == Catch::Approx(0.05f * static_cast<float>(slot + 1)));
        CHECK(out.left[100] == out.right[100]);
    }
    player.stop();
    out.render(player, 128);
    CHECK_FALSE(player.playback().playing);
    player.retrigger();
    out.render(player, 128);
    CHECK(player.playback().position == Catch::Approx(0.125f).margin(1e-6));
    CHECK(player.playback().slot == 8);
    CHECK(out.left[100] == Catch::Approx(0.45f));
}

TEST_CASE("Bank refresh is atomic, permits gaps, and leaves solo playback alone", "[engine]") {
    kd::Engine player;
    player.prepare(48000);
    Output out;
    const std::vector<float> a(2048, 0.6f), b(2048, -0.2f);
    const std::array<kd::Audition, 3> sources{{{a, {}, 48000}, {}, {a, b, 24000}}};
    const auto solo = player.request();
    REQUIRE(player.publish(solo, b, {}, 48000));
    out.render(player, 128);
    const auto stale = player.requestBank();
    const auto bank = player.requestBank();
    CHECK_FALSE(player.publishBank(stale, sources));
    CHECK_FALSE(player.publishBank(bank, {}));
    CHECK_FALSE(player.publishBank(bank, std::array<kd::Audition, 10>{}));
    CHECK_FALSE(player.publishBank(bank, std::array<kd::Audition, 2>{{sources[0], {b, {}, 0}}}));
    CHECK_FALSE(player.triggerSlot(bank, 0));
    REQUIRE(player.publishBank(bank, sources));
    CHECK_FALSE(player.triggerSlot(bank, 1));
    CHECK_FALSE(player.triggerSlot(bank, 3));
    CHECK_FALSE(player.triggerSlot(stale, 2));
    out.render(player, 128);
    CHECK(out.left[100] == -0.2f);
    CHECK(player.playback().token == solo);
    CHECK(player.playback().slot == -1);
    CHECK(player.playback().position == Catch::Approx(0.125f).margin(1e-6));
    const auto pending = player.request();
    REQUIRE(player.triggerSlot(bank, 2));
    CHECK_FALSE(player.publish(pending, b, {}, 48000));
    out.render(player, 128);
    CHECK(out.left[100] == Catch::Approx(0.6f).margin(1e-5));
    CHECK(out.right[100] == Catch::Approx(-0.2f).margin(1e-5));
    CHECK(player.playback().position == Catch::Approx(128.0 / 4096).margin(1e-6));
    CHECK(player.playback().slot == 2);

    REQUIRE(player.triggerSlot(bank, 0));
    const auto latest = player.request();
    REQUIRE(player.publish(latest, b, {}, 48000));
    out.render(player, 128);
    CHECK(player.playback().slot == -1);
    CHECK(player.playback().token == latest);
    CHECK(out.left[100] == -0.2f);
    REQUIRE(player.triggerSlot(bank, 0));
    const auto replacement = player.requestBank();
    CHECK(player.bankGeneration() == 0);
    CHECK_FALSE(player.triggerSlot(bank, 0));
    REQUIRE(player.publishBank(replacement, sources));
    out.render(player, 128);
    CHECK(player.playback().slot == -1);
    REQUIRE(player.triggerSlot(replacement, 2));
    out.render(player, 128);
    CHECK(player.playback().slot == 2);
    player.clear();
    player.retrigger();
    out.render(player, 128);
    CHECK_FALSE(player.playback().playing);
    CHECK(player.bankGeneration() == 0);
    CHECK_FALSE(player.triggerSlot(replacement, 2));
    const auto oldRate = player.requestBank();
    player.prepare(44100);
    CHECK_FALSE(player.publishBank(oldRate, sources));
}

TEST_CASE("Short transients survive tapers and the final frame of a one-frame clip", "[engine]") {
    kd::Engine player;
    player.prepare(48000);
    Output out;
    for (const std::size_t length : {1U, 3U, 8U, 16U, 32U, 96U}) {
        std::vector<float> clip(length, 0.0f);
        clip[length / 2] = 0.8f;
        REQUIRE(player.publish(player.request(), clip, {}, 48000));
        out.render(player);
        CHECK(out.left[length / 2] == 0.8f);
        CHECK_FALSE(player.playback().playing);
        CHECK(player.playback().position == 1.0f);
    }
}

TEST_CASE("Bank changes race MIDI without exposing partial or stale slot data", "[engine]") {
    kd::Engine player;
    player.prepare(48000);
    std::atomic<bool> done{}, invalid{};
    std::thread decoder([&] {
        const std::vector<float> a(256, 0.3f), b(256, -0.3f);
        const std::array<kd::Audition, 3> sources{{{a, b, 48000}, {}, {b, a, 48000}}};
        for (int i = 0; i < 2000; ++i) {
            const auto bank = player.requestBank();
            if (i % 7 == 0)
                player.clear();
            if (player.publishBank(bank, sources) == (i % 7 == 0))
                invalid = true;
            if (i % 5 == 0) {
                const auto token = player.request();
                (void)player.publish(token, a, b, 48000);
            }
        }
        done = true;
    });
    std::thread keys([&] {
        while (!done.load()) {
            const auto generation = player.bankGeneration();
            (void)player.triggerSlot(generation, 0);
            if (player.triggerSlot(generation, 1))
                invalid = true;
            player.retrigger();
            (void)player.triggerSlot(generation, 2);
            player.stop();
        }
    });
    Output out;
    do {
        out.render(player, 7);
        for (std::size_t i = 0; i < 7; ++i) {
            if (!std::isfinite(out.left[i]) || std::abs(out.left[i]) > 0.31f || out.left[i] != -out.right[i])
                invalid = true;
        }
    } while (!done.load());
    decoder.join();
    keys.join();
    CHECK_FALSE(invalid.load());
}

TEST_CASE("The resampler preserves 20 kHz while suppressing the first folded frequencies", "[engine][truth]") {
    kd::Engine player;
    player.prepare(44100);
    for (const int source : {48000, 48010, 176400}) {
        CAPTURE(source);
        const auto pass = tone(source, 20000, static_cast<std::size_t>(source / 10));
        const auto reject = tone(source, 22060, pass.size());
        REQUIRE(player.publish(player.request(), pass, reject, source));
        std::array<float, 4410> left{}, right{};
        player.process(left.data(), right.data(), static_cast<int>(left.size()), 1);
        const auto expected = tone(44100, 20000, left.size());
        float passError = 0, folded = 0;
        for (std::size_t i = 128; i < left.size() - 128; ++i) {
            passError = std::max(passError, std::abs(left[i] - expected[i]));
            folded = std::max(folded, std::abs(right[i]));
        }
        CHECK(passError < 1e-5f);
        CHECK(folded < 1e-5f);
    }
}

TEST_CASE("Already windowed hits retain their leading and trailing transients", "[engine]") {
    kd::Engine player;
    player.prepare(48000);
    std::array<float, 512> clip{};
    clip[1] = 0.75f;
    clip[510] = -0.25f;
    auto ticket = player.request();
    player.prepare(48000);
    REQUIRE(player.publish(ticket, clip, {}, 48000));
    CHECK_FALSE(player.publish(ticket, clip, {}, 48000));
    Output out;
    out.render(player);
    CHECK(out.left == clip);
    CHECK(out.right == clip);
}

TEST_CASE("Offline MIDI survives browser clicks but never a recalled or replaced bank", "[engine]") {
    kd::Engine player;
    player.prepare(48000);
    player.begin(true);
    const auto generation = player.requestBank();
    const std::vector<float> wave(4096, .25f);
    const std::array<kd::Audition, 2> sounds{{{wave, {}, 48000, 1}, {wave, {}, 48000, 1}}};
    REQUIRE(player.publishBank(generation, sounds));
    REQUIRE(player.triggerSlot(generation, 0, true));
    Output out;
    out.render(player);
    REQUIRE(out.left.back() > .2f);
    REQUIRE(player.triggerSlot(generation, 1));
    out.render(player);
    REQUIRE(player.playback().slot == 0);
    REQUIRE(out.left.back() > .2f);
    SECTION("Session recall") { player.clear(); }
    SECTION("New bank with a pending audition") {
        const auto next = player.requestBank();
        REQUIRE(player.publishBank(next, sounds));
        REQUIRE(player.triggerSlot(next, 1));
    }
    SECTION("New MIDI at the recall boundary") {
        player.clear();
        const auto next = player.requestBank();
        const std::vector<float> silent(4096, 0.f);
        const std::array<kd::Audition, 1> replacement{{{silent, {}, 48000, 1}}};
        REQUIRE(player.publishBank(next, replacement));
        REQUIRE(player.triggerSlot(next, 0, true));
        out.render(player);
        REQUIRE(player.playback().token == next);
        CHECK(out.left == Output{}.left);
        return;
    }
    out.render(player);
    CHECK_FALSE(player.playback().playing);
    CHECK(player.playback().token == 0);
    CHECK(out.left == Output{}.left);
    CHECK(out.right == Output{}.right);
}
