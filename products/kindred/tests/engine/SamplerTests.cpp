// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <hba/core/test/allocations.h>
#include "convert.h"
#include <hba/core/test/render_clock.h>
#include <hba/core/test/sweep.h>
#include <hba/dsp/spectral_engine.h>
#include <kd/hit_level.h>
#include <kd/engine.h>
#include <kd/pad_envelope.h>
#include <kd/sampler.h>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <numbers>
#include <random>
#include <regex>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>
namespace {
using F = kd::PadField;
using kd::ParamId;
struct Rig {
    kd::Sampler sampler;
    kd::Params params;
    kd::Beat beat;
    kd::Labels labels = kd::defaultLabels();
    std::vector<float> pcm = std::vector<float>(960, .5f);
    std::array<kd::Audition, kd::kPads> sounds{};
    std::array<float, 4096> l{}, r{};
    double rate;
    explicit Rig(double hz = 48000) : rate(hz) {
        sampler.prepare(rate);
        for (auto& s : sounds)
            s = {pcm, {}, rate};
        params[ParamId::matchHits] = 0;
        // Output at unity, so a level a test reads is the pad's own.
        params[ParamId::level] = 0;
        for (std::size_t i = 0; i < kd::kPads; ++i)
            pad(i, F::release) = 5;
    }
    // Every pad plays `pcm` unless a test gives it its own. The pads point into it, so a new length goes through here,
    // which points them all again.
    void source(std::size_t frames, float value) {
        pcm.assign(frames, value);
        for (auto& s : sounds)
            s = {pcm, {}, rate};
    }
    float& pad(std::size_t i, F f) { return params[kd::padParam(static_cast<int>(i), f)]; }
    void mode(std::size_t i, kd::PadMode m) { pad(i, F::mode) = static_cast<float>(m); }
    void engine(std::size_t i, kd::PadEngine e) { pad(i, F::engine) = static_cast<float>(e); }
    // Additive's pads have their models made, and Spectral's their spectra measured, as the worker makes them once
    // they ask.
    void load(const kd::SoundKeys& keys = {}, kd::KitAudio* view = nullptr, bool makeModels = true) {
        kd::KitAudio made{};
        REQUIRE(sampler.publish(sampler.request(), sounds, labels, keys, &made));
        if (view)
            *view = made;
        sampler.controls(beat, keys);
        sampler.begin(params);
        const auto asked = sampler.takeAnalysisAsks();
        for (std::size_t i = 0; i < kd::kPads; ++i) {
            if (makeModels && (asked.partials & (1u << i)))
                REQUIRE(kd::analysePartials(made[i]));
            if (makeModels && (asked.spectra & (1u << i)))
                REQUIRE(kd::measureSpectrum(made[i]));
        }
    }
    void begin() { sampler.begin(params); }
    void play(int frames) {
        REQUIRE(static_cast<std::size_t>(frames) <= l.size());
        l.fill(0);
        r.fill(0);
        sampler.addTo(l.data(), r.data(), frames, 1);
    }
};
float largestStep(const std::vector<float>& x) {
    float most = 0;
    for (std::size_t n = 1; n < x.size(); ++n)
        most = std::max(most, std::abs(x[n] - x[n - 1]));
    return most;
}
std::vector<float> sine(std::size_t frames, double hz, double rate, float amplitude) {
    std::vector<float> out(frames);
    for (std::size_t n = 0; n < frames; ++n)
        out[n] = static_cast<float>(amplitude * std::sin(2 * std::numbers::pi * hz * static_cast<double>(n) / rate));
    return out;
}
} // namespace

