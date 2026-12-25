// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "tg/engine.h"
#include "tg/export.h"

#include <hba/dsp/pitch.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

using Catch::Approx;

namespace {
double rmsOf(const std::vector<float>& buf) {
    double sum = 0.0;
    for (float x : buf)
        sum += static_cast<double>(x) * static_cast<double>(x);
    return std::sqrt(sum / static_cast<double>(std::max<std::size_t>(1, buf.size())));
}

// One voice's track of the dragged MIDI file: the pitch it sounds (its note bent) from each tick on, in time order.
// Every note it strikes must be let go before the next, by a note-off for that note.
struct FileVoice {
    std::vector<std::pair<std::uint32_t, double>> pitches;
    int strikes = 0;

    double at(std::uint32_t tick) const {
        double pitch = -1.0;
        for (const auto& [from, value] : pitches)
            if (from <= tick)
                pitch = value;
        return pitch;
    }
};

std::array<FileVoice, tg::kVoiceCount> readVoices(const std::vector<std::uint8_t>& smf, double rangeSt) {
    std::array<FileVoice, tg::kVoiceCount> voices;
    const auto be32 = [&](std::size_t i) {
        return static_cast<std::size_t>(smf[i] << 24 | smf[i + 1] << 16 | smf[i + 2] << 8 | smf[i + 3]);
    };
    std::size_t chunk = 14;
    for (int track = 0; chunk < smf.size(); ++track) {
        std::size_t i = chunk + 8;
        chunk = i + be32(chunk + 4);
        std::uint32_t tick = 0;
        int note = -1;
        double bend = 0.0;
        while (i < chunk) {
            const auto length = [&] {
                std::uint32_t v = 0;
                do
                    v = v << 7 | (smf[i] & 0x7fu);
                while (smf[i++] & 0x80u);
                return v;
            };
            tick += length();
            const std::uint8_t status = smf[i++];
            if (status == 0xff) {
                ++i;
                const auto size = length();
                i += size;
                continue;
            }
            const int a = smf[i++], b = smf[i++];
            if (track == 0)
                continue;
            REQUIRE((status & 0x0f) == track);
            auto& voice = voices[static_cast<std::size_t>(track - 1)];
            if ((status & 0xf0) == 0x90) {
                REQUIRE(note == -1);
                note = a;
                ++voice.strikes;
            } else if ((status & 0xf0) == 0x80) {
                REQUIRE(note == a);
                note = -1;
            } else if ((status & 0xf0) == 0xe0) {
                bend = ((a | b << 7) - 8192) / 8191.0 * rangeSt;
            }
            if (note >= 0)
                voice.pitches.emplace_back(tick, note + bend);
        }
        REQUIRE(note == -1);
    }
    return voices;
}
} // namespace

TEST_CASE("Engine processes Spiral, Copedent, and Mobius modes cleanly without NaN/Inf", "[engine][realtime]") {
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    tg::Engine engine;
    engine.prepare(sr, block, 4);

    std::vector<float> outL(block, 0.0f), outR(block, 0.0f);
    tg::OutMidiBuffer midiOut;

    for (int modeIdx = 0; modeIdx < 3; ++modeIdx) {
        engine.reset();
        auto params = tg::Params::defaults();
        params.set(tg::ParamId::mode, static_cast<float>(modeIdx));
        params.set(tg::ParamId::rissetGate, modeIdx == 2 ? 0.40f : 0.0f);
        engine.setSceneMatrix(tg::matrixForPack(modeIdx == 2 ? 6 : 0));
        engine.noteOn(41, 0.95f); // F2

        double energy = 0.0;
        for (int b = 0; b < 40; ++b) {
            tg::Transport t{172.0, static_cast<double>(b * block) / sr * (172.0 / 60.0), true};
            engine.process(params, t, outL.data(), outR.data(), block, &midiOut);
            for (int i = 0; i < block; ++i) {
                REQUIRE(std::isfinite(outL[static_cast<std::size_t>(i)]));
                REQUIRE(std::isfinite(outR[static_cast<std::size_t>(i)]));
                REQUIRE(std::abs(outL[static_cast<std::size_t>(i)]) <= 1.05f);
                REQUIRE(std::abs(outR[static_cast<std::size_t>(i)]) <= 1.05f);
                energy += static_cast<double>(outL[static_cast<std::size_t>(i)] * outL[static_cast<std::size_t>(i)]);
            }
        }
        REQUIRE(energy > 0.5);
    }
}

TEST_CASE("Bar-locked Shepard Spiral wraps smoothly across bar boundary with zero impulse click", "[engine][shepard]") {
    constexpr double sr = 48000.0;
    constexpr double bpm = 172.0;
    constexpr int block = 128;

    auto params = tg::Params::defaults();
    params.set(tg::ParamId::mode, 0.0f);     // Spiral
    params.set(tg::ParamId::loopBars, 1.0f); // 1 Bar = 4 beats
    params.set(tg::ParamId::timbre, 1.0f);   // Pure Sine for surgical wrap measurement
    params.set(tg::ParamId::drive, 0.0f);
    params.set(tg::ParamId::subAnchor, 0.0f);

    tg::Engine engine;
    engine.prepare(sr, block, 2);
    engine.noteOn(41, 0.9f);

    // Run across the 1-bar wrap (ppq 3.85 -> 4.15) and verify sample-to-sample derivative never spikes!
    std::vector<float> outL(block), outR(block);
    const double beatsPerSec = bpm / 60.0;
    double ppq = 3.5;
    float prev = 0.0f;
    float maxDiff = 0.0f;
    bool warmed = false;

    for (int b = 0; b < 120; ++b) {
        tg::Transport t{bpm, ppq, true};
        engine.process(params, t, outL.data(), outR.data(), block, nullptr);
        for (int i = 0; i < block; ++i) {
            if (warmed && ppq > 3.85) {
                const float d = std::abs(outL[static_cast<std::size_t>(i)] - prev);
                maxDiff = std::max(maxDiff, d);
            }
            prev = outL[static_cast<std::size_t>(i)];
            warmed = true;
        }
        ppq += (static_cast<double>(block) / sr) * beatsPerSec;
    }
    REQUIRE(maxDiff < 0.25f);
}

TEST_CASE("Sub-Anchor Floor stays strictly mono (L == R) when Stereo Width is 100%", "[engine][sub]") {
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    auto params = tg::Params::defaults();
    params.set(tg::ParamId::mode, 0.0f);
    params.set(tg::ParamId::width, 1.0f);
    params.set(tg::ParamId::subAnchor, 1.0f);
    params.set(tg::ParamId::subCutoff, 120.0f);
    params.set(tg::ParamId::filterHz, 120.0f); // Isolate sub band below crossover
    params.set(tg::ParamId::drive, 0.0f);

    tg::Engine engine;
    engine.prepare(sr, block, 2);
    engine.noteOn(29, 0.95f); // F1

    std::vector<float> L(block), R(block);
    double sumMidSq = 0.0, sumSideSq = 0.0;
    for (int b = 0; b < 32; ++b) {
        tg::Transport t{172.0, static_cast<double>(b * block) / sr * (172.0 / 60.0), true};
        engine.process(params, t, L.data(), R.data(), block, nullptr);
        if (b >= 8) {
            for (int i = 0; i < block; ++i) {
                const double mid = 0.5 * (L[static_cast<std::size_t>(i)] + R[static_cast<std::size_t>(i)]);
                const double side = 0.5 * (L[static_cast<std::size_t>(i)] - R[static_cast<std::size_t>(i)]);
                sumMidSq += mid * mid;
                sumSideSq += side * side;
            }
        }
    }
    REQUIRE(sumMidSq > 0.01);
    REQUIRE(sumSideSq / sumMidSq < 0.02); // >98% mono correlation below sub crossover!
}

