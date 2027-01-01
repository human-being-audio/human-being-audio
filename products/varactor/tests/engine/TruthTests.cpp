// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Varactor Empirical DSP Truth Tests:
//   - All 6 Diode-Acid / Nord / Liquid / BP / Notch filter topologies <= 0.05 dB vs analytical H(z)
//   - Nonlinear CdS Vactrol 292e LPG frequency response <= 0.05 dB vs analytical H(z) + dual-exponential decay
//   - All 5 ADAA2 Wavefolder transfer accuracy <= 0.05 dB & aliasing suppression vs naive fold
//   - Polymetric 32-step Sequencer (5x7 loop) & 7-pattern Arpeggiator determinism, slides, ratchets & latch
//   - Paraphonic, MPE isolation, manual PING, extreme fuzz passivity & real-time benchmark
#include "vr/dsp_law.h"
#include "vr/engine.h"
#include "vr/osc_picture.h"
#include "vr/preset.h"

#include "acid_filter.h"
#include "oscillator.h"
#include "sequencer_runtime.h"
#include "vactrol_lpg.h"
#include "wavefolder.h"

#include <hba/core/test/click.h>
#include <hba/core/test/render_clock.h>
#include <hba/core/test/sweep.h>
#include <hba/core/test/held_laws.h>
#include <hba/dsp/probe.h>
#include <hba/dsp/random.h>
#include <hba/dsp/stft.h>
#include <hba/dsp/svf.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <map>
#include <memory>
#include <numbers>
#include <numeric>
#include <utility>
#include <vector>

namespace {

// Hann-windowed whole-cycle single-bin DFT ratio (matches hba::dsp::probe::responseAt accuracy to ~1e-5).
template <typename ProcFn> double probeGainDb(ProcFn&& fn, double freqHz, double sampleRate) {
    const double w = 2.0 * std::numbers::pi_v<double> * freqHz / sampleRate;
    const double period = sampleRate / freqHz;
    const int settle = static_cast<int>(std::ceil(std::max(0.20 * sampleRate, 32.0 * period)));
    const int measure = static_cast<int>(std::lround(48.0 * period));
    const int total = settle + measure;
    constexpr double kAmp = 0.004; // -48 dBFS small-signal linear regime
    std::vector<double> in(static_cast<std::size_t>(total), 0.0);
    std::vector<double> out(static_cast<std::size_t>(total), 0.0);
    for (int i = 0; i < total; ++i)
        in[static_cast<std::size_t>(i)] = kAmp * std::sin(w * static_cast<double>(i));

    fn(in.data(), out.data(), total);

    std::complex<double> inBin{}, outBin{};
    for (int i = 0; i < measure; ++i) {
        const double t = static_cast<double>(settle + i);
        const double hann = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi_v<double> * static_cast<double>(i) /
                                                 static_cast<double>(measure));
        const std::complex<double> ph = std::polar(hann, -w * t);
        inBin += in[static_cast<std::size_t>(settle + i)] * ph;
        outBin += out[static_cast<std::size_t>(settle + i)] * ph;
    }
    const double mag = std::abs(inBin) > 0.0 ? std::abs(outBin / inBin) : 0.0;
    return hba::dsp::probe::toDb(mag);
}

} // namespace

TEST_CASE("All six Acid/Nord/Liquid filter models match vr::law::acidResponse within 0.05 dB",
          "[engine][truth][acid]") {
    constexpr double kSr = 48000.0;
    constexpr std::array<double, 6> kFreqs{80.0, 280.0, 750.0, 1200.0, 2600.0, 7500.0};
    constexpr std::array<double, 3> kResList{0.0, 0.50, 0.85};

    for (int m = 0; m < static_cast<int>(vr::AcidModel::count); ++m) {
        const auto model = static_cast<vr::AcidModel>(m);
        for (double res : kResList) {
            const double cutoff = 1200.0;
            for (double f : kFreqs) {
                const auto h = vr::law::acidResponse(model, cutoff, res, f, kSr);
                const double expectedDb = 20.0 * std::log10(std::max(std::abs(h), 1.0e-9));
                if (expectedDb < -55.0)
                    continue;
                const double measuredDb = probeGainDb(
                    [&](const double* in, double* out, int n) {
                        vr::Engine::measureAcidFilterBlock(model, cutoff, res, 0.0, kSr, in, out, n);
                    },
                    f, kSr);
                INFO("model=" << m << " res=" << res << " f=" << f << "Hz expected=" << expectedDb
                              << "dB measured=" << measuredDb << "dB");
                REQUIRE(std::abs(measuredDb - expectedDb) <= 0.05);
            }
        }
    }
}

TEST_CASE("Vactrol LPG frequency response matches vr::law::lpgResponse within 0.05 dB", "[engine][truth][lpg]") {
    constexpr double kSr = 48000.0;
    constexpr std::array<double, 5> kFreqs{100.0, 450.0, 1200.0, 3200.0, 8000.0};

    for (int m = 0; m < static_cast<int>(vr::LpgMode::count); ++m) {
        const auto mode = static_cast<vr::LpgMode>(m);
        for (double cond : {0.25, 0.72}) {
            const double baseHz = 420.0;
            const double res = 0.45;
            for (double f : kFreqs) {
                const auto h = vr::law::lpgResponse(mode, baseHz, res, cond, f, kSr);
                const double expectedDb = 20.0 * std::log10(std::max(std::abs(h), 1.0e-9));
                if (expectedDb < -55.0)
                    continue;
                const double measuredDb =
                    probeGainDb([&](const double* in, double* out,
                                    int n) { vr::Engine::measureLpgBlock(mode, baseHz, res, cond, kSr, in, out, n); },
                                f, kSr);
                INFO("lpgMode=" << m << " cond=" << cond << " f=" << f << "Hz expected=" << expectedDb
                                << "dB measured=" << measuredDb << "dB");
                REQUIRE(std::abs(measuredDb - expectedDb) <= 0.05);
            }
        }
    }
}

TEST_CASE("All five ADAA2 wavefolders match analytical foldTransfer within 0.05 dB and crush aliasing",
          "[engine][truth][fold]") {
    constexpr double kSr = 96000.0;
    constexpr int kN = 8192;
    std::vector<double> in(kN, 0.0);
    std::vector<double> out(kN, 0.0);
    // Low-frequency 40 Hz sine to verify static transfer fidelity
    for (int i = 0; i < kN; ++i)
        in[static_cast<std::size_t>(i)] = std::sin(2.0 * std::numbers::pi_v<double> * 40.0 * i / kSr);

    for (int m = 0; m < static_cast<int>(vr::FoldModel::count); ++m) {
        const auto model = static_cast<vr::FoldModel>(m);
        const double amt = 0.65;
        const double sym = 0.20;
        vr::Engine::measureWavefolderBlock(model, amt, sym, kSr, in.data(), out.data(), kN);

        const double drive = vr::law::foldDriveGain(amt);
        const double bias = vr::law::foldBiasOffset(sym);
        double refSumSq = 0.0;
        double outSumSq = 0.0;
        for (int i = 512; i < kN; ++i) {
            const double ref = vr::law::foldTransfer(model, in[static_cast<std::size_t>(i)] * drive + bias);
            refSumSq += ref * ref;
            outSumSq += out[static_cast<std::size_t>(i)] * out[static_cast<std::size_t>(i)];
        }
        const double refDb = 10.0 * std::log10(refSumSq + 1.0e-18);
        const double outDb = 10.0 * std::log10(outSumSq + 1.0e-18);
        INFO("foldModel=" << m << " refDb=" << refDb << " outDb=" << outDb);
        REQUIRE(std::abs(outDb - refDb) <= 0.05);
    }

    // Verify ADAA2 aliasing suppression on a hot 1730 Hz sine at 48 kHz
    constexpr double kAliasSr = 48000.0;
    std::vector<double> hiIn(4096, 0.0);
    std::vector<double> adaaOut(4096, 0.0);
    std::vector<double> naiveOut(4096, 0.0);
    const double f0 = 1730.0;
    const double drive = vr::law::foldDriveGain(0.85);
    for (int i = 0; i < 4096; ++i) {
        hiIn[static_cast<std::size_t>(i)] = std::sin(2.0 * std::numbers::pi_v<double> * f0 * i / kAliasSr);
        naiveOut[static_cast<std::size_t>(i)] =
            vr::law::foldTransfer(vr::FoldModel::waveWrap, hiIn[static_cast<std::size_t>(i)] * drive);
    }
    vr::Engine::measureWavefolderBlock(vr::FoldModel::waveWrap, 0.85, 0.0, kAliasSr, hiIn.data(), adaaOut.data(), 4096);

    // Measure energy at an exact non-harmonic aliased frequency (7 * 1730 mod 48000, or 17*1730 -> 29410 -> folded to
    // 18590 Hz)
    auto measureToneEnergy = [&](const std::vector<double>& sig, double fHz) {
        double re = 0.0, im = 0.0;
        const double w = 2.0 * std::numbers::pi_v<double> * fHz / kAliasSr;
        for (int i = 512; i < 4096; ++i) {
            re += sig[static_cast<std::size_t>(i)] * std::cos(w * i);
            im += sig[static_cast<std::size_t>(i)] * std::sin(w * i);
        }
        return std::hypot(re, im);
    };
    const double aliasFreq = 48000.0 - 17.0 * f0; // 18590 Hz
    const double naiveAlias = measureToneEnergy(naiveOut, aliasFreq);
    const double adaaAlias = measureToneEnergy(adaaOut, aliasFreq);
    REQUIRE(adaaAlias < naiveAlias * 0.25); // At least 12 dB aliasing crush on high odd fold!
}

TEST_CASE("Polymetric 32-step Sequencer (5x7) & Arp+Lock advance deterministically", "[engine][seq]") {
    vr::Engine eng;
    eng.prepare(48000.0, 256);

    vr::Params p;
    p[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::seq);
    p[vr::ParamId::seqRate] = 4.0f; // 1/16
    p[vr::ParamId::seqPitchLen] = 5.0f;
    p[vr::ParamId::seqLockLen] = 7.0f;
    p[vr::ParamId::seqLatch] = 1.0f;

    auto seqPat = vr::defaultSeqPattern();
    for (int i = 0; i < 7; ++i)
        seqPat.steps[static_cast<std::size_t>(i)].active = true;
    eng.setSequence(seqPat);

    vr::Transport tr{.bpm = 120.0, .ppq = 0.0, .playing = true};
    vr::Expression expr{};
    std::array<float, 256> l{}, r{};

    // Prime params & press root key
    eng.process(p, tr, expr, l.data(), r.data(), 64);
    eng.noteOn(48, 0.9f, 1);

    bool sawDivergentPolymetry = false;
    float maxPeak = 0.0f;
    for (int b = 0; b < 180; ++b) {
        tr.ppq = (static_cast<double>(b * 256) / 48000.0) * 2.0;
        eng.process(p, tr, expr, l.data(), r.data(), 256);
        const auto& t = eng.telemetry();
        if (t.seqPitchStep >= 0 && t.seqLockStep >= 0 && t.seqPitchStep != t.seqLockStep)
            sawDivergentPolymetry = true;
        maxPeak = std::max(maxPeak, std::max(t.peakL, t.peakR));
        for (int i = 0; i < 256; ++i) {
            REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
            REQUIRE(std::isfinite(r[static_cast<std::size_t>(i)]));
        }
    }
    REQUIRE(sawDivergentPolymetry);
    REQUIRE(maxPeak > 0.02f);

    // Test Arp+Lock across held minor chord
    eng.reset();
    p[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::arpLock);
    p[vr::ParamId::arpPattern] = static_cast<float>(vr::ArpPattern::acid);
    eng.process(p, tr, expr, l.data(), r.data(), 64);
    eng.noteOn(48, 0.85f, 1);
    eng.noteOn(51, 0.85f, 1);
    eng.noteOn(55, 0.85f, 1);

    float arpPeak = 0.0f;
    for (int b = 0; b < 80; ++b) {
        eng.process(p, tr, expr, l.data(), r.data(), 256);
        arpPeak = std::max(arpPeak, std::max(eng.telemetry().peakL, eng.telemetry().peakR));
    }
    REQUIRE(arpPeak > 0.02f);
}

TEST_CASE("Manual PING, Paraphonic mode, MPE isolation, and extreme parameter fuzz stay finite",
          "[engine][stability]") {
    vr::Engine eng;
    eng.prepare(48000.0, 256);
    vr::Params p;
    vr::Transport tr{.bpm = 136.0, .ppq = 0.0, .playing = true};
    vr::Expression expr{};
    std::array<float, 256> l{}, r{};

    // Manual PING on idle engine produces audible vactrol glow and sound
    eng.triggerPing(1.0f);
    float pingPeak = 0.0f;
    float glowPeak = 0.0f;
    for (int b = 0; b < 30; ++b) {
        eng.process(p, tr, expr, l.data(), r.data(), 256);
        pingPeak = std::max(pingPeak, eng.telemetry().peakL);
        glowPeak = std::max(glowPeak, eng.telemetry().vactrolGlow);
    }
    REQUIRE(pingPeak > 0.01f);
    REQUIRE(glowPeak > 0.25f);

    // Paraphonic mode chord produces finite stereo audio
    eng.reset();
    p[vr::ParamId::voiceMode] = static_cast<float>(vr::VoiceMode::para);
    p[vr::ParamId::foldAmount] = 0.88f;
    p[vr::ParamId::acidRes] = 0.92f;
    p[vr::ParamId::acidDrive] = 0.95f;
    p[vr::ParamId::fbAmount] = 0.95f;
    p[vr::ParamId::oscShape] = static_cast<float>(vr::OscShape::feedback);
    eng.noteOn(48, 0.95f, 2);
    eng.noteOn(55, 0.90f, 3);
    eng.noteOn(63, 0.88f, 4);
    eng.setChannelPitchBend(2, 4.0f);
    eng.setChannelPressure(3, 0.9f);
    eng.setChannelSlide(4, -0.7f);

    float paraPeak = 0.0f;
    for (int b = 0; b < 60; ++b) {
        // Sweep all circuit routes & filter models live under hot audio!
        p[vr::ParamId::circuitRoute] = static_cast<float>(b % 4);
        p[vr::ParamId::acidModel] = static_cast<float>(b % 6);
        p[vr::ParamId::foldModel] = static_cast<float>(b % 5);
        eng.process(p, tr, expr, l.data(), r.data(), 256);
        for (int i = 0; i < 256; ++i) {
            REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
            REQUIRE(std::isfinite(r[static_cast<std::size_t>(i)]));
            REQUIRE(std::abs(l[static_cast<std::size_t>(i)]) <= 1.25f);
            REQUIRE(std::abs(r[static_cast<std::size_t>(i)]) <= 1.25f);
        }
        paraPeak = std::max(paraPeak, eng.telemetry().peakL);
    }
    REQUIRE(paraPeak > 0.02f);
}

