// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the editor draws, measured against what the engine plays (hba::dsp::probe, 0.05 dB), the voices' pitch
// in every mode, the real-time [engine] suite RTSan runs, and a throughput floor.
#include "vn/engine.h"
#include "vn/preset.h"
#include "vn/sample.h"

#include "support.h"

#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <utility>
#include <vector>

namespace {

using namespace vn::test;

constexpr double kImpulseLimit = 16.0;

// A block-measured process's impulse response: the block is run over one sample at -60 dBFS and silence, four
// times as long at each try until what it plays has died away inside the block. The narrowest band (1.5 Hz) takes
// 7 s.
template <class Block> hba::dsp::probe::Impulse blockImpulse(Block&& block, double fs) {
    constexpr double kAmp = 1.0e-3;
    hba::dsp::probe::Impulse impulse;
    for (double seconds = 1.0; seconds <= kImpulseLimit && !impulse.diedAway; seconds *= 4.0) {
        std::vector<double> in(static_cast<std::size_t>(seconds * fs), 0.0), out(in.size());
        in[0] = kAmp;
        block(in.data(), out.data(), static_cast<int>(in.size()));
        std::size_t next = 0;
        impulse = hba::dsp::probe::impulseResponse([&](double) { return out[next++] / kAmp; }, fs, seconds);
    }
    return impulse;
}

std::vector<double> probeFrequencies(double fs, int count) {
    std::vector<double> f;
    for (int k = 0; k < count; ++k)
        f.push_back(40.0 * std::pow(0.42 * fs / 40.0, static_cast<double>(k) / static_cast<double>(count - 1)));
    return f;
}

} // namespace

TEST_CASE("Every z-plane model plays the response the editor draws, within 0.05 dB", "[truth]") {
    struct Case {
        double morph, freq, transform;
    };
    const std::array<Case, 3> cases{{{0.0, 0.25, 0.3}, {0.5, 0.55, 0.5}, {1.0, 0.8, 0.75}}};
    double worst = 0.0;
    for (double fs : {48000.0, 192000.0}) {
        for (int m = 0; m < vn::kZModelCount; ++m) {
            if (fs > 100000.0 && m % 4 != 0)
                continue;
            for (const auto& c : cases) {
                vn::zplane::Setting s;
                s.model = m;
                s.morph = c.morph;
                s.freq = c.freq;
                s.transform = c.transform;
                s.twelve = true;
                const auto design = vn::zplane::design(s, fs);
                const auto impulse = blockImpulse(
                    [&](const double* in, double* out, int n) { vn::Engine::measureZPlaneBlock(s, fs, in, out, n); },
                    fs);
                {
                    INFO(vn::zplane::model(m).name << " fs " << fs << " morph " << c.morph << " still rings after "
                                                   << kImpulseLimit
                                                   << " s: raise kImpulseLimit, or measure this setting with sines");
                    REQUIRE(impulse.diedAway);
                }
                for (double hz : probeFrequencies(fs, 12)) {
                    const double drawn = vn::zplane::magnitudeDb(design, hz, fs);
                    if (drawn < -50.0)
                        continue;
                    const double played = impulse.gainDbAt(hz);
                    INFO(vn::zplane::model(m).name << " fs " << fs << " morph " << c.morph << " at " << hz << " Hz");
                    CHECK(played == Catch::Approx(drawn).margin(0.05));
                    worst = std::max(worst, std::abs(played - drawn));
                }
            }
        }
    }
    INFO("worst z-plane error " << worst << " dB");
    CHECK(worst < 0.05);
}

TEST_CASE("The converter's output filter plays the response the editor draws, within 0.05 dB", "[truth]") {
    for (double fs : {48000.0, 96000.0}) {
        for (auto recon : {vn::Recon::butterworth, vn::Recon::warm}) {
            for (double clock : {8000.0, 32000.0}) {
                const auto d = vn::dac::reconDesign(recon, clock, fs);
                const auto impulse =
                    blockImpulse([&](const double* in, double* out,
                                     int n) { vn::Engine::measureReconBlock(recon, clock, fs, in, out, n); },
                                 fs);
                {
                    INFO("clock " << clock << " at " << fs << " Hz still rings after " << kImpulseLimit
                                  << " s: raise kImpulseLimit, or measure this setting with sines");
                    REQUIRE(impulse.diedAway);
                }
                for (double hz : probeFrequencies(fs, 10)) {
                    const double drawn = 20.0 * std::log10(vn::dac::reconMagnitude(d, hz, fs));
                    if (drawn < -50.0)
                        continue;
                    const double played = impulse.gainDbAt(hz);
                    INFO("clock " << clock << " at " << hz << " Hz");
                    CHECK(played == Catch::Approx(drawn).margin(0.05));
                }
            }
        }
    }
}

TEST_CASE("The preamp plays the transfer the editor draws", "[truth]") {
    for (double amount : {0.0, 0.4, 1.0}) {
        constexpr int kHold = 32;
        std::vector<double> in, out;
        for (int i = -24; i <= 24; ++i)
            for (int k = 0; k < kHold; ++k)
                in.push_back(0.05 * static_cast<double>(i));
        out.resize(in.size());
        vn::Engine::measurePreampBlock(amount, in.data(), out.data(), static_cast<int>(in.size()));
        for (std::size_t h = 0; h < in.size() / kHold; ++h) {
            const std::size_t last = (h + 1) * kHold - 1;
            INFO("amount " << amount << " in " << in[last]);
            CHECK(out[last] == Catch::Approx(vn::dac::preampTransfer(in[last], amount)).margin(1e-6));
        }
    }
}