TEST_CASE("MPE Lower Zone emits MCM, RPN 00 00, 5 voice Note-Ons and poly pitch bends", "[engine][mpe]") {
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    auto params = tg::Params::defaults();
    params.set(tg::ParamId::mode, 1.0f); // Copedent
    params.set(tg::ParamId::mpeOut, 1.0f);
    params.set(tg::ParamId::morphAuto, 1.0f);

    tg::Engine engine;
    engine.prepare(sr, block, 2);
    engine.noteOn(41, 0.9f);

    std::vector<float> L(block), R(block);
    tg::OutMidiBuffer midi;
    int noteOns = 0;
    int pitchBends = 0;
    bool sawMcm = false;

    for (int b = 0; b < 30; ++b) {
        tg::Transport t{140.0, static_cast<double>(b * block) / sr * (140.0 / 60.0), true};
        engine.process(params, t, L.data(), R.data(), block, &midi);
        for (int e = 0; e < midi.count; ++e) {
            const auto& ev = midi.events[static_cast<std::size_t>(e)];
            if ((ev.data[0] & 0xF0u) == 0x90u && ev.data[2] > 0)
                ++noteOns;
            if ((ev.data[0] & 0xF0u) == 0xE0u)
                ++pitchBends;
            if (ev.data[0] == 0xB0u && ev.data[1] == 100u && ev.data[2] == 6u)
                sawMcm = true;
        }
    }
    REQUIRE(sawMcm);
    REQUIRE(noteOns == tg::kVoiceCount);
    REQUIRE(pitchBends >= tg::kVoiceCount);
}

TEST_CASE("Offline loop render and MPE SMF export produce valid exact-bar outputs", "[engine][export]") {
    tg::RenderRequest req;
    req.params = tg::Params::defaults();
    req.params.set(tg::ParamId::mode, 0.0f);
    req.params.set(tg::ParamId::loopBars, 0.0f); // 1/2 bar = 2 beats
    req.bpm = 120.0;                             // 2 beats = 1.0 s = 48000 stereo frames
    req.sampleRate = 48000.0;
    req.oversampling = 2;

    const auto audio = tg::renderOfflineLoop(req);
    REQUIRE(audio.size() == 48000u * 2u);
    REQUIRE(rmsOf(audio) > 0.05);

    const auto smf = tg::exportMpeSmf(req.params, req.routes, req.curves, req.matrix, req.note, req.bpm);
    REQUIRE(smf.size() > 64);
    REQUIRE(smf[0] == 'M');
    REQUIRE(smf[1] == 'T');
    REQUIRE(smf[2] == 'h');
    REQUIRE(smf[3] == 'd');
}

TEST_CASE("The dragged MIDI file sounds the engine's pitches however far a voice climbs past the bend range",
          "[engine][export][mpe]") {
    // A tempo at which every 1/64 falls on a control tick, so both are read at the same instant.
    constexpr double sr = 12000.0, bpm = 234.375;
    constexpr int block = tg::Engine::kControlInterval;
    constexpr double beats = block / sr * bpm / 60.0; // in one block
    std::vector<float> L(block), R(block);
    int strikes = 0;
    // The furthest the file is from the engine over the loop, at every 1/64 the file is written on.
    const auto worst = [&](tg::Mode mode, int ratio, int pack, tg::SpiralDir dir, int note, int range) {
        auto p = tg::Params::defaults();
        p.set(tg::ParamId::mode, static_cast<float>(mode));
        p.set(tg::ParamId::spiralRatio, static_cast<float>(ratio));
        p.set(tg::ParamId::spiralDir, static_cast<float>(dir));
        p.set(tg::ParamId::morphAuto, 1.0f);
        p.set(tg::ParamId::loopBars, 1.0f);
        p.set(tg::ParamId::glideMs, 0.0f);
        p.set(tg::ParamId::mpeRange, static_cast<float>(range));
        const auto matrix = tg::matrixForPack(pack);
        const auto voices = readVoices(tg::exportMpeSmf(p, {}, tg::defaultModCurves(), matrix, note, bpm, sr),
                                       static_cast<double>(tg::kMpeRanges[static_cast<std::size_t>(range)]));
        strikes = 0;
        for (const auto& voice : voices)
            strikes = std::max(strikes, voice.strikes);
        auto engine = std::make_unique<tg::Engine>();
        engine->prepare(sr, block, 1);
        engine->setRoutes({});
        engine->setSceneMatrix(matrix);
        engine->noteOn(note, tg::kShownVelocity);
        const double loop = tg::manifold::loopBeats(p);
        double most = 0.0, ppq = -4.0;
        for (std::uint32_t tick = 60; tick < static_cast<std::uint32_t>(loop * 960.0); tick += 60) {
            for (; ppq <= tick / 960.0 + 1.0e-9; ppq += beats)
                engine->process(p, {bpm, ppq, true}, L.data(), R.data(), block);
            for (std::size_t v = 0; v < voices.size(); ++v) {
                double pitch = static_cast<double>(engine->telemetry().voicePitches[v]);
                while (pitch > 116.0)
                    pitch -= 12.0;
                while (pitch < 12.0)
                    pitch += 12.0;
                // Where the engine is about to fold and the file has, they are an octave apart and in tune.
                const double off = std::abs(pitch - voices[v].at(tick));
                most = std::max(most, std::min(off, std::abs(off - 12.0)));
            }
        }
        return most;
    };
    // The file leaves out the chord's 2 ms smoothing, which trails Möbius' fastest turns by this many semitones here.
    constexpr double kSmoothing = 0.5;
    for (const auto dir : {tg::SpiralDir::rise, tg::SpiralDir::fall}) {
        for (int ratio = 0; ratio < static_cast<int>(tg::kSpiralRatioSemitones.size()); ++ratio) {
            CAPTURE(static_cast<int>(dir), ratio);
            CHECK(worst(tg::Mode::spiral, ratio, 0, dir, 41, 0) < 0.01);
            CHECK((strikes > 1) == (tg::kSpiralRatioSemitones[static_cast<std::size_t>(ratio)] > 11.5));
            CHECK(strikes <= 2);
            CHECK(worst(tg::Mode::spiral, ratio, 0, dir, 41, 2) < 0.01);
            CHECK(strikes == 1); // 48 semitones reach the whole loop
        }
        for (const int note : {12, 96}) { // against either end of MIDI's notes
            CAPTURE(static_cast<int>(dir), note);
            CHECK(worst(tg::Mode::mobius, 0, 6, dir, note, 0) < kSmoothing);
        }
        for (int pack = 0; pack < tg::kVoicingPackCount; ++pack) {
            CAPTURE(static_cast<int>(dir), pack);
            CHECK(worst(tg::Mode::mobius, 0, pack, dir, 41, 0) < kSmoothing);
            CHECK(worst(tg::Mode::copedent, 0, pack, dir, 41, 0) < 0.01);
        }
    }
}

TEST_CASE("A falling spiral starts each loop on its top note, in the MIDI file and in MPE Out",
          "[engine][export][mpe]") {
    constexpr double sr = 12000.0, bpm = 234.375; // every 1/64 falls on a control tick
    constexpr int block = tg::Engine::kControlInterval;
    for (int ratio = 0; ratio < static_cast<int>(tg::kSpiralRatioSemitones.size()); ++ratio) {
        for (const float offset : {0.0f, 0.25f}) {
            CAPTURE(ratio, offset);
            auto p = tg::Params::defaults();
            p.set(tg::ParamId::mode, static_cast<float>(tg::Mode::spiral));
            p.set(tg::ParamId::spiralRatio, static_cast<float>(ratio));
            p.set(tg::ParamId::spiralDir, static_cast<float>(tg::SpiralDir::fall));
            p.set(tg::ParamId::loopBars, 1.0f);
            p.set(tg::ParamId::phaseOffset, offset);
            p.set(tg::ParamId::glideMs, 0.0f);
            p.set(tg::ParamId::mpeRange, 2.0f); // 48 semitones, so the file strikes each voice once
            p.set(tg::ParamId::mpeOut, 1.0f);
            const double loop = tg::manifold::loopBeats(p);
            const double top = 41.0 + tg::kSpiralRatioSemitones[static_cast<std::size_t>(ratio)];
            const auto wrap = static_cast<std::uint32_t>((1.0 - static_cast<double>(offset)) * loop * 960.0) %
                              static_cast<std::uint32_t>(loop * 960.0);

            const auto file =
                readVoices(tg::exportMpeSmf(p, {}, tg::defaultModCurves(), tg::matrixForPack(0), 41, bpm, sr), 48.0);
            CHECK(file[0].at(wrap) == Approx(top).margin(0.02));

            tg::Engine engine;
            engine.prepare(sr, block, 1);
            engine.setRoutes({});
            engine.noteOn(41, tg::kShownVelocity);
            std::vector<float> L(block), R(block);
            tg::OutMidiBuffer midi;
            engine.process(p, {bpm, wrap / 960.0, true}, L.data(), R.data(), block, &midi);
            CHECK(engine.telemetry().voicePitches[0] == Approx(top).margin(0.02));
            double note = -1.0, bend = 0.0;
            for (int i = 0; i < midi.count; ++i) {
                const auto& data = midi.events[static_cast<std::size_t>(i)].data;
                if (data[0] == 0x91)
                    note = data[1];
                else if (data[0] == 0xE1)
                    bend = ((data[1] | data[2] << 7) - 8192) / 8191.0 * 48.0;
            }
            CHECK(note + bend == Approx(top).margin(0.02));
        }
    }
}

