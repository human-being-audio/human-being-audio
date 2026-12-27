// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Quantitative empirical engine verification tests for Peak Mantle:
//   - Exact reported latency in Direct and Precision
//   - 3-band OTT < -110 dB unity null at 0% Depth across both crossover modes and sample rates
//   - Dispersive Chirp 2-8+ dB crest reduction on 24-harmonic 55 Hz neuro burst with unity RMS
//   - 24-band Bark Perceptual Clipper >= 4.5 dB lower audible IMD (NMR) than memoryless hard-clip at -6 LUFS
//   - 4x inter-sample peak safety limiter ceiling integrity under worst-case ISP stress tests
//   - Delta audition, Auto-Gain LUFS matching, tailSeconds() -90 dBFS bound, NaN safety
#include "cr/engine.h"

#include "../../tools/test_signal.h"

#include <hba/core/test/click.h>
#include <hba/dsp/bark_masking.h>
#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace {

using namespace cr;
using hba::core::test::peakAboveDb;

Params unityParams(LatencyMode mode) {
    Params p = Params::defaults();
    p.set(ParamId::latencyMode, static_cast<float>(mode));
    p.set(ParamId::chirpOn, 0.0f);
    p.set(ParamId::dispersion, 0.0f);
    p.set(ParamId::ottDepth, 0.0f);
    p.set(ParamId::clipOn, 0.0f);
    p.set(ParamId::limitOn, 0.0f);
    p.set(ParamId::mix, 1.0f);
    return p;
}

void processInBlocks(Engine& eng, const Params& p, std::vector<float>& l, std::vector<float>& r, int block = 256) {
    Transport tr{};
    tr.bpm = 172.0;
    tr.playing = true;
    const int n = static_cast<int>(l.size());
    for (int pos = 0; pos < n; pos += block) {
        const int chunk = std::min(block, n - pos);
        tr.ppq = (static_cast<double>(pos) / eng.sampleRate()) * (tr.bpm / 60.0);
        eng.process(p, tr, l.data() + pos, r.data() + pos, chunk);
    }
}

double rmsDb(const std::vector<float>& x, int start = 0) {
    double s = 0.0;
    int count = 0;
    for (int i = start; i < static_cast<int>(x.size()); ++i) {
        const double v = static_cast<double>(x[static_cast<std::size_t>(i)]);
        s += v * v;
        ++count;
    }
    return count > 0 ? 10.0 * std::log10(std::max(s / count, 1.0e-20)) : -200.0;
}

double peakLin(const std::vector<float>& x, int start = 0) {
    double pk = 0.0;
    for (int i = start; i < static_cast<int>(x.size()); ++i)
        pk = std::max(pk, std::abs(static_cast<double>(x[static_cast<std::size_t>(i)])));
    return pk;
}

// A sine through the engine at `sampleRate`, its parameters as `before` for the first half and `after` for the second.
std::vector<float> playSine(Engine& eng, double hz, double peak, int samples, const Params& before,
                            const Params& after) {
    std::vector<float> l(static_cast<std::size_t>(samples));
    for (int i = 0; i < samples; ++i)
        l[static_cast<std::size_t>(i)] =
            static_cast<float>(peak * std::sin(hba::dsp::kTwoPi * hz * i / eng.sampleRate()));
    auto r = l;
    const int half = samples / 2;
    for (int pos = 0; pos < samples; pos += 240) {
        const int chunk = std::min(240, samples - pos);
        eng.process(pos < half ? before : after, Transport{}, l.data() + pos, r.data() + pos, chunk);
    }
    return l;
}

double largestStep(const std::vector<float>& x, int start) {
    double step = 0.0;
    for (auto i = static_cast<std::size_t>(start) + 1; i < x.size(); ++i)
        step = std::max(step, std::abs(static_cast<double>(x[i]) - static_cast<double>(x[i - 1])));
    return step;
}

// A 110 Hz sine at -12 dBFS while the parameters move from `before` to `after` over `seconds`, 0.4 s in.
std::vector<float> playMove(const Params& before, const Params& after, double seconds, const ModRoutes& routes = {}) {
    constexpr double kRate = 48000.0;
    constexpr int kBlock = 64;
    Engine eng;
    eng.prepare(kRate, kBlock);
    eng.setRoutes(routes);
    std::vector<float> l(static_cast<std::size_t>((0.8 + seconds) * kRate));
    for (std::size_t i = 0; i < l.size(); ++i)
        l[i] = static_cast<float>(0.25 * std::sin(hba::dsp::kTwoPi * 110.0 * static_cast<double>(i) / kRate));
    auto r = l;
    Transport transport{};
    transport.bpm = 120.0;
    transport.playing = true;
    for (int pos = 0; pos < static_cast<int>(l.size()); pos += kBlock) {
        const double at = pos / kRate;
        const auto moved = static_cast<float>(at < 0.4 ? 0.0 : std::min(1.0, (at - 0.4) / std::max(seconds, 1.0e-9)));
        Params p = before;
        for (std::size_t i = 0; i < p.values.size(); ++i)
            p.values[i] += moved * (after.values[i] - before.values[i]);
        transport.ppq = 2.0 * at;
        eng.process(p, transport, l.data() + pos, r.data() + pos, std::min(kBlock, static_cast<int>(l.size()) - pos));
    }
    return l;
}

// Seconds after a burst of `hz` stops until the output stays under -90 dBFS.
double measuredTail(double sampleRate, double hz, const Params& p) {
    Engine eng;
    eng.prepare(sampleRate, 256);
    eng.setRoutes({});
    const int burst = static_cast<int>(0.3 * sampleRate);
    std::vector<float> l(static_cast<std::size_t>(burst) * 3, 0.0f);
    for (int i = 0; i < burst; ++i)
        l[static_cast<std::size_t>(i)] = static_cast<float>(std::sin(hba::dsp::kTwoPi * hz * i / sampleRate));
    auto r = l;
    processInBlocks(eng, p, l, r, 256);
    int last = burst;
    for (int i = burst; i < static_cast<int>(l.size()); ++i)
        if (std::abs(l[static_cast<std::size_t>(i)]) > 3.1623e-5f)
            last = i;
    return static_cast<double>(last - burst) / sampleRate;
}

// Nothing but the chirp, so what the engine plays is what leaves the chirp.
Params chirpAlone(float dispersion, float focus, float spread, float subAnchor, int order) {
    Params p = unityParams(LatencyMode::direct);
    p.set(ParamId::chirpOn, 1.0f);
    p.set(ParamId::dispersion, dispersion);
    p.set(ParamId::chirpFocus, focus);
    p.set(ParamId::chirpSpread, spread);
    p.set(ParamId::subAnchor, subAnchor);
    p.set(ParamId::chirpOrder, static_cast<float>(order));
    return p;
}

struct ChirpTake {
    double fellDb = 0.0;     // how far the highest peak of the whole take fell, measured on the audio
    std::vector<float> read; // what the engine reported after each block
    std::vector<float> played;
};

ChirpTake playChirp(Engine& eng, const Params& p, std::vector<float> l, std::vector<float> r, int block) {
    ChirpTake take;
    const double in = std::max(peakLin(l), peakLin(r));
    const int n = static_cast<int>(l.size());
    for (int pos = 0; pos < n; pos += block) {
        eng.process(p, Transport{}, l.data() + pos, r.data() + pos, std::min(block, n - pos));
        take.read.push_back(eng.telemetry().chirpCrestReductionDb);
    }
    take.fellDb = hba::dsp::gainToDb(in / std::max(peakLin(l), peakLin(r)));
    take.played = std::move(l);
    return take;
}

} // namespace