TEST_CASE("Kit sums both buses, honours velocity and chokes only the open hat") {
    Rig a;
    a.pad(0, F::pan) = -1;
    a.pad(4, F::pan) = 1;
    a.params[ParamId::airLevel] = static_cast<float>(20 * std::log10(.5));
    a.sounds[3].gain = 0;
    a.load();
    a.sampler.noteOn(0, .5f);
    a.sampler.noteOn(4, 1);
    a.play(256);
    CHECK(std::abs(a.l[200] - .25f) < 1.e-5f);
    CHECK(std::abs(a.r[200] - .25f) < 1.e-5f);
    a.sampler.noteOn(3, 1);
    a.play(400);
    CHECK(a.r[390] == 0);
    CHECK(a.l[390] > .24f);
}
TEST_CASE("Kit routes pads to stereo aux outputs, nulls against Main, falls back when disabled, and crossfades cleanly",
          "[multiout]") {
    const auto makeBuffers = [](int frames) {
        struct Buffers {
            std::vector<float> mainL, mainR;
            std::array<std::vector<float>, kd::kPads> auxL, auxR;
            kd::AuxOutputs aux{};
            explicit Buffers(int n) : mainL(static_cast<std::size_t>(n)), mainR(static_cast<std::size_t>(n)) {
                for (std::size_t i = 0; i < kd::kPads; ++i) {
                    auxL[i].assign(static_cast<std::size_t>(n), 0.f);
                    auxR[i].assign(static_cast<std::size_t>(n), 0.f);
                    aux[i] = {auxL[i].data(), auxR[i].data()};
                }
            }
        };
        return Buffers(frames);
    };

    constexpr int kFrames = 512;
    // Reference: all pads on Main, with non-unity Output, Body and Air levels.
    Rig ref;
    ref.params[ParamId::level] = -6;
    ref.params[ParamId::bodyLevel] = -3;
    ref.params[ParamId::airLevel] = -5;
    ref.pad(0, F::pan) = -1;
    ref.pad(1, F::pan) = 0.5f;
    ref.pad(4, F::pan) = 1;
    ref.load();
    ref.sampler.noteOn(0, 0.8f);
    ref.sampler.noteOn(1, 0.6f);
    ref.sampler.noteOn(4, 1.0f);
    ref.play(kFrames);

    // Multi-out: pad 0 -> aux 1 (Kick), pad 1 -> aux 2 (Snare), pad 4 -> Main (0).
    Rig multi;
    multi.params = ref.params;
    multi.pad(0, F::output) = 1;
    multi.pad(1, F::output) = 2;
    multi.pad(4, F::output) = 0;
    multi.load();
    multi.sampler.noteOn(0, 0.8f);
    multi.sampler.noteOn(1, 0.6f);
    multi.sampler.noteOn(4, 1.0f);
    auto bufs = makeBuffers(kFrames);
    multi.sampler.addTo(bufs.mainL.data(), bufs.mainR.data(), kFrames, 1, bufs.aux);

    // Isolation: Main has only pad 4 (panned right), aux 1 has only pad 0 (panned left), aux 2 has only pad 1.
    CHECK(std::abs(bufs.mainL[200]) == 0.f);
    CHECK(std::abs(bufs.mainR[200]) > 0.1f);
    CHECK(std::abs(bufs.auxL[0][200]) > 0.1f);
    CHECK(std::abs(bufs.auxR[0][200]) == 0.f);
    CHECK(std::abs(bufs.auxL[1][200]) > 0.05f);
    CHECK(std::abs(bufs.auxR[1][200]) > 0.05f);
    for (std::size_t b = 2; b < kd::kPads; ++b) {
        CHECK(std::ranges::all_of(bufs.auxL[b], [](float v) { return v == 0.f; }));
        CHECK(std::ranges::all_of(bufs.auxR[b], [](float v) { return v == 0.f; }));
    }

    // Null test: summing Main + all aux outputs matches the stereo all-Main mix exactly (no level jump).
    float maxErr = 0.f;
    for (int n = 0; n < kFrames; ++n) {
        float sumL = bufs.mainL[static_cast<std::size_t>(n)];
        float sumR = bufs.mainR[static_cast<std::size_t>(n)];
        for (std::size_t b = 0; b < kd::kPads; ++b) {
            sumL += bufs.auxL[b][static_cast<std::size_t>(n)];
            sumR += bufs.auxR[b][static_cast<std::size_t>(n)];
        }
        maxErr = std::max(maxErr, std::abs(sumL - ref.l[static_cast<std::size_t>(n)]));
        maxErr = std::max(maxErr, std::abs(sumR - ref.r[static_cast<std::size_t>(n)]));
    }
    CHECK(maxErr < 1.e-6f);

    // Fallback: a pad routed to a disabled (null) aux bus falls back cleanly to Main.
    Rig fb;
    fb.pad(0, F::output) = 3;
    fb.load();
    fb.sampler.noteOn(0, 1.0f);
    kd::AuxOutputs none{};
    std::vector<float> fbL(kFrames, 0.f), fbR(kFrames, 0.f);
    fb.sampler.addTo(fbL.data(), fbR.data(), kFrames, 1, none);
    CHECK(std::abs(fbL[200]) > 0.2f);
    CHECK(std::abs(fbR[200]) > 0.2f);

    // Multiple pads routed to the same aux bus sum cleanly.
    Rig shared;
    shared.pad(0, F::output) = 4;
    shared.pad(1, F::output) = 4;
    shared.load();
    shared.sampler.noteOn(0, 0.5f);
    shared.sampler.noteOn(1, 0.5f);
    auto sBuf = makeBuffers(kFrames);
    shared.sampler.addTo(sBuf.mainL.data(), sBuf.mainR.data(), kFrames, 1, sBuf.aux);
    CHECK(std::ranges::all_of(sBuf.mainL, [](float v) { return v == 0.f; }));
    CHECK(std::abs(sBuf.auxL[3][200] - 0.5f) < 1.e-5f);

    // Live switch crossfades smoothly with no hard step discontinuity.
    Rig live;
    live.source(4800, 0.5f);
    live.pad(0, F::output) = 0;
    live.load();
    live.sampler.noteOn(0, 1.0f);
    auto lBuf = makeBuffers(256);
    live.sampler.addTo(lBuf.mainL.data(), lBuf.mainR.data(), 256, 1, lBuf.aux);
    live.pad(0, F::output) = 1;
    live.begin();
    auto lBuf2 = makeBuffers(256);
    live.sampler.addTo(lBuf2.mainL.data(), lBuf2.mainR.data(), 256, 1, lBuf2.aux);
    // Sum stays flat across the crossfade and aux 1 ramps in without jumping straight to 0.5.
    CHECK(lBuf2.auxL[0][0] < 0.05f);
    CHECK(lBuf2.auxL[0][255] > 0.4f);
    for (std::size_t n = 0; n < 256; ++n)
        CHECK(std::abs(lBuf2.mainL[n] + lBuf2.auxL[0][n] - 0.5f) < 1.e-4f);
}
TEST_CASE(
    "Crossed over to an output, a pad plays through that one alone, and falling silent on the way it starts there",
    "[multiout]") {
    // The same pad never sent anywhere plays beside it: what each output should hold, sample for sample.
    Rig a, main;
    for (auto* rig : {&a, &main}) {
        rig->source(480, .5f);
        rig->load();
    }
    std::array<float, 512> aux{}, side{};
    kd::AuxOutputs outs{};
    outs[0] = {aux.data(), side.data()};
    const auto play = [&](int frames) {
        for (auto* buffer : {&a.l, &a.r, &main.l, &main.r})
            buffer->fill(0);
        aux.fill(0);
        side.fill(0);
        a.sampler.addTo(a.l.data(), a.r.data(), frames, 1, outs);
        main.sampler.addTo(main.l.data(), main.r.data(), frames, 1);
    };
    const auto strike = [&] {
        a.sampler.noteOn(0, 1);
        main.sampler.noteOn(0, 1);
    };
    strike();
    play(64);
    a.pad(0, F::output) = 1;
    a.begin();
    play(256);
    // The 3 ms crossover starts at the next control tick.
    constexpr std::size_t kCrossed = 32 + 144;
    CHECK(a.l[8] > 0);
    REQUIRE(main.l[kCrossed] > 0);
    CHECK(std::all_of(a.l.begin() + kCrossed, a.l.end(), [](float x) { return x == 0; }));
    CHECK(std::equal(aux.begin() + kCrossed, aux.begin() + 256, main.l.begin() + kCrossed));

    // Sent back 40 frames before its sound ends, so it falls silent part way across.
    play(120);
    CHECK(std::equal(aux.begin(), aux.begin() + 120, main.l.begin()));
    a.pad(0, F::output) = 0;
    a.begin();
    play(512);
    REQUIRE(main.l[511] == 0);
    strike();
    play(256);
    REQUIRE(main.l[100] > 0);
    CHECK(std::equal(a.l.begin(), a.l.begin() + 256, main.l.begin()));
    CHECK(std::ranges::all_of(aux, [](float x) { return x == 0; }));
}
TEST_CASE("A hit on a silent pad plays its pan at once, though a pan move was still gliding when the pad fell silent") {
    // The hit as a new instance plays it: panned hard left from its first sample.
    const auto hit = [](Rig& a) {
        a.pad(0, F::pan) = -1;
        a.begin();
        a.sampler.noteOn(0, 1);
        a.play(512);
        return std::pair{std::vector<float>(a.l.begin(), a.l.begin() + 512),
                         std::vector<float>(a.r.begin(), a.r.begin() + 512)};
    };
    Rig fresh;
    fresh.load();
    const auto [left, right] = hit(fresh);
    REQUIRE(left[1] > .1f);
    // Panned right, then left at a control tick: the sends glide 3 ms toward the left, and the pad falls silent at
    // 64 frames into it, by a host's reset or by its sound ending.
    for (const bool reset : {true, false}) {
        CAPTURE(reset);
        Rig a;
        a.source(reset ? 48000 : 800, .5f);
        a.pad(0, F::pan) = 1;
        a.pad(0, F::release) = 0;
        a.load();
        a.sampler.noteOn(0, 1);
        a.play(736);
        a.pad(0, F::pan) = -1;
        a.begin();
        a.play(64);
        if (reset)
            a.sampler.suspend();
        a.pad(0, F::release) = 5;
        a.play(1024);
        REQUIRE(std::ranges::all_of(a.l, [](float v) { return v == 0; }));
        const auto [l, r] = hit(a);
        CHECK(l == left);
        CHECK(r == right);
    }
}
TEST_CASE("A loop plays Start to End, repeats from Loop across seams, releases on note off and then stays silent") {
    Rig a;
    a.mode(1, kd::PadMode::loop);
    a.pad(1, F::loop) = .25f;
    a.pad(1, F::end) = .75f;
    a.load();
    a.sampler.noteOn(1, 1);
    a.play(4096);
    for (std::size_t i = 0; i < 4096; ++i)
        REQUIRE(std::abs(a.l[i] - .5f) < 1.e-5f);
    a.sampler.noteOff(1);
    a.play(512);
    CHECK(a.l[10] > .4f);
    CHECK(a.l[260] == 0);
}
TEST_CASE("Tune reads the file faster and a one shot ignores key up") {
    Rig a;
    a.pad(0, F::tune) = 12;
    a.pad(0, F::release) = 1;
    a.load();
    a.sampler.noteOn(0, 1);
    a.sampler.noteOff(0);
    a.play(1024);
    CHECK(a.l[300] > .49f);
    CHECK(a.l[479] > 0);
    CHECK(a.l[480] == 0);
}
TEST_CASE("Kit rejects stale or malformed banks and a reset cannot replay an old hit") {
    Rig a;
    auto old = a.sampler.request();
    a.load();
    CHECK_FALSE(a.sampler.publish(old, a.sounds, a.labels));
    a.sampler.noteOn(2, 1);
    a.sampler.reset();
    a.begin();
    a.sampler.noteOn(2, 1);
    a.play(512);
    CHECK(*std::max_element(a.l.begin(), a.l.end()) == 0);
    a.sounds[5].sourceRate = 0;
    CHECK_FALSE(a.sampler.publish(a.sampler.request(), a.sounds, a.labels));
    a.sounds[5].sourceRate = 48000;
    auto bad = a.labels;
    bad[2] = 6;
    CHECK_FALSE(a.sampler.publish(a.sampler.request(), a.sounds, bad));
}
TEST_CASE("An idle mute cannot leak the next attack") {
    Rig a;
    a.load();
    a.play(256);
    a.pad(0, F::mute) = 1;
    a.begin();
    a.play(256);
    a.sampler.noteOn(0, 1);
    a.play(256);
    CHECK(*std::max_element(a.l.begin(), a.l.end()) == 0);
}
TEST_CASE("Holding a MIDI loop survives a mouse release and stopping the beat") {
    Rig a;
    a.mode(5, kd::PadMode::loop);
    for (std::size_t i = 0; i < 5; ++i)
        a.sounds[i] = {};
    a.load();
    a.sampler.noteOn(5, 1);
    a.play(256);
    a.sampler.beat(true);
    a.begin();
    a.play(512);
    CHECK(a.l[511] == .5f);
    a.sampler.preview(5, false);
    a.sampler.beat(false);
    a.begin();
    a.play(512);
    CHECK(a.l[511] == .5f);
    a.sampler.noteOff(5);
    a.play(512);
    CHECK(a.l[511] == 0);
}
TEST_CASE("A tap within one audio block triggers and then releases a loop") {
    Rig a;
    a.mode(0, kd::PadMode::loop);
    a.load();
    a.sampler.preview(0, true);
    a.sampler.preview(0, false);
    a.begin();
    a.play(64);
    CHECK(a.l[20] == .5f);
    a.begin();
    a.play(512);
    CHECK(a.l[511] == 0);
}
TEST_CASE("A bank change keeps a held, unchanged pad alive across repeated swaps but retires replaced sounds") {
    Rig a;
    a.mode(0, kd::PadMode::loop);
    kd::SoundKeys keys{};
    keys[0][0] = 1;
    a.load(keys);
    a.sampler.noteOn(0, 1);
    for (int i = 0; i < 10; ++i) {
        a.play(512);
        CHECK(a.l[511] == .5f);
        a.labels[8] = static_cast<std::uint8_t>(i);
        a.load(keys);
    }
    keys[0][0] = 2;
    a.load(keys);
    a.play(512);
    CHECK(a.l[511] == 0);
}
TEST_CASE("An 8 kHz source can be pitched down an octave") {
    Rig a;
    a.sounds[1].sourceRate = 8000;
    a.pad(1, F::tune) = -12;
    a.load();
    a.sampler.noteOn(1, 1);
    a.play(4096);
    a.play(4096);
    CHECK(a.l[4000] > .49f);
}
TEST_CASE("A whole-file loop keeps its exact period, dipping through silence at a seam with nothing either side") {
    Rig a;
    std::fill(a.pcm.begin(), a.pcm.end(), 0.f);
    a.pcm[160] = 1;
    a.mode(0, kd::PadMode::loop);
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(4096);
    CHECK(a.l[160] == 1);
    CHECK(a.l[1120] == 1);
    CHECK(a.l[4000] == 1);
    a.play(4096);
    CHECK(a.l[864] == 1);
}
TEST_CASE("Repitch is band-limited: a fractional shift keeps the tone and folds nothing back at 48 kHz",
          "[engine][truth]") {
    for (const double tune : {7.3, 15.5, -5.0}) {
        CAPTURE(tune);
        Rig a;
        const auto at = [](double n, double hz) { return .7 * std::sin(2 * std::numbers::pi * hz * n / 48000.); };
        std::vector<float> low(48000), high(48000);
        // Read faster, the second tone would land past 24 kHz and fold back, so all that should come of it is silence.
        const double speed = std::exp2(tune / 12);
        const double wanted = 6000, folding = 24000 / speed + 500;
        for (std::size_t n = 0; n < low.size(); ++n) {
            low[n] = static_cast<float>(at(static_cast<double>(n), wanted));
            high[n] = static_cast<float>(at(static_cast<double>(n), folding));
        }
        a.sounds[0] = {low, high, 48000};
        a.pad(0, F::tune) = static_cast<float>(tune);
        a.load();
        a.sampler.noteOn(0, 1);
        a.play(4096);
        double pass = 0, reject = 0;
        for (std::size_t n = 512; n < a.l.size(); ++n) {
            pass = std::max(pass, std::abs(a.l[n] - at(static_cast<double>(n) * speed, wanted)));
            if (speed > 1)
                reject = std::max(reject, static_cast<double>(std::abs(a.r[n])));
        }
        CAPTURE(pass, reject);
        CHECK(pass < .0015);
        CHECK(reject < .0007);
    }
}
TEST_CASE("The envelope rises, holds, decays to sustain and releases from where it is") {
    Rig a;
    a.mode(2, kd::PadMode::gate);
    a.pad(2, F::attack) = 2;
    a.pad(2, F::hold) = 3;
    a.pad(2, F::decay) = 4;
    a.pad(2, F::sustain) = .25f;
    a.pad(2, F::release) = 2;
    a.load();
    a.sampler.noteOn(2, 1);
    a.play(512);
    CHECK(a.l[0] == 0);
    CHECK(std::abs(a.l[48] - .25f) < 1.e-6f);
    CHECK(a.l[200] == .5f);
    CHECK(std::abs(a.l[336] - .5f * .4375f) < 1.e-5f);
    CHECK(std::abs(a.l[500] - .125f) < 1.e-6f);
    a.sampler.noteOff(2);
    a.play(128);
    CHECK(std::abs(a.l[48] - .03125f) < 1.e-5f);
    CHECK(a.l[96] == 0);
}
TEST_CASE("Position follows the read on the file as it lies and stops at the region's end") {
    Rig a;
    a.pad(0, F::tune) = 12;
    a.pad(1, F::reverse) = 1;
    a.load();
    a.sampler.noteOn(0, 1);
    a.sampler.noteOn(1, 1);
    a.play(120);
    CHECK(std::abs(a.sampler.position(0) - .25f) < 3.f / 960);
    // Reversed, it reads from the file's end toward its start.
    CHECK(std::abs(a.sampler.position(1) - (1 - 120.f / 960)) < 3.f / 960);
    CHECK(a.sampler.position(2) < 0);
    a.play(120);
    CHECK(std::abs(a.sampler.position(0) - .5f) < 3.f / 960);
    a.play(240);
    CHECK(a.sampler.position(0) < 0);
}
TEST_CASE("A reversed Granular pad's grains lie on the file as it lies, inside its region, and read toward its start") {
    Rig a;
    const auto tone = sine(48000, 220, 48000, .5f);
    a.sounds[0] = a.sounds[1] = {tone, {}, 48000};
    for (const std::size_t i : {std::size_t{0}, std::size_t{1}}) {
        a.engine(i, kd::PadEngine::granular);
        a.mode(i, kd::PadMode::gate);
        a.pad(i, F::start) = .25f;
        a.pad(i, F::end) = .75f;
    }
    a.pad(1, F::reverse) = 1;
    a.load();
    const auto& report = a.sampler.report();
    a.sampler.noteOn(0, 1);
    a.sampler.noteOn(1, 1);
    for (int k = 0; k < 20; ++k)
        a.play(512);
    REQUIRE(report.grainCount[0] > 0);
    REQUIRE(report.grainCount[1] > 0);
    // Forward from .25 and reversed from .75 (its Start, on the file as it lies), each a fifth of a second in.
    for (std::size_t g = 0; g < report.grainCount[0]; ++g) {
        CHECK(report.grains[0][g].at >= .25f - 1e-3f);
        CHECK(report.grains[0][g].at < .5f);
        CHECK(report.grains[0][g].seconds >= 0);
    }
    for (std::size_t g = 0; g < report.grainCount[1]; ++g) {
        CHECK(report.grains[1][g].at <= .75f + 1e-3f);
        CHECK(report.grains[1][g].at > .5f);
        CHECK(report.grains[1][g].seconds <= 0);
    }
    CHECK(std::abs(a.sampler.position(1) - (.75f - 20 * 512.f / 48000)) < 1e-3f);
}
TEST_CASE("Spectral's Low and High act on the frequencies a pad sounds at its Tune, where the Engine tab draws them",
          "[engine][truth]") {
    // A 1 kHz tone sounds at 2 kHz a Tune of +12 and at 500 Hz at -12; the Engine tab draws its measured row there
    // (SpectralPicture::lift), on the axis Low and High sit on. A band that holds 700 Hz to 1.5 kHz, both measured
    // frequency's neighbours, keeps the tone where the band's law keeps the frequency it sounds at.
    const auto tone = sine(48000, 1000, 48000, .5f);
    const auto level = [&](float tune, float low, float high) {
        Rig a;
        a.sounds[0] = {tone, {}, 48000};
        a.engine(0, kd::PadEngine::spectral);
        a.mode(0, kd::PadMode::gate);
        a.pad(0, F::tune) = tune;
        a.pad(0, F::low) = low;
        a.pad(0, F::high) = high;
        a.load();
        a.sampler.noteOn(0, 1);
        for (int k = 0; k < 8; ++k)
            a.play(1024);
        double sum = 0;
        for (int k = 0; k < 8; ++k) {
            a.play(1024);
            for (int n = 0; n < 1024; ++n)
                sum += static_cast<double>(a.l[static_cast<std::size_t>(n)]) * a.l[static_cast<std::size_t>(n)];
        }
        return 10 * std::log10(sum / (8 * 1024) + 1e-30);
    };
    for (const float tune : {-12.f, 12.f}) {
        CAPTURE(tune);
        const double sounds = 1000 * std::exp2(tune / 12.0);
        const double open = level(tune, 20, 20000);
        for (const auto& [low, high] : {std::pair{700.f, 20000.f}, std::pair{20.f, 1500.f}}) {
            CAPTURE(low, high);
            const double kept = hba::dsp::spectralBandGain(sounds, low, high);
            const double got = level(tune, low, high) - open;
            if (kept >= 1)
                CHECK(std::abs(got) < 1);
            else
                CHECK(got < -40);
        }
    }
}
TEST_CASE("The three points are exact, End exclusive, and a loop repeats [Loop, End) after one pass from Start") {
    Rig a;
    for (std::size_t i = 0; i < a.pcm.size(); ++i)
        a.pcm[i] = static_cast<float>(i) / 1000;
    a.mode(0, kd::PadMode::loop);
    a.pad(0, F::start) = .125f;
    a.pad(0, F::loop) = .25f;
    a.pad(0, F::end) = .5f;
    a.pad(0, F::fade) = 0;
    a.pad(0, F::pan) = -1;
    a.mode(1, kd::PadMode::gate);
    a.pad(1, F::start) = .125f;
    a.pad(1, F::end) = .5f;
    a.pad(1, F::fade) = 0;
    a.pad(1, F::pan) = 1;
    a.load();
    a.sampler.noteOn(0, 1);
    a.sampler.noteOn(1, 1);
    a.play(960);
    CHECK(a.l[0] == a.pcm[120]);
    CHECK(a.l[359] == a.pcm[479]);
    CHECK(a.l[360] == a.pcm[240]);
    CHECK(a.l[599] == a.pcm[479]);
    CHECK(a.l[600] == a.pcm[240]);
    CHECK(a.r[0] == a.pcm[120]);
    CHECK(a.r[359] == a.pcm[479]);
    CHECK(a.r[360] == 0);
    // Points set out of order play the nearest region in order: an End before Start meets it.
    const auto meet = kd::playedRegion(.6, .1, .4, true, kd::minRegionLength(960));
    CHECK(meet.start <= meet.loop);
    CHECK(meet.loop + kd::minRegionLength(960) <= meet.end + 1e-12);
    CHECK(std::abs(meet.start - (.6 + .4 + .1 - 3 * 64. / 960) / 3) < .2);
}
TEST_CASE("Repitch at its own pitch plays the file's own samples") {
    Rig a;
    std::mt19937 noise(7);
    std::uniform_real_distribution<float> any(-1, 1);
    for (auto& v : a.pcm)
        v = any(noise);
    a.mode(0, kd::PadMode::gate);
    a.pad(0, F::fade) = 0;
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(1024);
    for (std::size_t n = 0; n < 960; ++n)
        REQUIRE(a.l[n] == a.pcm[n]);
    CHECK(a.l[960] == 0);
}
TEST_CASE("Reverse plays the region backwards, its points measured in the order it plays") {
    Rig a;
    for (std::size_t i = 0; i < a.pcm.size(); ++i)
        a.pcm[i] = static_cast<float>(i + 1) / 1024.f;
    a.mode(0, kd::PadMode::gate);
    a.pad(0, F::fade) = 0;
    a.pad(0, F::reverse) = 1;
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(512);
    for (std::size_t n = 0; n < 512; ++n)
        REQUIRE(a.l[n] == a.pcm[959 - n]);
    a.mode(1, kd::PadMode::gate);
    a.pad(1, F::fade) = 0;
    a.pad(1, F::reverse) = 1;
    a.pad(1, F::start) = .5f;
    a.pad(1, F::end) = .75f;
    a.sampler.noteOff(0);
    a.play(512);
    a.begin();
    a.sampler.noteOn(1, 1);
    a.play(512);
    CHECK(a.l[0] == a.pcm[479]);
    CHECK(a.l[1] == a.pcm[478]);
    CHECK(a.l[239] == a.pcm[240]);
    CHECK(a.l[240] == 0);
}
TEST_CASE("Granular keeps the hit's onset where it was and as loud, and lasts the region over Speed",
          "[engine][truth]") {
    for (const float speed : {2.f, 1.f, .5f, .25f})
        for (const float tune : {0.f, 7.f, -12.f}) {
            CAPTURE(speed, tune);
            Rig a;
            // A struck tone: a click, then a decaying 180 Hz body.
            std::vector<float> hit(24000);
            for (std::size_t n = 0; n < hit.size(); ++n)
                hit[n] = static_cast<float>(std::exp(-static_cast<double>(n) / 6000.) *
                                            std::sin(2 * std::numbers::pi * 180 * static_cast<double>(n) / 48000.));
            hit[0] = .9f;
            a.sounds[0] = {hit, {}, 48000};
            a.engine(0, kd::PadEngine::granular);
            a.pad(0, F::speed) = speed;
            a.pad(0, F::tune) = tune;
            a.pad(0, F::release) = 1;
            kd::KitAudio view;
            a.load({}, &view);
            const auto out = kd::renderPad(view[0], a.params, 0);
            REQUIRE(out.size() > 4);
            std::size_t onset = 0;
            while (onset * 2 < out.size() && std::abs(out[onset * 2]) < .01f)
                ++onset;
            CHECK(onset == 0);
            if (tune == 0)
                for (std::size_t n = 0; n < 480; ++n)
                    REQUIRE(out[2 * n] == hit[n]);
            // The first 10 ms as loud as the file's own, read at the pad's pitch.
            float first = 0, own = 0;
            for (std::size_t n = 0; n < 480; ++n)
                first = std::max(first, std::abs(out[2 * n]));
            for (std::size_t n = 0; n < static_cast<std::size_t>(480 * std::exp2(tune / 12)); ++n)
                own = std::max(own, std::abs(hit[n]));
            CHECK(std::abs(20 * std::log10(first / own)) < .1);
            const double asked = 24000. / speed;
            const double length = static_cast<double>(out.size() / 2);
            CAPTURE(length, asked);
            CHECK(std::abs(length - asked) <= 1);
            CHECK(std::ranges::all_of(out, [](float v) { return std::isfinite(v); }));
        }
}
namespace {
struct Swept {
    ParamId id;
    float low, high;
};
ParamId padField(F f) { return kd::padParam(0, f); }
const std::array<Swept, 17> kSwept{{{padField(F::end), .05f, 1},
                                    {padField(F::loop), 0, .95f},
                                    {padField(F::start), 0, .9f},
                                    {padField(F::speed), 0, 4},
                                    {padField(F::tune), -24, 24},
                                    {padField(F::level), -48, 6},
                                    {padField(F::pan), -1, 1},
                                    {padField(F::fade), 1, 20},
                                    {padField(F::attack), 0, 400},
                                    {padField(F::hold), 0, 400},
                                    {padField(F::decay), 0, 1000},
                                    {padField(F::sustain), 0, 1},
                                    {padField(F::release), 1, 1000},
                                    {ParamId::tune, -24, 24},
                                    {ParamId::speed, 0, 4},
                                    {ParamId::bodyLevel, -48, 6},
                                    {ParamId::level, -60, 0}}};
// A pad playing a low tone on one engine, loaded once for every setting its sweep plays: Additive's analysis of the
// tone alone cost three times the playing.
struct SweptKit {
    std::vector<float> tone = sine(96000, 55, 48000, .25f);
    Rig rig;
    kd::Params base;
    explicit SweptKit(kd::PadEngine engine) {
        rig.sounds[0] = {tone, {}, 48000};
        rig.engine(0, engine);
        rig.pad(0, F::release) = 60;
        rig.load();
        base = rig.params;
    }
};
void sweepEveryBlock(SweptKit& kit, kd::PadMode mode, kd::PadEngine engine, bool reverse, int block, const Swept& s) {
    using kd::PadMode, kd::PadEngine;
    const auto at = padField;
    CAPTURE(static_cast<int>(mode), static_cast<int>(engine), reverse, block, static_cast<int>(s.id));
    Rig& a = kit.rig;
    a.params = kit.base;
    a.mode(0, mode);
    a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
    // As a host's reset leaves the sampler: no voice, and every value taken at once in the first block.
    a.sampler.suspend();
    // How fast the sound may move at most: the tone at the fastest read, at the loudest gain, plus the steepest of a
    // Fade-long crossing between two places in it.
    const double fastest = 55 * 16 * (s.id == at(F::tune) || s.id == ParamId::tune ? 4 : 1) *
                           (engine == PadEngine::classic && (s.id == at(F::speed) || s.id == ParamId::speed) ? 4 : 1);
    const double loudest = .25 * (s.id == at(F::level) || s.id == ParamId::bodyLevel ? 2 : 1);
    const double bound = 2 * std::numbers::pi * fastest * loudest / 48000 + loudest * 2 * std::numbers::pi / 48 + .002;
    std::vector<float> l(48000 * 2), r(l.size());
    std::size_t blockAt = 0, count = 0;
    for (std::size_t n = 0; n < l.size(); n += static_cast<std::size_t>(block), ++count) {
        // A triangle through the whole range over 40 blocks.
        const double phase = static_cast<double>(count % 40) / 20.;
        const double u = phase < 1 ? phase : 2 - phase;
        a.params[s.id] = static_cast<float>(s.low + (s.high - s.low) * u);
        const float gain =
            s.id == ParamId::level ? static_cast<float>(hba::dsp::dbToGain(a.params[ParamId::level])) : 1.f;
        a.begin();
        if (n >= blockAt) {
            if (mode != PadMode::loop)
                a.sampler.noteOff(0);
            a.sampler.noteOn(0, 1);
            blockAt = n + 9000;
        } else if (mode == PadMode::gate && n + 4000 >= blockAt)
            a.sampler.noteOff(0);
        const auto frames = static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(block), l.size() - n));
        a.sampler.addTo(l.data() + n, r.data() + n, frames, gain);
    }
    CHECK(std::ranges::all_of(l, [](float v) { return std::isfinite(v); }));
    CHECK(std::ranges::all_of(r, [](float v) { return std::isfinite(v); }));
    const auto step = std::max(largestStep(l), largestStep(r));
    CAPTURE(step, bound);
    CHECK(step <= bound);
    CHECK(std::ranges::any_of(l, [](float v) { return std::abs(v) > .01f; }));
}
} // namespace
namespace {
// One test case an engine and mode, so each keeps well inside a test's time on the slowest runner.
template <kd::PadEngine engine, kd::PadMode mode> void sweepPad() {
    const bool reverse = HBA_SWEEP(0, 1) != 0;
    const int block = HBA_SWEEP(64, 512, 7);
    const auto& s = kSwept[static_cast<std::size_t>(GENERATE(range(0, 17)))];
    // Catch runs the test's body again for each setting; the kit outlives them.
    static SweptKit kit(engine);
    sweepEveryBlock(kit, mode, engine, reverse, block, s);
}
} // namespace
TEST_CASE(
    "Every live value swept every block on Classic in Loop stays finite and never steps further than the sound moves",
    "[engine][sweep]") {
    sweepPad<kd::PadEngine::classic, kd::PadMode::loop>();
}
TEST_CASE("Every live value swept every block on Classic in One Shot stays finite and never steps further than the "
          "sound moves",
          "[engine][sweep]") {
    sweepPad<kd::PadEngine::classic, kd::PadMode::oneShot>();
}
TEST_CASE(
    "Every live value swept every block on Classic in Gate stays finite and never steps further than the sound moves",
    "[engine][sweep]") {
    sweepPad<kd::PadEngine::classic, kd::PadMode::gate>();
}
TEST_CASE(
    "Every live value swept every block on Granular in Loop stays finite and never steps further than the sound moves",
    "[engine][sweep]") {
    sweepPad<kd::PadEngine::granular, kd::PadMode::loop>();
}
TEST_CASE("End moved back to just ahead of a sounding Granular pad's head, or past it, fades the pad out or round",
          "[engine]") {
    // Blocks at which End lands there: the end's fade has a sample or two before End, or a hit is found late.
    static SweptKit kit(kd::PadEngine::granular);
    const auto mode = GENERATE(kd::PadMode::gate, kd::PadMode::loop);
    const int block = GENERATE(48, 52, 64, 84);
    sweepEveryBlock(kit, mode, kd::PadEngine::granular, false, block, kSwept[0]);
}
TEST_CASE("Every live value swept every block on Granular in One Shot stays finite and never steps further than the "
          "sound moves",
          "[engine][sweep]") {
    sweepPad<kd::PadEngine::granular, kd::PadMode::oneShot>();
}
TEST_CASE(
    "Every live value swept every block on Granular in Gate stays finite and never steps further than the sound moves",
    "[engine][sweep]") {
    sweepPad<kd::PadEngine::granular, kd::PadMode::gate>();
}
TEST_CASE(
    "Every live value swept every block on Additive in Loop stays finite and never steps further than the sound moves",
    "[engine][sweep]") {
    sweepPad<kd::PadEngine::additive, kd::PadMode::loop>();
}
TEST_CASE("Every live value swept every block on Additive in One Shot stays finite and never steps further than the "
          "sound moves",
          "[engine][sweep]") {
    sweepPad<kd::PadEngine::additive, kd::PadMode::oneShot>();
}
TEST_CASE(
    "Every live value swept every block on Additive in Gate stays finite and never steps further than the sound moves",
    "[engine][sweep]") {
    sweepPad<kd::PadEngine::additive, kd::PadMode::gate>();
}
TEST_CASE(
    "Every live value swept every block on Spectral in Loop stays finite and never steps further than the sound moves",
    "[engine][sweep]") {
    sweepPad<kd::PadEngine::spectral, kd::PadMode::loop>();
}
TEST_CASE("Every live value swept every block on Spectral in One Shot stays finite and never steps further than the "
          "sound moves",
          "[engine][sweep]") {
    sweepPad<kd::PadEngine::spectral, kd::PadMode::oneShot>();
}
TEST_CASE(
    "Every live value swept every block on Spectral in Gate stays finite and never steps further than the sound moves",
    "[engine][sweep]") {
    sweepPad<kd::PadEngine::spectral, kd::PadMode::gate>();
}
TEST_CASE("Moving End or Loop across the play head crosses over in Fade to where the pad now plays") {
    for (const auto engine :
         {kd::PadEngine::classic, kd::PadEngine::granular, kd::PadEngine::additive, kd::PadEngine::spectral}) {
        CAPTURE(static_cast<int>(engine));
        Rig a;
        const auto tone = sine(48000, 110, 48000, .5f);
        a.sounds[0] = {tone, {}, 48000};
        a.mode(0, kd::PadMode::loop);
        a.engine(0, engine);
        a.pad(0, F::loop) = .2f;
        a.pad(0, F::fade) = 5;
        a.load();
        a.sampler.noteOn(0, 1);
        std::vector<float> out;
        auto run = [&](int frames) {
            a.begin();
            a.play(frames);
            out.insert(out.end(), a.l.begin(), a.l.begin() + frames);
        };
        for (int i = 0; i < 40; ++i)
            run(512);
        a.pad(0, F::end) = .3f;
        for (int i = 0; i < 20; ++i)
            run(512);
        a.pad(0, F::loop) = .25f;
        for (int i = 0; i < 20; ++i)
            run(512);
        const auto step = largestStep(out);
        CAPTURE(step);
        CHECK(step < 2 * std::numbers::pi * 110 * .5 / 48000 + .5 * std::numbers::pi / 240 + .002);
        // The loop now repeats [0.25, 0.3) of the file: 2400 frames.
        CHECK(a.sampler.position(0) >= .25f - .01f);
        CHECK(a.sampler.position(0) < .3f + .01f);
    }
}
TEST_CASE("Every shared default plays: Start 0, End 1, Fade 1 ms, a one shot through its keyed release") {
    Rig a;
    a.params = kd::Params{};
    a.pad(0, F::release) = 5;
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(1024);
    CHECK(a.l[0] > .1f);
    CHECK(a.l[959] < 1e-3f);
    CHECK(a.l[960] == 0);
    CHECK(a.l[700] > a.l[900]);
}

TEST_CASE("Hit matching is invariant to digital padding, stereo polarity and channel order") {
    std::vector<float> left(480, .3f), right(480, -.3f);
    const auto hit = kd::matchedGain({left, right, 48000}, 1);
    CHECK(kd::matchedGain({right, left, 48000}, 1) == hit);
    CHECK(kd::matchedGain({left, {}, 48000}, 1) == hit);
    left.insert(left.begin(), 12000, 0);
    left.resize(480000);
    CHECK(kd::matchedGain({left, {}, 48000}, 1) == hit);
    left[444444] = 2.f;
    CHECK(kd::matchedGain({left, {}, 48000}, 1) <= .32f);
    std::fill(left.begin(), left.end(), 0.f);
    CHECK(kd::matchedGain({left, {}, 48000, .35f}, 1) == .35f);
    left.front() = .001f;
    CHECK(kd::matchedGain({left, {}, 48000}, 1) <= 2.f);
}
TEST_CASE("A matching change ramps through a held loop, and a new attack plays the matched gain") {
    Rig r;
    r.mode(1, kd::PadMode::loop);
    r.pad(1, F::loop) = .25f;
    r.sounds[1].gain = .5f;
    kd::KitAudio audio{};
    r.load({}, &audio);
    r.sampler.noteOn(1, .6f);
    r.play(1024);
    CHECK(std::abs(r.l[1023] - .15f) < 1.e-6f);
    const auto scale = audio[1].matchRatio;
    REQUIRE(std::abs(scale - 1.f) > .01f);
    r.params[ParamId::matchHits] = 1;
    r.begin();
    r.play(512);
    CHECK(std::abs(r.l[0] - .15f) < .003f);
    CHECK(largestStep({r.l.begin(), r.l.begin() + 512}) < .003f);
    CHECK(std::abs(r.l[511] - .15f * scale) < 1.e-5f);
    r.sampler.noteOn(1, 1.f);
    r.play(512);
    CHECK(std::abs(r.l[300] - .25f * scale) < 1.e-5f);
    r.params[ParamId::matchHits] = 0;
    r.begin();
    r.play(512);
    CHECK(std::abs(r.l[511] - .25f) < 1.e-6f);
}

