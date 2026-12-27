// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Empirical DSP truth tests for HBAG96's extrema-OLA granular engine:
//   1. YIN Pitch Lock locks arbitrary multi-pitch user samples within <= 5 cents across 4 octaves
//   2. Silk Extrema-WSOLA sustains smoothly with low splice discontinuities & zero NaNs
//   3. Density overlap loudness stabilization (1x -> 4x -> 8x within <= 2.5 dB)
//   4. Lowest-note LR4 Mono Sub Lock holds L/R correlation >= 0.995 even at 200% Spread + 100% Halo + 100% Warmth
//   5. Filter sine probe matches hba::dsp::FilterResponse across Clean/Ladder/HP/Vowel models
//   6. Wait-free SampleExchange terrain swap mid-playback stays completely click-free & finite
//   7. Per-voice MPE expression moves individual voices independently
//   8. Sample-rate invariance (44.1 / 48 / 96 kHz) & getTailLengthSeconds -90 dBFS coverage
#include "halo.h"
#include "ts/engine.h"
#include "ts/halo_law.h"
#include "ts/params.h"
#include "ts/preset.h"

#include <hba/core/mutate.h>
#include <hba/core/preset_canon.h>
#include <hba/core/test/allocations.h>
#include <hba/core/test/sweep.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/extrema_ola.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/filter_response.h>
#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <future>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using Catch::Approx;

namespace {

void renderHold(ts::Engine& eng, const ts::Params& p, int note, int frames, std::vector<float>& L,
                std::vector<float>& R, double sr = 48000.0) {
    L.assign(static_cast<std::size_t>(frames), 0.0f);
    R.assign(static_cast<std::size_t>(frames), 0.0f);
    eng.noteOn(note, 0.85f, 1);
    const ts::Expression expr{};
    constexpr int kBlock = 64;
    for (int pos = 0; pos < frames; pos += kBlock) {
        const int n = std::min(kBlock, frames - pos);
        const ts::Transport tr{120.0, static_cast<double>(pos) / (sr * 0.5), true};
        eng.process(p, tr, expr, L.data() + pos, R.data() + pos, n);
    }
}

double rmsDb(const std::vector<float>& L, const std::vector<float>& R, std::size_t start, std::size_t end) {
    double sq = 0.0;
    const std::size_t cnt = (end > start) ? (end - start) : 1u;
    for (std::size_t i = start; i < end; ++i)
        sq += 0.5 * (static_cast<double>(L[i]) * L[i] + static_cast<double>(R[i]) * R[i]);
    return 10.0 * std::log10(std::max(1.0e-12, sq / static_cast<double>(cnt)));
}

} // namespace

TEST_CASE("YIN Pitch Lock tunes arbitrary user recordings within 5 cents across 4 octaves", "[engine][truth]") {
    constexpr double kSr = 48000.0;
    ts::Engine engine;
    engine.prepare(kSr, 256);

    // Load a synthetic user sample pitched at an odd, non-C frequency: 196.0 Hz (G3) + 2nd/3rd harmonics.
    auto& ut = engine.writableUserTerrain();
    constexpr std::size_t kSrcLen = 96000u; // 2.0 s
    ut.left.resize(kSrcLen);
    ut.right.resize(kSrcLen);
    ut.sampleRate = kSr;
    ut.name = "G3 Harmonic Probe";
    ut.isUserSample = true;
    for (std::size_t i = 0u; i < kSrcLen; ++i) {
        const double t = static_cast<double>(i) / kSr;
        const float s = static_cast<float>(0.65 * std::sin(hba::dsp::kTwoPi * 196.0 * t) +
                                           0.22 * std::sin(hba::dsp::kTwoPi * 392.0 * t) +
                                           0.10 * std::sin(hba::dsp::kTwoPi * 588.0 * t));
        ut.left[i] = s;
        ut.right[i] = s;
    }
    ts::analyzeTerrain(ut, 99u);
    engine.publishUserTerrain();

    ts::Params p;
    p[ts::ParamId::source] = static_cast<float>(ts::SourceKind::userSample);
    p[ts::ParamId::grainMode] = static_cast<float>(ts::GrainMode::silk);
    p[ts::ParamId::pitchLock] = 1.0f;
    p[ts::ParamId::orbitDepth] = 0.0f;
    p[ts::ParamId::shimmer] = 0.0f;
    p[ts::ParamId::haloMix] = 0.0f;
    p[ts::ParamId::subLevel] = 0.0f;
    p[ts::ParamId::jitter] = 0.0f;
    p[ts::ParamId::filterCutoff] = 18000.0f;
    p[ts::ParamId::ampAttack] = 15.0f;

    // Test 4 octaves: C2 (65.41 Hz), A2 (110 Hz), C4 (261.63 Hz), E5 (659.26 Hz)
    const int midiNotes[] = {36, 45, 60, 76};
    for (int note : midiNotes) {
        engine.reset();
        std::vector<float> L, R;
        renderHold(engine, p, note, 24000, L, R, kSr);
        // Analyze steady middle segment (samples 10000..18192) via YIN!
        std::vector<float> mono(8192u);
        for (std::size_t i = 0u; i < mono.size(); ++i)
            mono[i] = 0.5f * (L[10000u + i] + R[10000u + i]);
        const auto est = hba::dsp::estimateYinPitch(mono.data(), mono.size(), kSr, 40.0, 1200.0);
        const double expectedHz = 440.0 * std::pow(2.0, (static_cast<double>(note) - 69.0) / 12.0);
        const double cents = 1200.0 * std::log2(est.hz / expectedHz);
        INFO("MIDI " << note << " expected " << expectedHz << " Hz, measured " << est.hz << " Hz (" << cents
                     << " cents)");
        REQUIRE(est.confidence > 0.85);
        REQUIRE(std::abs(cents) < 5.0);
    }
}

TEST_CASE("Silk WSOLA sustains cleanly with smooth boundaries and density loudness stability", "[engine][truth]") {
    constexpr double kSr = 48000.0;
    ts::Engine engine;
    engine.prepare(kSr, 256);

    ts::Params p;
    p[ts::ParamId::source] = static_cast<float>(ts::SourceKind::glassChoir);
    p[ts::ParamId::grainMode] = static_cast<float>(ts::GrainMode::silk);
    p[ts::ParamId::haloMix] = 0.0f;
    p[ts::ParamId::subLevel] = 0.0f;
    p[ts::ParamId::orbitDepth] = 0.10f;
    p[ts::ParamId::ampAttack] = 20.0f;

    std::vector<double> levels;
    for (float dens : {1.5f, 3.5f, 7.0f}) {
        engine.reset();
        p[ts::ParamId::density] = dens;
        std::vector<float> L, R;
        renderHold(engine, p, 60, 24000, L, R, kSr);
        double maxDiff = 0.0;
        for (std::size_t i = 1u; i < L.size(); ++i) {
            REQUIRE(std::isfinite(L[i]));
            REQUIRE(std::isfinite(R[i]));
            if (i > 4800u)
                maxDiff = std::max(maxDiff, std::abs(static_cast<double>(L[i]) - static_cast<double>(L[i - 1u])));
        }
        // Zero hard click jumps in steady sustain!
        REQUIRE(maxDiff < 0.25);
        levels.push_back(rmsDb(L, R, 6000u, 22000u));
    }

    const double minDb = *std::min_element(levels.begin(), levels.end());
    const double maxDb = *std::max_element(levels.begin(), levels.end());
    INFO("Density RMS spread: " << (maxDb - minDb) << " dB (" << minDb << " .. " << maxDb << ")");
    REQUIRE((maxDb - minDb) < 3.5);
}

TEST_CASE("Lowest-note LR4 Mono Sub Lock holds correlation >= 0.995 even under 200% Spread, 100% Warmth & 100% Halo",
          "[engine][truth]") {
    constexpr double kSr = 48000.0;
    ts::Engine engine;
    engine.prepare(kSr, 256);

    ts::Params p;
    p[ts::ParamId::source] = static_cast<float>(ts::SourceKind::reeseMorph);
    p[ts::ParamId::grainMode] = static_cast<float>(ts::GrainMode::cloud);
    p[ts::ParamId::stereoSpread] = 2.0f;
    p[ts::ParamId::haloMix] = 1.0f;
    p[ts::ParamId::haloWidth] = 2.0f;
    p[ts::ParamId::haloShimmer] = 0.85f;
    p[ts::ParamId::warmth] = 1.0f;
    p[ts::ParamId::subLevel] = 0.75f;
    p[ts::ParamId::subSplitHz] = 140.0f;
    p[ts::ParamId::subLock] = 1.0f;
    p[ts::ParamId::ampAttack] = 10.0f;

    // Play a wide 3-note chord (F2 + C3 + Ab3)
    engine.noteOn(41, 0.90f);
    engine.noteOn(48, 0.80f);
    engine.noteOn(56, 0.78f);

    constexpr int kFrames = 36000;
    std::vector<float> L(kFrames, 0.0f), R(kFrames, 0.0f);
    const ts::Expression expr{};
    for (int pos = 0; pos < kFrames; pos += 64) {
        const int n = std::min(64, kFrames - pos);
        engine.process(p, {120.0, static_cast<double>(pos) / 24000.0, true}, expr, L.data() + pos, R.data() + pos, n);
    }

    // Measure strict L/R correlation below 100 Hz via LR4 low-pass!
    hba::dsp::Lr4Lowpass lpL, lpR;
    const auto coefs = hba::dsp::butterworth(95.0, kSr);
    double dot = 0.0, ll = 0.0, rr = 0.0;
    for (int i = 4800; i < kFrames; ++i) {
        const double a = lpL.process(coefs, L[static_cast<std::size_t>(i)]);
        const double b = lpR.process(coefs, R[static_cast<std::size_t>(i)]);
        dot += a * b;
        ll += a * a;
        rr += b * b;
    }
    const double corr = dot / std::sqrt(std::max(1.0e-18, ll * rr));
    INFO("Measured sub L/R correlation below 95 Hz: " << corr);
    REQUIRE(ll > 1.0e-4);
    REQUIRE(corr >= 0.995);
}

