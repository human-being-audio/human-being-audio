// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "engine_pictures.h"
#include "fake_model.h"
#include "seam.h"
#include "vn/engine.h"
#include "vn/sample_engine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <memory>
#include <numbers>
#include <thread>
#include <vector>

namespace {
using namespace vn;
using F = hba::core::SampleField;
using P = vn::ParamId;
namespace pictures = vn::ui::pictures;

struct Scene {
    ui::FakeModel model;
    ui::Context ctx{model};

    void play(SampleEngine which) {
        model.set(P::engine, static_cast<float>(which));
        model.play(true);
        for (int i = 0; i < 5; ++i)
            model.refreshVisuals();
        REQUIRE(model.visuals().leadEngine == which);
    }
};
} // namespace

TEST_CASE("The grain picture follows the key, reverse window, live grains and taper", "[ui][engine]") {
    Scene s;
    s.model.set(P::direction, static_cast<float>(Direction::reverse));
    s.model.set(P::start, 0.2f);
    s.model.set(P::loopLength, 0.5f);
    s.model.set(sampleParam(F::size), 50.0f);
    s.model.set(sampleParam(F::taps), 3.0f);
    s.model.set(sampleParam(F::taper), 2.0f);
    s.play(SampleEngine::granular);
    auto setup = pictures::granular(s.ctx);
    const auto& t = s.model.visuals();
    const auto& v = t.voices[static_cast<std::size_t>(t.leadVoice)];
    const auto sound = setup.sound();
    CHECK(sound.start == v.windowEnd);
    CHECK(sound.end == v.windowStart);
    CHECK(sound.head == v.playhead);
    CHECK(sound.looped());
    CHECK(sound.pitch == t.leadPitch);
    REQUIRE(t.grainCount > 0);
    CHECK(setup.grains().size() == static_cast<std::size_t>(t.grainCount));
    CHECK(setup.grains().front().at == t.grains.front().at);
    CHECK(setup.tapShares().front() == t.tapShare.front());
    CHECK(setup.tapGain(3) == hba::dsp::grainTapGain(3));
    CHECK(setup.tapSeconds(0.3, 0.05) * 32000 == Catch::Approx(hba::dsp::grainTapOffset(1, 0.3, 32000)));
    hba::kit::engines::GranularPicture picture(s.ctx, std::move(setup));
    picture.refresh();
    const double rho = sound.pitch * vault()[12]->rate / t.leadRate;
    CHECK(picture.grainSpan(true) ==
          Catch::Approx(hba::dsp::grainLength(50, t.leadRate, rho, vault()[12]->rate) * rho / vault()[12]->rate));
    for (double x : {0.0, 0.1, 0.4, 0.9, 1.0})
        CHECK(picture.windowAt(x, true) ==
              Catch::Approx(hba::dsp::GrainWindows::exact(static_cast<hba::dsp::GrainTaper>(2), x)));
}

TEST_CASE("Ping-pong grain outlines reflect at the reader's half-frame turns", "[ui][engine]") {
    Scene s;
    s.model.set(P::direction, static_cast<float>(Direction::pingPong));
    s.model.set(P::start, 0.2f);
    s.model.set(P::loopLength, 0.4f);
    s.play(SampleEngine::granular);
    auto setup = pictures::granular(s.ctx);
    const auto hit = setup.sound();
    const double length = vault()[12]->length;
    REQUIRE(hit.pingPongFrames == length);
    const hba::dsp::LoopSpan loop{hit.lo() * length, hit.hi() * length, hba::dsp::LoopWrap::pingPong};
    for (double at : {loop.a - 5.0, loop.a - 0.25, loop.b, loop.b + 260.0, loop.b + 2.5 * loop.length()})
        CHECK(hit.folded(at / length) * length == Catch::Approx(hba::dsp::foldIntoLoop(loop, at)));
}