namespace {
// Every pad holds a unit impulse, so each step shows as one nonzero frame.
struct Beat : Rig {
    std::vector<float> impulse = std::vector<float>(64, 0.f);
    std::vector<float> left, right;
    explicit Beat(double hz = 48000) : Rig(hz) {
        impulse[0] = 1;
        for (auto& s : sounds)
            s = {impulse, {}, rate};
        for (auto& p : beat.patterns)
            p = {};
        params[ParamId::followHost] = 0;
        for (std::size_t i = 0; i < kd::kPads; ++i)
            pad(i, F::release) = 1;
    }
    // Plays in blocks of 128 and returns the frames where the left or right side starts a hit.
    std::vector<std::size_t> run(std::size_t frames, bool rightSide = false) {
        left.assign(frames, 0);
        right.assign(frames, 0);
        for (std::size_t at = 0; at < frames; at += 128) {
            const auto n = std::min<std::size_t>(128, frames - at);
            sampler.begin(params);
            sampler.addTo(left.data() + at, right.data() + at, static_cast<int>(n), 1);
        }
        const auto& side = rightSide ? right : left;
        std::vector<std::size_t> hits;
        for (std::size_t n = 0; n < frames; ++n)
            if (side[n] != 0 && (n == 0 || side[n - 1] == 0))
                hits.push_back(n);
        return hits;
    }
};
std::vector<double> stepStarts(double bpm, float swing, std::size_t count) {
    std::vector<double> starts;
    double at = 0;
    for (std::size_t k = 0; k < count; ++k) {
        starts.push_back(at);
        at += 48000. * 60. / bpm * kd::stepBeats(k % kd::kSteps, swing);
    }
    return starts;
}
} // namespace

TEST_CASE("Every row of the default pattern plays the notes the beat display shows for all sixteen steps", "[beat]") {
    Rig a;
    a.load();
    a.sampler.beat(true);
    a.begin();
    const auto& rows = a.beat.patterns[0].steps;
    for (std::size_t step = 0; step < kd::kSteps; ++step) {
        a.play(64);
        REQUIRE(a.sampler.step() == static_cast<int>(step));
        REQUIRE(a.sampler.variation() == 0);
        for (std::size_t i = 0; i < kd::kPads; ++i)
            CHECK((rows[i][step] > 0) == (a.sampler.position(i) >= 0.f));
        a.play(4096);
        a.play(7500 - 4096 - 64);
    }
}
TEST_CASE("Beat steps start on their exact frame at any tempo and swing", "[beat]") {
    for (const float bpm : {96.f, 120.f, 97.f, 240.f, 40.f})
        for (const float swing : {0.f, .5f, 1.f}) {
            CAPTURE(bpm, swing);
            Beat b;
            b.params[ParamId::tempo] = bpm;
            b.params[ParamId::swing] = swing;
            b.beat.patterns[0].steps[0].fill(100);
            b.load();
            b.sampler.beat(true);
            const auto starts = stepStarts(bpm, swing, 33);
            const auto hits = b.run(static_cast<std::size_t>(starts[31]) + 64);
            REQUIRE(hits.size() == 32);
            for (std::size_t k = 0; k < hits.size(); ++k)
                REQUIRE(hits[k] == static_cast<std::size_t>(std::ceil(starts[k] - 1.e-6)));
            CHECK(kd::chainFrames(kd::Chain::a, bpm, 48000) ==
                  static_cast<std::size_t>(std::llround(starts[16] - starts[0])));
        }
}
namespace {
// The beat locked to a host, every step of pad 1 at a level of its own, so a hit tells which step it is.
struct Locked : Beat {
    struct Hit {
        std::size_t frame;
        int step;
    };
    std::vector<Hit> hits;
    explicit Locked(double hz, float swing) : Beat(hz) {
        params[ParamId::followHost] = 1;
        params[ParamId::swing] = swing;
        for (auto& p : beat.patterns)
            for (std::size_t t = 0; t < kd::kSteps; ++t)
                p.steps[0][t] = static_cast<std::uint8_t>(8 * t + 7);
        load();
        sampler.beat(true);
    }
    // Plays `frames` frames of a host that is at `place(n)` quarter notes and `tempo(n)` BPM at frame n, and tells of
    // both where a block starts. `edit(n)` changes the parameters before the block at frame n.
    template <typename Place, typename Tempo>
    void follow(std::size_t frames, std::size_t block, const Place& place, const Tempo& tempo,
                const std::function<void(std::size_t)>& edit = {}) {
        left.assign(frames, 0);
        right.assign(frames, 0);
        for (std::size_t at = 0; at < frames; at += block) {
            if (edit)
                edit(at);
            sampler.begin(params, false, {tempo(at), place(at), true, true});
            sampler.addTo(left.data() + at, right.data() + at, static_cast<int>(std::min(block, frames - at)), 1);
        }
        hits.clear();
        for (std::size_t n = 0; n < frames; ++n)
            if (left[n] != 0)
                hits.push_back({n, static_cast<int>(std::lround((left[n] * 127 - 7) / 8))});
    }
    // How many of the hits do not follow the one before them, a bar's last step followed by its first.
    std::size_t breaks() const {
        std::size_t n = !hits.empty() && hits[0].step != 0;
        for (std::size_t k = 1; k < hits.size(); ++k)
            n += hits[k].step != (hits[k - 1].step + 1) % static_cast<int>(kd::kSteps);
        return n;
    }
};
// Where the host's clock has the k-th step, and how many it has before `end`.
double stepPlace(std::size_t k, float swing) {
    return static_cast<double>(k / 2) * .5 + (k % 2 ? kd::stepBeats(0, swing) : 0.0);
}
std::size_t stepsBefore(double end, float swing) {
    std::size_t k = 0;
    while (stepPlace(k, swing) < end)
        ++k;
    return k;
}
} // namespace

