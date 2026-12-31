// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "support.h"

#include <hba/core/test/allocations.h>
#include <hba/dsp/partial_law.h>
#include <hba/dsp/partial_model.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <numbers>
#include <vector>

namespace {

using namespace vn::test;
using vn::Direction;
using vn::PlayMode;
using vn::SampleEngine;
using P = vn::ParamId;
using F = hba::core::SampleField;
constexpr double kRate = 48000.0;
constexpr std::array engines{SampleEngine::granular, SampleEngine::additive, SampleEngine::spectral};

vn::Params setting(SampleEngine which) {
    auto p = dryParams();
    p[P::source] = static_cast<float>(vn::kUserSource);
    p[P::engine] = static_cast<float>(which);
    p[P::zeroLock] = 0.0f;
    p[P::dacClock] = 48000.0f;
    p[P::bits] = 24.0f;
    p[P::preamp] = 0.0f;
    return p;
}

struct Rig {
    vn::Engine e;
    explicit Rig(const std::shared_ptr<const vn::SampleData>& source) {
        e.prepare(kRate, kBlock);
        e.setUserSample(source, 1);
        e.setRoutes({});
    }
    void strike(const vn::Params& p, int key = 69, float velocity = 0.8f) {
        e.setNoteParams(p);
        e.noteOn(key, velocity);
    }
    void play(const vn::Params& p, int frames) {
        std::array<float, kBlock> left{}, right{};
        for (int i = 0; i < frames; i += kBlock)
            e.process(p, {}, {}, left.data(), right.data(), std::min(kBlock, frames - i));
    }
    const vn::VoiceTelemetry& lead() const {
        const auto& t = e.telemetry();
        REQUIRE(t.leadVoice >= 0);
        return t.voices[static_cast<std::size_t>(t.leadVoice)];
    }
};

float peak(const std::vector<float>& samples, std::size_t from = 0) {
    float top = 0.0f;
    for (std::size_t i = from; i < samples.size(); ++i) {
        if (!std::isfinite(samples[i]))
            return std::numeric_limits<float>::infinity();
        top = std::max(top, std::abs(samples[i]));
    }
    return top;
}

std::shared_ptr<vn::SampleData> tones(bool stereo = false) {
    std::vector<float> left(24000), right(stereo ? 24000 : 0);
    for (std::size_t i = 0; i < left.size(); ++i) {
        const double phase = 2.0 * std::numbers::pi * static_cast<double>(i) / kRate;
        left[i] = static_cast<float>(0.4 * std::sin(440.0 * phase));
        if (stereo)
            right[i] = static_cast<float>(0.4 * std::sin(660.0 * phase));
    }
    auto s = vn::buildUserSample(left, right, kRate, "Tones");
    s->rootHz = 440.0;
    return s;
}

// Both sides of the middle slice touch full-scale audio. The bank sees it during analysis.
std::shared_ptr<const vn::SampleData> silentMiddle(int length = 16384) {
    vn::SampleData s;
    s.length = 32768;
    s.rate = kRate;
    s.rootHz = 440.0;
    s.sliceCount = 3;
    s.slices = {0, 8192, 8192 + length, s.length};
    s.mips[0].resize(static_cast<std::size_t>(s.length));
    for (int i = 0; i < s.length; ++i)
        if (i < s.slices[1] || i >= s.slices[2])
            s.mips[0][static_cast<std::size_t>(i)] =
                static_cast<float>(std::cos(2.0 * std::numbers::pi * 1000.0 * i / kRate));
    auto model = std::make_shared<hba::dsp::PartialModel>();
    REQUIRE(hba::dsp::analysePartials(vn::sampleView(s), *model) == hba::dsp::PartialAnalysis::done);
    s.partials = std::move(model);
    return std::make_shared<vn::SampleData>(std::move(s));
}

} // namespace