TEST_CASE("The partial tracks follow the bank at the played clock, cut, pitch and shift", "[ui][engine]") {
    Scene s;
    auto setup = pictures::additive(s.ctx);
    REQUIRE(setup.partials == static_cast<int>(sampleParam(F::partials)));
    REQUIRE(setup.shift == static_cast<int>(sampleParam(F::shift)));
    const float key = setup.key();
    s.model.set(sampleParam(F::formant), 4.0f);
    s.model.set(sampleParam(F::wobble), 0.6f);
    s.model.set(sampleParam(F::oddEven), -0.2f);
    s.model.set(sampleParam(F::inharmonic), 0.3f);
    s.model.set(P::dacClock, 4000.0f);
    s.model.set(P::tune, 7.0f);
    s.model.set(P::start, 0.16f);
    s.model.set(P::loopLength, 0.6f);
    s.model.set(sampleParam(F::shift), 133.0f);
    s.play(SampleEngine::additive);
    CHECK(setup.key() != key);
    const auto tracks = setup.model();
    REQUIRE_FALSE(tracks.partials.empty());
    const auto& sample = *vault()[12];
    const auto columns = tracks.partials.front().hz.size();
    auto params = partialParams(s.model.playedParams());
    params.partials = hba::dsp::kPartialLimit;
    std::array<hba::dsp::PartialPoint, hba::dsp::kPartialLimit> points{};
    const auto hit = setup.sound();
    const double rate = s.model.visuals().leadRate;
    REQUIRE(rate < 4100.0);
    REQUIRE(hit.pitch > 1.1);
    auto file = sampleView(sample);
    file.first = static_cast<std::size_t>(std::lround(hit.lo() * static_cast<double>(sample.length)));
    file.frames = static_cast<std::size_t>(std::lround(hit.hi() * static_cast<double>(sample.length)));
    int compared = 0;
    for (std::size_t c = 0; c < columns; c += 7) {
        const double at = (static_cast<double>(c) + 0.5) * sample.length / static_cast<double>(columns);
        const int count = hba::dsp::partialPicture({sample.partials.get(), file}, at, params, hit.pitch, rate,
                                                   points.data(), hba::dsp::kPartialLimit);
        CHECK(std::count_if(tracks.partials.begin(), tracks.partials.end(),
                            [c](const auto& t) { return t.level[c] > 0; }) == count);
        for (int j = 0; j < count; ++j) {
            const auto& point = points[static_cast<std::size_t>(j)];
            const auto& track = tracks.partials.at(static_cast<std::size_t>(point.slot));
            CHECK(track.hz.at(c) * hit.pitch + params.shift == Catch::Approx(point.hz).margin(0.001));
            CHECK(point.hz < rate * 0.5);
            CHECK(track.level.at(c) > 0.0f);
            ++compared;
        }
    }
    CHECK(compared > 20);
}

