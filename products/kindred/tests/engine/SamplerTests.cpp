// SPDX-License-Identifier: AGPL-3.0-or-later
#include <kd/hit_level.h>
#include <kd/sampler.h>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>
namespace {
struct Rig {
    kd::Sampler sampler;
    kd::Mix mix;
    std::vector<float> pcm = std::vector<float>(960, .5f);
    std::array<kd::Audition, kd::kPads> sounds{};
    std::array<float, 4096> l{}, r{};
    Rig() {
        sampler.prepare(48000);
        for (auto& s : sounds)
            s = {pcm, {}, 48000};
        for (auto& p : mix.pads) {
            p.attack = 0;
            p.release = 5;
        }
    }
    void load() {
        REQUIRE(sampler.publish(sampler.request(), sounds, mix));
        sampler.controls(mix);
        sampler.begin();
    }
    void play(int frames) {
        l.fill(0);
        r.fill(0);
        sampler.addTo(l.data(), r.data(), frames, 1);
    }
};
} // namespace
TEST_CASE("Kit sums independent stereo buses, honours velocity and chokes only the opposite hat") {
    Rig a;
    a.mix.pads[0].pan = -1;
    a.mix.pads[4].pan = 1;
    a.mix.pads[4].bus = 1;
    a.mix.bus[1] = .5f;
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
TEST_CASE("Kit loop spans seams, releases on note off and stays silent after release") {
    Rig a;
    a.mix.pads[1].mode = kd::Mode::loop;
    a.load();
    a.sampler.noteOn(1, 1);
    a.play(4096);
    for (int i = 100; i < 4096; ++i)
        REQUIRE(std::abs(a.l[static_cast<std::size_t>(i)] - .5f) < 1.e-5f);
    a.sampler.noteOff(1);
    a.play(512);
    CHECK(a.l[10] > .4f);
    CHECK(a.l[260] == 0);
}
TEST_CASE("Kit pitch renders at device rate and a one shot ignores key up") {
    Rig a;
    a.mix.pads[0].tune = 12;
    a.mix.pads[0].release = 1;
    a.load();
    a.sampler.noteOn(0, 1);
    a.sampler.noteOff(0);
    a.play(1024);
    CHECK(a.l[300] > .49f);
    CHECK(a.l[480] == 0);
}
TEST_CASE("Kit rejects stale or malformed banks and a reset cannot replay an old hit") {
    Rig a;
    auto old = a.sampler.request();
    a.load();
    CHECK_FALSE(a.sampler.publish(old, a.sounds, a.mix));
    a.sampler.noteOn(2, 1);
    a.sampler.reset();
    a.sampler.begin();
    a.sampler.noteOn(2, 1);
    a.play(512);
    CHECK(*std::max_element(a.l.begin(), a.l.end()) == 0);
    a.sounds[5].sourceRate = 0;
    CHECK_FALSE(a.sampler.publish(a.sampler.request(), a.sounds, a.mix));
}

TEST_CASE("An idle mix change cannot leak the next attack through a muted bus") {
    Rig a;
    a.load();
    a.play(256);
    a.mix.bus[0] = 0;
    a.sampler.controls(a.mix);
    a.sampler.begin();
    a.play(256);
    a.sampler.noteOn(0, 1);
    a.play(256);
    CHECK(*std::max_element(a.l.begin(), a.l.end()) == 0);
}
TEST_CASE("Holding a MIDI loop survives the preview tick, a mouse release and stopping the beat") {
    Rig a;
    a.mix.pads[5].mode = kd::Mode::loop;
    for (std::size_t i = 0; i < 5; ++i)
        a.sounds[i] = {};
    a.load();
    a.sampler.noteOn(5, 1);
    a.play(256);
    a.sampler.beat(true);
    a.sampler.begin();
    a.play(512);
    CHECK(a.l[511] == .5f);
    a.sampler.preview(5, false);
    a.sampler.beat(false);
    a.sampler.begin();
    a.play(512);
    CHECK(a.l[511] == .5f);
    a.sampler.noteOff(5);
    a.play(512);
    CHECK(a.l[511] == 0);
}
TEST_CASE("A tap within one audio block triggers and then releases a loop") {
    Rig a;
    a.mix.pads[0].mode = kd::Mode::loop;
    a.load();
    a.sampler.preview(0, true);
    a.sampler.preview(0, false);
    a.sampler.begin();
    a.play(64);
    CHECK(a.l[20] == .5f);
    a.sampler.begin();
    a.play(512);
    CHECK(a.l[511] == 0);
}
TEST_CASE("A bank change keeps a held, unchanged pad alive across repeated swaps but retires replaced sounds") {
    Rig a;
    a.mix.pads[0].mode = kd::Mode::loop;
    kd::SoundKeys keys{};
    keys[0][0] = 1;
    auto replace = [&] {
        REQUIRE(a.sampler.publish(a.sampler.request(), a.sounds, a.mix, keys));
        a.sampler.controls(a.mix, keys);
        a.sampler.begin();
    };
    replace();
    a.sampler.noteOn(0, 1);
    for (int i = 0; i < 10; ++i) {
        a.play(512);
        CHECK(a.l[511] == .5f);
        a.mix.pads[1].tune = static_cast<float>(i);
        replace();
    }
    keys[0][0] = 2;
    replace();
    a.play(512);
    CHECK(a.l[511] == 0);
}
TEST_CASE("An 8 kHz source can be pitched down an octave") {
    Rig a;
    a.sounds[1].sourceRate = 8000;
    a.mix.pads[1].tune = -12;
    a.load();
    a.sampler.noteOn(1, 1);
    a.play(4096);
    a.play(4096);
    CHECK(a.l[4000] > .49f);
}
TEST_CASE("Full length loop preserves its exact period across seams and multiple callbacks") {
    Rig a;
    std::fill(a.pcm.begin(), a.pcm.end(), 0.f);
    a.pcm[160] = 1;
    a.mix.pads[0].mode = kd::Mode::loop;
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(4096);
    CHECK(a.l[1120] == 1);
    CHECK(a.l[4000] == 1);
    a.play(4096);
    CHECK(a.l[864] == 1);
}

TEST_CASE("A fractional tuning shift preserves the wanted tone and rejects foldback at 48 kHz", "[engine][truth]") {
    Rig a;
    std::vector<float> low(9600), high(9600);
    const auto sample = [](std::size_t n, double hz) {
        return static_cast<float>(.7 * std::sin(2 * std::numbers::pi * hz * static_cast<double>(n) / 48000.));
    };
    for (std::size_t n = 0; n < low.size(); ++n) {
        low[n] = sample(n, 10500);
        high[n] = sample(n, 18700);
    }
    a.sounds[0] = {low, high, 48000};
    a.mix.pads[0].tune = 7.3f;
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(4096);
    const double shifted = 10500 * std::exp2(a.mix.pads[0].tune / 12.);
    float pass = 0, reject = 0;
    for (std::size_t n = 512; n < a.l.size(); ++n) {
        pass = std::max(pass, std::abs(a.l[n] - sample(n, shifted)));
        reject = std::max(reject, std::abs(a.r[n]));
    }
    CAPTURE(pass, reject);
    CHECK(pass < .0002f);
    CHECK(reject < .0002f);
}

TEST_CASE("Envelope follows attack, hold, decay and sustain, then releases from the current level") {
    Rig a;
    auto& p = a.mix.pads[2];
    p.mode = kd::Mode::gate;
    p.attack = 2;
    p.hold = 3;
    p.decay = 4;
    p.sustain = .25f;
    p.release = 2;
    a.load();
    a.sampler.noteOn(2, 1);
    a.play(512);
    CHECK(a.l[47] == .25f);
    CHECK(a.l[95] == .5f);
    CHECK(a.l[239] == .5f);
    CHECK(a.l[335] == .3125f);
    CHECK(a.l[511] == .125f);
    a.sampler.noteOff(2);
    a.play(128);
    CHECK(a.l[47] == .0625f);
    CHECK(a.l[95] == 0);
}
TEST_CASE("Pad progress follows pitched playback and stops at the real sample boundary") {
    Rig a;
    a.mix.pads[0].tune = 12;
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(240);
    CHECK(a.sampler.position(0) == .5f);
    CHECK(a.sampler.position(1) < 0);
    a.play(240);
    CHECK(a.sampler.position(0) < 0);
}

TEST_CASE("Trim and sustain-loop endpoints are exact and exclusive at the end") {
    Rig a;
    for (std::size_t i = 0; i < a.pcm.size(); ++i)
        a.pcm[i] = static_cast<float>(i) / 1000;
    auto& p = a.mix.pads[0];
    p.region = {.125, .875, .25, .5, 0};
    p.mode = kd::Mode::loop;
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(960);
    CHECK(a.l[0] == a.pcm[120]);
    CHECK(a.l[359] == a.pcm[479]);
    CHECK(a.l[360] == a.pcm[240]);
    CHECK(a.l[840] == a.pcm[240]);
    a.sampler.noteOff(0);
    a.play(256);
    CHECK(a.l[255] == 0);
    p.mode = kd::Mode::shot;
    p.release = 1;
    a.sampler.controls(a.mix);
    a.sampler.begin();
    a.sampler.noteOn(0, 1);
    a.play(960);
    CHECK(a.l[500] == a.pcm[620]);
    CHECK(a.l[720] == 0);
    p.region.loopIn = .65;
    CHECK_FALSE(kd::validMix(a.mix));
}
TEST_CASE("Multisegment curve holds and releases from the current level with bent and zero-duration segments") {
    Rig a;
    auto& p = a.mix.pads[1];
    p.mode = kd::Mode::loop;
    p.custom = true;
    auto& shape = p.shape;
    shape.count = 5;
    shape.sustain = 3;
    shape.points[0] = {2, 1, 1};
    shape.points[1] = {0, .4f, 0};
    shape.points[2] = {2, .6f, 0};
    shape.points[3] = {2, .2f, 0};
    shape.points[4] = {2, 0, 0};
    a.load();
    a.sampler.noteOn(1, 1);
    a.play(512);
    CHECK(a.l[47] < .15f);
    CHECK(a.l[95] == .5f);
    CHECK(std::abs(a.l[143] - .25f) < .00001f);
    CHECK(a.l[511] == .3f);
    a.sampler.noteOff(1);
    a.play(256);
    CHECK(a.l[95] == .1f);
    CHECK(a.l[191] == 0);
    a.sampler.noteOn(1, 1);
    a.play(32);
    float at = a.l[31];
    a.sampler.noteOff(1);
    a.play(256);
    CHECK(std::abs(a.l[0] - at) < .002f);
    CHECK(a.l[192] == 0);
    shape.sustain = shape.count;
    CHECK_FALSE(kd::validMix(a.mix));
}
TEST_CASE("Independent render moves pitch and duration separately, preserving stereo, onsets and exact timing") {
    for (float length : {.5f, 1.f, 1.5f, 2.f}) {
        Rig a;
        std::vector<float> l(24000), r(24000);
        for (std::size_t i = 0; i < l.size(); ++i) {
            l[i] = static_cast<float>(.4 * std::sin(2 * std::numbers::pi * 440 * static_cast<double>(i) / 48000));
            r[i] = l[i] * .5f;
        }
        l[0] = .9f;
        r[0] = .45f;
        auto& p = a.mix.pads[0];
        p.independent = true;
        p.duration = length;
        p.tune = length == 1.f ? 7.f : 0.f;
        a.sounds[0] = {l, r, 48000};
        a.load();
        a.sampler.noteOn(0, 1);
        const int frames = static_cast<int>(24000 * length);
        std::vector<float> out(static_cast<std::size_t>(frames + 1)), right(out.size());
        a.sampler.addTo(out.data(), right.data(), frames - 1, 1);
        CHECK(a.sampler.position(0) > .999f);
        a.sampler.addTo(out.data() + frames - 1, right.data() + frames - 1, 2, 1);
        CHECK(a.sampler.position(0) < 0);
        CHECK(out.back() == 0);
        if (p.tune == 0)
            CHECK(out[0] == l[0]);
        std::vector<double> crosses;
        float stereo = 0;
        for (int i = 3000; i < frames - 1500; ++i) {
            const auto n = static_cast<std::size_t>(i);
            if (out[n] < 0 && out[n + 1] >= 0)
                crosses.push_back(static_cast<double>(i) + out[n] / (out[n] - out[n + 1]));
            stereo = std::max(stereo, std::abs(out[n] * .5f - right[n]));
        }
        REQUIRE(crosses.size() > 40);
        double hz = 48000. * static_cast<double>(crosses.size() - 1) / (crosses.back() - crosses.front());
        double cents = 1200 * std::log2(hz / (440 * std::exp2(p.tune / 12.)));
        CAPTURE(length, hz, cents, stereo);
        CHECK(std::abs(cents) < 2.);
        CHECK(stereo < .0001f);
    }
}

TEST_CASE("Waveform reprint uses the same trimmed audio and shaped gain as a full velocity hit") {
    Rig a;
    kd::KitAudio aud;
    auto& p = a.mix.pads[0];
    p.attack = 2;
    p.decay = 4;
    p.sustain = .4f;
    p.region.start = .125;
    p.region.loopIn = .125;
    REQUIRE(a.sampler.publish(a.sampler.request(), a.sounds, a.mix, {}, &aud));
    const auto zoom = kd::printPad(aud[0], p, 120, 184, true, 960);
    CHECK(zoom.bins[0].samples[0] == .5f);
    CHECK(zoom.bins[0].samples[2] == .5f / 96);
    CHECK(zoom.bins[0].samples[3] == zoom.bins[0].samples[2]);
    a.sampler.controls(a.mix);
    a.sampler.begin();
    a.sampler.noteOn(0, 1);
    a.play(960);
    const auto print = kd::printPad(aud[0], p, 0, 960, false, 960);
    float error = 0;
    for (std::size_t i = 0; i < 960; ++i) {
        const auto& bin = print.bins[i * print.resolution / 960];
        REQUIRE(bin.dry == .5f);
        error = std::max(error, std::abs(bin.wet - (i >= 120 ? a.l[i - 120] : 0)));
    }
    CHECK(error == 0);
}

TEST_CASE("Separated hits keep their grid, short material stays audible, and unchanged audio is bit exact") {
    for (const float ratio : {.5f, 1.f, 1.5f, 2.f}) {
        Rig a;
        std::vector<float> data(48000);
        for (auto n : {0, 12000, 24000, 36000})
            data[static_cast<std::size_t>(n)] = .7f;
        a.sounds[0] = {data, {}, 48000};
        a.mix.pads[0].duration = ratio;
        a.mix.pads[0].independent = true;
        a.load();
        a.sampler.noteOn(0, 1);
        const auto frames = static_cast<std::size_t>(48000 * ratio);
        std::vector<float> out(frames), right(frames);
        a.sampler.addTo(out.data(), right.data(), static_cast<int>(frames), 1);
        float stray = 0;
        for (std::size_t n = 0; n < frames; ++n) {
            if (n % (frames / 4) == 0)
                REQUIRE(out[n] == .7f);
            else
                stray = std::max(stray, std::abs(out[n]));
        }
        CAPTURE(ratio, stray);
        CHECK(stray < .001f);
        if (ratio == 1)
            CHECK(out == data);
    }
}

TEST_CASE("Short shots preserve their attack when release exceeds the trim") {
    Rig a;
    auto& p = a.mix.pads[0];
    p.attack = 10;
    p.release = 60;
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(960);
    CHECK(a.l[479] == .5f);
    CHECK(a.l[719] == .25f);
    CHECK(a.l[959] == 0);
}
TEST_CASE("Seam smoothing leaves a whole-cycle tone intact when no pre-roll exists") {
    Rig a;
    for (std::size_t i = 0; i < a.pcm.size(); ++i)
        a.pcm[i] = static_cast<float>(.5 * std::sin(2 * std::numbers::pi * 100 * static_cast<double>(i) / 48000));
    a.mix.pads[0].mode = kd::Mode::loop;
    a.mix.pads[0].region.smoothMs = 20;
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(4096);
    float error = 0;
    for (std::size_t i = 0; i < a.l.size(); ++i)
        error = std::max(error, std::abs(a.l[i] - a.pcm[i % 960]));
    CHECK(error < .00001f);
}
TEST_CASE("Very short stereo stretches at 44.1 kHz preserve the initial hit and finite samples") {
    for (std::size_t n : {1u, 2u, 17u, 115u, 401u}) {
        Rig a;
        a.sampler.prepare(44100);
        std::vector<float> l(n), r(n);
        l[0] = .7f;
        r[0] = -.25f;
        a.sounds[0] = {l, r, 44100};
        a.mix.pads[0].independent = true;
        a.mix.pads[0].duration = 1.83f;
        a.load();
        a.sampler.noteOn(0, 1);
        a.play(1024);
        CHECK(a.l[0] == .7f);
        CHECK(a.r[0] == -.25f);
        CHECK(std::all_of(a.l.begin(), a.l.end(), [](float f) { return std::isfinite(f); }));
        CHECK(a.sampler.position(0) < 0);
    }
}
TEST_CASE("One shot conversion keeps long plateaus and trimmed decay timing") {
    kd::Pad p;
    p.sustain = .2f;
    auto shape = p.timedCurve(2880000, 48);
    REQUIRE(shape.valid());
    std::size_t total = 0;
    for (std::size_t i = 0; i < shape.count; ++i)
        total += kd::segmentFrames(shape.points[i], 48);
    CHECK(total == 2880000);
    shape = p.timedCurve(5280, 48);
    REQUIRE(shape.valid());
    CHECK(std::abs(shape.points[2].level - .6f) < .00001f);
    CHECK(shape.points[2].ms == 50);
    CHECK(shape.points[3].level == shape.points[2].level);
}
TEST_CASE("Splitting a curved segment preserves its samples") {
    for (float bend : {-1.f, -.4f, .25f, 1.f}) {
        kd::AmpShape original;
        original.count = 2;
        original.sustain = 1;
        original.points[0] = {100, 1, bend};
        original.points[1] = {100, 0, -bend};
        auto split = original;
        REQUIRE(split.split(1, .35f));
        REQUIRE(split.split(0, .67f));
        REQUIRE(split.valid());
        kd::AmpPlayer a, b;
        a.start(original, 48, true);
        b.start(split, 48, true);
        float worst = 0;
        for (int i = 0; i < 9600; ++i)
            worst = std::max(worst, std::abs(a.next() - b.next()));
        CHECK(worst < .000002f);
    }
}
TEST_CASE("Elapsed envelope time advances through loop wraps") {
    Rig a;
    a.mix.pads[0].mode = kd::Mode::loop;
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(2400);
    CHECK(a.sampler.position(0) == .5f);
    CHECK(a.sampler.envelopePosition(0) == 2.5f);
}
TEST_CASE("A pending replacement cannot trigger the old sound with new trim settings") {
    Rig a;
    kd::SoundKeys old{}, next{};
    old[0][0] = 1;
    SECTION("replaced") { next[0][0] = 2; }
    SECTION("removed") { next[0] = {}; }
    old[1][0] = next[1][0] = 3;
    REQUIRE(a.sampler.publish(a.sampler.request(), a.sounds, a.mix, old));
    a.sampler.controls(a.mix, next);
    a.sampler.begin();
    a.sampler.noteOn(0, 1);
    a.play(96);
    CHECK(a.l[0] == 0);
    a.sampler.noteOn(1, 1);
    a.play(96);
    CHECK(a.l[0] == .5f);
    if (next[0][0] == 0)
        return;
    REQUIRE(a.sampler.publish(a.sampler.request(), a.sounds, a.mix, next));
    a.sampler.begin();
    a.sampler.noteOn(0, 1);
    a.play(96);
    CHECK(a.l[0] == 1);
}
TEST_CASE("A six millisecond flam stays a single pair without a stretched echo") {
    for (const float ratio : {.5f, 1.5f, 2.f}) {
        Rig a;
        std::vector<float> data(7200);
        data[0] = .7f;
        data[288] = .56f;
        a.sounds[0] = {data, {}, 48000};
        a.mix.pads[0].duration = ratio;
        a.mix.pads[0].independent = true;
        a.load();
        a.sampler.noteOn(0, 1);
        a.play(4096);
        CHECK(a.l[0] == .7f);
        CHECK(a.l[288] == .56f);
        a.l[0] = a.l[288] = 0;
        float echo = 0;
        for (float v : a.l)
            echo = std::max(echo, std::abs(v));
        CAPTURE(ratio, echo);
        CHECK(echo < .001f);
    }
}

TEST_CASE("Stretch preserves sustained tone level through the attack transition") {
    for (const auto hz : {110., 440., 880.}) {
        for (const auto ratio : {.5f, 1.25f, 2.f}) {
            Rig a;
            std::vector<float> data(24000);
            for (std::size_t i = 0; i < data.size(); ++i)
                data[i] = static_cast<float>(.6 * std::sin(2 * std::numbers::pi * hz * static_cast<double>(i) / 48000));
            a.sounds[0] = {data, {}, 48000};
            auto& p = a.mix.pads[0];
            p.duration = ratio;
            p.independent = true;
            a.load();
            a.sampler.noteOn(0, 1);
            a.play(4096);
            double lowest = 1, highest = 0;
            for (std::size_t i = 0; i + 480 < a.l.size(); i += 48) {
                double energy = 0;
                for (auto j = i; j < i + 480; ++j)
                    energy += a.l[j] * a.l[j];
                const auto rms = std::sqrt(energy / 480);
                lowest = std::min(lowest, rms);
                highest = std::max(highest, rms);
            }
            CAPTURE(hz, ratio, lowest, highest);
            CHECK(lowest > .3);
            CHECK(highest < .53);
        }
    }
}

TEST_CASE("Live envelope changes follow the age of a held note and glide to the new level") {
    Rig a;
    auto& p = a.mix.pads[0];
    p.mode = kd::Mode::loop;
    p.attack = 4;
    p.decay = 2;
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(2430);
    p.sustain = .2f;
    a.sampler.controls(a.mix);
    a.sampler.begin();
    a.play(96);
    CHECK(a.l[0] > .48f);
    CHECK(std::abs(a.l[48] - .1f) < .00001f);
    float maxStep = 0;
    for (std::size_t n = 1; n < 96; ++n)
        maxStep = std::max(maxStep, std::abs(a.l[n] - a.l[n - 1]));
    CHECK(maxStep < .01f);
    CHECK(a.sampler.position(0) == 606.f / 960);
    p.custom = true;
    p.shape.count = 3;
    p.shape.sustain = 2;
    p.shape.points = {{{0, .9f, 0}, {1, .6f, .8f}, {10, 0, 0}}};
    a.sampler.controls(a.mix);
    a.sampler.begin();
    a.play(96);
    CHECK(a.l[95] == .3f);
    a.sampler.noteOff(0);
    a.play(96);
    p.shape.points[2].ms = 5;
    a.sampler.controls(a.mix);
    a.sampler.begin();
    a.play(145);
    CHECK(std::abs(a.l[95] - .06f) < .00001f);
    CHECK(a.l[144] == 0);
    CHECK(a.sampler.position(0) < 0);
}
TEST_CASE("Editing a sounding loop moves its boundaries without losing the key or leaving the trim") {
    Rig a;
    auto& p = a.mix.pads[0];
    p.mode = kd::Mode::loop;
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(720);
    p.region = {.1, .9, .2, .4, 0};
    a.sampler.controls(a.mix);
    a.sampler.begin();
    a.play(128);
    CHECK(a.sampler.position(0) >= .2f);
    CHECK(a.sampler.position(0) < .4f);
    CHECK(a.l[127] == .5f);
    a.sampler.noteOff(0);
    a.play(300);
    CHECK(a.sampler.position(0) < 0);
}
TEST_CASE("Editing a one-shot changes the current hit, with no new attack or revival") {
    Rig a;
    auto& p = a.mix.pads[0];
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(96);
    p.attack = 8;
    a.sampler.controls(a.mix);
    a.sampler.begin();
    a.play(96);
    CHECK(a.l[95] == .25f);
    p.region.end = p.region.loopOut = .125;
    a.sampler.controls(a.mix);
    a.sampler.begin();
    a.play(96);
    CHECK(a.l[95] == 0);
    p.region = {};
    a.sampler.controls(a.mix);
    a.sampler.begin();
    a.play(96);
    CHECK(a.l[95] == 0);
}

TEST_CASE("An idle drag sounds at once, repeats on the audio clock, then stops") {
    Rig a;
    a.load();
    a.sampler.beginEdit(0, kd::EditCue::hit);
    a.sampler.begin();
    a.play(128);
    CHECK(a.l[0] == .5f);
    for (int i = 0; i < 3; ++i)
        a.play(4096);
    a.play(2585);
    CHECK(a.l[2583] == 0);
    CHECK(a.l[2584] == .5f);
    a.sampler.endEdit();
    a.sampler.begin();
    for (int i = 0; i < 4; ++i)
        a.play(4096);
    CHECK(std::all_of(a.l.begin(), a.l.end(), [](float f) { return f == 0; }));
    a.sampler.beginEdit(0, kd::EditCue::hit);
    a.sampler.endEdit(); // fast flick before a single audio callback
    a.sampler.begin();
    a.play(512);
    CHECK(a.l[40] == .5f);
}
TEST_CASE("Auditioning a loop marker in one shot previews the seam without changing the mode") {
    Rig a;
    std::fill_n(a.pcm.begin(), 240, 0.f);
    auto& p = a.mix.pads[0];
    p.region = {0, 1, .25, .5, 0};
    a.load();
    a.sampler.beginEdit(0, kd::EditCue::seam);
    a.sampler.begin();
    a.play(2048);
    CHECK(a.l[200] == .5f);
    CHECK(a.l[2000] == .5f);
    CHECK(a.sampler.position(0) >= .25f);
    CHECK(a.sampler.position(0) < .5f);
    a.sampler.endEdit();
    a.sampler.begin();
    a.play(1024);
    CHECK(a.l[1023] == 0);
    a.sampler.noteOn(0, 1);
    a.play(1100);
    CHECK(a.l[0] == 0);
    CHECK(a.l[1099] == 0);
}
TEST_CASE("The edit voice yields to playing notes, the groove, cancel and panic") {
    Rig a;
    auto& p = a.mix.pads[0];
    p.mode = kd::Mode::loop;
    a.load();
    a.sampler.noteOn(0, .6f);
    a.sampler.beginEdit(0, kd::EditCue::hit);
    a.sampler.begin();
    a.play(64);
    CHECK(a.l[60] == .3f);
    a.sampler.cancelEdit();
    a.sampler.begin();
    a.play(64);
    CHECK(a.l[60] == .3f);
    a.sampler.noteOff(0);
    a.play(512);
    a.sampler.beat(true);
    a.sampler.beginEdit(2, kd::EditCue::hit);
    a.sampler.begin();
    a.play(128);
    CHECK(a.sampler.position(2) < 0);
    a.sampler.beat(false);
    a.sampler.beginEdit(0, kd::EditCue::seam);
    a.sampler.begin();
    a.play(200);
    CHECK(a.l[199] == .5f);
    a.sampler.cancelEdit();
    a.sampler.begin();
    a.play(200);
    CHECK(a.l[199] == 0);
    a.sampler.beginEdit(0, kd::EditCue::seam);
    a.sampler.begin();
    a.play(200);
    a.sampler.panic();
    a.sampler.endEdit();
    a.sampler.begin();
    a.play(200);
    CHECK(a.l[199] == 0);
    a.sampler.beginEdit(0, kd::EditCue::seam);
    a.sampler.begin();
    a.play(200);
    a.sampler.noteOn(0, .6f);
    a.play(200);
    CHECK(a.l[199] == .3f);
}

TEST_CASE("A moving seam stays in the loop through edits before the first wrap") {
    Rig a;
    std::vector<float> data(48000, .5f);
    std::fill_n(data.begin(), 24000, 0.f);
    a.sounds[0] = {data, {}, 48000};
    auto& p = a.mix.pads[0];
    p.region = {0, 1, .5, .9, 0};
    a.load();
    a.sampler.beginEdit(0, kd::EditCue::seam);
    a.sampler.begin();
    a.play(480);
    CHECK(a.l[479] == .5f);
    for (int i = 0; i < 20; ++i) {
        p.region.loopOut -= .01;
        a.sampler.controls(a.mix);
        a.sampler.begin();
        a.play(240);
        REQUIRE(a.l[239] == .5f);
        REQUIRE(a.sampler.position(0) >= .5f);
        REQUIRE(a.sampler.position(0) < p.region.loopOut);
    }
}

TEST_CASE("A late decay is heard during the drag and release follows the graphed note length") {
    Rig a;
    std::vector<float> data(96000, .5f);
    a.sounds[0] = {data, {}, 48000};
    auto& p = a.mix.pads[0];
    p.mode = kd::Mode::gate;
    p.attack = 400;
    p.hold = 200;
    p.decay = 100;
    p.sustain = .25f;
    p.release = 300;
    a.load();
    a.sampler.beginEdit(0, kd::EditCue::point, 2);
    a.sampler.begin();
    a.play(4000);
    a.play(4000);
    a.play(4000);
    CHECK(std::abs(a.l[3999] - .125f) < .001f);
    a.sampler.beginEdit(0, kd::EditCue::release);
    a.sampler.begin();
    a.play(4000);
    a.play(4000);
    a.play(4000);
    CHECK(std::abs(a.l[3999] - .1125f) < .001f);
}
TEST_CASE("Audition and the next player crossfade without a doubled spike") {
    Rig a;
    a.load();
    a.sampler.preview(0, true);
    a.sampler.begin();
    a.play(100);
    a.sampler.beginEdit(0, kd::EditCue::hit);
    a.sampler.begin();
    a.play(100);
    CHECK(*std::max_element(a.l.begin(), a.l.end()) <= .50001f);
    a.sampler.noteOn(0, 1);
    a.play(100);
    CHECK(*std::max_element(a.l.begin(), a.l.end()) <= .50001f);
    CHECK(*std::min_element(a.l.begin(), a.l.begin() + 100) >= .49999f);
}

TEST_CASE("Offline rendering discards queued and sounding edit previews, preserving MIDI") {
    Rig a;
    a.load();
    a.sampler.beginEdit(1, kd::EditCue::seam);
    a.sampler.begin();
    a.play(96);
    CHECK(a.l[95] == .5f);
    a.sampler.noteOn(0, .5f);
    a.sampler.begin(kd::EditPlayback::offline);
    a.play(96);
    CHECK(a.l[0] == .25f);
    a.sampler.beginEdit(2, kd::EditCue::hit);
    a.sampler.endEdit();
    a.sampler.begin(kd::EditPlayback::offline);
    a.play(96);
    CHECK(a.l[95] == .25f);
    a.sampler.begin();
    a.play(96);
    CHECK(a.l[95] == .25f);
    a.sampler.beginEdit(2, kd::EditCue::hit);
    a.sampler.endEdit();
    a.sampler.begin(kd::EditPlayback::hosted);
    a.play(96);
    CHECK(a.l[95] == .25f);
}

TEST_CASE("A widened seam keeps bringing the join back into earshot") {
    Rig a;
    std::vector<float> data(96000, .5f);
    a.sounds[0] = {data, {}, 48000};
    auto& p = a.mix.pads[0];
    p.region = {0, 1, .25, .3, 0};
    a.load();
    a.sampler.beginEdit(0, kd::EditCue::seam);
    a.sampler.begin();
    a.play(100);
    p.region.loopOut = .95;
    a.sampler.controls(a.mix);
    a.sampler.begin();
    for (int i = 0; i < 4; ++i)
        a.play(4000);
    CHECK(a.sampler.position(0) > .9f);
}

TEST_CASE("Lifting the pointer bounds even a long loop release and offline discards the edit cursor") {
    Rig a;
    auto& p = a.mix.pads[0];
    p.mode = kd::Mode::loop;
    p.release = 3000;
    a.load();
    a.sampler.beginEdit(0, kd::EditCue::hit);
    a.sampler.begin();
    a.play(500);
    a.sampler.endEdit();
    a.sampler.begin();
    for (int i = 0; i < 5; ++i)
        a.play(4096);
    CHECK(a.l[4095] == 0);
    a.sampler.beginEdit(0, kd::EditCue::seam);
    a.sampler.begin();
    a.play(500);
    REQUIRE(a.sampler.position(0) >= 0);
    a.sampler.begin(kd::EditPlayback::offline);
    a.play(500);
    CHECK(a.sampler.position(0) < 0);
    CHECK(a.sampler.envelopePosition(0) < 0);
}

TEST_CASE("Each waveform core measures the actual stereo RMS under the peak") {
    Rig a;
    kd::KitAudio audio;
    std::vector<float> l(3600), r(3600);
    l[0] = .6f;
    r[1] = -.8f;
    a.sounds[0] = {l, r, 48000};
    auto& p = a.mix.pads[0];
    p.attack = 0;
    REQUIRE(a.sampler.publish(a.sampler.request(), a.sounds, a.mix, {}, &audio));
    auto view = kd::printPad(audio[0], p, 0, l.size(), false, l.size());
    CHECK(std::abs(view.bins[0].rms - .5f) < 1.e-6f);
    CHECK(view.bins[0].wet == .8f);
    CHECK(view.bins[1].rms == 0.f);
    p.region.start = p.region.loopIn = .25;
    view = kd::printPad(audio[0], p, 0, l.size(), false, l.size());
    CHECK(view.bins[0].dry == .8f);
    CHECK(view.bins[0].rms == 0.f);
}

TEST_CASE("Every row of the default pattern plays the notes the beat display shows for all sixteen steps") {
    Rig a;
    a.load();
    a.sampler.beat(true);
    a.sampler.begin();
    const auto& rows = a.mix.patterns[0].steps;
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

TEST_CASE("A matching change ramps through a held loop, and a new attack uses the exact displayed gain") {
    Rig r;
    auto& p = r.mix.pads[1];
    p.mode = kd::Mode::loop;
    r.sounds[1].gain = .5f;
    kd::KitAudio audio{};
    REQUIRE(r.sampler.publish(r.sampler.request(), r.sounds, r.mix, {}, &audio));
    r.sampler.controls(r.mix);
    r.sampler.begin();
    r.sampler.noteOn(1, .6f);
    r.play(1024);
    CHECK(std::abs(r.l[1023] - .15f) < 1.e-6f);
    const auto scale = audio[1].matchRatio;
    REQUIRE(std::abs(scale - 1.f) > .01f);
    r.mix.matchHits = true;
    r.sampler.controls(r.mix);
    r.sampler.begin();
    r.play(512);
    CHECK(std::abs(r.l[0] - .15f) < .003f);
    for (int i = 1; i < 144; ++i)
        REQUIRE(std::abs(r.l[static_cast<std::size_t>(i)] - r.l[static_cast<std::size_t>(i - 1)]) < .003f);
    CHECK(std::abs(r.l[511] - .15f * scale) < 1.e-6f);
    const auto wave = kd::printPad(audio[1], p, 0, 960, false, 960, true);
    r.sampler.noteOn(1, 1.f);
    r.play(512);
    CHECK(std::abs(wave.sourcePeak - r.l[300]) < 1.e-6f);
    CHECK(std::abs(wave.shapedPeak - r.l[300]) < 1.e-6f);
    r.mix.matchHits = false;
    r.sampler.controls(r.mix);
    r.sampler.begin();
    r.play(512);
    CHECK(r.l[511] == .25f);
}

TEST_CASE("Long loop releases can still sound a minute after key up") {
    Rig a;
    a.sampler.prepare(8000);
    auto& p = a.mix.pads[0];
    p.mode = kd::Mode::loop;
    p.custom = true;
    auto& shape = p.shape;
    shape.count = kd::AmpShape::capacity;
    shape.sustain = 1;
    shape.points.fill({10000, .8f, 0});
    shape.points[0].ms = 0;
    shape.points.back().level = 0;
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(32);
    a.sampler.noteOff(0);
    for (int i = 0; i < 122; ++i)
        a.play(4000);
    REQUIRE(a.l[2000] > .01f);
    for (int i = 0; i < 100; ++i)
        a.play(4000);
    CHECK(a.l[2000] == 0);
}

namespace {
// Every pad holds a unit impulse, so each step shows as one nonzero frame.
struct Beat : Rig {
    std::vector<float> impulse = std::vector<float>(64, 0.f);
    std::vector<float> left, right;
    Beat() {
        impulse[0] = 1;
        for (auto& s : sounds)
            s = {impulse, {}, 48000};
        for (auto& p : mix.patterns)
            p = {};
        mix.followHost = false;
    }
    // Plays in blocks of 128 and returns the frames where the left or right side starts a hit.
    std::vector<std::size_t> run(std::size_t frames, bool rightSide = false) {
        left.assign(frames, 0);
        right.assign(frames, 0);
        for (std::size_t at = 0; at < frames; at += 128) {
            const auto n = std::min<std::size_t>(128, frames - at);
            sampler.begin();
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

TEST_CASE("Beat steps start on their exact frame at any tempo and swing", "[beat]") {
    for (const float bpm : {96.f, 120.f, 97.f, 240.f, 40.f})
        for (const float swing : {0.f, .5f, 1.f}) {
            CAPTURE(bpm, swing);
            Beat b;
            b.mix.tempo = bpm;
            b.mix.swing = swing;
            b.mix.patterns[0].steps[0].fill(100);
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

TEST_CASE("A step's velocity is its level out of 127, exactly as a MIDI note's", "[beat]") {
    Beat b;
    auto& row = b.mix.patterns[0].steps[0];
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
        beat.mix.chain = chain;
        beat.mix.patterns[0].steps[0][0] = 127;
        beat.mix.patterns[1].steps[1][0] = 127;
        beat.mix.pads[1].pan = 1;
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
    a.mix.pads[0].mute = true;
    a.mix.pads[1].pan = 1;
    a.load();
    a.sampler.preview(0, true);
    a.sampler.begin();
    a.play(256);
    CHECK(a.l[200] == 0);
    a.sampler.stop();
    a.sampler.begin();
    a.play(256);
    a.sampler.beat(true);
    a.sampler.begin();
    a.play(256);
    // The muted kick sounds nothing. Only the closed hat on step 0 is heard.
    CHECK(a.sampler.position(0) >= 0);
    CHECK(a.l[200] == .5f * (66 / 127.f));
    a.sampler.stop();
    a.sampler.begin();
    a.play(256);
    a.sampler.noteOn(0, 1);
    a.play(256);
    CHECK(a.l[200] == 0);
    a.sampler.noteOn(1, 1);
    a.play(256);
    CHECK(a.r[200] == .5f);
    CHECK(a.l[200] == 0);
    a.mix.pads[0].solo = true;
    a.sampler.controls(a.mix);
    a.sampler.begin();
    a.play(512);
    // Three milliseconds each way and no step larger than the ramp's.
    float jump = 0;
    for (std::size_t n = 1; n < 512; ++n)
        jump = std::max({jump, std::abs(a.l[n] - a.l[n - 1]), std::abs(a.r[n] - a.r[n - 1])});
    CHECK(jump <= .5f / 144 + 1.e-6f);
    CHECK(a.l[400] == .5f);
    CHECK(a.r[400] == .5f);
    CHECK(a.l[100] > 0);
    CHECK(a.l[100] < .5f);
    CHECK(kd::audible(a.mix, 0));
    CHECK_FALSE(kd::audible(a.mix, 1));
    a.mix.pads[0].solo = a.mix.pads[0].mute = false;
    a.mix.pads[2].mute = true;
    CHECK(kd::audible(a.mix, 1));
    CHECK_FALSE(kd::audible(a.mix, 2));
}

TEST_CASE("A choke group silences only its own pads within a source", "[beat]") {
    Rig a;
    std::vector<float> held(48000, .5f);
    for (auto& s : a.sounds)
        s = {held, {}, 48000};
    a.mix.pads[6].choke = a.mix.pads[7].choke = 2;
    a.mix.pads[6].pan = a.mix.pads[8].pan = a.mix.pads[3].pan = -1;
    a.mix.pads[7].pan = a.mix.pads[4].pan = 1;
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
    // The default hat pair still chokes. Pad 8 has no group and keeps playing.
    CHECK(a.l[100] == .5f);
    CHECK(a.r[100] == 1);
}

TEST_CASE("A tempo change mid-step rescales what is left of it without dropping or doubling a step", "[beat]") {
    Beat b;
    b.mix.tempo = 120;
    b.mix.patterns[0].steps[0].fill(100);
    b.load();
    b.sampler.beat(true);
    std::vector<std::size_t> hits;
    auto play = [&](std::size_t frames, std::size_t at) {
        for (auto h : b.run(frames))
            hits.push_back(at + h);
    };
    play(33024, 0);
    b.mix.tempo = 60;
    b.sampler.controls(b.mix);
    play(200000, 33024);
    REQUIRE(hits.size() >= 16);
    for (std::size_t k = 0; k < 6; ++k)
        CHECK(hits[k] == 6000 * k);
    CHECK(hits[6] == 33024 + 2 * (36000 - 33024));
    for (std::size_t k = 7; k < 16; ++k)
        CHECK(hits[k] == hits[6] + 12000 * (k - 6));
    b.sampler.begin(kd::EditPlayback::hosted, 140);
    CHECK(b.sampler.tempo() == 60);
    b.mix.followHost = true;
    b.sampler.controls(b.mix);
    b.sampler.begin(kd::EditPlayback::hosted, 140);
    CHECK(b.sampler.tempo() == 140);
    b.sampler.begin(kd::EditPlayback::hosted, 0);
    CHECK(b.sampler.tempo() == 60);
}

TEST_CASE("A pattern edit while the beat plays lands on the next step, never the sounding one", "[beat]") {
    Beat b;
    b.mix.tempo = 120;
    b.mix.pads[1].pan = 1;
    b.load();
    b.sampler.beat(true);
    b.run(3000);
    b.mix.patterns[0].steps[1][0] = 100;
    b.mix.patterns[0].steps[1][1] = 90;
    b.sampler.controls(b.mix);
    const auto hits = b.run(12000, true);
    REQUIRE(hits.size() == 1);
    CHECK(hits[0] == 3000);
    CHECK(b.right[3000] == 90 / 127.f);
}

TEST_CASE("Reverse bakes the reversed sound into the render and the trim then refers to it") {
    Rig a;
    for (std::size_t i = 0; i < a.pcm.size(); ++i)
        a.pcm[i] = static_cast<float>(i + 1) / 1024.f;
    a.mix.pads[0].reverse = true;
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(512);
    for (std::size_t n = 0; n < 512; ++n)
        REQUIRE(a.l[n] == a.pcm[959 - n]);
    a.play(1024);
    a.mix.pads[0].region.start = a.mix.pads[0].region.loopIn = .5;
    a.load();
    a.sampler.noteOn(0, 1);
    a.play(64);
    CHECK(a.l[0] == a.pcm[479]);
    CHECK(a.mix.pads[0].renderChanged(kd::Pad{}));
}

TEST_CASE("A pad's render is the hit a full velocity note plays, through a gate's or loop's release") {
    for (const auto mode : {kd::Mode::shot, kd::Mode::gate, kd::Mode::loop}) {
        CAPTURE(static_cast<int>(mode));
        Rig a;
        std::vector<float> tone(9000);
        for (std::size_t i = 0; i < tone.size(); ++i)
            tone[i] = static_cast<float>(.4 * std::sin(.03 * static_cast<double>(i)));
        a.sounds[1] = {tone, {}, 48000};
        auto& p = a.mix.pads[1];
        p.mode = mode;
        p.attack = 3;
        p.hold = 10;
        p.decay = 40;
        p.sustain = .5f;
        p.release = 30;
        p.region = {.1, .9, .3, .6, 2};
        p.level = .7f;
        p.pan = -.4f;
        p.bus = 1;
        a.mix.bus[1] = .8f;
        kd::KitAudio view;
        REQUIRE(a.sampler.publish(a.sampler.request(), a.sounds, a.mix, {}, &view));
        a.sampler.controls(a.mix);
        a.sampler.begin();
        const auto hit = kd::renderPad(view[1], a.mix, 1);
        REQUIRE(hit.size() > 2000);
        const auto bounds = kd::Bounds::from(p.region, view[1].frames, 48);
        const auto keyUp = kd::padTimeline(p, bounds.end - bounds.start, 48).keyUp;
        const auto frames = hit.size() / 2 + 480;
        std::vector<float> l(frames), r(frames);
        a.sampler.noteOn(1, 1);
        std::size_t at = 0;
        while (at < frames) {
            auto n = std::min<std::size_t>(128, frames - at);
            if (mode != kd::Mode::shot && at < keyUp)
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

TEST_CASE("An offline sampler adopts a rendered bank and plays the beat exactly as the live one") {
    Rig a;
    kd::KitAudio view;
    REQUIRE(a.sampler.publish(a.sampler.request(), a.sounds, a.mix, {}, &view));
    a.sampler.controls(a.mix);
    kd::Sampler copy;
    copy.prepare(48000);
    REQUIRE(copy.adopt(view, {}));
    copy.controls(a.mix);
    a.sampler.beat(true);
    copy.beat(true);
    const auto frames = kd::chainFrames(a.mix.chain, a.mix.tempo, 48000) * 2;
    std::vector<float> l1(frames), r1(frames), l2(frames), r2(frames);
    for (std::size_t at = 0; at < frames; at += 333) {
        const auto n = static_cast<int>(std::min<std::size_t>(333, frames - at));
        a.sampler.begin();
        a.sampler.addTo(l1.data() + at, r1.data() + at, n, 1);
        copy.begin();
        copy.addTo(l2.data() + at, r2.data() + at, n, 1);
    }
    CHECK(l1 == l2);
    CHECK(r1 == r2);
    CHECK(std::ranges::any_of(l1, [](float v) { return v != 0; }));
    kd::Sampler other;
    other.prepare(44100);
    CHECK_FALSE(other.adopt(view, {}));
}

TEST_CASE("A Flex pad matches its level to its family's target and validates its family") {
    std::vector<float> hit(4800, .3f);
    CHECK(kd::matchedGain({hit, {}, 48000}, 0) != kd::matchedGain({hit, {}, 48000}, 3));
    Rig a;
    a.mix.matchHits = true;
    a.mix.pads[6].family = 0;
    a.mix.pads[7].family = 3;
    kd::KitAudio view;
    REQUIRE(a.sampler.publish(a.sampler.request(), a.sounds, a.mix, {}, &view));
    CHECK(view[6].matchRatio == view[0].matchRatio);
    CHECK(view[7].matchRatio == view[3].matchRatio);
    CHECK(view[8].matchRatio != view[0].matchRatio);
    auto bad = a.mix;
    bad.pads[2].family = 6;
    CHECK_FALSE(kd::validMix(bad));
    bad = a.mix;
    bad.pads[8].family = kd::kFamilies;
    CHECK_FALSE(kd::validMix(bad));
    bad = a.mix;
    bad.pads[8].choke = kd::kChokeGroups + 1;
    CHECK_FALSE(kd::validMix(bad));
    bad = a.mix;
    bad.patterns[1].steps[8][15] = 128;
    CHECK_FALSE(kd::validMix(bad));
    bad = a.mix;
    bad.tempo = 241;
    CHECK_FALSE(kd::validMix(bad));
    CHECK(kd::validMix(kd::Mix{}));
    CHECK(kd::Mix{}.pads[3].choke == 1);
    CHECK(kd::Mix{}.pads[4].choke == 1);
    CHECK(kd::Mix{}.pads[8].family == kd::kOtherDrum);
}