TEST_CASE("Every engine keeps the silent slice silent, including each side of the cut and a moving window",
          "[engine][cell]") {
    const auto s = silentMiddle();
    for (auto which : engines)
        for (const auto dir : {Direction::forward, Direction::reverse, Direction::pingPong, Direction::oneShot}) {
            CAPTURE(static_cast<int>(which), static_cast<int>(dir));
            Rig a(s);
            auto p = setting(which);
            p[P::direction] = static_cast<float>(dir);
            p[P::playMode] = static_cast<float>(PlayMode::slice);
            p[P::timeSpeed] = 2.5f;
            p[P::tune] = 11.0f;
            a.strike(p, vn::kSliceBaseNote + 1);
            auto r = render(a.e, p, 35);
            CHECK(peak(r.left) < 1.0e-5f);
            CHECK(peak(r.right) < 1.0e-5f);
            if (dir == Direction::oneShot) {
                CHECK(a.e.telemetry().activeVoices == 0);
                continue;
            }
            CHECK(a.lead().windowStart == 0.25f);
            CHECK(a.lead().windowEnd == 0.75f);
            p[P::start] = 0.35f;
            p[P::loopLength] = 0.53f;
            r = render(a.e, p, 30);
            CHECK(peak(r.left) < 1.0e-5f);
            CHECK(peak(r.right) < 1.0e-5f);
            CHECK(a.lead().windowStart > 0.4f);
            CHECK(a.lead().windowEnd < 0.7f);
        }
}

TEST_CASE("The moving window gives up the last sound and keeps to the new cut", "[engine][cell]") {
    const auto s = silentMiddle();
    for (const auto which : engines)
        for (const auto dir : {Direction::forward, Direction::reverse}) {
            CAPTURE(static_cast<int>(which), static_cast<int>(dir));
            Rig a(s);
            auto p = setting(which);
            p[P::direction] = static_cast<float>(dir);
            a.strike(p);
            CHECK(peak(render(a.e, p, 12).left) > 0.01f);
            p[P::start] = 0.26f;
            p[P::loopLength] = 0.48f;
            const auto after = render(a.e, p, 140);
            CHECK(peak(after.left, 24000) < 1.0e-5f);
            CHECK(peak(after.right, 24000) < 1.0e-5f);
            CHECK(a.lead().playhead >= a.lead().windowStart);
            CHECK(a.lead().playhead <= a.lead().windowEnd);
        }
}

TEST_CASE("A cut shorter than an analysis frame uses only its own sound and draws no foreign partials",
          "[engine][cell]") {
    for (const int length : {128, 1024}) {
        const auto s = silentMiddle(length);
        for (const auto which : engines)
            for (const auto dir : {Direction::forward, Direction::reverse, Direction::pingPong}) {
                CAPTURE(length, static_cast<int>(which), static_cast<int>(dir));
                Rig a(s);
                auto p = setting(which);
                p[P::playMode] = static_cast<float>(PlayMode::slice);
                p[P::direction] = static_cast<float>(dir);
                a.strike(p, vn::kSliceBaseNote + 1);
                const auto sound = render(a.e, p, 32);
                CHECK(peak(sound.left) < 1.0e-5f);
                CHECK(peak(sound.right) < 1.0e-5f);
            }
        auto file = vn::sampleView(*s);
        file.first = static_cast<std::size_t>(s->slices[1]);
        file.frames = static_cast<std::size_t>(s->slices[2]);
        hba::dsp::PartialPoint first;
        CHECK(hba::dsp::partialPicture({s->partials.get(), file}, 8192.0 + 0.5 * length, {}, 1.0, kRate, &first, 1) ==
              0);
    }
    // A non-silent short loop keeps sounding well after the normal verbatim attack would have ended.
    auto s = tones();
    Rig a(s);
    auto p = setting(SampleEngine::additive);
    p[P::start] = 0.4f;
    p[P::loopLength] = 0.005f;
    a.strike(p);
    CHECK(peak(render(a.e, p, 32).left, 4096) > 0.01f);
    p[P::start] = 0.6f;
    CHECK(peak(render(a.e, p, 32).left, 4096) > 0.01f);
}

TEST_CASE("Moving a one-shot's end behind the head finishes the sound", "[engine][cell]") {
    auto s = tones();
    for (const auto which : engines) {
        Rig a(s);
        auto p = setting(which);
        p[P::direction] = static_cast<float>(Direction::oneShot);
        a.strike(p);
        a.play(p, 4096);
        p[P::loopLength] = 0.1f;
        a.play(p, 1);
        CHECK(a.lead().windowEnd == Catch::Approx(0.1f).margin(1.0e-6));
        a.play(p, 256);
        CHECK(a.e.telemetry().activeVoices == 0);
    }
}