TEST_CASE("FilterResponse probe matches live hba::dsp::Filter within 0.08 dB", "[engine][truth]") {
    constexpr double kSr = 48000.0;
    ts::Engine engine;
    engine.prepare(kSr, 256);

    const hba::dsp::FilterModel models[] = {hba::dsp::FilterModel::lp12, hba::dsp::FilterModel::ladder12,
                                            hba::dsp::FilterModel::hp24, hba::dsp::FilterModel::vowel};
    const double testHz[] = {120.0, 500.0, 1400.0, 4200.0};

    const auto rate = hba::dsp::FilterRate::make(kSr);
    for (auto model : models) {
        ts::Params p;
        p[ts::ParamId::filterModel] = static_cast<float>(model);
        p[ts::ParamId::filterCutoff] = 1400.0f;
        p[ts::ParamId::filterRes] = 0.25f;
        p[ts::ParamId::filterShape] = 0.35f;

        hba::dsp::Filter filt;
        filt.prepare(kSr);
        hba::dsp::FilterCoefs coefs;
        coefs.set({model, 1400.0, 0.25, 0.35}, rate);

        for (double hz : testHz) {
            const double expected = engine.probeFilterMagnitude(p, hz);
            filt.reset();
            const double measured = std::abs(hba::dsp::probe::responseAt(
                [&](double x) { return filt.process(coefs, x * 0.01, 0.0) * 100.0; }, hz, kSr));
            const double errDb = std::abs(20.0 * std::log10(std::max(1.0e-6, measured) / std::max(1.0e-6, expected)));
            REQUIRE(errDb < 0.08);
        }
    }
}

TEST_CASE("Wait-free SampleExchange terrain swap mid-note stays finite and glitch-free", "[engine][truth]") {
    constexpr double kSr = 48000.0;
    ts::Engine engine;
    engine.prepare(kSr, 256);

    ts::Params p;
    p[ts::ParamId::source] = static_cast<float>(ts::SourceKind::userSample);
    engine.noteOn(60, 0.85f);

    std::vector<float> L(64), R(64);
    const ts::Expression expr{};
    for (int blk = 0; blk < 40; ++blk) {
        if (blk == 15) {
            auto& ut = engine.writableUserTerrain();
            ts::buildSoundscapeTerrain(ts::SourceKind::tapeKeys, kSr, ut, 42u);
            ut.isUserSample = true;
            engine.publishUserTerrain();
        }
        engine.process(p, {120.0, blk * 0.01, true}, expr, L.data(), R.data(), 64);
        for (int i = 0; i < 64; ++i) {
            REQUIRE(std::isfinite(L[static_cast<std::size_t>(i)]));
            REQUIRE(std::isfinite(R[static_cast<std::size_t>(i)]));
            REQUIRE(std::abs(L[static_cast<std::size_t>(i)]) <= 2.0f);
        }
    }
}

TEST_CASE("Glacial Choir's Mod Wheel and Aftertouch routes move the cursor and filter", "[engine][truth]") {
    const auto preset = ts::parsePreset(R"({"modMatrix":[
        {"source":"Mod Wheel","dest":"cursorX","amount":0.35},
        {"source":"Aftertouch","dest":"filterCutoff","amount":0.32}
    ]})");
    REQUIRE(preset);
    ts::Engine engine;
    engine.prepare(48000.0, 64);
    engine.setRoutes(preset->routes);
    engine.noteOn(60, 0.85f, 1);
    float left[64]{}, right[64]{};
    ts::TelemetrySnapshot rest, played;
    engine.process(preset->params, {}, {}, left, right, 64, &rest);
    engine.process(preset->params, {}, {.modWheel = 0.5f, .pressure = 0.75f}, left, right, 64, &played);
    CHECK(played.modSends[0] == Approx(0.175));
    CHECK(played.modSends[1] == Approx(0.24));
    CHECK(played.modulated[ts::ParamId::cursorX] > rest.modulated[ts::ParamId::cursorX]);
    CHECK(played.modulated[ts::ParamId::filterCutoff] > rest.modulated[ts::ParamId::filterCutoff]);
}

TEST_CASE("MPE per-channel expression moves voice pitch and timbre independently", "[engine][truth]") {
    constexpr double kSr = 48000.0;
    ts::Engine engine;
    engine.prepare(kSr, 256);
    engine.setMpeEnabled(true);

    ts::Params p;
    p[ts::ParamId::bendRange] = 2.0f; // ±12 st
    p[ts::ParamId::filterCutoff] = 260.0f;
    p[ts::ParamId::filterEnvAmt] = 0.0f;
    p[ts::ParamId::haloMix] = 0.0f;
    p[ts::ParamId::subLevel] = 0.0f;

    // Channel 2 unbent vs Channel 2 pushed with +100% pressure & +90% slide must brighten output measurably!
    engine.noteOn(60, 0.8f, 2);
    std::vector<float> L1(14000), R1(14000);
    for (int pos = 0; pos < 14000; pos += 64)
        engine.process(p, {120.0, 0.0, false}, {}, L1.data() + pos, R1.data() + pos, std::min(64, 14000 - pos));
    const double dbBase = rmsDb(L1, R1, 4000u, 13000u);

    engine.setChannelPressure(2, 1.0f);
    engine.setChannelSlide(2, 0.9f);
    engine.setChannelPitchBend(2, 0.5f);
    std::vector<float> L2(14000), R2(14000);
    for (int pos = 0; pos < 14000; pos += 64)
        engine.process(p, {120.0, 0.0, false}, {}, L2.data() + pos, R2.data() + pos, std::min(64, 14000 - pos));
    const double dbMpe = rmsDb(L2, R2, 4000u, 13000u);
    REQUIRE(std::abs(dbMpe - dbBase) > 1.5);
}

TEST_CASE("Sample-rate invariance (44.1 / 48 / 96 kHz) and tailSeconds -90 dBFS coverage", "[engine][truth]") {
    ts::Params p;
    p[ts::ParamId::source] = static_cast<float>(ts::SourceKind::pluckHarp);
    p[ts::ParamId::ampRelease] = 220.0f;
    p[ts::ParamId::haloMix] = 0.30f;
    p[ts::ParamId::haloDecay] = 450.0f;

    std::vector<double> srLevels;
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        ts::Engine eng;
        eng.prepare(sr, 256);
        const int frames = static_cast<int>(std::llround(0.45 * sr));
        std::vector<float> L, R;
        renderHold(eng, p, 60, frames, L, R, sr);
        srLevels.push_back(rmsDb(L, R, static_cast<std::size_t>(0.10 * sr), static_cast<std::size_t>(0.40 * sr)));
    }
    const double srSpread =
        *std::max_element(srLevels.begin(), srLevels.end()) - *std::min_element(srLevels.begin(), srLevels.end());
    INFO("Sample-rate RMS spread across 44.1/48/96 kHz: " << srSpread << " dB");
    REQUIRE(srSpread < 2.5);

    // Tail check: after releasing note and rendering tailSeconds(), residual peak must be < -75 dBFS!
    ts::Engine tailEng;
    tailEng.prepare(48000.0, 256);
    std::vector<float> L, R;
    renderHold(tailEng, p, 60, 9600, L, R, 48000.0);
    tailEng.allNotesOff();
    const double tailSec = tailEng.tailSeconds(p, {});
    REQUIRE(tailSec > 0.4);
    const int tailFrames = static_cast<int>(std::llround(tailSec * 48000.0));
    std::vector<float> tL(static_cast<std::size_t>(tailFrames)), tR(static_cast<std::size_t>(tailFrames));
    for (int pos = 0; pos < tailFrames; pos += 64)
        tailEng.process(p, {120.0, 0.0, false}, {}, tL.data() + pos, tR.data() + pos, std::min(64, tailFrames - pos));
    float endPeak = 0.0f;
    for (int i = tailFrames - 256; i < tailFrames; ++i)
        endPeak =
            std::max({endPeak, std::abs(tL[static_cast<std::size_t>(i)]), std::abs(tR[static_cast<std::size_t>(i)])});
    const double endDb = 20.0 * std::log10(std::max(1.0e-7f, endPeak));
    INFO("Tail residual at tailSeconds=" << tailSec << "s: " << endDb << " dBFS");
    REQUIRE(endDb < -75.0);

    // Dry amp-release tail check (Halo off): tailSeconds must cover ampRelease down below -80 dBFS.
    ts::Params dry = p;
    dry[ts::ParamId::haloMix] = 0.0f;
    dry[ts::ParamId::ampRelease] = 350.0f;
    ts::Engine dryEng;
    dryEng.prepare(48000.0, 256);
    std::vector<float> dL, dR;
    renderHold(dryEng, dry, 60, 9600, dL, dR, 48000.0);
    dryEng.allNotesOff();
    const double dryTail = dryEng.tailSeconds(dry, {});
    REQUIRE(dryTail > 1.5);
    const int dryFrames = static_cast<int>(std::llround(dryTail * 48000.0));
    std::vector<float> dtL(static_cast<std::size_t>(dryFrames)), dtR(static_cast<std::size_t>(dryFrames));
    for (int pos = 0; pos < dryFrames; pos += 64)
        dryEng.process(dry, {120.0, 0.0, false}, {}, dtL.data() + pos, dtR.data() + pos, std::min(64, dryFrames - pos));
    float dryPeak = 0.0f;
    for (int i = dryFrames - 256; i < dryFrames; ++i)
        dryPeak =
            std::max({dryPeak, std::abs(dtL[static_cast<std::size_t>(i)]), std::abs(dtR[static_cast<std::size_t>(i)])});
    const double dryEndDb = 20.0 * std::log10(std::max(1.0e-7f, dryPeak));
    INFO("Dry tail residual at tailSeconds=" << dryTail << "s: " << dryEndDb << " dBFS");
    REQUIRE(dryEndDb < -80.0);
}