TEST_CASE("Locked to a steady host the beat plays every step once, on the first frame at or after its place",
          "[beat][transport]") {
    for (const double rate : hba::core::test::sweep({44100., 48000., 96000.}))
        for (const std::size_t block : {32u, 64u, 128u, 256u, 512u})
            for (const double bpm : hba::core::test::sweep({93.7, 133.33, 87.5, 120., 174.}))
                for (const float swing : hba::core::test::sweep({.3f, 0.f})) {
                    CAPTURE(rate, block, bpm, swing);
                    Locked b(rate, swing);
                    const double beats = bpm / 60 / rate;
                    const auto frames = static_cast<std::size_t>(10 * rate);
                    b.follow(
                        frames, block, [&](std::size_t n) { return static_cast<double>(n) * beats; },
                        [&](std::size_t) { return bpm; });
                    CHECK(b.breaks() == 0);
                    const auto steps = stepsBefore(static_cast<double>(frames - 1) * beats, swing);
                    REQUIRE(b.hits.size() == steps);
                    std::size_t off = 0;
                    for (std::size_t k = 0; k < steps; ++k)
                        off +=
                            b.hits[k].frame != static_cast<std::size_t>(std::ceil(stepPlace(k, swing) / beats - 1.e-6));
                    CHECK(off == 0);
                }
}
TEST_CASE("Locked to a host whose tempo moves inside its blocks, the beat plays every step once", "[beat][transport]") {
    constexpr double rate = 48000;
    constexpr auto frames = static_cast<std::size_t>(30 * rate);
    // Between 90 and 170 BPM: up and down at 80 BPM a second, and from one to the other at once, 1.37 times a second.
    const auto ramp = [](std::size_t n) {
        return 90 + 80 * std::abs(std::remainder(static_cast<double>(n) / rate, 2.));
    };
    const auto leap = [](std::size_t n) {
        return std::fmod(1.37 * static_cast<double>(n) / rate, 2.) < 1 ? 90. : 170.;
    };
    const auto check = [&](const auto& tempo) {
        std::vector<double> place(frames);
        for (std::size_t n = 1; n < frames; ++n)
            place[n] = place[n - 1] + tempo(n - 1) / 60 / rate;
        for (const std::size_t block : {32u, 64u, 128u, 256u, 512u, 2048u})
            for (const float swing : hba::core::test::sweep({.3f, 0.f})) {
                CAPTURE(block, swing);
                Locked b(rate, swing);
                b.follow(frames, block, [&](std::size_t n) { return place[n]; }, tempo);
                CHECK(b.breaks() == 0);
                // A block knows the tempo at its start alone, so a step is no further from its place than a block at
                // one tempo is from a block at the other.
                const double most = static_cast<double>(block) * 80 / 60 / rate + 170 / 60. / rate;
                double worst = 0;
                for (std::size_t k = 0; k < b.hits.size(); ++k)
                    worst = std::max(worst, std::abs(place[b.hits[k].frame] - stepPlace(k, swing)));
                CHECK(worst <= most);
                CHECK(b.hits.size() >= stepsBefore(place.back() - most, swing));
            }
    };
    SECTION("A ramp") { check(ramp); }
    SECTION("A leap") { check(leap); }
}
TEST_CASE("A host's loop plays each step in it once a pass", "[beat][transport]") {
    constexpr double rate = 48000;
    constexpr auto frames = static_cast<std::size_t>(60 * rate);
    for (const double bpm : hba::core::test::sweep({93.7, 133.33, 120.}))
        for (const std::size_t block : {32u, 64u, 128u, 256u, 512u}) {
            CAPTURE(bpm, block);
            const double beats = bpm / 60 / rate;
            // Bars 2 and 3, from their start, the loop's end wherever it falls in a block.
            Locked b(rate, .3f);
            b.follow(
                frames, block, [&](std::size_t n) { return 4 + std::fmod(static_cast<double>(n) * beats, 8.); },
                [&](std::size_t) { return bpm; });
            CHECK(b.breaks() == 0);
            CHECK(b.hits.size() == stepsBefore(static_cast<double>(frames - 1) * beats, .3f));
        }
    // An eighth note, its passes starting with a block: two steps, though the next one played on is never far ahead.
    Locked b(rate, 0);
    b.follow(
        96000, 480, [](std::size_t n) { return static_cast<double>(n % 12000) / 24000; },
        [](std::size_t) { return 120.; });
    REQUIRE(b.hits.size() == 16);
    for (std::size_t k = 0; k < b.hits.size(); ++k) {
        CHECK(b.hits[k].frame == 6000 * k);
        CHECK(b.hits[k].step == static_cast<int>(k % 2));
    }
}
TEST_CASE("A host that jumps skips the steps between, and its next step plays in its place", "[beat][transport]") {
    constexpr double beats = 93.7 / 60 / 48000;
    constexpr std::size_t block = 64, jump = 300 * block; // at 0.6247 quarter notes, step 3 next at 0.75
    const double from = static_cast<double>(jump) * beats;
    // Just past the next step, past several, back a little and far back.
    for (const double to : {.755, .76, 1.01, 2.6, 17.1, .55, .3, -3.9}) {
        CAPTURE(to);
        Locked b(48000, 0);
        b.follow(
            jump + 24000, block,
            [&](std::size_t n) { return static_cast<double>(n) * beats + (n >= jump ? to - from : 0); },
            [](std::size_t) { return 93.7; });
        const auto next = static_cast<int>(std::ceil(to * 4));
        const auto at = jump + static_cast<std::size_t>(std::ceil((next * .25 - to) / beats));
        REQUIRE(b.hits.size() > 4);
        CHECK(b.hits[2].frame < jump);
        CHECK(b.hits[3].frame == at);
        CHECK(b.hits[3].step == (next + 16) % 16);
        CHECK(b.hits[4].step == (next + 17) % 16);
    }
}
// Each hit is the next step, on the first frame at or after the place the grid gives it for the Swing in force there:
// due at that frame, not due at the one before. `swing(n)` is the Swing a control tick at frame n reads. It is in force
// from the next frame; the ticks come every 32 frames from the last hit, each being out of silence.
template <typename Swing> void checkOnGrid(const Locked& b, double beats, const Swing& swing) {
    REQUIRE(b.breaks() == 0);
    const auto due = [&](std::size_t k, std::size_t n) {
        const auto hit = k ? b.hits[k - 1].frame : 0;
        const float now = n > hit ? swing(hit + (n - 1 - hit) / 32 * 32) : 0.f;
        return static_cast<double>(n) >= stepPlace(k, now) / beats - 1.e-6;
    };
    std::size_t early = 0, late = 0;
    for (std::size_t k = 0; k < b.hits.size(); ++k) {
        const auto n = b.hits[k].frame;
        early += !due(k, n);
        late += n > 0 && due(k, n - 1);
    }
    CHECK(early == 0);
    CHECK(late == 0);
    CHECK(due(b.hits.size() - 1, b.left.size() - 1));
    CHECK_FALSE(due(b.hits.size(), b.left.size() - 1));
}
TEST_CASE("Locked to a host, the beat stays on its grid through a turn of Swing and a sweep of it",
          "[beat][transport]") {
    for (const double rate : {44100., 48000., 96000.})
        for (const std::size_t block : {32u, 256u, 1024u})
            for (const double bpm : hba::core::test::sweep({93.7, 120.}))
                for (const bool sweeps : {false, true}) {
                    CAPTURE(rate, block, bpm, sweeps);
                    const double beats = bpm / 60 / rate;
                    // From 0 to 50 % in the middle of the first step, or up and down all the while.
                    const auto swing = [&](std::size_t n) {
                        const double at = static_cast<double>(n) * beats;
                        return static_cast<float>(sweeps ? .5 - .5 * std::cos(2.1 * at) : at < .125 ? 0. : .5);
                    };
                    Locked b(rate, 0);
                    b.follow(
                        static_cast<std::size_t>(20 * rate) / block * block, block,
                        [&](std::size_t n) { return static_cast<double>(n) * beats; }, [&](std::size_t) { return bpm; },
                        [&](std::size_t n) { b.params[ParamId::swing] = swing(n); });
                    checkOnGrid(b, beats, [&](std::size_t n) { return swing(n / block * block); });
                }
}
TEST_CASE("A route moves Swing inside a host's block, and the beat stays on the host's grid at any block size",
          "[beat][transport][modulation]") {
    constexpr double beats = 93.7 / 60 / 48000;
    constexpr std::size_t frames = 240 * 2048;
    std::vector<Locked::Hit> first;
    for (const std::size_t block : {1u, 32u, 512u, 2048u}) {
        CAPTURE(block);
        Locked b(48000, .5f);
        b.params[kd::modParam(0, kd::ModField::on)] = 1;
        kd::ModRoutes routes{};
        routes[0] = kd::Matrix::route(kd::ModSource::mod1, ParamId::swing, .5f);
        b.sampler.setRoutes(routes);
        const auto swing = [&] { return b.sampler.report().played[static_cast<std::size_t>(ParamId::swing)]; };
        std::vector<float> played;
        b.follow(
            frames, block, [&](std::size_t n) { return static_cast<double>(n) * beats; },
            [](std::size_t) { return 93.7; }, [&](std::size_t) { played.push_back(swing()); });
        if (block == 1) {
            // What each frame left in force.
            played.push_back(swing());
            const auto [least, most] = std::ranges::minmax(played);
            REQUIRE(most - least > .4f);
            checkOnGrid(b, beats, [&](std::size_t n) { return played[n + 1]; });
            first = b.hits;
        }
        REQUIRE(b.hits.size() == first.size());
        CHECK(std::ranges::equal(b.hits, first, {}, &Locked::Hit::frame, &Locked::Hit::frame));
    }
}
TEST_CASE("Swing turned under a step neither repeats nor drops it", "[beat][transport]") {
    // 24000 frames to a quarter note. The turn comes with the block at `turned`, heard from its second frame.
    const auto check = [](float from, float to, std::size_t turned, std::size_t start, int step,
                          const std::vector<std::size_t>& frames) {
        Locked b(48000, from);
        b.follow(
            40000, 32, [&](std::size_t n) { return static_cast<double>(start + n) / 24000; },
            [](std::size_t) { return 120.; },
            [&](std::size_t n) {
                if (n == turned)
                    b.params[ParamId::swing] = to;
            });
        std::vector<std::size_t> played;
        for (const auto& hit : b.hits) {
            CHECK(hit.step == step++);
            played.push_back(hit.frame);
        }
        CHECK(played == frames);
    };
    SECTION("More Swing takes the step that sounded at 6000 to 9000, still ahead") {
        check(0, 1, 6720, 0, 0, {0, 6000, 12000, 21000, 24000, 33000, 36000});
    }
    SECTION("Less Swing takes the step due at 9000 to 6000, already past: it sounds on the next frame") {
        check(1, 0, 7200, 0, 0, {0, 7201, 12000, 18000, 24000, 30000, 36000});
    }
    SECTION("In a step that swings, the next one stays where it is") {
        check(0, 1, 9600, 0, 0, {0, 6000, 12000, 21000, 24000, 33000, 36000});
    }
    SECTION("Before the first step after the host's start at 2400") {
        check(0, 1, 320, 2400, 1, {6600, 9600, 18600, 21600, 30600, 33600});
    }
}
TEST_CASE("A beat let go of its host in a step that Swing moved plays what is left of it at its own tempo",
          "[beat][transport]") {
    Locked b(48000, 0);
    b.params[ParamId::tempo] = 60;
    // The first step ends at 9000 once Swing is turned at 2400; the host is let go at 4800, 4200 frames before.
    b.follow(
        48000, 32, [](std::size_t n) { return static_cast<double>(n) / 24000; }, [](std::size_t) { return 120.; },
        [&](std::size_t n) {
            if (n == 2400)
                b.params[ParamId::swing] = 1;
            if (n == 4800)
                b.params[ParamId::followHost] = 0;
        });
    REQUIRE(b.hits.size() > 2);
    CHECK(b.hits[1].frame == 4800 + 2 * 4200);
    CHECK(b.hits[2].frame == 4800 + 2 * 4200 + 6000);
}
TEST_CASE(
    "Its Swing turned or moved by a route, the beat plays where its print has it, on the host's clock and its own",
    "[beat][transport]") {
    for (const double bpm : {93.7, 120.})
        for (const bool locked : {true, false})
            for (const bool moves : {false, true}) {
                CAPTURE(bpm, locked, moves);
                const double beats = bpm / 60 / 48000;
                Locked b(48000, moves ? .5f : 0);
                kd::KitAudio view;
                b.load({}, &view);
                b.params[ParamId::followHost] = locked;
                b.params[ParamId::tempo] = static_cast<float>(bpm);
                kd::Modulation mod;
                if (moves) {
                    b.params[kd::modParam(0, kd::ModField::on)] = 1;
                    mod.routes[0] = kd::Matrix::route(kd::ModSource::mod1, ParamId::swing, .5f);
                }
                b.sampler.setRoutes(mod.routes);
                const auto bar = kd::chainFrames(b.beat.chain, bpm, 48000);
                b.follow(
                    4 * bar, 64, [&](std::size_t n) { return static_cast<double>(n) * beats; },
                    [&](std::size_t) { return bpm; },
                    [&](std::size_t n) {
                        // Its own clock rescales the step the turn comes in, so there it is turned from the start.
                        if (!moves && (!locked || static_cast<double>(n) * beats >= .125))
                            b.params[ParamId::swing] = .5f;
                    });
                const auto print = kd::renderBeat(view, {}, b.params, b.beat, bpm, 48000, mod);
                REQUIRE(print.size() == 2 * bar);
                std::vector<std::size_t> printed;
                for (std::size_t n = 0; n < bar; ++n)
                    if (print[2 * n] != 0)
                        printed.push_back(n);
                REQUIRE(printed.size() == kd::kSteps);
                // The second bar played, whose start is within a frame of the print's.
                for (std::size_t k = 0; k < kd::kSteps; ++k) {
                    const auto live = static_cast<double>(b.hits.at(kd::kSteps + k).frame) - 4 / beats;
                    CHECK(std::abs(live - static_cast<double>(printed[k])) <= 1);
                }
                // What a MIDI file of the beat is written from.
                const auto steps = kd::beatSteps(view, {}, b.params, b.beat, bpm, 48000, mod);
                REQUIRE(steps.size() == kd::kSteps);
                for (std::size_t k = 0; k < kd::kSteps; ++k) {
                    CHECK(steps[k].step == k);
                    CHECK(std::abs(steps[k].beats / beats - static_cast<double>(printed[k])) <= 1);
                }
            }
}
TEST_CASE("A step's velocity is its level out of 127, exactly as a MIDI note's", "[beat]") {
    Beat b;
    auto& row = b.beat.patterns[0].steps[0];
    for (std::size_t t = 0; t < kd::kSteps; ++t)
        row[t] = static_cast<std::uint8_t>(1 + 8 * t);
    row[15] = 127;
    b.load();
    b.sampler.beat(true);
    const auto hits = b.run(7500 * 16);
    REQUIRE(hits.size() == kd::kSteps);
    for (std::size_t t = 0; t < kd::kSteps; ++t)
        CHECK(b.left[hits[t]] == static_cast<float>(row[t]) / 127.f);
    b.sampler.beat(false);
    b.run(128);
    b.sampler.noteOn(0, 57 / 127.f);
    CHECK(b.left[b.run(128).front()] == 57 / 127.f);
}
TEST_CASE("Chains play A and B in their order and report the sounding variation", "[beat]") {
    using enum kd::Chain;
    for (const auto chain : {a, b, ab, aaab}) {
        CAPTURE(static_cast<int>(chain));
        Beat beat;
        beat.beat.chain = chain;
        beat.beat.patterns[0].steps[0][0] = 127;
        beat.beat.patterns[1].steps[1][0] = 127;
        beat.pad(1, F::pan) = 1;
        beat.load();
        beat.sampler.beat(true);
        for (std::size_t bar = 0; bar < 8; ++bar) {
            const auto expected = kd::variationAt(chain, bar);
            beat.run(128);
            CHECK(beat.sampler.variation() == static_cast<int>(expected));
            CHECK(beat.sampler.step() == 0);
            CHECK((beat.left[0] != 0) == (expected == 0));
            CHECK((beat.right[0] != 0));
            beat.run(120000 - 128);
        }
        CHECK(kd::chainFrames(chain, 96, 48000) == 120000 * kd::chainBars(chain));
    }
}
TEST_CASE("Mute and solo gate MIDI, presses and the beat with a ramp, and solo wins", "[beat]") {
    Rig a;
    std::vector<float> held(48000, .5f);
    for (auto& s : a.sounds)
        s = {held, {}, 48000};
    a.pad(0, F::mute) = 1;
    a.pad(1, F::pan) = 1;
    a.load();
    a.sampler.preview(0, true);
    a.begin();
    a.play(256);
    CHECK(a.l[200] == 0);
    a.sampler.stop();
    a.begin();
    a.play(256);
    a.sampler.beat(true);
    a.begin();
    a.play(256);
    // The muted kick sounds nothing. Only the closed hat on step 0 is heard.
    CHECK(a.sampler.position(0) >= 0);
    CHECK(a.l[200] == .5f * (66 / 127.f));
    a.sampler.stop();
    a.begin();
    a.play(256);
    a.sampler.noteOn(0, 1);
    a.play(256);
    CHECK(a.l[200] == 0);
    a.sampler.noteOn(1, 1);
    a.play(256);
    CHECK(a.r[200] == .5f);
    CHECK(a.l[200] == 0);
    a.pad(0, F::solo) = 1;
    a.begin();
    a.play(512);
    // Three milliseconds each way and no step larger than the ramp's.
    CHECK(largestStep({a.l.begin(), a.l.begin() + 512}) <= .5f / 144 + 1.e-6f);
    CHECK(largestStep({a.r.begin(), a.r.begin() + 512}) <= .5f / 144 + 1.e-6f);
    CHECK(a.l[400] == .5f);
    CHECK(a.r[400] == .5f);
    CHECK(a.l[100] > 0);
    CHECK(a.l[100] < .5f);
    CHECK(kd::audible(a.params, 0));
    CHECK_FALSE(kd::audible(a.params, 1));
    a.pad(0, F::solo) = a.pad(0, F::mute) = 0;
    a.pad(2, F::mute) = 1;
    CHECK(kd::audible(a.params, 1));
    CHECK_FALSE(kd::audible(a.params, 2));
}
TEST_CASE("A choke group silences only its own pads within a source", "[beat]") {
    Rig a;
    std::vector<float> held(48000, .5f);
    for (auto& s : a.sounds)
        s = {held, {}, 48000};
    a.pad(6, F::choke) = a.pad(7, F::choke) = 2;
    a.pad(6, F::pan) = a.pad(8, F::pan) = a.pad(3, F::pan) = -1;
    a.pad(7, F::pan) = a.pad(4, F::pan) = 1;
    a.load();
    a.sampler.noteOn(6, 1);
    a.play(128);
    CHECK(a.l[100] == .5f);
    a.sampler.noteOn(7, 1);
    a.play(128);
    CHECK(a.l[60] == 0);
    CHECK(a.r[60] == .5f);
    a.sampler.noteOn(8, 1);
    a.sampler.noteOn(3, 1);
    a.play(128);
    CHECK(a.l[100] == 1);
    CHECK(a.r[100] == .5f);
    a.sampler.noteOn(4, 1);
    a.play(128);
    // The default hat pair still chokes. Pad 9 has no group and keeps playing.
    CHECK(a.l[100] == .5f);
    CHECK(a.r[100] == 1);
}
TEST_CASE("A tempo change mid-step rescales what is left of it without dropping or doubling a step", "[beat]") {
    Beat b;
    b.params[ParamId::tempo] = 120;
    b.beat.patterns[0].steps[0].fill(100);
    b.load();
    b.sampler.beat(true);
    std::vector<std::size_t> hits;
    auto play = [&](std::size_t frames, std::size_t at) {
        for (auto h : b.run(frames))
            hits.push_back(at + h);
    };
    play(33024, 0);
    b.params[ParamId::tempo] = 60;
    play(200000, 33024);
    REQUIRE(hits.size() >= 16);
    for (std::size_t k = 0; k < 6; ++k)
        CHECK(hits[k] == 6000 * k);
    CHECK(hits[6] == 33024 + 2 * (36000 - 33024));
    for (std::size_t k = 7; k < 16; ++k)
        CHECK(hits[k] == hits[6] + 12000 * (k - 6));
    b.sampler.begin(b.params, false, {140});
    CHECK(b.sampler.tempo() == 60);
    b.params[ParamId::followHost] = 1;
    b.sampler.begin(b.params, false, {140});
    CHECK(b.sampler.tempo() == 140);
    b.sampler.begin(b.params, false, {0});
    CHECK(b.sampler.tempo() == 60);
}
TEST_CASE("A pattern edit while the beat plays lands on the next step, never the sounding one", "[beat]") {
    Beat b;
    b.params[ParamId::tempo] = 120;
    b.pad(1, F::pan) = 1;
    b.load();
    b.sampler.beat(true);
    b.run(3000);
    b.beat.patterns[0].steps[1][0] = 100;
    b.beat.patterns[0].steps[1][1] = 90;
    b.sampler.controls(b.beat);
    const auto hits = b.run(12000, true);
    REQUIRE(hits.size() == 1);
    CHECK(hits[0] == 3000);
    CHECK(b.right[3000] == 90 / 127.f);
}
TEST_CASE("A pad's render is the hit a full velocity note plays, through every engine and mode") {
    for (const auto engine : {kd::PadEngine::classic, kd::PadEngine::granular, kd::PadEngine::spectral})
        for (const auto mode : {kd::PadMode::oneShot, kd::PadMode::gate, kd::PadMode::loop}) {
            CAPTURE(static_cast<int>(engine), static_cast<int>(mode));
            Rig a;
            std::vector<float> tone(9000);
            for (std::size_t i = 0; i < tone.size(); ++i)
                tone[i] = static_cast<float>(.4 * std::sin(.03 * static_cast<double>(i)));
            a.sounds[1] = {tone, {}, 48000};
            a.mode(1, mode);
            a.engine(1, engine);
            a.pad(1, F::attack) = 3;
            a.pad(1, F::hold) = 10;
            a.pad(1, F::decay) = 40;
            a.pad(1, F::sustain) = .5f;
            a.pad(1, F::release) = 30;
            a.pad(1, F::start) = .1f;
            a.pad(1, F::loop) = .3f;
            a.pad(1, F::end) = .6f;
            a.pad(1, F::fade) = 2;
            a.pad(1, F::level) = -3;
            a.pad(1, F::pan) = -.4f;
            a.pad(1, F::bus) = 1;
            a.pad(1, F::tune) = 3.5f;
            a.pad(1, F::speed) = .77f;
            a.params[ParamId::airLevel] = -2;
            kd::KitAudio view;
            a.load({}, &view);
            const auto hit = kd::renderPad(view[1], a.params, 1);
            REQUIRE(hit.size() > 2000);
            const auto keyUp = kd::regionFrames(view[1], a.params, 1);
            const auto frames = hit.size() / 2 + 480;
            std::vector<float> l(frames), r(frames);
            a.sampler.noteOn(1, 1);
            std::size_t at = 0;
            while (at < frames) {
                auto n = std::min<std::size_t>(128, frames - at);
                if (at < keyUp)
                    n = std::min(n, keyUp - at);
                a.sampler.addTo(l.data() + at, r.data() + at, static_cast<int>(n), 1);
                at += n;
                if (at == keyUp)
                    a.sampler.noteOff(1);
            }
            for (std::size_t n = 0; n < frames; ++n) {
                const float wantL = 2 * n < hit.size() ? hit[2 * n] : 0.f;
                const float wantR = 2 * n < hit.size() ? hit[2 * n + 1] : 0.f;
                REQUIRE(l[n] == wantL);
                REQUIRE(r[n] == wantR);
            }
        }
}
TEST_CASE("The report carries the frame a Spectral hit sounds, at the tone it plays, only for its pad and while it "
          "sounds") {
    Rig a;
    const auto tone = sine(48000, 1000, 48000, .5f);
    a.sounds[2] = a.sounds[3] = {tone, {}, 48000};
    a.engine(2, kd::PadEngine::spectral);
    a.engine(3, kd::PadEngine::granular);
    a.load();
    const auto& report = a.sampler.report();
    a.play(512);
    CHECK_FALSE(report.spectralLive[2]);
    a.sampler.noteOn(2, 1);
    a.sampler.noteOn(3, 1);
    for (int k = 0; k < 40; ++k)
        a.play(512);
    REQUIRE(report.spectralLive[2]);
    CHECK_FALSE(report.spectralLive[3]);
    CHECK(report.grainCount[3] > 0);
    // The loudest band is the one nearest the tone; its level is a half-scale sine's, give or take the bands' width.
    std::size_t loudest = 0;
    for (std::size_t b = 0; b < kd::kReportBands; ++b) {
        REQUIRE(std::isfinite(report.spectralLevel[2][b]));
        if (report.spectralLevel[2][b] > report.spectralLevel[2][loudest])
            loudest = b;
    }
    const double hz = hba::dsp::SpectralEngine::reportHz(static_cast<int>(loudest));
    CHECK(std::abs(std::log2(hz / 1000.)) < .1);
    CHECK(report.spectralLevel[2][loudest] < 0.f);
    CHECK(report.spectralLevel[2][loudest] > -12.f);
    a.sampler.noteOff(2);
    a.sampler.noteOff(3);
    for (int k = 0; k < 400 && report.sounding; ++k)
        a.play(512);
    CHECK_FALSE(report.spectralLive[2]);
}
TEST_CASE("An offline sampler adopts a decoded bank and plays the beat exactly as the live one, grain for grain") {
    Rig a;
    std::array<std::vector<float>, kd::kPads> tones;
    for (std::size_t i = 0; i < kd::kPads; ++i) {
        tones[i] = sine(4800, 110. * static_cast<double>(i + 1), 48000, .3f);
        a.sounds[i] = {tones[i], {}, 48000};
        a.engine(i, kd::PadEngine::granular);
        a.pad(i, F::jitter) = .5f;
        a.pad(i, F::spread) = .5f;
    }
    kd::KitAudio view;
    a.load({}, &view);
    // Hits before the beat: its start begins every pad's count of hits again, as the offline sampler's adoption does.
    a.sampler.noteOn(0, 1);
    a.sampler.noteOn(2, 1);
    for (int k = 0; k < 48; ++k)
        a.play(128);
    REQUIRE_FALSE(a.sampler.report().sounding);
    kd::Sampler copy;
    copy.prepare(48000);
    REQUIRE(copy.adopt(view, {}));
    copy.controls(a.beat);
    a.sampler.beat(true);
    copy.beat(true);
    const auto frames = kd::chainFrames(a.beat.chain, 96, 48000) * 2;
    std::vector<float> l1(frames), r1(frames), l2(frames), r2(frames);
    for (std::size_t at = 0; at < frames; at += 333) {
        const auto n = static_cast<int>(std::min<std::size_t>(333, frames - at));
        a.sampler.begin(a.params);
        a.sampler.addTo(l1.data() + at, r1.data() + at, n, 1);
        copy.begin(a.params);
        copy.addTo(l2.data() + at, r2.data() + at, n, 1);
    }
    CHECK(l1 == l2);
    CHECK(r1 == r2);
    CHECK(std::ranges::any_of(l1, [](float v) { return v != 0; }));
    kd::Sampler other;
    other.prepare(44100);
    CHECK_FALSE(other.adopt(view, {}));
}
TEST_CASE("A Flex pad matches its level to its label's target, and labels and beats are checked") {
    std::vector<float> hit(4800, .3f);
    CHECK(kd::matchedGain({hit, {}, 48000}, 0) != kd::matchedGain({hit, {}, 48000}, 3));
    Rig a;
    a.labels[6] = 0;
    a.labels[7] = 3;
    kd::KitAudio view;
    a.load({}, &view);
    CHECK(view[6].matchRatio == view[0].matchRatio);
    CHECK(view[7].matchRatio == view[3].matchRatio);
    CHECK(view[8].matchRatio != view[0].matchRatio);
    auto bad = a.labels;
    bad[2] = 6;
    CHECK_FALSE(kd::validLabels(bad));
    bad = a.labels;
    bad[8] = kd::kLabels;
    CHECK_FALSE(kd::validLabels(bad));
    CHECK(kd::validLabels(kd::defaultLabels()));
    CHECK(kd::defaultLabels()[8] == kd::kOtherDrum);
    auto beat = a.beat;
    beat.patterns[1].steps[8][15] = 128;
    CHECK_FALSE(kd::validBeat(beat));
    CHECK(kd::validBeat(kd::Beat{}));
}
TEST_CASE("Playing, sweeping and retriggering every pad allocates and frees nothing on the audio thread") {
    for (const auto engine :
         {kd::PadEngine::classic, kd::PadEngine::granular, kd::PadEngine::additive, kd::PadEngine::spectral}) {
        Rig a;
        const auto tone = sine(48000, 97, 48000, .3f);
        for (auto& s : a.sounds)
            s = {tone, {}, 48000};
        for (std::size_t i = 0; i < kd::kPads; ++i) {
            a.engine(i, engine);
            a.mode(i, i % 3 == 0 ? kd::PadMode::loop : i % 3 == 1 ? kd::PadMode::gate : kd::PadMode::oneShot);
            a.pad(i, F::speed) = .59f;
            a.pad(i, F::loop) = .3f;
        }
        a.load();
        a.sampler.beat(true);
        std::vector<float> l(512), r(512);
        hba::core::test::Allocations counted;
        for (int block = 0; block < 400; ++block) {
            for (std::size_t i = 0; i < kd::kPads; ++i) {
                a.pad(i, F::tune) = static_cast<float>(std::sin(block * .1 + static_cast<double>(i)) * 30);
                a.pad(i, F::end) = static_cast<float>(.5 + .45 * std::sin(block * .07));
                a.pad(i, F::start) = static_cast<float>(.2 + .2 * std::sin(block * .05));
                a.pad(i, F::speed) = static_cast<float>(std::max(0.0, .6 + .7 * std::sin(block * .03)));
            }
            a.sampler.begin(a.params);
            if (block % 17 == 0)
                for (std::size_t i = 0; i < kd::kPads; ++i)
                    a.sampler.noteOn(i, .8f);
            if (block % 17 == 9)
                for (std::size_t i = 0; i < kd::kPads; ++i)
                    a.sampler.noteOff(i);
            a.sampler.addTo(l.data(), r.data(), 512, 1);
        }
        CHECK(counted.allocated() == 0);
        CHECK(counted.freed() == 0);
    }
}
namespace {
using SampleField = hba::core::SampleField;
F rowField(SampleField f) { return kd::padField(f); }
// A struck sound every eighth of its length: chords of saws a fifth apart, each a little higher than the last, under a
// burst of noise. Onsets to cross and attacks to land in, and more partials than the engine keeps.
std::vector<float> struck(std::size_t frames, double rate, double root, std::uint32_t seed) {
    std::vector<float> out(frames);
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> any(-1, 1);
    const std::size_t apart = std::max<std::size_t>(1, frames / 8);
    for (std::size_t n = 0; n < frames; ++n) {
        const auto hit = n / apart;
        const double t = static_cast<double>(n % apart) / rate, f = root * (1 + .125 * static_cast<double>(hit % 4));
        const auto saw = [&](double hz) { return 2 * std::fmod(hz * static_cast<double>(n) / rate, 1.0) - 1; };
        out[n] =
            static_cast<float>(.2 * (saw(f) + saw(1.5 * f)) * std::exp(-t / .12) + .3 * any(rng) * std::exp(-t / .004));
    }
    return out;
}
// A saw held at `hz`: at 41 Hz, more partials under 20 kHz than Additive has slots.
std::vector<float> heldSaw(std::size_t frames, double rate, double hz) {
    std::vector<float> out(frames);
    for (std::size_t n = 0; n < frames; ++n)
        out[n] = static_cast<float>(.5 * (2 * std::fmod(hz * static_cast<double>(n) / rate, 1.0) - 1));
    return out;
}
// One pad on `engine` set up by `setUp`, struck, then played `blocks` host blocks of `frames` with `each` before
// every one; nothing allocated or freed while it plays, and every sample finite.
struct Walk {
    kd::PadEngine engine;
    double rate = 48000;
    bool stereo = true, makeModels = true, silent = false;
    std::size_t length = 48000;
    int blocks = 120, frames = 64;
};
float walk(const Walk& w, const std::function<void(Rig&)>& setUp, const std::function<void(Rig&, int)>& each = {}) {
    const auto length = static_cast<std::size_t>(static_cast<double>(w.length) * w.rate / 48000);
    const auto left = w.silent ? std::vector<float>(length, 0.f) : struck(length, w.rate, 55, 1);
    const auto right = w.silent ? std::vector<float>(length, 0.f) : struck(length, w.rate, 82.5, 2);
    Rig a(w.rate);
    a.sounds[0] = {left, w.stereo ? std::span<const float>(right) : std::span<const float>{}, w.rate};
    a.engine(0, w.engine);
    a.pad(0, F::release) = 20;
    setUp(a);
    a.load({}, nullptr, w.makeModels);
    float loudest = 0;
    bool finite = true;
    hba::core::test::Allocations counted;
    for (int b = 0; b < w.blocks; ++b) {
        if (each)
            each(a, b);
        a.begin();
        if (b == 0)
            a.sampler.noteOn(0, 1);
        a.play(w.frames);
        for (int n = 0; n < w.frames; ++n) {
            const auto i = static_cast<std::size_t>(n);
            finite = finite && std::isfinite(a.l[i]) && std::isfinite(a.r[i]);
            loudest = std::max({loudest, std::abs(a.l[i]), std::abs(a.r[i])});
        }
    }
    CHECK(counted.allocated() == 0);
    CHECK(counted.freed() == 0);
    CHECK(finite);
    return loudest;
}
// Where a hit starts in the struck sound: an onset, between two, a hundredth of a second into an attack, the file's
// first frame, and its End.
constexpr std::array<float, 5> kStarts{.25f, .31f, .25f + .002f, 0.f, .995f};
} // namespace