TEST_CASE("The lead voice reports the pitch limit and the clock the engines play", "[engine][cell]") {
    auto s = tones();
    s->rootHz = 20.0;
    for (const auto which : engines) {
        Rig a(s);
        auto p = setting(which);
        a.strike(p, 127);
        a.play(p, 64);
        CHECK(a.e.telemetry().leadPitch == (which == SampleEngine::additive ? 256.0 : 64.0));
        p[P::dacClock] = 12000.0f;
        a.play(p, 32);
        CHECK(a.e.telemetry().leadRate < kRate);
        CHECK(a.e.telemetry().leadRate > 12000.0);
    }
}

TEST_CASE("A loop keeps its period through the converter at any key, independent of Classic Crossfade",
          "[engine][cell]") {
    auto s = tones();
    for (const auto which : engines)
        for (const auto dir : {Direction::forward, Direction::reverse, Direction::pingPong}) {
            CAPTURE(static_cast<int>(which), static_cast<int>(dir));
            Rig a(s);
            auto p = setting(which);
            p[P::direction] = static_cast<float>(dir);
            p[P::timeSpeed] = 1.5f;
            p[P::loopLength] = 0.125f; // 3000 source frames = 2000 output frames
            p[P::loopXfade] = 0.9f;
            p[P::dacClock] = 32000.0f;
            a.strike(p, 81);
            a.play(p, 512);
            const float from = a.lead().playhead;
            CHECK(a.e.telemetry().leadPitch == Catch::Approx(2.0).margin(0.001));
            CHECK(from == Catch::Approx(dir == Direction::reverse ? 0.093 : 0.032).margin(0.0002));
            // Six laps, or three there and back, leave no fractional tick at 32 kHz.
            a.play(p, 12000);
            CHECK(a.lead().playhead == Catch::Approx(from).margin(0.00011));
        }
}

TEST_CASE("A held note follows a one-bar Start ramp up and a two-bar ramp down across the downbeat", "[engine][cell]") {
    auto s = tones();
    for (const auto which :
         {SampleEngine::classic, SampleEngine::granular, SampleEngine::additive, SampleEngine::spectral}) {
        CAPTURE(static_cast<int>(which));
        Rig a(s);
        auto p = setting(which);
        p[P::timeMode] = static_cast<float>(vn::TimeMode::stretch);
        p[P::timeSpeed] = 0.0f;
        p[P::start] = 0.5f;
        p[P::mod1On] = 1.0f;
        p[P::mod1Mode] = static_cast<float>(vn::ModMode::sync);
        p[P::mod1Shape] = static_cast<float>(vn::ModShape::rampUp);
        p[P::mod1Rate] = 5.0f;
        p[P::mod1Depth] = 1.0f;
        vn::ModRoutes routes{};
        routes[0] = vn::Matrix::route(vn::ModSource::mod1, P::start, 0.5f);
        a.e.setRoutes(routes);
        a.strike(p);
        std::array<float, kBlock> left{}, right{};
        constexpr int bar = 96000, block = 192;
        for (int i = 0; i < 4 * bar + bar / 8; i += block) {
            const bool down = i >= 2 * bar;
            if (i == 2 * bar) {
                p[P::mod1Rate] = 4.0f;
                p[P::mod1Shape] = static_cast<float>(vn::ModShape::rampDown);
            }
            a.e.process(p, {120.0, 4.0 * i / bar, true}, {}, left.data(), right.data(), block);
            if (i % (bar / 8) == 0) {
                CAPTURE(i, a.lead().windowStart);
                const int cycle = down ? 2 * bar : bar;
                const double phase = static_cast<double>(i % cycle) / cycle;
                CHECK(a.lead().playhead == Catch::Approx(down ? 1.0 - phase : phase).margin(0.01));
                if (i == 3 * bar) {
                    float top = 0.0f;
                    for (int n = 0; n < block; ++n)
                        top = std::max(top, std::abs(left[static_cast<std::size_t>(n)]));
                    CHECK(top > 0.005f);
                }
            }
        }
    }
}