TEST_CASE("Engine reports exact latency and passes impulse at exact sample index", "[engine]") {
    for (double sr : {44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0, 384000.0}) {
        for (LatencyMode mode : {LatencyMode::direct, LatencyMode::precision}) {
            Engine eng;
            eng.prepare(sr, 256);
            const Params p = unityParams(mode);

            constexpr int n = 4096;
            std::vector<float> l(n, 0.0f);
            std::vector<float> r(n, 0.0f);
            l[300] = 1.0f;
            r[300] = 1.0f;
            processInBlocks(eng, p, l, r, 128);

            const int expected = Engine::latencySamplesFor(p, sr);
            CHECK(eng.latencySamples() == expected);
            CHECK(expected <= (mode == LatencyMode::precision ? 0.015 * sr : 0.0));

            int peakIdx = -1;
            float peakVal = 0.0f;
            for (int i = 0; i < n; ++i) {
                if (std::abs(l[static_cast<std::size_t>(i)]) > peakVal) {
                    peakVal = std::abs(l[static_cast<std::size_t>(i)]);
                    peakIdx = i;
                }
            }
            INFO("sr=" << sr << " mode=" << static_cast<int>(mode));
            CHECK(peakIdx == 300 + expected);
            CHECK(peakVal == Catch::Approx(1.0f).margin(1.0e-5f));
        }
    }
}

TEST_CASE("3-band OTT at 0% Depth nulls against latency-matched dry path to < -110 dB", "[engine]") {
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        for (LatencyMode mode : {LatencyMode::direct, LatencyMode::precision}) {
            Engine eng;
            eng.prepare(sr, 256);
            Params p = unityParams(mode);
            p.set(ParamId::ottDepth, 0.0f);
            p.set(ParamId::lowXover, 180.0f);
            p.set(ParamId::highXover, 2800.0f);

            constexpr int n = 8192;
            std::vector<float> srcL(n), srcR(n);
            for (int i = 0; i < n; ++i) {
                const double t = static_cast<double>(i) / sr;
                srcL[static_cast<std::size_t>(i)] = static_cast<float>(0.35 * std::sin(hba::dsp::kTwoPi * 75.0 * t) +
                                                                       0.25 * std::sin(hba::dsp::kTwoPi * 620.0 * t) +
                                                                       0.20 * std::sin(hba::dsp::kTwoPi * 4800.0 * t));
                srcR[static_cast<std::size_t>(i)] =
                    static_cast<float>(0.35 * std::sin(hba::dsp::kTwoPi * 75.0 * t + 0.3) +
                                       0.25 * std::sin(hba::dsp::kTwoPi * 620.0 * t + 0.7) +
                                       0.20 * std::sin(hba::dsp::kTwoPi * 4800.0 * t + 1.1));
            }
            auto wetL = srcL;
            auto wetR = srcR;
            processInBlocks(eng, p, wetL, wetR, 256);

            const int delay = eng.latencySamples();
            std::vector<float> diffL(static_cast<std::size_t>(n - delay));
            std::vector<float> diffR(static_cast<std::size_t>(n - delay));
            for (int i = delay; i < n; ++i) {
                const auto ui = static_cast<std::size_t>(i);
                const auto ud = static_cast<std::size_t>(i - delay);
                diffL[ud] = wetL[ui] - srcL[ud];
                diffR[ud] = wetR[ui] - srcR[ud];
            }
            const double nullDb = std::max(rmsDb(diffL, 512), rmsDb(diffR, 512));
            INFO("sr=" << sr << " mode=" << static_cast<int>(mode) << " nullDb=" << nullDb);
            CHECK(nullDb < -110.0);
        }
    }
}

TEST_CASE("Dispersive Chirp lowers 24-harmonic 55 Hz neuro burst crest factor by > 5 dB at unity RMS", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int n = 24000; // the readout waits the 240 ms a sound can take to come out of the chirp
    std::vector<float> dry(n, 0.0f);
    for (int i = 0; i < n; ++i) {
        double s = 0.0;
        for (int h = 1; h <= 24; ++h)
            s += std::cos(hba::dsp::kTwoPi * 55.0 * h * i / sr) / std::sqrt(static_cast<double>(h));
        dry[static_cast<std::size_t>(i)] = static_cast<float>(s);
    }
    const double pk0 = peakLin(dry);
    for (float& v : dry)
        v = static_cast<float>(v / pk0);
    constexpr int start = 2048;
    const int wholeCycles = static_cast<int>(std::lround(8.0 * sr / 55.0)); // exact 8 periods of 55 Hz
    auto windowRmsDb = [](const std::vector<float>& x, int a, int len) {
        double s = 0.0;
        for (int i = a; i < a + len; ++i) {
            const double v = static_cast<double>(x[static_cast<std::size_t>(i)]);
            s += v * v;
        }
        return 10.0 * std::log10(std::max(s / len, 1.0e-20));
    };
    const double dryRmsDb = windowRmsDb(dry, start, wholeCycles);
    const double dryCrestDb = hba::dsp::gainToDb(peakLin(dry, start)) - dryRmsDb;

    Engine eng;
    eng.prepare(sr, 256);
    Params p = unityParams(LatencyMode::direct);
    p.set(ParamId::chirpOn, 1.0f);
    p.set(ParamId::dispersion, 0.90f);
    p.set(ParamId::chirpFocus, 600.0f);
    p.set(ParamId::chirpSpread, 0.75f);
    p.set(ParamId::subAnchor, 90.0f);
    p.set(ParamId::chirpOrder, 3.0f); // 16 sections

    auto wetL = dry;
    auto wetR = dry;
    processInBlocks(eng, p, wetL, wetR, 256);

    const double wetRmsDb = windowRmsDb(wetL, start, wholeCycles);
    const double wetCrestDb = hba::dsp::gainToDb(peakLin(wetL, start)) - wetRmsDb;
    const double reductionDb = dryCrestDb - wetCrestDb;

    INFO("dryCrest=" << dryCrestDb << " wetCrest=" << wetCrestDb << " reduction=" << reductionDb
                     << " rmsDiff=" << (wetRmsDb - dryRmsDb));
    // Allpass preserves steady-state RMS within 0.01 dB while slashing peak crest by > 5 dB!
    CHECK(std::abs(wetRmsDb - dryRmsDb) < 0.01);
    CHECK(reductionDb > 5.0);
    CHECK(eng.telemetry().chirpCrestReductionDb > 2.0f);
}