TEST_CASE("The allocation count sees this thread's allocations and frees, and none of another's", "[engine]") {
    // Called, not a new-expression, so the compiler cannot leave the pair out.
    const auto churn = [](int times) {
        for (int i = 0; i < times; ++i) {
            void* volatile memory = ::operator new(16);
            ::operator delete(memory);
        }
    };
    hba::core::test::Allocations counted;
    churn(3);
    CHECK(counted.allocated() == 3);
    CHECK(counted.freed() == 3);
    CHECK(counted.bytes() == 48);
    std::thread([&] { churn(100); }).join();
    CHECK(counted.allocated() < 100);
    CHECK(counted.freed() < 100);
    CHECK(counted.bytes() < 1600);
}
namespace {
// What the README says an instance takes, in MiB, at 48, 96 and 192 kHz.
std::array<double, 3> readmeInstanceMiB() {
    std::ifstream in(KD_README);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    const std::regex figures(
        R"(about ([0-9.]+) MiB an instance at 48 kHz, ([0-9.]+) MiB at 96 kHz and ([0-9.]+) MiB at 192 kHz)");
    std::smatch m;
    REQUIRE(std::regex_search(text, m, figures));
    return {std::stod(m[1].str()), std::stod(m[2].str()), std::stod(m[3].str())};
}
} // namespace
TEST_CASE("An instance takes what the README says at 48, 96 and 192 kHz, and makes its engines again only for a new "
          "rate",
          "[engine]") {
    const auto readme = readmeInstanceMiB();
    {
        // The tables every sampler shares are made by the first.
        kd::Sampler first;
        first.prepare(192000);
    }
    constexpr std::array rates{48000.0, 96000.0, 192000.0};
    for (std::size_t k = 0; k < rates.size(); ++k) {
        // Counted before anything the test reports allocates.
        std::size_t bytes{}, freed{}, again{}, invalid{}, remade{};
        {
            hba::core::test::Allocations made;
            kd::Sampler sampler;
            sampler.prepare(rates[k]);
            bytes = made.bytes();
            freed = made.freed();
            const auto before = made.allocated();
            sampler.prepare(rates[k]);
            again = made.allocated() - before;
            // An invalid rate silences it and keeps its engines, which the rate they were made for finds again.
            sampler.prepare(1e6);
            sampler.prepare(rates[k]);
            invalid = made.allocated() - before;
            sampler.prepare(rates[(k + 1) % rates.size()]);
            remade = made.allocated() - before;
        }
        const auto mib = static_cast<double>(bytes) / (1 << 20);
        CAPTURE(rates[k], mib, readme[k]);
        // Nothing made is let go, so what was asked for is what it keeps.
        CHECK(freed == 0);
        CHECK(std::abs(mib - readme[k]) <= .05 * readme[k]);
        CHECK(again == 0);
        CHECK(invalid == 0);
        CHECK(remade > 0);
    }
}
TEST_CASE("A prepare at a new rate while every engine sounds silences them, then the sampler plays as one made at that "
          "rate, allocating nothing as it plays",
          "[engine]") {
    using kd::PadEngine;
    constexpr std::array engines{PadEngine::classic, PadEngine::granular, PadEngine::additive, PadEngine::spectral};
    const auto source = struck(48000, 48000, 55, 1);
    const auto setUp = [&](Rig& a) {
        for (std::size_t i = 0; i < kd::kPads; ++i) {
            a.sounds[i] = {source, {}, 48000};
            a.engine(i, engines[i % engines.size()]);
            a.mode(i, kd::PadMode::loop);
            a.pad(i, F::loop) = .3f;
            a.pad(i, F::tune) = static_cast<float>(i) * 2.5f - 10;
        }
        a.load();
    };
    constexpr int blocks = 60, frames = 512;
    // Every pad struck, then `blocks` blocks played into `l` and `r`: what was allocated and freed while it played.
    const auto play = [&](Rig& a, std::vector<float>& l, std::vector<float>& r) {
        l.assign(static_cast<std::size_t>(blocks * frames), 0.f);
        r.assign(l.size(), 0.f);
        hba::core::test::Allocations counted;
        for (int b = 0; b < blocks; ++b) {
            a.begin();
            if (b == 0)
                for (std::size_t i = 0; i < kd::kPads; ++i)
                    a.sampler.noteOn(i, .9f);
            const auto at = static_cast<std::size_t>(b * frames);
            a.sampler.addTo(l.data() + at, r.data() + at, frames, 1);
        }
        return std::pair{counted.allocated(), counted.freed()};
    };
    Rig moved;
    setUp(moved);
    std::vector<float> l1, r1, l2, r2;
    CHECK(play(moved, l1, r1) == std::pair<std::size_t, std::size_t>{});
    for (const double rate : {96000.0, 192000.0, 44100.0, 48000.0}) {
        CAPTURE(rate);
        REQUIRE(moved.sampler.report().sounding);
        moved.sampler.prepare(rate);
        moved.begin();
        moved.play(frames);
        CHECK(std::ranges::all_of(moved.l, [](float v) { return v == 0; }));
        CHECK_FALSE(moved.sampler.report().sounding);
        setUp(moved);
        Rig made(rate);
        setUp(made);
        CHECK(play(moved, l1, r1) == std::pair<std::size_t, std::size_t>{});
        CHECK(play(made, l2, r2) == std::pair<std::size_t, std::size_t>{});
        CHECK(l1 == l2);
        CHECK(r1 == r2);
        CHECK(std::ranges::all_of(l1, [](float v) { return std::isfinite(v); }));
        CHECK(std::ranges::any_of(l1, [](float v) { return std::abs(v) > .01f; }));
    }
}
TEST_CASE("The audio thread allocates and frees nothing while a worker swaps the kit and the audition and models "
          "arrive mid-block",
          "[engine]") {
    using kd::PadEngine;
    constexpr double rate = 48000;
    const auto first = struck(48000, rate, 55, 1), second = struck(36000, rate, 82.5, 2);
    Rig a(rate);
    for (auto& s : a.sounds)
        s = {first, {}, rate};
    constexpr std::array engines{PadEngine::classic, PadEngine::granular, PadEngine::additive, PadEngine::spectral};
    for (std::size_t i = 0; i < kd::kPads; ++i) {
        a.engine(i, engines[i % engines.size()]);
        a.mode(i, i % 3 == 0 ? kd::PadMode::loop : i % 3 == 1 ? kd::PadMode::gate : kd::PadMode::oneShot);
    }
    kd::KitAudio kit{};
    a.load({}, &kit, false);
    kd::Engine audition;
    audition.prepare(rate);
    REQUIRE(audition.publish(audition.request(), first, {}, rate));
    std::array<kd::Audition, kd::kPads> next{};
    for (auto& s : next)
        s = {second, {}, rate};
    static_assert(kd::kBankSize == kd::kPads);

    // The worker answers each stage once the audio thread asks for it, as the processor's workers do.
    std::atomic<int> asked{0}, answered{0};
    std::atomic<bool> failed{false};
    std::thread worker([&] {
        const auto await = [&](int stage) {
            while (asked.load() < stage)
                std::this_thread::sleep_for(std::chrono::microseconds(200));
        };
        await(1);
        for (std::size_t i = 0; i < kd::kPads; ++i)
            if (engines[i % engines.size()] == PadEngine::additive && !kd::analysePartials(kit[i]))
                failed = true;
        answered = 1;
        await(2);
        kd::KitAudio swapped{};
        if (!a.sampler.publish(a.sampler.request(), next, a.labels, {}, &swapped))
            failed = true;
        if (!audition.publish(audition.request(), second, {}, rate) ||
            !audition.publishBank(audition.requestBank(), next))
            failed = true;
        for (std::size_t i = 0; i < kd::kPads; ++i)
            if (engines[i % engines.size()] == PadEngine::additive && !kd::analysePartials(swapped[i]))
                failed = true;
        answered = 2;
    });

    std::vector<float> l(512), r(512);
    std::size_t allocated = 0, freed = 0;
    int blocks = 0;
    float classicHead = -1;
    {
        hba::core::test::Allocations counted;
        for (; blocks < 20000 && answered.load() < 2; ++blocks) {
            if (blocks == 40)
                asked = 1;
            if (answered.load() == 1 && asked.load() == 1)
                asked = 2;
            a.sampler.begin(a.params, false, {120, blocks * .5, true, true});
            (void)a.sampler.analysisAsked();
            audition.begin(false);
            audition.process(l.data(), r.data(), 512, 1);
            if (blocks % 23 == 0) {
                a.sampler.addTo(l.data(), r.data(), 200, 1);
                for (std::size_t i = 0; i < kd::kPads; ++i)
                    a.sampler.noteOn(i, .8f);
                a.sampler.addTo(l.data() + 200, r.data() + 200, 312, 1);
            } else if (blocks % 23 == 11) {
                for (std::size_t i = 0; i < kd::kPads; ++i)
                    a.sampler.noteOff(i);
                a.sampler.addTo(l.data(), r.data(), 512, 1);
            } else if (blocks % 97 == 50) {
                a.sampler.panic();
                a.sampler.addTo(l.data(), r.data(), 512, 1);
            } else {
                a.sampler.addTo(l.data(), r.data(), 512, 1);
            }
            (void)a.sampler.report();
            (void)audition.playback();
        }
        // Blocks on after the last answer, so the swapped kit and its models play too.
        for (int more = 0; more < 200; ++more, ++blocks) {
            a.sampler.begin(a.params, false, {120, blocks * .5, true, true});
            audition.begin(false);
            audition.process(l.data(), r.data(), 512, 1);
            if (more % 23 == 0)
                for (std::size_t i = 0; i < kd::kPads; ++i)
                    a.sampler.noteOn(i, .8f);
            a.sampler.addTo(l.data(), r.data(), 512, 1);
            if (more == 0)
                classicHead = a.sampler.report().padPosition[8];
        }
        allocated = counted.allocated();
        freed = counted.freed();
    }
    worker.join();
    CHECK_FALSE(failed.load());
    CHECK(answered.load() == 2);
    CAPTURE(blocks);
    CHECK(allocated == 0);
    CHECK(freed == 0);
    // Pad 9 is a Classic one shot: a block into its hit it is a block into the swapped file, not the first.
    CHECK(std::abs(classicHead * static_cast<float>(second.size()) - 512) < 8);
}

TEST_CASE("Additive plays every path on its RealtimeSanitizer list through the cell", "[engine]") {
    using kd::PadEngine, kd::PadMode;
    const Walk additive{.engine = PadEngine::additive};
    SECTION("A hit at an onset, mid-sound, inside an attack, at the file's first frame and at End, forward and "
            "reversed, mono and stereo, at 48, 96 and 192 kHz") {
        for (const double rate : {48000., 96000., 192000.})
            for (const bool stereo : {true, false})
                for (const bool reverse : {false, true})
                    for (const float start : kStarts) {
                        CAPTURE(rate, stereo, reverse, start);
                        auto w = additive;
                        w.rate = rate;
                        w.stereo = stereo;
                        w.frames = 32;
                        const auto loudest = walk(w, [&](Rig& a) {
                            a.pad(0, F::start) = start;
                            a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
                        });
                        CHECK(loudest > .01f);
                    }
    }
    SECTION("Speed 1, 0.25, 4 and 0 forward and reversed (-1, -0), across onsets either way, in calls of 1 and 32") {
        for (const float speed : {1.f, .25f, 4.f, 0.f})
            for (const bool reverse : {false, true})
                for (const int frames : {1, 32}) {
                    CAPTURE(speed, reverse, frames);
                    auto w = additive;
                    w.frames = frames;
                    w.blocks = frames == 1 ? 3000 : 400;
                    const auto loudest = walk(w, [&](Rig& a) {
                        a.mode(0, PadMode::gate);
                        a.pad(0, F::speed) = speed;
                        a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
                    });
                    CHECK(loudest > .01f);
                }
    }
    SECTION("A jump between calls, and into an attack") {
        for (const bool reverse : {false, true}) {
            CAPTURE(reverse);
            auto w = additive;
            w.blocks = 400;
            walk(
                w,
                [&](Rig& a) {
                    a.mode(0, PadMode::gate);
                    a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
                },
                [](Rig& a, int b) {
                    if (b % 7 == 0)
                        a.pad(0, F::start) = b % 14 == 0 ? .5f - .001f : static_cast<float>((b * 37 % 90) / 100.);
                });
        }
    }
    SECTION("A loop wrapping, a loop shorter than a hop, and a loop whose last call is one frame") {
        for (const bool reverse : {false, true})
            for (const float loop : {.5f, .9999f, 0.f}) {
                CAPTURE(reverse, loop);
                auto w = additive;
                w.blocks = 600;
                // 24001 frames: a whole-file loop leaves one frame for its last call.
                w.length = loop == 0 ? 24001 : 48000;
                walk(w, [&](Rig& a) {
                    a.mode(0, PadMode::loop);
                    a.pad(0, F::loop) = loop;
                    a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
                });
            }
    }
    SECTION("End shrinking under the head, and First rising above it reversed") {
        for (const bool reverse : {false, true})
            for (const auto mode : {PadMode::oneShot, PadMode::gate, PadMode::loop}) {
                CAPTURE(reverse, static_cast<int>(mode));
                auto w = additive;
                w.blocks = 400;
                walk(
                    w,
                    [&](Rig& a) {
                        a.mode(0, mode);
                        a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
                    },
                    [](Rig& a, int b) { a.pad(0, F::end) = static_cast<float>(1 - .9 * b / 400.); });
            }
    }
    SECTION("Pitch changing every call") {
        for (const bool reverse : {false, true}) {
            CAPTURE(reverse);
            auto w = additive;
            w.frames = 7;
            w.blocks = 1500;
            walk(
                w, [&](Rig& a) { a.pad(0, F::reverse) = reverse ? 1.f : 0.f; },
                [](Rig& a, int b) { a.pad(0, F::tune) = static_cast<float>(24 * std::sin(b * .3)); });
        }
    }
    SECTION("Every row of Additive's law swept every call, Formant away from 0 and Noise from 0 to 2") {
        for (const auto field : {SampleField::partials, SampleField::wobble, SampleField::oddEven,
                                 SampleField::inharmonic, SampleField::shift, SampleField::noise, SampleField::formant})
            for (const bool stereo : {true, false}) {
                CAPTURE(static_cast<int>(field), stereo);
                const auto& range = hba::core::sampleRange(field);
                auto w = additive;
                w.stereo = stereo;
                w.blocks = 400;
                walk(
                    w,
                    [](Rig& a) {
                        a.mode(0, PadMode::loop);
                        a.pad(0, rowField(SampleField::formant)) = 7;
                    },
                    [&](Rig& a, int b) {
                        const double u = .5 + .5 * std::sin(b * .2);
                        a.pad(0, rowField(field)) = static_cast<float>(range.min + (range.max - range.min) * u);
                    });
            }
    }
    // The struck sound's onsets are every eighth of it. Reversed, a head reads the file from its end, and an attack
    // plays from above its onset: .498 is 2 ms above the onset at .5, .477 23 ms.
    SECTION("A head held at step 0 or -0 inside an attack, from the hit or stopped while the attack plays") {
        for (const bool reverse : {false, true})
            for (const int stop : {0, 8}) {
                CAPTURE(reverse, stop);
                auto w = additive;
                w.blocks = 200;
                const float start = reverse ? (stop == 0 ? .498f : .477f) : (stop == 0 ? .252f : .2495f);
                const auto loudest = walk(
                    w,
                    [&](Rig& a) {
                        a.mode(0, PadMode::gate);
                        a.pad(0, F::start) = start;
                        a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
                        a.pad(0, F::speed) = stop == 0 ? 0.f : 1.f;
                    },
                    [&](Rig& a, int b) {
                        if (b == stop)
                            a.pad(0, F::speed) = 0;
                    });
                CHECK(loudest > .01f);
            }
    }
    SECTION("A loop moved under the attack's read folding into it, which lets go and fades where it reads") {
        for (const bool reverse : {false, true})
            for (const auto moved : {F::end, F::loop, F::start}) {
                CAPTURE(reverse, static_cast<int>(moved));
                auto w = additive;
                w.frames = 32;
                w.blocks = 200;
                walk(
                    w,
                    [&](Rig& a) {
                        a.mode(0, PadMode::loop);
                        a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
                        a.pad(0, F::start) = .25f;
                        a.pad(0, F::loop) = .25f;
                        a.pad(0, F::end) = .27f;
                    },
                    [&](Rig& a, int b) {
                        if (b < 40 && b % 3 == 2)
                            a.pad(0, moved) = (moved == F::end ? .27f : .25f) + .001f * static_cast<float>(b % 4);
                    });
            }
    }
    SECTION("A forward head that stood in an onset's lead enters its attack late, and its lanes glide on at the "
            "onset in place of a restart") {
        for (const float speed : {1.f, 4.f}) {
            CAPTURE(speed);
            auto w = additive;
            w.frames = 32;
            w.blocks = 300;
            walk(
                w,
                [](Rig& a) {
                    a.mode(0, PadMode::gate);
                    a.pad(0, F::start) = .25f - .0005f;
                    a.pad(0, F::speed) = 0;
                },
                [&](Rig& a, int b) {
                    if (b == 160)
                        a.pad(0, F::speed) = speed;
                });
        }
    }
    SECTION("A third attack's read not started while two play") {
        for (const bool reverse : {false, true}) {
            CAPTURE(reverse);
            auto w = additive;
            w.frames = 32;
            w.blocks = 200;
            walk(
                w,
                [&](Rig& a) {
                    a.mode(0, PadMode::gate);
                    a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
                },
                [&](Rig& a, int b) {
                    constexpr std::array<float, 4> onsets{.125f, .375f, .625f, .875f};
                    if (b < 12)
                        a.pad(0, F::start) = onsets[static_cast<std::size_t>(b % 4)] + (reverse ? -.001f : .001f);
                });
        }
    }
    SECTION("A model with no partials, one with every slot, and a hit before the model is made") {
        auto none = additive;
        none.silent = true;
        CHECK(walk(none, [](Rig&) {}) == 0);
        kd::KitAudio view{};
        const auto chord = heldSaw(48000, 48000, 41);
        Rig dense;
        dense.sounds[0] = {chord, {}, 48000};
        dense.engine(0, PadEngine::additive);
        dense.load({}, &view);
        std::array<float, hba::core::kSampleFieldCount> rows{};
        for (std::size_t f = 0; f < rows.size(); ++f)
            rows[f] = dense.pad(0, rowField(static_cast<SampleField>(f)));
        CHECK(kd::partialTracks(view[0], rows, 64).hz.size() == static_cast<std::size_t>(hba::core::kPartialLimit));
        CHECK(walk(additive, [](Rig& a) { a.pad(0, rowField(SampleField::partials)) = 256; }) > .01f);
        auto unmade = additive;
        unmade.makeModels = false;
        CHECK(walk(unmade, [](Rig&) {}) > .01f);
    }
}

TEST_CASE("Granular plays every path on the list derived from its engine through the cell", "[engine]") {
    using kd::PadEngine, kd::PadMode;
    const Walk granular{.engine = PadEngine::granular};
    SECTION("Taps 1 to 8 with Spacing, every Taper, Smooth 0 and 1, and Density, Jitter, Spread and Size swept") {
        for (const auto field : {SampleField::taps, SampleField::taper, SampleField::smooth, SampleField::density,
                                 SampleField::jitter, SampleField::spread, SampleField::size, SampleField::spacing})
            for (const bool stereo : {true, false}) {
                CAPTURE(static_cast<int>(field), stereo);
                const auto& range = hba::core::sampleRange(field);
                auto w = granular;
                w.stereo = stereo;
                w.blocks = 400;
                walk(
                    w,
                    [](Rig& a) {
                        a.mode(0, PadMode::loop);
                        a.pad(0, rowField(SampleField::taps)) = 7;
                        a.pad(0, rowField(SampleField::spacing)) = .3f;
                    },
                    [&](Rig& a, int b) {
                        const double u = .5 + .5 * std::sin(b * .2);
                        const double v = range.min + (range.max - range.min) * u;
                        a.pad(0, rowField(field)) = static_cast<float>(range.choices.empty() ? v : std::round(v));
                    });
            }
    }
    SECTION("A hit at an onset, mid-sound and inside an attack, at speeds 1, 0.25, 4, 0 either way") {
        for (const float start : kStarts)
            for (const float speed : {1.f, .25f, 4.f, 0.f})
                for (const bool reverse : {false, true}) {
                    CAPTURE(start, speed, reverse);
                    auto w = granular;
                    w.frames = 32;
                    walk(w, [&](Rig& a) {
                        a.mode(0, PadMode::gate);
                        a.pad(0, F::start) = start;
                        a.pad(0, F::speed) = speed;
                        a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
                    });
                }
    }
    SECTION("A jump between calls, a loop longer and shorter than a grain, and End moving, in calls of 1 and 32") {
        for (const float loop : {.5f, .9999f})
            for (const int frames : {1, 32}) {
                CAPTURE(loop, frames);
                auto w = granular;
                w.frames = frames;
                w.blocks = frames == 1 ? 3000 : 400;
                walk(
                    w,
                    [&](Rig& a) {
                        a.mode(0, PadMode::loop);
                        a.pad(0, F::loop) = loop;
                    },
                    [](Rig& a, int b) {
                        if (b % 50 == 0)
                            a.pad(0, F::start) = static_cast<float>((b * 37 % 40) / 100.);
                        a.pad(0, F::end) = static_cast<float>(1 - .3 * (b % 100) / 100.);
                    });
            }
    }
    SECTION("Eight taps a few milliseconds apart over many hits, live and with no deadline, at Density 10, round a "
            "loop whose End lies between frames, Start moving") {
        for (const bool deadline : {true, false})
            for (const double rate : {44100., 192000.}) {
                CAPTURE(deadline, rate);
                auto w = granular;
                w.rate = rate;
                w.frames = 256;
                w.blocks = 200;
                walk(
                    w,
                    [&](Rig& a) {
                        a.sampler.setDeadline(deadline);
                        a.mode(0, PadMode::loop);
                        a.pad(0, rowField(SampleField::taps)) = 8;
                        a.pad(0, rowField(SampleField::spacing)) = .02f;
                        a.pad(0, rowField(SampleField::density)) = 10;
                        a.pad(0, F::loop) = .2f;
                        a.pad(0, F::end) = static_cast<float>(.9 + .37 / rate);
                    },
                    [](Rig& a, int b) {
                        if (b % 40 == 20)
                            a.pad(0, F::start) = static_cast<float>(.2 + (b * 37 % 50) / 100.);
                    });
            }
    }
}

TEST_CASE("Spectral plays every path on the list derived from its engine through the cell", "[engine]") {
    // The cell never turns a head: Reverse is taken at the hit and a loop only wraps, so the engine's own tests play
    // its turns.
    using kd::PadEngine, kd::PadMode;
    const Walk spectral{.engine = PadEngine::spectral};
    SECTION("A start at the file's first frame, mid-sound and on an onset, mono and stereo, at step 0, -0 and moving") {
        for (const float start : {0.f, .31f, .25f})
            for (const bool stereo : {true, false})
                for (const bool reverse : {false, true})
                    for (const float speed : {0.f, 1.f}) {
                        CAPTURE(start, stereo, reverse, speed);
                        auto w = spectral;
                        w.stereo = stereo;
                        w.frames = 32;
                        const auto loudest = walk(w, [&](Rig& a) {
                            a.mode(0, PadMode::gate);
                            a.pad(0, F::start) = start;
                            a.pad(0, F::speed) = speed;
                            a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
                        });
                        CHECK(loudest > .01f);
                    }
    }
    SECTION("Host calls of 1, 7, 32 and 333 frames at 44.1, 96 and 192 kHz, the frames made at decimation 1, 2 and 4, "
            "the octave levels read at +36 semitones") {
        for (const double rate : {44100., 96000., 192000.})
            for (const int frames : {1, 7, 32, 333}) {
                CAPTURE(rate, frames);
                auto w = spectral;
                w.rate = rate;
                w.frames = frames;
                w.blocks = std::max(12, 6000 / frames);
                walk(
                    w,
                    [](Rig& a) {
                        a.mode(0, PadMode::loop);
                        a.pad(0, F::speed) = .5f;
                    },
                    [](Rig& a, int b) {
                        a.pad(0, F::tune) = b % 40 < 20 ? 0.f : kd::kTuneSemitones;
                        a.params[kd::ParamId::tune] = b % 40 < 20 ? 0.f : 12.f;
                    });
            }
    }
    SECTION("A jump between calls, into an attack too, and loops shorter and longer than a frame that the head "
            "crosses") {
        for (const float length : {.003f, .01f, .25f})
            for (const float speed : {1.f, 4.f})
                for (const bool reverse : {false, true}) {
                    CAPTURE(length, speed, reverse);
                    auto w = spectral;
                    w.frames = 32;
                    w.blocks = 400;
                    walk(
                        w,
                        [&](Rig& a) {
                            a.mode(0, PadMode::loop);
                            a.pad(0, F::start) = .3f;
                            a.pad(0, F::loop) = .3f;
                            a.pad(0, F::end) = .3f + length;
                            a.pad(0, F::speed) = speed;
                            a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
                        },
                        [&](Rig& a, int b) {
                            if (b % 97 == 50) {
                                a.pad(0, F::start) = b % 2 == 0 ? .25f - .001f : .3f;
                                a.pad(0, F::loop) = a.pad(0, F::start);
                                a.pad(0, F::end) = a.pad(0, F::start) + length;
                            }
                        });
                }
    }
    SECTION("First, frames, loopA and loopB moved every call, forward and reversed") {
        for (const bool reverse : {false, true})
            for (const auto mode : {PadMode::loop, PadMode::gate}) {
                CAPTURE(reverse, static_cast<int>(mode));
                auto w = spectral;
                w.frames = 32;
                w.blocks = 600;
                walk(
                    w,
                    [&](Rig& a) {
                        a.mode(0, mode);
                        a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
                    },
                    [](Rig& a, int b) {
                        const double u = .5 + .5 * std::sin(b * .37);
                        a.pad(0, F::end) = static_cast<float>(.55 + .4 * u);
                        a.pad(0, F::loop) = static_cast<float>(.1 + .3 * (1 - u));
                        a.pad(0, F::start) = static_cast<float>(.05 * u);
                    });
            }
    }
    SECTION("Every row at once, swept every call") {
        for (const bool stereo : {true, false}) {
            CAPTURE(stereo);
            auto w = spectral;
            w.stereo = stereo;
            w.blocks = 400;
            const auto loudest = walk(
                w, [](Rig& a) { a.mode(0, PadMode::loop); },
                [](Rig& a, int b) {
                    const double u = .5 + .5 * std::sin(b * .2);
                    for (const auto field :
                         {SampleField::fill, SampleField::blur, SampleField::sift, SampleField::comb})
                        a.pad(0, rowField(field)) = static_cast<float>(u);
                    a.pad(0, rowField(SampleField::low)) = static_cast<float>(20 + 400 * u);
                    a.pad(0, rowField(SampleField::high)) = static_cast<float>(20000 - 15000 * u);
                    a.pad(0, rowField(SampleField::formant)) = static_cast<float>(24 * u - 12);
                });
            CHECK(loudest > .001f);
        }
    }
    SECTION("A row the table never gives, NaN or infinite, plays nothing that is not a number") {
        constexpr float kInf = std::numeric_limits<float>::infinity();
        for (const auto field : {SampleField::fill, SampleField::blur, SampleField::sift, SampleField::low,
                                 SampleField::high, SampleField::comb, SampleField::formant})
            for (const float bad : {std::numeric_limits<float>::quiet_NaN(), kInf, -kInf}) {
                CAPTURE(static_cast<int>(field), bad);
                auto w = spectral;
                w.blocks = 60;
                walk(w, [&](Rig& a) {
                    a.mode(0, PadMode::loop);
                    a.pad(0, rowField(field)) = bad;
                });
            }
    }
}

