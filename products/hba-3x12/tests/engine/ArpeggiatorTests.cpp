// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "hx/engine.h"

#include <hba/core/test/sweep.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace {
using hx::ParamId;

struct Player {
    hx::Engine synth;
    hx::Params params;
    hx::Transport host{120., 0., true};
    hx::Expression expression;
    Player() {
        synth.prepare(48000, 512);
        params[ParamId::arpMode] = 1.f;
        params[ParamId::arpGate] = .5f;
    }
    int play(int frames, int block = 512) {
        std::array<float, 512> l{}, r{};
        while (frames > 0) {
            const int n = std::min(frames, block);
            synth.process(params, host, expression, l.data(), r.data(), n);
            host.ppq += n * host.bpm / (48000. * 60.);
            frames -= n;
        }
        return synth.telemetry().arp.note;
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
} // namespace

TEST_CASE("A first held chord starts immediately and each gate opens and closes on its sample",
          "[engine][arpeggiator]") {
    Player p;
    p.synth.noteOn(67, .81f);
    p.synth.noteOn(60, .88f);
    p.synth.noteOn(64, .71f);
    REQUIRE(p.play(1) == 60);
    CHECK(p.synth.telemetry().activeVoices == 1);
    CHECK(p.play(2999, 117) == 60);
    CHECK(p.play(1) == -1);
    CHECK(p.play(2999) == -1);
    CHECK(p.play(1) == 64);
    CHECK(p.play(6000, 131) == 67);
    CHECK(p.play(6000, 79) == 60);
    p.synth.noteOff(60);
    CHECK(p.play(1) == -1);
    p.synth.allNotesOff();
    CHECK(p.play(10000) == -1);
    CHECK(p.synth.telemetry().arp.length == 0);
}

TEST_CASE("Arp orders preserve played order, avoid doubled turns and omit pitches above MIDI 127",
          "[engine][arpeggiator]") {
    for (int mode = 1; mode <= 4; ++mode) {
        Player p;
        p.params[ParamId::arpMode] = static_cast<float>(mode);
        p.params[ParamId::arpOctaves] = 1;
        p.synth.noteOn(119, .9f);
        p.synth.noteOn(108, .8f);
        p.synth.noteOn(112, .7f);
        constexpr int order[4][9] = {{108, 112, 119, 120, 124, 108, 112, 119, 120},
                                     {124, 120, 119, 112, 108, 124, 120, 119, 112},
                                     {108, 112, 119, 120, 124, 120, 119, 112, 108},
                                     {119, 108, 112, 120, 124, 119, 108, 112, 120}};
        for (int i = 0; i < 9; ++i) {
            CAPTURE(mode, i);
            CHECK(p.play(i ? 6000 : 1) == order[mode - 1][i]);
        }
    }
}

TEST_CASE("Sustain holds source keys without extending gates, latch replaces chords and stops",
          "[engine][arpeggiator]") {
    Player p;
    p.synth.noteOn(56, .8f);
    p.expression.sustain = true;
    REQUIRE(p.play(1) == 56);
    p.synth.noteOff(56);
    CHECK(p.play(3000) == -1);
    CHECK(p.play(3000) == 56);
    p.expression.sustain = false;
    CHECK(p.play(1) == -1);
    p.params[ParamId::arpLatch] = 1.f;
    p.synth.noteOn(67, .7f);
    REQUIRE(p.play(1) == 67);
    p.synth.noteOff(67);
    CHECK(p.play(6000) == 67);
    p.synth.noteOn(58, .76f);
    REQUIRE(p.play(1) == 58);
    p.synth.noteOff(58);
    p.host.playing = false;
    REQUIRE(p.play(12000) == -1);
    p.synth.noteOn(65, .9f);
    CHECK(p.play(1) == 65);
    p.synth.noteOff(65);
    p.params[ParamId::arpLatch] = 0.f;
    CHECK(p.play(1) == -1);
}

TEST_CASE("Touch audition follows the arp through mono voicing and releases even with latch", "[engine][arpeggiator]") {
    Player p;
    p.params[ParamId::voiceMode] = 1;
    p.params[ParamId::arpLatch] = 1;
    p.synth.setTouchPlayState(true, 41, 1);
    CHECK(p.play(1) == 41);
    CHECK(p.play(6000) == 44);
    p.synth.allNotesOff();
    CHECK(p.play(6000) == 48);
    p.synth.setTouchPlayState(false, 41, 1);
    CHECK(p.play(12000) == -1);
}

TEST_CASE("MPE arps preserve pressure and velocity across octave repeats and independent releases",
          "[engine][arpeggiator]") {
    Player p;
    p.params[ParamId::arpOctaves] = 1;
    p.synth.noteOn(49, .73f, 2);
    p.synth.noteOn(49, .44f, 3);
    p.synth.setNotePressure(49, .65f, 2);
    CHECK(p.play(1) == 49);
    const auto& v = p.synth.telemetry();
    CHECK(v.source[static_cast<std::size_t>(hx::ModSource::pressure)] == .65f);
    p.synth.allNotesOff(2);
    REQUIRE(p.play(6000) == 61);
    CHECK(v.source[static_cast<std::size_t>(hx::ModSource::vel)] == .44f);
    p.synth.setNotePressure(49, .56f, 3);
    CHECK(p.play(1) == 61);
    CHECK(v.source[static_cast<std::size_t>(hx::ModSource::pressure)] == .56f);
    p.synth.noteOff(49, 3);
    CHECK(p.play(1) == -1);
}

TEST_CASE("The sixteen displayed notes predict non-integer triplet attacks through tempo changes and seek",
          "[engine][arpeggiator]") {
    for (const int block : {37, 257}) {
        Player p;
        p.host.bpm = 172.;
        p.params[ParamId::arpMode] = 3.f;
        p.params[ParamId::arpRate] = 3.f;
        p.params[ParamId::arpOctaves] = 1.f;
        p.params[ParamId::arpGate] = 1.f;
        const auto picture = hx::Engine::arpExample(p.params);
        for (int note : {48, 55, 59, 62})
            p.synth.noteOn(note, .83f);
        REQUIRE(p.play(1) == picture.pitches[0]);
        int pos = 1;
        for (std::size_t i = 1; i < picture.pitches.size(); ++i) {
            const int onset = static_cast<int>(std::ceil(static_cast<double>(i) * 48000. * 60. / (3. * 172.)));
            CHECK(p.play(onset - pos, block) == picture.pitches[i - 1]);
            CHECK(p.play(1) == picture.pitches[i]);
            pos = onset + 1;
        }
        p.host.ppq = 0.;
        p.host.bpm = 120.;
        CHECK(p.play(4000, block) == 48);
        p.host.bpm = 240.;
        CHECK(p.play(2000, block) == 48);
        CHECK(p.play(1) == 55);
    }
}

TEST_CASE("Every arp step sounds once and on the host's beat while the tempo moves inside its blocks",
          "[engine][arpeggiator]") {
    constexpr int slice = 32, frames = 24 * 4096; // two seconds, in whole blocks of every size
    for (const TempoRamp host : hba::core::test::sweep<TempoRamp>({{120., 160., 0., 2.},
                                                                   {160., 120., 0., 2.},
                                                                   {120., 121., .537, 1.e-6},
                                                                   {174., 87., .537, 1.e-6},
                                                                   {87., 174., .537, 1.e-6}}))
        for (const int block : {64, 512, 2048, 4096}) {
            CAPTURE(host.from, host.to, block);
            Player p;
            p.params[ParamId::arpOctaves] = 3.f;
            p.synth.noteOn(48, .9f);
            p.synth.noteOn(55, .8f);
            const auto& arp = p.synth.telemetry().arp;
            constexpr std::array notes{48, 55, 60, 67, 72, 79, 84, 91};
            int sounded = 0;
            double late = 0.;
            for (int start = 0; start < frames; start += block) {
                const double at = host.ppq(start / 48000.), bpm = host.bpm(start / 48000.);
                for (int n = 0; n < block; n += slice) {
                    p.host = {bpm, at + bpm * n / (60. * 48000.), true, 4., 0., block / 48000.};
                    const int note = p.play(slice);
                    CHECK(arp.phase >= 0.f);
                    if (sounded && arp.step == (sounded - 1) % 8)
                        continue;
                    REQUIRE(arp.step == sounded % 8);
                    CHECK(note == notes[static_cast<std::size_t>(sounded % 8)]);
                    late = std::max(late, std::abs(host.ppq((start + n) / 48000.) - .25 * sounded));
                    ++sounded;
                }
            }
            CHECK(sounded == static_cast<int>(std::ceil(4. * host.ppq(frames / 48000.))));
            // A tempo that changes at once inside a block is played from the next one on.
            const double early = host.seconds < .01 ? std::abs(host.to - host.from) / 60. * block / 48000. : 0.;
            CHECK(late < .004 + early);
        }
}

TEST_CASE("A loop back and a jump ahead of a sixteenth restart the arp", "[engine][arpeggiator]") {
    for (const double jump : {-.25, .25}) {
        CAPTURE(jump);
        Player p;
        for (const int note : {60, 64, 67, 71})
            p.synth.noteOn(note, .8f);
        CHECK(p.play(6 * 6000 + 1) == 67);
        p.host.ppq += jump;
        CHECK(p.play(1) == 60);
        CHECK(p.play(6000) == 64);
    }
}

TEST_CASE("A loop of a sixteenth restarts the arp when the tempo falls with it", "[engine][arpeggiator]") {
    Player p;
    p.host = {174., 0., true, 4., 0., 512 / 48000.};
    for (const int note : {60, 64, 67, 71})
        p.synth.noteOn(note, .8f);
    CHECK(p.play(2 * 4138 + 1) == 67);
    p.host.ppq -= .25;
    p.host.bpm = 87.;
    CHECK(p.play(1) == 60);
    CHECK(p.play(8276) == 64);
}

TEST_CASE("A held touch chord ends with HOLD whatever a preset, Undo or A/B does to the arp and Voice in one block",
          "[engine][arpeggiator]") {
    for (const float arpAfter : {0.f, 1.f})
        for (const float voiceBefore : {0.f, 1.f, 2.f})
            for (const float voiceAfter : {0.f, 1.f, 2.f})
                for (const bool endsWithIt : {false, true}) {
                    INFO("arp on to " << arpAfter << ", Voice " << voiceBefore << " to " << voiceAfter
                                      << (endsWithIt ? ", HOLD off in the same block" : ""));
                    Player p;
                    const auto voicing = [&](float voice) { // the processor sets it before each block plays
                        p.params[ParamId::voiceMode] = voice;
                        p.synth.setVoicing(static_cast<hx::VoiceMode>(p.params.choice(ParamId::voiceMode)),
                                           static_cast<hx::GlideMode>(p.params.choice(ParamId::glideMode)));
                    };
                    voicing(voiceBefore);
                    p.synth.setTouchPlayState(true, 48, 1);
                    p.play(24000);
                    p.params[ParamId::arpMode] = arpAfter;
                    voicing(voiceAfter);
                    if (!endsWithIt) {
                        p.play(24000);
                        CHECK(p.synth.telemetry().activeVoices > 0);
                    }
                    p.synth.setTouchPlayState(false, 48, 1);
                    p.play(10 * 48000);
                    CHECK(p.synth.telemetry().activeVoices == 0);
                }
}

TEST_CASE("Arp off restores the player's held keys and cancels latch", "[engine][arpeggiator]") {
    Player p;
    p.params[ParamId::arpLatch] = 1.f;
    p.synth.noteOn(60, .9f);
    p.synth.noteOn(66, .8f);
    CHECK(p.play(1) == 60);
    p.synth.noteOff(60);
    p.params[ParamId::arpMode] = 0.f;
    CHECK(p.play(16000) == -1);
    CHECK(p.synth.telemetry().activeVoices == 1);
    p.synth.noteOff(66);
    p.params[ParamId::arpMode] = 1.f;
    p.play(1);
    CHECK(p.synth.telemetry().arp.length == 0);
}

TEST_CASE("A five-step velocity loop crosses a three-note chord, rests consume pitch and edits wait for attack",
          "[engine][arpeggiator][rhythm]") {
    Player p;
    const auto length = hx::findParam("arpLength");
    const auto rest = hx::findParam("arpStep2");
    const auto half = hx::findParam("arpStep3");
    const auto accent = hx::findParam("arpStep4");
    REQUIRE(length);
    REQUIRE(rest);
    REQUIRE(half);
    REQUIRE(accent);
    p.params[*length] = 4;
    p.params[*rest] = 0;
    p.params[*half] = 2;
    p.params[*accent] = 5;
    for (int n : {60, 64, 67})
        p.synth.noteOn(n, .875f, 2);
    const auto velocity = [&] { return p.synth.telemetry().source[static_cast<std::size_t>(hx::ModSource::vel)]; };
    REQUIRE(p.play(1) == 60);
    CHECK(velocity() == .875f);
    CHECK(p.play(6000, 173) == -1);
    CHECK(p.play(6000, 37) == 67);
    CHECK(velocity() == .4375f);
    CHECK(p.play(6000, 199) == 60);
    CHECK(p.play(2400) == 60); // the voice was still sounding, so the accent eases in
    CHECK(velocity() == Catch::Approx(1.f));
    p.params[*accent] = 0;
    CHECK(p.play(1) == 60);
    CHECK(p.play(3599) == 64);
    CHECK(p.play(6000) == 67);
    CHECK(p.play(6000) == -1);
    CHECK(p.play(6000) == 64);
    CHECK(p.play(6000) == -1);
    p.host.ppq = 0.;
    CHECK(p.play(1) == 60);
    CHECK(p.play(6000) == -1);
}

TEST_CASE("The preview predicts every pitch and rest through independent wraps of the chord and rhythm",
          "[engine][arpeggiator][rhythm]") {
    Player p;
    p.params[ParamId::arpLength] = 6;
    p.params[ParamId::arpStep2] = 0;
    p.params[ParamId::arpStep4] = 2;
    p.params[ParamId::arpStep6] = 0;
    for (int pitch : {48, 55, 59, 62})
        p.synth.noteOn(pitch, .8f);
    auto picture = hx::Engine::arpExample(p.params);
    for (int time = 0; time < 39; ++time) {
        const int note = p.play(time ? 6000 : 1, 411);
        const auto& a = p.synth.telemetry().arp;
        const auto column = time % hx::ArpReport::columns;
        if (column == 0 && time)
            picture = a;
        CHECK(a.column == column);
        CHECK(a.beat == time % 7);
        CHECK(picture.velocityAt(column, p.params) == a.velocity);
        CHECK(note == (a.velocity ? picture.pitches[static_cast<std::size_t>(column)] : -1));
    }
}