TEST_CASE("Varactor 6-voice chord 2x oversampling renders well inside real-time budget", "[engine][benchmark]") {
    vr::Engine eng;
    eng.prepare(48000.0, 256);
    vr::Params p;
    p[vr::ParamId::quality] = 1.0f; // 2x OS
    p[vr::ParamId::foldAmount] = 0.65f;
    p[vr::ParamId::acidRes] = 0.60f;
    p[vr::ParamId::chorusMix] = 0.35f;
    p[vr::ParamId::delayMix] = 0.28f;
    p[vr::ParamId::spaceMix] = 0.25f;

    for (int n : {48, 51, 55, 58, 62, 67})
        eng.noteOn(n, 0.85f, 1);

    vr::Transport tr{.bpm = 132.0, .ppq = 0.0, .playing = true};
    vr::Expression expr{};
    std::array<float, 256> l{}, r{};

    constexpr int kBlocks = 188; // ~1.0 second of audio at 48 kHz
    const double t0 = hba::core::test::threadSeconds();
    for (int b = 0; b < kBlocks; ++b)
        eng.process(p, tr, expr, l.data(), r.data(), 256);
    const double elapsed = hba::core::test::threadSeconds() - t0;
    const double audioSec = static_cast<double>(kBlocks * 256) / 48000.0;
    const double xRealtime = audioSec / std::max(1.0e-6, elapsed);
    INFO("6-voice 2x OS chord: " << xRealtime << "x real time (" << (elapsed * 1000.0) << " ms for " << audioSec
                                 << " s)");
    // Floor against gross regressions: shared CI runners measured ~2.1x where Apple Silicon measures ~6.5x.
    REQUIRE(xRealtime > 1.25);
}

TEST_CASE("Pass 1 regressions: Poly/Para/Mono slide, mode switch, sample-0 seq, 192 kHz & extreme ADAA2",
          "[engine][regression]") {
    REQUIRE(vr::Engine::latencyForOversampling(1) == 0);
    REQUIRE(vr::Engine::latencyForOversampling(2) == 2);
    REQUIRE(vr::Engine::latencyForOversampling(4) == 2);

    // 1. Sample-0 syncParams dispatches noteOn into sequencer on very first block without hanging voices
    {
        vr::Engine eng;
        eng.prepare(48000.0, 256);
        vr::Params p;
        p[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::seq);
        p[vr::ParamId::seqLatch] = 1.0f;
        p[vr::ParamId::voiceMode] = static_cast<float>(vr::VoiceMode::poly);
        auto pat = vr::defaultSeqPattern();
        for (int i = 0; i < 8; ++i) {
            pat.steps[static_cast<std::size_t>(i)].active = true;
            pat.steps[static_cast<std::size_t>(i)].semi = static_cast<std::int8_t>((i % 4) * 3);
            pat.steps[static_cast<std::size_t>(i)].slide = (i % 2 == 0);
        }
        eng.setSequence(pat);
        eng.syncParams(p);
        eng.noteOn(48, 0.9f, 1);

        vr::Transport tr{.bpm = 140.0, .ppq = 0.0, .playing = true};
        vr::Expression expr{};
        std::array<float, 256> l{}, r{};
        float peak = 0.0f;
        for (int b = 0; b < 60; ++b) {
            tr.ppq = (static_cast<double>(b * 256) / 48000.0) * (140.0 / 60.0);
            eng.process(p, tr, expr, l.data(), r.data(), 256);
            peak = std::max(peak, eng.telemetry().peakL);
        }
        REQUIRE(peak > 0.02f);

        // Switching seqMode Off mid-sequence must release all sequencer voices cleanly (zero stuck notes!)
        p[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::off);
        p[vr::ParamId::ampRelease] = 20.0f;
        p[vr::ParamId::lpgDecay] = 25.0f;
        p[vr::ParamId::delayMix] = 0.0f;
        p[vr::ParamId::spaceMix] = 0.0f;
        for (int b = 0; b < 120; ++b)
            eng.process(p, tr, expr, l.data(), r.data(), 256);
        REQUIRE(eng.telemetry().activeVoices == 0);
    }

    // 2. Live Poly <-> Para <-> Mono switching + Split Sub + 192 kHz stability + zero NaNs
    for (double sr : {44100.0, 96000.0, 192000.0}) {
        vr::Engine eng;
        eng.prepare(sr, 256);
        vr::Params p;
        p[vr::ParamId::unisonVoices] = 3.0f; // 5x unison
        p[vr::ParamId::subLevel] = 0.8f;
        p[vr::ParamId::foldAmount] = 1.0f;
        p[vr::ParamId::foldSym] = 0.95f;
        p[vr::ParamId::overdrive] = 1.0f;
        p[vr::ParamId::acidRes] = 1.0f;
        p[vr::ParamId::acidDrive] = 1.0f;
        p[vr::ParamId::acidAccent] = 1.0f;
        p[vr::ParamId::chorusMix] = 0.8f;
        p[vr::ParamId::delayMix] = 0.5f;
        p[vr::ParamId::spaceMix] = 0.5f;
        p[vr::ParamId::circuitRoute] = static_cast<float>(vr::CircuitRoute::splitSub);
        eng.syncParams(p);
        eng.noteOn(48, 0.95f, 1);
        eng.noteOn(55, 0.90f, 1);
        eng.noteOn(60, 0.88f, 1);

        vr::Transport tr{.bpm = 132.0, .ppq = 0.0, .playing = true};
        vr::Expression expr{};
        std::array<float, 256> l{}, r{};
        for (int b = 0; b < 24; ++b) {
            p[vr::ParamId::voiceMode] = static_cast<float>(b % 4);
            p[vr::ParamId::circuitRoute] = static_cast<float>((b / 2) % 4);
            eng.process(p, tr, expr, l.data(), r.data(), 256);
            for (int i = 0; i < 256; ++i) {
                REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
                REQUIRE(std::isfinite(r[static_cast<std::size_t>(i)]));
            }
        }
    }

    // 3. Wavefolder ADAA2 extreme input + NaN guard + turning points remain finite and bounded
    {
        std::array<double, 128> in{};
        std::array<double, 128> out{};
        for (int i = 0; i < 128; ++i)
            in[static_cast<std::size_t>(i)] = std::sin(static_cast<double>(i) * 0.25) * 4.0;
        in[32] = std::numeric_limits<double>::quiet_NaN();
        in[64] = std::numeric_limits<double>::infinity();
        for (int m = 0; m < static_cast<int>(vr::FoldModel::count); ++m) {
            vr::Engine::measureWavefolderBlock(static_cast<vr::FoldModel>(m), 1.0, 0.8, 48000.0, in.data(), out.data(),
                                               128);
            for (double y : out) {
                REQUIRE(std::isfinite(y));
                REQUIRE(std::abs(y) < 3.0);
            }
        }
    }
}

TEST_CASE("Pass 2 regressions: Legato retrigger, Saw/Pulse feedback stability, LPG note-off continuity, TouchPlay "
          "after a reset, swung seek prob",
          "[engine][regression]") {
    constexpr double kSr = 48000.0;
    std::array<float, 256> l{}, r{};
    vr::Transport tr{.bpm = 120.0, .ppq = 0.0, .playing = true};
    vr::Expression expr{};

    // 1. VoiceMode::legato detached note during release tail must retrigger and stay audible while held
    {
        vr::Engine eng;
        eng.prepare(kSr, 256);
        vr::Params p;
        p[vr::ParamId::voiceMode] = static_cast<float>(vr::VoiceMode::legato);
        p[vr::ParamId::ampAttack] = 2.0f;
        p[vr::ParamId::ampSustain] = 0.85f;
        p[vr::ParamId::ampRelease] = 800.0f;
        p[vr::ParamId::delayMix] = 0.0f;
        p[vr::ParamId::spaceMix] = 0.0f;
        eng.syncParams(p);

        eng.noteOn(48, 0.9f, 1);
        for (int b = 0; b < 8; ++b)
            eng.process(p, tr, expr, l.data(), r.data(), 256);
        eng.noteOff(48, 1);
        // Process brief release so ampEnv.value > 0.02 while gate == false
        for (int b = 0; b < 4; ++b)
            eng.process(p, tr, expr, l.data(), r.data(), 256);
        // Detached Note 2 must retrigger ampEnv and sustain indefinitely!
        eng.noteOn(55, 0.9f, 1);
        for (int b = 0; b < 240; ++b) // > 1.25s (longer than ampRelease)
            eng.process(p, tr, expr, l.data(), r.data(), 256);
        REQUIRE(eng.telemetry().ampEnvPeak > 0.70f);
        REQUIRE(eng.telemetry().peakL > 0.02f);
    }

    // 2. Saw & Pulse with positive fbAmount must have zero Nyquist limit-cycle chatter
    for (vr::OscShape sh : {vr::OscShape::saw, vr::OscShape::pulse}) {
        vr::Engine eng;
        eng.prepare(kSr, 256);
        vr::Params p;
        p[vr::ParamId::oscShape] = static_cast<float>(sh);
        p[vr::ParamId::fbAmount] = 0.45f;
        p[vr::ParamId::foldAmount] = 0.0f;
        p[vr::ParamId::foldMix] = 0.0f;
        p[vr::ParamId::lpgMode] = static_cast<float>(vr::LpgMode::lp);
        p[vr::ParamId::lpgCutoff] = 18000.0f;
        p[vr::ParamId::acidModel] = static_cast<float>(vr::AcidModel::bypass);
        p[vr::ParamId::chorusMix] = 0.0f;
        p[vr::ParamId::delayMix] = 0.0f;
        p[vr::ParamId::spaceMix] = 0.0f;
        p[vr::ParamId::quality] = 0.0f; // 1x OS exposes any raw oscillator chatter directly
        eng.syncParams(p);
        eng.noteOn(45, 0.9f, 1); // A2 = 110 Hz
        for (int b = 0; b < 8; ++b)
            eng.process(p, tr, expr, l.data(), r.data(), 256);
        // Measure alternating-sign Nyquist energy (mean |x[n] - 2*x[n-1] + x[n-2]| vs signal RMS)
        double sigSq = 0.0;
        double nyqSq = 0.0;
        for (int i = 2; i < 256; ++i) {
            const double x0 = l[static_cast<std::size_t>(i)];
            const double x1 = l[static_cast<std::size_t>(i - 1)];
            const double x2 = l[static_cast<std::size_t>(i - 2)];
            sigSq += x0 * x0;
            const double hp2 = 0.25 * (x0 - 2.0 * x1 + x2);
            nyqSq += hp2 * hp2;
        }
        REQUIRE(sigSq > 1.0e-3);
        REQUIRE(std::sqrt(nyqSq / sigSq) < 0.18);
    }

    // 3. LpgMode::both with low ampSustain must NOT jump upward on noteOff!
    {
        vr::Engine eng;
        eng.prepare(kSr, 256);
        vr::Params p;
        p[vr::ParamId::oscShape] = static_cast<float>(vr::OscShape::sine);
        p[vr::ParamId::fmIndex] = 0.0f;
        p[vr::ParamId::foldAmount] = 0.0f;
        p[vr::ParamId::lpgMode] = static_cast<float>(vr::LpgMode::both);
        p[vr::ParamId::lpgDecay] = 400.0f;
        p[vr::ParamId::ampAttack] = 2.0f;
        p[vr::ParamId::ampDecay] = 40.0f;
        p[vr::ParamId::ampSustain] = 0.05f;
        p[vr::ParamId::ampRelease] = 80.0f;
        p[vr::ParamId::chorusMix] = 0.0f;
        p[vr::ParamId::delayMix] = 0.0f;
        p[vr::ParamId::spaceMix] = 0.0f;
        eng.syncParams(p);
        eng.noteOn(60, 0.9f, 1); // C4 = 261.6 Hz (>1.4 cycles per 256-sample block)
        for (int b = 0; b < 20; ++b)
            eng.process(p, tr, expr, l.data(), r.data(), 256);
        float peakBeforeOff = 0.0f;
        for (int b = 0; b < 2; ++b) {
            eng.process(p, tr, expr, l.data(), r.data(), 256);
            peakBeforeOff = std::max(peakBeforeOff, eng.telemetry().peakL);
        }
        eng.noteOff(60, 1);
        float peakAfterOff = 0.0f;
        for (int b = 0; b < 2; ++b) {
            eng.process(p, tr, expr, l.data(), r.data(), 256);
            peakAfterOff = std::max(peakAfterOff, eng.telemetry().peakL);
        }
        REQUIRE(peakBeforeOff > 0.001f);
        REQUIRE(peakAfterOff <= peakBeforeOff * 1.05f + 1.0e-4f);
    }

    // 4. reset() must clear TouchPlay state so next identical setTouchPlayState plays audio
    {
        vr::Engine eng;
        eng.prepare(kSr, 256);
        vr::Params p;
        eng.syncParams(p);
        eng.setTouchPlayState(true, 48, 2);
        for (int b = 0; b < 6; ++b)
            eng.process(p, tr, expr, l.data(), r.data(), 256);
        eng.reset();
        eng.syncParams(p);
        eng.setTouchPlayState(true, 48, 2);
        float peak = 0.0f;
        for (int b = 0; b < 10; ++b) {
            eng.process(p, tr, expr, l.data(), r.data(), 256);
            peak = std::max(peak, eng.telemetry().peakL);
        }
        REQUIRE(peak > 0.01f);
    }

    // 5. Swung seek landing in [1.0, 1.0 + swingAmt) must respect step probability == 0
    {
        vr::Engine eng;
        eng.prepare(kSr, 256);
        vr::Params p;
        p[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::seq);
        p[vr::ParamId::seqRate] = 4.0f; // 1/16 (0.25 quarters/step)
        p[vr::ParamId::seqSwing] = 1.0f;
        p[vr::ParamId::seqLatch] = 1.0f;
        p[vr::ParamId::seqPitchLen] = 2.0f;
        p[vr::ParamId::seqLockLen] = 2.0f;
        vr::SeqPattern pat{};
        for (int i = 0; i < 2; ++i) {
            pat.steps[static_cast<std::size_t>(i)].active = true;
            pat.steps[static_cast<std::size_t>(i)].prob = 0; // MUST NEVER FIRE!
            pat.steps[static_cast<std::size_t>(i)].ratchet = 2;
        }
        eng.setSequence(pat);
        eng.syncParams(p);
        // Start at phaseSteps = 1.1 (ppq = 1.1 * 0.25 = 0.275), inside swung step 0!
        vr::Transport trSwing{.bpm = 120.0, .ppq = 0.275, .playing = true};
        float peak = 0.0f;
        for (int b = 0; b < 12; ++b) {
            eng.process(p, trSwing, expr, l.data(), r.data(), 256);
            trSwing.ppq += (256.0 / kSr) * 2.0;
            peak = std::max(peak, eng.telemetry().peakL);
        }
        REQUIRE(peak < 1.0e-5f);
    }
}