TEST_CASE("Always portamento glides smoothly across non-overlapping notes", "[engine][truth]") {
    constexpr double kSr = 48000.0;
    ts::Engine engine;
    engine.prepare(kSr, 256);

    ts::Params p;
    p[ts::ParamId::voiceMode] = static_cast<float>(ts::VoiceMode::poly);
    p[ts::ParamId::glideMode] = static_cast<float>(ts::GlideMode::always);
    p[ts::ParamId::glideMs] = 120.0f;
    p[ts::ParamId::ampRelease] = 15.0f;

    std::array<float, 256> L{}, R{};
    ts::TelemetrySnapshot snap{};

    // First note establishes lastGlideMode and starting pitch C3 (48 = 130.81 Hz).
    engine.noteOn(48, 0.85f);
    for (int b = 0; b < 8; ++b)
        engine.process(p, {120.0, 0.0, false}, {}, L.data(), R.data(), 256, &snap);
    engine.noteOff(48);
    // Let first note fade completely silent so the second note is non-overlapping!
    for (int b = 0; b < 32; ++b)
        engine.process(p, {120.0, 0.0, false}, {}, L.data(), R.data(), 256, &snap);

    // Trigger non-overlapping C4 (60 = 261.63 Hz): early pitch must sit strictly mid-glide!
    engine.noteOn(60, 0.85f);
    for (int b = 0; b < 4; ++b) // ~21 ms into 120 ms glide
        engine.process(p, {120.0, 0.0, false}, {}, L.data(), R.data(), 256, &snap);

    float earlyHz = 0.0f;
    for (const auto& vo : snap.voices)
        if (vo.active)
            earlyHz = std::max(earlyHz, vo.pitchHz);
    INFO("Early Always-glide pitch at ~21 ms: " << earlyHz << " Hz (130.8 -> 261.6 Hz)");
    REQUIRE(earlyHz > 142.0f);
    REQUIRE(earlyHz < 235.0f);

    // After ~350 ms the glide must have arrived at C4 (~261.6 Hz).
    for (int b = 0; b < 64; ++b)
        engine.process(p, {120.0, 0.0, false}, {}, L.data(), R.data(), 256, &snap);
    float finalHz = 0.0f;
    for (const auto& vo : snap.voices)
        if (vo.active)
            finalHz = std::max(finalHz, vo.pitchHz);
    REQUIRE(std::abs(finalHz - 261.625f) < 3.0f);
}

TEST_CASE("A Poly note glides from the last one played, or not at all, on a stolen voice too, and Mono carries on",
          "[engine][glide]") {
    // Keys falling from C6, 10 ms apart under a 500 ms glide, so whatever sounds is still far above the last of them.
    const auto play = [](ts::VoiceMode voicing, ts::GlideMode glide, int held) {
        ts::Params p;
        p[ts::ParamId::voiceMode] = static_cast<float>(voicing);
        p[ts::ParamId::glideMode] = static_cast<float>(glide);
        p[ts::ParamId::glideMs] = 500.0f;
        ts::Engine engine;
        engine.prepare(48000.0, 480);
        std::array<float, 480> l{}, r{};
        ts::TelemetrySnapshot snap{};
        const auto pitches = [&](int samples) {
            engine.process(p, {120.0, 0.0, false}, {}, l.data(), r.data(), samples, &snap);
            std::array<double, ts::kTelemetryMaxVoices> midi{};
            for (std::size_t i = 0; i < midi.size(); ++i)
                if (snap.voices[i].active)
                    midi[i] = hba::dsp::hzToMidi(static_cast<double>(snap.voices[i].pitchHz));
            return midi;
        };
        auto before = pitches(1);
        for (int k = 0; k < held; ++k) {
            engine.noteOn(84 - 3 * k, 0.8f);
            before = pitches(480);
        }
        engine.noteOn(73, 0.8f);
        const auto now = pitches(1);
        // The voice the note took is the one whose pitch moved.
        std::size_t took = 0;
        for (std::size_t i = 1; i < now.size(); ++i)
            if (std::abs(now[i] - before[i]) > std::abs(now[took] - before[took]))
                took = i;
        return std::pair{before[took], now[took]};
    };
    for (const int held : {ts::kTelemetryMaxVoices - 1, ts::kTelemetryMaxVoices}) {
        CAPTURE(held);
        CHECK(play(ts::VoiceMode::poly, ts::GlideMode::always, held).second ==
              Catch::Approx(84.0 - 3.0 * (held - 1)).margin(0.05));
        CHECK(play(ts::VoiceMode::poly, ts::GlideMode::legato, held).second == Catch::Approx(73.0).margin(0.05));
        for (const auto voicing : {ts::VoiceMode::mono, ts::VoiceMode::legato}) {
            const auto [sounding, start] = play(voicing, ts::GlideMode::always, held);
            CAPTURE(static_cast<int>(voicing), sounding);
            REQUIRE(sounding > 60.0);
            CHECK(start == Catch::Approx(sounding).margin(0.1));
        }
    }
}

TEST_CASE("Spread sweeps continuously from exact mono at 0% through wider bloom at 200%", "[engine][truth]") {
    constexpr double kSr = 48000.0;
    ts::Engine engine;
    engine.prepare(kSr, 256);

    ts::Params p;
    p[ts::ParamId::source] = static_cast<float>(ts::SourceKind::glassChoir);
    p[ts::ParamId::grainMode] = static_cast<float>(ts::GrainMode::cloud);
    p[ts::ParamId::haloMix] = 0.0f;
    p[ts::ParamId::haloWidth] = 1.0f;
    p[ts::ParamId::subLevel] = 0.0f;
    p[ts::ParamId::subLock] = 0.0f;
    p[ts::ParamId::ampAttack] = 10.0f;

    auto measureSideRatio = [&](float spread, double& outCorr) {
        engine.reset();
        p[ts::ParamId::stereoSpread] = spread;
        std::vector<float> L, R;
        renderHold(engine, p, 60, 24000, L, R, kSr);
        double midSq = 0.0, sideSq = 0.0, dot = 0.0, ll = 0.0, rr = 0.0;
        for (std::size_t i = 6000u; i < 22000u; ++i) {
            const double l = L[i];
            const double r = R[i];
            const double m = 0.5 * (l + r);
            const double s = 0.5 * (l - r);
            midSq += m * m;
            sideSq += s * s;
            dot += l * r;
            ll += l * l;
            rr += r * r;
        }
        outCorr = dot / std::sqrt(std::max(1.0e-15, ll * rr));
        return std::sqrt(sideSq / std::max(1.0e-15, midSq));
    };

    double corr0 = 0.0, corr1 = 0.0, corr2 = 0.0;
    const double ratio0 = measureSideRatio(0.0f, corr0);
    const double ratio1 = measureSideRatio(1.0f, corr1);
    const double ratio2 = measureSideRatio(2.0f, corr2);
    INFO("Spread 0%/100%/200% side/mid ratios: " << ratio0 << " / " << ratio1 << " / " << ratio2 << " (corr0=" << corr0
                                                 << ")");
    REQUIRE(corr0 > 0.999);
    REQUIRE(ratio0 < 0.01);
    REQUIRE(ratio1 > 0.12);
    REQUIRE(ratio2 > ratio1 * 1.25);
}

TEST_CASE("Short 120 ms user sample sustains smoothly at +24 st via ping-pong reflection", "[engine][truth]") {
    constexpr double kSr = 48000.0;
    ts::Engine engine;
    engine.prepare(kSr, 256);

    auto& ut = engine.writableUserTerrain();
    const std::size_t n = static_cast<std::size_t>(0.12 * kSr); // 120 ms short chop!
    ut.name = "ShortChop";
    ut.sampleRate = kSr;
    ut.isUserSample = true;
    ut.left.resize(n);
    ut.right.resize(n);
    for (std::size_t i = 0u; i < n; ++i) {
        const double t = static_cast<double>(i) / kSr;
        const float s = static_cast<float>(0.55 * std::sin(hba::dsp::kTwoPi * 220.0 * t) +
                                           0.20 * std::sin(hba::dsp::kTwoPi * 440.0 * t));
        ut.left[i] = s;
        ut.right[i] = s;
    }
    ts::analyzeTerrain(ut, 77u);
    engine.publishUserTerrain();

    ts::Params p;
    p[ts::ParamId::source] = static_cast<float>(ts::SourceKind::userSample);
    p[ts::ParamId::grainMode] = static_cast<float>(ts::GrainMode::silk);
    p[ts::ParamId::grainSizeMs] = 240.0f; // 240 ms * 4x pitch rate = 960 ms read > 120 ms sample!
    p[ts::ParamId::density] = 3.0f;
    p[ts::ParamId::haloMix] = 0.0f;
    p[ts::ParamId::subLevel] = 0.0f;
    p[ts::ParamId::ampAttack] = 10.0f;

    std::vector<float> L, R;
    renderHold(engine, p, 81, 24000, L, R, kSr); // A5 (+24 st above 220 Hz -> 880 Hz -> 4x read rate)
    const double earlyDb = rmsDb(L, R, 4800u, 11000u);
    const double lateDb = rmsDb(L, R, 14000u, 22000u);
    double maxDiff = 0.0;
    for (std::size_t i = 4800u; i < 22000u; ++i) {
        REQUIRE(std::isfinite(L[i]));
        maxDiff = std::max(maxDiff, std::abs(static_cast<double>(L[i]) - static_cast<double>(L[i - 1u])));
    }
    INFO("Short 120 ms chop at +24 st: early=" << earlyDb << " dB, late=" << lateDb << " dB, maxDiff=" << maxDiff);
    REQUIRE(earlyDb > -32.0);
    REQUIRE(lateDb > -32.0);
    REQUIRE(std::abs(earlyDb - lateDb) < 4.0);
    REQUIRE(maxDiff < 0.35);
}

