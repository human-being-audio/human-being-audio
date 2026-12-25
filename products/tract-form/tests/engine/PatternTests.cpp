// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tf/engine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace {
using namespace tf;

struct Player {
    Engine engine;
    Params params;
    Expression expr;
    Transport tr{120., 0., true};
    std::array<float, 257> l{}, r{};

    explicit Player(PatternMode mode = PatternMode::sequence) {
        params[ParamId::patternMode] = static_cast<float>(mode);
        params[ParamId::ampRelease] = 10.f;
        params[ParamId::patternGate] = .5f;
        params[ParamId::quality] = 0.f;
        engine.prepare(48000., 257);
        engine.prepareInput(params, tr);
    }

    const TelemetrySnapshot& run(int n, int block = 257) {
        while (n > 0) {
            const int count = std::min(n, block);
            engine.prepareInput(params, tr);
            engine.process(params, tr, expr, l.data(), r.data(), count);
            if (tr.playing)
                tr.ppq += tr.bpm * count / (60. * 48000.);
            n -= count;
        }
        return engine.telemetry();
    }
};

// A host whose tempo ramps from one value to another: it gives each block its true position and the tempo at its start.
struct TempoRamp {
    double from, to, start, seconds;
    double bpm(double t) const { return from + (to - from) * std::clamp((t - start) / seconds, 0., 1.); }
    double ppq(double t) const {
        const double in = std::clamp((t - start) / seconds, 0., 1.);
        return (from * t + (to - from) * (.5 * in * in * seconds + std::max(0., t - start - seconds))) / 60.;
    }
};

TEST_CASE("Pattern steps are directly automatable outside the featured banks") {
    CHECK(Params{}.choice(ParamId::patternMode) == 0);
    CHECK(formatValue(spec(ParamId::patternLength), 16.f) == "16");
    CHECK(formatValue(spec(stepPitch(10)), 3.f) == "+3 st");
    CHECK(formatValue(spec(stepPitch(15)), -4.f) == "-4 st");
    CHECK(formatValue(spec(stepPitch(0)), 0.f) == "0 st");
    for (int i = 0; i < kPatternSteps; ++i) {
        const auto& pitch = spec(stepPitch(i));
        CHECK(pitch.automatable);
        CHECK_FALSE(pitch.featured);
        CHECK(clampValue(pitch, -3.8f) == -4.f);
        CHECK(findParam("step" + std::to_string(i + 1) + "Velocity") == stepVelocity(i));
        CHECK(spec(stepVelocity(i)).automatable);
        CHECK_FALSE(spec(stepVelocity(i)).featured);
    }
}

TEST_CASE("Swing uses a pair's exact duration, even over an odd loop, and seek restarts the phrase") {
    Player p;
    p.params[ParamId::patternLength] = 3.f;
    p.params[ParamId::patternSwing] = .25f;
    p.params[stepPitch(1)] = 12.f;
    p.engine.noteOn(57, 1.f);
    CHECK(p.run(7500).patternStep == 0);
    CHECK(p.run(1).patternStep == 1);
    CHECK(p.engine.telemetry().voices[0].midiNote == 69);
    CHECK(p.run(4499).patternStep == 1);
    CHECK(p.run(7500).patternStep == 2);
    CHECK(p.run(4500).patternStep == 0);
    CHECK(p.run(1).patternStep == 1);
    p.tr.ppq = 12.;
    CHECK(p.run(1).patternStep == 0);
    p.engine.noteOff(57);
    CHECK(p.run(1000).activeVoices == 0);
    CHECK(p.engine.telemetry().patternStep == -1);
}