TEST_CASE("Wavescan, Loop Synth and Chromatic each play the note's own pitch", "[engine]") {
    constexpr double fs = 48000.0;
    SECTION("Wavescan reads a scan table at the note") {
        vn::Engine engine;
        engine.prepare(fs, kBlock);
        auto p = dryParams();
        p[vn::ParamId::source] = 4.0f;
        p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::wavescan);
        p[vn::ParamId::start] = 0.3f;
        p[vn::ParamId::dacClock] = 48000.0f;
        engine.noteOn(57, 0.9f, 1);
        const auto r = render(engine, p, 160);
        CHECK(pitchOf(r.left, 9600, fs) == Catch::Approx(220.0).epsilon(0.004));
    }
    SECTION("Loop Synth repeats the window at the note") {
        vn::Engine engine;
        engine.prepare(fs, kBlock);
        auto p = dryParams();
        p[vn::ParamId::source] = static_cast<float>(kDustyPad);
        p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::loopSynth);
        p[vn::ParamId::start] = 0.4f;
        p[vn::ParamId::loopLength] = 0.004f;
        p[vn::ParamId::loopXfade] = 0.0f;
        p[vn::ParamId::dacClock] = 48000.0f;
        engine.noteOn(57, 0.9f, 1);
        const auto r = render(engine, p, 160);
        CHECK(pitchOf(r.left, 9600, fs) == Catch::Approx(220.0).epsilon(0.004));
    }
    SECTION("Chromatic plays a player's sample from its detected root") {
        std::vector<float> tone(44100);
        for (std::size_t i = 0; i < tone.size(); ++i)
            tone[i] =
                static_cast<float>(0.6 * std::sin(2.0 * std::numbers::pi * 330.0 * static_cast<double>(i) / 44100.0));
        const auto user = vn::buildUserSample(tone, 44100.0, "tone", nullptr);
        REQUIRE(user != nullptr);
        vn::Engine engine;
        engine.prepare(fs, kBlock);
        engine.setUserSample(user, 1);
        auto p = dryParams();
        p[vn::ParamId::source] = static_cast<float>(vn::kUserSource);
        p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::chromatic);
        p[vn::ParamId::start] = 0.0f;
        p[vn::ParamId::loopLength] = 1.0f;
        p[vn::ParamId::dacClock] = 48000.0f;
        (void)render(engine, p, 1);
        CHECK(engine.telemetry().userGeneration == 1u);
        // Root 330 Hz is near E4 (64); a fifth below is A3, 220 Hz.
        const double rootNote = 69.0 + 12.0 * std::log2(user->rootHz / 440.0);
        engine.noteOn(static_cast<int>(std::lround(rootNote)) - 7, 0.9f, 1);
        const auto r = render(engine, p, 120);
        const double expected = user->rootHz * std::exp2((std::round(rootNote) - 7.0 - rootNote) / 12.0);
        CHECK(pitchOf(r.left, 4800, fs) == Catch::Approx(expected).epsilon(0.004));
    }
}

TEST_CASE("The converter takes every tick at a low host rate, so the pitch holds", "[engine]") {
    for (const double fs : {8000.0, 11025.0}) {
        vn::Engine engine;
        engine.prepare(fs, kBlock);
        auto p = dryParams();
        p[vn::ParamId::source] = 4.0f;
        p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::wavescan);
        p[vn::ParamId::start] = 0.3f;
        p[vn::ParamId::dacClock] = 48000.0f;
        engine.noteOn(57, 0.9f, 1);
        const auto r = render(engine, p, static_cast<int>(fs * 1.5 / kBlock));
        INFO("host at " << fs << " Hz");
        CHECK(pitchOf(r.left, static_cast<std::size_t>(0.4 * fs), fs) == Catch::Approx(220.0).epsilon(0.004));
    }
}

TEST_CASE("Mono and Legato keep the sounding key and its return note when switched", "[engine][mono]") {
    using enum vn::VoiceMode;
    for (const auto first : {mono, legato}) {
        CAPTURE(static_cast<int>(first));
        const auto phrase = [first](vn::VoiceMode next) {
            vn::Engine engine;
            engine.prepare(48000.0, kBlock);
            auto p = dryParams();
            p[vn::ParamId::source] = 4.0f;
            p[vn::ParamId::ampRelease] = 20.0f;
            p[vn::ParamId::voiceMode] = static_cast<float>(first);
            engine.setNoteParams(p);
            engine.noteOn(48, 0.7f, 2);
            (void)render(engine, p, 10);
            engine.noteOn(60, 0.8f, 3);
            (void)render(engine, p, 10);
            p[vn::ParamId::voiceMode] = static_cast<float>(next);
            auto held = render(engine, p, 40);
            CHECK(engine.telemetry().activeVoices == 1);
            CHECK(engine.telemetry().voices[0].midiNote == 60);
            engine.noteOff(60, 3);
            (void)render(engine, p, 40);
            CHECK(engine.telemetry().activeVoices == 1);
            CHECK(engine.telemetry().voices[0].midiNote == 48);
            engine.noteOff(48, 2);
            (void)render(engine, p, 40);
            CHECK(engine.telemetry().activeVoices == 0);
            return held;
        };
        const auto unchanged = phrase(first);
        const auto switched = phrase(first == mono ? legato : mono);
        CHECK(std::ranges::equal(switched.left, unchanged.left));
        CHECK(std::ranges::equal(switched.right, unchanged.right));
    }
}

TEST_CASE("Changing voice mode with keys held leaves no note sounding once they are let go", "[engine]") {
    const auto sounding = [](const vn::Engine& e) { return e.telemetry().activeVoices; };
    auto p = dryParams();
    p[vn::ParamId::source] = 4.0f;
    p[vn::ParamId::ampRelease] = 20.0f;
    SECTION("poly to mono") {
        vn::Engine engine;
        engine.prepare(48000.0, kBlock);
        p[vn::ParamId::voiceMode] = static_cast<float>(vn::VoiceMode::poly);
        engine.setNoteParams(p);
        for (int n : {48, 55, 60})
            engine.noteOn(n, 0.9f, 1);
        (void)render(engine, p, 20);
        REQUIRE(sounding(engine) == 3);
        p[vn::ParamId::voiceMode] = static_cast<float>(vn::VoiceMode::mono);
        (void)render(engine, p, 4);
        for (int n : {48, 55, 60})
            engine.noteOff(n, 1);
        (void)render(engine, p, 120);
        CHECK(sounding(engine) == 0);
    }
    SECTION("mono to poly and back") {
        vn::Engine engine;
        engine.prepare(48000.0, kBlock);
        p[vn::ParamId::voiceMode] = static_cast<float>(vn::VoiceMode::mono);
        engine.setNoteParams(p);
        engine.noteOn(48, 0.9f, 1);
        engine.noteOn(55, 0.9f, 1);
        (void)render(engine, p, 10);
        p[vn::ParamId::voiceMode] = static_cast<float>(vn::VoiceMode::poly);
        (void)render(engine, p, 4);
        p[vn::ParamId::voiceMode] = static_cast<float>(vn::VoiceMode::mono);
        (void)render(engine, p, 4);
        engine.noteOn(60, 0.9f, 1);
        (void)render(engine, p, 4);
        for (int n : {48, 55, 60})
            engine.noteOff(n, 1);
        (void)render(engine, p, 120);
        CHECK(sounding(engine) == 0);
    }
}

