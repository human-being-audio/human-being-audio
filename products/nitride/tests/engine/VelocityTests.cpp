// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What a note of another velocity does to a voice that is already sounding, and to one that is not.
#include "hl/engine.h"

#include <hba/dsp/crossover.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace {

using P = hl::ParamId;
using hl::VoiceMode;

struct Played {
    static constexpr int kBlock = 96;

    explicit Played(VoiceMode mode) {
        // A dark, steady voice, so what is heard high above it as a note takes it over is a click.
        params[P::ampAttack] = 1.0f;
        params[P::ampSustain] = 1.0f;
        params[P::ampRelease] = 20.0f;
        params[P::fltAttack] = 1.0f;
        params[P::fltSustain] = 1.0f;
        params[P::filt1Cutoff] = 250.0f;
        params[P::filt1Res] = 0.0f;
        params[P::filt1KeyTrack] = 0.0f;
        params[P::filt1EnvAmt] = 0.0f;
        params[P::filt2Model] = 0.0f;
        params[P::driveMode] = 0.0f;
        params[P::driveAmt] = 0.0f;
        params[P::velToAmp] = 0.0f;
        params[P::velToFilt] = 0.0f;
        params[P::subLevel] = 0.0f;
        params[P::chorusMix] = 0.0f;
        params[P::phaserMix] = 0.0f;
        params[P::echoMix] = 0.0f;
        params[P::limit] = 0.0f;
        params[P::quality] = 0.0f;
        params[P::strikeLevel] = 0.0f;
        params[P::oscBFmAmt] = 0.0f;
        params[P::voiceMode] = static_cast<float>(mode);
        engine.prepare(48000.0, kBlock);
        engine.setRoutes({});
        engine.setVoicing(mode, hl::GlideMode::legato);
    }

    void run(int samples) {
        std::array<float, kBlock> l{}, r{};
        for (int n = 0; n < samples; n += kBlock) {
            engine.process(params, {}, {}, l.data(), r.data(), kBlock);
            out.insert(out.end(), l.begin(), l.end());
        }
    }

    hl::Engine engine;
    hl::Params params;
    std::vector<float> out;
};

// What is above 5.5 kHz in the 20 ms from `at`, against the note before it, in dB.
double clickDb(const std::vector<float>& out, int at) {
    const auto high = hba::dsp::butterworth(5500.0, 48000.0);
    hba::dsp::Lr4Highpass first, second;
    double click = 0.0, sound = 0.0;
    for (int i = 0; i < at + 960; ++i) {
        const double x = out[static_cast<std::size_t>(i)];
        const double y = second.process(high, first.process(high, x));
        if (i >= at)
            click = std::max(click, std::abs(y));
        else if (i >= at - 2400)
            sound = std::max(sound, std::abs(x));
    }
    return 20.0 * std::log10(std::max(click, 1.0e-12) / sound);
}

} // namespace

TEST_CASE("A voice carried on by a note of another velocity eases to it", "[engine][velocity]") {
    constexpr int kPress = 12000, kReturn = 21600;
    for (const auto mode : {VoiceMode::legato, VoiceMode::mono, VoiceMode::poly})
        for (const P depth : {P::velToAmp, P::velToFilt}) {
            // A second key over a held one, each on its own MPE channel, then back to the held one. Poly takes the
            // same key again on the voice it sounds on.
            const auto take = [&](float held, float next) {
                Played play(mode);
                play.params[depth] = 1.0f;
                play.engine.noteOn(45, held, 2);
                play.run(kPress);
                const int channel = mode == VoiceMode::poly ? 2 : 3;
                play.engine.noteOn(mode == VoiceMode::poly ? 45 : 47, next, channel);
                play.run(kReturn - kPress);
                if (mode != VoiceMode::poly)
                    play.engine.noteOff(47, channel);
                play.run(4800);
                return play.out;
            };
            const auto same = take(1.0f, 1.0f);
            const double press = clickDb(take(1.0f, 0.1f), kPress), back = clickDb(take(0.1f, 1.0f), kReturn);
            CAPTURE(static_cast<int>(mode), static_cast<int>(depth), press, clickDb(same, kPress), back,
                    clickDb(same, kReturn));
            const double limit = depth == P::velToAmp ? -50.0 : -70.0;
            CHECK(press < limit);
            if (mode != VoiceMode::poly)
                CHECK(back < limit);
        }
}

TEST_CASE("A fresh note starts at its own velocity, whatever the last one's was", "[engine][velocity]") {
    for (const auto mode : {VoiceMode::legato, VoiceMode::mono, VoiceMode::poly}) {
        const auto after = [&](float last) {
            Played play(mode);
            play.engine.noteOn(45, last);
            play.run(4800);
            play.engine.noteOff(45);
            play.run(48000);
            play.out.clear();
            play.engine.noteOn(45, 0.3f);
            play.run(480);
            return play.out;
        };
        const auto loud = after(1.0f), same = after(0.3f);
        double apart = 0.0, sound = 0.0;
        for (std::size_t i = 0; i < loud.size(); ++i) {
            apart = std::max(apart, std::abs(static_cast<double>(loud[i]) - same[i]));
            sound = std::max(sound, std::abs(static_cast<double>(same[i])));
        }
        CAPTURE(static_cast<int>(mode));
        REQUIRE(sound > 1.0e-3);
        CHECK(apart < 1.0e-6);
    }
}

TEST_CASE("Velocity as a source eases with the voice a note carries on", "[engine][velocity][modulation]") {
    const auto source = [](const Played& play) {
        return play.engine.telemetry().source[static_cast<std::size_t>(hl::ModSource::vel)];
    };
    Played play(VoiceMode::legato);
    play.engine.noteOn(45, 1.0f);
    play.run(4800);
    CHECK(source(play) == 1.0f);
    play.engine.noteOn(47, 0.1f);
    float before = source(play), most = 0.0f;
    for (int i = 0; i < 50; ++i) {
        play.run(Played::kBlock);
        most = std::max(most, before - source(play));
        before = source(play);
    }
    CHECK(most < 0.5f);
    CHECK(before == Catch::Approx(0.1f));
}

TEST_CASE("A ringing strike keeps the velocity it was struck with", "[engine][velocity]") {
    // The burst alone follows velocity here: once the second note lands, what is left is what that note did to it.
    const auto take = [](VoiceMode mode, float next) {
        Played play(mode);
        play.params[P::strikeMode] = 0.0f; // Mallet
        play.params[P::strikeLevel] = 0.85f;
        play.params[P::strikeDecay] = 500.0f;
        play.params[P::filt1Cutoff] = 8000.0f;
        play.engine.noteOn(45, 1.0f);
        play.run(4800);
        play.out.clear();
        play.engine.noteOn(47, next);
        play.run(4800);
        return play.out;
    };
    const auto apart = [&](VoiceMode mode) {
        const auto loud = take(mode, 1.0f), soft = take(mode, 0.1f);
        double most = 0.0;
        for (std::size_t i = 0; i < loud.size(); ++i)
            most = std::max(most, std::abs(static_cast<double>(loud[i]) - soft[i]));
        return most;
    };
    CHECK(apart(VoiceMode::legato) < 1.0e-6);
    CHECK(apart(VoiceMode::mono) > 1.0e-2);
}