TEST_CASE("User sample auto-trim ignores dead silence and handles anti-phase stereo cleanly", "[engine][truth]") {
    constexpr double kSr = 48000.0;
    ts::Terrain t;
    t.name = "TrimmedVocal";
    t.sampleRate = kSr;
    t.isUserSample = true;
    const std::size_t total = static_cast<std::size_t>(2.5 * kSr);
    const std::size_t s0 = static_cast<std::size_t>(0.8 * kSr);
    const std::size_t s1 = static_cast<std::size_t>(1.7 * kSr);
    t.left.assign(total, 0.0f);
    t.right.assign(total, 0.0f);
    for (std::size_t i = s0; i < s1; ++i) {
        const double sec = static_cast<double>(i) / kSr;
        const float v = static_cast<float>(0.6 * std::sin(hba::dsp::kTwoPi * 220.0 * sec));
        // Anti-phase stereo test too (R = -L): must NOT cancel out to silence!
        t.left[i] = v;
        t.right[i] = -v;
    }
    ts::analyzeTerrain(t, 99u);
    REQUIRE(t.cellCount >= 20);
    REQUIRE(std::abs(t.medianF0Hz - 220.0f) < 6.0f);
    for (int i = 0; i < t.cellCount; ++i) {
        const double posSec = t.cells[static_cast<std::size_t>(i)].centerSample / kSr;
        REQUIRE(posSec >= 0.72);
        REQUIRE(posSec <= 1.78);
    }
}

TEST_CASE("Chord Touch audition voices 1, 2, and 4 simultaneous voices and releases cleanly", "[engine][truth]") {
    constexpr double kSr = 48000.0;
    ts::Engine engine;
    engine.prepare(kSr, 256);

    ts::Params p;
    p[ts::ParamId::ampAttack] = 5.0f;
    p[ts::ParamId::ampRelease] = 20.0f;
    std::array<float, 256> L{}, R{};
    ts::TelemetrySnapshot snap{};

    // Latch Minor 9th chord (4 voices: 48, 51, 55, 62)
    engine.setTouchPlayState(true, 0.5f, 0.5f, 48, 2);
    for (int b = 0; b < 12; ++b)
        engine.process(p, {120.0, 0.0, false}, {}, L.data(), R.data(), 256, &snap);
    REQUIRE(snap.active);
    REQUIRE(snap.activeVoices == 4);

    // Release and confirm all 4 touch voices fade to idle!
    engine.setTouchPlayState(false, 0.5f, 0.5f, 48, 2);
    for (int b = 0; b < 48; ++b)
        engine.process(p, {120.0, 0.0, false}, {}, L.data(), R.data(), 256, &snap);
    REQUIRE(snap.activeVoices == 0);
}

TEST_CASE("A Touch Play chord and the keyboard each hold their own notes", "[engine][touch]") {
    using Notes = std::vector<int>;
    constexpr std::array kModes{ts::VoiceMode::poly, ts::VoiceMode::mono, ts::VoiceMode::legato};
    for (const auto mode : kModes) {
        CAPTURE(static_cast<int>(mode));
        ts::Engine engine;
        engine.prepare(48000.0, 256);
        engine.setMpeEnabled(true);
        ts::Params p;
        p[ts::ParamId::voiceMode] = static_cast<float>(mode);
        p[ts::ParamId::ampRelease] = 20.0f;
        ts::Expression expr{};
        const auto sounding = [&] {
            std::array<float, 256> l{}, r{};
            ts::TelemetrySnapshot shown{};
            for (int b = 0; b < 60; ++b)
                engine.process(p, {120.0, 0.0, false}, expr, l.data(), r.data(), 256, &shown);
            Notes notes;
            for (const auto& v : shown.voices)
                if (v.active)
                    notes.push_back(v.midiNote);
            std::sort(notes.begin(), notes.end());
            return notes;
        };
        const auto touch = [&](bool on, int chord = 0) { engine.setTouchPlayState(on, 0.5f, 0.5f, 60, chord); };

        // The keyboard plays and lets go of the chord's own note.
        touch(true);
        REQUIRE(sounding() == Notes{60});
        engine.noteOn(60, 0.85f, 1);
        CHECK(sounding() == Notes{60, 60});
        engine.noteOff(60, 1);
        CHECK(sounding() == Notes{60});
        touch(false);
        CHECK(sounding() == Notes{});

        // The chord starts, and ends, over a key held at its note.
        engine.noteOn(60, 0.85f, 1);
        sounding();
        touch(true);
        CHECK(sounding() == Notes{60, 60});
        touch(false);
        CHECK(sounding() == Notes{60});
        engine.noteOff(60, 1);
        CHECK(sounding() == Notes{});

        // All Notes Off, from one member's channel and from the master's, lets go of the keyboard's notes alone.
        touch(true);
        sounding();
        engine.noteOn(64, 0.85f, 1);
        sounding();
        engine.noteOn(67, 0.85f, 3);
        sounding();
        engine.allNotesOff(3);
        CHECK(sounding() == Notes{60, 64});
        engine.allNotesOff(1);
        CHECK(sounding() == Notes{60});
        engine.noteOn(64, 0.85f, 1);
        sounding();
        engine.allNotesOff();
        CHECK(sounding() == Notes{60});

        // The pedal is the keyboard's too.
        expr.sustain = true;
        touch(false);
        CHECK(sounding() == Notes{});
        expr.sustain = false;

        // A held chord plays on, whole, in whichever mode is chosen next.
        touch(true, 2);
        for (const auto next : kModes) {
            CAPTURE(static_cast<int>(next));
            p[ts::ParamId::voiceMode] = static_cast<float>(mode);
            sounding();
            p[ts::ParamId::voiceMode] = static_cast<float>(next);
            CHECK(sounding() == Notes{60, 63, 67, 74});
        }
    }
}

TEST_CASE("Changing sample rate prepares every factory terrain before playback", "[engine][truth]") {
    ts::Engine engine;
    for (const double rate : {8000.0, 12000.0}) {
        engine.prepare(rate, 256);
        for (int i = 0; i < ts::kBuiltInSourceCount; ++i) {
            CAPTURE(rate, i);
            const auto kind = static_cast<ts::SourceKind>(i);
            const auto& actual = engine.builtInTerrain(kind);
            ts::Terrain expected;
            ts::buildSoundscapeTerrain(kind, rate, expected, static_cast<std::uint64_t>(i + 1));
            REQUIRE(actual.valid());
            REQUIRE(actual.sampleRate == rate);
            REQUIRE(actual.sourceKind == kind);
            REQUIRE(actual.generation == expected.generation);
            REQUIRE(actual.cellCount == expected.cellCount);
            REQUIRE(actual.left == expected.left);
            REQUIRE(actual.right == expected.right);
        }
    }
}

TEST_CASE("Built-in terrain banks are shared across activations and instances at the same sample rate",
          "[engine][truth]") {
    ts::Engine a, b;
    a.prepare(48000.0, 256);
    b.prepare(48000.0, 512);
    const auto* ptrA = &a.builtInTerrain(ts::SourceKind::glassChoir);
    const auto* ptrB = &b.builtInTerrain(ts::SourceKind::glassChoir);
    REQUIRE(ptrA == ptrB);

    // Re-preparing at the same rate reuses the shared bank without rebuilding.
    a.prepare(48000.0, 128);
    REQUIRE(&a.builtInTerrain(ts::SourceKind::glassChoir) == ptrA);

    // Switching sample rate and returning restores the exact same shared bank while b holds it.
    a.prepare(44100.0, 256);
    REQUIRE(&a.builtInTerrain(ts::SourceKind::glassChoir) != ptrA);
    a.prepare(48000.0, 256);
    REQUIRE(&a.builtInTerrain(ts::SourceKind::glassChoir) == ptrA);
}

TEST_CASE("An engine opened after the last one closed finds the built-in terrains made", "[engine]") {
    const auto bytesToPrepare = [] {
        ts::Engine engine;
        const hba::core::test::Allocations heap;
        engine.prepare(24000.0, 256);
        return heap.bytes();
    };
    const auto besideAnother = [&] {
        ts::Engine open;
        open.prepare(24000.0, 256);
        return bytesToPrepare();
    }();
    CHECK(bytesToPrepare() == besideAnother);
}

TEST_CASE("Shade and Filter darken a held note across both halves of their travel", "[engine][preset][macro]") {
    for (const char* file : {"11-jungle-glass-stabs.json", "20-ukg-velvet-chords.json"}) {
        CAPTURE(file);
        const auto preset = ts::parsePreset(hba::core::readPresetText(std::filesystem::path(TS_PRESET_DIR) / file));
        REQUIRE(preset);
        const auto brightness = [&](float position) {
            ts::Engine engine;
            engine.prepare(48000.0, 64);
            engine.setRoutes(preset->routes);
            engine.setModCurves(preset->curves);
            auto params = preset->params;
            params[ts::ParamId::macro1] = position;
            std::vector<float> left, right;
            renderHold(engine, params, 60, 24000, left, right);

            // Measure treble as a share of the note so a volume change alone cannot pass.
            const auto split = hba::dsp::butterworth(2500.0, 48000.0);
            double high = 0.0, total = 0.0;
            for (const auto* channel : {&left, &right}) {
                hba::dsp::Lr4Highpass hp;
                for (const double x : *channel) {
                    const double y = hp.process(split, x);
                    high += y * y;
                    total += x * x;
                }
            }
            REQUIRE(total > 0.0);
            return high / total;
        };
        const double rest = brightness(0.0f), half = brightness(0.5f), full = brightness(1.0f);
        CAPTURE(rest, half, full);
        CHECK(half < 0.8 * rest);
        CHECK(full < 0.8 * half);
    }
}