TEST_CASE(
    "With Always, a Poly note glides from the last one played, on a stolen voice too, and Mono and Legato carry on",
    "[engine][glide]") {
    // Keys falling from C6, 10 ms apart under a 500 ms glide, so whatever sounds is still far above the last of them.
    const auto play = [](vn::VoiceMode mode, int held) {
        vn::Params p;
        p[vn::ParamId::voiceMode] = static_cast<float>(mode);
        p[vn::ParamId::glideMode] = static_cast<float>(vn::GlideMode::always);
        p[vn::ParamId::glideMs] = 500.0f;
        p[vn::ParamId::ampAttack] = 1.0f;
        p[vn::ParamId::ampSustain] = 1.0f;
        vn::Engine engine;
        engine.prepare(48000.0, 480);
        engine.setNoteParams(p);
        std::array<float, 480> l{}, r{};
        const auto pitchAfter = [&](int samples) {
            engine.process(p, {}, {}, l.data(), r.data(), samples);
            return 60.0 + 48.0 * engine.telemetry().source[static_cast<std::size_t>(vn::ModSource::key)];
        };
        double sounding = 0.0;
        for (int k = 0; k < held; ++k) {
            engine.noteOn(84 - 3 * k, 0.8f);
            sounding = pitchAfter(480);
        }
        engine.noteOn(73, 0.8f);
        const double start = pitchAfter(1);
        REQUIRE(engine.telemetry().activeVoices == (mode == vn::VoiceMode::poly ? vn::kMaxVoices : 1));
        return std::pair{sounding, start};
    };
    for (const int held : {vn::kMaxVoices - 1, vn::kMaxVoices}) {
        const double last = 84.0 - 3.0 * (held - 1);
        CAPTURE(held, last);
        CHECK(play(vn::VoiceMode::poly, held).second == Catch::Approx(last).margin(0.05));
        for (const auto mode : {vn::VoiceMode::mono, vn::VoiceMode::legato}) {
            const auto [sounding, start] = play(mode, held);
            CAPTURE(static_cast<int>(mode), sounding);
            REQUIRE(sounding > last + 12.0);
            CHECK(start == Catch::Approx(sounding).margin(0.1));
        }
    }
}

TEST_CASE("Mono: letting go of a held key that is not sounding leaves the sounding note alone", "[engine]") {
    vn::Engine engine;
    engine.prepare(48000.0, kBlock);
    auto p = dryParams();
    p[vn::ParamId::source] = 4.0f;
    p[vn::ParamId::voiceMode] = static_cast<float>(vn::VoiceMode::mono);
    engine.setNoteParams(p);
    engine.noteOn(48, 0.9f, 1);
    (void)render(engine, p, 4);
    engine.noteOn(52, 0.9f, 1);
    (void)render(engine, p, 40);
    const float before = engine.telemetry().voices[0].ampEnv;
    REQUIRE(before > 0.9f);
    engine.noteOff(48, 1);
    // Watched every 32 samples: a restart would fade the note and climb back through its attack.
    float lowest = 1.0f;
    std::array<float, 32> l{}, r{};
    for (int b = 0; b < 40; ++b) {
        engine.process(p, {120.0, 0.0, false}, {}, l.data(), r.data(), 32);
        lowest = std::min(lowest, engine.telemetry().voices[0].ampEnv);
    }
    CHECK(engine.telemetry().voices[0].midiNote == 52);
    CHECK(lowest > 0.9f);
}

TEST_CASE("The sustain pedal holds a note released at the pedal's own timestamp", "[engine]") {
    vn::Engine engine;
    engine.prepare(48000.0, kBlock);
    auto p = dryParams();
    p[vn::ParamId::source] = 4.0f;
    p[vn::ParamId::ampRelease] = 20.0f;
    engine.noteOn(60, 0.9f, 1);
    (void)render(engine, p, 10);
    // The pedal goes down and the key comes up at the same sample, pedal first, before the block renders.
    engine.setSustain(true);
    engine.noteOff(60, 1);
    vn::Expression held{};
    held.sustain = true;
    (void)render(engine, p, 90, {120.0, 0.0, false}, held);
    CHECK(engine.telemetry().activeVoices == 1);
    engine.setSustain(false);
    (void)render(engine, p, 90);
    CHECK(engine.telemetry().activeVoices == 0);
}

TEST_CASE("Each voice's envelope follows its own velocity, so a new note leaves the held ones alone", "[engine]") {
    vn::Engine engine;
    engine.prepare(48000.0, kBlock);
    auto p = dryParams();
    p[vn::ParamId::source] = 4.0f;
    p[vn::ParamId::ampAttack] = 1.0f;
    p[vn::ParamId::ampDecay] = 20.0f;
    p[vn::ParamId::ampSustain] = 0.0f;
    vn::ModRoutes routes{};
    routes[0].source = vn::ModSource::vel;
    routes[0].dest = *vn::Matrix::destFor(vn::ParamId::ampSustain);
    routes[0].amount = 1.0f;
    engine.setRoutes(routes);
    const auto level = [&](int note) {
        for (const auto& v : engine.telemetry().voices)
            if (v.active && v.midiNote == note)
                return v.ampEnv;
        return -1.0f;
    };
    engine.noteOn(48, 0.2f, 1);
    (void)render(engine, p, 40);
    const float soft = level(48);
    REQUIRE(soft > 0.1f);
    REQUIRE(soft < 0.3f);
    engine.noteOn(55, 0.9f, 1);
    (void)render(engine, p, 40);
    CHECK(level(48) == Catch::Approx(soft).margin(0.01));
    CHECK(level(55) > soft + 0.5f);
}

TEST_CASE("The newest voice's functions release with its own key while an older key is held", "[engine]") {
    vn::Engine engine;
    engine.prepare(48000.0, kBlock);
    auto p = dryParams();
    p[vn::ParamId::source] = 4.0f;
    p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::wavescan);
    p[vn::ParamId::start] = 0.0f;
    p[vn::ParamId::ampRelease] = 4000.0f;
    p[vn::ParamId::mod5On] = 1.0f;
    p[vn::ParamId::mod5Mode] = static_cast<float>(vn::ModMode::oneShot);
    p[vn::ParamId::mod5Shape] = static_cast<float>(vn::ModShape::adsr);
    p[vn::ParamId::mod5Rate] = 7.0f;
    p[vn::ParamId::mod5Sustain] = 0.5f;
    p[vn::ParamId::mod5Loop] = 0.0f;
    p[vn::ParamId::mod5Depth] = 1.0f;
    vn::ModRoutes routes{};
    routes[0].source = vn::ModSource::mod5;
    routes[0].dest = *vn::Matrix::destFor(vn::ParamId::start);
    routes[0].amount = 1.0f;
    engine.setRoutes(routes);
    const auto frame = [&](int note) {
        for (const auto& v : engine.telemetry().voices)
            if (v.active && v.midiNote == note)
                return v.frame;
        return -1.0f;
    };
    engine.noteOn(48, 0.8f, 1);
    (void)render(engine, p, 30);
    engine.noteOn(55, 0.8f, 1);
    (void)render(engine, p, 60);
    // The ADSR shape holds 0.6 from 0.3 to 0.7 of its cycle; Sustain 0.5 stops it there.
    REQUIRE(frame(48) == Catch::Approx(0.6f).margin(0.02f));
    REQUIRE(frame(55) == Catch::Approx(0.6f).margin(0.02f));
    engine.noteOff(55, 1);
    (void)render(engine, p, 80);
    CHECK(frame(48) == Catch::Approx(0.6f).margin(0.02f));
    CHECK(frame(55) < 0.15f);
}