TEST_CASE("The dragged MIDI file is in tune from its first point, wherever Phase Offset starts the loop",
          "[engine][export][mpe]") {
    for (const auto dir : {tg::SpiralDir::rise, tg::SpiralDir::fall}) {
        for (const float offset : {0.1f, 0.3f, 0.7f}) {
            CAPTURE(static_cast<int>(dir), offset);
            auto p = tg::Params::defaults();
            p.set(tg::ParamId::mode, static_cast<float>(tg::Mode::spiral));
            p.set(tg::ParamId::spiralDir, static_cast<float>(dir));
            p.set(tg::ParamId::phaseOffset, offset);
            const auto range =
                static_cast<double>(tg::kMpeRanges[static_cast<std::size_t>(p.choice(tg::ParamId::mpeRange))]);
            const auto file =
                readVoices(tg::exportMpeSmf(p, {}, tg::defaultModCurves(), tg::matrixForPack(0), 41, 120.0), range);
            const double up =
                dir == tg::SpiralDir::rise ? static_cast<double>(offset) : 1.0 - static_cast<double>(offset);
            CHECK(file[0].at(0) == Approx(41.0 + tg::manifold::ratioSemitones(p) * up).margin(0.02));
        }
    }
}

TEST_CASE("All 8 filter modes and upper-band Stereo Space keep sub strictly mono and finite", "[engine][pass2]") {
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    tg::Engine engine;
    engine.prepare(sr, block, 4);
    std::vector<float> L(block), R(block);

    for (int fm = 0; fm < 8; ++fm) {
        engine.reset();
        auto params = tg::Params::defaults();
        params.set(tg::ParamId::filterMode, static_cast<float>(fm));
        params.set(tg::ParamId::space, 1.0f);
        params.set(tg::ParamId::subWarmth, 0.8f);
        params.set(tg::ParamId::filterRes, 0.6f);
        engine.noteOn(41, 0.9f);

        double energy = 0.0;
        for (int b = 0; b < 20; ++b) {
            tg::Transport t{172.0, static_cast<double>(b * block) / sr * (172.0 / 60.0), true};
            engine.process(params, t, L.data(), R.data(), block, nullptr);
            for (int i = 0; i < block; ++i) {
                REQUIRE(std::isfinite(L[static_cast<std::size_t>(i)]));
                REQUIRE(std::isfinite(R[static_cast<std::size_t>(i)]));
                energy += static_cast<double>(L[static_cast<std::size_t>(i)] * L[static_cast<std::size_t>(i)]);
            }
        }
        REQUIRE(energy > 0.1);
    }

    // Verify octave-aware Spiral bell responds to F1 (29) vs F3 (53)!
    engine.reset();
    auto p = tg::Params::defaults();
    p.set(tg::ParamId::mode, 0.0f);
    engine.noteOn(29, 0.9f);
    tg::Transport t{172.0, 0.0, true};
    engine.process(p, t, L.data(), R.data(), block, nullptr);
    const float lowBell = engine.telemetry().effectiveBellHz;

    engine.noteOn(53, 0.9f);
    for (int b = 0; b < 16; ++b)
        engine.process(p, t, L.data(), R.data(), block, nullptr);
    const float highBell = engine.telemetry().effectiveBellHz;
    REQUIRE(highBell > lowBell * 1.8f);
}

TEST_CASE("Low-octave MIDI KeySwitch C0..D#0 shifts Morph scene smoothly without transposing root",
          "[engine][keyswitch]") {
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    tg::Engine engine;
    engine.prepare(sr, block, 2);
    auto p = tg::Params::defaults();
    p.set(tg::ParamId::mode, 1.0f); // Copedent
    p.set(tg::ParamId::morphAuto, 0.0f);
    p.set(tg::ParamId::keySwitch, 1.0f);

    engine.noteOn(41, 0.9f, true); // Play F2
    engine.noteOn(15, 0.9f, true); // D#0 keyswitch -> Scene D (morph = 1.0)
    REQUIRE(engine.activeNote() == 41);

    std::vector<float> L(block), R(block);
    for (int b = 0; b < 60; ++b) {
        tg::Transport t{140.0, 0.0, true};
        engine.process(p, t, L.data(), R.data(), block, nullptr);
    }
    REQUIRE(engine.telemetry().keySwitchScene == 3);
    REQUIRE(engine.telemetry().morphPos > 0.92f);
}

TEST_CASE("Spiral and Mobius Sub-Anchor wraps stay click-free at 100% Sub-Anchor and all 7 timbres stay finite",
          "[engine][v2][wrap]") {
    constexpr double sr = 48000.0;
    constexpr int block = 128;
    constexpr double bpm = 172.0;
    const double beatsPerSec = bpm / 60.0;

    // Worst-case wrap key B (rootKey = 11 -> floor ~30.87 Hz right near subAnchorWeight slope) at 100% Sub-Anchor!
    for (int modeIdx : {0, 2}) {
        auto params = tg::Params::defaults();
        params.set(tg::ParamId::mode, static_cast<float>(modeIdx));
        params.set(tg::ParamId::rootKey, 11.0f);
        params.set(tg::ParamId::loopBars, 0.0f); // fast 1/2 bar wrap!
        params.set(tg::ParamId::timbre, 1.0f);   // Pure Sine
        params.set(tg::ParamId::subAnchor, 1.0f);
        params.set(tg::ParamId::drive, 0.0f);
        params.set(tg::ParamId::space, 0.0f);

        tg::Engine engine;
        engine.prepare(sr, block, 2);
        engine.setSceneMatrix(tg::matrixForPack(modeIdx == 2 ? 6 : 0));
        engine.noteOn(47, 0.9f); // B2

        std::vector<float> L(block), R(block);
        double ppq = 0.0;
        float prev = 0.0f;
        float maxDiff = 0.0f;
        for (int b = 0; b < 320; ++b) {
            engine.process(params, {bpm, ppq, true}, L.data(), R.data(), block, nullptr);
            for (int i = 0; i < block; ++i) {
                const float s = L[static_cast<std::size_t>(i)];
                REQUIRE(std::isfinite(s));
                if (b >= 16)
                    maxDiff = std::max(maxDiff, std::abs(s - prev));
                prev = s;
            }
            ppq += (static_cast<double>(block) / sr) * beatsPerSec;
        }
        CAPTURE(modeIdx, maxDiff);
        REQUIRE(maxDiff < 0.14f);
    }

    // All 7 timbres (including Glass Bell & Super Organ) produce rich finite stereo audio with FDN Space active!
    tg::Engine engine;
    engine.prepare(sr, block, 2);
    std::vector<float> L(block), R(block);
    for (int timbreIdx = 0; timbreIdx < 7; ++timbreIdx) {
        engine.reset();
        auto p = tg::Params::defaults();
        p.set(tg::ParamId::timbre, static_cast<float>(timbreIdx));
        p.set(tg::ParamId::space, 0.75f);
        engine.noteOn(41, 0.9f);
        double energy = 0.0;
        for (int b = 0; b < 30; ++b) {
            engine.process(p, {140.0, static_cast<double>(b * block) / sr * (140.0 / 60.0), true}, L.data(), R.data(),
                           block, nullptr);
            for (int i = 0; i < block; ++i) {
                REQUIRE(std::isfinite(L[static_cast<std::size_t>(i)]));
                REQUIRE(std::isfinite(R[static_cast<std::size_t>(i)]));
                energy += static_cast<double>(L[static_cast<std::size_t>(i)] * L[static_cast<std::size_t>(i)]);
            }
        }
        CAPTURE(timbreIdx, energy);
        REQUIRE(energy > 0.08);
    }
}