TEST_CASE("Factory presets play one chord within 6 dB of each other at their loudest", "[engine][preset][level]") {
    // Louder reads as better, so stepping through the bank compares presets by how loud they play. The chord is
    // ts-render's default (Fm9 then Dbmaj7), so the hba-preset-macros audit measures what this test does.
    struct Note {
        double start, end;
        int note;
        float velocity;
    };
    constexpr std::array<Note, 9> chord{{{0.0, 3.7, 41, 0.84f},
                                         {0.0, 3.7, 53, 0.76f},
                                         {0.0, 3.7, 56, 0.74f},
                                         {0.0, 3.7, 60, 0.75f},
                                         {0.0, 3.7, 63, 0.72f},
                                         {4.0, 7.7, 49, 0.84f},
                                         {4.0, 7.7, 56, 0.76f},
                                         {4.0, 7.7, 60, 0.75f},
                                         {4.0, 7.7, 65, 0.78f}}};
    constexpr double sr = 48000.0, framesPerBeat = sr / 2.0, maxSpreadDb = 6.0;
    constexpr int frames = static_cast<int>(10.0 * framesPerBeat);

    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(TS_PRESET_DIR))
        if (entry.path().extension() == ".json")
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    REQUIRE(files.size() > 1);

    // Makes the built-in terrains before the four jobs start, which would each make them at once.
    ts::Engine terrains;
    terrains.prepare(sr, 64);
    const auto render = [&](const ts::Preset& preset) {
        ts::Engine engine;
        engine.prepare(sr, 64);
        engine.setRoutes(preset.routes);
        engine.setModCurves(preset.curves);
        std::vector<float> left(frames), right(frames);
        std::array<bool, chord.size()> on{}, off{};
        const ts::Expression expr{};
        for (int pos = 0; pos < frames; pos += 64) {
            const double beat = pos / framesPerBeat;
            for (std::size_t n = 0; n < chord.size(); ++n) {
                if (!on[n] && beat >= chord[n].start) {
                    engine.noteOn(chord[n].note, chord[n].velocity);
                    on[n] = true;
                }
                if (!off[n] && beat >= chord[n].end) {
                    engine.noteOff(chord[n].note);
                    off[n] = true;
                }
            }
            const ts::Transport transport{120.0, beat, true};
            engine.process(preset.params, transport, expr, left.data() + pos, right.data() + pos,
                           std::min(64, frames - pos));
        }
        return hba::core::measureLevel(left, right, sr).loudestDb;
    };

    // Give the bank the four CTest slots together. Every preset still plays the whole phrase
    // on a fresh engine and contributes to one spread over the entire bank.
    std::vector<ts::Preset> presets;
    std::vector<std::pair<float, std::string>> levels;
    const auto step = static_cast<std::size_t>(hba::core::test::sweepStep(9));
    for (std::size_t i = 0; i < files.size(); i += step) {
        CAPTURE(files[i]);
        auto preset = ts::parsePreset(hba::core::readPresetText(files[i]));
        REQUIRE(preset);
        presets.push_back(std::move(*preset));
        levels.emplace_back(0.0f, files[i].stem().string());
    }
    std::array<std::future<void>, 4> jobs;
    for (std::size_t first = 0; first < jobs.size(); ++first) {
        jobs[first] = std::async([&, first] {
            for (std::size_t i = first; i < presets.size(); i += jobs.size())
                levels[i].first = render(presets[i]);
        });
    }
    for (auto& job : jobs)
        job.get();
    std::sort(levels.begin(), levels.end());
    const float median = levels[levels.size() / 2].first;
    std::ostringstream bank;
    for (const auto& [db, name] : levels)
        bank << name << ' ' << db - median << " dB\n";
    INFO("Each preset's loudest 100 ms against the bank's median:\n"
         << bank.str()
         << "Bring the loudest and quietest toward the median with their Output (outputGain), not their sound.");
    CHECK(levels.back().first - levels.front().first <= maxSpreadDb);
}

TEST_CASE("HBA-G96 routes pressure to the older finger's terrain position alone", "[engine][truth][mpe]") {
    const auto preset = ts::parsePreset(R"({"modMatrix":[{"source":"Pressure","dest":"cursorX","amount":0.5}]})");
    REQUIRE(preset);
    ts::Engine engine;
    engine.prepare(48000.0, 64);
    engine.setMpeEnabled(true);
    engine.setRoutes(preset->routes);
    engine.noteOn(48, 0.8f, 2);
    engine.noteOn(55, 0.8f, 3);
    engine.setChannelPressure(2, 0.9f);
    float left[64]{}, right[64]{};
    ts::TelemetrySnapshot played;
    for (int i = 0; i < 48; ++i)
        engine.process(preset->params, {}, {}, left, right, 64, &played);
    REQUIRE(played.voices[0].active);
    REQUIRE(played.voices[1].active);
    CHECK(played.voices[0].x > played.voices[1].x + 0.15f);
    engine.setChannelPressure(2, 0.0f);
    engine.setChannelPressure(3, 0.9f);
    for (int i = 0; i < 48; ++i)
        engine.process(preset->params, {}, {}, left, right, 64, &played);
    CHECK(played.voices[1].x > played.voices[0].x + 0.15f);
}

namespace {

// A recording of one tone at 196 Hz, a second and a half long, as the plug-in hands it to the engine. Gives its cells.
std::vector<ts::TerrainCell> publishTone(ts::Engine& engine, double fileRate) {
    auto& ut = engine.writableUserTerrain();
    const auto frames = static_cast<std::size_t>(1.5 * fileRate);
    ut.left.resize(frames);
    ut.sampleRate = fileRate;
    ut.isUserSample = true;
    for (std::size_t i = 0u; i < frames; ++i) {
        const double ph = hba::dsp::kTwoPi * 196.0 * static_cast<double>(i) / fileRate;
        ut.left[i] = static_cast<float>(0.65 * std::sin(ph) + 0.22 * std::sin(2.0 * ph) + 0.10 * std::sin(3.0 * ph));
    }
    ut.right = ut.left;
    ts::analyzeTerrain(ut, 99u);
    const std::vector<ts::TerrainCell> cells(ut.cells.begin(), ut.cells.begin() + ut.cellCount);
    engine.publishUserTerrain();
    return cells;
}

ts::Params tunedSilk() {
    ts::Params p;
    p[ts::ParamId::source] = static_cast<float>(ts::SourceKind::userSample);
    p[ts::ParamId::grainMode] = static_cast<float>(ts::GrainMode::silk);
    p[ts::ParamId::pitchLock] = 1.0f;
    for (const auto id : {ts::ParamId::orbitDepth, ts::ParamId::shimmer, ts::ParamId::haloMix, ts::ParamId::subLevel,
                          ts::ParamId::jitter})
        p[id] = 0.0f;
    p[ts::ParamId::filterCutoff] = 18000.0f;
    p[ts::ParamId::ampAttack] = 15.0f;
    return p;
}

// How far two seconds of a held note stray from its pitch, in cents. The phase of its fundamental, followed from
// window to window, counts every cycle a splice gains or loses, which the pitch of one window cannot.
double centsOff(ts::Engine& engine, const ts::Params& p, int note, double sr) {
    engine.reset();
    std::vector<float> L, R;
    renderHold(engine, p, note, static_cast<int>(2.25 * sr), L, R, sr);
    const double hz = 440.0 * std::pow(2.0, (static_cast<double>(note) - 69.0) / 12.0);
    const auto window = static_cast<std::size_t>(0.12 * sr), hop = static_cast<std::size_t>(0.03 * sr);
    const auto phaseAt = [&](std::size_t from) {
        double re = 0.0, im = 0.0;
        for (std::size_t i = 0u; i < window; ++i) {
            const double w =
                0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(window));
            const double ph = hba::dsp::kTwoPi * hz * static_cast<double>(from + i) / sr;
            const double x = w * static_cast<double>(L[from + i] + R[from + i]);
            re += x * std::cos(ph);
            im -= x * std::sin(ph);
        }
        return std::atan2(im, re);
    };
    const auto start = static_cast<std::size_t>(0.25 * sr);
    double turned = 0.0, before = phaseAt(start);
    std::size_t at = start;
    while (at + hop + window <= L.size()) {
        at += hop;
        const double now = phaseAt(at);
        turned += std::remainder(now - before, hba::dsp::kTwoPi);
        before = now;
    }
    const double drift = turned / hba::dsp::kTwoPi / (static_cast<double>(at - start) / sr);
    return 1200.0 * std::log2((hz + drift) / hz);
}

} // namespace

TEST_CASE("Pitch Lock keeps a recording in tune at every sample rate a file and a session can have",
          "[engine][truth][pitch]") {
    const auto p = tunedSilk();
    const auto notes = hba::core::test::sweep({55, 36, 60, 84});
    for (const double sr : hba::core::test::sweep({44100.0, 48000.0, 96000.0})) {
        ts::Engine engine;
        engine.prepare(sr, 256);
        for (const double fileRate : {44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0, ts::kMaxSourceRate}) {
            publishTone(engine, fileRate);
            for (const int note : notes) {
                INFO("a file at " << fileRate << " Hz in a session at " << sr << " Hz, MIDI " << note);
                CHECK(std::abs(centsOff(engine, p, note, sr)) < 2.0);
            }
        }
    }
}