TEST_CASE("A stopped reverse slice starts and scrubs from its leading edge, clear of its end fade", "[engine][cell]") {
    auto s = tones();
    s->sliceCount = 1;
    s->slices = {0, s->length};
    for (const auto which :
         {SampleEngine::classic, SampleEngine::granular, SampleEngine::additive, SampleEngine::spectral}) {
        CAPTURE(static_cast<int>(which));
        Rig a(s);
        auto p = setting(which);
        p[P::playMode] = static_cast<float>(PlayMode::slice);
        p[P::sliceTrigger] = static_cast<float>(vn::SliceTrigger::oneShot);
        p[P::direction] = static_cast<float>(Direction::reverse);
        p[P::timeMode] = static_cast<float>(vn::TimeMode::stretch);
        p[P::timeSpeed] = 0.0f;
        p[P::loopLength] = 0.4f;
        p[P::start] = 0.4f;
        a.strike(p, vn::kSliceBaseNote);
        for (float start : {0.4f, 0.2f}) {
            CAPTURE(start);
            p[P::start] = start;
            CHECK(peak(render(a.e, p, 48).left, 8192) > 0.005f);
            const auto& voice = a.lead();
            CHECK(voice.playhead == Catch::Approx(voice.windowEnd - 1.0 / s->length).margin(0.0001));
        }
    }
}

TEST_CASE("At zero Speed a backward scrub in Beats leaves the old hit behind", "[engine][cell]") {
    const auto source = silentMiddle();
    for (float initialSpeed : {0.0f, 1.0f}) {
        CAPTURE(initialSpeed);
        Rig a(source);
        auto p = setting(SampleEngine::classic);
        p[P::timeMode] = static_cast<float>(vn::TimeMode::beats);
        p[P::timeSpeed] = initialSpeed;
        p[P::start] = 0.8f;
        a.strike(p);
        CHECK(peak(render(a.e, p, 16).left, 2048) > 0.01f);
        p[P::timeSpeed] = 0.0f;
        p[P::start] = 0.35f;
        CHECK(peak(render(a.e, p, 64).left, 8192) < 0.001f);
        p[P::start] = 0.0f;
        CHECK(peak(render(a.e, p, 64).left, 8192) > 0.01f);
        p[P::timeSpeed] = 1.0f;
        CHECK(peak(render(a.e, p, 16).left, 2048) > 0.01f);
    }
}

TEST_CASE("Freeze scrubs the start in both directions, while zero Speed holds the head where it is", "[engine][cell]") {
    auto s = tones();
    for (const auto which : engines)
        for (const auto dir : {Direction::forward, Direction::reverse}) {
            CAPTURE(static_cast<int>(which), static_cast<int>(dir));
            Rig a(s);
            auto p = setting(which);
            p[P::direction] = static_cast<float>(dir);
            p[P::loopLength] = 0.5f;
            a.strike(p);
            a.play(p, 2048);
            p[P::timeSpeed] = 0.0f;
            a.play(p, 2048);
            const float at = a.lead().playhead;
            CHECK(at > 0.05f);
            CHECK(at < 0.45f);
            a.play(p, 1001);
            CHECK(a.lead().playhead == at);
            p[P::freeze] = 1.0f;
            p[P::timeSpeed] = 1.0f;
            for (float start : {0.2f, 0.4f}) {
                p[P::start] = start;
                const auto sound = render(a.e, p, 32);
                CHECK(peak(sound.left, 4096) > 0.005f);
                const auto& voice = a.lead();
                const float edge = dir == Direction::reverse ? voice.windowEnd - 1.0f / 24000.0f : voice.windowStart;
                CHECK(voice.playhead == Catch::Approx(edge).margin(1.0e-6));
                CHECK(voice.windowStart == Catch::Approx(start).margin(0.001));
                CHECK(a.e.telemetry().leadReverse == (dir == Direction::reverse));
            }
        }
}

TEST_CASE("Each shared engine keeps the pitches on the two sides after its attack, even at half speed",
          "[engine][cell]") {
    auto s = tones(true);
    for (const auto which : engines) {
        CAPTURE(static_cast<int>(which));
        Rig a(s);
        auto p = setting(which);
        p[P::timeSpeed] = 0.5f;
        a.strike(p);
        const auto sound = render(a.e, p, 90);
        CHECK(pitchOf(sound.left, 6500, kRate) == Catch::Approx(440.0).epsilon(0.02));
        CHECK(pitchOf(sound.right, 6500, kRate) == Catch::Approx(660.0).epsilon(0.02));
    }
}