TEST_CASE("Pass 3 regressions: PolyBLEP Hard Sync, oversampling-invariant Acid cutoff, diffused SpaceFx sleep & crisp "
          "membrane punch",
          "[engine][regression]") {
    constexpr double kSr = 48000.0;
    std::array<float, 256> l{}, r{};
    vr::Transport tr{.bpm = 128.0, .ppq = 0.0, .playing = true};
    vr::Expression expr{};

    // 1. Hard Sync PolyBLEP keeps 1x OS high-frequency Nyquist aliasing tightly controlled
    {
        vr::Engine eng;
        eng.prepare(kSr, 256);
        vr::Params p;
        p[vr::ParamId::oscShape] = static_cast<float>(vr::OscShape::saw);
        p[vr::ParamId::xmodMode] = static_cast<float>(vr::XModMode::sync);
        p[vr::ParamId::fmIndex] = 0.65f;
        p[vr::ParamId::foldAmount] = 0.0f;
        p[vr::ParamId::foldMix] = 0.0f;
        p[vr::ParamId::lpgMode] = static_cast<float>(vr::LpgMode::lp);
        p[vr::ParamId::lpgCutoff] = 18000.0f;
        p[vr::ParamId::acidModel] = static_cast<float>(vr::AcidModel::bypass);
        p[vr::ParamId::chorusMix] = 0.0f;
        p[vr::ParamId::delayMix] = 0.0f;
        p[vr::ParamId::spaceMix] = 0.0f;
        p[vr::ParamId::quality] = 0.0f; // 1x OS
        eng.syncParams(p);
        eng.noteOn(69, 0.9f, 1); // A4 = 440 Hz
        for (int b = 0; b < 8; ++b)
            eng.process(p, tr, expr, l.data(), r.data(), 256);
        double sigSq = 0.0;
        double nyqSq = 0.0;
        for (int i = 2; i < 256; ++i) {
            const double x0 = l[static_cast<std::size_t>(i)];
            const double x1 = l[static_cast<std::size_t>(i - 1)];
            const double x2 = l[static_cast<std::size_t>(i - 2)];
            sigSq += x0 * x0;
            const double hp2 = 0.25 * (x0 - 2.0 * x1 + x2);
            nyqSq += hp2 * hp2;
        }
        REQUIRE(sigSq > 1.0e-3);
        REQUIRE(std::sqrt(nyqSq / sigSq) < 0.20);
    }

    // 2. Acid BP / Acid 18 cutoff sweep is oversampling-invariant across 1x, 2x and 4x Quality (no 42/84 kHz jump!)
    {
        auto measureRms = [&](float qualityVal) {
            vr::Engine eng;
            eng.prepare(kSr, 256);
            vr::Params p;
            p[vr::ParamId::oscShape] = static_cast<float>(vr::OscShape::saw);
            p[vr::ParamId::foldAmount] = 0.30f;
            p[vr::ParamId::acidModel] = static_cast<float>(vr::AcidModel::acidBp);
            p[vr::ParamId::acidCutoff] = 1800.0f;
            p[vr::ParamId::acidRes] = 0.55f;
            p[vr::ParamId::acidEnvAmt] = 0.90f;
            p[vr::ParamId::acidAccent] = 0.85f;
            p[vr::ParamId::lpgCutoff] = 4500.0f;
            p[vr::ParamId::chorusMix] = 0.0f;
            p[vr::ParamId::delayMix] = 0.0f;
            p[vr::ParamId::spaceMix] = 0.0f;
            p[vr::ParamId::quality] = qualityVal;
            eng.syncParams(p);
            eng.noteOn(48, 0.96f, 1);
            double sumSq = 0.0;
            for (int b = 0; b < 16; ++b) {
                eng.process(p, tr, expr, l.data(), r.data(), 256);
                for (int i = 0; i < 256; ++i)
                    sumSq += static_cast<double>(l[static_cast<std::size_t>(i)]) * l[static_cast<std::size_t>(i)];
            }
            return std::sqrt(sumSq / (16.0 * 256.0));
        };
        const double rms1x = measureRms(0.0f);
        const double rms2x = measureRms(1.0f);
        const double rms4x = measureRms(2.0f);
        INFO("rms1x=" << rms1x << " rms2x=" << rms2x << " rms4x=" << rms4x);
        REQUIRE(rms1x > 0.015);
        // 2x vs 4x must stay closely matched (proves cutoff does NOT scale with osFs to 42/84 kHz!),
        // and 1x stays within bilinear Nyquist tolerance.
        REQUIRE(std::abs(20.0 * std::log10(rms2x / rms1x)) < 3.5);
        REQUIRE(std::abs(20.0 * std::log10(rms4x / rms2x)) < 1.5);
    }

    // 3. Diffused 8-line Hadamard Dark Space + 4-voice Ensemble produces rich stereo width and sleeps cleanly to zero
    {
        vr::Engine eng;
        eng.prepare(kSr, 256);
        vr::Params p;
        p[vr::ParamId::lpgMode] = static_cast<float>(vr::LpgMode::ping);
        p[vr::ParamId::lpgDecay] = 90.0f;
        p[vr::ParamId::ampRelease] = 80.0f;
        p[vr::ParamId::chorusMix] = 0.45f;
        p[vr::ParamId::delayMix] = 0.0f;
        p[vr::ParamId::spaceMix] = 0.65f;
        p[vr::ParamId::spaceDecay] = 0.45f;
        eng.syncParams(p);
        eng.triggerPing(1.0f);

        double stereoDiffSq = 0.0;
        double maxAbs = 0.0;
        for (int b = 0; b < 80; ++b) {
            eng.process(p, tr, expr, l.data(), r.data(), 256);
            for (int i = 0; i < 256; ++i) {
                const double sl = l[static_cast<std::size_t>(i)];
                const double sr = r[static_cast<std::size_t>(i)];
                REQUIRE(std::isfinite(sl));
                REQUIRE(std::isfinite(sr));
                stereoDiffSq += (sl - sr) * (sl - sr);
                maxAbs = std::max(maxAbs, std::max(std::abs(sl), std::abs(sr)));
            }
        }
        REQUIRE(stereoDiffSq > 1.0e-3);
        REQUIRE(maxAbs < 1.25);

        // Drain reverb tail to silence and verify idle sleep reaches zero cleanly
        for (int b = 0; b < 600; ++b)
            eng.process(p, tr, expr, l.data(), r.data(), 256);
        float tailPeak = 0.0f;
        for (int i = 0; i < 256; ++i)
            tailPeak = std::max(
                tailPeak, std::max(std::abs(l[static_cast<std::size_t>(i)]), std::abs(r[static_cast<std::size_t>(i)])));
        REQUIRE(tailPeak < 1.0e-5f);
    }
}

namespace {

// One step as the sequencer played it: where its two lanes stood, and what it struck.
struct PlayedStep {
    int pitchStep = -1, lockStep = -1;
    int hits = 0;
    bool accent = false;
    bool glidedInto = false;
};

std::vector<PlayedStep> playSteps(const vr::SeqPattern& pattern, int pitchLen, int lockLen, int steps) {
    constexpr double kSr = 48000.0, kBpm = 120.0;
    constexpr int kStepSamples = 6000; // a sixteenth
    constexpr int kChunk = 32;
    vr::Params p;
    p[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::seq);
    p[vr::ParamId::seqRate] = 4.0f;
    p[vr::ParamId::seqSwing] = 0.0f;
    p[vr::ParamId::seqPitchLen] = static_cast<float>(pitchLen);
    p[vr::ParamId::seqLockLen] = static_cast<float>(lockLen);
    vr::dsp::SequencerRuntime seq;
    vr::dsp::SeqEventQueue events;
    seq.keyDown(48, 0.8f, false, 1);
    std::vector<PlayedStep> played(static_cast<std::size_t>(steps));
    for (int pos = 0; pos < steps * kStepSamples; pos += kChunk) {
        seq.advance(kChunk, kSr, kBpm, false, 0.0, kChunk / kSr, p, pattern, events);
        auto& step = played[static_cast<std::size_t>(seq.currentStepIdx)];
        step.pitchStep = seq.pitchStep;
        step.lockStep = seq.lockStep;
        for (int e = 0; e < events.count; ++e) {
            const auto& event = events.items[static_cast<std::size_t>(e)];
            if (event.kind == vr::dsp::SeqEvent::Kind::noteOff)
                continue;
            step.accent = event.accent;
            step.glidedInto |= event.kind == vr::dsp::SeqEvent::Kind::slideTo;
            ++step.hits;
        }
    }
    return played;
}

// The default pattern with a ratchet and a silenced step in each half of its first 16.
vr::SeqPattern markedPattern() {
    auto pattern = vr::defaultSeqPattern();
    pattern.steps[3].ratchet = 3;
    pattern.steps[5].prob = 0;
    pattern.steps[11].ratchet = 2;
    pattern.steps[14].prob = 0;
    return pattern;
}

} // namespace

TEST_CASE("The step pictures mark what the sequencer plays, whatever the two loop lengths", "[engine][seq]") {
    const auto pattern = markedPattern();
    for (const auto& [pitchLen, lockLen] : {std::pair{16, 7}, std::pair{7, 16}, std::pair{16, 16}, std::pair{16, 8}}) {
        CAPTURE(pitchLen, lockLen);
        const int steps = std::lcm(pitchLen, lockLen);
        const auto played = playSteps(pattern, pitchLen, lockLen, steps);
        std::array<int, vr::kSeqMaxSteps> struck{}, accented{};
        const vr::SeqMarks* before = nullptr;
        std::vector<vr::SeqMarks> locks;
        for (int i = 0; i < vr::kSeqMaxSteps; ++i)
            locks.push_back(vr::seqMarks(pattern, i, pitchLen, lockLen));
        for (int i = 0; i < steps; ++i) {
            const auto& step = played[static_cast<std::size_t>(i)];
            const auto& lock = locks[static_cast<std::size_t>(step.lockStep)];
            CAPTURE(i, step.pitchStep, step.lockStep);
            REQUIRE(lock.locked);
            const bool note = locks[static_cast<std::size_t>(step.pitchStep)].note && lock.prob > 0;
            CHECK(step.hits == (note ? lock.ratchet : 0));
            if (note) {
                CHECK(step.accent == lock.accent);
                CHECK(step.glidedInto == (before != nullptr && before->slide));
                ++struck[static_cast<std::size_t>(step.pitchStep)];
                accented[static_cast<std::size_t>(step.pitchStep)] += step.accent ? 1 : 0;
            }
            before = note ? &lock : nullptr;
        }
        for (int i = 0; i < vr::kSeqMaxSteps; ++i) {
            CAPTURE(i);
            const auto& marks = locks[static_cast<std::size_t>(i)];
            if (i >= lockLen) {
                CHECK_FALSE((marks.locked || marks.accent || marks.slide || marks.ratchet > 1));
            }
            // A note's own bar is accented when each time it sounds it is.
            if (struck[static_cast<std::size_t>(i)] == steps / pitchLen) {
                CHECK(marks.accentedNote == (accented[static_cast<std::size_t>(i)] == steps / pitchLen));
            }
        }
    }
}

TEST_CASE("Turning one lane moves what that lane plays and leaves the other", "[engine][seq]") {
    const auto pattern = markedPattern();
    constexpr int kPitchLen = 16, kLockLen = 7, kSteps = 112;
    const auto was = playSteps(pattern, kPitchLen, kLockLen, kSteps);
    const auto notes = vr::turnedLane(pattern, vr::SeqLane::notes, kPitchLen, 1);
    const auto locks = vr::turnedLane(pattern, vr::SeqLane::locks, kLockLen, 1);
    const auto turnedNotes = playSteps(notes, kPitchLen, kLockLen, kSteps);
    const auto turnedLocks = playSteps(locks, kPitchLen, kLockLen, kSteps);
    // Both lanes turned by one step play the whole pattern one step later, but for what the first step glides out of.
    const auto both = playSteps(vr::turnedLane(notes, vr::SeqLane::locks, kLockLen, 1), kPitchLen, kLockLen, kSteps);
    for (std::size_t i = 1; i < both.size(); ++i) {
        CAPTURE(i);
        CHECK(both[i].hits == was[i - 1].hits);
        CHECK(both[i].accent == was[i - 1].accent);
        if (i > 1) {
            CHECK(both[i].glidedInto == was[i - 1].glidedInto);
        }
    }
    for (std::size_t i = 0; i < was.size(); ++i) {
        CAPTURE(i);
        if (was[i].hits > 0 && turnedNotes[i].hits > 0) {
            CHECK(turnedNotes[i].hits == was[i].hits);
            CHECK(turnedNotes[i].accent == was[i].accent);
        }
        const auto step = static_cast<std::size_t>(was[i].pitchStep);
        CHECK(locks.steps[step].active == pattern.steps[step].active);
        CHECK(locks.steps[step].semi == pattern.steps[step].semi);
    }
    CHECK(vr::turnedLane(locks, vr::SeqLane::locks, kLockLen, -1) == pattern);
    CHECK(vr::turnedLane(notes, vr::SeqLane::notes, kPitchLen, -1) == pattern);
}