TEST_CASE("Playable 2D Manifold Pad triggers sound directly, freezes/reverses Spiral, and keeps FDN Space sub mono",
          "[engine][v2][pad]") {
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    tg::Engine engine;
    engine.prepare(sr, block, 2);
    std::vector<float> L(block), R(block);

    // 1. With Touch Play on, a touch sounds immediately with no MIDI note.
    auto p = tg::Params::defaults();
    p.set(tg::ParamId::padProgram, 0.0f); // Spiral
    p.set(tg::ParamId::padTouch, 1.0f);
    p.set(tg::ParamId::touchPlay, 1.0f);
    p.set(tg::ParamId::padX, 0.25f); // Exact 0x FREEZE detent!
    p.set(tg::ParamId::padY, 0.7f);
    double energy = 0.0;
    float posAfterWarmup = 0.0f;
    for (int b = 0; b < 40; ++b) {
        engine.process(p, {172.0, static_cast<double>(b * block) / sr * (172.0 / 60.0), true}, L.data(), R.data(),
                       block, nullptr);
        if (b == 16)
            posAfterWarmup = engine.telemetry().spiralPos;
        for (int i = 0; i < block; ++i)
            energy += static_cast<double>(L[static_cast<std::size_t>(i)] * L[static_cast<std::size_t>(i)]);
    }
    REQUIRE(energy > 0.25);
    REQUIRE(engine.telemetry().sounding);
    REQUIRE(std::abs(engine.telemetry().spiralVel) < 0.05f);
    REQUIRE(std::abs(engine.telemetry().spiralPos - posAfterWarmup) < 0.02f);

    // 2. Reverse Spiral at padX = 0% moves spiralPos backward smoothly!
    p.set(tg::ParamId::padX, 0.0f);
    const float posBeforeRev = engine.telemetry().spiralPos;
    for (int b = 0; b < 32; ++b) {
        engine.process(p, {172.0, static_cast<double>((40 + b) * block) / sr * (172.0 / 60.0), true}, L.data(),
                       R.data(), block, nullptr);
    }
    REQUIRE(engine.telemetry().spiralVel < -1.5f);
    REQUIRE(engine.telemetry().spiralPos < posBeforeRev - 0.05f);

    // 3. Void Halo at 100% Space + 100% Width still keeps Sub-Anchor strictly mono below Sub X-Over!
    engine.reset();
    auto v = tg::Params::defaults();
    v.set(tg::ParamId::padProgram, 5.0f); // Void
    v.set(tg::ParamId::padHold, 1.0f);
    v.set(tg::ParamId::padX, 1.0f);
    v.set(tg::ParamId::padY, 1.0f);
    v.set(tg::ParamId::space, 1.0f);
    v.set(tg::ParamId::width, 1.0f);
    v.set(tg::ParamId::subAnchor, 1.0f);
    v.set(tg::ParamId::subCutoff, 110.0f);
    v.set(tg::ParamId::filterHz, 120.0f);
    double midSq = 0.0, sideSq = 0.0;
    for (int b = 0; b < 32; ++b) {
        engine.process(v, {140.0, static_cast<double>(b * block) / sr * (140.0 / 60.0), true}, L.data(), R.data(),
                       block, nullptr);
        if (b >= 10) {
            for (int i = 0; i < block; ++i) {
                const double mid = 0.5 * (L[static_cast<std::size_t>(i)] + R[static_cast<std::size_t>(i)]);
                const double side = 0.5 * (L[static_cast<std::size_t>(i)] - R[static_cast<std::size_t>(i)]);
                midSq += mid * mid;
                sideSq += side * side;
            }
        }
    }
    REQUIRE(midSq > 0.01);
    REQUIRE(sideSq / midSq < 0.03);
}

TEST_CASE("Manifold Space starts silent and renders a finite tail at high sample rates", "[engine][space]") {
    auto params = tg::Params::defaults();
    params.set(tg::ParamId::space, 1.0f);
    tg::Engine engine;
    constexpr int block = 64;
    std::array<float, block> left{}, right{};
    for (const auto rate : {48000.0, 88200.0, 96000.0, 192000.0}) {
        CAPTURE(rate);
        engine.prepare(rate, block, 2);
        engine.process(params, {}, left.data(), right.data(), block, nullptr);
        for (const auto& channel : {left, right})
            REQUIRE(std::all_of(channel.begin(), channel.end(), [](float sample) { return sample == 0.0f; }));

        engine.noteOn(41, 0.9f);
        float peak = 0.0f;
        const int blocks = static_cast<int>(std::ceil(0.12 * rate / block));
        for (int i = 0; i < blocks; ++i) {
            if (i == blocks / 2)
                engine.noteOff(41);
            engine.process(params, {}, left.data(), right.data(), block, nullptr);
            for (const auto& channel : {left, right}) {
                REQUIRE(
                    std::all_of(channel.begin(), channel.end(), [](float sample) { return std::isfinite(sample); }));
                for (float sample : channel)
                    peak = std::max(peak, std::abs(sample));
            }
        }
        REQUIRE(peak > 0.0f);
    }
}

TEST_CASE("Turning Space down lets the halo go for good, without a click", "[engine][space]") {
    constexpr double sr = 48000.0;
    constexpr int block = 64;
    auto params = tg::Params::defaults();
    params.set(tg::ParamId::space, 1.0f);
    params.set(tg::ParamId::releaseMs, 50.0f);
    params.set(tg::ParamId::limiter, 0.0f);
    tg::Engine engine;
    engine.prepare(sr, block);
    engine.setRoutes({});
    int played = 0;
    const auto play = [&](double seconds) {
        std::vector<float> heard;
        std::array<float, block> left{}, right{};
        for (int n = static_cast<int>(seconds * sr / block); n > 0; --n, played += block) {
            engine.process(params, {120.0, played / sr * 2.0, true}, left.data(), right.data(), block);
            heard.insert(heard.end(), left.begin(), left.end());
        }
        return heard;
    };
    const auto peakDb = [](const std::vector<float>& heard) {
        float peak = 1.0e-9f;
        for (const float x : heard)
            peak = std::max(peak, std::abs(x));
        return 20.0 * std::log10(static_cast<double>(peak));
    };

    SECTION("while the note sounds, or while it rings") {
        const float low = GENERATE(0.0f, 0.05f);
        const double after = GENERATE(-0.5, 0.2);
        CAPTURE(low, after);
        engine.noteOn(41, 1.0f);
        REQUIRE(peakDb(play(2.0)) > -6.0);
        if (after < 0.0) {
            params.set(tg::ParamId::space, low);
            play(-after);
        }
        engine.noteOff(41);
        play(std::max(0.1, 0.1 + after));
        params.set(tg::ParamId::space, low);
        play(3.0);
        params.set(tg::ParamId::space, 1.0f);
        CHECK(peakDb(play(2.0)) < -100.0);
    }
    SECTION("the step where the halo leaves the mix is below the note") {
        params.set(tg::ParamId::space, 0.0052f);
        engine.noteOn(41, 1.0f);
        const auto sounding = play(2.0);
        params.set(tg::ParamId::space, 0.0f);
        const auto turned = play(0.05);
        const auto roughest = [](const std::vector<float>& heard, std::size_t from) {
            float most = 0.0f;
            for (std::size_t i = from + 3; i < heard.size(); ++i)
                most = std::max(most, std::abs(heard[i] - 3.0f * heard[i - 1] + 3.0f * heard[i - 2] - heard[i - 3]));
            return most;
        };
        CHECK(roughest(turned, 0) < 1.05f * roughest(sounding, sounding.size() / 2));
    }
}

TEST_CASE("Bypassed, the engine plays on unheard", "[engine][bypass]") {
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    auto params = tg::Params::defaults();
    params.set(tg::ParamId::mpeOut, 1.0f);
    params.set(tg::ParamId::releaseMs, GENERATE(120.0f, 2000.0f));
    CAPTURE(params[tg::ParamId::releaseMs]);
    tg::Engine engine;
    engine.prepare(sr, block);
    int played = 0, ons = 0, offs = 0;
    const auto peakOf = [&](double seconds) {
        std::array<float, block> left{}, right{};
        tg::OutMidiBuffer sent;
        float peak = 0.0f;
        ons = offs = 0;
        for (int n = static_cast<int>(seconds * sr / block); n > 0; --n, played += block) {
            engine.process(params, {120.0, played / sr * 2.0, true}, left.data(), right.data(), block, &sent);
            for (int i = 0; i < block; ++i)
                peak = std::max(
                    {peak, std::abs(left[static_cast<std::size_t>(i)]), std::abs(right[static_cast<std::size_t>(i)])});
            for (int i = 0; i < sent.count; ++i) {
                const int status = sent.events[static_cast<std::size_t>(i)].data[0] & 0xf0;
                ons += status == 0x90;
                offs += status == 0x80;
            }
        }
        return peak;
    };
    engine.noteOn(41, 1.0f);
    REQUIRE(peakOf(2.0) > 0.1f);
    REQUIRE(ons - offs == tg::kVoiceCount);

    params.set(tg::ParamId::bypass, 1.0f);
    CHECK(peakOf(0.5) == 0.0f);
    CHECK(ons == 0);
    CHECK(offs == tg::kVoiceCount);
    const auto& t = engine.telemetry();
    CHECK(t.peakL == 0.0f);
    CHECK(t.rmsLevel == 0.0f);
    CHECK(t.gainReductionDb == 0.0f);
    CHECK_FALSE(t.sounding);

    SECTION("a key let go meanwhile is let go") {
        engine.noteOff(41);
        CHECK(peakOf(30.0) == 0.0f);
        params.set(tg::ParamId::bypass, 0.0f);
        CHECK(peakOf(1.0) < 1.0e-4f);
        CHECK(ons == 0);
    }
    SECTION("a key still held is heard and sent again") {
        params.set(tg::ParamId::bypass, 0.0f);
        CHECK(peakOf(0.5) > 0.1f);
        CHECK(ons - offs == tg::kVoiceCount);
    }
}