TEST_CASE("Grain Spread pans individual grains on a centred note, and each new note takes its own engine",
          "[engine][cell]") {
    auto s = tones();
    Rig a(s);
    auto p = setting(SampleEngine::granular);
    p[vn::sampleParam(F::spread)] = 1.0f;
    a.strike(p);
    const auto sound = render(a.e, p, 36);
    double side = 0.0;
    for (std::size_t i = 0; i < sound.left.size(); ++i)
        side += std::abs(sound.left[i] - sound.right[i]);
    CHECK(side > 1.0);
    CHECK(a.e.telemetry().grainCount > 0);
    p[P::engine] = static_cast<float>(SampleEngine::spectral);
    a.play(p, 64);
    CHECK(a.e.telemetry().leadEngine == SampleEngine::granular);
    a.strike(p, 76);
    a.play(p, 4096);
    CHECK(a.e.telemetry().leadEngine == SampleEngine::spectral);
    CHECK(a.e.telemetry().activeVoices == 2);
    const auto& levels = a.e.telemetry().spectralLevel;
    CHECK(*std::max_element(levels.begin(), levels.end()) > -40.0f);
}

TEST_CASE("A per-key matrix route shifts the partials by the velocity of the key that plays them", "[engine][cell]") {
    auto s = tones();
    Rig a(s);
    auto p = setting(SampleEngine::additive);
    p[P::ampRelease] = 10.0f;
    vn::ModRoutes routes{};
    const auto shift = vn::sampleParam(F::shift);
    const auto dest = vn::Matrix::destFor(shift);
    REQUIRE(dest);
    routes[0].source = vn::ModSource::vel;
    routes[0].dest = *dest;
    routes[0].amount = static_cast<float>(200.0 / vn::Matrix::destInfo(*dest).reach);
    a.e.setRoutes(routes);
    a.strike(p, 69, 0.25f);
    const auto sound = render(a.e, p, 60);
    CHECK(a.e.telemetry().modulated[shift] == Catch::Approx(50.0).margin(0.01));
    CHECK(pitchOf(sound.left, 4096, kRate) == Catch::Approx(490.0).epsilon(0.01));
    a.strike(p, 72, 0.8f);
    a.play(p, 512);
    CHECK(a.e.telemetry().modulated[shift] == Catch::Approx(160.0).margin(0.01));
    a.e.noteOff(72);
    a.play(p, 4096);
    CHECK(a.e.telemetry().modulated[shift] == Catch::Approx(50.0).margin(0.01));
}

TEST_CASE("Realtime thinning follows Taps from the matrix, and an offline render lifts the budget", "[engine][cell]") {
    auto s = tones(true);
    Rig a(s);
    auto p = setting(SampleEngine::granular);
    p[vn::sampleParam(F::density)] = 10.0f;
    p[vn::sampleParam(F::spacing)] = 0.1f;
    vn::ModRoutes routes{};
    const auto taps = vn::sampleParam(F::taps);
    const auto dest = vn::Matrix::destFor(taps);
    REQUIRE(dest);
    routes[0].source = vn::ModSource::wheel;
    routes[0].dest = *dest;
    routes[0].amount = 1.0f;
    a.e.setRoutes(routes);
    a.strike(p);
    const auto& t = a.e.telemetry();
    const vn::Expression up{.modWheel = 1.0f};
    const auto audio = render(a.e, p, 32, {}, up);
    REQUIRE(peak(audio.left) > 0.01f);
    CHECK(t.modulated.choice(taps) == 7);
    CHECK(t.tapShare.back() < 1.0f);
    a.e.setNonRealtime(true);
    const auto bounce = render(a.e, p, 32, {}, up);
    REQUIRE(peak(bounce.left) > 0.01f);
    for (float share : t.tapShare)
        CHECK(share == 1.0f);
}

TEST_CASE("The oscillators keep playing their own waveform under every engine choice", "[engine][cell]") {
    vn::Engine e;
    e.prepare(kRate, kBlock);
    for (const auto mode : {PlayMode::wavescan, PlayMode::loopSynth}) {
        auto p = setting(SampleEngine::classic);
        p[P::source] = 0.0f;
        p[P::playMode] = static_cast<float>(mode);
        e.reset();
        e.noteOn(60, 0.8f);
        const auto classic = render(e, p, 8);
        REQUIRE(peak(classic.left) > 0.005f);
        for (const auto which : engines) {
            CAPTURE(static_cast<int>(which), static_cast<int>(mode));
            e.reset();
            p[P::engine] = static_cast<float>(which);
            e.noteOn(60, 0.8f);
            const auto sound = render(e, p, 8);
            CHECK(e.telemetry().leadEngine == SampleEngine::classic);
            CHECK(sound.left == classic.left);
            CHECK(sound.right == classic.right);
        }
    }
}