TEST_CASE("A Touch Play chord and the keyboard each hold their own notes", "[engine][touch]") {
    using vr::VoiceMode;
    constexpr std::array kModes{VoiceMode::poly, VoiceMode::para, VoiceMode::mono, VoiceMode::legato};
    using Notes = std::vector<int>;
    struct Rig {
        vr::Engine engine;
        vr::Params params;
        explicit Rig(VoiceMode mode) {
            engine.prepare(48000.0, 256);
            engine.setOversamplingOverride(1);
            params[vr::ParamId::ampRelease] = 20.0f;
            params[vr::ParamId::lpgDecay] = 25.0f;
            set(mode);
        }
        void set(VoiceMode mode) { params[vr::ParamId::voiceMode] = static_cast<float>(mode); }
        // The notes still playing once the last change has settled.
        Notes sounding() {
            std::array<float, 256> l{}, r{};
            for (int b = 0; b < 130; ++b)
                engine.process(params, {}, {}, l.data(), r.data(), 256);
            Notes notes;
            for (const auto& voice : engine.telemetry().voices)
                if (voice.active)
                    notes.push_back(voice.midiNote);
            std::ranges::sort(notes);
            return notes;
        }
    };
    for (const auto mode : kModes) {
        CAPTURE(static_cast<int>(mode));
        const auto poly = [](VoiceMode m) { return m == VoiceMode::poly || m == VoiceMode::para; };
        Rig rig(mode);
        auto& engine = rig.engine;
        REQUIRE(rig.sounding().empty());

        // The keyboard plays and lets go of the chord's own note.
        engine.setTouchPlayState(true, 60);
        CHECK(rig.sounding() == Notes{60});
        engine.noteOn(60, 0.9f, 1);
        CHECK(rig.sounding() == (poly(mode) ? Notes{60, 60} : Notes{60}));
        engine.noteOff(60, 1);
        CHECK(rig.sounding() == Notes{60});

        // The chord ends over a key held at its note.
        engine.noteOn(60, 0.9f, 1);
        rig.sounding();
        engine.setTouchPlayState(false, 60);
        CHECK(rig.sounding() == Notes{60});
        engine.noteOff(60, 1);
        CHECK(rig.sounding().empty());

        // All Notes Off, from one member's channel and from the master's, lets go of the keyboard's notes alone.
        engine.setTouchPlayState(true, 60);
        engine.noteOn(72, 0.9f, 3);
        rig.sounding();
        engine.allNotesOff(3);
        CHECK(rig.sounding() == Notes{60});
        engine.noteOn(72, 0.9f, 1);
        engine.noteOn(60, 0.9f, 3);
        rig.sounding();
        engine.allNotesOff();
        CHECK(rig.sounding() == Notes{60});

        // The pedal is the keyboard's too.
        engine.setSustain(true);
        engine.setTouchPlayState(false, 60);
        CHECK(rig.sounding().empty());

        if (!poly(mode)) {
            for (const auto next : {VoiceMode::poly, VoiceMode::para}) {
                CAPTURE(static_cast<int>(next));
                for (const int low : {48, 60}) {
                    CAPTURE(low);
                    Rig keys(mode);
                    keys.engine.syncParams(keys.params);
                    keys.engine.noteOn(low, 0.6f, 2);
                    keys.engine.noteOn(55, 0.7f, 3);
                    keys.engine.noteOn(60, 0.8f, 4);
                    keys.engine.noteOff(55, 3);
                    REQUIRE(keys.sounding() == Notes{60});
                    keys.set(next);
                    CHECK(keys.sounding() == Notes{low, 60});
                    keys.engine.noteOff(60, 4);
                    CHECK(keys.sounding() == Notes{low});
                    keys.engine.noteOff(low, 2);
                    CHECK(keys.sounding().empty());
                }
            }
        }

        // A held chord plays on in whichever mode is chosen next, and once the sequencer has played it.
        const auto chord = [&](VoiceMode m) { return poly(m) ? Notes{60, 63, 67, 70} : Notes{70}; };
        for (const auto next : kModes) {
            CAPTURE(static_cast<int>(next));
            Rig held(mode);
            held.engine.noteOn(48, 0.9f, 1);
            held.sounding();
            held.engine.setTouchPlayState(true, 60, 2);
            held.engine.noteOff(48, 1);
            REQUIRE(held.sounding() == chord(mode));
            held.set(next);
            CHECK(held.sounding() == chord(next));
            held.params[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::arp);
            held.sounding();
            held.params[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::off);
            CHECK(held.sounding() == chord(next));
            held.engine.setTouchPlayState(false, 60, 2);
            CHECK(held.sounding().empty());
        }
    }
}

TEST_CASE("Seq and arp notes follow their source MPE channel through transposition", "[engine][seq][mpe]") {
    enum class Gesture { bend, pressure, slide };
    for (auto mode : {vr::SeqMode::seq, vr::SeqMode::arp, vr::SeqMode::arpLock}) {
        CAPTURE(mode);
        const auto take = [mode](int member, Gesture gesture) {
            vr::Engine eng;
            eng.prepare(48000.0, 256);
            vr::Params p;
            p[vr::ParamId::seqMode] = static_cast<float>(mode);
            p[vr::ParamId::seqLatch] = 0.f;
            auto seq = vr::defaultSeqPattern();
            seq.steps[0].active = true;
            seq.steps[0].semi = 7;
            eng.setSequence(seq);
            vr::Transport tr{.bpm = 120.0, .ppq = 0.0, .playing = true};
            std::array<float, 256> l{}, r{};
            eng.process(p, tr, {}, l.data(), r.data(), 256);
            eng.noteOn(48, 0.85f, 3);
            vr::ModRoutes routes{};
            routes[0] = vr::Matrix::route(vr::ModSource::pressure, vr::ParamId::foldAmount, 0.65f);
            routes[1] = vr::Matrix::route(vr::ModSource::slide, vr::ParamId::foldAmount, 0.65f);
            eng.setRoutes(routes);
            switch (gesture) {
            case Gesture::bend:
                eng.setChannelPitchBend(member, 7.f);
                break;
            case Gesture::pressure:
                eng.setNotePressure(48, 0.9f, member);
                break;
            case Gesture::slide:
                eng.setChannelSlide(member, 0.9f);
                break;
            }
            for (int b = 1; b < 12; ++b) {
                tr.ppq = b * 256.0 / 24000.0;
                eng.process(p, tr, {}, l.data(), r.data(), 256);
            }
            return l;
        };
        for (auto gesture : {Gesture::bend, Gesture::pressure, Gesture::slide}) {
            CAPTURE(gesture);
            const auto neighbour = take(2, gesture);
            CHECK((take(3, gesture) != neighbour));
            CHECK((take(4, gesture) == neighbour));
        }
    }
}

TEST_CASE("The sequence keeps the song's tempo from 20 to 400 BPM, with the transport running or not",
          "[engine][seq]") {
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 64;
    vr::Params p;
    p[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::seq);
    p[vr::ParamId::seqRate] = 0.0f; // a quarter note
    p[vr::ParamId::seqGate] = 0.3f;
    p[vr::ParamId::lpgMode] = static_cast<float>(vr::LpgMode::lp);
    p[vr::ParamId::ampRelease] = 5.0f;
    for (auto id : {vr::ParamId::delayMix, vr::ParamId::spaceMix, vr::ParamId::chorusMix})
        p[id] = 0.0f;
    vr::SeqPattern pattern{};
    for (auto& step : pattern.steps)
        step.active = true;

    for (double bpm : {20.0, 25.0, 120.0, 350.0, 400.0}) {
        for (bool playing : {true, false}) {
            CAPTURE(bpm, playing);
            auto engine = std::make_unique<vr::Engine>();
            engine->prepare(kSr, kBlock);
            engine->setOversamplingOverride(1);
            engine->setSequence(pattern);
            engine->syncParams(p);
            engine->noteOn(48, 0.9f);
            constexpr int kBeats = 8;
            const double beat = 60.0 / bpm * kSr;
            std::vector<float> audio;
            std::array<float, kBlock> l{}, r{};
            while (static_cast<double>(audio.size()) < kBeats * beat) {
                const double ppq = static_cast<double>(audio.size()) / beat;
                engine->process(p, {bpm, playing ? ppq : 0.0, playing}, {}, l.data(), r.data(), kBlock);
                audio.insert(audio.end(), l.begin(), l.end());
            }
            const auto peak = [&](double fromBeat, double toBeat) {
                float most = 0.0f;
                for (auto i = static_cast<std::size_t>(fromBeat * beat); i < static_cast<std::size_t>(toBeat * beat);
                     ++i)
                    most = std::max(most, std::abs(audio[i]));
                return most;
            };
            // Each beat sounds for its gate, 30 % of it, and is silent before the next.
            for (int b = 0; b < kBeats; ++b) {
                CAPTURE(b);
                CHECK(peak(b + 0.05, b + 0.28) > 0.02f);
                CHECK(peak(b + 0.7, b + 0.98) < 0.002f);
            }
        }
    }
}

namespace {

// A latched sequence under a host, advanced as the engine advances it, 32 samples at a time.
struct LatchedSeq {
    struct Strike {
        double ppq = 0.0;
        int step = 0;
        bool slid = false;
        double heldBeats = 0.0;
    };
    static constexpr double kSr = 48000.0;
    static constexpr int kChunk = 32;

    vr::Params params;
    vr::SeqPattern pattern{};
    vr::dsp::SequencerRuntime seq;
    std::vector<Strike> strikes;
    int sounding = 0;
    int mostSounding = 0;
    double blockSeconds = kChunk / kSr; // the host's whole block, of one chunk or more

    LatchedSeq() {
        params[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::seq);
        params[vr::ParamId::seqLatch] = 1.0f;
        params[vr::ParamId::seqRate] = 4.0f; // 1/16
        for (auto& step : pattern.steps)
            step.active = true;
    }

    void chunk(double bpm, double ppq, bool playing, int samples = kChunk) {
        using Kind = vr::dsp::SeqEvent::Kind;
        vr::dsp::SeqEventQueue events;
        seq.advance(samples, kSr, bpm, playing, playing ? ppq : 0.0, blockSeconds, params, pattern, events);
        for (int e = 0; e < events.count; ++e) {
            const auto kind = events.items[static_cast<std::size_t>(e)].kind;
            if (kind == Kind::noteOff) {
                --sounding;
                if (!strikes.empty())
                    strikes.back().heldBeats = ppq - strikes.back().ppq;
                continue;
            }
            sounding += kind == Kind::noteOn ? 1 : 0;
            mostSounding = std::max(mostSounding, sounding);
            strikes.push_back({ppq, seq.lockStep, kind == Kind::slideTo});
        }
    }

    // A steady tempo from `ppq` for `beats`; the position it ends at.
    double play(double bpm, double ppq, double beats, bool playing = true) {
        const int chunks = static_cast<int>(std::lround(beats * 60.0 / bpm * kSr / kChunk));
        const double chunkBeats = kChunk / kSr * bpm / 60.0;
        for (int c = 0; c < chunks; ++c)
            chunk(bpm, ppq + c * chunkBeats, playing);
        return ppq + chunks * chunkBeats;
    }

    // Every line of the grid in [from, to) struck once, within `late` beats of it, by the step the song has there.
    void checkGrid(double from, double to, double stepQuarters, double late) const {
        std::vector<Strike> there;
        for (const auto& strike : strikes)
            if (strike.ppq >= from - 1.0e-9 && strike.ppq < to - 1.0e-9)
                there.push_back(strike);
        const int first = static_cast<int>(std::ceil(from / stepQuarters - 1.0e-6));
        const int last = static_cast<int>(std::ceil(to / stepQuarters - 1.0e-6));
        REQUIRE(static_cast<int>(there.size()) == last - first);
        for (int i = first; i < last; ++i) {
            const auto& strike = there[static_cast<std::size_t>(i - first)];
            CAPTURE(i, strike.ppq, strike.step);
            CHECK(strike.step == ((i % 16) + 16) % 16);
            CHECK(strike.ppq >= i * stepQuarters - 1.0e-4);
            CHECK(strike.ppq < i * stepQuarters + late);
        }
    }
};

constexpr double kChunkBeats120 = LatchedSeq::kChunk / LatchedSeq::kSr * 2.0;

} // namespace

TEST_CASE("A latched sequence plays the song's own steps, wherever and whenever the host starts", "[engine][seq]") {
    LatchedSeq s;
    SECTION("A key latched while the host is stopped goes on the grid when Play is pressed") {
        s.seq.keyDown(50, 0.9f, true, 1);
        s.play(120.0, 0.0, 0.2, false);
        s.seq.keyUp(50, true, 1, {});
        s.play(120.0, 0.0, 0.46, false);
        REQUIRE(s.strikes.size() == 3);
        for (const double at : {0.0, 4.25}) {
            s.strikes.clear();
            const double end = s.play(120.0, at, 2.0);
            s.checkGrid(at, end, 0.25, kChunkBeats120);
            CHECK(s.mostSounding == 1);
            s.chunk(120.0, 0.0, false);
            CHECK(s.sounding == 0);
            s.seq.keyDown(50, 0.9f, true, 1);
            s.play(120.0, 0.0, 0.3, false);
            s.seq.keyUp(50, true, 1, {});
        }
    }
    SECTION("A new Rate takes the song's grid from its next line") {
        double at = s.play(120.0, 0.0, 1.33);
        s.checkGrid(0.0, at, 0.25, kChunkBeats120);
        const auto before = s.strikes.size();
        for (const auto& [rate, quarters, line] :
             {std::tuple{1.0f, 0.5, 1.5}, std::tuple{6.0f, 1.0 / 6.0, 3.0}, std::tuple{0.0f, 1.0, 5.0}}) {
            CAPTURE(rate, at);
            s.params[vr::ParamId::seqRate] = rate;
            const double from = at;
            at = s.play(120.0, from, line - from + 1.4 * std::max(quarters, 0.5));
            s.checkGrid(from, at, quarters, kChunkBeats120);
        }
        CHECK(s.strikes.size() > before);
    }
    SECTION("A count-in plays up to the bar line and through it") {
        const double end = s.play(120.0, -1.1, 3.0);
        // The first strike is the step the host came in on, part way through.
        REQUIRE(!s.strikes.empty());
        CHECK(s.strikes.front().step == 11);
        s.checkGrid(-1.0, end, 0.25, kChunkBeats120);
    }
    SECTION("Latch pressed on a held key joins the song") {
        s.params[vr::ParamId::seqLatch] = 0.0f;
        s.seq.keyDown(50, 0.9f, false, 1);
        double at = s.play(120.0, 0.1, 0.5);
        s.params[vr::ParamId::seqLatch] = 1.0f;
        at = s.play(120.0, at, 1.0);
        s.checkGrid(0.75, at, 0.25, kChunkBeats120);
        CHECK(s.mostSounding == 1);
    }
}