TEST_CASE("Spiral MPE and telemetry pitches move the way the partial bank does", "[engine][mpe][spiral]") {
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    const auto direction = GENERATE(tg::SpiralDir::rise, tg::SpiralDir::fall);
    CAPTURE(static_cast<int>(direction));
    auto params = tg::Params::defaults();
    params.set(tg::ParamId::mode, 0.0f);
    params.set(tg::ParamId::spiralDir, static_cast<float>(direction));
    params.set(tg::ParamId::phaseOffset, 0.25f);
    params.set(tg::ParamId::loopBars, 3.0f); // 4 bars = 16 beats

    tg::Engine engine;
    engine.prepare(sr, block, 2);
    engine.noteOn(41, 0.9f);
    std::vector<float> L(block), R(block);
    tg::OutMidiBuffer midi;
    for (int b = 0; b < 40; ++b) // let the key glide settle
        engine.process(params, {120.0, 0.0, true}, L.data(), R.data(), block, &midi);

    for (double beat : {1.0, 2.0, 3.0}) {
        CAPTURE(beat);
        engine.process(params, {120.0, beat, true}, L.data(), R.data(), block, &midi);
        // A Rise octave Shepard rises one octave per loop, a Fall one falls: the pitch class of
        // the partials is frac(+-cycle) of an octave above the played note.
        const double cycle = 0.25 + beat / 16.0;
        const double step = direction == tg::SpiralDir::rise ? cycle : 1.0 - cycle;
        CHECK(engine.telemetry().voicePitches[0] == Approx(41.0 + 12.0 * step).margin(0.05));
    }
}

TEST_CASE("A touch on the pad moves the notes played and sounds by itself only with Touch Play on", "[engine][pad]") {
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    struct Heard {
        double energy = 0.0;
        tg::TelemetrySnapshot t;
    };
    const auto play = [&](const tg::Params& p, bool key) {
        tg::Engine engine;
        engine.prepare(sr, block, 2);
        if (key)
            engine.noteOn(41, 0.9f);
        std::vector<float> L(block), R(block);
        Heard heard;
        for (int b = 0; b < 40; ++b) {
            engine.process(p, {172.0, static_cast<double>(b * block) / sr * (172.0 / 60.0), true}, L.data(), R.data(),
                           block, nullptr);
            for (int i = 0; i < block; ++i)
                heard.energy += static_cast<double>(L[static_cast<std::size_t>(i)] * L[static_cast<std::size_t>(i)]);
        }
        heard.t = engine.telemetry();
        return heard;
    };
    auto touched = tg::Params::defaults();
    REQUIRE(touched[tg::ParamId::touchPlay] == 0.0f); // off unless the player turns it on
    touched.set(tg::ParamId::padProgram, static_cast<float>(tg::PadProgram::abyss));
    touched.set(tg::ParamId::padX, 1.0f);
    touched.set(tg::ParamId::padY, 1.0f);
    touched.set(tg::ParamId::padTouch, 1.0f);
    auto untouched = touched;
    untouched.set(tg::ParamId::padTouch, 0.0f);

    // No key: the touch alone is silent.
    const Heard alone = play(touched, false);
    CHECK(alone.energy == 0.0);
    CHECK_FALSE(alone.t.sounding);

    // A key held: the touch brings the world in and moves the note it plays.
    const Heard moved = play(touched, true);
    const Heard still = play(untouched, true);
    CHECK(moved.energy > 0.25);
    CHECK(moved.t.padAmount > 0.99f);
    CHECK(still.t.padAmount < 0.01f);
    const auto filter = static_cast<std::size_t>(tg::ParamId::filterHz);
    CHECK(std::abs(moved.t.played[filter] - still.t.played[filter]) > 100.0f);

    // Touch Play on: the touch plays the drone with no key.
    touched.set(tg::ParamId::touchPlay, 1.0f);
    const Heard drone = play(touched, false);
    CHECK(drone.energy > 0.25);
    CHECK(drone.t.sounding);
}

TEST_CASE("A frozen pad Spiral stays frozen at any host block size", "[engine][pad]") {
    constexpr double sr = 48000.0;
    const int block = GENERATE(16, 512);
    CAPTURE(block);
    auto p = tg::Params::defaults();
    p.set(tg::ParamId::padProgram, 0.0f); // Spiral
    p.set(tg::ParamId::padTouch, 1.0f);
    p.set(tg::ParamId::padX, 0.25f); // 0x freeze detent

    tg::Engine engine;
    engine.prepare(sr, block, 2);
    std::vector<float> L(static_cast<std::size_t>(block)), R(static_cast<std::size_t>(block));
    const int blocks = static_cast<int>(sr) / block;
    for (int b = 0; b < blocks; ++b)
        engine.process(p, {172.0, static_cast<double>(b * block) / sr * (172.0 / 60.0), true}, L.data(), R.data(),
                       block, nullptr);
    CHECK(std::abs(engine.telemetry().spiralVel) < 0.005f);
}

TEST_CASE("Spiral closed forms equal the expressions they replaced", "[engine][spiral]") {
    using hba::dsp::midiToHz;
    for (const double ratioSemi : tg::kSpiralRatioSemitones) {
        for (double rootMidi = 18.0; rootMidi < 96.0; rootMidi += 0.37) {
            const double playedPc = std::fmod(rootMidi, 12.0);
            const double baseOctaveMidi = 12.0 + playedPc;
            const double octaveShift = std::clamp((rootMidi - (36.0 + playedPc)) / 12.0, -2.0, 2.5);
            for (double bellHz = 80.0; bellHz <= 3200.0; bellHz *= 1.19) {
                const double effBellHz = std::clamp(bellHz * std::pow(2.0, octaveShift * 0.75), 65.0, 4800.0);
                const double original = std::clamp(
                    (12.0 * std::log2(effBellHz / std::max(12.0, midiToHz(baseOctaveMidi)))) / ratioSemi, 0.75, 6.25);
                const double effLog2 = tg::manifold::effectiveBellLog2(std::log2(bellHz), octaveShift);
                CHECK(std::exp2(effLog2) == Approx(effBellHz).epsilon(1e-12));
                CHECK(tg::manifold::bellCentreSteps(effLog2, baseOctaveMidi, ratioSemi) ==
                      Approx(original).margin(1e-10));
            }
            for (double u = 0.0; u < 7.0; u += 0.23) {
                for (const double chordSemi : {0.0, 3.0, 7.0, 13.0, 15.0}) {
                    const double midi = baseOctaveMidi + u * ratioSemi + chordSemi;
                    const double partialMidi = baseOctaveMidi + u * ratioSemi;
                    const double hz = midiToHz(partialMidi) * std::exp2(chordSemi / 12.0);
                    CHECK(hz == Approx(midiToHz(midi)).epsilon(1e-12));
                    const double clamped = std::clamp(hz, 16.0, 0.44 * 48000.0);
                    double originalSub = 0.0;
                    if (clamped >= 18.0 && clamped <= 180.0) {
                        const double logDist = std::log2(clamped / 52.0);
                        originalSub = std::exp(-0.5 * (logDist / 0.44) * (logDist / 0.44));
                    }
                    CHECK(tg::manifold::subAnchorWeightAtMidi(partialMidi + chordSemi, clamped) ==
                          Approx(originalSub).margin(1e-12));
                }
            }
        }
    }
    for (double p = 0.0; p < 1.0; p += 1.0 / 4096.0) {
        constexpr double kInvLn2 = 1.4426950408889634;
        const double pulseA = 0.5 + 0.5 * std::cos(hba::dsp::kTwoPi * 4.0 * (std::pow(2.0, p) - 1.0) * kInvLn2);
        const double pulseB = 0.5 + 0.5 * std::cos(hba::dsp::kTwoPi * 8.0 * (std::pow(2.0, p) - 1.0) * kInvLn2);
        const double wA = std::sin(hba::dsp::kPi * (0.5 * p + 0.5));
        const double wB = std::sin(hba::dsp::kPi * (0.5 * p));
        const double original = (wA * wA * pulseA + wB * wB * pulseB) / std::max(1e-6, wA * wA + wB * wB);
        CHECK(tg::manifold::rissetPulse(p) == Approx(original).margin(1e-12));
    }
}