TEST_CASE("Each voice's functions take their settings from its own sources", "[engine]") {
    vn::Engine engine;
    engine.prepare(48000.0, kBlock);
    auto p = dryParams();
    p[vn::ParamId::source] = 4.0f;
    p[vn::ParamId::ampAttack] = 1.0f;
    p[vn::ParamId::ampDecay] = 20.0f;
    p[vn::ParamId::ampSustain] = 0.0f;
    p[vn::ParamId::mod5On] = 1.0f;
    p[vn::ParamId::mod5Mode] = static_cast<float>(vn::ModMode::oneShot);
    p[vn::ParamId::mod5Shape] = static_cast<float>(vn::ModShape::adsr);
    p[vn::ParamId::mod5Rate] = 7.0f;
    p[vn::ParamId::mod5Sustain] = 0.5f;
    p[vn::ParamId::mod5Loop] = 0.0f;
    p[vn::ParamId::mod5Depth] = 0.0f;
    vn::ModRoutes routes{};
    routes[0].source = vn::ModSource::vel;
    routes[0].dest = *vn::Matrix::destFor(vn::ParamId::mod5Depth);
    routes[0].amount = 1.0f;
    routes[1].source = vn::ModSource::mod5;
    routes[1].dest = *vn::Matrix::destFor(vn::ParamId::ampSustain);
    routes[1].amount = 1.0f;
    engine.setRoutes(routes);
    const auto level = [&](int note) {
        for (const auto& v : engine.telemetry().voices)
            if (v.active && v.midiNote == note)
                return v.ampEnv;
        return -1.0f;
    };
    engine.noteOn(48, 0.2f, 1);
    (void)render(engine, p, 60);
    // Func 1 holds the ADSR shape's 0.6 at Sustain 0.5, times the depth each note's velocity gives it.
    REQUIRE(level(48) == Catch::Approx(0.6 * 0.2).margin(0.01));
    engine.noteOn(55, 0.9f, 1);
    (void)render(engine, p, 60);
    CHECK(level(48) == Catch::Approx(0.6 * 0.2).margin(0.01));
    CHECK(level(55) == Catch::Approx(0.6 * 0.9).margin(0.01));
}

TEST_CASE("A held audition follows a new note", "[engine]") {
    vn::Engine engine;
    engine.prepare(48000.0, kBlock);
    auto p = dryParams();
    p[vn::ParamId::source] = 4.0f;
    engine.setTouchPlayState(true, 60, 0);
    (void)render(engine, p, 8);
    REQUIRE(engine.telemetry().voices[0].active);
    engine.setTouchPlayState(true, 64, 0);
    (void)render(engine, p, 8);
    bool found = false;
    for (const auto& v : engine.telemetry().voices)
        found = found || (v.active && v.midiNote == 64 && v.ampEnv > 0.5f);
    CHECK(found);
}

TEST_CASE("A Touch Play chord and the keyboard each hold their own notes", "[engine][touch]") {
    using Notes = std::vector<int>;
    constexpr std::array kModes{vn::VoiceMode::poly, vn::VoiceMode::mono, vn::VoiceMode::legato};
    for (const auto mode : kModes) {
        const bool poly = mode == vn::VoiceMode::poly;
        CAPTURE(static_cast<int>(mode));
        vn::Engine engine;
        engine.prepare(48000.0, kBlock);
        auto p = dryParams();
        p[vn::ParamId::source] = 4.0f;
        p[vn::ParamId::voiceMode] = static_cast<float>(mode);
        p[vn::ParamId::ampRelease] = 20.0f;
        vn::Expression expr{};
        const auto sounding = [&] {
            (void)render(engine, p, 60, {120.0, 0.0, false}, expr);
            Notes notes;
            for (const auto& v : engine.telemetry().voices)
                if (v.active)
                    notes.push_back(v.midiNote);
            std::sort(notes.begin(), notes.end());
            return notes;
        };

        // The keyboard plays and lets go of the chord's own note.
        engine.setTouchPlayState(true, 60);
        REQUIRE(sounding() == Notes{60});
        engine.noteOn(60, 0.85f, 1);
        CHECK(sounding() == (poly ? Notes{60, 60} : Notes{60}));
        engine.noteOff(60, 1);
        CHECK(sounding() == Notes{60});

        // The chord ends over a key held at its note.
        engine.noteOn(60, 0.85f, 1);
        sounding();
        engine.setTouchPlayState(false, 60);
        CHECK(sounding() == Notes{60});
        engine.noteOff(60, 1);
        CHECK(sounding() == Notes{});

        // All Notes Off, from one member's channel and from the master's, lets go of the keyboard's notes alone.
        engine.setTouchPlayState(true, 60);
        sounding();
        engine.noteOn(64, 0.85f, 1);
        engine.noteOn(67, 0.85f, 3);
        sounding();
        engine.allNotesOff(3);
        CHECK(sounding() == (poly ? Notes{60, 64} : Notes{64}));
        engine.allNotesOff(1);
        CHECK(sounding() == Notes{60});
        engine.noteOn(64, 0.85f, 1);
        sounding();
        engine.allNotesOff();
        CHECK(sounding() == Notes{60});

        // The pedal is the keyboard's too.
        expr.sustain = true;
        engine.setTouchPlayState(false, 60);
        CHECK(sounding() == Notes{});
        expr.sustain = false;

        // A held chord plays on in whichever mode is chosen next, whole in Poly and its root alone otherwise.
        engine.setTouchPlayState(true, 60, 1);
        for (const auto next : kModes) {
            CAPTURE(static_cast<int>(next));
            p[vn::ParamId::voiceMode] = static_cast<float>(mode);
            sounding();
            p[vn::ParamId::voiceMode] = static_cast<float>(next);
            CHECK(sounding() == (next == vn::VoiceMode::poly ? Notes{60, 63, 67, 70} : Notes{60}));
        }
    }
}

TEST_CASE("Slice mode gives each key its own slice and a one-shot ends its voice", "[engine]") {
    vn::Engine engine;
    engine.prepare(48000.0, kBlock);
    auto p = dryParams();
    p[vn::ParamId::source] = static_cast<float>(kJungleBreak);
    p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::slice);
    p[vn::ParamId::direction] = static_cast<float>(vn::Direction::oneShot);
    p[vn::ParamId::loopLength] = 1.0f;
    engine.noteOn(vn::kSliceBaseNote + 3, 0.9f, 1);
    (void)render(engine, p, 4);
    const auto& tel = engine.telemetry();
    const auto& bank = vn::vault();
    const auto& src = *bank[static_cast<std::size_t>(kJungleBreak)];
    REQUIRE(tel.voices[0].active);
    CHECK(tel.voices[0].slice == 3);
    const double a = static_cast<double>(src.sliceStart(3)) / static_cast<double>(src.length);
    const double b = static_cast<double>(src.sliceEnd(3)) / static_cast<double>(src.length);
    CHECK(tel.voices[0].playhead >= a - 1e-4);
    CHECK(tel.voices[0].playhead <= b + 1e-4);
    // The slice is about 0.18 s: held well past it, the voice still ends.
    (void)render(engine, p, 120);
    CHECK(engine.telemetry().activeVoices == 0);
}