TEST_CASE("24-Band Bark Perceptual Clipper achieves >= 4.5 dB lower audible IMD than memoryless hard-clip at -6 LUFS",
          "[engine][perceptual]") {
    constexpr double sr = 48000.0;
    constexpr int n = 48000; // 1.0 second full cycle
    std::vector<float> sig(n, 0.0f);
    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / sr;
        const double bass =
            0.42 * std::sin(hba::dsp::kTwoPi * 55.0 * t) + 0.20 * std::sin(hba::dsp::kTwoPi * 110.0 * t + 0.4);
        const double chord = 0.12 * std::sin(hba::dsp::kTwoPi * 330.0 * t) +
                             0.10 * std::sin(hba::dsp::kTwoPi * 440.0 * t + 1.1) +
                             0.08 * std::sin(hba::dsp::kTwoPi * 660.0 * t + 2.0);
        const double lead =
            0.07 * std::sin(hba::dsp::kTwoPi * 2200.0 * t + 0.7) + 0.04 * std::sin(hba::dsp::kTwoPi * 3400.0 * t + 1.3);
        const double beatT = std::fmod(t, 0.25);
        const double kick = 0.90 * std::exp(-beatT * 32.0) *
                            std::sin(hba::dsp::kTwoPi * (52.0 + 160.0 * std::exp(-beatT * 55.0)) * beatT);
        const double snareT = std::fmod(t + 0.125, 0.25);
        const double snare =
            0.60 * std::exp(-snareT * 48.0) *
            (std::sin(hba::dsp::kTwoPi * 200.0 * snareT) + 0.35 * std::sin(hba::dsp::kTwoPi * 1850.0 * snareT));
        sig[static_cast<std::size_t>(i)] = static_cast<float>(bass + chord + lead + kick + snare);
    }
    const double pk0 = peakLin(sig);
    for (float& v : sig)
        v = static_cast<float>(v / pk0 * 0.9);

    auto measureLufs = [&](const std::vector<float>& buf) {
        return hba::dsp::LoudnessMeter::measureIntegratedLufs(buf.data(), buf.data(), static_cast<int>(buf.size()), sr);
    };

    // 1) Baseline: memoryless hard-clip matched to -6.0 LUFS.
    auto runHardClip = [&](double drive) {
        std::vector<float> out(n);
        for (int i = 0; i < n; ++i)
            out[static_cast<std::size_t>(i)] = static_cast<float>(
                std::clamp(static_cast<double>(sig[static_cast<std::size_t>(i)]) * drive, -1.0, 1.0));
        return out;
    };
    double lo = 0.5, hi = 8.0;
    for (int it = 0; it < 16; ++it) {
        const double mid = 0.5 * (lo + hi);
        if (measureLufs(runHardClip(mid)) < -6.0)
            lo = mid;
        else
            hi = mid;
    }
    const auto hardOut = runHardClip(0.5 * (lo + hi));
    const double hardLufs = measureLufs(hardOut);
    const auto hardReport =
        hba::dsp::measureAudibleDistortion(sig.data(), sig.data(), hardOut.data(), hardOut.data(), n, sr);

    // 2) Peak Mantle Stage 3 Bark Perceptual Clipper (Precision mode, 8x HIIR ADAA2) matched to exact -6.0 LUFS.
    auto runPerceptual = [&](double driveDb) {
        Engine eng;
        eng.prepare(sr, 256);
        Params p = unityParams(LatencyMode::precision);
        p.set(ParamId::clipOn, 1.0f);
        p.set(ParamId::clipMode, static_cast<float>(ClipMode::perceptual));
        p.set(ParamId::clipDrive, static_cast<float>(driveDb));
        p.set(ParamId::clipThresh, 0.0f);
        p.set(ParamId::clipKnee, 0.20f);
        p.set(ParamId::clipMasking, 1.0f);
        p.set(ParamId::oversample, static_cast<float>(OversampleChoice::x8));
        auto l = sig;
        auto r = sig;
        processInBlocks(eng, p, l, r, 256);
        return l;
    };
    double loDb = 0.0, hiDb = 16.0;
    for (int it = 0; it < 16; ++it) {
        const double mid = 0.5 * (loDb + hiDb);
        if (measureLufs(runPerceptual(mid)) < -6.0)
            loDb = mid;
        else
            hiDb = mid;
    }
    const auto percOut = runPerceptual(0.5 * (loDb + hiDb));
    const double percLufs = measureLufs(percOut);
    constexpr int delay = law::precisionLatencySamples(sr);
    const auto percReport = hba::dsp::measureAudibleDistortion(sig.data(), sig.data(), percOut.data() + delay,
                                                               percOut.data() + delay, n - delay, sr);

    const double nmrAdvantageDb = hardReport.meanNmrDb - percReport.meanNmrDb;
    INFO("hardLufs=" << hardLufs << " percLufs=" << percLufs << " hardNMR=" << hardReport.meanNmrDb
                     << " percNMR=" << percReport.meanNmrDb << " advantage=" << nmrAdvantageDb << " dB");
    CHECK(std::abs(hardLufs - percLufs) < 0.25);
    CHECK(nmrAdvantageDb >= 4.5);
}

TEST_CASE("4x oversampled safety limiter holds inter-sample peaks strictly <= ceiling across rates", "[engine]") {
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        for (float link : {0.0f, 0.5f, 1.0f}) {
            Engine eng;
            eng.prepare(sr, 256);
            Params p = unityParams(LatencyMode::precision);
            p.set(ParamId::limitOn, 1.0f);
            p.set(ParamId::ceiling, -1.0f);
            p.set(ParamId::limLink, link);
            p.set(ParamId::limRelease, 45.0f);
            p.set(ParamId::inputGain, 10.0f); // Slam +10 dB into the limiter!

            constexpr int n = 16384;
            std::vector<float> l(n), r(n);
            for (int i = 0; i < n; ++i) {
                // Worst-case +3 dB inter-sample peak stimulus: fs/4 sine at 45-deg phase + burst!
                const double env = (i % 2048) < 1024 ? 1.0 : 0.25;
                l[static_cast<std::size_t>(i)] =
                    static_cast<float>(env * std::sin(0.5 * hba::dsp::kPi * i + 0.25 * hba::dsp::kPi));
                r[static_cast<std::size_t>(i)] =
                    static_cast<float>(0.8 * env * std::sin(0.75 * hba::dsp::kPi * i + 0.35 * hba::dsp::kPi));
            }
            processInBlocks(eng, p, l, r, 256);

            std::vector<float> interleaved(static_cast<std::size_t>(n) * 2);
            for (int i = 0; i < n; ++i) {
                const auto ui = static_cast<std::size_t>(i);
                interleaved[ui * 2] = l[ui];
                interleaved[ui * 2 + 1] = r[ui];
            }
            const double tp = hba::dsp::stereoTruePeak(interleaved);
            const double tpDb = hba::dsp::gainToDb(tp);
            INFO("sr=" << sr << " link=" << link << " tpDb=" << tpDb);
            CHECK(tpDb <= -1.0 + 0.02);
            CHECK(eng.telemetry().gainReductionDb > 4.0f);
        }
    }
}

TEST_CASE("Delta audition outputs exact wet minus latency-aligned dry", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int n = 8192;
    std::vector<float> srcL(n), srcR(n);
    for (int i = 0; i < n; ++i) {
        srcL[static_cast<std::size_t>(i)] = static_cast<float>(0.6 * std::sin(hba::dsp::kTwoPi * 320.0 * i / sr));
        srcR[static_cast<std::size_t>(i)] = static_cast<float>(0.6 * std::sin(hba::dsp::kTwoPi * 520.0 * i / sr));
    }

    Params p = unityParams(LatencyMode::precision);
    p.set(ParamId::clipOn, 1.0f);
    p.set(ParamId::clipMode, static_cast<float>(ClipMode::soft));
    p.set(ParamId::clipDrive, 6.0f);

    Engine engWet;
    engWet.prepare(sr, 256);
    auto wetL = srcL, wetR = srcR;
    processInBlocks(engWet, p, wetL, wetR, 256);

    Engine engDelta;
    engDelta.prepare(sr, 256);
    p.set(ParamId::delta, 1.0f);
    auto deltaL = srcL, deltaR = srcR;
    processInBlocks(engDelta, p, deltaL, deltaR, 256);

    const int delay = engWet.latencySamples();
    double maxErr = 0.0;
    for (int i = delay + 512; i < n; ++i) {
        const auto ui = static_cast<std::size_t>(i);
        const auto ud = static_cast<std::size_t>(i - delay);
        maxErr = std::max(maxErr, std::abs(static_cast<double>(deltaL[ui] - (wetL[ui] - srcL[ud]))));
        maxErr = std::max(maxErr, std::abs(static_cast<double>(deltaR[ui] - (wetR[ui] - srcR[ud]))));
    }
    CHECK(maxErr < 1.0e-5);
}

TEST_CASE("Engine tail decays strictly below -90 dBFS within reported tailSeconds", "[engine][tail]") {
    constexpr double sr = 48000.0;
    Engine eng;
    eng.prepare(sr, 256);
    Params p = Params::defaults();
    p.set(ParamId::dispersion, 0.95f);
    p.set(ParamId::chirpOrder, 3.0f);
    p.set(ParamId::ottDepth, 0.75f);
    p.set(ParamId::ottRelease, 350.0f);
    p.set(ParamId::clipDrive, 8.0f);
    p.set(ParamId::limRelease, 300.0f);

    const double tailSec = eng.tailSeconds(p, defaultRoutes());
    REQUIRE(tailSec > 0.1);
    REQUIRE(tailSec < 3.0);

    // Excite with 0.25 s burst then feed silence for `tailSec`.
    const int burst = static_cast<int>(sr * 0.25);
    const int silence = static_cast<int>(std::ceil(tailSec * sr));
    std::vector<float> l(static_cast<std::size_t>(burst + silence), 0.0f);
    std::vector<float> r(static_cast<std::size_t>(burst + silence), 0.0f);
    for (int i = 0; i < burst; ++i) {
        const float s = static_cast<float>(0.8 * std::sin(hba::dsp::kTwoPi * 90.0 * i / sr));
        l[static_cast<std::size_t>(i)] = s;
        r[static_cast<std::size_t>(i)] = s;
    }
    processInBlocks(eng, p, l, r, 256);

    const double endPeak = std::max(peakLin(l, burst + silence - 512), peakLin(r, burst + silence - 512));
    const double endDb = hba::dsp::gainToDb(std::max(endPeak, 1.0e-12));
    INFO("tailSec=" << tailSec << " endDb=" << endDb);
    CHECK(endDb < -90.0);
}

