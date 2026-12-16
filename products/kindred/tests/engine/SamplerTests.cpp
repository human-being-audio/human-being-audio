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
    p.fadeShot = true;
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
    p.fadeShot = true;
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
    p.fadeShot = true;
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
    p.fadeShot = true;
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

TEST_CASE("The six rows of the visible groove match the actual notes for all sixteen steps") {
    Rig a;
    a.load();
    a.sampler.beat(true);
    a.sampler.begin();
    for (int step = 0; step < 16; ++step) {
        a.play(64);
        REQUIRE(a.sampler.step() == step);
        const auto hits = kd::beatHits(step);
        for (std::size_t i = 0; i < kd::kPads; ++i)
            CHECK((hits[i] > 0.f) == (a.sampler.position(i) >= 0.f));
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