TEST_CASE("Every mode, direction, interpolation and output filter renders finite and bounded", "[engine]") {
    vn::Engine engine;
    engine.prepare(48000.0, kBlock);
    std::array<float, kBlock> l{}, r{};
    vn::Transport tr{128.0, 0.0, true};
    vn::Expression expr{};
    for (int mode = 0; mode < static_cast<int>(vn::PlayMode::count); ++mode) {
        for (int dir = 0; dir < static_cast<int>(vn::Direction::count); ++dir) {
            for (int interp = 0; interp < static_cast<int>(vn::Interp::count); ++interp) {
                vn::Params p;
                p[vn::ParamId::source] = static_cast<float>((mode * 7 + dir * 3 + interp) % vn::kVaultCount);
                p[vn::ParamId::playMode] = static_cast<float>(mode);
                p[vn::ParamId::direction] = static_cast<float>(dir);
                p[vn::ParamId::interp] = static_cast<float>(interp);
                p[vn::ParamId::recon] = static_cast<float>(interp % 3);
                p[vn::ParamId::muLaw] = static_cast<float>(dir % 2);
                p[vn::ParamId::bits] = 8.0f;
                p[vn::ParamId::dacClock] = 11025.0f;
                p[vn::ParamId::loopLength] = 0.05f;
                p[vn::ParamId::loopXfade] = 0.4f;
                p[vn::ParamId::zeroLock] = 1.0f;
                p[vn::ParamId::zModel] = static_cast<float>((mode * 5 + dir) % vn::kZModelCount);
                p[vn::ParamId::zDrive] = 0.6f;
                p[vn::ParamId::chorusMix] = 0.3f;
                p[vn::ParamId::delayMix] = 0.3f;
                p[vn::ParamId::roomMix] = 0.3f;
                p[vn::ParamId::roomShimmer] = 0.5f;
                p[vn::ParamId::timeMode] = static_cast<float>((mode + dir + interp) % 3);
                p[vn::ParamId::timeSpeed] = interp % 2 == 0 ? 0.37f : 1.9f;
                p[vn::ParamId::timeSmooth] = static_cast<float>(dir) / 4.0f;
                for (int n : {48, 55, 60, 67})
                    engine.noteOn(n, 0.9f, 1);
                for (int b = 0; b < 12; ++b) {
                    engine.process(p, tr, expr, l.data(), r.data(), kBlock);
                    for (int i = 0; i < kBlock; ++i) {
                        REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
                        REQUIRE(std::abs(l[static_cast<std::size_t>(i)]) <= 1.0f);
                        REQUIRE(std::abs(r[static_cast<std::size_t>(i)]) <= 1.0f);
                    }
                }
                engine.allNotesOff();
            }
        }
    }
}

TEST_CASE("Adversarial fuzz across sample rates, oversampling, voice stealing and every parameter", "[engine]") {
    std::uint32_t rng = 0xC0FFEEu;
    const auto next01 = [&rng]() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return static_cast<float>(rng) / 4294967295.0f;
    };
    std::array<float, kBlock> l{}, r{};
    for (double fs : {44100.0, 48000.0, 96000.0, 192000.0}) {
        vn::Engine engine;
        engine.prepare(fs, kBlock);
        for (int round = 0; round < 6; ++round) {
            vn::Params p;
            for (std::size_t i = 0; i < vn::kParamCount; ++i) {
                const auto& s = vn::kParams[i];
                p.values[i] = s.min + next01() * (s.max - s.min);
                if (s.kind != vn::ParamKind::continuous)
                    p.values[i] = std::round(p.values[i]);
            }
            p[vn::ParamId::limit] = 1.0f;
            p[vn::ParamId::ceiling] = 0.0f;
            p[vn::ParamId::voiceMode] = 0.0f;
            for (int k = 0; k < 16; ++k)
                engine.noteOn(36 + static_cast<int>(next01() * 48.0f), next01(), 1);
            for (int b = 0; b < 10; ++b) {
                if (b == 5)
                    engine.noteOff(36 + static_cast<int>(next01() * 48.0f), 1);
                engine.process(p, {140.0, 0.0, true}, {}, l.data(), r.data(), kBlock);
                for (int i = 0; i < kBlock; ++i) {
                    INFO("fs " << fs << " round " << round);
                    REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
                    REQUIRE(std::abs(l[static_cast<std::size_t>(i)]) <= 1.0f);
                    REQUIRE(std::abs(r[static_cast<std::size_t>(i)]) <= 1.0f);
                }
            }
            engine.allNotesOff();
        }
    }
}

TEST_CASE("Muting the dub delay flushes its feedback, so it returns silent", "[engine]") {
    vn::Engine engine;
    engine.prepare(48000.0, kBlock);
    auto p = dryParams();
    p[vn::ParamId::source] = static_cast<float>(kStab);
    p[vn::ParamId::delayMix] = 0.6f;
    p[vn::ParamId::delayFeedback] = 0.9f;
    p[vn::ParamId::ampRelease] = 20.0f;
    engine.noteOn(60, 1.0f, 1);
    (void)render(engine, p, 40);
    engine.noteOff(60, 1);
    p[vn::ParamId::delayMix] = 0.0f;
    (void)render(engine, p, 40);
    p[vn::ParamId::delayMix] = 0.6f;
    const auto back = render(engine, p, 40);
    float peak = 0.0f;
    for (std::size_t i = back.left.size() / 2; i < back.left.size(); ++i)
        peak = std::max(peak, std::abs(back.left[i]));
    CHECK(peak < 1.0e-4f);
}

TEST_CASE("The room dies away at every size and shimmer, the octave-up voice included", "[engine]") {
    for (const auto& [size, shimmer] : {std::pair{1.0f, 1.0f}, std::pair{0.9f, 0.6f}, std::pair{0.5f, 1.0f}}) {
        CAPTURE(size, shimmer);
        vn::Engine engine;
        engine.prepare(48000.0, kBlock);
        auto p = dryParams();
        p[vn::ParamId::source] = static_cast<float>(kStab);
        p[vn::ParamId::roomMix] = 0.6f;
        p[vn::ParamId::roomSize] = size;
        p[vn::ParamId::roomShimmer] = shimmer;
        p[vn::ParamId::roomDamp] = 0.0f;
        p[vn::ParamId::ampRelease] = 20.0f;
        for (int n : {48, 55, 60, 63})
            engine.noteOn(n, 1.0f, 1);
        (void)render(engine, p, 190);
        for (int n : {48, 55, 60, 63})
            engine.noteOff(n, 1);
        const auto tail = render(engine, p, 48000 * 24 / kBlock);
        double sum = 0.0;
        const std::size_t last = tail.left.size() - 48000;
        for (std::size_t i = last; i < tail.left.size(); ++i)
            sum += static_cast<double>(tail.left[i]) * static_cast<double>(tail.left[i]);
        CHECK(std::sqrt(sum / 48000.0) < 1.0e-5);
    }
}

