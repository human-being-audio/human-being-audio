// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/host/stereo_bounce.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <limits>

namespace {
using hba::host::BounceBlock;
using hba::host::StereoBounce;
constexpr auto never = [] { return false; };
} // namespace

TEST_CASE("A WAV changes from held audio to its measured tail on the release sample", "[bounce]") {
    const StereoBounce wav(48000., 240.);
    CHECK(wav.framesForBeats(8) == 96000);
    CHECK(StereoBounce(44100., 45.).framesForBeats(8) == 470400);
    constexpr int release = 701;
    constexpr int tail = 901;
    int rendered = 0;
    bool held = true;
    const auto audio = wav.renderHeld(
        release, {1., .005, .01}, never,
        [&](BounceBlock& block) {
            CHECK(block.start == rendered);
            CHECK(block.ppq == block.start * (4. / 48000.));
            if (block.start == 0)
                block.frames = 107;
            std::fill_n(block.left, block.frames, held ? .5f : .25f);
            std::fill_n(block.right, block.frames, held ? -.5f : -.25f);
            rendered += block.frames;
        },
        [&] {
            CHECK(rendered == release);
            held = false;
            return tail / 48000.;
        });
    REQUIRE(audio.size() == 2 * (release + tail));
    CHECK(audio[2 * release - 2] == .5f);
    CHECK(audio[2 * release - 1] == -.5f);
    CHECK(audio[2 * release] == .25f);
    CHECK(audio[2 * release + 1] == -.25f);
    CHECK(audio[audio.size() - 2 * 120 - 2] == .125f);
    CHECK(audio[audio.size() - 2] == 0.f);
    CHECK(audio.back() == 0.f);
}

TEST_CASE("A WAV limits an endless tail, and cancellation never returns a partial file", "[bounce]") {
    const StereoBounce wav(48000., 140.);
    int played = 0;
    const auto play = [&](BounceBlock& block) {
        std::fill_n(block.left, block.frames, 1.f);
        std::fill_n(block.right, block.frames, -1.f);
        played += block.frames;
    };
    const auto release = [] { return std::numeric_limits<double>::infinity(); };
    const auto audio = wav.renderHeld(127, {.05, .005, .02}, never, play, release);
    REQUIRE(audio.size() == 2 * (127 + 2400));
    CHECK(audio[audio.size() - 2 * 480 - 2] == .5f);
    CHECK(audio.back() == 0.f);
    played = 0;
    CHECK(wav.renderHeld(127, {.05, .005, .02}, [&] { return played > 127; }, play, release).empty());
    CHECK(played > 127);
    CHECK(played < 127 + 2400);
}

TEST_CASE("An invalid slice or a non-numeric tail cannot leave a partial WAV", "[bounce]") {
    const StereoBounce wav(48000., 120.);
    for (int length : {0, -1, 129}) {
        CHECK(wav.render(128, never, [=](BounceBlock& b) { b.frames = length; }).empty());
    }
    CHECK(wav.renderHeld(
                 128, {1., .02, .5}, never, [](const BounceBlock&) {},
                 [] { return std::numeric_limits<double>::quiet_NaN(); })
              .empty());
}

TEST_CASE("A WAV plays on while a note outlasts its key, and its tail starts when that note ends", "[bounce]") {
    const StereoBounce wav(48000., 120.);
    constexpr int release = 700;
    int played = 0;
    int noteEnds = 0;
    const auto play = [&](BounceBlock& block) {
        CHECK(block.start == played);
        for (int i = 0; i < block.frames; ++i)
            block.left[i] = block.right[i] = played + i < noteEnds ? 1.f : .25f;
        played += block.frames;
    };
    const auto lift = [&] {
        CHECK(played == release);
        return .01;
    };
    const auto sounding = [&] { return played < noteEnds; };
    const auto file = [&](int ends) {
        played = 0;
        noteEnds = ends;
        return wav.renderHeld(release, .1, {1., .001, .02}, never, play, lift, sounding);
    };

    // It ends 1000 frames after the key: four blocks, then 10 ms of tail.
    const auto outlasts = file(release + 1000);
    REQUIRE(outlasts.size() == 2 * (release + 1024 + 480));
    CHECK(outlasts[2 * (release + 999)] == 1.f);
    CHECK(outlasts[2 * (release + 1000)] == .25f);
    CHECK(outlasts.back() == 0.f);

    CHECK(file(release - 1).size() == 2 * (release + 480));

    // One that would never end is kept for .1 s and fades out over the longer fade, though its tail is short.
    const auto endless = file(std::numeric_limits<int>::max());
    REQUIRE(endless.size() == 2 * (release + 4800 + 480));
    CHECK(endless[endless.size() - 2 * 480 - 2] == .5f);
    CHECK(endless.back() == 0.f);

    played = 0;
    CHECK(wav.renderHeld(release, .1, {1., .001, .02}, [&] { return played > release; }, play, lift, sounding).empty());
}