TEST_CASE("A latched sequence stays on the grid while the tempo moves inside the host's blocks", "[engine][seq]") {
    constexpr double kSeconds = 4.0;
    for (const auto& [from, to] : {std::pair{120.0, 160.0}, std::pair{160.0, 90.0}})
        for (const int block : {64, 512, 2048, 4096}) {
            CAPTURE(from, to, block);
            LatchedSeq s;
            s.blockSeconds = block / LatchedSeq::kSr;
            const auto bpmAt = [&](double t) { return from + (to - from) * t / kSeconds; };
            const auto ppqAt = [&](double t) { return (from * t + (to - from) * t * t / (2.0 * kSeconds)) / 60.0; };
            const int frames = static_cast<int>(kSeconds * LatchedSeq::kSr) / block * block;
            // The song's position when each chunk sounds, which the host tells only at the start of a block.
            std::vector<double> heardAt;
            for (int start = 0; start < frames; start += block) {
                const double bpm = bpmAt(start / LatchedSeq::kSr), at = ppqAt(start / LatchedSeq::kSr);
                for (int n = 0; n < block; n += LatchedSeq::kChunk) {
                    s.chunk(bpm, at + n / LatchedSeq::kSr * bpm / 60.0, true);
                    while (heardAt.size() < s.strikes.size())
                        heardAt.push_back(ppqAt((start + n) / LatchedSeq::kSr));
                }
            }
            REQUIRE(static_cast<int>(s.strikes.size()) ==
                    static_cast<int>(std::ceil(4.0 * ppqAt(frames / LatchedSeq::kSr))));
            for (std::size_t i = 0; i < s.strikes.size(); ++i) {
                CAPTURE(i, heardAt[i]);
                CHECK(s.strikes[i].step == static_cast<int>(i % 16));
                CHECK(std::abs(heardAt[i] - 0.25 * static_cast<double>(i)) < 0.004);
            }
            CHECK(s.mostSounding == 1);
        }
}

TEST_CASE("A host's position that shakes a little strikes, holds and slides each latched step once", "[engine][seq]") {
    for (const double shake : {0.0, 1.0e-9, 1.0e-3})
        for (const auto& [rate, quarters] : {std::pair{4.0f, 0.25}, std::pair{6.0f, 1.0 / 6.0}}) {
            CAPTURE(shake, rate);
            LatchedSeq s;
            s.params[vr::ParamId::seqRate] = rate;
            s.params[vr::ParamId::seqSwing] = 0.6f;
            s.params[vr::ParamId::seqGate] = 0.5f;
            for (std::size_t i = 0; i < s.pattern.steps.size(); ++i) {
                s.pattern.steps[i].ratchet = i % 4 == 0 ? 4 : 1;
                s.pattern.steps[i].slide = i % 4 == 2;
            }
            for (int c = 0; c < 6000; ++c)
                s.chunk(120.0, c * kChunkBeats120 + (c % 2 == 0 ? shake : -shake) * (c > 0 ? 1.0 : 0.0), true);
            const double late = kChunkBeats120 + 2.0 * shake;
            const double split = 1.0 + 0.6 * 0.32;
            std::size_t at = 0;
            for (int step = 0; step < static_cast<int>(6000 * kChunkBeats120 / quarters) - 1; ++step) {
                const bool odd = step % 2 != 0;
                const double start = (step - (odd ? 1 : 0) + (odd ? split : 0.0)) * quarters;
                const double length = (odd ? 2.0 - split : split) * quarters;
                const int ratchet = step % 4 == 0 ? 4 : 1;
                for (int hit = 0; hit < ratchet; ++hit, ++at) {
                    CAPTURE(step, hit, at);
                    REQUIRE(at < s.strikes.size());
                    const auto& strike = s.strikes[at];
                    const double due = start + hit * length / ratchet;
                    REQUIRE(strike.step == step % 16);
                    REQUIRE(std::abs(strike.ppq - due) <= late);
                    REQUIRE(strike.slid == (step % 4 == 3));
                    if (step % 4 != 2) { // a step that slides is held into the next
                        REQUIRE(std::abs(strike.heldBeats - 0.5 * length / ratchet) <= 2.0 * late);
                    }
                }
            }
            CHECK(s.mostSounding == 1);
        }
}

TEST_CASE("A loop or a seek lets a latched note go and strikes the step it lands on", "[engine][seq]") {
    for (const double to : {0.0, 0.75, 9.5}) {
        CAPTURE(to);
        LatchedSeq s;
        s.params[vr::ParamId::seqGate] = 1.0f;
        s.play(120.0, 0.0, 2.1);
        REQUIRE(s.sounding == 1);
        s.strikes.clear();
        const double end = s.play(120.0, to, 1.0);
        s.checkGrid(to, end, 0.25, kChunkBeats120);
        CHECK(s.mostSounding == 1);
    }
}

TEST_CASE("A loop of a sixteenth strikes its latched step again when the tempo falls with it", "[engine][seq]") {
    LatchedSeq s;
    const int chunks = 1034; // 2 beats, to within one
    const double chunkBeats = LatchedSeq::kChunk / LatchedSeq::kSr * 174.0 / 60.0;
    for (int c = chunks; c > 0; --c)
        s.chunk(174.0, 2.0 - c * chunkBeats, true);
    s.strikes.clear();
    const double end = s.play(87.0, 1.75, 1.0);
    s.checkGrid(1.75, end, 0.25, kChunkBeats120);
    CHECK(s.mostSounding == 1);
}

TEST_CASE("Every destination the matrix offers changes the sound", "[engine][matrix]") {
    const auto voice = GENERATE(vr::VoiceMode::poly, vr::VoiceMode::para);
    using P = vr::ParamId;
    using Lane = hba::dsp::LaneMode;
    constexpr double kSr = 24000.0, kBpm = 200.0;
    constexpr int kBlock = 96, kBlocks = 100;

    struct Scene {
        vr::Params params;
        vr::ModRoutes routes{};
    };
    // One scene for each way a Motion lane runs, as each reads its own controls.
    std::vector<Scene> scenes;
    for (const auto mode : {Lane::sync, Lane::oneShot, Lane::freeRun}) {
        Scene scene;
        auto& p = scene.params;
        p[P::macro1] = 1.0f;
        p[P::voiceMode] = static_cast<float>(voice);
        p[P::glideMode] = static_cast<float>(vr::GlideMode::always);
        p[P::unisonVoices] = 1.0f;
        p[P::modRatioLock] = 0.0f;
        p[P::quality] = 0.0f;
        p[P::noiseLevel] = 0.2f;
        p[P::ampDecay] = p[P::modDecay] = 60.0f;
        p[P::acidMix] = 0.6f;
        p[P::seqMode] = static_cast<float>(vr::SeqMode::seq);
        p[P::seqSwing] = 0.2f;
        p[P::seqLockDepth] = 0.4f;
        p[P::motion] = 0.5f;
        p[P::delayTime] = mode == Lane::freeRun ? vr::spec(P::delayTime).max : 0.0f; // Free, or a sixteenth
        p[P::delayFreeMs] = 60.0f;
        for (int m = 0; m < vr::kModCount; ++m) {
            using F = vr::ModField;
            p[vr::modParam(m, F::on)] = 1.0f;
            p[vr::modParam(m, F::mode)] = static_cast<float>(mode);
            p[vr::modParam(m, F::rate)] = 5.0f;
            p[vr::modParam(m, F::depth)] = 0.5f;
            p[vr::modParam(m, F::sustain)] = 0.4f;
            p[vr::modParam(m, F::swing)] = 0.1f;
            p[vr::modParam(m, F::hz)] = 3.0f;
            constexpr std::array targets{P::oscSym, P::foldSym, P::fmIndex, P::foldTone};
            scene.routes[static_cast<std::size_t>(m)] =
                vr::Matrix::route(vr::modulatorSource(m), targets[static_cast<std::size_t>(m)], 0.5f);
        }
        scenes.push_back(scene);
    }

    // Whether the scene sounds other than `than`, which it fills when empty. Stops at the first block that differs.
    using Take = std::vector<std::array<float, 2 * kBlock>>;
    const auto differs = [&](const Scene& scene, Take& than) {
        const bool record = than.empty();
        auto engine = std::make_unique<vr::Engine>();
        engine->prepare(kSr, kBlock);
        engine->setRoutes(scene.routes);
        engine->syncParams(scene.params);
        engine->noteOn(41, 0.5f);
        for (int b = 0; b < kBlocks; ++b) {
            if (b == 20)
                engine->noteOn(53, 0.6f);
            if (b == 70)
                engine->allNotesOff();
            std::array<float, 2 * kBlock> out{};
            engine->process(scene.params, {kBpm, b * kBlock / kSr * kBpm / 60.0, true}, {}, out.data(),
                            out.data() + kBlock, kBlock);
            if (record)
                than.push_back(out);
            else if (than[static_cast<std::size_t>(b)] != out)
                return true;
        }
        return false;
    };

    std::vector<Take> plain(scenes.size());
    for (std::size_t i = 0; i < scenes.size(); ++i) {
        differs(scenes[i], plain[i]);
        REQUIRE_FALSE(differs(scenes[i], plain[i]));
    }
    for (const auto& dest : vr::Matrix::kDests) {
        INFO("Destination \"" << vr::spec(dest.param).name << "\" (" << vr::spec(dest.param).key
                              << ") plays the same with a macro routed to it at full: the engine reads the parameter "
                                 "unmodulated, or no scene here uses it. Voice mode "
                              << vr::choices::voiceMode[static_cast<std::size_t>(voice)]);
        bool heard = false;
        for (std::size_t i = 0; i < scenes.size() && !heard; ++i) {
            auto scene = scenes[i];
            scene.routes.back() = vr::Matrix::route(vr::ModSource::macro1, dest.param, 1.0f);
            heard = differs(scene, plain[i]);
        }
        CHECK(heard);
    }
}

TEST_CASE("The delay's half note comes back two beats later from 20 to 400 BPM", "[engine][fx]") {
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 64;
    vr::Params p;
    p[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::off);
    p[vr::ParamId::lpgMode] = static_cast<float>(vr::LpgMode::lp);
    p[vr::ParamId::ampRelease] = 5.0f;
    p[vr::ParamId::spaceMix] = p[vr::ParamId::chorusMix] = 0.0f;
    p[vr::ParamId::delayMix] = 1.0f;
    p[vr::ParamId::delayTime] = 6.0f; // half notes
    p[vr::ParamId::delayFb] = 0.0f;
    for (double bpm : {20.0, 25.0, 120.0, 400.0}) {
        CAPTURE(bpm);
        auto engine = std::make_unique<vr::Engine>();
        engine->prepare(kSr, kBlock);
        engine->setOversamplingOverride(1);
        engine->syncParams(p);
        std::vector<float> audio;
        std::array<float, kBlock> l{}, r{};
        const auto play = [&](double seconds) {
            const auto end = static_cast<std::size_t>(seconds * kSr);
            while (audio.size() < end) {
                engine->process(p, {bpm, 0.0, false}, {}, l.data(), r.data(), kBlock);
                audio.insert(audio.end(), l.begin(), l.end());
            }
        };
        const double echo = 0.5 + 120.0 / bpm; // the delay's time has settled by the note
        play(0.5);
        engine->noteOn(48, 0.9f);
        play(0.54);
        engine->allNotesOff();
        play(echo + 0.1);
        const auto peak = [&](double from, double to) {
            float most = 0.0f;
            for (auto i = static_cast<std::size_t>(from * kSr); i < static_cast<std::size_t>(to * kSr); ++i)
                most = std::max(most, std::abs(audio[i]));
            return most;
        };
        CHECK(peak(echo, echo + 0.04) > 0.02f);
        CHECK(peak(0.7, echo - 0.005) < 0.002f);
    }
}