TEST_CASE("Bus drive leaves no DC offset on the output", "[engine]") {
    vn::Engine engine;
    engine.prepare(48000.0, kBlock);
    auto p = dryParams();
    p[vn::ParamId::source] = 0.0f;
    p[vn::ParamId::busDrive] = 1.0f;
    for (int n : {48, 55, 60, 63})
        engine.noteOn(n, 1.0f, 1);
    (void)render(engine, p, 375);
    const auto held = render(engine, p, 375);
    double mean = 0.0, sq = 0.0;
    for (float s : held.left) {
        mean += static_cast<double>(s);
        sq += static_cast<double>(s) * static_cast<double>(s);
    }
    mean /= static_cast<double>(held.left.size());
    REQUIRE(std::sqrt(sq / static_cast<double>(held.left.size())) > 0.01);
    CHECK(std::abs(mean) < 1.0e-3);
}

TEST_CASE("A filter swept every control tick stays as smooth as the filter held still", "[engine]") {
    constexpr double fs = 48000.0;
    auto p = dryParams();
    p[vn::ParamId::source] = 2.0f;
    p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::wavescan);
    p[vn::ParamId::zModel] = 0.0f;
    const auto steepest = [&](bool sweep) {
        vn::Engine engine;
        engine.prepare(fs, 32);
        engine.noteOn(45, 0.9f, 1);
        std::array<float, 32> l{}, r{};
        float prev = 0.0f, worst = 0.0f;
        for (int b = 0; b < 1500; ++b) {
            p[vn::ParamId::zFreq] = sweep ? ((b / 4) % 2 == 0 ? 0.15f : 0.85f) : 0.85f;
            engine.process(p, {120.0, 0.0, false}, {}, l.data(), r.data(), 32);
            for (float x : l) {
                if (b > 200)
                    worst = std::max(worst, std::abs(x - prev));
                prev = x;
            }
        }
        return worst;
    };
    const float held = steepest(false);
    const float swept = steepest(true);
    INFO("held " << held << " swept " << swept);
    CHECK(swept < 2.5f * held + 1.0e-3f);
}

TEST_CASE("Retriggering a sounding note fades it out before starting again", "[engine]") {
    vn::Engine engine;
    engine.prepare(48000.0, 32);
    auto p = dryParams();
    p[vn::ParamId::source] = 0.0f;
    p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::wavescan);
    p[vn::ParamId::ampAttack] = 1.0f;
    std::array<float, 32> l{}, r{};
    engine.noteOn(52, 1.0f, 1);
    float prev = 0.0f, steady = 0.0f, retrig = 0.0f;
    for (int b = 0; b < 1200; ++b) {
        if (b > 300 && b % 100 == 0)
            engine.noteOn(52, 1.0f, 1);
        engine.process(p, {120.0, 0.0, false}, {}, l.data(), r.data(), 32);
        for (float x : l) {
            const float d = std::abs(x - prev);
            if (b > 100 && b <= 300)
                steady = std::max(steady, d);
            else if (b > 300)
                retrig = std::max(retrig, d);
            prev = x;
        }
    }
    INFO("steady " << steady << " retrigger " << retrig);
    CHECK(retrig < 2.0f * steady + 1.0e-3f);
}

TEST_CASE("A voice stolen under a glide fades out as smoothly as one stolen without", "[engine][glide]") {
    // The steepest sample-to-sample move in the 20 ms from the steal, wherever in the wave it lands. The voice taken is
    // the loud one, so what is heard is its end.
    const auto steepest = [](vn::GlideMode glide) {
        float most = 0.0f;
        for (int late = 0; late < 8; ++late) {
            auto p = dryParams();
            p[vn::ParamId::source] = 0.0f;
            p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::wavescan);
            p[vn::ParamId::ampAttack] = 1.0f;
            p[vn::ParamId::velToAmp] = 1.0f;
            p[vn::ParamId::glideMode] = static_cast<float>(glide);
            p[vn::ParamId::glideMs] = 200.0f;
            vn::Engine engine;
            engine.prepare(48000.0, 32);
            engine.setNoteParams(p);
            float prev = 0.0f;
            const auto run = [&](int blocks) {
                float step = 0.0f;
                for (const float x : render(engine, p, blocks).left) {
                    step = std::max(step, std::abs(x - prev));
                    prev = x;
                }
                return step;
            };
            for (int k = 0; k < vn::kMaxVoices; ++k) {
                engine.noteOn(28 + k, k == 0 ? 1.0f : 0.05f);
                run(10);
            }
            run(10 + late);
            engine.noteOn(52, 0.05f);
            most = std::max(most, run(4));
        }
        return most;
    };
    const float off = steepest(vn::GlideMode::legato), always = steepest(vn::GlideMode::always);
    CAPTURE(off, always);
    CHECK(always < 1.2f * off);
}

TEST_CASE("A note of another velocity steps neither the level nor the filter of the voice it takes over",
          "[engine][velocity]") {
    using vn::VoiceMode;
    // The steepest sample-to-sample move in the 20 ms from a note at `next` over one at `held`, or, with `back`, from
    // the return to it, wherever in the wave the change lands.
    const auto steepest = [](VoiceMode mode, vn::ParamId depth, float held, float next, bool back, int late) {
        vn::Engine engine;
        engine.prepare(48000.0, 32);
        auto p = dryParams();
        p[vn::ParamId::source] = 0.0f;
        p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::wavescan);
        p[vn::ParamId::ampAttack] = 1.0f;
        p[vn::ParamId::voiceMode] = static_cast<float>(mode);
        p[vn::ParamId::velToAmp] = 0.0f;
        p[vn::ParamId::velToFilt] = 0.0f;
        p[depth] = 1.0f;
        std::array<float, 32> l{}, r{};
        float prev = 0.0f;
        const auto run = [&](int blocks) {
            float most = 0.0f;
            for (int b = 0; b < blocks; ++b) {
                engine.process(p, {120.0, 0.0, false}, {}, l.data(), r.data(), 32);
                for (const float x : l) {
                    most = std::max(most, std::abs(x - prev));
                    prev = x;
                }
            }
            return most;
        };
        run(1);
        // The two keys on their own MPE channels; Poly takes the same key again.
        engine.noteOn(40, held, 2);
        run(300 + late);
        const int key = mode == VoiceMode::poly ? 40 : 41, channel = mode == VoiceMode::poly ? 2 : 3;
        engine.noteOn(key, next, channel);
        const float press = run(30);
        run(300 + late);
        engine.noteOff(key, channel);
        return back ? run(30) : press;
    };
    const auto worst = [&](VoiceMode mode, vn::ParamId depth, float held, float next, bool back) {
        float most = 0.0f;
        for (int late = 0; late < 8; ++late)
            most = std::max(most, steepest(mode, depth, held, next, back, late));
        return most;
    };
    for (const auto mode : {VoiceMode::poly, VoiceMode::mono, VoiceMode::legato})
        for (const auto depth : {vn::ParamId::velToAmp, vn::ParamId::velToFilt}) {
            const float loud = worst(mode, depth, 1.0f, 1.0f, false);
            const float press = worst(mode, depth, 1.0f, 0.1f, false);
            const float louder = worst(mode, depth, 0.1f, 1.0f, false);
            const float back = worst(mode, depth, 1.0f, 0.1f, true);
            CAPTURE(static_cast<int>(mode), static_cast<int>(depth), loud, press, louder, back);
            CHECK(press < 1.2f * loud);
            CHECK(louder < 1.2f * loud);
            CHECK(back < 1.2f * loud);
        }
}