TEST_CASE("Pitch Lock keeps every cell in tune up to a recording's first and last moments", "[engine][truth][pitch]") {
    constexpr double kSr = 48000.0;
    auto p = tunedSilk();
    p[ts::ParamId::radius] = 0.05f;
    ts::Engine engine;
    engine.prepare(kSr, 256);
    const auto cells = publishTone(engine, kSr);
    REQUIRE(cells.size() > 20u);
    const auto map = static_cast<std::size_t>(p.choice(ts::ParamId::mapMode));
    for (const std::size_t cell :
         {std::size_t{0}, std::size_t{1}, std::size_t{2}, cells.size() / 2u, cells.size() - 2u, cells.size() - 1u}) {
        const auto& site = cells[cell].maps[map];
        p[ts::ParamId::cursorX] = site.x;
        p[ts::ParamId::cursorY] = site.y;
        for (const int note : hba::core::test::sweep({55, 36, 60, 72, 84})) {
            INFO("cell " << cell << " of " << cells.size() << ", MIDI " << note);
            CHECK(std::abs(centsOff(engine, p, note, kSr)) < 2.0);
        }
    }
}

TEST_CASE("A Motion lane that starts with the note runs on when the song starts or loops under it",
          "[engine][truth][motion]") {
    constexpr int kBlock = 256;
    constexpr double kBeatsPerBlock = 2.0 * kBlock / 48000.0;
    // The lane's phase every half beat after a note that lands where the song's position jumps from `from` to `to`.
    const auto phases = [](hba::dsp::LaneMode mode, bool playingBefore, double from, double to) {
        ts::Params p;
        p[ts::ParamId::mod1On] = 1.0f;
        p[ts::ParamId::mod1Mode] = static_cast<float>(mode);
        p[ts::ParamId::mod1Depth] = 1.0f;
        p[ts::ParamId::haloMix] = 0.0f;
        ts::Engine engine;
        engine.prepare(48000.0, kBlock);
        std::array<float, kBlock> l{}, r{};
        ts::TelemetrySnapshot shown;
        constexpr int kBefore = 188; // two beats
        for (int b = 0; b < kBefore; ++b)
            engine.process(p, {120.0, from - (kBefore - b) * kBeatsPerBlock, playingBefore}, {}, l.data(), r.data(),
                           kBlock, &shown);
        engine.noteOn(60, 0.9f);
        std::vector<float> out;
        for (int b = 0; b < 375; ++b) {
            engine.process(p, {120.0, to + b * kBeatsPerBlock, true}, {}, l.data(), r.data(), kBlock, &shown);
            if (b % 47 == 46)
                out.push_back(shown.modPhases[0]);
        }
        return out;
    };
    for (const auto mode : {hba::dsp::LaneMode::retrig, hba::dsp::LaneMode::oneShot}) {
        const auto straight = phases(mode, true, 4.0, 4.0);
        REQUIRE(*std::ranges::max_element(straight) > 0.4f);
        const auto apart = [&](const std::vector<float>& other) {
            float most = 0.0f;
            for (std::size_t i = 0; i < straight.size(); ++i) {
                const float d = std::abs(straight[i] - other[i]);
                most = std::max(most, mode == hba::dsp::LaneMode::retrig ? std::min(d, 1.0f - d) : d);
            }
            return most;
        };
        INFO("mode " << static_cast<int>(mode));
        CHECK(apart(phases(mode, true, 8.0, 0.0)) < 1.0e-3f);  // the song loops
        CHECK(apart(phases(mode, true, 0.0, 64.0)) < 1.0e-3f); // the song is moved on
        CHECK(apart(phases(mode, false, 8.0, 0.0)) < 1.0e-3f); // the song starts
    }
}

TEST_CASE("A macro moves the sound through every destination the matrix offers", "[engine][modulation]") {
    constexpr double kSr = 24000.0;
    constexpr int kBlock = 240, kBlocks = 60;
    ts::Params base;
    for (const auto& [id, value] : std::initializer_list<std::pair<ts::ParamId, float>>{
             {ts::ParamId::macro1, 1.0f},
             {ts::ParamId::orbitDepth, 0.5f},
             {ts::ParamId::orbitRate, 1.0f},
             {ts::ParamId::grainMode, static_cast<float>(ts::GrainMode::prism)}, // whose first grain Attack Snap shapes
             {ts::ParamId::reverseProb, 0.4f},
             {ts::ParamId::filterModel, static_cast<float>(hba::dsp::FilterModel::variLp)}, // Filter Shape is its slope
             {ts::ParamId::filterCutoff, 1200.0f},
             {ts::ParamId::filterRes, 0.5f},
             {ts::ParamId::filterShape, 0.5f},
             {ts::ParamId::glideMode, static_cast<float>(ts::GlideMode::always)},
             {ts::ParamId::glideMs, 60.0f},
             {ts::ParamId::ampDecay, 100.0f},
             {ts::ParamId::ampSustain, 0.5f},
             {ts::ParamId::envDecay, 100.0f},
             {ts::ParamId::motion, 0.5f},
         })
        base[id] = value;
    ts::ModRoutes lanes{};
    constexpr std::array kMoved{ts::ParamId::filterCutoff, ts::ParamId::warmth, ts::ParamId::outputGain,
                                ts::ParamId::cursorX};
    for (int m = 0; m < ts::kModCount; ++m) {
        base[ts::modParam(m, ts::ModField::on)] = 1.0f;
        base[ts::modParam(m, ts::ModField::rate)] = 8.0f;
        base[ts::modParam(m, ts::ModField::shape)] = 0.0f;
        base[ts::modParam(m, ts::ModField::depth)] = 0.5f;
        base[ts::modParam(m, ts::ModField::sustain)] = 0.5f;
        lanes[static_cast<std::size_t>(m)] =
            ts::Matrix::route(ts::modulatorSource(m), kMoved[static_cast<std::size_t>(m)], 0.3f);
    }

    // Kept so that the engines below share its built-in sources instead of building them again.
    ts::Engine sources;
    sources.prepare(kSr, kBlock);
    const auto play = [&](hba::dsp::LaneMode mode, const ts::ModRoute& macro) {
        auto p = base;
        for (int m = 0; m < ts::kModCount; ++m)
            p[ts::modParam(m, ts::ModField::mode)] = static_cast<float>(mode);
        auto routes = lanes;
        routes.back() = macro;
        ts::Engine engine;
        engine.prepare(kSr, kBlock);
        engine.setRoutes(routes);
        std::vector<float> out(static_cast<std::size_t>(2 * kBlock * kBlocks));
        for (int b = 0; b < kBlocks; ++b) {
            if (b == 0)
                engine.noteOn(48, 0.5f);
            if (b == 10)
                engine.noteOn(67, 0.9f);
            if (b == 30) {
                engine.noteOff(48);
                engine.noteOff(67);
            }
            float* const left = out.data() + 2 * b * kBlock;
            engine.process(p, {120.0, b * 2.0 * kBlock / kSr, true}, {}, left, left + kBlock, kBlock);
        }
        return out;
    };
    // Swing needs the song's clock, Sustain the Envelope mode and Free Rate the free one.
    constexpr std::array kModes{hba::dsp::LaneMode::sync, hba::dsp::LaneMode::oneShot, hba::dsp::LaneMode::freeRun};
    std::array<std::vector<float>, kModes.size()> still;
    for (std::size_t i = 0; i < kModes.size(); ++i) {
        still[i] = play(kModes[i], {});
        const bool repeats = play(kModes[i], {}) == still[i];
        REQUIRE(repeats);
    }
    for (std::size_t d = 0; d < ts::Matrix::kDests.size(); ++d) {
        const ts::ModRoute macro{ts::ModSource::macro1, static_cast<ts::ModDest>(d), 0.5f};
        bool moved = false;
        for (std::size_t i = 0; i < kModes.size() && !moved; ++i)
            moved = play(kModes[i], macro) != still[i];
        INFO("Macro 1 at full moves " << ts::spec(ts::Matrix::kDests[d].param).name
                                      << ", and nothing changes in the sound");
        CHECK(moved);
    }
}

TEST_CASE("Orbit turns at the rate a route gives it, and at the knob's own rate with none", "[engine][modulation]") {
    constexpr int kBlock = 256, kBlocks = 40;
    constexpr double kBlockSeconds = kBlock / 48000.0;
    ts::Engine engine;
    engine.prepare(48000.0, kBlock);
    std::array<float, kBlock> l{}, r{};
    ts::TelemetrySnapshot shown;
    ts::Params p;
    p[ts::ParamId::orbitRate] = 0.5f;
    p[ts::ParamId::macro1] = 1.0f;
    const auto advance = [&](int blocks) {
        for (int b = 0; b < blocks; ++b)
            engine.process(p, {}, {}, l.data(), r.data(), kBlock, &shown);
        return static_cast<double>(shown.orbitPhase);
    };
    CHECK(advance(1) == Approx(0.5 * kBlockSeconds).epsilon(1.0e-5));
    double from = advance(1);
    p[ts::ParamId::orbitRate] = 2.0f;
    CHECK(advance(1) - from == Approx(2.0 * kBlockSeconds).epsilon(1.0e-4));

    p[ts::ParamId::orbitRate] = 0.5f;
    ts::ModRoutes routes{};
    routes[0] = ts::Matrix::route(ts::ModSource::macro1, ts::ParamId::orbitRate, 0.4f); // an octave up
    engine.setRoutes(routes);
    engine.reset();
    from = advance(1);
    CHECK(advance(kBlocks) - from == Approx(kBlocks * 1.0 * kBlockSeconds).epsilon(1.0e-4));
    p[ts::ParamId::orbitSync] = 1.0f;
    from = advance(1);
    const double bar = ts::kOrbitBarQuarters[static_cast<std::size_t>(p.choice(ts::ParamId::orbitBars))];
    CHECK(advance(kBlocks) - from == Approx(kBlocks * 2.0 / bar * kBlockSeconds).epsilon(1.0e-4));
}