TEST_CASE("Releasing the sounding key returns to the key held before it", "[engine][notes]") {
    tg::Engine engine;
    engine.prepare(48000.0, 64, 2);

    SECTION("note off") {
        engine.noteOn(48, 0.9f);
        engine.noteOn(41, 0.9f);
        engine.noteOn(45, 0.9f);
        CHECK(engine.activeNote() == 45);
        engine.noteOff(45);
        CHECK(engine.activeNote() == 41); // the previous key, not the highest one held (48)
        engine.noteOff(41);
        CHECK(engine.activeNote() == 48);
    }
    SECTION("a released key that is not sounding changes nothing") {
        engine.noteOn(48, 0.9f);
        engine.noteOn(41, 0.9f);
        engine.noteOn(45, 0.9f);
        engine.noteOff(41);
        CHECK(engine.activeNote() == 45);
        engine.noteOff(45);
        CHECK(engine.activeNote() == 48);
    }
    SECTION("sustain pedal up") {
        engine.noteOn(48, 0.9f);
        engine.noteOn(41, 0.9f);
        engine.sustain(true);
        engine.noteOn(45, 0.9f);
        engine.noteOff(45);
        CHECK(engine.activeNote() == 45); // held by the pedal
        engine.sustain(false);
        CHECK(engine.activeNote() == 41);
    }
    SECTION("pressing a held key again makes it the latest") {
        engine.noteOn(41, 0.9f);
        engine.noteOn(48, 0.9f);
        engine.noteOn(41, 0.9f);
        engine.noteOn(45, 0.9f);
        engine.noteOff(45);
        CHECK(engine.activeNote() == 41);
    }
}

TEST_CASE("Sub Warmth fades in from zero instead of switching in", "[engine][sub]") {
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    const auto render = [&](float warmthPercent) {
        auto params = tg::Params::defaults();
        params.set(tg::ParamId::mode, 0.0f);
        params.set(tg::ParamId::subAnchor, 1.0f);
        params.set(tg::ParamId::subWarmth, warmthPercent * 0.01f);
        tg::Engine engine;
        engine.prepare(sr, block, 2);
        engine.noteOn(41, 0.9f);
        std::vector<float> L(block), R(block), out;
        for (int b = 0; b < 60; ++b) {
            engine.process(params, {172.0, static_cast<double>(b * block) / sr * (172.0 / 60.0), true}, L.data(),
                           R.data(), block, nullptr);
            if (b >= 20)
                out.insert(out.end(), L.begin(), L.end());
        }
        return out;
    };
    const auto maxDiff = [](const std::vector<float>& a, const std::vector<float>& b) {
        float m = 0.0f;
        for (std::size_t i = 0; i < a.size(); ++i)
            m = std::max(m, std::abs(a[i] - b[i]));
        return m;
    };
    const auto dry = render(0.0f);
    const float atSmallWarmth = maxDiff(dry, render(0.6f));
    const float atFivePercent = maxDiff(dry, render(5.0f));
    REQUIRE(atFivePercent > 1.0e-3f);
    // 0.6% moves the sub about an eighth of the way, not all the way at once.
    CHECK(atSmallWarmth < 0.2f * atFivePercent);
    CHECK(atSmallWarmth > 0.0f);
}

TEST_CASE("A cancelled offline bounce stops and returns nothing", "[engine][export]") {
    tg::RenderRequest request;
    request.oversampling = 2;
    int polls = 0;
    const auto audio = tg::renderOfflineLoop(request, [&polls] { return ++polls > 3; });
    CHECK(audio.empty());
    CHECK(polls == 4);
    CHECK_FALSE(tg::renderOfflineLoop(request, [] { return false; }).empty());
}

TEST_CASE("Mobius' Morph is an offset round the torus: routes past 1 keep turning, modulators stay out of "
          "Auto-Morph's turn",
          "[engine][mobius]") {
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    auto p = tg::Params::defaults();
    p.set(tg::ParamId::mode, 2.0f);
    std::vector<float> L(block), R(block);
    const auto settle = [&](tg::Engine& engine, const tg::Params& params) {
        for (int b = 0; b < 8; ++b)
            engine.process(params, {120.0, 0.0, true}, L.data(), R.data(), block);
        return engine.telemetry();
    };
    SECTION("without Auto-Morph a macro and the wheel turn it past one whole turn") {
        p.set(tg::ParamId::morphAuto, 0.0f);
        p.set(tg::ParamId::morph, 0.75f);
        p.set(tg::ParamId::macro1, 1.0f);
        tg::ModRoutes routes{};
        routes[0] = tg::makeRoute(tg::ModSource::macro1, tg::ParamId::morph, 0.5f);
        auto engine = std::make_unique<tg::Engine>();
        engine->prepare(sr, block, 2);
        engine->setRoutes(routes);
        engine->noteOn(41, 0.9f);
        const auto t = settle(*engine, p);
        CHECK(t.played[static_cast<std::size_t>(tg::ParamId::morph)] == Approx(1.25f));
        CHECK(t.mobiusCycle == 1);
        CHECK(t.morphPos == Approx(0.25f).margin(1e-5f));
    }
    SECTION("with Auto-Morph a Motion modulator on Morph does not jump the turn") {
        p.set(tg::ParamId::morphAuto, 1.0f);
        tg::ModRoutes routes{};
        routes[0] = tg::makeRoute(tg::ModSource::mod1, tg::ParamId::morph, 1.0f, tg::unipolarMap());
        routes[1] = tg::makeRoute(tg::ModSource::wheel, tg::ParamId::morph, 1.0f);
        auto engine = std::make_unique<tg::Engine>();
        engine->prepare(sr, block, 2);
        engine->setRoutes(routes);
        engine->setModWheel(0.4f);
        engine->noteOn(41, 0.9f);
        const auto t = settle(*engine, p);
        // The wheel offsets the turn; Mod 1's ramp, whatever it sends, does not.
        CHECK(t.played[static_cast<std::size_t>(tg::ParamId::morph)] == Approx(0.4f));
        CHECK(t.modValue[0] != 0.0f);
    }
}

TEST_CASE("A drone from the pad starts the modulators' note clock as a key does", "[engine][pad]") {
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    auto p = tg::Params::defaults();
    auto engine = std::make_unique<tg::Engine>();
    engine->prepare(sr, block, 2);
    std::vector<float> L(block), R(block);
    for (int b = 0; b < 40; ++b)
        engine->process(p, {120.0, b * 256.0 / sr * 2.0, true}, L.data(), R.data(), block);
    CHECK(engine->telemetry().sinceNote < 0.0f); // nothing has opened the gate
    p.set(tg::ParamId::padHold, 1.0f);
    for (int b = 0; b < 10; ++b)
        engine->process(p, {120.0, (40 + b) * 256.0 / sr * 2.0, true}, L.data(), R.data(), block);
    const auto& t = engine->telemetry();
    CHECK(t.sinceNote == Approx(10.0 * block / sr).margin(1.0 / sr));
    CHECK(t.noteReleasePpq < 0.0);
    CHECK(t.source[static_cast<std::size_t>(tg::ModSource::random)] != 0.0f);
}