TEST_CASE("The reported tail covers a low, dense Chirp and Warm's settling at the shortest releases and most gain",
          "[engine][tail]") {
    const double sr = GENERATE(44100.0, 48000.0, 96000.0);
    Params p = Params::defaults();
    p.set(ParamId::limRelease, spec(ParamId::limRelease).min);
    p.set(ParamId::ottRelease, spec(ParamId::ottRelease).min);
    p.set(ParamId::ottTime, spec(ParamId::ottTime).min);
    const bool chirp = GENERATE(true, false);
    p.set(ParamId::chirpOn, chirp ? 1.0f : 0.0f);
    p.set(ParamId::dispersion, 1.0f);
    p.set(ParamId::chirpFocus, spec(ParamId::chirpFocus).min);
    p.set(ParamId::chirpSpread, 0.0f);
    p.set(ParamId::subAnchor, spec(ParamId::subAnchor).min);
    p.set(ParamId::chirpOrder, 3.0f);
    p.set(ParamId::chirpPolarity, static_cast<float>(ChirpPolarity::split));
    if (GENERATE(false, true)) {
        p.set(ParamId::ottDepth, 1.0f);
        p.set(ParamId::lowGain, 12.0f);
        p.set(ParamId::clipMode, static_cast<float>(ClipMode::warm));
        p.set(ParamId::clipDrive, 24.0f);
        p.set(ParamId::limitOn, 0.0f);
        p.set(ParamId::autoGain, 1.0f);
        p.set(ParamId::outputGain, 12.0f);
    }
    Engine eng;
    eng.prepare(sr, 256);
    const double reported = eng.tailSeconds(p, {});
    CHECK(reported < 0.5);
    for (double hz : {40.0, 72.0, 85.0}) {
        INFO("sr=" << sr << " chirp=" << chirp << " drive=" << p[ParamId::clipDrive] << " hz=" << hz);
        CHECK(measuredTail(sr, hz, p) < reported);
    }
}

TEST_CASE("Engine handles NaN/Inf inputs cleanly", "[engine]") {
    Engine eng;
    eng.prepare(48000.0, 256);
    Params p = Params::defaults();
    p.set(ParamId::dispersion, 0.5f);
    p.set(ParamId::ottDepth, 0.5f);
    p.set(ParamId::clipDrive, 4.0f);

    std::vector<float> l(2048, 0.2f);
    std::vector<float> r(2048, -0.2f);
    l[100] = std::numeric_limits<float>::quiet_NaN();
    r[101] = std::numeric_limits<float>::infinity();
    processInBlocks(eng, p, l, r, 256);

    for (std::size_t i = 0; i < l.size(); ++i) {
        REQUIRE(std::isfinite(l[i]));
        REQUIRE(std::isfinite(r[i]));
    }
}

TEST_CASE("Feedforward Auto-Gain matches input LUFS stably, respects outputGain, and stays safe under Delta",
          "[engine][autogain]") {
    constexpr double sr = 48000.0;
    constexpr int n = 96000; // 2.0 s
    std::vector<float> srcL(n), srcR(n);
    for (int i = 0; i < n; ++i) {
        const double s =
            0.22 * std::sin(hba::dsp::kTwoPi * 220.0 * i / sr) + 0.14 * std::sin(hba::dsp::kTwoPi * 997.0 * i / sr);
        srcL[static_cast<std::size_t>(i)] = static_cast<float>(s);
        srcR[static_cast<std::size_t>(i)] = static_cast<float>(s);
    }

    // Measure dry reference LUFS.
    hba::dsp::LoudnessMeter dryMeter;
    dryMeter.prepare(sr);
    for (int i = 0; i < n; ++i)
        dryMeter.processSample(srcL[static_cast<std::size_t>(i)], srcR[static_cast<std::size_t>(i)]);
    const double dryLufs = dryMeter.momentaryLufs();

    // Process with +6 dB input drive + clipping + Auto-Gain ON, outputGain = 0 dB.
    Engine eng;
    eng.prepare(sr, 256);
    Params p = unityParams(LatencyMode::precision);
    p.set(ParamId::inputGain, 6.0f);
    p.set(ParamId::clipOn, 1.0f);
    p.set(ParamId::clipDrive, 4.0f);
    p.set(ParamId::autoGain, 1.0f);
    auto outL = srcL, outR = srcR;
    processInBlocks(eng, p, outL, outR, 256);
    const double matchedLufs = eng.telemetry().momentaryLufs;
    INFO("dryLufs=" << dryLufs << " matchedLufs=" << matchedLufs << " autoGainDb=" << eng.telemetry().autoGainDb);
    CHECK(std::abs(matchedLufs - dryLufs) < 0.5);

    // Output trim must not be fought by feedforward Auto-Gain.
    Engine engTrim;
    engTrim.prepare(sr, 256);
    p.set(ParamId::outputGain, -6.0f);
    auto trimL = srcL, trimR = srcR;
    processInBlocks(engTrim, p, trimL, trimR, 256);
    CHECK(std::abs(engTrim.telemetry().momentaryLufs - (matchedLufs - 6.0)) < 0.5);

    // Enabling Delta alongside Auto-Gain must never pin autoGainDb at +18 dB.
    Engine engDelta;
    engDelta.prepare(sr, 256);
    p.set(ParamId::outputGain, 0.0f);
    p.set(ParamId::delta, 1.0f);
    auto delL = srcL, delR = srcR;
    processInBlocks(engDelta, p, delL, delR, 256);
    CHECK(std::abs(engDelta.telemetry().autoGainDb - eng.telemetry().autoGainDb) < 0.5f);
}

TEST_CASE("Direct mode preserves 0-sample dry alignment across prepare() and mode switches", "[engine]") {
    constexpr double sr = 48000.0;
    Engine eng;
    eng.prepare(sr, 256);

    // Switch to Direct mode, then call prepare() again (simulating host SR/block-size change).
    Params direct = unityParams(LatencyMode::direct);
    std::vector<float> warmL(512, 0.0f), warmR(512, 0.0f);
    processInBlocks(eng, direct, warmL, warmR, 256);
    REQUIRE(eng.latencySamples() == 0);

    eng.prepare(sr, 512);
    REQUIRE(eng.latencySamples() == 0);

    // In Direct mode at mix = 0.0 (100% dry), an impulse at sample 10 must exit at sample 10.
    direct.set(ParamId::mix, 0.0f);
    std::vector<float> impL(1024, 0.0f), impR(1024, 0.0f);
    impL[10] = 0.75f;
    impR[10] = -0.50f;
    eng.process(direct, Transport{}, impL.data(), impR.data(), 1024);
    CHECK(impL[10] == Catch::Approx(0.75f).margin(1.0e-5f));
    CHECK(impR[10] == Catch::Approx(-0.50f).margin(1.0e-5f));
    CHECK(std::abs(impL[10 + static_cast<std::size_t>(law::precisionLatencySamples(sr))]) < 1.0e-6f);
}

TEST_CASE("Key Glide smooths MIDI Key source and silent horizon stops advancing horizonSeq", "[engine]") {
    constexpr double sr = 48000.0;
    Engine eng;
    eng.prepare(sr, 256);
    Params p = unityParams(LatencyMode::direct);
    p.set(ParamId::glide, 200.0f); // 200 ms glide

    eng.noteOn(60); // C4 -> Key = 0.0
    std::vector<float> bufL(256, 0.0f), bufR(256, 0.0f);
    eng.process(p, Transport{}, bufL.data(), bufR.data(), 256);
    CHECK(eng.telemetry().source[static_cast<std::size_t>(ModSource::key)] == Catch::Approx(0.0f).margin(1e-3f));

    eng.noteOn(84); // C6 -> target Key = +0.5
    eng.process(p, Transport{}, bufL.data(), bufR.data(), 256);
    const float midKey = eng.telemetry().source[static_cast<std::size_t>(ModSource::key)];
    CHECK(midKey > 0.001f);
    CHECK(midKey < 0.15f); // Gliding smoothly, not snapping immediately to 0.5!

    // Pure silence must stop advancing horizonSeq so idle UI stays at 0 FPS.
    const std::uint64_t seq0 = eng.telemetry().horizonSeq;
    for (int b = 0; b < 16; ++b)
        eng.process(p, Transport{}, bufL.data(), bufR.data(), 256);
    CHECK(eng.telemetry().horizonSeq == seq0);
}