TEST_CASE("Arpeggios skip rests, transpose each step and turn around without repeating the endpoint") {
    auto play = [](PatternMode mode) {
        Player p(mode);
        p.engine.noteOn(67, .6f);
        p.engine.noteOn(60, .5f);
        p.engine.noteOn(64, .7f);
        p.params[stepVelocity(1)] = 0.f;
        p.params[stepPitch(2)] = -12.f;
        std::array<int, 6> result{};
        for (auto& note : result) {
            const auto& t = p.run(64);
            note = t.activeVoices ? t.voices[0].midiNote : -1;
            CHECK(p.run(5936).activeVoices == 0);
        }
        return result;
    };
    CHECK(play(PatternMode::up) == std::array{60, -1, 52, 67, 60, 64});
    CHECK(play(PatternMode::down) == std::array{67, -1, 52, 60, 67, 64});
    CHECK(play(PatternMode::pendulum) == std::array{60, -1, 52, 67, 64, 60});
    CHECK(play(PatternMode::sequence) == std::array{64, -1, 52, 64, 64, 64});
}

TEST_CASE("Pattern gates ignore sustain while MPE and poly pressure follow the original key") {
    Player p(PatternMode::up);
    p.params[stepVelocity(0)] = .5f;
    p.params[stepPitch(0)] = 12.f;
    p.params[stepPitch(2)] = -12.f;
    p.expr.sustain = true;
    p.engine.setSustain(true);
    p.engine.noteOn(57, .8f, 2);
    p.engine.noteOn(57, .7f, 3);
    p.engine.setChannelPitchBend(2, 12.f);
    p.engine.setNotePressure(57, .33f, 2);
    p.engine.setNotePressure(57, .61f, 3);
    const auto& t = p.run(64);
    CHECK(t.source[static_cast<std::size_t>(ModSource::vel)] == .4f);
    CHECK(t.source[static_cast<std::size_t>(ModSource::pressure)] == .33f);
    CHECK(std::abs(t.fundamentalHz - 880.) < .1);
    p.engine.setNotePressure(57, .9f, 2);
    CHECK(p.run(1).source[static_cast<std::size_t>(ModSource::pressure)] == .9f);
    p.engine.noteOff(57, 2);
    p.engine.noteOff(57, 3);
    CHECK(p.run(5935).activeVoices == 0);
    CHECK(p.run(1).source[static_cast<std::size_t>(ModSource::pressure)] == .61f);
    p.engine.allNotesOff(3);
    CHECK(p.run(5999).activeVoices == 0);
    CHECK(p.run(1).voices[0].midiNote == 45);
    p.expr.sustain = false;
    CHECK(p.run(12000).activeVoices == 0);
    CHECK(t.patternStep == -1);
}

TEST_CASE("Last physical key can change patterns without stuck notes and stop clears external MIDI") {
    Player p(PatternMode::off);
    p.params[stepPitch(0)] = 7.f;
    p.engine.noteOn(52, .7f);
    CHECK(p.run(1).patternStep == -1);
    CHECK(p.engine.telemetry().voices[0].midiNote == 52);
    p.params[ParamId::patternMode] = 1.f;
    CHECK(p.run(1000).patternStep == 0);
    CHECK(p.engine.telemetry().activeVoices == 1);
    CHECK(std::abs(p.engine.telemetry().fundamentalHz - 246.94) < .01);
    p.params[ParamId::patternMode] = 0.f;
    CHECK(p.run(1000).patternStep == -1);
    CHECK(p.engine.telemetry().activeVoices == 1);
    CHECK(std::abs(p.engine.telemetry().fundamentalHz - 164.81) < .01);
    p.params[ParamId::patternMode] = 2.f;
    CHECK(p.run(1).patternStep == 0);
    p.tr.playing = false;
    CHECK(p.run(7000).patternStep == -1);
    CHECK(p.engine.telemetry().activeVoices == 0);
    p.engine.noteOn(50, .9f);
    CHECK(p.run(6001).patternStep == 1);
    p.engine.reset();
    CHECK(p.run(6001).patternStep == -1);
}