TEST_CASE("Sustain pedal holds Envelope Motion lanes at sustain and releases them when lifted", "[engine]") {
    vn::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);

    vn::Params p;
    p[vn::ParamId::mod1On] = 1.0f;
    p[vn::ParamId::mod1Mode] = static_cast<float>(vn::ModMode::oneShot);
    p[vn::ParamId::mod1Shape] = static_cast<float>(vn::ModShape::adsr);
    p[vn::ParamId::mod1Rate] = 7.0f;
    p[vn::ParamId::mod1Sustain] = 0.5f;
    p[vn::ParamId::mod1Depth] = 1.0f;
    p[vn::ParamId::ampRelease] = 2000.0f;

    std::array<float, 256> l{}, r{};
    vn::Expression expr{};
    expr.sustain = true;
    eng.noteOn(60, 0.85f, 1);
    for (int b = 0; b < 60; ++b)
        eng.process(p, {120.0, static_cast<double>(b) * (256.0 / 24000.0), true}, expr, l.data(), r.data(), 256);

    eng.noteOff(60, 1);
    for (int b = 0; b < 60; ++b)
        eng.process(p, {120.0, 0.64 + static_cast<double>(b) * (256.0 / 24000.0), true}, expr, l.data(), r.data(), 256);
    CHECK(eng.telemetry().modPhases[0] == Catch::Approx(0.5f).margin(0.05f));

    expr.sustain = false;
    for (int b = 0; b < 80; ++b)
        eng.process(p, {120.0, 1.28 + static_cast<double>(b) * (256.0 / 24000.0), true}, expr, l.data(), r.data(), 256);
    CHECK(eng.telemetry().modPhases[0] > 0.85f);
}

TEST_CASE("A synced lane runs on while the song is stopped, at any block size", "[engine][motion]") {
    auto p = dryParams();
    p[vn::ParamId::mod1On] = 1.0f;
    p[vn::ParamId::mod1Mode] = static_cast<float>(vn::ModMode::sync);
    p[vn::ParamId::mod1Shape] = static_cast<float>(vn::ModShape::sine);
    p[vn::ParamId::mod1Rate] = static_cast<float>(hba::dsp::kLaneLengthQuarters.size() - 1); // the shortest
    p[vn::ParamId::mod1Depth] = 1.0f;
    vn::ModRoutes routes{};
    routes[0] = vn::Matrix::route(vn::ModSource::mod1, vn::ParamId::zFreq, 0.5f);
    // A note a beat into a song that plays from between two of the lane's cycles and, with `stops`, halts there: the
    // host then reports the place it stopped at.
    const auto take = [&](int block, bool stops) {
        constexpr int kBeat = 24576, kHeard = 8192; // samples: a block of each size starts there
        constexpr double kPerSample = 1.0 / kBeat;
        vn::Engine eng;
        eng.prepare(48000.0, block);
        eng.setOversamplingOverride(1);
        eng.setRoutes(routes);
        std::vector<float> heard(kHeard), l(static_cast<std::size_t>(block)), r(l.size());
        for (int n = 0; n < kBeat + kHeard; n += block) {
            const bool playing = !stops || n < kBeat;
            if (n == kBeat)
                eng.noteOn(48, 0.9f, 1);
            eng.process(p, {60.0 * 48000.0 * kPerSample, 1.1 + (playing ? n : kBeat) * kPerSample, playing}, {},
                        l.data(), r.data(), block);
            if (n >= kBeat)
                std::copy(l.begin(), l.end(), heard.begin() + (n - kBeat));
        }
        return heard;
    };
    for (const int block : {64, 512, 2048}) {
        const auto rolling = take(block, false), stopped = take(block, true);
        double sound = 0.0, apart = 0.0;
        for (std::size_t i = 0; i < rolling.size(); ++i) {
            sound = std::max(sound, std::abs(static_cast<double>(rolling[i])));
            apart = std::max(apart, std::abs(static_cast<double>(rolling[i]) - stopped[i]));
        }
        CAPTURE(block, sound);
        REQUIRE(sound > 0.05);
        CHECK(apart < 1.0e-4);
    }
}

TEST_CASE("Motion telemetry modClock publishes the clock matching each lane's clock mode", "[engine]") {
    vn::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);

    vn::Params p;
    p[vn::ParamId::mod1On] = 1.0f;
    p[vn::ParamId::mod1Mode] = static_cast<float>(vn::ModMode::sync);
    p[vn::ParamId::mod2On] = 1.0f;
    p[vn::ParamId::mod2Mode] = static_cast<float>(vn::ModMode::freeRun);
    p[vn::ParamId::mod3On] = 1.0f;
    p[vn::ParamId::mod3Mode] = static_cast<float>(vn::ModMode::freeRetrig);
    p[vn::ParamId::mod4On] = 1.0f;
    p[vn::ParamId::mod4Mode] = static_cast<float>(vn::ModMode::retrig);

    std::array<float, 256> l{}, r{};
    for (int b = 0; b < 94; ++b)
        eng.process(p, {120.0, 4.0, false}, {}, l.data(), r.data(), 256);

    eng.noteOn(60, 0.85f, 1);
    eng.process(p, {120.0, 10.0, true}, {}, l.data(), r.data(), 256);
    const auto& tel = eng.telemetry();
    CHECK(tel.modClock[0] == Catch::Approx(10.0).margin(0.02));
    CHECK(tel.modClock[1] > 0.45);
    CHECK(tel.modClock[2] < 0.05);
    CHECK(tel.modClock[3] < 0.05);
}