TEST_CASE("Direct's Perceptual clipper blends with its dry without combing", "[engine][perceptual]") {
    Params p = unityParams(LatencyMode::direct);
    p.set(ParamId::clipOn, 1.0f);
    p.set(ParamId::clipMode, static_cast<float>(ClipMode::perceptual));
    const double peak = hba::dsp::dbToGain(-30.0);
    SECTION("at Clip Mix and at Mix") {
        const auto id = GENERATE(ParamId::clipMix, ParamId::mix);
        p.set(id, 0.5f);
        for (double hz : {60.0, 120.0, 180.0, 220.0, 300.0, 600.0, 1200.0, 2500.0, 4500.0, 9000.0}) {
            Engine eng;
            eng.prepare(48000.0, 240);
            eng.setRoutes({});
            const auto out = playSine(eng, hz, peak, 19200, p, p);
            INFO("hz=" << hz << " parameter=" << spec(id).key);
            CHECK(rmsDb(out, 9600) == Catch::Approx(-30.0 - 3.0103).margin(0.02));
        }
    }
    SECTION("so nothing near the threshold leaves Delta silent and the masking headroom full") {
        for (const bool delta : {false, true}) {
            Engine eng;
            eng.prepare(48000.0, 240);
            eng.setRoutes({});
            p.set(ParamId::delta, delta ? 1.0f : 0.0f);
            const auto out = playSine(eng, 600.0, peak, 19200, p, p);
            if (delta)
                CHECK(rmsDb(out, 9600) < -120.0);
            const auto& headroom = eng.telemetry().barkHeadroomDb;
            CHECK(*std::min_element(headroom.begin(), headroom.end()) > 30.0f);
        }
    }
    SECTION("and Clip Mix or Mix at 0 plays the input itself, which it leaves without a click") {
        const auto id = GENERATE(ParamId::clipMix, ParamId::mix);
        constexpr double kHz = 220.0;
        const double own = hba::dsp::kTwoPi * kHz / 48000.0 * peak;
        Params none = p;
        none.set(id, 0.0f);
        for (const bool leaving : {true, false}) {
            Engine eng;
            eng.prepare(48000.0, 240);
            eng.setRoutes({});
            p.set(id, 0.01f);
            const auto out = playSine(eng, kHz, peak, 19200, leaving ? none : p, leaving ? p : none);
            CHECK(largestStep(out, 4800) < 2.0 * own);
            const int from = leaving ? 0 : 16800;
            double off = 0.0;
            for (int i = from; i < from + 2400; ++i)
                off = std::max(off, std::abs(static_cast<double>(out[static_cast<std::size_t>(i)]) -
                                             peak * std::sin(hba::dsp::kTwoPi * kHz * i / 48000.0)));
            CHECK(off < 1.0e-6);
        }
    }
}

TEST_CASE("The 3-band OTT leaves and reaches rest without a click", "[engine]") {
    constexpr double kHz = 160.0, kPeak = 0.25;
    const double own = hba::dsp::kTwoPi * kHz / 48000.0 * kPeak;
    const auto mode = GENERATE(LatencyMode::direct, LatencyMode::precision);
    const auto [id, value] = GENERATE(std::pair{ParamId::ottDepth, 0.01f}, std::pair{ParamId::ottDepth, 0.5f},
                                      std::pair{ParamId::midGain, 0.5f}, std::pair{ParamId::ottTilt, 0.5f});
    const Params rest = unityParams(mode);
    Params moved = rest;
    moved.set(id, value);
    for (const bool leaving : {true, false}) {
        Engine eng;
        eng.prepare(48000.0, 240);
        eng.setRoutes({});
        const auto out = playSine(eng, kHz, kPeak, 96000, leaving ? rest : moved, leaving ? moved : rest);
        INFO("mode=" << static_cast<int>(mode) << " parameter=" << spec(id).key << " value=" << value
                     << " leaving=" << leaving);
        CHECK(largestStep(out, 24000) < 1.6 * own);
    }
}

TEST_CASE("Direct's 3-band OTT blends with its dry without combing", "[engine]") {
    // Depth up with ratios of 1:1, so the stage splits and changes nothing else.
    Params p = unityParams(LatencyMode::direct);
    p.set(ParamId::ottDepth, 0.5f);
    p.set(ParamId::ottDownRatio, 1.0f);
    p.set(ParamId::ottUpRatio, 1.0f);
    constexpr double kPeak = 0.25;
    SECTION("at Mix") {
        p.set(ParamId::mix, 0.5f);
        for (double hz : {60.0, 120.0, 160.0, 220.0, 600.0, 1200.0, 2600.0, 4500.0, 9000.0}) {
            Engine eng;
            eng.prepare(48000.0, 240);
            eng.setRoutes({});
            const auto out = playSine(eng, hz, kPeak, 19200, p, p);
            INFO("hz=" << hz);
            CHECK(rmsDb(out, 9600) == Catch::Approx(hba::dsp::gainToDb(kPeak) - 3.0103).margin(0.02));
        }
    }
    SECTION("nor while the crossovers move, when Delta stays silent too") {
        ModRoutes routes{};
        routes[0].source = routes[1].source = ModSource::mod1;
        routes[0].dest = *modDestFor(ParamId::lowXover);
        routes[1].dest = *modDestFor(ParamId::highXover);
        routes[0].amount = 0.5f;
        routes[1].amount = -0.5f;
        p.set(modParam(0, ModField::on), 1.0f);
        p.set(modParam(0, ModField::depth), 1.0f);
        const auto play = [&](float mix, bool delta) {
            Engine eng;
            eng.prepare(48000.0, 240);
            eng.setRoutes(routes);
            p.set(ParamId::mix, mix);
            p.set(ParamId::delta, delta ? 1.0f : 0.0f);
            const auto out = playSine(eng, 160.0, kPeak, 48000, p, p);
            CHECK(eng.telemetry().played[static_cast<std::size_t>(ParamId::lowXover)] != p[ParamId::lowXover]);
            return out;
        };
        const auto wet = play(1.0f, false);
        const auto half = play(0.5f, false);
        double off = 0.0;
        for (std::size_t i = 0; i < wet.size(); ++i)
            off = std::max(off, std::abs(static_cast<double>(half[i]) - static_cast<double>(wet[i])));
        CHECK(off < 1.0e-6);
        CHECK(rmsDb(play(1.0f, true), 0) < -120.0);
    }
    SECTION("and Mix or Depth at 0 plays the input itself, which it leaves without a click") {
        constexpr double kHz = 220.0;
        const double own = hba::dsp::kTwoPi * kHz / 48000.0 * kPeak;
        const auto id = GENERATE(ParamId::mix, ParamId::ottDepth);
        p.set(ParamId::mix, 0.5f);
        Params none = p;
        none.set(id, 0.0f);
        if (id == ParamId::mix)
            p.set(id, 0.01f);
        for (const bool leaving : {true, false}) {
            Engine eng;
            eng.prepare(48000.0, 240);
            eng.setRoutes({});
            const auto out = playSine(eng, kHz, kPeak, 19200, leaving ? none : p, leaving ? p : none);
            INFO("parameter=" << spec(id).key << " leaving=" << leaving);
            CHECK(largestStep(out, 4800) < 1.6 * own);
            const int from = leaving ? 0 : 16800;
            double off = 0.0;
            for (int i = from; i < from + 2400; ++i)
                off = std::max(off, std::abs(static_cast<double>(out[static_cast<std::size_t>(i)]) -
                                             kPeak * std::sin(hba::dsp::kTwoPi * kHz * i / 48000.0)));
            CHECK(off < 1.0e-6);
        }
    }
}