TEST_CASE("Additive's models for a kit of nine, as the worker makes them when a kit loads", "[benchmark]") {
    using Clock = std::chrono::steady_clock;
    const auto timeKit = [](const char* what, double rate, const std::function<void(Rig&)>& fill) {
        Rig a(rate);
        fill(a);
        kd::KitAudio view{};
        for (std::size_t i = 0; i < kd::kPads; ++i)
            a.engine(i, kd::PadEngine::additive);
        a.load({}, &view, false);
        double longest = 0, seconds = 0;
        const auto t0 = Clock::now();
        for (std::size_t i = 0; i < kd::kPads; ++i) {
            const auto p0 = Clock::now();
            REQUIRE(kd::analysePartials(view[i]));
            longest = std::max(longest, std::chrono::duration<double>(Clock::now() - p0).count());
            seconds += static_cast<double>(view[i].frames) / view[i].rate;
        }
        const double took = std::chrono::duration<double>(Clock::now() - t0).count();
        std::printf("[benchmark] models of %s at %.0f Hz: %.2f s of audio in %.3f s on one worker (longest pad %.3f "
                    "s)\n",
                    what, rate, seconds, took, longest);
    };
    for (const double rate : {48000., 96000.}) {
        // A drum kit's one-shots: a quarter of a second to a second and a half each, mono.
        std::array<std::vector<float>, kd::kPads> shots;
        for (std::size_t i = 0; i < kd::kPads; ++i)
            shots[i] = struck(static_cast<std::size_t>(rate * (.25 + .15 * static_cast<double>(i))), rate,
                              55 * (1 + .25 * static_cast<double>(i % 4)), static_cast<std::uint32_t>(i));
        timeKit("nine struck one-shots", rate, [&](Rig& a) {
            for (std::size_t i = 0; i < kd::kPads; ++i)
                a.sounds[i] = {shots[i], {}, rate};
        });
        // The densest kit: two seconds of every slot on both sides on every pad.
        const auto left = heldSaw(static_cast<std::size_t>(rate * 2), rate, 41);
        const auto right = heldSaw(static_cast<std::size_t>(rate * 2), rate, 43);
        timeKit("nine 2 s stereo saws", rate, [&](Rig& a) {
            for (auto& s : a.sounds)
                s = {left, right, rate};
        });
    }
}
namespace {
// Shares of a 512-sample block at the median, the 99th percentile and the worst: each block's least time over three
// takes of the same blocks, every pad struck afresh at each, so what is timed is the engines' cost and not the
// machine's interruptions.
struct Shares {
    double median = 0, high = 0, worst = 0;
};
Shares timeBlocks(Rig& a, int blocks) {
    std::vector<double> least(static_cast<std::size_t>(blocks), std::numeric_limits<double>::infinity());
    std::vector<float> l(512), r(512);
    for (int take = 0; take < 3; ++take) {
        a.sampler.suspend();
        for (std::size_t i = 0; i < kd::kPads; ++i)
            a.sampler.noteOn(i, 1);
        for (auto& t : least) {
            const double t0 = hba::core::test::threadSeconds();
            a.sampler.begin(a.params);
            a.sampler.addTo(l.data(), r.data(), 512, 1);
            t = std::min(t, hba::core::test::threadSeconds() - t0);
        }
    }
    std::ranges::sort(least);
    const double block = 512 / a.rate;
    return {least[least.size() / 2] / block, least[least.size() * 99 / 100] / block, least.back() / block};
}
// Two seconds of noise for each side, the same at every call with one seed.
std::array<std::vector<float>, 2> noise(double rate, unsigned seed) {
    std::array<std::vector<float>, 2> sides;
    std::mt19937 draw(seed);
    std::uniform_real_distribution<float> any(-.3f, .3f);
    for (auto& side : sides) {
        side.resize(static_cast<std::size_t>(rate * 2));
        for (auto& v : side)
            v = any(draw);
    }
    return sides;
}
// Nine pads looping on `engine` near End at +36 semitones, where a read takes finer octaves than mid-file: stereo, or
// the left side alone.
void nearEnd(Rig& a, const std::array<std::vector<float>, 2>& sides, kd::PadEngine engine, bool stereo = true) {
    for (auto& s : a.sounds)
        s = {sides[0], stereo ? std::span<const float>(sides[1]) : std::span<const float>{}, a.rate};
    for (std::size_t i = 0; i < kd::kPads; ++i) {
        a.engine(i, engine);
        a.mode(i, kd::PadMode::loop);
        a.pad(i, F::speed) = .67f;
        a.pad(i, F::tune) = kd::kTuneSemitones;
        a.pad(i, F::start) = .48f;
        a.pad(i, F::loop) = .48f;
        a.pad(i, F::end) = .5f;
    }
    a.params[kd::ParamId::tune] = 36 - kd::kTuneSemitones;
}
// Nine stereo Granular pads at their default rows near End at +36 semitones, the voices' budget's reference: on the M4
// Max the budget was fitted on (grain_law.h) they take this share of a 48 kHz block at the median.
constexpr double kFitted = .107;
Shares granularDefaults(double rate, int blocks) {
    Rig a(rate);
    const auto sides = noise(rate, 3);
    nearEnd(a, sides, kd::PadEngine::granular);
    a.load();
    return timeBlocks(a, blocks);
}
// How many times slower than that M4 Max this machine plays Kindred, never under 1. A benchmark holds a block to this
// many blocks, so a machine of any speed is held to what fits the M4 Max's blocks with room to spare.
double slower() {
    static const double measured = std::max(1.0, granularDefaults(48000, 100).median / kFitted);
    return measured;
}
// Nine pads, set up, looping and all struck, timed over 300 blocks of 512.
void timeNine(Rig& a, const char* what) {
    a.load();
    const auto shares = timeBlocks(a, 300);
    std::printf("[benchmark] %s %.0f Hz: median %.1f%%, 99th percentile %.1f%% of the block\n", what, a.rate,
                100 * shares.median, 100 * shares.high);
    CAPTURE(slower());
    CHECK(shares.median < slower());
}
} // namespace
TEST_CASE("Nine looping pads per engine in blocks of 512", "[benchmark]") {
    for (const auto engine : {kd::PadEngine::classic, kd::PadEngine::granular, kd::PadEngine::spectral})
        for (const double rate : {48000., 192000.}) {
            Rig a(rate);
            const auto sides = noise(rate, 3);
            for (auto& s : a.sounds)
                s = {sides[0], {}, rate};
            for (std::size_t i = 0; i < kd::kPads; ++i) {
                a.engine(i, engine);
                a.mode(i, kd::PadMode::loop);
                a.pad(i, F::speed) = .67f;
                a.pad(i, F::tune) = 3.3f;
            }
            timeNine(a, engine == kd::PadEngine::classic    ? "classic"
                        : engine == kd::PadEngine::granular ? "granular"
                                                            : "spectral");
        }
}
TEST_CASE("Nine looping Classic and Granular pads in blocks of 512 reading near End at +36 semitones", "[benchmark]") {
    for (const auto engine : {kd::PadEngine::classic, kd::PadEngine::granular})
        for (const double rate : {48000., 192000.}) {
            Rig a(rate);
            const auto sides = noise(rate, 3);
            nearEnd(a, sides, engine, false);
            timeNine(a, engine == kd::PadEngine::classic ? "classic near End at +36" : "granular near End at +36");
        }
}
TEST_CASE("Nine stereo Granular pads at their costliest, Density 10, eight taps and the shortest grains near End at "
          "+36 semitones, fit the voice's budget",
          "[benchmark]") {
    std::array<Shares, 2> plain, most;
    const std::array rates{48000., 192000.};
    for (std::size_t k = 0; k < rates.size(); ++k) {
        plain[k] = granularDefaults(rates[k], 300);
        Rig a(rates[k]);
        const auto sides = noise(rates[k], 3);
        nearEnd(a, sides, kd::PadEngine::granular);
        for (std::size_t i = 0; i < kd::kPads; ++i) {
            a.pad(i, rowField(SampleField::density)) = hba::core::sampleRange(SampleField::density).max;
            a.pad(i, rowField(SampleField::taps)) = hba::core::sampleRange(SampleField::taps).max;
            a.pad(i, rowField(SampleField::size)) = hba::core::sampleRange(SampleField::size).min;
        }
        a.load();
        most[k] = timeBlocks(a, 300);
        std::printf("[benchmark] granular stereo near End at +36 %.0f Hz: default rows median %.1f%%, 99th %.1f%%, "
                    "worst %.1f%%; costliest median %.1f%%, 99th %.1f%%, worst %.1f%% of a block\n",
                    rates[k], 100 * plain[k].median, 100 * plain[k].high, 100 * plain[k].worst, 100 * most[k].median,
                    100 * most[k].high, 100 * most[k].worst);
        // A voice whose grains would cost more lays fewer from its quietest taps, so on any machine the costliest rows
        // cost a few times what the default rows do: about three on the M4 Max and on CI's x86-64, and 50 with the
        // budget lifted.
        CHECK(most[k].median < 5 * plain[k].median);
    }
    // On the M4 Max the budget was fitted on, and a machine within a quarter of its speed, the costliest rows stay
    // under half a block at the 99th percentile at 48 kHz and every block inside its time at 192 kHz.
    const double measured = plain[0].median / kFitted;
    CAPTURE(measured);
    if (measured < 1.25) {
        CHECK(most[0].high < .5 * std::max(1., measured));
        CHECK(most[1].worst < std::max(1., measured));
    }
}
TEST_CASE("Nine stereo Granular pads looping the whole file at +36 semitones with the longest grains, one tap and "
          "eight at Spacing 0.05",
          "[benchmark]") {
    for (const double rate : {48000., 192000.}) {
        const auto sides = noise(rate, 5);
        for (const auto& [taps, spacing, what] :
             {std::tuple{1, 0.f, "Size 250 ms"}, std::tuple{8, .05f, "Size 250 ms, eight taps at Spacing 0.05"}}) {
            Rig a(rate);
            for (auto& s : a.sounds)
                s = {sides[0], sides[1], rate};
            for (std::size_t i = 0; i < kd::kPads; ++i) {
                a.engine(i, kd::PadEngine::granular);
                a.mode(i, kd::PadMode::loop);
                a.pad(i, F::start) = 0;
                a.pad(i, F::loop) = 0;
                a.pad(i, F::end) = 1;
                a.pad(i, F::tune) = kd::kTuneSemitones;
                a.pad(i, rowField(SampleField::size)) = hba::core::sampleRange(SampleField::size).max;
                a.pad(i, rowField(SampleField::taps)) = static_cast<float>(taps - 1);
                a.pad(i, rowField(SampleField::spacing)) = spacing;
            }
            a.params[kd::ParamId::tune] = 36 - kd::kTuneSemitones;
            a.load();
            const auto shares = timeBlocks(a, 400);
            std::printf("[benchmark] granular stereo whole-file loop at +36, %s, %.0f Hz: median %.1f%%, 99th %.1f%%, "
                        "worst %.1f%% of a block\n",
                        what, rate, 100 * shares.median, 100 * shares.high, 100 * shares.worst);
        }
    }
}
TEST_CASE("Nine looping stereo Spectral pads with every effect up, near End at +36 semitones, in blocks of 512",
          "[benchmark]") {
    for (const double rate : {48000., 96000., 192000.}) {
        Rig a(rate);
        const auto sides = noise(rate, 3);
        nearEnd(a, sides, kd::PadEngine::spectral);
        for (std::size_t i = 0; i < kd::kPads; ++i) {
            for (const auto field : {SampleField::fill, SampleField::blur, SampleField::sift, SampleField::comb})
                a.pad(i, rowField(field)) = 1;
            a.pad(i, rowField(SampleField::low)) = 200;
            a.pad(i, rowField(SampleField::high)) = 8000;
            a.pad(i, rowField(SampleField::formant)) = 7;
        }
        timeNine(a, "spectral every effect near End at +36");
    }
}
TEST_CASE("Nine looping Additive pads at Partials 128 and 256 in blocks of 512", "[benchmark]") {
    for (const float partials : {128.f, 256.f})
        for (const double rate : {48000., 192000.}) {
            Rig a(rate);
            // Every slot full on both sides: saws held at 41 and 43 Hz.
            const auto left = heldSaw(static_cast<std::size_t>(rate), rate, 41);
            const auto right = heldSaw(static_cast<std::size_t>(rate), rate, 43);
            for (auto& s : a.sounds)
                s = {left, right, rate};
            for (std::size_t i = 0; i < kd::kPads; ++i) {
                a.engine(i, kd::PadEngine::additive);
                a.mode(i, kd::PadMode::loop);
                a.pad(i, F::speed) = .67f;
                a.pad(i, F::tune) = 3.3f;
                a.pad(i, rowField(SampleField::partials)) = partials;
            }
            timeNine(a, partials > 128 ? "additive 256" : "additive 128");
        }
}
TEST_CASE("A one shot shorter than its release falls from its first frame to silence at End") {
    Rig a;
    a.pad(0, F::end) = .25f;
    a.pad(0, F::release) = 60;
    a.pad(0, F::fade) = 0;
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(512);
    CHECK(a.l[0] == .5f);
    CHECK(a.l[1] == .5f);
    CHECK(a.l[2] < .5f);
    CHECK(a.l[120] > .1f);
    CHECK(a.l[120] < .2f);
    CHECK(a.l[240] == 0);
    CHECK(largestStep({a.l.begin() + 1, a.l.begin() + 300}) < .5f / 100);
}
TEST_CASE("A hit from inside the sound fades in over Fade; from the file's first frame it is the file's own onset") {
    for (const auto engine : {kd::PadEngine::classic, kd::PadEngine::granular, kd::PadEngine::spectral}) {
        CAPTURE(static_cast<int>(engine));
        Rig a;
        a.mode(0, kd::PadMode::gate);
        a.pad(0, F::start) = .5f;
        a.pad(0, F::fade) = 1;
        a.mode(1, kd::PadMode::gate);
        a.pad(1, F::pan) = 1;
        a.pad(0, F::pan) = -1;
        a.engine(0, engine);
        a.engine(1, engine);
        a.load();
        a.sampler.noteOn(0, 1);
        a.sampler.noteOn(1, 1);
        a.play(128);
        // Spectral's attack comes back through its frames' transforms: the file's own samples, to a float's rounding.
        const float rounding = engine == kd::PadEngine::spectral ? 1e-6f : 0.f;
        CHECK(a.l[0] == 0);
        CHECK(a.l[24] > .2f);
        CHECK(a.l[24] < .3f);
        CHECK(std::abs(a.l[60] - .5f) <= rounding);
        CHECK(std::abs(a.r[0] - .5f) <= rounding);
    }
}
TEST_CASE("Classic's tape stops to silence, never a held level, and starts again cleanly", "[engine][truth]") {
    // A kick: a pitch falling from 150 to 50 Hz under a decay, held as a loop so the tape keeps a level to stop on.
    std::vector<float> kick(48000);
    double phase = 0;
    for (std::size_t n = 0; n < kick.size(); ++n) {
        const double t = static_cast<double>(n) / 48000;
        phase += 2 * std::numbers::pi * (50 + 100 * std::exp(-t * 30)) / 48000;
        kick[n] = static_cast<float>(.8 * std::exp(-t * 4) * std::sin(phase) + .1);
    }
    const auto run = [&](double stopMs, std::vector<float>& out) {
        Rig a;
        a.sounds[0] = {kick, {}, 48000};
        a.mode(0, kd::PadMode::loop);
        a.pad(0, F::fade) = 5;
        a.load();
        a.sampler.noteOn(0, 1);
        constexpr int block = 64;
        const auto stop = static_cast<std::size_t>(stopMs * 48), rest = std::size_t{9600}, start = std::size_t{4800};
        const auto frames = 2400 + stop + rest + start + 2400;
        out.assign(frames, 0);
        std::vector<float> r(frames);
        for (std::size_t n = 0; n < frames; n += block) {
            double speed = 1;
            if (n >= 2400 && n < 2400 + stop)
                speed = 1 - static_cast<double>(n - 2400) / static_cast<double>(stop);
            else if (n >= 2400 + stop && n < 2400 + stop + rest)
                speed = 0;
            else if (n >= 2400 + stop + rest && n < 2400 + stop + rest + start)
                speed = static_cast<double>(n - 2400 - stop - rest) / static_cast<double>(start);
            a.pad(0, F::speed) = static_cast<float>(speed);
            a.begin();
            a.sampler.addTo(out.data() + n, r.data() + n, block, 1);
        }
        return 2400 + stop;
    };
    std::vector<float> steady;
    {
        Rig a;
        a.sounds[0] = {kick, {}, 48000};
        a.mode(0, kd::PadMode::loop);
        a.load();
        a.sampler.noteOn(0, 1);
        steady.assign(48000, 0);
        std::vector<float> r(steady.size());
        a.sampler.addTo(steady.data(), r.data(), static_cast<int>(steady.size()), 1);
    }
    // The kick's own fastest move, and the stop's gain falling over three milliseconds from its full level.
    const double bound = largestStep(steady) + .9 / 144 + .002;
    for (const double stopMs : {100., 500., 2000.}) {
        CAPTURE(stopMs);
        std::vector<float> out;
        const auto stopped = run(stopMs, out);
        CHECK(largestStep(out) <= bound);
        // Stopped: nothing at all, so no level is left on the bus.
        for (std::size_t n = stopped + 480; n < stopped + 9600; ++n)
            REQUIRE(out[n] == 0);
        // And under the stop's last eighth, what is left falls with the tape.
        double before = 0, last = 0;
        for (std::size_t n = stopped - 4800; n < stopped - 2400; ++n)
            before = std::max(before, static_cast<double>(std::abs(out[n])));
        for (std::size_t n = stopped - 480; n < stopped; ++n)
            last = std::max(last, static_cast<double>(std::abs(out[n])));
        CHECK(last < before);
        // Started again, it sounds.
        CHECK(std::ranges::any_of(out.end() - 2400, out.end(), [](float v) { return std::abs(v) > .05f; }));
    }
}
TEST_CASE("A one shot whose head does not move is held only while its key is down", "[engine]") {
    for (const auto engine :
         {kd::PadEngine::granular, kd::PadEngine::classic, kd::PadEngine::additive, kd::PadEngine::spectral}) {
        CAPTURE(static_cast<int>(engine));
        const auto tone = sine(48000, 110, 48000, .5f);
        const auto loudest = [](const Rig& a, int from, int to) {
            float most = 0;
            for (int n = from; n < to; ++n)
                most = std::max(most, std::abs(a.l[static_cast<std::size_t>(n)]));
            return most;
        };
        {
            // Held: Granular sustains it frozen and Classic's stopped tape is silent, but both stay until key up.
            Rig a;
            a.sounds[0] = {tone, {}, 48000};
            a.engine(0, engine);
            a.pad(0, F::speed) = 0;
            a.load();
            a.sampler.noteOn(0, 1);
            for (int i = 0; i < 40; ++i)
                a.play(2400);
            CHECK(a.sampler.position(0) >= 0);
            if (engine == kd::PadEngine::granular)
                CHECK(loudest(a, 0, 2400) > .3f);
            a.sampler.noteOff(0);
            a.play(240 + 64);
            a.play(64);
            CHECK(loudest(a, 0, 64) == 0);
            CHECK(a.sampler.position(0) < 0);
        }
        {
            // Let go before it freezes: the release starts as the head stops.
            Rig a;
            a.sounds[0] = {tone, {}, 48000};
            a.engine(0, engine);
            a.load();
            a.sampler.noteOn(0, 1);
            a.sampler.noteOff(0);
            a.play(2400);
            CHECK(loudest(a, 1200, 2400) > .3f);
            a.pad(0, F::speed) = 0;
            a.begin();
            a.play(240 + 64);
            a.play(64);
            CHECK(loudest(a, 0, 64) == 0);
            CHECK(a.sampler.position(0) < 0);
        }
        {
            // A choke still cuts it.
            Rig a;
            a.sounds[0] = a.sounds[1] = {tone, {}, 48000};
            a.engine(0, engine);
            a.pad(0, F::speed) = 0;
            a.pad(0, F::choke) = a.pad(1, F::choke) = 1;
            a.pad(1, F::pan) = 1;
            a.load();
            a.sampler.noteOn(0, 1);
            a.play(2400);
            a.sampler.noteOn(1, 1);
            a.play(240);
            CHECK(a.sampler.position(0) < 0);
        }
        {
            // Printed, the key goes up after the region's own length, and the release ends it.
            Rig a;
            a.sounds[0] = {tone, {}, 48000};
            a.engine(0, engine);
            a.pad(0, F::speed) = 0;
            a.pad(0, F::release) = 20;
            kd::KitAudio view;
            a.load({}, &view);
            CHECK(kd::regionFrames(view[0], a.params, 0) == 48000);
            const auto hit = kd::renderPad(view[0], a.params, 0);
            CHECK(hit.size() / 2 <= 48000 + 960 + 2);
            CHECK(hit.size() / 2 >= 48000);
        }
    }
}
TEST_CASE("Additive's head held still where its hit starts sustains the sound there: on the onset forward, at the "
          "file's end reversed",
          "[engine]") {
    const auto tone = sine(48000, 110, 48000, .5f);
    for (const bool reverse : {false, true}) {
        CAPTURE(reverse);
        Rig a;
        a.sounds[0] = {tone, {}, 48000};
        a.engine(0, kd::PadEngine::additive);
        a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
        a.pad(0, F::speed) = 0;
        a.load();
        a.sampler.noteOn(0, 1);
        for (int i = 0; i < 40; ++i)
            a.play(2400);
        float most = 0;
        for (std::size_t n = 0; n < 2400; ++n)
            most = std::max(most, std::abs(a.l[n]));
        CHECK(most > .3f);
    }
}
TEST_CASE("An Additive hit before its clip's model is made plays Classic to its end; the next hit plays Additive",
          "[engine]") {
    // An octave up: Classic reads the file twice as fast, Additive keeps its length.
    const auto tone = sine(9600, 220, 48000, .5f);
    Rig a;
    a.sounds[0] = {tone, {}, 48000};
    a.engine(0, kd::PadEngine::additive);
    a.pad(0, F::tune) = 12;
    kd::KitAudio view{};
    a.load({}, &view, false);
    const auto hitFrames = [&a](const std::function<void(int)>& during) {
        a.sampler.noteOn(0, 1);
        std::size_t last = 0;
        for (int block = 0; block < 40; ++block) {
            during(block);
            a.begin();
            a.play(512);
            for (std::size_t n = 0; n < 512; ++n)
                if (std::abs(a.l[n]) > 1e-4f)
                    last = static_cast<std::size_t>(block) * 512 + n;
        }
        return last;
    };
    // The model made while the Classic hit sounds leaves that hit Classic.
    const auto early = hitFrames([&](int block) {
        if (block == 2)
            REQUIRE(kd::analysePartials(view[0]));
    });
    const auto later = hitFrames([](int) {});
    CAPTURE(early, later);
    CHECK(early < 4800 + 600);
    CHECK(later > 9000);
}
TEST_CASE("Behind the seam the head moves with Start while the hit plays; Classic takes Start at the hit", "[engine]") {
    for (const auto engine :
         {kd::PadEngine::granular, kd::PadEngine::additive, kd::PadEngine::spectral, kd::PadEngine::classic}) {
        CAPTURE(static_cast<int>(engine));
        const auto tone = sine(48000, 110, 48000, .5f);
        Rig a;
        a.sounds[0] = {tone, {}, 48000};
        a.engine(0, engine);
        a.mode(0, kd::PadMode::gate);
        a.load();
        a.sampler.noteOn(0, 1);
        a.play(2400);
        a.play(2400);
        CHECK(std::abs(a.sampler.position(0) - .1f) < .01f);
        a.pad(0, F::start) = .5f;
        a.begin();
        a.play(64);
        const float moved = engine != kd::PadEngine::classic ? .6f : .1f;
        CHECK(std::abs(a.sampler.position(0) - moved) < .01f);
        a.play(2400);
        a.play(2400);
        CHECK(std::abs(a.sampler.position(0) - (moved + .1f)) < .01f);
    }
}
TEST_CASE("Frames a move of End gives up are read on any engine only while it crosses over, forward or reversed",
          "[engine]") {
    // The cell crosses a moved End over in Fade, and an engine fades a read the move excluded over
    // kSampleCrossSeconds: after both, and the call they began in, the frames given up are spoiled. Long grains and
    // taps reach End from well behind the head; Classic's tape crosses over in Fade.
    constexpr double rate = 48000;
    constexpr int block = 64, gap = 960;
    for (const auto engine :
         {kd::PadEngine::classic, kd::PadEngine::granular, kd::PadEngine::additive, kd::PadEngine::spectral})
        for (const double fade : {0.0, 5.0})
            for (const bool reverse : {false, true})
                for (const auto mode : {kd::PadMode::gate, kd::PadMode::loop})
                    for (const float tune : {0.f, 19.f}) {
                        CAPTURE(static_cast<int>(engine), fade, reverse, static_cast<int>(mode), tune);
                        const int after =
                            static_cast<int>(std::ceil((fade / 1000 + hba::dsp::kSampleCrossSeconds) * rate)) + block;
                        const auto tone = sine(48000, 110, rate, .5f);
                        Rig a;
                        a.sounds[0] = {tone, {}, rate};
                        a.engine(0, engine);
                        a.mode(0, mode);
                        a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
                        a.pad(0, F::fade) = static_cast<float>(fade);
                        a.pad(0, F::start) = .1f;
                        a.pad(0, F::loop) = .2f;
                        a.pad(0, F::tune) = tune;
                        a.pad(0, F::speed) = .25f;
                        a.pad(0, F::size) = 200;
                        a.pad(0, F::taps) = 3;
                        a.pad(0, F::spacing) = .2f;
                        a.pad(0, F::end) = .5f;
                        kd::KitAudio view{};
                        a.load({}, &view);
                        auto& clip = const_cast<kd::detail::PreparedClip&>(*view[0].source);
                        const auto n = clip.planes.size();
                        const bool looping = mode == kd::PadMode::loop;
                        // The first frame past End, in the order the pad plays.
                        const auto past = [&](float end) {
                            const auto r = kd::playedRegion(.1, .2, end, looping, kd::minRegionLength(double(n)));
                            return static_cast<std::size_t>(std::ceil(r.end * static_cast<double>(n)));
                        };
                        struct GivenUp {
                            std::size_t from = 0, to = 0;
                            int at = 0;
                        };
                        std::vector<GivenUp> given;
                        a.sampler.noteOn(0, 1);
                        float end = .5f;
                        bool finite = true;
                        for (int at = 0; at < 30000; at += block) {
                            for (auto& g : given)
                                if (g.to > g.from && at - g.at >= after) {
                                    for (std::size_t i = g.from; i < g.to; ++i)
                                        clip.planes.left[i] = clip.planes.right[i] =
                                            std::numeric_limits<float>::quiet_NaN();
                                    g.to = g.from;
                                }
                            // End steps in toward the head, where the reads are, until it is just ahead of it in
                            // the order the pad plays (position is on the file as it lies).
                            const float head = reverse ? 1 - a.sampler.position(0) : a.sampler.position(0);
                            if (const float to = std::max(head + .01f, end - .01f);
                                at > 0 && at % gap == 0 && to < end) {
                                const auto was = past(end);
                                end = to;
                                a.pad(0, F::end) = end;
                                const auto now = past(end);
                                given.push_back(reverse ? GivenUp{n - was, n - now, at} : GivenUp{now, was, at});
                            }
                            a.begin();
                            a.play(block);
                            for (int i = 0; i < block; ++i)
                                finite = finite && std::isfinite(a.l[static_cast<std::size_t>(i)]) &&
                                         std::isfinite(a.r[static_cast<std::size_t>(i)]);
                        }
                        CHECK(finite);
                        CHECK(given.size() > 10);
                    }
}