TEST_CASE("Spectral draws the measured file, its actual root and the lead voice's output bands", "[ui][engine]") {
    Scene s;
    s.model.set(sampleParam(F::low), 200.f);
    s.model.set(sampleParam(F::high), 8000.f);
    s.play(SampleEngine::spectral);
    auto setup = pictures::spectral(s.ctx);
    for (int i = 0; i < 500 && setup.key() < 0; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    REQUIRE(setup.spectrum());
    const auto pitch = setup.sound().pitch;
    const auto root = static_cast<float>(vault()[12]->rootHz);
    for (double hz : {180.0, 210.0, 800.0, 7800.0, 10000.0}) {
        CHECK(setup.bandGain(hz, 200, 8000) == hba::dsp::spectralBandGain(hz, 200, 8000));
        CHECK(setup.combGain(hz, 0.8, pitch) == hba::dsp::spectralCombGain(hz, root * pitch, 0.8));
    }
    CHECK(setup.siftGain(-32, 0.65) == hba::dsp::spectralSiftGain(-32, 0.65));
    const auto live = setup.live();
    const auto& t = s.model.visuals();
    REQUIRE(live.hz.size() == t.spectralLevel.size());
    for (std::size_t i = 0; i < live.hz.size(); ++i) {
        CHECK(live.db.at(i) == t.spectralLevel[i]);
        CHECK(live.hz[i] == Catch::Approx(hba::dsp::SpectralEngine::reportHz(static_cast<int>(i))));
    }
    s.model.play(false);
    CHECK(setup.live().db.empty());
    s.model.set(P::source, kUserSource);
    setup.key();
    CHECK_FALSE(setup.spectrum());
}

TEST_CASE("The seam's picture is the sound the engine plays across it", "[ui][engine][truth]") {
    constexpr double kFs = 48000.0;
    std::vector<float> wave(48000);
    for (std::size_t i = 0; i < wave.size(); ++i) {
        const double t = static_cast<double>(i) / kFs;
        wave[i] = static_cast<float>((0.3 + 0.5 * t) * std::sin(2.0 * std::numbers::pi * 110.3 * t));
    }
    auto source = buildUserSample(wave, kFs, "Rising sine");
    source->rootHz = 440.0;
    for (const auto direction : {Direction::forward, Direction::reverse, Direction::step})
        for (const float crossfade : {0.5f, 1.0f})
            for (const bool zeroLock : {false, true}) {
                Params p;
                for (const auto id : {P::chorusMix, P::delayMix, P::roomMix, P::busDrive, P::limit, P::preamp, P::drift,
                                      P::spread, P::subLevel, P::zEnvAmt, P::velToFilt, P::startRnd, P::velToStart})
                    p[id] = 0.0f;
                p[P::zFreq] = 1.0f;
                p[P::ampAttack] = 1.0f;
                p[P::ampSustain] = 1.0f;
                p[P::bits] = 24.0f;
                p[P::dacClock] = 48000.0f;
                p[P::source] = static_cast<float>(kUserSource);
                p[P::start] = 0.2f;
                p[P::loopLength] = 0.08f;
                p[P::loopXfade] = crossfade;
                p[P::direction] = static_cast<float>(direction);
                p[P::zeroLock] = zeroLock ? 1.0f : 0.0f;
                const auto picture = ui::seam::stream(*source, p, 0);
                const auto count = picture.played.size();

                Engine engine;
                engine.prepare(kFs, 256);
                engine.setUserSample(source, 1);
                std::array<float, 256> l{}, r{};
                engine.process(p, {}, {}, l.data(), r.data(), 256);
                engine.noteOn(69, 0.9f);
                std::vector<float> sound;
                while (sound.size() < 2 * count + 8192) {
                    engine.process(p, {}, {}, l.data(), r.data(), 256);
                    sound.insert(sound.end(), l.begin(), l.end());
                }
                // One source sample an output sample: the seam comes a window after the note's start, and the picture
                // begins `shown` samples before it. The converter and filters move the sound a few samples either way.
                const auto seam = ui::seamOf(*source, p, 0);
                const auto from = static_cast<std::size_t>(seam.window.b - seam.window.a - picture.shown) + 460;
                double least = 1.0;
                for (std::size_t late = 0; late < 32; ++late) {
                    double cross = 0.0, power = 0.0;
                    for (std::size_t i = 480; i < count; ++i) {
                        const double x = static_cast<double>(picture.played[i]);
                        cross += x * static_cast<double>(sound[from + i - 480 + late]);
                        power += x * x;
                    }
                    const double gain = cross / power;
                    double apart = 0.0;
                    for (std::size_t i = 480; i < count; ++i)
                        apart = std::max(apart, std::abs(static_cast<double>(picture.played[i]) -
                                                         static_cast<double>(sound[from + i - 480 + late]) / gain));
                    least = std::min(least, apart);
                }
                INFO("direction " << static_cast<int>(direction) << ", crossfade " << crossfade << ", zero lock "
                                  << zeroLock << ": " << least << " apart at most");
                CHECK(least < 0.04);
            }
}