TEST_CASE("The clipper switches on, off and between its modes without a click", "[engine]") {
    struct Choice {
        const char* name;
        float on;
        ClipMode mode;
        OversampleChoice oversample;
    };
    constexpr std::array kChoices{Choice{"off", 0.0f, ClipMode::perceptual, OversampleChoice::x8},
                                  Choice{"Perceptual", 1.0f, ClipMode::perceptual, OversampleChoice::x8},
                                  Choice{"Hard", 1.0f, ClipMode::hard, OversampleChoice::x8},
                                  Choice{"Soft", 1.0f, ClipMode::soft, OversampleChoice::x8},
                                  Choice{"Warm", 1.0f, ClipMode::warm, OversampleChoice::x8},
                                  Choice{"Perceptual 4x", 1.0f, ClipMode::perceptual, OversampleChoice::x4},
                                  Choice{"Hard 1x", 1.0f, ClipMode::hard, OversampleChoice::x1}};
    // 52.5 Hz, so that one switch lands on the sine's peak.
    constexpr double kHz = 52.5, kPeak = 0.5;
    const auto mode = GENERATE(LatencyMode::direct, LatencyMode::precision);
    const float driveDb = GENERATE(0.0f, 9.0f);
    // What the driven sine itself steps, which clipping only lowers, and in Direct the turn of Perceptual's phase.
    const double own = hba::dsp::kTwoPi * kHz / 48000.0 * kPeak * hba::dsp::dbToGain(driveDb);
    const double allowed = (mode == LatencyMode::direct ? 1.6 : 1.2) * own;
    const auto params = [&](const Choice& c) {
        Params p = unityParams(mode);
        p.set(ParamId::clipDrive, driveDb);
        p.set(ParamId::clipOn, c.on);
        p.set(ParamId::clipMode, static_cast<float>(c.mode));
        p.set(ParamId::oversample, static_cast<float>(c.oversample));
        return p;
    };
    SECTION("one switch") {
        for (const Choice& from : kChoices)
            for (const Choice& to : kChoices) {
                Engine eng;
                eng.prepare(48000.0, 240);
                eng.setRoutes({});
                const auto out = playSine(eng, kHz, kPeak, 9600, params(from), params(to));
                INFO("mode=" << static_cast<int>(mode) << " drive=" << driveDb << " " << from.name << " to "
                             << to.name);
                CHECK(largestStep(out, 2400) < allowed);
            }
    }
    SECTION("one after another faster than each is heard, ending on the last") {
        constexpr int kSamples = 48000, kBlock = 48;
        const auto play = [&](bool switching) {
            Engine eng;
            eng.prepare(48000.0, kBlock);
            eng.setRoutes({});
            std::vector<float> l(kSamples);
            for (int i = 0; i < kSamples; ++i)
                l[static_cast<std::size_t>(i)] =
                    static_cast<float>(kPeak * std::sin(hba::dsp::kTwoPi * kHz * i / 48000.0));
            auto r = l;
            for (int pos = 0; pos < kSamples; pos += kBlock) {
                const auto at = static_cast<std::size_t>(pos / kBlock) % kChoices.size();
                const bool last = !switching || pos >= kSamples / 4;
                eng.process(params(last ? kChoices[2] : kChoices[at]), Transport{}, l.data() + pos, r.data() + pos,
                            kBlock);
            }
            return l;
        };
        const auto switched = play(true);
        const auto still = play(false);
        CHECK(largestStep(switched, 2400) < allowed);
        double off = 0.0;
        for (std::size_t i = kSamples / 2; i < switched.size(); ++i)
            off = std::max(off, std::abs(static_cast<double>(switched[i]) - static_cast<double>(still[i])));
        CHECK(off < 1.0e-6);
    }
}

TEST_CASE("The clipper's controls and Delta move without a click", "[engine]") {
    struct Move {
        ParamId id;
        float from, to;
    };
    constexpr std::array kMoves{Move{ParamId::clipThresh, -18.0f, 0.0f},  Move{ParamId::clipThresh, -6.0f, -3.0f},
                                Move{ParamId::clipDrive, 6.0f, 9.0f},     Move{ParamId::clipPostTilt, 0.0f, 1.0f},
                                Move{ParamId::clipPostTilt, -6.0f, 6.0f}, Move{ParamId::clipMix, 0.0f, 0.2f},
                                Move{ParamId::clipMix, 0.0f, 1.0f},       Move{ParamId::delta, 0.0f, 1.0f}};
    constexpr double kPeak = 0.25;
    const auto mode = GENERATE(LatencyMode::direct, LatencyMode::precision);
    const auto shape = GENERATE(ClipMode::perceptual, ClipMode::hard, ClipMode::soft, ClipMode::warm);
    for (const Move& move : kMoves)
        for (const bool back : {false, true})
            // Each has a crest where the control moves.
            for (double hz : {52.5, 112.5, 442.5}) {
                Params p = unityParams(mode);
                p.set(ParamId::clipOn, 1.0f);
                p.set(ParamId::clipMode, static_cast<float>(shape));
                p.set(ParamId::clipDrive, 9.0f);
                p.set(ParamId::clipThresh, -6.0f);
                Params q = p;
                p.set(move.id, back ? move.to : move.from);
                q.set(move.id, back ? move.from : move.to);
                Engine eng;
                eng.prepare(48000.0, 240);
                eng.setRoutes({});
                const auto out = playSine(eng, hz, kPeak, 9600, p, q);
                // The driven sine's own, and a travel of the whole scale over 8 ms.
                const double own = hba::dsp::kTwoPi * hz / 48000.0 * kPeak * hba::dsp::dbToGain(9.0);
                INFO(spec(move.id).key << " " << p[move.id] << " to " << q[move.id] << " at " << hz << " Hz, latency "
                                       << static_cast<int>(mode) << ", mode " << static_cast<int>(shape));
                CHECK(largestStep(out, 2400) < 1.6 * own + 1.0 / 384.0);
            }
}

TEST_CASE("The clipper's Knee moves without a click, however slowly", "[engine]") {
    const auto mode = GENERATE(LatencyMode::direct, LatencyMode::precision);
    const auto shape = GENERATE(ClipMode::perceptual, ClipMode::soft, ClipMode::warm);
    Params p = unityParams(mode);
    p.set(ParamId::clipOn, 1.0f);
    p.set(ParamId::clipMode, static_cast<float>(shape));
    p.set(ParamId::inputGain, 6.0f);
    p.set(ParamId::clipDrive, 4.0f);
    INFO("latency " << static_cast<int>(mode) << ", mode " << static_cast<int>(shape));
    SECTION("stepped from end to end") {
        for (const bool back : {false, true}) {
            Params q = p;
            p.set(ParamId::clipKnee, back ? 1.0f : 0.0f);
            q.set(ParamId::clipKnee, back ? 0.0f : 1.0f);
            CHECK(peakAboveDb(playMove(p, q, 0.0), 48000.0, 4800) < -55.0);
        }
    }
    SECTION("played by a source, which slows to a stop wherever it turns") {
        const auto source = GENERATE(ModSource::env, ModSource::mod1);
        ModRoutes routes{};
        routes[0] = makeRoute(source, ParamId::clipKnee, 0.6f);
        INFO("source " << static_cast<int>(source));
        CHECK(peakAboveDb(playMove(p, p, 1.2, routes), 48000.0, 4800) < -55.0);
    }
}