TEST_CASE("Nothing past End sounds on any engine, forward or reversed, at any pitch and speed", "[engine]") {
    for (const auto engine :
         {kd::PadEngine::classic, kd::PadEngine::granular, kd::PadEngine::additive, kd::PadEngine::spectral})
        for (const bool reverse : {false, true})
            for (const auto mode : {kd::PadMode::oneShot, kd::PadMode::gate, kd::PadMode::loop})
                for (const float tune : {0.f, 3.3f, 19.f, 36.f})
                    for (const float speed : {.5f, 1.f, 1.7f}) {
                        CAPTURE(static_cast<int>(engine), reverse, static_cast<int>(mode), tune, speed);
                        // Silence up to End in the order it plays, a loud level past it.
                        std::vector<float> file(24000, 0);
                        for (std::size_t n = 0; n < file.size(); ++n)
                            if ((n >= 12000) != reverse)
                                file[n] = .8f;
                        Rig a;
                        a.sounds[0] = {file, {}, 48000};
                        a.engine(0, engine);
                        a.mode(0, mode);
                        a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
                        a.pad(0, F::end) = .5f;
                        a.pad(0, F::loop) = .2f;
                        // The pad's Tune and the kit's together reach further than either.
                        a.pad(0, F::tune) = std::min(tune, kd::kTuneSemitones);
                        a.params[kd::ParamId::tune] = tune - a.pad(0, F::tune);
                        a.pad(0, F::speed) = speed;
                        a.load();
                        a.sampler.noteOn(0, 1);
                        float most = 0;
                        for (int i = 0; i < 20; ++i) {
                            a.play(2400);
                            for (std::size_t n = 0; n < 2400; ++n)
                                most = std::max({most, std::abs(a.l[n]), std::abs(a.r[n])});
                        }
                        CHECK(most < 1e-5f);
                    }
}

namespace {
// The period of a steady tone in samples, within half a sample of `about`: where its Hann-windowed spectrum peaks,
// found by golden section to about 1e-7 of a sample. The window keeps the tone's mirror image, and a span of no whole
// number of periods, from pulling the peak.
double periodNear(const std::vector<float>& x, double about) {
    const auto n = x.size();
    const auto power = [&](double period) {
        const double w = 2 * std::numbers::pi / period;
        double re = 0, im = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const double hann = .5 - .5 * std::cos(2 * std::numbers::pi * double(i) / double(n - 1));
            re += hann * x[i] * std::cos(w * double(i));
            im += hann * x[i] * std::sin(w * double(i));
        }
        return re * re + im * im;
    };
    const double golden = (std::sqrt(5.) - 1) / 2;
    double a = about - .5, b = about + .5;
    double c = b - golden * (b - a), d = a + golden * (b - a), pc = power(c), pd = power(d);
    while (b - a > 1e-7) {
        if (pc > pd) {
            b = d;
            d = c;
            pd = pc;
            c = b - golden * (b - a);
            pc = power(c);
        } else {
            a = c;
            c = d;
            pc = pd;
            d = a + golden * (b - a);
            pd = power(d);
        }
    }
    return (a + b) / 2;
}
} // namespace
TEST_CASE("A loop plays at its own period on every engine, forward or reversed, its bounds between frames",
          "[engine]") {
    constexpr double rate = 48000;
    constexpr auto n = static_cast<std::size_t>(rate);
    // About 101 frames, End most of a frame past a whole one: a period a frame short would read 0.8% sharp.
    const float loop = .5f, end = static_cast<float>(.5 + 100.8 / rate);
    const auto region = kd::playedRegion(loop, loop, end, true, kd::minRegionLength(double(n)));
    const double length = (region.end - region.loop) * double(n);
    REQUIRE(length > 100);
    REQUIRE(length < 102);
    // One cycle of the tone is the loop, so a loop of the right length is seamless.
    const auto tone = sine(n, rate / length, rate, .5f);
    for (const auto engine :
         {kd::PadEngine::classic, kd::PadEngine::granular, kd::PadEngine::additive, kd::PadEngine::spectral})
        for (const float tune : {0.f, 5.f}) {
            const double expected = length / std::exp2(tune / 12);
            // Additive plays the partial its analysis measured, true to about 1e-5 of the tone's frequency; the others
            // read the file itself.
            const double within = engine == kd::PadEngine::additive ? 2e-3 : 1e-5;
            std::array<double, 2> period{};
            for (const bool reverse : {false, true}) {
                CAPTURE(static_cast<int>(engine), tune, reverse);
                Rig a(rate);
                a.sounds[0] = {tone, {}, rate};
                a.engine(0, engine);
                a.mode(0, kd::PadMode::loop);
                a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
                a.pad(0, F::start) = loop;
                a.pad(0, F::loop) = loop;
                a.pad(0, F::end) = end;
                a.pad(0, F::tune) = tune;
                a.load();
                a.sampler.noteOn(0, 1);
                std::vector<float> out;
                for (int block = 0; block < 12; ++block) {
                    a.play(4000);
                    if (block >= 4)
                        out.insert(out.end(), a.l.begin(), a.l.begin() + 4000);
                }
                period[reverse ? 1 : 0] = periodNear(out, expected);
                CAPTURE(static_cast<int>(engine), tune, reverse, period[reverse ? 1 : 0]);
                CHECK(std::abs(period[reverse ? 1 : 0] - expected) < within);
            }
            CAPTURE(static_cast<int>(engine), tune, period[0], period[1]);
            CHECK(std::abs(period[1] - period[0]) < within);
        }
}

TEST_CASE("Classic's loop seam between frames adds nothing to its read of a seamless tone, forward or reversed",
          "[engine][truth]") {
    constexpr double rate = 48000;
    constexpr auto n = static_cast<std::size_t>(rate);
    // How far any sample lies from the tone at `hz` that fits `x` best, re its level, in dB.
    const auto residual = [](const std::vector<double>& x, double hz) {
        const double w = 2 * std::numbers::pi * hz / rate;
        double ss = 0, cc = 0, sc = 0, ys = 0, yc = 0;
        for (std::size_t i = 0; i < x.size(); ++i) {
            const double si = std::sin(w * double(i)), co = std::cos(w * double(i));
            ss += si * si;
            cc += co * co;
            sc += si * co;
            ys += x[i] * si;
            yc += x[i] * co;
        }
        const double det = ss * cc - sc * sc, a = (ys * cc - yc * sc) / det, b = (yc * ss - ys * sc) / det;
        double worst = 0;
        for (std::size_t i = 0; i < x.size(); ++i)
            worst = std::max(worst, std::abs(x[i] - a * std::sin(w * double(i)) - b * std::cos(w * double(i))));
        return 20 * std::log10(worst / std::hypot(a, b) + 1e-30);
    };
    // A pad's left output from a fifth of a second in, for 16000 samples.
    const auto played = [](Rig& a) {
        a.load();
        a.sampler.noteOn(0, 1);
        a.play(4000);
        std::vector<double> out;
        for (int block = 0; block < 4; ++block) {
            a.play(4000);
            out.insert(out.end(), a.l.begin(), a.l.begin() + 4000);
        }
        return out;
    };
    // The shortest loop and a longer one, each ending between frames, with tones of whole cycles round them.
    for (const double frames : {kd::kMinRegionFrames + .63, 1000.63}) {
        const float loop = .4f, end = static_cast<float>(.4 + frames / rate);
        const auto region = kd::playedRegion(loop, loop, end, true, kd::minRegionLength(double(n)));
        const double length = (region.end - region.loop) * double(n);
        REQUIRE(std::abs(length - std::round(length)) > .1);
        for (const double near : {600.0, 8000.0})
            for (const float tune : {0.f, 7.f}) {
                const double hz = std::round(near * length / rate) * rate / length, step = std::exp2(tune / 12);
                const auto tone = sine(n, hz, rate, .5f);
                CAPTURE(length, hz, tune);
                // Classic's own read of the tone, with no seam: a one shot through the middle of the file.
                Rig plain(rate);
                plain.sounds[0] = {tone, {}, rate};
                plain.pad(0, F::start) = .1f;
                plain.pad(0, F::end) = .9f;
                plain.pad(0, F::tune) = tune;
                const double own = residual(played(plain), hz * step);
                for (const float fade : {0.f, 1.f, 20.f})
                    for (const bool reverse : {false, true}) {
                        Rig a(rate);
                        a.sounds[0] = {tone, {}, rate};
                        a.mode(0, kd::PadMode::loop);
                        a.pad(0, F::reverse) = reverse ? 1.f : 0.f;
                        a.pad(0, F::start) = loop;
                        a.pad(0, F::loop) = loop;
                        a.pad(0, F::end) = end;
                        a.pad(0, F::fade) = fade;
                        a.pad(0, F::tune) = tune;
                        const double db = residual(played(a), hz * step);
                        CAPTURE(fade, reverse, db, own);
                        // A seam leaves no more than Classic's own read does, or than the seam kernel's error (under
                        // -103 dB, SampleReader::kSeamHalfTaps) where that read is exact.
                        CHECK(db < std::max(own + 1, -110.0));
                    }
            }
    }
}

namespace {
// Interleaved stereo from a hit just struck, in blocks of 128, to where the kit falls silent.
std::vector<float> untilSilent(Rig& a, std::size_t limit = 96000) {
    std::vector<float> out;
    for (std::size_t at = 0; at < limit; at += 128) {
        a.play(128);
        for (std::size_t n = 0; n < 128; ++n) {
            out.push_back(a.l[n]);
            out.push_back(a.r[n]);
        }
        if (!a.sampler.report().sounding)
            break;
    }
    return out;
}
std::vector<float> run(Rig& a, std::size_t frames) {
    std::vector<float> out;
    for (std::size_t at = 0; at < frames; at += 128) {
        a.play(128);
        for (std::size_t n = 0; n < 128; ++n) {
            out.push_back(a.l[n]);
            out.push_back(a.r[n]);
        }
    }
    return out;
}
float sourceNow(const Rig& a, kd::ModSource s) { return a.sampler.report().source[static_cast<std::size_t>(s)]; }
} // namespace

TEST_CASE(
    "Each hit of a pad draws its own grains with Jitter up, and the same hit with Jitter, Spread and Fill at zero",
    "[modulation][engine]") {
    for (const bool drawn : {true, false}) {
        CAPTURE(drawn);
        Rig a;
        const auto tone = sine(9600, 220, 48000, .4f);
        a.sounds[0] = {tone, {}, 48000};
        a.engine(0, kd::PadEngine::granular);
        a.pad(0, F::jitter) = drawn ? .5f : 0.f;
        a.pad(0, F::spread) = drawn ? .5f : 0.f;
        a.pad(0, F::fill) = 0;
        a.load();
        a.sampler.noteOn(0, 1);
        const auto first = untilSilent(a);
        a.sampler.noteOn(0, 1);
        const auto second = untilSilent(a);
        REQUIRE(first.size() > 2 * 9000);
        if (drawn)
            CHECK(first != second);
        else
            CHECK(first == second);
    }
}

TEST_CASE("A pad's print is its first hit, and is its first hit again once the sampler restarts",
          "[modulation][engine]") {
    Rig a;
    const auto tone = sine(9600, 220, 48000, .4f);
    a.sounds[0] = {tone, {}, 48000};
    a.engine(0, kd::PadEngine::granular);
    a.pad(0, F::jitter) = .5f;
    a.pad(0, F::spread) = .5f;
    kd::KitAudio view;
    a.load({}, &view);
    auto print = kd::renderPad(view[0], a.params, 0);
    REQUIRE(print.size() > 2 * 9000);
    const auto hit = [&] {
        a.sampler.noteOn(0, 1);
        auto out = untilSilent(a);
        out.resize(std::max(out.size(), print.size()), 0.f);
        return out;
    };
    print.resize(hit().size(), 0.f);
    const auto first = print;
    CHECK(hit() != first);
    a.sampler.suspend();
    a.begin();
    auto again = hit();
    again.resize(first.size());
    CHECK(again == first);
}

TEST_CASE("Without a deadline a pad at Density 10 with eight taps lays every grain at 192 kHz, and so does its print, "
          "where a live block thins its quietest taps",
          "[engine]") {
    constexpr double rate = 192000;
    std::array<std::vector<float>, 2> noise;
    std::mt19937 seed(5);
    std::uniform_real_distribution<float> any(-.3f, .3f);
    for (auto& side : noise) {
        side.resize(static_cast<std::size_t>(rate));
        for (auto& v : side)
            v = any(seed);
    }
    const auto costly = [&](Rig& a) {
        a.sounds[0] = {noise[0], noise[1], rate};
        a.engine(0, kd::PadEngine::granular);
        a.pad(0, F::speed) = .67f;
        a.pad(0, F::tune) = kd::kTuneSemitones;
        a.pad(0, F::start) = .4f;
        a.pad(0, F::end) = .5f;
        a.pad(0, rowField(SampleField::density)) = hba::core::sampleRange(SampleField::density).max;
        a.pad(0, rowField(SampleField::taps)) = hba::core::sampleRange(SampleField::taps).max;
        a.pad(0, rowField(SampleField::size)) = hba::core::sampleRange(SampleField::size).min;
        a.params[ParamId::tune] = 36 - kd::kTuneSemitones;
    };
    // The hit to silence in blocks of 128, and the least share any tap laid while it played Granular.
    struct Hit {
        std::vector<float> audio;
        float least = 1;
        int reported = 0;
    };
    const auto strike = [](Rig& a) {
        Hit out;
        a.sampler.noteOn(0, 1);
        for (std::size_t at = 0; at < static_cast<std::size_t>(rate); at += 128) {
            a.play(128);
            for (std::size_t n = 0; n < 128; ++n) {
                out.audio.push_back(a.l[n]);
                out.audio.push_back(a.r[n]);
            }
            const auto& report = a.sampler.report();
            // Each tap's first grain is laid in the hit's first block.
            if (at > 0 && report.grainCount[0] > 0) {
                ++out.reported;
                for (const float share : report.tapShare[0])
                    out.least = std::min(out.least, share);
            }
            if (!report.sounding)
                break;
        }
        return out;
    };
    Rig live(rate);
    costly(live);
    live.load();
    const auto thinned = strike(live);
    REQUIRE(thinned.reported > 10);
    CHECK(thinned.least < 1);

    Rig bounce(rate);
    costly(bounce);
    bounce.sampler.setDeadline(false);
    kd::KitAudio view;
    bounce.load({}, &view);
    const auto whole = strike(bounce);
    REQUIRE(whole.reported > 10);
    CHECK(whole.least == 1);

    // A print is a hit with no deadline, sample for sample: every grain laid, which the live hit is not.
    auto print = kd::renderPad(view[0], bounce.params, 0);
    REQUIRE(print.size() > 1000);
    auto heard = whole.audio, sparser = thinned.audio;
    heard.resize(print.size(), 0.f);
    sparser.resize(print.size(), 0.f);
    CHECK(print == heard);
    CHECK(print != sparser);
}