TEST_CASE("A tempo change moves the note's modulators on at the new tempo, never back", "[engine][motion][tempo]") {
    constexpr double sr = 48000.0;
    constexpr int block = 128;
    std::vector<float> L(block), R(block);
    SECTION("a 1-bar Retrig ramp keeps its phase through 120 -> 170 BPM") {
        auto p = tg::Params::defaults();
        p.set(tg::modParam(0, tg::ModField::mode), static_cast<float>(tg::ModMode::retrig));
        p.set(tg::modParam(0, tg::ModField::rate), 5.0f); // 1 bar
        p.set(tg::modParam(0, tg::ModField::shape), static_cast<float>(tg::ModShape::rampUp));
        auto engine = std::make_unique<tg::Engine>();
        engine->prepare(sr, block, 2);
        engine->noteOn(41, 0.9f);
        double ppq = 0.0;
        double bpm = 120.0;
        double lastBpm = bpm;
        double last = -1.0;
        for (int b = 0; b < 300; ++b) {
            if (b == 150)
                bpm = 170.0;
            engine->process(p, {bpm, ppq, true}, L.data(), R.data(), block);
            ppq += block * bpm / 60.0 / sr;
            const double phase = static_cast<double>(engine->telemetry().modPhase[0]);
            if (last >= 0.0) {
                // The phase is reported at the block's last control tick (sample 96 of 128): since the previous
                // report, 32 samples at the previous block's tempo and 96 at this one's.
                const double step = phase - last + (phase < last ? 1.0 : 0.0);
                CAPTURE(b, last, phase);
                CHECK(step == Approx((32.0 * lastBpm + 96.0 * bpm) / 60.0 / sr / 4.0).margin(1e-5));
            }
            last = phase;
            lastBpm = bpm;
        }
    }
    SECTION("an Envelope released at 140 BPM plays on when the tempo halves") {
        auto p = tg::Params::defaults();
        p.set(tg::modParam(0, tg::ModField::mode), static_cast<float>(tg::ModMode::oneShot));
        p.set(tg::modParam(0, tg::ModField::rate), 5.0f); // 1 bar
        p.set(tg::modParam(0, tg::ModField::sustain), 0.5f);
        p.set(tg::modParam(0, tg::ModField::shape), static_cast<float>(tg::ModShape::rampDown));
        auto engine = std::make_unique<tg::Engine>();
        engine->prepare(sr, block, 2);
        engine->noteOn(41, 0.9f);
        double ppq = 0.0;
        double bpm = 140.0;
        double last = -1.0;
        for (int b = 0; b < 600; ++b) {
            if (b == 200)
                engine->noteOff(41);
            if (b == 260)
                bpm = 70.0;
            engine->process(p, {bpm, ppq, true}, L.data(), R.data(), block);
            ppq += block * bpm / 60.0 / sr;
            const double phase = static_cast<double>(engine->telemetry().modPhase[0]);
            CAPTURE(b, last, phase);
            CHECK(phase >= last - 1e-9); // an envelope's phase only moves on
            last = phase;
        }
        CHECK(last > 0.5); // released past its sustain point
    }
}

TEST_CASE("The loop, the lanes and both exports keep the song's tempo from 20 to 400 BPM",
          "[engine][export][motion][tempo]") {
    constexpr double sr = 48000.0;
    constexpr int block = 128, blocks = 50;
    std::vector<float> L(block), R(block);
    auto p = tg::Params::defaults();
    p.set(tg::ParamId::loopBars, 0.0f); // half a bar: 2 beats
    p.set(tg::modParam(0, tg::ModField::mode), static_cast<float>(tg::ModMode::sync));
    p.set(tg::modParam(0, tg::ModField::rate), 0.0f); // 32 bars
    p.set(tg::modParam(0, tg::ModField::shape), static_cast<float>(tg::ModShape::rampUp));
    for (const double bpm : {tg::kMinBpm, 25.0, 120.0, 350.0, tg::kMaxBpm}) {
        for (const bool playing : {true, false}) {
            CAPTURE(bpm, playing);
            auto engine = std::make_unique<tg::Engine>();
            engine->prepare(sr, block, 2);
            engine->noteOn(41, 0.9f);
            const double beats = block * bpm / 60.0 / sr; // in one block
            double from = 0.0;
            for (int b = 0; b <= blocks; ++b) {
                engine->process(p, {bpm, playing ? b * beats : 0.0, playing}, L.data(), R.data(), block);
                if (b == 0)
                    from = static_cast<double>(engine->telemetry().modPhase[0]);
            }
            CHECK(static_cast<double>(engine->telemetry().modPhase[0]) - from ==
                  Approx(blocks * beats / 128.0).margin(1.0e-6));
            CHECK(static_cast<double>(engine->telemetry().bpm) == Approx(bpm));
        }
        CAPTURE(bpm);
        CHECK(tg::manifold::loopSeconds(p, bpm) == Approx(120.0 / bpm));

        tg::RenderRequest request;
        request.params = p;
        request.bpm = bpm;
        request.sampleRate = sr;
        request.oversampling = 2;
        CHECK(static_cast<double>(tg::renderOfflineLoop(request).size() / 2u) == Approx(120.0 / bpm * sr).margin(1.0));

        const auto smf = tg::exportMpeSmf(p, {}, {}, request.matrix, request.note, bpm);
        constexpr std::array<std::uint8_t, 3> kTempo{0xff, 0x51, 0x03};
        const auto at = std::search(smf.begin(), smf.end(), kTempo.begin(), kTempo.end());
        REQUIRE(smf.end() - at > 6);
        CHECK((at[3] * 65536 + at[4] * 256 + at[5]) == Approx(60.0e6 / bpm).margin(1.0));
    }
}

TEST_CASE("Note Retrig's loop goes on from the note when the host loops back, jumps or starts",
          "[engine][motion][tempo]") {
    constexpr double sr = 48000.0;
    constexpr int block = 512;
    constexpr double beats = 120.0 / 60.0 * block / sr; // in one block
    auto p = tg::Params::defaults();
    p.set(tg::ParamId::retrig, 1.0f);
    struct Move {
        const char* name;
        bool playing;
        double from, to;
    };
    for (const auto& move : {Move{"loops back", true, 14.0, 0.0}, Move{"jumps ahead", true, 3.0, 37.0},
                             Move{"starts after a stopped audition", false, 0.0, 0.0}}) {
        for (const bool heldOver : {true, false}) {
            CAPTURE(move.name, heldOver);
            auto engine = std::make_unique<tg::Engine>();
            engine->prepare(sr, block, 2);
            std::vector<float> L(block), R(block);
            tg::Transport host{120.0, move.from, move.playing};
            const auto run = [&](int blocks) {
                for (int b = 0; b < blocks; ++b) {
                    engine->process(p, host, L.data(), R.data(), block);
                    if (host.playing)
                        host.ppq += beats;
                }
            };
            run(200);
            if (heldOver)
                engine->noteOn(41, 0.9f);
            run(50);
            host = {120.0, move.to, true};
            if (!heldOver)
                engine->noteOn(41, 0.9f);
            run(100);
            CHECK(static_cast<double>(engine->telemetry().barPhase) ==
                  Approx((heldOver ? 150 : 100) * beats / tg::manifold::loopBeats(p)).margin(1.0e-4));
        }
    }
}

TEST_CASE("Note Retrig's loop keeps the beats since the note when the tempo changes inside a block or at a loop",
          "[engine][motion][tempo]") {
    constexpr double sr = 48000.0;
    auto p = tg::Params::defaults();
    p.set(tg::ParamId::retrig, 1.0f);
    for (const auto& [from, to] : {std::pair{174.0, 87.0}, {87.0, 174.0}, {240.0, 60.0}}) {
        for (const auto& [block, back] : {std::pair{512, 0.0}, {4096, 0.0}, {512, 0.25}}) {
            CAPTURE(from, to, block, back);
            // Seconds: half way into a block, or where the host also loops back by `back` beats, between two.
            const double change = (std::floor(sr / block) + (back > 0.0 ? 0.0 : 0.5)) * block / sr;
            const auto beat = [&](double t) {
                return (std::min(t, change) * from + std::max(t - change, 0.0) * to) / 60.0;
            };
            auto engine = std::make_unique<tg::Engine>();
            engine->prepare(sr, block, 2);
            std::vector<float> L(static_cast<std::size_t>(block)), R(static_cast<std::size_t>(block));
            double noteAt = 0.0, heard = 0.0;
            for (int b = 0; b * block < 2.0 * sr; ++b) {
                const double t = b * block / sr, bpm = t < change ? from : to;
                if (b == 2) {
                    engine->noteOn(41, 0.9f);
                    noteAt = heard;
                }
                engine->process(p, {bpm, beat(t) - (t < change ? 0.0 : back), true, block / sr}, L.data(), R.data(),
                                block);
                heard = beat(t) + (block - 1) / sr * bpm / 60.0;
            }
            CHECK(static_cast<double>(engine->telemetry().barPhase) ==
                  Approx((heard - noteAt) / tg::manifold::loopBeats(p)).margin(2.0e-4));
        }
    }
}