TEST_CASE("Precision's crossovers move without a click, and the sound settles where it would have been",
          "[engine][ott]") {
    struct Move {
        ParamId id;
        float from, to;
        double hz; // beside the corner, where the bands' gains part the most
    };
    constexpr std::array kMoves{Move{ParamId::lowXover, 100.0f, 400.0f, 210.0},
                                Move{ParamId::lowXover, 160.0f, 170.0f, 165.0},
                                Move{ParamId::highXover, 1200.0f, 4000.0f, 2100.0}};
    constexpr int kSamples = 57600, kMoveAt = 19200;
    for (const Move& move : kMoves)
        for (const bool back : {false, true})
            for (const double seconds : {0.0, 0.4}) {
                Params before = unityParams(LatencyMode::precision);
                before.set(ParamId::lowGain, 6.0f);
                before.set(ParamId::midGain, -6.0f);
                before.set(ParamId::highGain, 6.0f);
                Params after = before;
                before.set(move.id, back ? move.to : move.from);
                after.set(move.id, back ? move.from : move.to);
                const auto play = [&](bool moves) {
                    Engine eng;
                    eng.prepare(48000.0, 64);
                    eng.setRoutes({});
                    std::vector<float> l(kSamples);
                    for (int i = 0; i < kSamples; ++i)
                        l[static_cast<std::size_t>(i)] =
                            static_cast<float>(0.25 * std::sin(hba::dsp::kTwoPi * move.hz * i / 48000.0));
                    auto r = l;
                    for (int pos = 0; pos < kSamples; pos += 64) {
                        const double at = std::max(pos - kMoveAt, 0) / 48000.0;
                        const auto u = static_cast<float>(at <= 0.0 ? 0.0 : std::min(1.0, at / (seconds + 1.0e-9)));
                        Params p = after;
                        if (moves)
                            p.set(move.id, before[move.id] + u * (after[move.id] - before[move.id]));
                        eng.process(p, Transport{}, l.data() + pos, r.data() + pos, std::min(64, kSamples - pos));
                    }
                    return l;
                };
                const auto moved = play(true);
                const auto still = play(false);
                INFO(spec(move.id).key << " " << before[move.id] << " to " << after[move.id] << " over " << seconds
                                       << " s");
                CHECK(peakAboveDb(moved, 48000.0, 9600) < -65.0);
                double off = 0.0;
                for (std::size_t i = 48000; i < moved.size(); ++i)
                    off = std::max(off, std::abs(static_cast<double>(moved[i]) - static_cast<double>(still[i])));
                CHECK(off < 1.0e-6);
            }
}

TEST_CASE("The follower falls 90% in its Release however loud the input", "[engine]") {
    constexpr int kBlock = 32, kLoud = 48000;
    for (const float sensitivity : {6.0f, 24.0f}) {
        CAPTURE(sensitivity);
        Params p = unityParams(LatencyMode::direct);
        p.set(ParamId::envSens, sensitivity);
        p.set(ParamId::envRelease, 260.0f);
        Engine eng;
        eng.prepare(48000.0, kBlock);
        eng.setRoutes({});
        std::array<float, kBlock> l{}, r{};
        const auto play = [&](float level) {
            l.fill(level);
            r.fill(level);
            eng.process(p, Transport{}, l.data(), r.data(), kBlock);
            return eng.telemetry().envLevel;
        };
        for (int at = 0; at < kLoud; at += kBlock)
            play(1.0f);
        CHECK(eng.telemetry().envLevel > 0.999f);
        int samples = 0;
        while (eng.telemetry().envLevel > 0.1f) {
            REQUIRE(samples < 48000);
            play(0.0f);
            samples += kBlock;
        }
        CHECK(std::abs(samples / 48.0 - 260.0) < 3.0);
    }
}

TEST_CASE("The Disperser comes in and changes its order without a click", "[engine]") {
    const auto mode = GENERATE(LatencyMode::direct, LatencyMode::precision);
    Params off = unityParams(mode);
    off.set(ParamId::chirpOn, 1.0f);
    Params on = off;
    double seconds = 0.0;
    SECTION("Dispersion stepped from 0") { on.set(ParamId::dispersion, 1.0f); }
    SECTION("Dispersion drawn from 0") {
        on.set(ParamId::dispersion, 1.0f);
        seconds = 0.2;
    }
    SECTION("switched on") {
        off.set(ParamId::chirpOn, 0.0f);
        off.set(ParamId::dispersion, 0.4f);
        on.set(ParamId::dispersion, 0.4f);
    }
    SECTION("from the fewest sections to the most") {
        off.set(ParamId::dispersion, 0.4f);
        off.set(ParamId::chirpOrder, 0.0f);
        on = off;
        on.set(ParamId::chirpOrder, spec(ParamId::chirpOrder).max);
    }
    INFO("latency " << static_cast<int>(mode));
    CHECK(peakAboveDb(playMove(off, on, seconds), 48000.0, 4800) < -52.0);
}

TEST_CASE("Key is the last note still held, and the envelopes hold until every note is let go", "[engine]") {
    Engine eng;
    eng.prepare(48000.0, 240);
    eng.setRoutes({});
    Params p = unityParams(LatencyMode::direct);
    p.set(modParam(0, ModField::on), 1.0f);
    p.set(modParam(0, ModField::mode), static_cast<float>(ModMode::oneShot));
    p.set(modParam(0, ModField::shape), 8.0f); // ADSR
    p.set(modParam(0, ModField::sustain), 0.4f);
    double ppq = 0.0;
    struct Read {
        double key, envelope;
    };
    const auto play = [&] {
        Transport tr{};
        tr.bpm = 120.0;
        std::vector<float> l(240, 0.0f), r(240, 0.0f);
        for (int block = 0; block < 400; ++block) {
            tr.ppq = ppq;
            eng.process(p, tr, l.data(), r.data(), 240);
            ppq += 240.0 / 24000.0;
        }
        const auto& source = eng.telemetry().source;
        return Read{48.0 * static_cast<double>(source[static_cast<std::size_t>(ModSource::key)]),
                    static_cast<double>(source[static_cast<std::size_t>(ModSource::mod1)])};
    };
    eng.noteOn(60);
    const double sustain = play().envelope;
    REQUIRE(sustain > 0.1);
    SECTION("keys") {
        eng.noteOn(84);
        REQUIRE(play().key == Catch::Approx(24.0));
        eng.noteOff(84);
        const auto back = play();
        CHECK(back.key == Catch::Approx(0.0).margin(1.0e-4));
        CHECK(back.envelope == Catch::Approx(sustain).margin(1.0e-4));
        eng.noteOn(72);
        eng.noteOff(60);
        const auto newest = play();
        CHECK(newest.key == Catch::Approx(12.0));
        CHECK(newest.envelope == Catch::Approx(sustain).margin(1.0e-4));
        eng.noteOff(72);
        const auto none = play();
        CHECK(none.key == Catch::Approx(12.0));
        CHECK(none.envelope == Catch::Approx(0.0).margin(1.0e-3));
    }
    SECTION("one pitch held on two channels") {
        eng.noteOn(60, 2);
        eng.noteOff(60, 2);
        CHECK(play().envelope == Catch::Approx(sustain).margin(1.0e-4));
        eng.noteOff(60);
        CHECK(play().envelope == Catch::Approx(0.0).margin(1.0e-3));
    }
    SECTION("a reset, and all notes off, forget what was held") {
        const bool all = GENERATE(true, false);
        if (all)
            eng.allNotesOff();
        else
            eng.reset();
        eng.noteOn(72);
        play();
        eng.noteOff(72);
        const auto none = play();
        CHECK(none.key == Catch::Approx(12.0));
        CHECK(none.envelope == Catch::Approx(0.0).margin(1.0e-3));
    }
}

TEST_CASE("Glide takes as long in small blocks as in large ones", "[engine]") {
    Params p = unityParams(LatencyMode::direct);
    p.set(ParamId::glide, 200.0f);
    constexpr int kSamples = 9600;
    const auto keyAfter = [&](int block) {
        Engine eng;
        eng.prepare(48000.0, 480);
        eng.setRoutes({});
        std::vector<float> l(kSamples, 0.0f), r(kSamples, 0.0f);
        eng.noteOn(60);
        eng.process(p, Transport{}, l.data(), r.data(), 480);
        eng.noteOn(84);
        processInBlocks(eng, p, l, r, block);
        return static_cast<double>(eng.telemetry().source[static_cast<std::size_t>(ModSource::key)]);
    };
    const double whole = keyAfter(480);
    REQUIRE(whole == Catch::Approx(0.5 * (1.0 - std::exp(-1.0))).margin(0.002));
    for (const int block : {64, 16, 7, 4, 1}) {
        INFO("block=" << block);
        CHECK(keyAfter(block) == Catch::Approx(whole).margin(0.0005));
    }
}