TEST_CASE("A held chord survives simultaneous pattern and allocator changes in either direction") {
    Player p(PatternMode::off);
    p.engine.noteOn(67, .6f, 2);
    p.engine.noteOn(60, .8f, 3);
    p.engine.setNotePressure(60, .77f, 3);
    const auto& t = p.run(1000);
    REQUIRE(t.activeVoices == 2);

    p.params[ParamId::patternMode] = static_cast<float>(PatternMode::up);
    p.params[ParamId::voiceMode] = static_cast<float>(VoiceMode::mono);
    CHECK(p.run(1000).patternStep == 0);
    CHECK(t.activeVoices == 1);
    CHECK(t.voices[0].midiNote == 60);
    CHECK(t.source[static_cast<std::size_t>(ModSource::pressure)] == .77f);
    CHECK(p.run(6000).patternStep == 1);
    CHECK(t.voices[0].midiNote == 67);

    p.params[ParamId::patternMode] = static_cast<float>(PatternMode::off);
    p.params[ParamId::voiceMode] = static_cast<float>(VoiceMode::poly);
    CHECK(p.run(1000).patternStep == -1);
    CHECK(t.activeVoices == 2);
    CHECK(t.source[static_cast<std::size_t>(ModSource::pressure)] == .77f);
    p.engine.noteOff(60, 3);
    CHECK(p.run(1000).activeVoices == 1);
    CHECK(t.source[static_cast<std::size_t>(ModSource::vel)] == .6f);
    p.engine.noteOff(67, 2);
    CHECK(p.run(1000).activeVoices == 0);
    p.params[ParamId::patternMode] = static_cast<float>(PatternMode::up);
    CHECK(p.run(6500).patternStep == -1);
    CHECK(t.activeVoices == 0);
}

TEST_CASE("Touch chords arpeggiate in mono without the host preparing MIDI, and survive channel panic") {
    Player p(PatternMode::off);
    p.params[ParamId::voiceMode] = 1.f;
    p.params[ParamId::patternMode] = 2.f;
    p.tr.playing = false;
    p.engine.setTouchPlayState(true, 45, 1);
    p.engine.process(p.params, p.tr, p.expr, p.l.data(), p.r.data(), 1);
    CHECK(p.engine.telemetry().patternStep == 0);
    CHECK(p.engine.telemetry().voices[0].midiNote == 45);
    p.engine.allNotesOff();
    CHECK(p.run(6000).voices[0].midiNote == 48);
    CHECK(p.run(6000).voices[0].midiNote == 52);
    p.engine.setTouchPlayState(false, 45, 1);
    CHECK(p.run(8000).activeVoices == 0);
    CHECK(p.engine.telemetry().patternStep == -1);
}

TEST_CASE("Transposed pattern audio nulls against direct MIDI with a sample-accurate gate") {
    Player generated, direct(PatternMode::off);
    generated.params[stepPitch(0)] = 12.f;
    generated.params[stepVelocity(0)] = .5f;
    generated.engine.noteOn(45, .9f, 3);
    direct.engine.noteOn(57, .45f, 3);
    double error = 0.;
    for (int start = 0; start < 6000; start += 257) {
        const int n = std::min(6000 - start, 257);
        generated.run(n);
        std::array<float, 257> l{}, r{};
        auto render = [&](int pos, int count) {
            direct.tr.ppq = (start + pos) / 24000.;
            direct.engine.process(direct.params, direct.tr, direct.expr, l.data() + pos, r.data() + pos, count, {pos});
        };
        if (start < 3000 && start + n > 3000) {
            const int split = 3000 - start;
            render(0, split);
            direct.engine.noteOff(57, 3);
            render(split, n - split);
        } else {
            render(0, n);
        }
        for (int i = 0; i < n; ++i) {
            const auto index = static_cast<std::size_t>(i);
            error += std::abs(l[index] - generated.l[index]) + std::abs(r[index] - generated.r[index]);
        }
    }
    CHECK(error == 0.);
}

TEST_CASE("A step landing halfway between samples rounds identically for every host block") {
    for (const int block : {8, 17, 64, 127, 257}) {
        CAPTURE(block);
        Player p;
        p.tr.bpm = 153.6;
        p.engine.noteOn(57, .8f);
        CHECK(p.run(4688, block).patternStep == 0);
        CHECK(p.run(1).patternStep == 1);
        CHECK(p.run(4686, block).patternStep == 1);
        CHECK(p.run(1).patternStep == 2);
    }
}