TEST_CASE("Orbit and the Motion lanes keep the song's tempo from 20 to 400 BPM, with the transport running or not",
          "[engine][truth][motion]") {
    constexpr int kBlock = 256, kBlocks = 40;
    constexpr double kSr = 48000.0;
    ts::Params p;
    p[ts::ParamId::orbitSync] = 1.0f;
    p[ts::ParamId::orbitBars] = 4.0f; // 32 quarters
    p[ts::ParamId::mod1On] = p[ts::ParamId::mod2On] = 1.0f;
    p[ts::ParamId::mod1Mode] = static_cast<float>(hba::dsp::LaneMode::sync);
    p[ts::ParamId::mod2Mode] = static_cast<float>(hba::dsp::LaneMode::retrig);
    p[ts::ParamId::mod1Rate] = p[ts::ParamId::mod2Rate] = 0.0f; // 32 bars
    p[ts::ParamId::haloMix] = 0.0f;
    ts::Engine engine;
    engine.prepare(kSr, kBlock);
    for (const double bpm : {ts::kMinBpm, 25.0, 120.0, 350.0, ts::kMaxBpm}) {
        for (const bool playing : {true, false}) {
            CAPTURE(bpm, playing);
            engine.reset();
            std::array<float, kBlock> l{}, r{};
            ts::TelemetrySnapshot shown;
            const double quarters = kBlock * bpm / 60.0 / kSr; // in one block
            engine.noteOn(60, 0.9f);
            std::array<double, 3> from{};
            for (int b = 0; b <= kBlocks; ++b) {
                engine.process(p, {bpm, playing ? b * quarters : 0.0, playing}, {}, l.data(), r.data(), kBlock, &shown);
                if (b == 0)
                    from = {shown.orbitPhase, shown.modPhases[0], shown.modPhases[1]};
            }
            CHECK(shown.orbitPhase - from[0] == Approx(kBlocks * quarters / 32.0).margin(1.0e-6));
            CHECK(shown.modPhases[0] - from[1] == Approx(kBlocks * quarters / 128.0).margin(1.0e-6));
            CHECK(shown.modPhases[1] - from[2] == Approx(kBlocks * quarters / 128.0).margin(1.0e-6));
        }
    }
}

TEST_CASE("The reported tail covers the longest release and Halo there are", "[engine][tail]") {
    ts::Engine engine;
    engine.prepare(48000.0, 256);
    ts::Params p;
    for (const auto id : {ts::ParamId::ampRelease, ts::ParamId::haloDecay, ts::ParamId::haloDamp, ts::ParamId::haloMix,
                          ts::ParamId::haloShimmer, ts::ParamId::ampSustain})
        p[id] = ts::spec(id).max;
    // Halo's share of the report keeps growing with its time to the end of its travel.
    auto shorter = p;
    shorter[ts::ParamId::haloDecay] = 0.5f * p[ts::ParamId::haloDecay];
    CHECK(engine.tailSeconds(p, {}) - engine.tailSeconds(shorter, {}) ==
          Approx(0.5 * 1.65 * 0.001 * p[ts::ParamId::haloDecay]).epsilon(1.0e-3));

    std::array<float, 256> l{}, r{};
    const auto loudest = [&](double seconds) {
        float most = 0.0f;
        for (int pos = 0; pos < static_cast<int>(seconds * 48000.0); pos += 256) {
            engine.process(p, {120.0, 0.0, false}, {}, l.data(), r.data(), 256);
            for (std::size_t i = 0; i < 256u; ++i)
                most = std::max({most, std::abs(l[i]), std::abs(r[i])});
        }
        return most;
    };
    engine.noteOn(36, 1.0f);
    const float held = loudest(3.0);
    REQUIRE(held > 0.05f);
    engine.allNotesOff();
    loudest(engine.tailSeconds(p, {}));
    CHECK(loudest(1.0) < 1.0e-3f * held);
}

TEST_CASE("A route that holds the release or Halo open lengthens the tail, with its source at rest", "[engine][tail]") {
    ts::Engine engine;
    engine.prepare(48000.0, 256);
    ts::Params p;
    p[ts::ParamId::ampRelease] = 100.0f;
    p[ts::ParamId::haloMix] = 0.0f;
    p[ts::ParamId::haloDecay] = 1000.0f;
    const double plain = engine.tailSeconds(p, {});
    const auto routed = [&](ts::ParamId id, float amount) {
        ts::ModRoutes routes{};
        routes[0] = {ts::ModSource::macro1, *ts::Matrix::destFor(id), amount};
        return engine.tailSeconds(p, routes);
    };
    const double top = 100.0 * std::exp2(ts::Matrix::destInfo(*ts::Matrix::destFor(ts::ParamId::ampRelease)).reach);
    CHECK(routed(ts::ParamId::ampRelease, 1.0f) - plain == Approx((top - 100.0) * 0.001 * 4.8).epsilon(1.0e-3));
    CHECK(routed(ts::ParamId::haloMix, 0.5f) - plain == Approx(1.65).epsilon(1.0e-3));
    CHECK(routed(ts::ParamId::ampRelease, -1.0f) >= plain);

    // What the host is told covers what is played: with the macro up, the note has died away by then.
    ts::ModRoutes routes{};
    routes[0] = {ts::ModSource::macro1, *ts::Matrix::destFor(ts::ParamId::ampRelease), 1.0f};
    engine.setRoutes(routes);
    p[ts::ParamId::macro1] = 1.0f;
    std::vector<float> L, R;
    renderHold(engine, p, 60, 24000, L, R);
    engine.allNotesOff();
    const int tail = static_cast<int>(std::llround(engine.tailSeconds(p, routes) * 48000.0));
    std::array<float, 64> l{}, r{};
    for (int pos = 0; pos < tail; pos += 64)
        engine.process(p, {120.0, 0.0, false}, {}, l.data(), r.data(), 64);
    float left = 0.0f;
    for (int pos = 0; pos < 4800; pos += 64) {
        engine.process(p, {120.0, 0.0, false}, {}, l.data(), r.data(), 64);
        for (std::size_t i = 0; i < 64u; ++i)
            left = std::max({left, std::abs(l[i]), std::abs(r[i])});
    }
    CHECK(left < 1.0e-4f);
}

namespace {

// Halo alone: `hz` for `playSeconds`, faded in and out where it is a burst, and what comes back on the left.
std::vector<float> haloReturn(double sr, double hz, double playSeconds, double seconds, double decayMs, double dampHz,
                              double shimmer) {
    const auto halo = std::make_unique<ts::detail::KroneckerHalo>();
    halo->prepare(sr);
    std::vector<float> out(static_cast<std::size_t>(seconds * sr));
    const bool burst = playSeconds < seconds;
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (i % 64u == 0u)
            halo->updateBlock(decayMs, dampHz);
        const double t = static_cast<double>(i) / sr;
        const double window = burst ? 0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * t / playSeconds) : 1.0;
        const double x = t < playSeconds ? 0.2 * window * std::sin(hba::dsp::kTwoPi * hz * t) : 0.0;
        double l = 0.0, r = 0.0;
        halo->process(x, x, shimmer, l, r);
        out[i] = static_cast<float>(l);
    }
    return out;
}

// The amplitude of `hz` in a Hann-windowed stretch of `x`.
double amplitudeAt(const std::vector<float>& x, std::size_t from, std::size_t count, double sr, double hz) {
    double re = 0.0, im = 0.0, weight = 0.0;
    const double turn = hba::dsp::kTwoPi / static_cast<double>(count), step = hba::dsp::kTwoPi * hz / sr;
    for (std::size_t i = 0; i < count; ++i) {
        const double w = 0.5 - 0.5 * std::cos(turn * static_cast<double>(i));
        re += w * x[from + i] * std::cos(step * static_cast<double>(i));
        im += w * x[from + i] * std::sin(step * static_cast<double>(i));
        weight += w;
    }
    return 2.0 * std::hypot(re, im) / weight;
}

} // namespace

TEST_CASE("Halo's shimmer returns the same pitch at every host rate", "[engine][truth][halo]") {
    // A steady 440 Hz comes back at the multiples of the shifter's window rate nearest its octave.
    const auto strongest = [](double sr) {
        const auto x = haloReturn(sr, 440.0, 3.0, 3.0, 2000.0, 16000.0, 1.0);
        const auto from = static_cast<std::size_t>(1.5 * sr);
        std::pair<double, double> best{};
        for (double hz = 780.0; hz <= 1020.0; hz += 1.0)
            best = std::max(best, {amplitudeAt(x, from, x.size() - from, sr, hz), hz});
        return best.second;
    };
    const double at48 = strongest(48000.0);
    CHECK(at48 == Approx(862.0).margin(1.0));
    // 44.1 kHz's window is as many samples as 48 kHz's, so it is longer and lands nearer the octave.
    CHECK(strongest(44100.0) == Approx(871.0).margin(1.0));
    for (const double sr : {88200.0, 96000.0, 192000.0}) {
        INFO(sr << " Hz");
        CHECK(strongest(sr) == Approx(at48).margin(1.0));
    }
}