TEST_CASE("The reported tail covers the release, the gate, the delay at the host's tempo and the chamber",
          "[engine][tail]") {
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 256;
    // What is left of a chord once the tail the engine reported at its release has passed, against its peak.
    const auto leftAfterTail = [](const vr::Params& params, const vr::ModRoutes& routes, const vr::Expression& hands,
                                  double bpm) {
        auto engine = std::make_unique<vr::Engine>();
        engine->prepare(kSr, kBlock);
        engine->setOversamplingOverride(1);
        engine->setRoutes(routes);
        engine->syncParams(params);
        std::array<float, kBlock> l{}, r{};
        const auto peakOver = [&](double seconds) {
            float peak = 0.0f;
            for (int n = 0; n < seconds * kSr; n += kBlock) {
                engine->process(params, {bpm, 0.0, false}, hands, l.data(), r.data(), kBlock);
                for (std::size_t i = 0; i < l.size(); ++i)
                    peak = std::max({peak, std::abs(l[i]), std::abs(r[i])});
            }
            return peak;
        };
        engine->noteOn(48, 0.9f);
        engine->noteOn(55, 0.9f);
        const float held = peakOver(1.0);
        engine->allNotesOff();
        peakOver(engine->tailSeconds(params, routes));
        return peakOver(2.0) / held;
    };

    vr::Params dry;
    dry[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::off);
    for (auto id : {vr::ParamId::delayMix, vr::ParamId::spaceMix, vr::ParamId::chorusMix})
        dry[id] = 0.0f;

    SECTION("a long delay at a slow tempo") {
        auto p = dry;
        p[vr::ParamId::delayMix] = 0.7f;
        p[vr::ParamId::delayTime] = 6.0f; // half notes
        p[vr::ParamId::delayFb] = 0.5f;
        CHECK(leftAfterTail(p, {}, {}, 60.0) < 1.0e-3f);
        CHECK(leftAfterTail(p, {}, {}, 180.0) < 1.0e-3f);
    }
    SECTION("the gate's slow trap in every mode") {
        auto p = dry;
        p[vr::ParamId::lpgDecay] = 900.0f;
        p[vr::ParamId::lpgDamp] = 0.8f;
        for (int mode = 0; mode < 4; ++mode) {
            CAPTURE(mode);
            p[vr::ParamId::lpgMode] = static_cast<float>(mode);
            CHECK(leftAfterTail(p, {}, {}, 120.0) < 1.0e-3f);
        }
    }
    SECTION("a mod envelope that lights the gate after the keys lift") {
        auto p = dry;
        p[vr::ParamId::modRelease] = 3000.0f;
        p[vr::ParamId::modSustain] = 0.8f;
        p[vr::ParamId::lpgEnvAmt] = 0.9f;
        CHECK(leftAfterTail(p, {}, {}, 120.0) < 1.0e-3f);
    }
    SECTION("the chamber at its longest") {
        auto p = dry;
        p[vr::ParamId::spaceMix] = 1.0f;
        p[vr::ParamId::spaceDecay] = 0.95f;
        CHECK(leftAfterTail(p, {}, {}, 120.0) < 1.0e-3f);
    }
    SECTION("a release and a delay that routes lengthen") {
        auto p = dry;
        p[vr::ParamId::lpgMode] = static_cast<float>(vr::LpgMode::lp);
        p[vr::ParamId::ampRelease] = 40.0f;
        p[vr::ParamId::delayTime] = 2.0f;
        p[vr::ParamId::delayFb] = 0.1f;
        vr::ModRoutes routes{};
        routes[0] = vr::Matrix::route(vr::ModSource::wheel, vr::ParamId::ampRelease, 0.8f);
        routes[1] = vr::Matrix::route(vr::ModSource::wheel, vr::ParamId::delayMix, 0.8f);
        routes[2] = vr::Matrix::route(vr::ModSource::wheel, vr::ParamId::delayFb, 0.5f);
        vr::Expression wheel{};
        wheel.modWheel = 1.0f;
        CHECK(leftAfterTail(p, routes, wheel, 120.0) < 1.0e-3f);
        const vr::Engine engine;
        CHECK(engine.tailSeconds(p, {}) < 0.2);
    }
}

namespace {

struct KeyMove {
    double seconds = 0.0;
    enum class Kind { on, off, pedal } kind = Kind::on;
    int note = 0; // for the pedal, 1 is down
    int member = 1;
    float velocity = 0.7f;
};

// A plain sine through the gate and an open filter, so that a note's level is what the gate lets out of it.
vr::Params plainPara(vr::LpgMode gate = vr::LpgMode::both, vr::CircuitRoute route = vr::CircuitRoute::lpgToAcid) {
    vr::Params p;
    for (auto id : {vr::ParamId::chorusMix, vr::ParamId::delayMix, vr::ParamId::spaceMix, vr::ParamId::fmIndex,
                    vr::ParamId::fbAmount, vr::ParamId::modLevel, vr::ParamId::subLevel, vr::ParamId::foldAmount,
                    vr::ParamId::foldMix, vr::ParamId::overdrive, vr::ParamId::acidMix, vr::ParamId::acidKeytrack})
        p[id] = 0.0f;
    p[vr::ParamId::oscShape] = 0.0f;
    p[vr::ParamId::voiceMode] = static_cast<float>(vr::VoiceMode::para);
    p[vr::ParamId::lpgMode] = static_cast<float>(gate);
    p[vr::ParamId::circuitRoute] = static_cast<float>(route);
    p[vr::ParamId::limit] = 0.0f;
    return p;
}

constexpr double kParaRate = 48000.0;

std::vector<float> playKeys(vr::Params params, const std::vector<KeyMove>& moves, double seconds,
                            double polyFrom = 1.0e9) {
    constexpr int kBlock = 48;
    auto engine = std::make_unique<vr::Engine>();
    engine->prepare(kParaRate, kBlock);
    engine->setOversamplingOverride(1);
    engine->syncParams(params);
    std::vector<float> heard;
    std::array<float, kBlock> l{}, r{};
    std::size_t next = 0;
    for (int n = 0; n < seconds * kParaRate; n += kBlock) {
        for (; next < moves.size() && std::lround(moves[next].seconds * kParaRate) <= n; ++next) {
            const auto& move = moves[next];
            if (move.kind == KeyMove::Kind::on)
                engine->noteOn(move.note, move.velocity, move.member);
            else if (move.kind == KeyMove::Kind::off)
                engine->noteOff(move.note, move.member);
            else
                engine->setSustain(move.note == 1);
        }
        vr::Expression hands{};
        for (std::size_t i = 0; i < next; ++i)
            if (moves[i].kind == KeyMove::Kind::pedal)
                hands.sustain = moves[i].note == 1;
        if (n >= polyFrom * kParaRate)
            params[vr::ParamId::voiceMode] = static_cast<float>(vr::VoiceMode::poly);
        engine->process(params, {120.0, 0.0, false}, hands, l.data(), r.data(), kBlock);
        heard.insert(heard.end(), l.begin(), l.end());
    }
    return heard;
}

// The level of one key's sine over the 100 ms from `from`.
double keyLevel(const std::vector<float>& heard, int note, double from) {
    constexpr int kSpan = 4800;
    const double w = 2.0 * std::numbers::pi_v<double> * 440.0 * std::exp2((note - 69) / 12.0) / kParaRate;
    const auto start = static_cast<std::size_t>(std::lround(from * kParaRate));
    std::complex<double> sum{};
    for (int i = 0; i < kSpan; ++i) {
        const double hann = 1.0 - std::cos(2.0 * std::numbers::pi_v<double> * i / kSpan);
        sum += static_cast<double>(heard.at(start + static_cast<std::size_t>(i))) * std::polar(hann, -w * i);
    }
    return 2.0 * std::abs(sum) / kSpan;
}

double decibels(double ratio) { return 20.0 * std::log10(std::max(ratio, 1.0e-9)); }

// The sharpest corner in the sound between two times: a click is one a sine cannot make.
double sharpest(const std::vector<float>& heard, double from, double to) {
    double corner = 0.0;
    for (auto i = static_cast<std::size_t>(from * kParaRate); i < static_cast<std::size_t>(to * kParaRate); ++i)
        corner = std::max(corner, std::abs(static_cast<double>(heard[i + 1]) - 2.0 * heard[i] + heard[i - 1]));
    return corner;
}

} // namespace

TEST_CASE("A released Para note fades as it does alone, whatever is struck or held beside it", "[engine][para]") {
    using enum KeyMove::Kind;
    const auto gate = static_cast<vr::LpgMode>(GENERATE(0, 1, 2, 3));
    const auto route = static_cast<vr::CircuitRoute>(GENERATE(0, 1, 2, 3));
    // A sample plays every gate and every route, not every pair.
    if (hba::core::test::sweepsSampled() && static_cast<int>(route) != static_cast<int>(gate))
        return;
    CAPTURE(static_cast<int>(gate), static_cast<int>(route));
    const auto params = plainPara(gate, route);
    constexpr int kA3 = 57, kFs4 = 66;
    constexpr double kHeard = 1.5; // the last level read is the 100 ms from 1.4 s
    // Catch2 runs this case once a section, each time against the same take.
    static std::map<std::pair<int, int>, std::vector<float>> takes;
    auto& alone = takes[{static_cast<int>(gate), static_cast<int>(route)}];
    if (alone.empty())
        alone = playKeys(params, {{0.0, on, kA3}, {0.5, off, kA3}}, kHeard);
    const double held = keyLevel(alone, kA3, 0.35);
    REQUIRE(held > 0.01);

    const auto fadesAsAlone = [&](std::vector<KeyMove> moves, double polyFrom = 1.0e9) {
        const auto heard = playKeys(params, moves, kHeard, polyFrom);
        // What the other keys' own attacks put at A3.
        std::erase_if(moves, [](const KeyMove& m) { return m.note == kA3; });
        const auto others = playKeys(params, moves, kHeard, polyFrom);
        for (double from : {0.55, 0.7, 0.8, 0.9, 1.1, 1.4}) {
            CAPTURE(from, decibels(keyLevel(heard, kA3, from) / held), decibels(keyLevel(alone, kA3, from) / held),
                    decibels(keyLevel(others, kA3, from) / held));
            CHECK(keyLevel(heard, kA3, from) <
                  keyLevel(alone, kA3, from) * 1.12 + keyLevel(others, kA3, from) * 1.12 + 1.0e-3 * held);
        }
    };
    SECTION("another key struck after it") { fadesAsAlone({{0.0, on, kA3}, {0.5, off, kA3}, {0.8, on, kFs4}}); }
    SECTION("another key held through it") { fadesAsAlone({{0.0, on, kFs4}, {0.0, on, kA3}, {0.5, off, kA3}}); }
    SECTION("keys struck over and over") {
        std::vector<KeyMove> moves{{0.0, on, kA3}, {0.5, off, kA3}};
        for (int i = 0; i < 8; ++i) {
            moves.push_back({0.56 + 0.12 * i, on, kFs4});
            moves.push_back({0.62 + 0.12 * i, off, kFs4});
        }
        fadesAsAlone(moves);
    }
    SECTION("the sustain pedal lets it go") {
        fadesAsAlone({{0.0, on, kA3}, {0.1, pedal, 1}, {0.2, off, kA3}, {0.5, pedal, 0}, {0.8, on, kFs4}});
    }
    SECTION("each key on its own MPE channel") {
        fadesAsAlone({{0.0, on, kA3, 2}, {0.5, off, kA3, 2}, {0.8, on, kFs4, 3}});
    }
    SECTION("the voice mode changed to Poly") {
        fadesAsAlone({{0.0, on, kFs4}, {0.0, on, kA3}, {0.5, off, kA3}}, 0.75);
    }
}

TEST_CASE("A held Para chord keeps its level when one of its keys is let go", "[engine][para]") {
    using enum KeyMove::Kind;
    const auto gate = static_cast<vr::LpgMode>(GENERATE(0, 1, 2, 3));
    const int released = GENERATE(57, 64, 73);
    CAPTURE(static_cast<int>(gate), released);
    const std::vector<KeyMove> chord{{0.0, on, 57}, {0.0, on, 64}, {0.0, on, 73}};
    auto moves = chord;
    moves.push_back({1.2, off, released});
    const auto kept = playKeys(plainPara(gate), chord, 3.0);
    const auto left = playKeys(plainPara(gate), moves, 3.0);
    for (int note : {57, 64, 73})
        for (double from : {1.2, 1.3, 1.5, 2.0, 2.8}) {
            CAPTURE(note, from);
            const double change = decibels(keyLevel(left, note, from) / keyLevel(kept, note, from));
            // The gate they share saturates a little less with one key fewer: 0.13 dB at the default Quality.
            if (note != released)
                CHECK(std::abs(change) < 0.15);
            else if (from > 2.5)
                CHECK(change < -50.0);
        }
}

TEST_CASE("The shared Para filter stays with the last key played after that key has gone", "[engine][para]") {
    using enum KeyMove::Kind;
    const auto gate = static_cast<vr::LpgMode>(GENERATE(0, 1, 2, 3));
    CAPTURE(static_cast<int>(gate));
    auto params = plainPara(gate);
    params[vr::ParamId::acidMix] = 1.0f;
    params[vr::ParamId::acidKeytrack] = 1.0f;
    params[vr::ParamId::acidCutoff] = 120.0f;
    params[vr::ParamId::acidDrive] = 0.0f;
    params[vr::ParamId::velToLpg] = 1.0f;
    std::vector<KeyMove> moves{{0.0, on, 45, 1, 0.3f}, {0.0, on, 69, 1, 0.8f}};
    const auto kept = playKeys(params, moves, 3.0);
    moves.push_back({1.2, off, 69});
    const auto left = playKeys(params, moves, 3.0);
    for (double from : {1.2, 1.5, 2.0, 2.8}) {
        CAPTURE(from);
        // The filter saturates a little less without the second key.
        CHECK(std::abs(decibels(keyLevel(left, 45, from) / keyLevel(kept, 45, from))) < 0.5);
    }
}

TEST_CASE("A Para key let go or stolen leaves the shared gate without a click", "[engine][para]") {
    using enum KeyMove::Kind;
    const auto gate = static_cast<vr::LpgMode>(GENERATE(0, 1, 2, 3));
    const auto route = static_cast<vr::CircuitRoute>(GENERATE(0, 1, 2, 3));
    // A sample plays every gate and every route, not every pair.
    if (hba::core::test::sweepsSampled() && static_cast<int>(route) != static_cast<int>(gate))
        return;
    CAPTURE(static_cast<int>(gate), static_cast<int>(route));
    auto params = plainPara(gate, route);
    params[vr::ParamId::ampAttack] = 30.0f;
    params[vr::ParamId::lpgStrike] = 0.0f;
    params[vr::ParamId::lpgCutoff] = 60.0f; // nearly shut, so that what goes in is far louder than what comes out
    params[vr::ParamId::ampSustain] = 0.4f;
    params[vr::ParamId::subLevel] = 0.5f;
    constexpr int kGone = 36;
    std::vector<KeyMove> moves;
    for (int i = 0; i < vr::kMaxVoices; ++i)
        moves.push_back({0.0, on, kGone + i});
    // A strike is sharp by itself: on what the filter holds, and as the new key's own attack.
    double strike = 0.0;
    const auto strikeOf = [&](const std::vector<KeyMove>& kept) {
        strike = std::max(strike, sharpest(playKeys(params, kept, 0.7), 0.545, 0.69));
    };
    const auto steal = [&] {
        auto again = moves, room = moves;
        again.push_back({0.6, on, kGone + 1});
        std::erase_if(room, [](const KeyMove& m) { return m.note == kGone; });
        room.push_back({0.6, on, 60});
        strikeOf(again);
        strikeOf(room);
        moves.push_back({0.6, on, 60});
    };
    SECTION("let go") {
        strikeOf(moves);
        moves.push_back({0.6, off, kGone});
    }
    SECTION("let go and struck again") {
        auto again = moves;
        again.push_back({0.62, on, kGone});
        strikeOf(again);
        moves.push_back({0.6, off, kGone});
        moves.push_back({0.62, on, kGone});
    }
    SECTION("stolen while held") { steal(); }
    SECTION("stolen while it fades") {
        moves.push_back({0.55, off, kGone});
        steal();
    }
    // A stolen key runs down in a straight line over 4 ms, which bends the sound by its level over that many samples.
    const auto alone = playKeys(params, {moves.front()}, 0.7);
    double level = 0.0;
    for (auto n = static_cast<std::size_t>(0.545 * kParaRate); n < alone.size(); ++n)
        level = std::max(level, std::abs(static_cast<double>(alone[n])));
    CAPTURE(strike, level);
    CHECK(sharpest(playKeys(params, moves, 0.7), 0.545, 0.69) < 1.5 * (strike + level / (0.004 * kParaRate)));
}