TEST_CASE("Triplet timing carries fractional samples across changing block sizes and tempo") {
    Player p;
    p.tr.bpm = 173.;
    p.params[ParamId::patternRate] = 4.f;
    p.engine.noteOn(52, .7f);
    int elapsed = 0;
    for (int step = 1; step <= 48; ++step) {
        const int boundary = static_cast<int>(std::round(48000. * 10. * step / 173.));
        CHECK(p.run(boundary - elapsed, step % 2 == 0 ? 127 : 31).patternStep == (step - 1) % 16);
        CHECK(p.run(1).patternStep == step % 16);
        elapsed = boundary + 1;
    }
    p.tr.ppq = 3.;
    p.tr.bpm = 120.;
    CHECK(p.run(2000).patternStep == 0);
    p.tr.bpm = 240.;
    CHECK(p.run(1000).patternStep == 0);
    CHECK(p.run(1).patternStep == 1);
}

TEST_CASE("Every Pattern step sounds once and on the host's beat while the tempo moves inside its blocks") {
    constexpr int slice = 32;
    for (const TempoRamp host : {TempoRamp{120., 160., 0., 4.},
                                 {160., 120., 0., 4.},
                                 {120., 121., .537, 1.e-6},
                                 {174., 87., .537, 1.e-6},
                                 {87., 174., .537, 1.e-6}})
        for (const int block : {64, 512, 2048, 4096}) {
            CAPTURE(host.from, host.to, block);
            Player p;
            for (int i = 0; i < kPatternSteps; ++i)
                p.params[stepPitch(i)] = static_cast<float>(i) - 8.f;
            p.engine.noteOn(60, .9f);
            int sounded = 0;
            double late = 0.;
            for (int start = 0; start < 4 * 48000; start += block) {
                const double at = host.ppq(start / 48000.), bpm = host.bpm(start / 48000.);
                for (int n = 0; n < block; n += slice) {
                    p.tr = {bpm, at + bpm * n / (60. * 48000.), true, 4., 0., block / 48000.};
                    const auto& t = p.run(slice);
                    if (t.patternStep == (sounded + kPatternSteps - 1) % kPatternSteps)
                        continue;
                    REQUIRE(t.patternStep == sounded % kPatternSteps);
                    CHECK(t.activeVoices == 1);
                    CHECK(t.voices[0].midiNote == 52 + t.patternStep);
                    late = std::max(late, std::abs(host.ppq((start + n) / 48000.) - .25 * sounded));
                    ++sounded;
                }
            }
            CHECK(sounded == static_cast<int>(std::ceil(4. * host.ppq(4.))));
            // A tempo that changes at once inside a block is played from the next one on.
            const double early = host.seconds < .01 ? std::abs(host.to - host.from) / 60. * block / 48000. : 0.;
            CHECK(late < .004 + early);
        }
}

TEST_CASE("A loop back and a jump ahead of a sixteenth restart the Pattern") {
    for (const double jump : {-.25, .25}) {
        CAPTURE(jump);
        Player p;
        p.engine.noteOn(57, .8f);
        CHECK(p.run(6 * 6000 + 1).patternStep == 6);
        p.tr.ppq += jump;
        CHECK(p.run(1).patternStep == 0);
        CHECK(p.run(6000).patternStep == 1);
    }
}

TEST_CASE("A loop of a sixteenth restarts the Pattern when the tempo falls with it") {
    Player p;
    p.tr = {174., 0., true, 4., 0., 257 / 48000.};
    p.engine.noteOn(57, .8f);
    CHECK(p.run(2 * 4138 + 1).patternStep == 2);
    p.tr.ppq -= .25;
    p.tr.bpm = 87.;
    CHECK(p.run(1).patternStep == 0);
    CHECK(p.run(8276).patternStep == 1);
}
} // namespace