TEST_CASE("A held chord's tail covers its release, delay and room", "[engine]") {
    vn::Engine engine;
    engine.prepare(48000.0, kBlock);
    vn::Params p;
    p[vn::ParamId::delayMix] = 0.0f;
    p[vn::ParamId::roomMix] = 0.0f;
    const double dry = engine.tailSeconds(p, vn::defaultRoutes());
    p[vn::ParamId::roomMix] = 0.4f;
    p[vn::ParamId::roomSize] = 0.9f;
    CHECK(engine.tailSeconds(p, vn::defaultRoutes()) > dry + 2.0);
}

TEST_CASE("A route that lengthens the release lengthens the tail, with its source at rest", "[engine][tail]") {
    vn::Engine engine;
    engine.prepare(48000.0, 256);
    vn::Params p;
    const double plain = engine.tailSeconds(p, vn::defaultRoutes());
    const auto release = vn::Matrix::destFor(vn::ParamId::ampRelease);
    REQUIRE(release.has_value());
    vn::ModRoutes routes = vn::defaultRoutes();
    routes[0].source = vn::ModSource::mod1;
    routes[0].dest = *release;
    routes[0].amount = 0.8f;
    // The route's top end: the release moved 0.8 of its reach in octaves, as the engine plays it.
    const double rest = p[vn::ParamId::ampRelease];
    const double top = rest * std::exp2(0.8 * vn::Matrix::destInfo(*release).reach);
    INFO("resting, the tail is " << plain << " s; the route takes the release from " << rest << " to " << top << " ms");
    CHECK(engine.tailSeconds(p, routes) - plain == Catch::Approx((top - rest) * 0.001).epsilon(1.0e-4));
    routes[0].amount = -0.8f;
    CHECK(engine.tailSeconds(p, routes) >= plain);
}

TEST_CASE("The Dub Delay repeats on the beat from 20 to 400 BPM, and a reset empties it", "[engine][tail]") {
    using P = vn::ParamId;
    constexpr int kSmall = 64;
    vn::Params p;
    p[P::ampAttack] = 0.5f;
    p[P::ampRelease] = 10.0f;
    p[P::chorusMix] = 0.0f;
    p[P::roomMix] = 0.0f;
    p[P::delayMix] = 1.0f;
    p[P::delayFeedback] = 0.0f;
    p[P::delayDiv] = static_cast<float>(vn::kDelayDivQuarters.size() - 1u); // a whole note
    for (const double bpm : {20.0, 28.0, 50.0, 120.0, 400.0}) {
        vn::Engine e;
        e.prepare(48000.0, kSmall);
        e.setOversamplingOverride(1);
        std::array<float, kSmall> l{}, r{};
        const auto peak = [&] {
            float top = 0.0f;
            e.process(p, {bpm, 0.0, true}, {}, l.data(), r.data(), kSmall);
            for (std::size_t i = 0; i < l.size(); ++i)
                top = std::max({top, std::abs(l[i]), std::abs(r[i])});
            return top;
        };
        const double due = vn::kDelayDivQuarters.back() * 60.0 / bpm;
        const auto blocks = [](double seconds) { return static_cast<int>(std::lround(seconds * 48000.0 / kSmall)); };
        (void)peak(); // the tempo the tail below is asked at
        e.noteOn(60, 0.9f, 1);
        float dry = 0.0f;
        for (int b = 0; b < blocks(0.05); ++b)
            dry = std::max(dry, peak());
        e.noteOff(60, 1);
        double echo = 0.0;
        for (int b = blocks(0.05); b < blocks(due + 0.5) && echo == 0.0; ++b)
            if (const float now = peak(); b > blocks(0.25) && now > 0.05f * dry)
                echo = b * kSmall / 48000.0;
        INFO(bpm << " BPM: a repeat due at " << due << " s came at " << echo << " s");
        CHECK(echo == Catch::Approx(due).margin(0.02));
        vn::Params off = p;
        off[P::delayMix] = 0.0f;
        CHECK(e.tailSeconds(p, {}) - e.tailSeconds(off, {}) == Catch::Approx(due));

        e.reset();
        float left = 0.0f;
        for (int b = 0; b < blocks(due + 0.5); ++b)
            left = std::max(left, peak());
        CHECK(left == 0.0f);
    }
}

TEST_CASE("The reported tail lasts until the Dub Delay's last repeat has died away", "[engine][tail]") {
    using P = vn::ParamId;
    vn::Params p;
    p[P::ampRelease] = 100.0f;
    p[P::chorusMix] = 0.0f;
    p[P::roomMix] = 0.0f;
    p[P::delayMix] = 1.0f;
    p[P::delayTone] = 1.0f;
    p[P::delayDiv] = 0.0f; // a sixteenth
    for (const float feedback : {0.3f, 0.8f, 0.95f}) {
        p[P::delayFeedback] = feedback;
        vn::Engine e;
        e.prepare(48000.0, kBlock);
        e.setOversamplingOverride(1);
        e.setRoutes({});
        std::array<float, kBlock> l{}, r{};
        const auto peak = [&](double seconds) {
            float top = 0.0f;
            for (int b = 0; b < static_cast<int>(std::ceil(seconds * 48000.0 / kBlock)); ++b) {
                e.process(p, {240.0, 0.0, true}, {}, l.data(), r.data(), kBlock);
                for (std::size_t i = 0; i < l.size(); ++i)
                    top = std::max({top, std::abs(l[i]), std::abs(r[i])});
            }
            return top;
        };
        e.noteOn(48, 0.9f, 1);
        const float held = peak(0.3);
        e.noteOff(48, 1);
        (void)peak(e.tailSeconds(p, {}));
        const float after = peak(0.1);
        INFO("feedback " << feedback << ": " << held << " held, " << after << " after the tail");
        CHECK(after < 0.002f * held);
    }
}

TEST_CASE("benchmark: 4-voice chord at default 2x quality runs well faster than real time", "[benchmark]") {
    vn::Engine engine;
    engine.prepare(48000.0, 256);
    vn::Params params;
    params[vn::ParamId::zPoles] = 1.0f;
    params[vn::ParamId::interp] = static_cast<float>(vn::Interp::sinc);
    for (int n : {53, 56, 60, 67})
        engine.noteOn(n, 0.85f, 1);
    std::array<float, 256> outL{}, outR{};
    vn::Transport tr{128.0, 0.0, true};
    vn::Expression expr{};
    constexpr int kBlocks = 375;
    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < kBlocks; ++b)
        engine.process(params, tr, expr, outL.data(), outR.data(), 256);
    const auto t1 = std::chrono::steady_clock::now();
    const double elapsed = std::chrono::duration<double>(t1 - t0).count();
    const double audioSec = static_cast<double>(kBlocks * 256) / 48000.0;
    const double xRealtime = audioSec / std::max(1.0e-6, elapsed);
    INFO("4-voice chord @ 2x OS, 12 poles, sinc: " << xRealtime << "x real time");
    CHECK(xRealtime > 1.5);
}