TEST_CASE("The engines play a full keyboard, change rates, move cuts and replace samples without allocating or freeing",
          "[engine][cell]") {
    auto mono = tones(), stereo = tones(true);
    vn::Engine e;
    std::uint32_t generation = 0;
    std::array<float, 333> l{}, r{};
    for (double rate : {8000.0, 44100.0, 96000.0, 192000.0}) {
        e.prepare(rate, 333);
        for (const auto which : engines) {
            CAPTURE(rate, static_cast<int>(which));
            auto p = setting(which);
            bool finite = true;
            int voices = 0;
            std::size_t allocations = 0, frees = 0;
            {
                hba::core::test::Allocations count;
                e.reset();
                e.setUserSample(stereo, ++generation);
                for (int i = 0; i < vn::kMaxVoices; ++i)
                    e.noteOn(48 + i, 0.9f);
                for (int i = 0; i < 21; ++i) {
                    if (i == 8)
                        e.setUserSample(mono, ++generation);
                    e.setNonRealtime(i >= 12);
                    p[P::start] = static_cast<float>(i % 7) * 0.08f;
                    p[P::loopLength] = i < 10 ? 0.6f : 0.0002f;
                    p[P::direction] = static_cast<float>((i / 4) % 4);
                    p[P::timeSpeed] = i < 7 ? 4.0f : (i < 13 ? 1.0e-10f : 0.0f);
                    p[P::dacClock] = i < 10 ? 48000.0f : 4000.0f;
                    p[P::freeze] = i >= 16 ? 1.0f : 0.0f;
                    for (int n : {0, 1, 7, 33, 333}) {
                        e.process(p, {}, {}, l.data(), r.data(), n);
                        for (int j = 0; j < n; ++j) {
                            const auto k = static_cast<std::size_t>(j);
                            finite = finite && std::isfinite(l[k]) && std::isfinite(r[k]);
                        }
                    }
                    if (i == 9) {
                        voices = e.telemetry().activeVoices;
                        e.noteOn(75, 0.4f);
                    }
                }
                e.allNotesOff();
                allocations = count.allocated();
                frees = count.freed();
            }
            CHECK(allocations == 0);
            CHECK(frees == 0);
            CHECK(finite);
            CHECK(voices == vn::kMaxVoices);
            CHECK(e.telemetry().userGeneration == generation);
        }
    }
}

TEST_CASE("Replacing imports while suspended retains only the latest unpublished sound", "[engine][cell]") {
    vn::Engine engine;
    engine.prepare(kRate, kBlock);
    std::weak_ptr<const vn::SampleData> previous;
    for (std::uint32_t generation = 1; generation <= 20; ++generation) {
        auto sound = std::make_shared<vn::SampleData>();
        engine.setUserSample(sound, generation);
        CHECK(previous.expired());
        previous = sound;
    }
    CHECK_FALSE(previous.expired());
    (void)render(engine, dryParams(), 1);
    CHECK(engine.telemetry().userGeneration == 20u);
    CHECK_FALSE(previous.expired());
}

TEST_CASE("A held head shows the grain on its last sample and facing the way its read reflects", "[engine][cell]") {
    auto s = tones();
    Rig a(s);
    auto p = setting(SampleEngine::granular);
    p[P::direction] = static_cast<float>(Direction::pingPong);
    p[P::timeSpeed] = 0.0f;
    p[P::loopLength] = 0.001f; // 24 frames
    p[vn::sampleParam(F::size)] = 100.0f;
    p[vn::sampleParam(F::density)] = 1.0f;
    p[vn::sampleParam(F::jitter)] = 0.0f;
    a.strike(p);
    a.play(p, 2560);
    const auto& t = a.e.telemetry();
    REQUIRE(t.leadPingPong);
    for (int tick = 2560; tick < 2560 + 48; ++tick) {
        a.play(p, 1);
        REQUIRE(t.grainCount == 1);
        const auto& mark = t.grains[0];
        const int phase = tick % 48;
        CHECK(mark.at * 24000.0 == Catch::Approx(phase < 24 ? phase : 47 - phase).margin(0.001));
        CHECK((mark.seconds < 0.0f) == (phase >= 24));
    }
}