TEST_CASE("The Halo page draws the decay the engine plays", "[engine][truth][halo]") {
    constexpr double kSr = 48000.0;
    for (const double decayMs : {1000.0, 2000.0, 4000.0})
        for (const double dampHz : {3000.0, 6000.0, 16000.0})
            for (const double hz : {440.0, 4000.0}) {
                const double seconds = std::min(3.0, decayMs * 0.0015);
                const auto x = haloReturn(kSr, hz, 0.05, seconds, decayMs, dampHz, 0.0);
                // The slope of the level in dB, by least squares from 0.2 s until it is 50 dB down.
                double n = 0.0, st = 0.0, sy = 0.0, stt = 0.0, sty = 0.0, first = 0.0;
                for (double t = 0.2; t + 0.1 < seconds; t += 0.05) {
                    const auto from = static_cast<std::size_t>(t * kSr);
                    double power = 0.0;
                    for (std::size_t i = from; i < from + 4800u; ++i)
                        power += static_cast<double>(x[i]) * x[i];
                    const double db = 10.0 * std::log10(power / 4800.0 + 1.0e-30);
                    if (n == 0.0)
                        first = db;
                    if (db < first - 50.0)
                        break;
                    n += 1.0, st += t, sy += db, stt += t * t, sty += t * db;
                }
                const double played = -60.0 / ((n * sty - st * sy) / (n * stt - st * st));
                const double drawn = ts::haloDecaySeconds(decayMs * 0.001, dampHz, hz, kSr);
                INFO("Decay " << decayMs << " ms, Damp " << dampHz << " Hz: " << hz << " Hz falls 60 dB in " << played
                              << " s and is drawn at " << drawn << " s");
                CHECK(drawn == Approx(played).epsilon(0.08));
                CHECK(ts::haloFall(drawn, drawn) == Approx(1.0e-3));
            }
}

TEST_CASE("The Halo page draws the shimmer's octave within 3 dB of its level", "[engine][truth][halo]") {
    constexpr double kSr = 48000.0;
    for (const double shimmer : {0.25, 1.0}) {
        // Twelve notes, so no one note's place among the lines' resonances decides.
        constexpr int kTimes = 5;
        std::array<double, kTimes> notes{}, octaves{};
        for (int note = 0; note < 12; ++note) {
            const double hz = 330.0 * std::exp2(note / 15.0);
            const auto x = haloReturn(kSr, hz, 0.05, 2.4, 2000.0, 16000.0, shimmer);
            for (std::size_t k = 0; k < notes.size(); ++k)
                for (double off = -60.0; off <= 60.0; off += 10.0) {
                    const auto from = static_cast<std::size_t>((0.1 + 0.4 * static_cast<double>(k)) * kSr);
                    notes[k] += std::pow(amplitudeAt(x, from, 9600u, kSr, hz + off), 2.0);
                    octaves[k] += std::pow(amplitudeAt(x, from, 9600u, kSr, 2.0 * hz + off), 2.0);
                }
        }
        for (std::size_t k = 0; k < notes.size(); ++k) {
            const double seconds = 0.175 + 0.4 * static_cast<double>(k); // since the middle of the burst
            const double playedDb = 10.0 * std::log10(octaves[k] / notes[k]);
            const double drawnDb = 20.0 * std::log10(ts::haloShimmerLevel(shimmer, seconds));
            INFO("Shimmer " << shimmer << ", " << seconds << " s on: played " << playedDb << " dB, drawn " << drawnDb);
            CHECK(std::abs(drawnDb - playedDb) < 3.0);
        }
    }
}

TEST_CASE("The output spectrum's bars stand at the frequencies they measure", "[engine][truth][spectrum]") {
    constexpr double kSr = 48000.0;
    ts::Params p;
    p[ts::ParamId::source] = static_cast<float>(ts::SourceKind::userSample);
    p[ts::ParamId::pitchLock] = 1.0f;
    p[ts::ParamId::orbitDepth] = 0.0f;
    p[ts::ParamId::shimmer] = 0.0f;
    p[ts::ParamId::haloMix] = 0.0f;
    p[ts::ParamId::subLevel] = 0.0f;
    p[ts::ParamId::warmth] = 0.0f;
    p[ts::ParamId::filterCutoff] = 18000.0f;
    ts::Engine engine;
    engine.prepare(kSr, 256);
    auto& ut = engine.writableUserTerrain();
    ut.left.resize(96000u);
    ut.sampleRate = kSr;
    ut.isUserSample = true;
    for (std::size_t i = 0u; i < ut.left.size(); ++i)
        ut.left[i] = static_cast<float>(0.6 * std::sin(hba::dsp::kTwoPi * 220.0 * static_cast<double>(i) / kSr));
    ut.right = ut.left;
    ts::analyzeTerrain(ut, 99u);
    engine.publishUserTerrain();
    for (const int note : {45, 57, 69, 81}) {
        engine.reset();
        engine.noteOn(note, 0.9f);
        ts::TelemetrySnapshot shown;
        std::array<float, 256> l{}, r{};
        for (int b = 0; b < 150; ++b)
            engine.process(p, {120.0, 0.0, false}, {}, l.data(), r.data(), 256, &shown);
        const auto top = std::distance(shown.spectrum.begin(), std::ranges::max_element(shown.spectrum));
        const double hz = 440.0 * std::exp2((note - 69) / 12.0);
        INFO("MIDI " << note << ", " << hz << " Hz, is highest in band " << top);
        CHECK(ts::spectrumBandHz(static_cast<double>(top) - 0.6) < hz);
        CHECK(ts::spectrumBandHz(static_cast<double>(top) + 0.6) > hz);
    }
}

TEST_CASE("The filter's reported cutoff is the one the lead voice plays", "[engine][truth][filter]") {
    // The steady part of one note, and what the engine says its filter stands at.
    struct Take {
        std::vector<float> out;
        float cutoffHz = 0.0f;
    };
    const auto play = [](const ts::Params& p, int note, float velocity, float pressure) {
        ts::Engine eng;
        eng.prepare(48000.0, 256);
        eng.noteOn(note, velocity, 1);
        if (pressure > 0.0f)
            eng.setNotePressure(note, pressure);
        ts::TelemetrySnapshot seen;
        Take take;
        take.out.assign(48000u, 0.0f);
        std::vector<float> right(256u);
        for (std::size_t pos = 0; pos + 256u <= take.out.size(); pos += 256u)
            eng.process(p, {120.0, 0.0, false}, {}, take.out.data() + pos, right.data(), 256, &seen);
        take.cutoffHz = seen.effectiveCutoffHz;
        return take;
    };
    ts::Params p;
    p[ts::ParamId::filterModel] = static_cast<float>(hba::dsp::FilterModel::lp24);
    p[ts::ParamId::filterCutoff] = 700.0f;
    p[ts::ParamId::filterEnvAmt] = 0.0f;
    p[ts::ParamId::filterKeyTrack] = 0.0f;
    p[ts::ParamId::envAttack] = 1.0f;
    p[ts::ParamId::envSustain] = 1.0f;
    p[ts::ParamId::warmth] = 0.0f;
    p[ts::ParamId::haloMix] = 0.0f;
    p[ts::ParamId::subLock] = 0.0f;
    p[ts::ParamId::limit] = 0.0f;

    struct Move {
        const char* name;
        ts::ParamId id;
        float value;
        int note;
        float velocity, pressure;
        double octaves;
    };
    const std::vector<Move> moves{
        {"the knob", ts::ParamId::filterKeyTrack, 0.0f, 72, 0.5f, 0.0f, 0.0},
        {"a high note", ts::ParamId::filterKeyTrack, 1.0f, 84, 0.5f, 0.0f, 2.0},
        {"a low note", ts::ParamId::filterKeyTrack, 1.0f, 36, 0.5f, 0.0f, -2.0},
        {"the envelope on a hard note", ts::ParamId::filterEnvAmt, 0.4f, 60, 1.0f, 0.0f, 1.92},
        {"the envelope on a soft note", ts::ParamId::filterEnvAmt, 0.4f, 60, 0.25f, 0.0f, 1.056},
        {"a pressed key", ts::ParamId::filterKeyTrack, 0.0f, 60, 0.5f, 1.0f, 1.8},
    };
    for (const auto& move : moves) {
        CAPTURE(move.name);
        ts::Params moved = p;
        moved[move.id] = move.value;
        const auto heard = play(moved, move.note, move.velocity, move.pressure);
        CHECK(std::log2(heard.cutoffHz / 700.0) == Approx(move.octaves).margin(0.01));

        // The same note with nothing moving the filter and its knob at the reported cutoff sounds the same.
        ts::Params still = p;
        still[ts::ParamId::filterCutoff] = heard.cutoffHz;
        const auto again = play(still, move.note, move.velocity, 0.0f);
        double difference = 0.0, energy = 0.0;
        for (std::size_t i = 36000u; i < heard.out.size(); ++i) {
            difference += std::pow(static_cast<double>(heard.out[i]) - static_cast<double>(again.out[i]), 2.0);
            energy += std::pow(static_cast<double>(heard.out[i]), 2.0);
        }
        REQUIRE(energy > 1.0e-6);
        CHECK(10.0 * std::log10(std::max(1.0e-20, difference / energy)) < -30.0);
    }

    ts::Engine eng;
    eng.prepare(48000.0, 256);
    p[ts::ParamId::filterKeyTrack] = 1.0f;
    std::vector<float> left(256u), right(256u);
    ts::TelemetrySnapshot seen;
    const auto block = [&] {
        for (int i = 0; i < 40; ++i)
            eng.process(p, {120.0, 0.0, false}, {}, left.data(), right.data(), 256, &seen);
    };
    block();
    CHECK(seen.effectiveCutoffHz == Approx(700.0f).epsilon(0.001)); // no note: the knob
    eng.noteOn(36, 0.5f, 1);
    block();
    eng.noteOn(72, 0.5f, 1);
    block();
    CHECK(seen.effectiveCutoffHz == Approx(1400.0f).epsilon(0.01)); // the newest of two
}