TEST_CASE("The Chirp readout is how far the highest peak really fell, and never more", "[engine][meter]") {
    const double sr = GENERATE(44100.0, 96000.0);
    const int block = GENERATE(64, 800);
    Engine eng;
    eng.prepare(sr, 800);
    eng.setRoutes({});
    const auto at = [&](double seconds) { return static_cast<std::size_t>(seconds * sr); };
    const auto readAt = [&](const ChirpTake& take, double seconds) {
        return static_cast<double>(take.read[at(seconds) / static_cast<std::size_t>(block)]);
    };
    INFO("rate=" << sr << " block=" << block);

    SECTION("a dry click, whose peak falls") {
        std::vector<float> click(at(1.8), 0.0f);
        click[at(0.1)] = 0.8f;
        const auto take = playChirp(eng, chirpAlone(0.72f, 4000.0f, 0.72f, 90.0f, 2), click, click, block);
        REQUIRE(take.fellDb > 6.0);
        CHECK(*std::max_element(take.read.begin(), take.read.end()) < take.fellDb + 0.01);
        CHECK(readAt(take, 0.5) == Catch::Approx(take.fellDb).margin(0.01));
        CHECK(readAt(take, 1.7) == Catch::Approx(take.fellDb).margin(0.01));
    }
    SECTION("a dispersed click, which the chirp gathers up again") {
        const Params p = chirpAlone(0.72f, 4000.0f, 0.72f, 90.0f, 2);
        std::vector<float> click(at(1.0), 0.0f);
        click[at(0.5)] = 0.8f;
        auto spread = playChirp(eng, p, click, click, block).played;
        std::reverse(spread.begin(), spread.end());
        eng.reset();
        const auto take = playChirp(eng, p, spread, spread, block);
        REQUIRE(take.fellDb < -6.0);
        CHECK(*std::max_element(take.read.begin(), take.read.end()) <= 0.0f);
        CHECK(static_cast<double>(take.read.back()) == Catch::Approx(take.fellDb).margin(0.01));
    }
    SECTION("a drum loop whose peak rises") {
        const auto drums = tools::makeTestSignal("drums", 1.8, sr, 172.0); // within one horizon
        const auto take = playChirp(eng, chirpAlone(0.72f, 4000.0f, 0.72f, 90.0f, 1), drums.left, drums.right, block);
        REQUIRE(take.fellDb < -1.0);
        CHECK(*std::max_element(take.read.begin(), take.read.end()) <= 0.0f);
        CHECK(static_cast<double>(take.read.back()) == Catch::Approx(take.fellDb).margin(0.01));
    }
    SECTION("a low burst the chirp holds back for longer than any other sound") {
        std::vector<float> burst(at(1.2), 0.0f);
        for (std::size_t i = 0; i < at(0.3); ++i) {
            const double t = static_cast<double>(i) / sr;
            burst[at(0.1) + i] =
                static_cast<float>(0.8 * std::sin(hba::dsp::kPi * t / 0.3) * std::sin(hba::dsp::kTwoPi * 88.0 * t));
        }
        const auto take = playChirp(eng, chirpAlone(1.0f, 80.0f, 0.0f, 20.0f, 3), burst, burst, block);
        CHECK(*std::max_element(take.read.begin(), take.read.end()) < std::max(take.fellDb, 0.0) + 0.05);
        CHECK(readAt(take, 1.1) == Catch::Approx(take.fellDb).margin(0.05));
    }
    SECTION("a tail that outlasts the horizon, once the hit it began with has left") {
        struct Tail {
            float focus;
            double hz, fallDbPerSecond;
        };
        const auto tail = GENERATE(Tail{4000.0f, 1000.0, 8.7}, Tail{4000.0f, 220.0, 21.7}, Tail{650.0f, 110.0, 14.5});
        INFO("focus " << tail.focus << ", " << tail.hz << " Hz falling " << tail.fallDbPerSecond << " dB a second");
        std::vector<float> hit(at(3.6));
        for (std::size_t i = 0; i < hit.size(); ++i) {
            const double t = static_cast<double>(i) / sr;
            hit[i] = static_cast<float>(0.15 * hba::dsp::dbToGain(-tail.fallDbPerSecond * t) *
                                        std::sin(hba::dsp::kTwoPi * tail.hz * t));
        }
        hit[at(0.1)] += 0.8f;
        const auto take = playChirp(eng, chirpAlone(0.72f, tail.focus, 0.72f, 90.0f, 2), hit, hit, block);
        REQUIRE(readAt(take, 1.0) > 1.0);
        // A sine comes out as high as it went in; all the chirp adds is the few ms the tail fell meanwhile.
        for (double t = 2.25; t < 3.55; t += 0.05) {
            INFO("at " << t << " s");
            CHECK(readAt(take, t) < 0.05);
            CHECK(readAt(take, t) > -0.5);
        }
    }
    SECTION("the peaks on the horizon, whatever the chirp is set to since") {
        const Params p = chirpAlone(0.72f, 4000.0f, 0.72f, 90.0f, 2);
        std::vector<float> click(at(0.6), 0.0f);
        click[at(0.1)] = 0.8f;
        const double fellDb = playChirp(eng, p, click, click, block).fellDb;
        Params since = p;
        since.set(GENERATE(ParamId::dispersion, ParamId::chirpOn), 0.0f);
        const std::vector<float> silence(at(0.6), 0.0f);
        for (const float read : playChirp(eng, since, silence, silence, block).read)
            REQUIRE(static_cast<double>(read) == Catch::Approx(fellDb).margin(0.01));
    }
    SECTION("a click cut short, whose sound never leaves the chirp") {
        const Params p = chirpAlone(0.72f, 650.0f, 0.72f, 90.0f, 2);
        std::vector<float> click(static_cast<std::size_t>(block), 0.0f);
        click.back() = 0.8f;
        (void)playChirp(eng, p, click, click, block);
        eng.clearAudio();
        std::vector<float> tone(at(1.0));
        for (std::size_t i = 0; i < tone.size(); ++i)
            tone[i] = static_cast<float>(0.05 * std::sin(hba::dsp::kTwoPi * 30.0 * static_cast<double>(i) / sr));
        const auto take = playChirp(eng, p, tone, tone, block);
        CHECK(*std::max_element(take.read.begin(), take.read.end()) < 0.1f);
    }
}

TEST_CASE("The horizon scrolls on between short hits, and rests once it is empty", "[engine][meter]") {
    constexpr double sr = 48000.0;
    const int block = GENERATE(64, 256, 800);
    INFO("block=" << block);
    Engine eng;
    eng.prepare(sr, 800);
    eng.setRoutes({});
    const Params p = Params::defaults();

    // A 40 ms snap on each beat at 100 BPM, the last at 1.8 s.
    std::vector<float> l(static_cast<std::size_t>(6.0 * sr), 0.0f);
    for (int beat = 0; beat < 4; ++beat)
        for (int i = 0; i < 1920; ++i)
            l[static_cast<std::size_t>(beat * 28800 + i)] =
                static_cast<float>(0.8 * std::exp(-i / 240.0) * std::sin(hba::dsp::kTwoPi * 900.0 * i / sr));
    auto r = l;

    int rested = 0;
    std::uint32_t restedAt = 0;
    for (int pos = 0; pos < static_cast<int>(l.size()); pos += block) {
        eng.process(p, Transport{}, l.data() + pos, r.data() + pos, std::min(block, static_cast<int>(l.size()) - pos));
        const auto& t = eng.telemetry();
        const auto shown = [](const std::array<float, kHorizonHistory>& peaks) {
            return *std::max_element(peaks.begin(), peaks.end()) > 1.0e-5f;
        };
        const bool holdsSound = shown(t.horizonInPeak) || shown(t.horizonChirpPeak) || shown(t.horizonOutPeak);
        INFO("at " << pos / sr << " s, column " << t.horizonSeq);
        if (rested == 0 && pos > 0 && !t.active) {
            rested = pos;
            restedAt = t.horizonSeq;
        }
        if (rested == 0) {
            // A column every 16 ms: the history moves through the gaps as it does through the hits.
            REQUIRE(static_cast<int>(t.horizonSeq) == (pos + block) / 768);
        } else {
            REQUIRE_FALSE(t.active);
            REQUIRE_FALSE(holdsSound);
            REQUIRE(t.horizonSeq == restedAt);
        }
    }
    // The window is 2.05 s, and momentary loudness hears the last snap for 0.4 s more.
    CHECK(rested / sr > 1.8 + 2.0);
    CHECK(rested / sr < 1.8 + 2.7);
}