TEST_CASE("A key struck again while it fades carries on from the level it had", "[engine][poly][mono]") {
    using enum KeyMove::Kind;
    const auto gate = static_cast<vr::LpgMode>(GENERATE(0, 1, 2, 3));
    const auto mode = GENERATE(vr::VoiceMode::poly, vr::VoiceMode::mono, vr::VoiceMode::legato);
    // A sample plays every gate in Poly and every mode in one gate.
    if (hba::core::test::sweepsSampled() && mode != vr::VoiceMode::poly && gate != vr::LpgMode::both)
        return;
    CAPTURE(static_cast<int>(gate), static_cast<int>(mode));
    auto params = plainPara(gate);
    params[vr::ParamId::voiceMode] = static_cast<float>(mode);
    params[vr::ParamId::ampAttack] = 30.0f;
    params[vr::ParamId::ampRelease] = 30.0f;
    params[vr::ParamId::lpgStrike] = 0.0f;
    params[vr::ParamId::lpgDecay] = 1500.0f; // the vactrol glows on long after the envelope has gone
    constexpr int kKey = 36;
    for (int ms = 40; ms <= 200; ms += 20) {
        CAPTURE(ms);
        const double again = 0.5 + ms * 0.001;
        const std::vector<KeyMove> faded{{0.0, on, kKey}, {0.5, off, kKey}};
        auto struck = faded;
        struck.push_back({again, on, kKey});
        const auto fading = playKeys(params, faded, 0.8);
        const auto loudest = [&](double from, double to) {
            double level = 0.0;
            for (auto n = std::lround(from * kParaRate); n < std::lround(to * kParaRate); ++n)
                level = std::max(level, std::abs(static_cast<double>(fading[static_cast<std::size_t>(n)])));
            return level;
        };
        // What a strike bends the sound by: its own attack from silence, that attack's first step where the wave
        // stands high, and the level it carries on from, run down over 2 ms.
        const double strike = sharpest(playKeys(params, {{0.1, on, kKey}}, 0.2), 0.09, 0.15);
        const double attack = loudest(0.4, 0.5) * 2.0 / (0.03 * kParaRate);
        const double carried = loudest(again - 0.02, again) / (0.002 * kParaRate);
        CAPTURE(strike, attack, carried);
        CHECK(sharpest(playKeys(params, struck, 0.8), again - 0.005, again + 0.05) < 1.5 * (strike + attack + carried));
    }
}

TEST_CASE("A note that carries a sound on eases to its own velocity, and a fresh one starts at it",
          "[engine][mono][velocity]") {
    using enum KeyMove::Kind;
    using enum vr::VoiceMode;
    auto params = plainPara();
    params[vr::ParamId::acidMix] = 1.0f;
    params[vr::ParamId::acidCutoff] = 300.0f;
    params[vr::ParamId::acidEnvAmt] = 0.5f;
    params[vr::ParamId::velToAcid] = 1.0f;
    params[vr::ParamId::velToLpg] = 1.0f;
    params[vr::ParamId::lpgStrike] = 0.0f;
    params[vr::ParamId::glideMs] = 60.0f;
    // What a change of key plays far above these low notes, from just before it: `velocity` against the note's own.
    const auto click = [&](vr::VoiceMode mode, bool goesBack, float velocity) {
        params[vr::ParamId::voiceMode] = static_cast<float>(mode);
        std::vector<KeyMove> moves{{0.0, on, 36, 1, goesBack ? velocity : 1.0f}};
        moves.push_back({goesBack ? 0.2 : 0.5, on, 38, 1, goesBack ? 1.0f : velocity});
        if (goesBack)
            moves.push_back({0.5, off, 38});
        return hba::core::test::peakAboveDb(playKeys(params, moves, 0.6), kParaRate,
                                            static_cast<std::size_t>(0.499 * kParaRate));
    };
    for (const auto mode : {mono, legato})
        for (const bool goesBack : {false, true})
            for (const float velocity : {0.1f, 0.5f}) {
                CAPTURE(static_cast<int>(mode), goesBack, velocity);
                CHECK(click(mode, goesBack, velocity) < std::max(click(mode, goesBack, 1.0f) + 3.0, -75.0));
            }

    // The sequencer slides from an accented step onto a plain one, the pitch held.
    const auto slide = [&](bool accent) {
        auto played = params;
        played[vr::ParamId::voiceMode] = static_cast<float>(mono);
        played[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::seq);
        played[vr::ParamId::acidAccent] = 0.0f;
        vr::SeqPattern pattern{};
        for (auto& step : pattern.steps)
            step = {.active = true, .slide = true};
        pattern.steps[0].accent = accent;
        vr::Engine engine;
        engine.prepare(kParaRate, 480);
        engine.setOversamplingOverride(1);
        engine.setSequence(pattern);
        engine.syncParams(played);
        engine.noteOn(36, 0.4f);
        std::vector<float> heard;
        std::array<float, 480> l{}, r{};
        for (int block = 0; block < 25; ++block) {
            engine.process(played, {120.0, 0.0, false}, {}, l.data(), r.data(), 480);
            heard.insert(heard.end(), l.begin(), l.end());
        }
        // The second step comes 125 ms in.
        return hba::core::test::peakAboveDb(heard, kParaRate, static_cast<std::size_t>(0.12 * kParaRate));
    };
    CHECK(slide(true) < std::max(slide(false) + 3.0, -75.0));

    // Once the last note has gone, nothing of its velocity is in the next.
    params[vr::ParamId::ampRelease] = 10.0f;
    params[vr::ParamId::lpgDecay] = 20.0f;
    for (const auto mode : {poly, mono, legato, para}) {
        params[vr::ParamId::voiceMode] = static_cast<float>(mode);
        const auto after = [&](float last) {
            return playKeys(params, {{0.0, on, 36, 1, last}, {0.1, off, 36}, {3.0, on, 36, 1, 0.2f}}, 3.02);
        };
        const auto loud = after(1.0f), soft = after(0.2f);
        double apart = 0.0, level = 0.0;
        for (auto n = static_cast<std::size_t>(3.0 * kParaRate); n < soft.size(); ++n) {
            apart = std::max(apart, std::abs(static_cast<double>(loud[n]) - static_cast<double>(soft[n])));
            level = std::max(level, std::abs(static_cast<double>(soft[n])));
        }
        CAPTURE(static_cast<int>(mode), apart);
        REQUIRE(level > 0.001);
        CHECK(apart < 0.01 * level);
    }
}

TEST_CASE("A modulated sequencer setting plays from the first sample after a reset", "[engine][seq]") {
    constexpr int kBlock = 256;
    vr::SeqPattern pattern{};
    for (int i = 0; i < 16; ++i) {
        auto& step = pattern.steps[static_cast<std::size_t>(i)];
        step.active = true;
        step.semi = static_cast<std::int8_t>(i % 5);
        step.foldLock = 0.8f;
        step.cutoffLock = -0.6f;
    }
    struct Setting {
        const char* name;
        vr::ParamId id;
        float base;
        float amount;
    };
    struct Held {
        const char* name;
        vr::ModSource source;
        double value;
    };
    for (const auto& setting : {Setting{"Lock Depth", vr::ParamId::seqLockDepth, 0.0f, 1.0f},
                                Setting{"Swing", vr::ParamId::seqSwing, 0.0f, 1.0f}}) {
        // The square lane is at the bottom of its bar from beat 2 on.
        for (const auto& held :
             {Held{"Macro 1", vr::ModSource::macro1, 1.0}, Held{"the wheel", vr::ModSource::wheel, 1.0},
              Held{"a lane on the song", vr::ModSource::mod1, -1.0}}) {
            vr::Params routed;
            routed[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::seq);
            routed[vr::ParamId::seqLatch] = 1.0f;
            routed[vr::ParamId::macro1] = 1.0f;
            routed[vr::modParam(0, vr::ModField::on)] = 1.0f;
            routed[vr::modParam(0, vr::ModField::rate)] = 5.0f;
            routed[vr::modParam(0, vr::ModField::shape)] = 4.0f;
            routed[vr::modParam(0, vr::ModField::mode)] = 0.0f;
            routed[vr::modParam(0, vr::ModField::depth)] = 1.0f;
            routed[setting.id] = setting.base;
            vr::ModRoutes routes{};
            routes[0] = vr::Matrix::route(held.source, setting.id, setting.amount * static_cast<float>(held.value));
            vr::ModSourceValues sources{};
            sources[static_cast<std::size_t>(held.source)] = held.value;
            vr::Params set = routed;
            set[setting.id] = vr::Matrix::apply(routed, vr::Matrix::sums(routes, sources))[setting.id];
            REQUIRE(std::abs(set[setting.id] - routed[setting.id]) > 0.3f);

            // On a step's line, and where Swing decides which step the song is in.
            for (const double from : {2.0, 2.27}) {
                const auto play = [&](const vr::Params& p, const vr::ModRoutes& r, bool afterReset) {
                    vr::Engine engine;
                    engine.prepare(48000.0, kBlock);
                    engine.setOversamplingOverride(1);
                    engine.setSequence(pattern);
                    engine.setRoutes(r);
                    engine.syncParams(p);
                    vr::Expression expression;
                    expression.modWheel = 1.0f;
                    std::array<float, kBlock> left{}, right{};
                    std::vector<float> out;
                    const auto run = [&](double ppq, int blocks) {
                        for (int b = 0; b < blocks; ++b) {
                            engine.process(p, {120.0, ppq + b * kBlock / 24000.0, true}, expression, left.data(),
                                           right.data(), kBlock);
                            out.insert(out.end(), left.begin(), left.end());
                        }
                    };
                    if (afterReset) {
                        run(0.0, 40);
                        engine.reset();
                        out.clear();
                    }
                    run(from, 40);
                    return out;
                };
                for (const bool afterReset : {false, true}) {
                    const auto want = play(set, {}, afterReset);
                    const auto got = play(routed, routes, afterReset);
                    float apart = 0.0f;
                    for (std::size_t i = 0; i < want.size(); ++i)
                        apart = std::max(apart, std::abs(want[i] - got[i]));
                    INFO(setting.name << " by " << held.name << " from beat " << from
                                      << (afterReset ? " after a reset" : " on a new engine"));
                    CHECK(apart < 1.0e-6f);
                }
            }
        }
    }
}

TEST_CASE("The noise burst is as loud at each sample rate and Quality", "[engine][truth][noise]") {
    using vr::ParamId;
    // From 2 to 6 kHz, over the low sine it rides on.
    const auto level = [](double sr, int oversampling, float noise) {
        vr::Params p;
        p[ParamId::oscShape] = 0.0f;
        p[ParamId::fmIndex] = 0.0f;
        p[ParamId::modLevel] = 0.0f;
        p[ParamId::foldAmount] = 0.0f;
        p[ParamId::foldMix] = 0.0f;
        p[ParamId::overdrive] = 0.0f;
        p[ParamId::acidMix] = 0.0f;
        p[ParamId::chorusMix] = 0.0f;
        p[ParamId::delayMix] = 0.0f;
        p[ParamId::spaceMix] = 0.0f;
        p[ParamId::seqMode] = 0.0f;
        p[ParamId::ampSustain] = 1.0f;
        p[ParamId::noiseLevel] = noise;
        vr::Engine engine;
        engine.prepare(sr, 256);
        engine.setOversamplingOverride(oversampling);
        engine.syncParams(p);
        engine.noteOn(24, 0.8f);
        const auto low = hba::dsp::SvfCoefs::make(2000.0, 0.7071, sr),
                   high = hba::dsp::SvfCoefs::make(6000.0, 0.7071, sr);
        std::array<hba::dsp::SvfState, 4> band{};
        double energy = 0.0;
        for (int at = 0; at < static_cast<int>(sr); at += 256) {
            std::array<float, 256> l{}, r{};
            engine.process(p, {}, {}, l.data(), r.data(), 256);
            for (const float in : l) {
                const double y = band[1].highpass(low, band[0].highpass(low, in));
                const double x = band[3].lowpass(high, band[2].lowpass(high, y));
                energy += x * x / sr;
            }
        }
        return 10.0 * std::log10(energy + 1.0e-20);
    };
    const double reference = level(48000.0, 2, 0.4f);
    REQUIRE(reference > level(48000.0, 2, 0.0f) + 10.0);
    for (const double sr : {44100.0, 48000.0, 96000.0, 192000.0})
        for (const int oversampling : {1, 2, 4}) {
            const double here = level(sr, oversampling, 0.4f);
            INFO(reference << " dB at 48 kHz and 2x, " << here << " at " << sr << " and " << oversampling << "x");
            CHECK(std::abs(here - reference) < 1.0);
        }
}

TEST_CASE("A hot resonance rings as loud at each sample rate and Quality", "[engine][truth][acid][lpg]") {
    // The level of a loud 110 Hz saw, of harmonics up to 4.4 kHz, through a resonant filter.
    const auto level = [](double rate, const auto& filter) {
        const int settle = static_cast<int>(0.05 * rate), count = static_cast<int>(0.2 * rate);
        double energy = 0.0;
        for (int i = 0; i < settle + count; ++i) {
            double in = 0.0;
            for (int k = 1; k <= 40; ++k)
                in += std::sin(2.0 * std::numbers::pi * 110.0 * k * i / rate) / k;
            const double out = filter(0.9 * in, rate);
            if (i >= settle)
                energy += out * out;
        }
        return 10.0 * std::log10(energy / count);
    };
    const auto check = [&](const auto& makeFilter) {
        const double reference = level(96000.0, makeFilter());
        for (const double rate : {48000.0, 88200.0, 176400.0, 192000.0, 384000.0}) {
            const double here = level(rate, makeFilter());
            INFO(reference << " dB at 96 kHz, " << here << " at " << rate);
            CHECK(std::abs(here - reference) < 0.25);
        }
    };
    for (const auto model : {vr::AcidModel::acid18, vr::AcidModel::nord24, vr::AcidModel::acidBp,
                             vr::AcidModel::liquid12, vr::AcidModel::notchMorph}) {
        INFO("Acid model " << static_cast<int>(model));
        check([&] {
            return [filter = std::make_shared<vr::dsp::AcidFilter>(), model](double in, double rate) {
                return filter->process(in, model, 880.0, 0.9, 0.0, rate);
            };
        });
    }
    INFO("gate");
    check([] {
        return [gate = std::make_shared<vr::dsp::VactrolLpg>()](double in, double rate) {
            return gate->processAudio(in, vr::LpgMode::lp, 880.0, 0.9, 0.3, rate);
        };
    });
}