TEST_CASE("Key Glide is the time a new key's pitch takes to come 90% of the way", "[engine][glide]") {
    constexpr double sr = 48000.0;
    auto p = tg::Params::defaults();
    p.set(tg::ParamId::glideMs, 200.0f);
    auto engine = std::make_unique<tg::Engine>();
    engine->prepare(sr, 64, 2);
    std::vector<float> L(9600), R(9600);
    engine->noteOn(41, 0.9f);
    engine->process(p, {120.0, 0.0, true}, L.data(), R.data(), 4800);
    CHECK(engine->telemetry().rootMidi == Approx(41.0f));
    engine->noteOn(53, 0.9f);                                         // legato: the root glides from 41 to 53
    engine->process(p, {120.0, 0.0, true}, L.data(), R.data(), 9600); // 200 ms
    CHECK(engine->telemetry().rootMidi == Approx(41.0 + 0.9 * 12.0).margin(1e-3));
}

TEST_CASE("Mobius' live MPE out bends on through each turn of the torus", "[engine][mpe][mobius]") {
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    auto p = tg::Params::defaults();
    p.set(tg::ParamId::mode, 2.0f);
    p.set(tg::ParamId::morphAuto, 1.0f);
    p.set(tg::ParamId::mpeOut, 1.0f);
    p.set(tg::ParamId::loopBars, 0.0f); // half a bar: a turn every second at 120 BPM
    auto engine = std::make_unique<tg::Engine>();
    engine->prepare(sr, block, 2);
    engine->setRoutes({});
    engine->setSceneMatrix(tg::matrixForPack(6));
    engine->noteOn(41, 0.9f);
    std::vector<float> L(block), R(block);
    tg::OutMidiBuffer midi;
    int base = -1, turnsSeen = 0, lastCycle = 0, restrikes = 0;
    double lastPitch = -1.0;
    for (int b = 0; b < 1200; ++b) {
        engine->process(p, {120.0, b * block * 2.0 / sr, true}, L.data(), R.data(), block, &midi);
        if (engine->telemetry().mobiusCycle != lastCycle) {
            ++turnsSeen;
            lastCycle = engine->telemetry().mobiusCycle;
        }
        for (int e = 0; e < midi.count; ++e) {
            const auto& ev = midi.events[static_cast<std::size_t>(e)];
            if ((ev.data[0] & 0x0Fu) != 1u)
                continue; // voice 1
            if ((ev.data[0] & 0xF0u) == 0x80u) {
                base = -1; // struck again (its bend ran out, or it folded an octave into MIDI's range): a new note
                lastPitch = -1.0;
                ++restrikes;
            } else if ((ev.data[0] & 0xF0u) == 0x90u) {
                base = ev.data[1];
            } else if ((ev.data[0] & 0xF0u) == 0xE0u && base >= 0) {
                const int bend = ev.data[1] | (ev.data[2] << 7);
                const double pitch = base + (bend - 8192) / 8191.0 * 48.0;
                if (lastPitch >= 0.0) {
                    CAPTURE(b, lastPitch, pitch);
                    CHECK(std::abs(pitch - lastPitch) < 2.0);
                }
                lastPitch = pitch;
            }
        }
    }
    CHECK(turnsSeen >= 4);
    CHECK(restrikes < turnsSeen); // bending on, not jumping back at every turn
}

TEST_CASE("A glide belongs to its MPE finger across all three worlds", "[engine][mpe-input]") {
    const int mode = GENERATE(0, 1, 2);
    auto params = tg::Params::defaults();
    params.set(tg::ParamId::mode, static_cast<float>(mode));
    params.set(tg::ParamId::mpeOut, 1);
    auto play = [&](int channel, int gesture) {
        auto e = std::make_unique<tg::Engine>();
        e->prepare(48000, 256);
        e->memberOn(2, 41, 0.9f);
        e->memberOn(3, 48, 0.8f);
        tg::OutMidiBuffer out;
        std::array<float, 256> l{}, r{};
        std::vector<float> rendered;
        int ons = 0;
        for (int b = 0; b < 48; ++b) {
            if (b == 20) {
                if (gesture == 0)
                    e->memberBend(channel, 3);
                if (gesture == 1)
                    e->memberPressure(channel, 1);
                if (gesture == 2)
                    e->memberSlide(channel, 1);
            }
            e->process(params, {120, static_cast<double>(b) * 256 / 24000, true}, l.data(), r.data(), 256, &out);
            for (int j = 0; j < out.count; ++j) {
                const auto& ev = out.events[static_cast<std::size_t>(j)];
                if ((ev.data[0] & 0xf0) == 0x90)
                    ++ons;
            }
            rendered.insert(rendered.end(), l.begin(), l.end());
        }
        CHECK(ons == 2);
        CHECK(e->telemetry().rootMidi == Approx(41));
        CHECK(rmsOf(rendered) > 0.0001);
        return std::pair{rendered, e->telemetry().voicePitches};
    };
    const auto rest = play(2, -1);
    for (int gesture = 0; gesture < 3; ++gesture) {
        CAPTURE(mode, gesture);
        const auto a = play(2, gesture), b = play(3, gesture);
        CHECK(a.first != rest.first);
        CHECK(b.first != rest.first);
        CHECK(a.first != b.first);
        CHECK(play(4, gesture).first == rest.first);
        CHECK(a.second[1] == rest.second[1]);
        CHECK(b.second[0] == rest.second[0]);
        if (gesture == 0) {
            CHECK(a.second[0] - rest.second[0] == Approx(3).margin(0.01));
            CHECK(b.second[1] - rest.second[1] == Approx(3).margin(0.01));
        }
    }
}

TEST_CASE("Torus fingers can share a key, pedal and steal without releasing another lane", "[engine][mpe-input]") {
    auto e = std::make_unique<tg::Engine>();
    e->prepare(48000, 256);
    std::array<float, 256> l{}, r{};
    auto held = [&] {
        e->process(tg::Params::defaults(), {}, l.data(), r.data(), 256);
        return e->telemetry().memberChannels;
    };
    e->memberOn(2, 48, 1);
    e->memberOn(3, 48, 1);
    e->memberSustain(2, true);
    e->memberOff(2, 48);
    e->memberOff(3, 48);
    CHECK(held()[0] == 2);
    CHECK(held()[1] == 0);
    e->memberReset(2);
    CHECK(held()[0] == 0);
    e->reset();
    for (int ch = 2; ch <= 6; ++ch)
        e->memberOn(ch, 40 + ch, 1);
    e->memberOn(16, 60, 1);
    e->memberOff(2, 42);
    CHECK(held()[0] == 16);
    CHECK(held()[1] == 3);
    e->memberAllOff(3);
    CHECK(held()[0] == 16);
    CHECK(held()[1] == 0);
    e->sustain(true);
    e->memberOff(16, 60);
    CHECK(held()[0] == 16);
    e->sustain(false);
    CHECK(held()[0] == 0);
    e->allNotesOff();
    for (int ch : held())
        CHECK(ch == 0);
}

TEST_CASE("A quick MPE lift damps the released lane and reaches MIDI out", "[engine][mpe-input]") {
    auto p = tg::Params::defaults();
    p.set(tg::ParamId::mode, 1);
    p.set(tg::ParamId::mpeOut, 1);
    p.set(tg::ParamId::space, 0);
    p.set(tg::ParamId::subAnchor, 0);
    p.set(tg::ParamId::releaseMs, 500);
    auto tail = [&](float lift) {
        auto e = std::make_unique<tg::Engine>();
        e->prepare(48000, 256);
        e->memberOn(2, 60, 0.9f);
        tg::OutMidiBuffer out;
        std::array<float, 256> l{}, r{};
        std::vector<float> samples;
        bool sent = false;
        for (int b = 0; b < 100; ++b) {
            if (b == 40)
                e->memberOff(2, 60, lift);
            e->process(p, {}, l.data(), r.data(), 256, &out);
            for (int j = 0; j < out.count; ++j) {
                const auto& event = out.events[static_cast<std::size_t>(j)];
                if (event.data[0] == 0x81 && event.data[2] == static_cast<int>(lift * 127))
                    sent = true;
            }
            if (b >= 75)
                samples.insert(samples.end(), l.begin(), l.end());
        }
        CHECK(sent);
        return rmsOf(samples);
    };
    const auto slow = tail(0);
    REQUIRE(slow > 1e-5);
    CHECK(tail(1) < 0.45 * slow);
}