TEST_CASE("Random draws anew at each hit and starts its sequence again wherever the sampler restarts", "[modulation]") {
    Rig a;
    for (auto& p : a.beat.patterns)
        p = {};
    kd::KitAudio view;
    a.load({}, &view);
    const auto hit = [&](kd::HostClock host = {}) {
        a.sampler.begin(a.params, false, host);
        a.sampler.noteOn(0, 1);
        a.play(64);
        const float drawn = sourceNow(a, kd::ModSource::rnd);
        for (int k = 0; k < 4; ++k) {
            a.sampler.begin(a.params, false, host);
            a.play(512);
        }
        return drawn;
    };
    const float first = hit(), second = hit();
    CHECK(first != second);
    CHECK(std::abs(first) <= 1);
    CHECK(hit() != first);
    INFO("A suspended sampler");
    a.sampler.suspend();
    CHECK(hit() == first);
    INFO("An adopted bank, as the offline sampler takes one");
    REQUIRE(a.sampler.adopt(view, {}));
    CHECK(hit() == first);
    INFO("The host's transport starting, and not while it plays");
    (void)hit();
    CHECK(hit({120, 0, true}) == first);
    CHECK(hit({120, 4, true}) == second);
    INFO("The beat starting");
    a.sampler.beat(true);
    CHECK(hit() == first);
    a.sampler.beat(false);
}

TEST_CASE("Through the engine an empty response map plays the value its route moves to, and an inactive route none",
          "[modulation][engine]") {
    using kd::Matrix, kd::ModSource;
    const auto low = sine(9600, 220, 48000, .4f), high = sine(9600, 330, 48000, .4f);
    const auto render = [&](const kd::ModRoutes& routes, const std::function<void(Rig&)>& edit) {
        Rig a;
        a.sounds[0] = {low, {}, 48000};
        a.sounds[1] = {high, {}, 48000};
        a.engine(1, kd::PadEngine::granular);
        a.mode(1, kd::PadMode::loop);
        a.pad(1, F::loop) = .2f;
        a.params[ParamId::macro1] = .6f;
        a.params[ParamId::macro2] = .3f;
        edit(a);
        a.sampler.setRoutes(routes);
        a.load();
        a.sampler.noteOn(0, .8f);
        a.sampler.noteOn(1, .6f);
        return run(a, 12800);
    };
    const auto none = [](Rig&) {};
    kd::ModRoutes routed{}, inactive{};
    routed[0] = Matrix::route(ModSource::macro1, ParamId::pad1Tune, .37f, hba::dsp::MapCurve{});
    routed[1] = Matrix::route(ModSource::macro2, ParamId::pad2End, -.21f);
    inactive[0] = Matrix::route(ModSource::macro1, ParamId::pad1Tune, 0.f);
    inactive[1] = Matrix::route(ModSource::off, ParamId::pad2End, .5f);
    const auto plain = render({}, none);
    CHECK(render(inactive, none) == plain);
    const auto moved = render(routed, none);
    CHECK(moved != plain);
    const auto set = render({}, [&](Rig& a) {
        kd::ModSourceValues values{};
        values[static_cast<std::size_t>(ModSource::macro1)] = static_cast<double>(a.params[ParamId::macro1]);
        values[static_cast<std::size_t>(ModSource::macro2)] = static_cast<double>(a.params[ParamId::macro2]);
        const auto sums = Matrix::sums(routed, values);
        const auto from = a.params;
        for (const auto id : {ParamId::pad1Tune, ParamId::pad2End})
            a.params[id] = static_cast<float>(Matrix::moved(from, sums, id));
    });
    CHECK(moved == set);
}

TEST_CASE("Velocity, Random and Envelope are each pad's own; the kit's destinations follow the pad hit last",
          "[modulation]") {
    using kd::Matrix, kd::ModSource;
    const auto setUp = [](Rig& a) {
        a.source(48000, .5f);
        for (std::size_t i : {0u, 1u})
            a.mode(i, kd::PadMode::loop);
        a.pad(0, F::pan) = -1;
        a.pad(1, F::pan) = 1;
        a.pad(1, F::attack) = 50;
    };
    const auto velocityAt = [](const kd::Params& set, const kd::ModRoutes& routes, double velocity, ParamId id) {
        kd::ModSourceValues values{};
        values[static_cast<std::size_t>(ModSource::vel)] = velocity;
        return static_cast<float>(Matrix::moved(set, Matrix::sums(routes, values), id));
    };
    SECTION("A pad's own destination reads its own velocity after another pad is hit") {
        kd::ModRoutes routes{};
        routes[0] = Matrix::route(ModSource::vel, ParamId::pad1Level, .5f);
        const auto play = [&](bool routed) {
            Rig a;
            setUp(a);
            if (routed)
                a.sampler.setRoutes(routes);
            else
                a.pad(0, F::level) = velocityAt(a.params, routes, .25, ParamId::pad1Level);
            a.load();
            a.sampler.noteOn(0, .25f);
            auto out = run(a, 2048);
            CHECK(sourceNow(a, ModSource::vel) == .25f);
            CHECK(sourceNow(a, ModSource::env) > .9f);
            a.sampler.noteOn(1, 1);
            a.play(128);
            CHECK(sourceNow(a, ModSource::vel) == 1.f);
            INFO("The kit's view is the pad hit last: its envelope has only begun to rise");
            CHECK(sourceNow(a, ModSource::env) < .2f);
            for (auto&& x : run(a, 4096))
                out.push_back(x);
            return out;
        };
        CHECK(play(true) == play(false));
    }
    SECTION("A kit destination plays the view of the pad hit last") {
        kd::ModRoutes routes{};
        routes[0] = Matrix::route(ModSource::vel, ParamId::bodyLevel, .5f);
        const auto shown = [&](double velocity) {
            Rig a;
            setUp(a);
            a.params[ParamId::bodyLevel] = velocityAt(a.params, routes, velocity, ParamId::bodyLevel);
            a.load();
            a.play(64);
            return a.sampler.report().played[static_cast<std::size_t>(ParamId::bodyLevel)];
        };
        Rig a;
        setUp(a);
        a.sampler.setRoutes(routes);
        a.load();
        const auto body = [&] { return a.sampler.report().played[static_cast<std::size_t>(ParamId::bodyLevel)]; };
        a.sampler.noteOn(0, .25f);
        a.play(256);
        CHECK(body() == shown(.25));
        CHECK(a.sampler.report().lastPad == 0);
        a.sampler.noteOn(1, 1);
        a.play(256);
        CHECK(body() == shown(1));
        CHECK(a.sampler.report().lastPad == 1);
        CHECK(body() != shown(.25));
    }
}

TEST_CASE("A Free Motion rate change follows the kit across overlapping pad hits", "[modulation][motion]") {
    Rig a;
    for (std::size_t i : {0u, 1u})
        a.mode(i, kd::PadMode::loop);
    a.params[kd::modParam(0, kd::ModField::on)] = 1;
    a.params[kd::modParam(0, kd::ModField::mode)] = static_cast<float>(kd::ModMode::freeRun);
    a.params[kd::modParam(0, kd::ModField::hz)] = 1;
    kd::ModRoutes routes{};
    routes[0] = kd::Matrix::route(kd::ModSource::mod1, ParamId::pad1Tune, .5f);
    a.sampler.setRoutes(routes);
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(4096);
    a.sampler.noteOn(1, 1);
    a.play(4096);
    a.params[kd::modParam(0, kd::ModField::hz)] = 2;
    a.begin();
    constexpr double change = 8192 / 48000.0;
    for (std::size_t i : {1u, 0u}) {
        a.sampler.noteOn(i, 1);
        a.play(1024);
        const auto& t = a.sampler.report();
        CHECK(std::abs(t.modPhase[0] - (change + 2 * (t.modClock[0] - change))) < 1e-6);
    }
}

TEST_CASE("A Motion modulator that restarts on hits restarts on each hit of its own pad", "[modulation]") {
    Rig a;
    a.source(48000, .5f);
    for (std::size_t i : {0u, 1u})
        a.mode(i, kd::PadMode::loop);
    a.params[kd::modParam(0, kd::ModField::on)] = 1;
    a.params[kd::modParam(0, kd::ModField::mode)] = static_cast<float>(kd::ModMode::oneShot);
    kd::ModRoutes routes{};
    routes[0] = kd::Matrix::route(kd::ModSource::mod1, ParamId::pad1Tune, .5f);
    a.sampler.setRoutes(routes);
    a.load();
    // The kit's tempo is 96: a quarter note is 30000 frames. The report reads the clock at the block's last tick.
    const auto quarters = [](double frames) { return frames / 30000.; };
    const double tick = quarters(32);
    const auto clock = [&] { return a.sampler.report().modClock[0]; };
    a.sampler.noteOn(0, 1);
    for (int k = 0; k < 8; ++k)
        a.play(1024);
    CHECK(clock() <= quarters(8192));
    CHECK(clock() >= quarters(8192) - tick - 1e-9);
    const auto phase = a.sampler.report().modPhase[0];
    CHECK(phase > 0);
    a.sampler.noteOn(0, 1);
    a.play(960);
    CHECK(clock() <= quarters(960));
    CHECK(clock() >= quarters(960) - tick - 1e-9);
    CHECK(a.sampler.report().modPhase[0] < phase);
    a.play(1024);
    INFO("Another pad's hit starts its own");
    a.sampler.noteOn(1, 1);
    a.play(960);
    CHECK(a.sampler.report().lastPad == 1);
    CHECK(clock() <= quarters(960));
}

TEST_CASE("A pad cleared while it sounds fades to silence within the retrigger fade and reports nothing", "[engine]") {
    for (const auto engine : {kd::PadEngine::classic, kd::PadEngine::granular, kd::PadEngine::spectral}) {
        CAPTURE(static_cast<int>(engine));
        Rig a;
        a.source(48000, .5f);
        a.mode(2, kd::PadMode::loop);
        a.engine(2, engine);
        a.load();
        a.sampler.noteOn(2, 1);
        a.play(512);
        REQUIRE(a.sampler.report().padPosition[2] >= 0);
        REQUIRE(a.sampler.report().padLevel[2] > 0);
        const float before = a.l[511];
        // Clear, or a Paste or Swap that leaves the pad empty: the kit is published without its sound.
        a.sounds[2] = {};
        a.load();
        a.play(48);
        std::vector<float> fade{before};
        fade.insert(fade.end(), a.l.begin(), a.l.begin() + 48);
        INFO("It falls over the millisecond a retrigger fades in, never in one step");
        CHECK(largestStep(fade) < .02f);
        CHECK(a.sampler.report().padPosition[2] == -1);
        a.play(512);
        CHECK(std::ranges::all_of(a.l, [](float v) { return v == 0; }));
        CHECK(std::ranges::all_of(a.r, [](float v) { return v == 0; }));
        const auto& report = a.sampler.report();
        CHECK(report.padPosition[2] == -1);
        CHECK(report.padLevel[2] == 0);
        CHECK_FALSE(report.sounding);
        INFO("A hit on the empty pad plays nothing");
        a.sampler.noteOn(2, 1);
        a.play(512);
        CHECK(std::ranges::all_of(a.l, [](float v) { return v == 0; }));
        CHECK(a.sampler.report().padPosition[2] == -1);
    }
}

TEST_CASE("Output reads -inf dB exactly where it plays silence", "[engine]") {
    kd::Params p;
    const auto& s = kd::spec(kd::ParamId::level);
    for (int tenth = static_cast<int>(s.min * 10); tenth <= static_cast<int>(s.max * 10); ++tenth) {
        p[kd::ParamId::level] = static_cast<float>(tenth) * .1f;
        const auto text = kd::formatValue(s, p[kd::ParamId::level]);
        CAPTURE(text);
        CHECK((kd::outputGain(p) == 0) == (text == kd::kSilentText));
    }
}

TEST_CASE("A print asked to stop ends within a block or a model frame and returns nothing", "[engine]") {
    Rig a;
    std::vector<float> tone(48000);
    for (std::size_t n = 0; n < tone.size(); ++n)
        tone[n] = .5f * static_cast<float>(std::sin(2 * std::numbers::pi * 220 * static_cast<double>(n) / 48000.));
    a.sounds[0] = {tone, {}, 48000};
    // A stopped tape sounds to the print's ten-minute limit.
    a.pad(0, F::speed) = 0;
    kd::KitAudio view;
    a.load({}, &view, false);
    int asked = 0;
    CHECK(kd::renderPad(view[0], a.params, 0, {}, [&] { return ++asked > 3; }).empty());
    CHECK(asked == 4);

    // Additive's model is made inside the render: it stops at a frame, and the render at its first block.
    a.engine(0, kd::PadEngine::additive);
    a.pad(0, F::speed) = 1;
    asked = 0;
    CHECK(kd::renderPad(view[0], a.params, 0, {}, [&] { return ++asked > 3; }).empty());
    CHECK(asked == 5);

    a.engine(0, kd::PadEngine::classic);
    REQUIRE_FALSE(kd::renderBeat(view, {}, a.params, a.beat, 120, 48000).empty());
    asked = 0;
    CHECK(kd::renderBeat(view, {}, a.params, a.beat, 120, 48000, {}, [&] { return ++asked > 3; }).empty());
    CHECK(asked == 4);
}

TEST_CASE("A pad plays the envelope the Envelope page draws, in each mode", "[engine][truth]") {
    // Times in milliseconds; `at` is when a Gate or Loop pad's key goes up, `file` the file's length.
    struct Case {
        const char* what;
        kd::PadMode mode;
        double attack, hold, decay, sustain, release, at, file;
    };
    const auto frames = [](double ms) { return ms * 48; };
    // The pad's own gain, its envelope full.
    float full = 0;
    {
        Rig a;
        a.source(48000, .5f);
        a.mode(0, kd::PadMode::gate);
        a.pad(0, F::attack) = 0;
        a.pad(0, F::hold) = 100;
        a.pad(0, F::fade) = 0;
        a.load();
        a.sampler.noteOn(0, 1);
        a.play(2048);
        full = a.l[1000];
        REQUIRE(full > .1f);
        REQUIRE(a.l[0] == full);
    }
    for (const auto& c : {
             Case{"Gate", kd::PadMode::gate, 10, 5, 20, .4, 30, 60, 1000},
             Case{"Gate let go while it decays", kd::PadMode::gate, 10, 5, 40, .3, 25, 30, 1000},
             Case{"Loop", kd::PadMode::loop, 4, 0, 30, .6, 50, 45, 20},
             Case{"One shot", kd::PadMode::oneShot, 10, 5, 20, .4, 30, 0, 120},
             Case{"One shot shorter than its release", kd::PadMode::oneShot, 4, 0, 20, .4, 60, 0, 40},
             Case{"One shot that ends while it rises", kd::PadMode::oneShot, 30, 0, 20, .4, 60, 0, 20},
         }) {
        CAPTURE(c.what);
        Rig a;
        a.source(static_cast<std::size_t>(frames(c.file)), .5f);
        a.mode(0, c.mode);
        a.pad(0, F::fade) = 0;
        a.pad(0, F::attack) = static_cast<float>(c.attack);
        a.pad(0, F::hold) = static_cast<float>(c.hold);
        a.pad(0, F::decay) = static_cast<float>(c.decay);
        a.pad(0, F::sustain) = static_cast<float>(c.sustain);
        a.pad(0, F::release) = static_cast<float>(c.release);
        a.load();
        const kd::envelope::Shape shape{frames(c.attack), frames(c.hold), frames(c.decay), c.sustain,
                                        frames(c.release)};
        const auto go = c.mode == kd::PadMode::oneShot ? kd::envelope::oneShot(shape, frames(c.file))
                                                       : kd::envelope::byKey(shape, frames(c.at));
        // A frame's step along the steepest stage: the engine lets go a frame after the law does.
        double shortest = frames(c.release);
        for (const double t : {shape.attack, shape.decay, go.over})
            if (t > 0)
                shortest = std::min(shortest, t);
        const double within = 2.5 / shortest;
        const auto total = static_cast<std::size_t>(go.at + go.over + frames(10));
        const auto up = c.mode == kd::PadMode::oneShot ? total : static_cast<std::size_t>(frames(c.at));
        a.sampler.noteOn(0, 1);
        double worst = 0;
        std::size_t n = 0;
        while (n < total) {
            if (n == up)
                a.sampler.noteOff(0);
            const auto block = std::min<std::size_t>({512, total - n, n < up ? up - n : total});
            a.play(static_cast<int>(block));
            for (std::size_t k = 0; k < block; ++k, ++n) {
                const double heard = a.l[k] / full, drawn = kd::envelope::level(shape, go, static_cast<double>(n));
                worst = std::max(worst, std::abs(heard - drawn));
            }
        }
        CHECK(worst < within);
    }
}

TEST_CASE("MPE colours only the owning pad, with audible slide and pressure on every sampler", "[mpe]") {
    for (const auto engine :
         {kd::PadEngine::classic, kd::PadEngine::granular, kd::PadEngine::spectral, kd::PadEngine::additive}) {
        CAPTURE(static_cast<int>(engine));
        const auto render = [&](float pressure, float slide, float bend) {
            Rig a;
            auto tone = sine(14400, 480, a.rate, .21f);
            for (std::size_t n = 0; n < tone.size(); ++n)
                tone[n] += .13f * std::sin(.18f * static_cast<float>(n));
            for (std::size_t i = 0; i < 2; ++i) {
                a.sounds[i] = {tone, {}, a.rate};
                a.mode(i, kd::PadMode::loop);
                a.engine(i, engine);
                a.pad(i, F::pan) = i ? 1 : -1;
            }
            a.load();
            a.sampler.noteOn(0, .8f, 2);
            a.sampler.noteOn(1, .8f, 3);
            a.play(2048);
            a.sampler.pressure(2, pressure);
            a.sampler.slide(2, slide);
            a.sampler.bend(2, bend);
            a.play(4096);
            a.play(4096);
            return std::pair{a.l, a.r};
        };
        const auto rest = render(0, 0, 0);
        const auto compare = [&](const auto& moved) {
            CHECK(moved.second == rest.second);
            double difference = 0;
            for (std::size_t i = 0; i < rest.first.size(); ++i)
                difference += std::abs(rest.first[i] - moved.first[i]);
            CHECK(difference > 1);
        };
        compare(render(1, 0, 0));
        compare(render(0, -1, 0));
        compare(render(0, 1, 0));
        compare(render(0, 0, 12));
    }
}

TEST_CASE("MPE lift shortens the gate after both pedals release and old controllers cannot steal the pad", "[mpe]") {
    Rig a;
    a.mode(0, kd::PadMode::loop);
    a.pad(0, F::release) = 60;
    a.load();
    a.sampler.noteOn(0, .8f, 2);
    a.play(512);
    a.sampler.noteOn(0, .8f, 3);
    a.sampler.noteOff(0, 2, 1);
    a.play(4096);
    REQUIRE(a.l[4000] > .01f);
    a.sampler.sustain(1, true);
    a.sampler.sustain(3, true);
    a.sampler.noteOff(0, 3, 1);
    a.sampler.sustain(1, false);
    a.play(4096);
    REQUIRE(a.l[4000] > .01f);
    a.sampler.sustain(3, false);
    a.play(2048);
    CHECK(a.l[2000] == 0.f);
    a.sampler.noteOn(0, .8f, 3);
    a.play(256);
    a.sampler.noteOff(0, 3, 0);
    a.play(2048);
    CHECK(a.l[1000] > 0.f);
}

TEST_CASE("The pattern and pad preview on the same pad stay dry under a MIDI finger", "[mpe]") {
    const auto render = [](bool other, bool finger) {
        Rig a;
        auto tone = sine(4096, 540, a.rate, .25f);
        a.sounds[0] = {tone, {}, a.rate};
        for (std::size_t i = 1; i < kd::kPads; ++i)
            a.sounds[i] = {};
        a.mode(0, kd::PadMode::loop);
        a.load();
        if (other) {
            a.sampler.preview(0, true, .45f);
            a.sampler.beat(true);
            a.begin();
        }
        if (finger) {
            a.sampler.noteOn(0, .8f, 2);
            a.sampler.bend(2, 7);
            a.sampler.slide(2, -1);
            a.sampler.pressure(2, 1);
        }
        a.play(1024);
        auto result = a.l;
        a.sampler.stopMidi();
        a.play(1024);
        std::copy_n(a.l.begin(), 1024, result.begin() + 1024);
        return result;
    };
    const auto backing = render(true, false), solo = render(false, true), mix = render(true, true);
    double error = 0;
    for (std::size_t i = 0; i < 2048; ++i)
        error = std::max(error, std::abs(static_cast<double>(backing[i]) + solo[i] - mix[i]));
    CHECK(error < 1e-6);
    CHECK(*std::max_element(backing.begin(), backing.end()) > .25f);
    CHECK(*std::max_element(solo.begin(), solo.end()) > .1f);
}