TEST_CASE("The wave's steps and hard sync's are band-limited where feedback moves them",
          "[engine][truth][oscillator]") {
    // The modulator's cycle is a whole number of the record's bins, so whatever lands between its harmonics is an
    // alias.
    constexpr std::size_t kRecord = 32768;
    constexpr double kRate = 96000.0, kHeardHz = 16000.0;
    const auto fft = std::make_unique<hba::dsp::RealFft<static_cast<int>(kRecord)>>();
    fft->prepare(static_cast<int>(kRecord));
    const auto aliasesDb = [&](vr::OscShape shape, vr::XModMode mode, double symmetry, std::size_t bin, double index,
                               double feedback) {
        vr::dsp::ComplexOscLayer layer;
        layer.reset();
        const double hz = static_cast<double>(bin) * kRate / static_cast<double>(kRecord);
        const auto next = [&] {
            return layer.tick(hz, hz, kRate, shape, mode, symmetry, index, feedback, 0.0).mainSig;
        };
        for (std::size_t i = 0; i < 4096; ++i)
            next();
        std::vector<float> re(kRecord), im(kRecord);
        for (std::size_t i = 0; i < kRecord; ++i) {
            const double t = vr::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(kRecord);
            const double window =
                0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2.0 * t) - 0.01168 * std::cos(3.0 * t);
            re[i] = static_cast<float>(window * next());
        }
        fft->transformComplex(re.data(), im.data(), false);
        double harmonics = 0.0, aliases = 0.0;
        for (std::size_t k = 5; k <= kRecord / 2; ++k) {
            const double power =
                std::norm(std::complex<double>(static_cast<double>(re[k]), static_cast<double>(im[k])));
            if (std::min(k % bin, bin - k % bin) <= 4) // a harmonic, as wide as the window draws it
                harmonics += power;
            else if (static_cast<double>(k) * kRate / static_cast<double>(kRecord) < kHeardHz)
                aliases += power;
        }
        return 10.0 * std::log10(aliases / harmonics);
    };
    using Shape = vr::OscShape;
    using Mode = vr::XModMode;
    for (const auto shape : {Shape::sine, Shape::triangle, Shape::saw, Shape::pulse}) {
        for (const double symmetry : {0.3, 0.5}) {
            for (const double ratio : {1.05, 1.37, 2.6}) {
                const double index = std::log2(ratio) / 3.0;
                CAPTURE(static_cast<int>(shape), symmetry, ratio);
                CHECK(aliasesDb(shape, Mode::sync, symmetry, 75u, index, 0.0) < -62.0);
                CHECK(aliasesDb(shape, Mode::sync, symmetry, 301u, index, 0.0) < -50.0);
            }
        }
    }
    // Osc Feedback moves the phase the wave is read at from one sample to the next.
    for (const auto shape : {Shape::saw, Shape::pulse}) {
        for (const double feedback : {0.1, 0.3}) {
            CAPTURE(static_cast<int>(shape), feedback);
            for (const auto mode : {Mode::tzFm, Mode::sync, Mode::ring, Mode::dualFold}) {
                CAPTURE(static_cast<int>(mode));
                CHECK(aliasesDb(shape, mode, 0.5, 150u, 0.0, feedback) < -62.0);
            }
            CHECK(aliasesDb(shape, Mode::tzFm, 0.5, 150u, 0.2, feedback) < -62.0);
            CHECK(aliasesDb(shape, Mode::feedback, 0.5, 150u, 0.3, feedback) < -44.0);
            for (const double ratio : {1.37, 2.2, 5.5})
                CHECK(aliasesDb(shape, Mode::sync, 0.5, 150u, std::log2(ratio) / 3.0, feedback) < -56.0);
            // Restarted just before the wave would have wrapped, it wraps again at once.
            CHECK(aliasesDb(shape, Mode::sync, 0.5, 150u, std::log2(2.6) / 3.0, feedback) < -39.0);
        }
    }
    // Feedback's loop is driven by that saw.
    CHECK(aliasesDb(Shape::feedback, Mode::tzFm, 0.5, 150u, 0.2, 0.3) < -48.0);
    CHECK(aliasesDb(Shape::feedback, Mode::sync, 0.5, 150u, std::log2(1.37) / 3.0, 0.3) < -48.0);
}

namespace {

struct SeqNote {
    double on = 0.0, off = 0.0; // in quarter notes
    int note = 0;
    bool slides = false; // into the note after it
};

// What the sequencer plays of one pass of a pattern at 1/16, from the song's first beat.
std::vector<SeqNote> playedNotes(const vr::SeqPattern& pattern, int pitchLen, int lockLen, float gate, float swing) {
    constexpr double kRate = 48000.0, kBpm = 125.0; // a 1/16 is 5760 samples
    constexpr int kChunk = 4, kStep = 5760;
    vr::Params p;
    p[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::seq);
    p[vr::ParamId::seqRate] = 4.0f;
    p[vr::ParamId::seqGate] = gate;
    p[vr::ParamId::seqSwing] = swing;
    p[vr::ParamId::seqPitchLen] = static_cast<float>(pitchLen);
    p[vr::ParamId::seqLockLen] = static_cast<float>(lockLen);
    const int length = vr::seqMidiSteps(pitchLen, lockLen) * kStep;
    vr::dsp::SequencerRuntime seq;
    vr::dsp::SeqEventQueue events;
    std::vector<SeqNote> notes;
    bool sounding = false;
    seq.keyDown(48, 0.8f, false, 1);
    for (int at = 0; at < length; at += kChunk) {
        const double beat = 0.25 * at / kStep;
        seq.advance(kChunk, kRate, kBpm, true, beat, 0.0, p, pattern, events);
        for (int i = 0; i < events.count; ++i) {
            using Kind = vr::dsp::SeqEvent::Kind;
            const auto& event = events.items[static_cast<std::size_t>(i)];
            if (event.kind == Kind::slideTo && sounding && notes.back().note == event.midiNote)
                continue;
            if (sounding) {
                notes.back().off = beat;
                notes.back().slides = event.kind == Kind::slideTo;
            }
            sounding = event.kind != Kind::noteOff;
            if (sounding)
                notes.push_back({beat, 0.0, event.midiNote});
        }
    }
    if (sounding)
        notes.back().off = 0.25 * length / kStep;
    return notes;
}

// The notes of a one-track file, in the order they start.
std::vector<SeqNote> writtenNotes(const std::vector<std::uint8_t>& smf) {
    std::vector<SeqNote> notes;
    double beat = 0.0;
    for (std::size_t pos = 22; pos < smf.size();) { // past the file's header and the track's
        std::uint32_t delta = 0;
        do
            delta = (delta << 7u) | (smf[pos] & 0x7Fu);
        while ((smf[pos++] & 0x80u) != 0u);
        beat += delta / 480.0;
        if (smf[pos] == 0xFFu) {
            pos += 3u + smf[pos + 2];
            continue;
        }
        const int note = smf[pos + 1];
        if ((smf[pos] & 0xF0u) == 0x90u) {
            notes.push_back({beat, -1.0, note});
        } else {
            const auto open =
                std::ranges::find_if(notes, [&](const SeqNote& n) { return n.off < 0.0 && n.note == note; });
            REQUIRE(open != notes.end());
            open->off = beat;
        }
        pos += 3;
    }
    return notes;
}

} // namespace

TEST_CASE("The dragged MIDI holds every note as long as the sequencer plays it", "[engine][sequencer]") {
    constexpr double kTick = 1.0 / 480.0;
    hba::dsp::XorShift32 rng;
    rng.seed(0x5eed);
    const auto chance = [&](double of) { return rng.nextUnit() < of; };
    for (int trial = 0; trial < 200; ++trial) {
        vr::SeqPattern pattern{};
        for (auto& step : pattern.steps) {
            step.active = chance(0.75);
            step.semi = static_cast<std::int8_t>(chance(0.5) ? 0 : 7);
            step.slide = chance(0.4);
            step.ratchet = static_cast<std::uint8_t>(chance(0.5) ? 1 : 2 + static_cast<int>(rng.nextUnit() * 3.0));
            step.prob = chance(0.8) ? 100 : 50;
        }
        const int pitchLen = 1 + static_cast<int>(rng.nextUnit() * 16.0), lockLen = 8;
        const float gate = std::array{0.3f, 0.55f, 0.95f, 1.0f}[static_cast<std::size_t>(trial % 4)];
        const float swing = chance(0.5) ? 0.0f : 0.6f;
        const auto played = playedNotes(pattern, pitchLen, lockLen, gate, swing);
        const auto written = writtenNotes(vr::buildSeqMidiBytes(pattern, pitchLen, 0, 4, gate, swing, 125.0, lockLen));
        CAPTURE(trial, pitchLen, gate, swing);
        REQUIRE(written.size() == played.size());
        for (std::size_t i = 0; i < played.size(); ++i) {
            CAPTURE(i, played[i].on, played[i].off, written[i].on, written[i].off, played[i].slides);
            CHECK(written[i].note == played[i].note);
            CHECK(std::abs(written[i].on - played[i].on) < 1.5 * kTick);
            // A slide to another pitch overlaps it, which is how a synth that plays the file knows to glide.
            CHECK(written[i].off - played[i].off > -1.5 * kTick);
            CHECK(written[i].off - played[i].off < (played[i].slides ? 0.03 : 1.5 * kTick));
        }
    }
}

TEST_CASE("The oscillator picture draws the cycle a held note plays, in every shape and mode",
          "[engine][truth][oscillator][picture]") {
    constexpr double kNoteHz = 110.0;
    constexpr int kSpans = vr::OscPicture::kPoints - 1;
    vr::OscPicture picture;
    for (int shape = 0; shape < static_cast<int>(vr::OscShape::count); ++shape)
        for (int xmod = 0; xmod < static_cast<int>(vr::XModMode::count); ++xmod)
            for (const double symmetry : {0.3, 0.5, 0.8})
                for (const double fm : {0.24, 0.7})
                    for (const double ratio : {1.5, 2.0}) {
                        vr::OscPicture::Settings at;
                        at.shape = static_cast<vr::OscShape>(shape);
                        at.xmod = static_cast<vr::XModMode>(xmod);
                        at.symmetry = symmetry;
                        at.fmIndex = fm;
                        at.ratio = ratio;
                        at.feedback = 0.3;
                        at.modLevel = 0.4;
                        const auto& drawn = picture.of(at);

                        // Feedback mode's loop, a sample long, can buzz at a pitch the sample rate sets: compare it
                        // over as many samples a cycle as the picture plays.
                        const int ticksPerPoint = at.xmod == vr::XModMode::feedback ? 2 : 4;
                        const int ticksPerCycle = kSpans * ticksPerPoint;
                        const double rate = kNoteHz * ticksPerCycle;
                        const int heldCycles = at.shape == vr::OscShape::feedback ? vr::OscPicture::kLoopCycles : 32;
                        vr::dsp::ComplexOscLayer layer;
                        layer.reset();
                        std::vector<double> played(static_cast<std::size_t>((heldCycles + 2) * ticksPerCycle));
                        for (auto& y : played)
                            y = layer
                                    .tick(kNoteHz, kNoteHz * ratio, rate, at.shape, at.xmod, at.symmetry, at.fmIndex,
                                          at.feedback, at.modLevel)
                                    .mainSig;

                        // A step drawn a point early or late is still that step: each point must lie within what the
                        // note plays from the point before to the point after.
                        const int start = heldCycles * ticksPerCycle - 1; // a tick moves the carrier before it plays
                        double worst = 0.0;
                        for (int i = 0; i <= kSpans; ++i) {
                            const auto from = played.begin() + start + (i - 1) * ticksPerPoint;
                            const auto [low, high] = std::minmax_element(from, from + 2 * ticksPerPoint + 1);
                            const double y = drawn.main[static_cast<std::size_t>(i)];
                            worst = std::max({worst, *low - y, y - *high});
                        }
                        CAPTURE(shape, xmod, symmetry, fm, ratio);
                        CHECK(worst < 0.05);
                    }
}

TEST_CASE("The Fold curve is the level the folder stage plays, its bias offset taken off",
          "[engine][truth][fold][picture]") {
    // At this rate the DC blocker has hardly begun when a held level has passed the folder's one-sample delay.
    constexpr double kRate = 4.0e7;
    for (int m = 0; m < static_cast<int>(vr::FoldModel::count); ++m)
        for (const double amount : {0.0, 0.35, 0.9})
            for (const double sym : {-0.7, 0.0, 0.4})
                for (const double mix : {0.6, 1.0})
                    for (const double overdrive : {0.0, 0.5})
                        for (const double level : {-1.0, -0.4, 0.0, 0.25, 0.8}) {
                            const auto model = static_cast<vr::FoldModel>(m);
                            vr::dsp::Adaa2Wavefolder folder;
                            folder.reset();
                            double played = 0.0;
                            for (int i = 0; i < 4; ++i)
                                played = folder.process(level, model, amount, sym, 0.0, mix, overdrive, 0.0, kRate);
                            CAPTURE(m, amount, sym, mix, overdrive, level);
                            CHECK(vr::law::foldStageTransfer(model, level, amount, sym, mix, overdrive) ==
                                  Catch::Approx(played).margin(1.0e-3));
                        }
}

TEST_CASE("Holding a law's last answer changes no bit of the sound", "[engine][held-laws]") {
    hba::core::test::checkHoldingChangesNothing(vr::kParams, vr::fromNormalized, 6,
                                                {{"acidEnvAmt", 0.0f}, {"glideMs", 0.0f}, {"foldSym", 0.3f}},
                                                {45, 52, 52, 48, 57, 40, 40});
}
