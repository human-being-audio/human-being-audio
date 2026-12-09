// SPDX-License-Identifier: AGPL-3.0-or-later
// Mathematical & DSP proof tests for Continuum's three frontier engines + guardrails.
#include "cn/engine.h"
#include "cn/sculpt.h"

#include <hba/dsp/control.h>
#include <hba/dsp/limiter.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <memory>
#include <utility>
#include <vector>

using namespace cn;

namespace {

constexpr double kTwoPi = hba::dsp::kTwoPi;

// Returns peak frequency (Hz) and magnitude at specified probe frequencies from a steady-state tail.
struct SpectralReport {
    double peakHz = 0.0;
    double peakMag = 0.0;
    double magAt(double hz, const std::vector<std::complex<double>>& spec, double sr) const {
        const int n = static_cast<int>(spec.size());
        const int b = std::clamp(static_cast<int>(std::lround(hz * n / sr)), 1, n / 2 - 1);
        double best = 0.0;
        for (int k = std::max(1, b - 2); k <= std::min(n / 2 - 1, b + 2); ++k)
            best = std::max(best, std::abs(spec[static_cast<std::size_t>(k)]));
        return best;
    }
};

std::vector<std::complex<double>> dftWindow(const std::vector<float>& sig, int start, int len) {
    std::vector<std::complex<double>> buf(static_cast<std::size_t>(len), {0.0, 0.0});
    for (int i = 0; i < len; ++i) {
        const double w = 0.5 - 0.5 * std::cos(kTwoPi * static_cast<double>(i) / len);
        buf[static_cast<std::size_t>(i)] = {static_cast<double>(sig[static_cast<std::size_t>(start + i)]) * w, 0.0};
    }
    complexFft(buf, false);
    return buf;
}

} // namespace

TEST_CASE("The FFT is the transform's definition, also past the stages whose twiddles are tabled", "[engine][fft]") {
    constexpr int kSmall = 64;
    std::vector<std::complex<double>> x(kSmall);
    for (int i = 0; i < kSmall; ++i)
        x[static_cast<std::size_t>(i)] = {std::sin(0.37 * i) + 0.25 * std::cos(1.9 * i), 0.5 * std::sin(0.11 * i * i)};
    auto fast = x;
    complexFft(fast, false);
    double worst = 0.0;
    for (int k = 0; k < kSmall; ++k) {
        std::complex<double> sum{0.0, 0.0};
        for (int i = 0; i < kSmall; ++i)
            sum += x[static_cast<std::size_t>(i)] * std::polar(1.0, -kTwoPi * static_cast<double>(k * i) / kSmall);
        worst = std::max(worst, std::abs(fast[static_cast<std::size_t>(k)] - sum));
    }
    CHECK(worst < 1.0e-11);
    complexFft(fast, true);
    for (int i = 0; i < kSmall; ++i)
        worst = std::max(worst, std::abs(fast[static_cast<std::size_t>(i)] - x[static_cast<std::size_t>(i)]));
    CHECK(worst < 1.0e-11);

    // 131072 points: the two longest stages step their twiddles, the fifteen before them read the table. One turning
    // phasor is one bin, and the inverse gives it back.
    constexpr int kLarge = 131072;
    constexpr int kBin = 1001;
    std::vector<std::complex<double>> tone(kLarge);
    for (int i = 0; i < kLarge; ++i)
        tone[static_cast<std::size_t>(i)] =
            std::polar(1.0, kTwoPi * static_cast<double>((static_cast<long long>(kBin) * i) % kLarge) / kLarge);
    auto spec = tone;
    complexFft(spec, false);
    double leak = 0.0;
    for (int k = 0; k < kLarge; ++k)
        if (k != kBin)
            leak = std::max(leak, std::abs(spec[static_cast<std::size_t>(k)]));
    CHECK(std::abs(spec[kBin] - std::complex<double>{static_cast<double>(kLarge), 0.0}) < 1.0e-6);
    CHECK(leak < 1.0e-6);
    complexFft(spec, true);
    double roundTrip = 0.0;
    for (int i = 0; i < kLarge; ++i)
        roundTrip =
            std::max(roundTrip, std::abs(spec[static_cast<std::size_t>(i)] - tone[static_cast<std::size_t>(i)]));
    CHECK(roundTrip < 1.0e-10);
}

TEST_CASE("Engine A Optimal Transport physically glides 220 Hz sine toward 880 Hz midpoint 440 Hz", "[engine]") {
    constexpr double kSr = 48000.0;
    constexpr int kLen = 32768;
    std::vector<float> inL(kLen), inR(kLen), scL(kLen), scR(kLen);
    for (int i = 0; i < kLen; ++i) {
        const float a = static_cast<float>(0.5 * std::sin(kTwoPi * 220.0 * static_cast<double>(i) / kSr));
        const float b = static_cast<float>(0.5 * std::sin(kTwoPi * 880.0 * static_cast<double>(i) / kSr));
        inL[static_cast<std::size_t>(i)] = inR[static_cast<std::size_t>(i)] = a;
        scL[static_cast<std::size_t>(i)] = scR[static_cast<std::size_t>(i)] = b;
    }

    Engine eng;
    eng.prepare(kSr, 256, 2048);
    ModRoutes emptyRoutes{};
    eng.setRoutes(emptyRoutes);

    Params p = Params::defaults();
    p[ParamId::engineMode] = static_cast<float>(EngineMode::transport);
    p[ParamId::targetSource] = static_cast<float>(TargetSource::sidechain);
    p[ParamId::morph] = 0.50f;
    p[ParamId::transportShift] = 0.0f;
    p[ParamId::phaseCoherence] = 0.90f;
    p[ParamId::otSharpness] = 0.65f;
    p[ParamId::otFormant] = 0.0f;
    p[ParamId::feedback] = 0.0f;
    p[ParamId::transientBypass] = 0.0f;
    p[ParamId::subShield] = 0.0f;
    p[ParamId::filterHz] = 18000.0f;
    p[ParamId::filterRes] = 0.0f;
    p[ParamId::toneTilt] = 0.0f;
    p[ParamId::width] = 1.0f;
    p[ParamId::stereoDecor] = 0.0f;
    p[ParamId::mix] = 1.0f;
    p[ParamId::limit] = 0.0f;

    Transport tr{};
    for (int off = 0; off < kLen; off += 256) {
        const int n = std::min(256, kLen - off);
        eng.process(p, tr, inL.data() + off, inR.data() + off, n, scL.data() + off, scR.data() + off);
    }

    const auto spec = dftWindow(inL, kLen - 12288, 8192);
    int peakBin = 1;
    double peakMag = 0.0;
    for (int k = 1; k < 4096; ++k) {
        const double m = std::abs(spec[static_cast<std::size_t>(k)]);
        if (m > peakMag) {
            peakMag = m;
            peakBin = k;
        }
    }
    const double peakHz = static_cast<double>(peakBin) * kSr / 8192.0;
    SpectralReport rep{peakHz, peakMag};
    const double mag220 = rep.magAt(220.0, spec, kSr);
    const double mag880 = rep.magAt(880.0, spec, kSr);

    // Log-frequency geometric mean of 220 Hz and 880 Hz is EXACTLY 440 Hz!
    INFO("Measured peakHz=" << peakHz << " peakMag=" << peakMag << " mag220=" << mag220 << " mag880=" << mag880);
    CHECK(peakHz == Catch::Approx(440.0).margin(25.0));
    CHECK(peakMag > mag220 * 4.0); // > 12 dB above un-glided source A!
    CHECK(peakMag > mag880 * 4.0); // > 12 dB above un-glided target B!
}

TEST_CASE("Engine B Concatenative Corpus sweeps across 6x6 minimum-phase grid with zero energy dips", "[engine]") {
    constexpr double kSr = 48000.0;
    constexpr int kBlocks = 96;
    constexpr int kBlk = 256;
    Engine eng;
    eng.prepare(kSr, kBlk, 2048);
    ModRoutes emptyRoutes{};
    eng.setRoutes(emptyRoutes);

    Params p = Params::defaults();
    p[ParamId::engineMode] = static_cast<float>(EngineMode::corpus);
    p[ParamId::corpusWorld] = static_cast<float>(CorpusWorld::metals);
    p[ParamId::corpusFollow] = 0.0f;
    p[ParamId::morph] = 1.0f;
    p[ParamId::transientBypass] = 0.0f;
    p[ParamId::subShield] = 0.0f;
    p[ParamId::mix] = 1.0f;
    p[ParamId::limit] = 0.0f;

    std::vector<float> bufL(kBlk), bufR(kBlk);
    double phase = 0.0;
    double minRms = 1e9;
    double maxRms = 0.0;
    Transport tr{};

    for (int b = 0; b < kBlocks; ++b) {
        const float sweep = static_cast<float>(b) / static_cast<float>(kBlocks - 1);
        p[ParamId::corpusX] = sweep;
        p[ParamId::corpusY] = 0.5f + 0.45f * std::sin(static_cast<float>(kTwoPi) * sweep * 2.0f);
        for (int i = 0; i < kBlk; ++i) {
            phase += 110.0 / kSr;
            phase -= std::floor(phase);
            const float saw = static_cast<float>(0.35 * (2.0 * phase - 1.0));
            bufL[static_cast<std::size_t>(i)] = saw;
            bufR[static_cast<std::size_t>(i)] = saw;
        }
        eng.process(p, tr, bufL.data(), bufR.data(), kBlk);
        // After latency + convolution tail fill (b >= 28), verify continuous smooth output with zero dropouts or NaNs!
        if (b >= 28) {
            double sq = 0.0;
            for (int i = 0; i < kBlk; ++i) {
                REQUIRE(std::isfinite(bufL[static_cast<std::size_t>(i)]));
                REQUIRE(std::isfinite(bufR[static_cast<std::size_t>(i)]));
                sq += static_cast<double>(bufL[static_cast<std::size_t>(i)]) * bufL[static_cast<std::size_t>(i)];
            }
            const double rms = std::sqrt(sq / kBlk);
            minRms = std::min(minRms, rms);
            maxRms = std::max(maxRms, rms);
        }
    }
    INFO("Corpus sweep RMS min=" << minRms << " max=" << maxRms);
    CHECK(minRms > 0.04);
    CHECK(maxRms / std::max(minRms, 1e-6) < 4.5); // Tight smooth loudness across entire 2D map!
}

TEST_CASE("Engine C Giant-FFT Palindrome produces time-symmetric sculpture and preserves spectrum", "[engine]") {
    constexpr double kSr = 48000.0;
    constexpr int kLen = 32768;
    std::vector<float> inL(kLen, 0.0f), inR(kLen, 0.0f);
    // Asymmetric percussive transient decaying exponentially from sample 4000
    for (int i = 4000; i < 16000; ++i) {
        const double t = static_cast<double>(i - 4000) / kSr;
        const float v = static_cast<float>(std::exp(-t / 0.045) * std::sin(kTwoPi * 320.0 * t));
        inL[static_cast<std::size_t>(i)] = inR[static_cast<std::size_t>(i)] = v;
    }

    const auto sculpted =
        sculptStereoPhrase(inL.data(), inR.data(), kLen, kSr, 120.0, 1, SculptMode::palindrome, 1.0, 4.0, 0.0, 0.5);
    REQUIRE(sculpted.valid());

    // Measure symmetry around center kLen/2: |x[center - d]| vs |x[center + d]|
    const int center = kLen / 2;
    double dot = 0.0, powA = 0.0, powB = 0.0;
    for (int d = 1; d < kLen / 2 - 256; ++d) {
        const double a = std::abs(sculpted.left[static_cast<std::size_t>(center - d)]);
        const double b = std::abs(sculpted.left[static_cast<std::size_t>(center + d)]);
        dot += a * b;
        powA += a * a;
        powB += b * b;
    }
    const double symCorr = dot / std::sqrt(std::max(1.0e-12, powA * powB));
    INFO("Palindrome envelope symmetry correlation=" << symCorr);
    CHECK(symCorr > 0.92);
}

TEST_CASE("Engine C Giant-FFT Group Delay shifts high band coherently relative to low band", "[engine]") {
    constexpr double kSr = 48000.0;
    constexpr int kLen = 65536;
    std::vector<float> inL(kLen, 0.0f), inR(kLen, 0.0f);
    const int burstCenter = kLen / 2;
    const int burstHalf = 1024;
    // Two simultaneous narrowband tone bursts at identical onset time: 180 Hz + 3200 Hz
    for (int i = burstCenter - burstHalf; i < burstCenter + burstHalf; ++i) {
        const double u = static_cast<double>(i - (burstCenter - burstHalf)) / static_cast<double>(2 * burstHalf);
        const double win = 0.5 - 0.5 * std::cos(kTwoPi * u);
        const double t = static_cast<double>(i) / kSr;
        const float v =
            static_cast<float>(win * (0.5 * std::sin(kTwoPi * 180.0 * t) + 0.5 * std::sin(kTwoPi * 3200.0 * t)));
        inL[static_cast<std::size_t>(i)] = inR[static_cast<std::size_t>(i)] = v;
    }

    auto measureBandTimeMs = [&](const std::vector<float>& sig, double targetHz) {
        // Goertzel-like short-window energy centroid for targetHz
        double num = 0.0, den = 0.0;
        constexpr int kStep = 128;
        constexpr int kW = 512;
        for (int s = 0; s + kW <= kLen; s += kStep) {
            double re = 0.0, im = 0.0;
            for (int n = 0; n < kW; ++n) {
                const double w = 0.5 - 0.5 * std::cos(kTwoPi * static_cast<double>(n) / kW);
                const double ang = kTwoPi * targetHz * static_cast<double>(n) / kSr;
                const double x = static_cast<double>(sig[static_cast<std::size_t>(s + n)]) * w;
                re += x * std::cos(ang);
                im -= x * std::sin(ang);
            }
            const double p = re * re + im * im;
            const double tMs = (static_cast<double>(s + kW / 2) / kSr) * 1000.0;
            num += p * tMs;
            den += p;
        }
        return den > 1e-12 ? num / den : 0.0;
    };

    const auto posWarp =
        sculptStereoPhrase(inL.data(), inR.data(), kLen, kSr, 120.0, 1, SculptMode::groupDelay, 0.85, 4.0, 1.0, 0.0);
    const auto negWarp =
        sculptStereoPhrase(inL.data(), inR.data(), kLen, kSr, 120.0, 1, SculptMode::groupDelay, -0.85, 4.0, 1.0, 0.0);

    const double posDelta = measureBandTimeMs(posWarp.left, 3200.0) - measureBandTimeMs(posWarp.left, 180.0);
    const double negDelta = measureBandTimeMs(negWarp.left, 3200.0) - measureBandTimeMs(negWarp.left, 180.0);
    INFO("Group-delay high-vs-low shift posDeltaMs=" << posDelta << " negDeltaMs=" << negDelta);
    CHECK(posDelta > 80.0);
    CHECK(negDelta < -80.0);
}

TEST_CASE("Engine C Giant-FFT Spectral Echo spawns symmetric pre- and post-echoes", "[engine]") {
    constexpr double kSr = 48000.0;
    constexpr int kLen = 65536;
    std::vector<float> inL(kLen, 0.0f), inR(kLen, 0.0f);
    // Clean transient pulse at center kLen/2
    for (int i = -64; i <= 64; ++i) {
        const double w = 0.5 + 0.5 * std::cos(hba::dsp::kPi * static_cast<double>(i) / 64.0);
        inL[static_cast<std::size_t>(kLen / 2 + i)] = static_cast<float>(w);
        inR[static_cast<std::size_t>(kLen / 2 + i)] = static_cast<float>(w);
    }

    const auto echoed =
        sculptStereoPhrase(inL.data(), inR.data(), kLen, kSr, 120.0, 1, SculptMode::spectralEcho, 0.85, 4.0, 0.0, 0.5);
    REQUIRE(echoed.valid());

    auto windowPeak = [&](int center) {
        float pk = 0.0f;
        for (int i = std::max(0, center - 512); i < std::min(kLen, center + 512); ++i)
            pk = std::max(pk, std::abs(echoed.left[static_cast<std::size_t>(i)]));
        return pk;
    };
    const int echoOffset = kLen / 4; // echoRate = 4 -> echoes at +/- kLen/4!
    const float preEcho = windowPeak(kLen / 2 - echoOffset);
    const float postEcho = windowPeak(kLen / 2 + echoOffset);
    const float quietBetween = windowPeak(kLen / 2 - echoOffset / 2);
    INFO("SpectralEcho pre=" << preEcho << " post=" << postEcho << " between=" << quietBetween);
    CHECK(preEcho > 0.15f);
    CHECK(postEcho > 0.15f);
    CHECK(preEcho > quietBetween * 4.0f);
    CHECK(postEcho > quietBetween * 4.0f);
}

TEST_CASE("Producer guardrails: LR4 Mono Sub Shield locks sub mono and exact impulse latency matches reported latency",
          "[engine]") {
    constexpr double kSr = 48000.0;
    Engine eng;
    eng.prepare(kSr, 256, 1024);
    ModRoutes emptyRoutes{};
    eng.setRoutes(emptyRoutes);

    // 1. Exact bit-transparent impulse latency across all 4 modes at mix = 0, subShield = Off (raw dry alignment)
    for (int m = 0; m < 4; ++m) {
        eng.reset();
        Params p = Params::defaults();
        p[ParamId::engineMode] = static_cast<float>(m);
        p[ParamId::mix] = 0.0f;
        p[ParamId::subShield] = 0.0f;
        p[ParamId::limit] = 0.0f;
        p[ParamId::outputGain] = 0.0f;

        const int len = 4096;
        std::vector<float> l(len, 0.0f), r(len, 0.0f);
        l[0] = r[0] = 0.5f;
        Transport tr{};
        eng.process(p, tr, l.data(), r.data(), len);
        int peakIdx = 0;
        float peakVal = 0.0f;
        for (int i = 0; i < len; ++i) {
            if (std::abs(l[static_cast<std::size_t>(i)]) > peakVal) {
                peakVal = std::abs(l[static_cast<std::size_t>(i)]);
                peakIdx = i;
            }
        }
        CHECK(peakIdx == eng.latencySamples());
        CHECK(peakVal == Catch::Approx(0.5f).margin(1e-6f));
    }

    // 2. LR4 Mono Sub Shield: hard-panned 55 Hz sub becomes strictly mono (corr > 0.999)
    eng.reset();
    Params p = Params::defaults();
    p[ParamId::engineMode] = static_cast<float>(EngineMode::transport);
    p[ParamId::subShield] = 1.0f;
    p[ParamId::subSplit] = 120.0f;
    p[ParamId::width] = 2.0f;
    p[ParamId::mix] = 1.0f;
    p[ParamId::limit] = 0.0f;

    const int len = 16384;
    std::vector<float> l(len), r(len);
    for (int i = 0; i < len; ++i) {
        l[static_cast<std::size_t>(i)] =
            static_cast<float>(0.5 * std::sin(kTwoPi * 55.0 * static_cast<double>(i) / kSr));
        r[static_cast<std::size_t>(i)] = 0.0f; // Hard-panned Left only!
    }
    Transport tr{};
    eng.process(p, tr, l.data(), r.data(), len);
    double dot = 0.0, pL = 0.0, pR = 0.0;
    for (int i = 8192; i < len; ++i) {
        const double a = l[static_cast<std::size_t>(i)];
        const double b = r[static_cast<std::size_t>(i)];
        dot += a * b;
        pL += a * a;
        pR += b * b;
    }
    const double corr = dot / std::sqrt(std::max(1.0e-12, pL * pR));
    CHECK(corr > 0.999);
}

TEST_CASE("An engine prepared again plays the built-in corpus of its new FFT size and rate", "[engine]") {
    constexpr int kBlk = 256;
    constexpr int kBlocks = 48;
    Params p = Params::defaults();
    p[ParamId::engineMode] = static_cast<float>(EngineMode::corpus);
    p[ParamId::corpusWorld] = static_cast<float>(CorpusWorld::glass);
    p[ParamId::corpusFollow] = 0.0f;
    p[ParamId::morph] = 1.0f;
    p[ParamId::mix] = 1.0f;

    const auto render = [&](Engine& eng, double sr) {
        ModRoutes emptyRoutes{};
        eng.setRoutes(emptyRoutes);
        std::vector<float> out;
        std::vector<float> bufL(kBlk), bufR(kBlk);
        Transport tr{};
        double phase = 0.0;
        for (int b = 0; b < kBlocks; ++b) {
            for (int i = 0; i < kBlk; ++i) {
                phase += 110.0 / sr;
                phase -= std::floor(phase);
                bufL[static_cast<std::size_t>(i)] = bufR[static_cast<std::size_t>(i)] =
                    static_cast<float>(0.35 * (2.0 * phase - 1.0));
            }
            eng.process(p, tr, bufL.data(), bufR.data(), kBlk);
            out.insert(out.end(), bufL.begin(), bufL.end());
            out.insert(out.end(), bufR.begin(), bufR.end());
        }
        return out;
    };

    for (const auto& [sr, fft] : {std::pair{44100.0, 2048}, std::pair{48000.0, 1024}}) {
        Engine fresh;
        fresh.prepare(sr, kBlk, fft);
        const auto expected = render(fresh, sr);
        REQUIRE(std::any_of(expected.begin(), expected.end(), [](float v) { return std::abs(v) > 1.0e-3f; }));

        // A corpus kept from another rate or FFT size would play at the wrong pitch or length.
        Engine eng;
        eng.prepare(48000.0, kBlk, 2048);
        eng.prepare(sr, kBlk, fft);
        CHECK(render(eng, sr) == expected);
        eng.prepare(sr, 512, fft);
        CHECK(render(eng, sr) == expected);
        // Back from the other Quality at the same rate, where the engine kept the set it had.
        eng.prepare(sr, kBlk, fft == 1024 ? 2048 : 1024);
        eng.prepare(sr, kBlk, fft);
        CHECK(render(eng, sr) == expected);
    }
}

TEST_CASE("Block-size invariance and User WAV corpus build", "[engine]") {
    constexpr double kSr = 48000.0;
    std::vector<float> stemL, stemR;
    Engine::renderAuditionStem(AuditionLoop::drumBreak, kSr, 172.0, 8192, stemL, stemR);

    auto userBank = buildUserCorpusFromPcm(stemL.data(), stemR.data(), static_cast<int>(stemL.size()), kSr, 1024, kSr,
                                           "Break Corpus");
    REQUIRE(userBank.valid());
    CHECK(userBank.isUserCorpus);

    // Compare 64-sample vs 512-sample block rendering (should stay bit-close!)
    Engine e64, e512;
    e64.prepare(kSr, 64, 1024);
    e512.prepare(kSr, 512, 1024);
    ModRoutes r{};
    e64.setRoutes(r);
    e512.setRoutes(r);

    Params p = Params::defaults();
    p[ParamId::engineMode] = static_cast<float>(EngineMode::corpus);
    p[ParamId::corpusFollow] = 0.0f;
    p[ParamId::mix] = 1.0f;

    std::vector<float> l64 = stemL, r64 = stemR, l512 = stemL, r512 = stemR;
    Transport tr{};
    for (int off = 0; off < 8192; off += 64)
        e64.process(p, tr, l64.data() + off, r64.data() + off, 64);
    for (int off = 0; off < 8192; off += 512)
        e512.process(p, tr, l512.data() + off, r512.data() + off, 512);

    float maxDiff = 0.0f;
    for (std::size_t i = 0; i < l64.size(); ++i)
        maxDiff = std::max(maxDiff, std::abs(l64[i] - l512[i]));
    CHECK(maxDiff < 1.0e-4f);
}

TEST_CASE("Extreme non-finite and huge finite inputs never hang or poison audio output", "[engine]") {
    constexpr double kSr = 48000.0;
    Engine eng;
    eng.prepare(kSr, 128, 1024);

    for (int mode = 0; mode < 4; ++mode) {
        eng.reset();
        Params p = Params::defaults();
        p[ParamId::engineMode] = static_cast<float>(mode);
        p[ParamId::otSharpness] = 1.0f;
        p[ParamId::morph] = 0.65f;
        p[ParamId::mix] = 1.0f;

        std::vector<float> l(2048, 0.0f), r(2048, 0.0f);
        l[10] = 1.0e20f;
        r[10] = -1.0e20f;
        l[25] = std::numeric_limits<float>::quiet_NaN();
        r[25] = std::numeric_limits<float>::infinity();
        l[40] = -std::numeric_limits<float>::infinity();
        r[40] = 1.0e30f;

        Transport tr{};
        for (int off = 0; off < 2048; off += 128)
            eng.process(p, tr, l.data() + off, r.data() + off, 128);

        for (std::size_t i = 0; i < l.size(); ++i) {
            REQUIRE(std::isfinite(l[i]));
            REQUIRE(std::isfinite(r[i]));
        }
    }
}

TEST_CASE("Retrig modulator mode resets phase cleanly on noteOn", "[engine]") {
    constexpr double kSr = 48000.0;
    Engine eng;
    eng.prepare(kSr, 128, 1024);
    Params p = Params::defaults();
    p[ParamId::mod1On] = 1.0f;
    p[ParamId::mod1Mode] = static_cast<float>(ModMode::retrig);
    p[ParamId::mod1Shape] = static_cast<float>(ModShape::rampUp);
    p[ParamId::mod1Rate] = 6.0f; // 1/2 note (2 beats)

    std::vector<float> l(128, 0.0f), r(128, 0.0f);
    Transport tr{120.0, 0.0, true};
    eng.noteOn(60, 1.0f);
    for (int b = 0; b < 60; ++b) {
        tr.ppq = static_cast<double>(b * 128) / (kSr * 0.5);
        eng.process(p, tr, l.data(), r.data(), 128);
    }
    const float advancedPhase = eng.telemetry().modPhases[0];
    CHECK(advancedPhase > 0.10f);

    // Triggering a fresh note resets note-relative Retrig clock back to 0!
    eng.noteOn(64, 1.0f);
    eng.process(p, tr, l.data(), r.data(), 128);
    CHECK(eng.telemetry().modPhases[0] < 0.02f);
}

TEST_CASE("Parallel Mix with LR4 Mono Sub Shield On has zero crossover phase-cancellation notch",
          "[engine][precision]") {
    constexpr double kSr = 48000.0;
    constexpr int kLen = 16384;
    Engine eng;
    eng.prepare(kSr, 256, 1024);
    ModRoutes emptyRoutes{};
    eng.setRoutes(emptyRoutes);

    constexpr std::array<double, 4> kProbeHz{45.0, 95.0, 220.0, 1000.0};
    for (int mode = 0; mode < 4; ++mode) {
        for (double hz : kProbeHz) {
            eng.reset();
            Params p = Params::defaults();
            p[ParamId::engineMode] = static_cast<float>(mode);
            p[ParamId::subShield] = 1.0f;
            p[ParamId::subSplit] = 95.0f;
            p[ParamId::mix] = 0.50f;
            p[ParamId::morph] = 0.0f;
            p[ParamId::transportShift] = 0.0f;
            p[ParamId::feedback] = 0.0f;
            p[ParamId::stereoDecor] = 0.0f;
            p[ParamId::transientBypass] = 0.0f;
            p[ParamId::filterMode] = static_cast<float>(FilterMode::lowpass);
            p[ParamId::filterHz] = 18000.0f;
            p[ParamId::filterRes] = 0.0f;
            p[ParamId::toneTilt] = 0.0f;
            p[ParamId::width] = 1.0f;
            p[ParamId::outputGain] = 0.0f;
            p[ParamId::limit] = 0.0f;

            std::vector<float> l(kLen), r(kLen);
            for (int i = 0; i < kLen; ++i) {
                const float s = static_cast<float>(0.5 * std::sin(kTwoPi * hz * static_cast<double>(i) / kSr));
                l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] = s;
            }
            Transport tr{};
            for (int off = 0; off < kLen; off += 256)
                eng.process(p, tr, l.data() + off, r.data() + off, 256);

            double outPow = 0.0;
            constexpr int kStart = 8192;
            for (int i = kStart; i < kLen; ++i)
                outPow += static_cast<double>(l[static_cast<std::size_t>(i)]) * l[static_cast<std::size_t>(i)];
            const double outRms = std::sqrt(outPow / static_cast<double>(kLen - kStart));
            const double inRms = 0.5 / std::sqrt(2.0);
            const double errDb = 20.0 * std::log10(std::max(outRms / inRms, 1.0e-9));
            INFO("mode=" << mode << " hz=" << hz << " errDb=" << errDb);
            CHECK(errDb == Catch::Approx(0.0).margin(0.10));
        }
    }
}

TEST_CASE("True null at Mix 0% across sample rates and transparent Morph 0% stereo preservation",
          "[engine][precision]") {
    constexpr std::array<double, 4> kRates{44100.0, 48000.0, 96000.0, 192000.0};
    for (double sr : kRates) {
        Engine eng;
        eng.prepare(sr, 256, 1024);
        ModRoutes emptyRoutes{};
        eng.setRoutes(emptyRoutes);

        Params p = Params::defaults();
        p[ParamId::engineMode] = static_cast<float>(EngineMode::transport);
        p[ParamId::mix] = 0.0f;
        p[ParamId::subShield] = 0.0f;
        p[ParamId::limit] = 0.0f;
        p[ParamId::outputGain] = 0.0f;

        const int lat = eng.latencySamples();
        const int len = lat + 2048;
        std::vector<float> origL(static_cast<std::size_t>(len)), origR(static_cast<std::size_t>(len));
        for (int i = 0; i < len; ++i) {
            origL[static_cast<std::size_t>(i)] =
                static_cast<float>(0.45 * std::sin(kTwoPi * 330.0 * static_cast<double>(i) / sr));
            origR[static_cast<std::size_t>(i)] =
                static_cast<float>(0.35 * std::cos(kTwoPi * 740.0 * static_cast<double>(i) / sr));
        }
        std::vector<float> outL = origL, outR = origR;
        Transport tr{};
        for (int off = 0; off < len; off += 256) {
            const int n = std::min(256, len - off);
            eng.process(p, tr, outL.data() + off, outR.data() + off, n);
        }
        float maxResid = 0.0f;
        for (int i = lat; i < len; ++i) {
            maxResid = std::max(maxResid,
                                std::abs(outL[static_cast<std::size_t>(i)] - origL[static_cast<std::size_t>(i - lat)]));
            maxResid = std::max(maxResid,
                                std::abs(outR[static_cast<std::size_t>(i)] - origR[static_cast<std::size_t>(i - lat)]));
        }
        INFO("sr=" << sr << " maxResid=" << maxResid);
        CHECK(maxResid < 1.0e-5f);
    }

    // Morph = 0% in Transport preserves hard-panned stereo L/R isolation (> 50 dB) and exact unity loudness!
    constexpr double kSr = 48000.0;
    Engine eng;
    eng.prepare(kSr, 256, 1024);
    ModRoutes emptyRoutes{};
    eng.setRoutes(emptyRoutes);
    Params p = Params::defaults();
    p[ParamId::engineMode] = static_cast<float>(EngineMode::transport);
    p[ParamId::morph] = 0.0f;
    p[ParamId::transportShift] = 0.0f;
    p[ParamId::feedback] = 0.0f;
    p[ParamId::stereoDecor] = 0.0f;
    p[ParamId::subShield] = 0.0f;
    p[ParamId::transientBypass] = 0.0f;
    p[ParamId::filterHz] = 18000.0f;
    p[ParamId::filterRes] = 0.0f;
    p[ParamId::toneTilt] = 0.0f;
    p[ParamId::width] = 1.0f;
    p[ParamId::mix] = 1.0f;
    p[ParamId::limit] = 0.0f;

    constexpr int kLen = 12288;
    std::vector<float> l(kLen, 0.0f), r(kLen, 0.0f);
    for (int i = 0; i < kLen; ++i)
        r[static_cast<std::size_t>(i)] =
            static_cast<float>(0.5 * std::sin(kTwoPi * 440.0 * static_cast<double>(i) / kSr));
    Transport tr{};
    for (int off = 0; off < kLen; off += 256)
        eng.process(p, tr, l.data() + off, r.data() + off, 256);

    double powL = 0.0, powR = 0.0;
    for (int i = 6144; i < kLen; ++i) {
        powL += static_cast<double>(l[static_cast<std::size_t>(i)]) * l[static_cast<std::size_t>(i)];
        powR += static_cast<double>(r[static_cast<std::size_t>(i)]) * r[static_cast<std::size_t>(i)];
    }
    const double rmsL = std::sqrt(powL / 6144.0);
    const double rmsR = std::sqrt(powR / 6144.0);
    CHECK(rmsR == Catch::Approx(0.5 / std::sqrt(2.0)).margin(0.01));
    CHECK(rmsL < rmsR * 1.0e-3); // > 60 dB stereo channel separation!
}

TEST_CASE("Optimal Transport preserves true stereo ILD and tracks hard-panned Right-channel pitch",
          "[engine][precision]") {
    constexpr double kSr = 48000.0;
    constexpr int kLen = 32768;
    std::vector<float> inL(kLen, 0.0f), inR(kLen, 0.0f), scL(kLen, 0.0f), scR(kLen, 0.0f);
    for (int i = 0; i < kLen; ++i) {
        inR[static_cast<std::size_t>(i)] =
            static_cast<float>(0.5 * std::sin(kTwoPi * 220.0 * static_cast<double>(i) / kSr));
        scR[static_cast<std::size_t>(i)] =
            static_cast<float>(0.5 * std::sin(kTwoPi * 880.0 * static_cast<double>(i) / kSr));
    }

    Engine eng;
    eng.prepare(kSr, 256, 2048);
    ModRoutes emptyRoutes{};
    eng.setRoutes(emptyRoutes);
    Params p = Params::defaults();
    p[ParamId::engineMode] = static_cast<float>(EngineMode::transport);
    p[ParamId::targetSource] = static_cast<float>(TargetSource::sidechain);
    p[ParamId::morph] = 0.50f;
    p[ParamId::phaseCoherence] = 0.90f;
    p[ParamId::otSharpness] = 0.65f;
    p[ParamId::stereoDecor] = 0.0f;
    p[ParamId::subShield] = 0.0f;
    p[ParamId::transientBypass] = 0.0f;
    p[ParamId::filterHz] = 18000.0f;
    p[ParamId::toneTilt] = 0.0f;
    p[ParamId::width] = 1.0f;
    p[ParamId::mix] = 1.0f;
    p[ParamId::limit] = 0.0f;

    Transport tr{};
    for (int off = 0; off < kLen; off += 256)
        eng.process(p, tr, inL.data() + off, inR.data() + off, 256, scL.data() + off, scR.data() + off);

    const auto specR = dftWindow(inR, kLen - 12288, 8192);
    int peakBin = 1;
    double peakMag = 0.0;
    for (int k = 1; k < 4096; ++k) {
        const double m = std::abs(specR[static_cast<std::size_t>(k)]);
        if (m > peakMag) {
            peakMag = m;
            peakBin = k;
        }
    }
    const double peakHz = static_cast<double>(peakBin) * kSr / 8192.0;
    double powL = 0.0, powR = 0.0;
    for (int i = kLen - 12288; i < kLen; ++i) {
        powL += static_cast<double>(inL[static_cast<std::size_t>(i)]) * inL[static_cast<std::size_t>(i)];
        powR += static_cast<double>(inR[static_cast<std::size_t>(i)]) * inR[static_cast<std::size_t>(i)];
    }
    INFO("Right-only OT peakHz=" << peakHz << " rmsL=" << std::sqrt(powL / 12288.0)
                                 << " rmsR=" << std::sqrt(powR / 12288.0));
    CHECK(peakHz == Catch::Approx(440.0).margin(25.0));
    CHECK(powR > powL * 100.0); // > 20 dB stereo panning preserved!
}

TEST_CASE("True-Peak Safety Limiter holds ceiling and reports positive block-peak GR; fast automation is click-free",
          "[engine][precision]") {
    constexpr double kSr = 48000.0;
    Engine eng;
    eng.prepare(kSr, 128, 1024);
    ModRoutes emptyRoutes{};
    eng.setRoutes(emptyRoutes);

    // 1. True-peak limiter ceiling compliance + positive gainReductionDb telemetry
    Params p = Params::defaults();
    p[ParamId::engineMode] = static_cast<float>(EngineMode::transport);
    p[ParamId::mix] = 0.0f;
    p[ParamId::subShield] = 0.0f;
    p[ParamId::outputGain] = 12.0f; // +12 dB drive into limiter!
    p[ParamId::ceiling] = -1.0f;    // -1.0 dBTP ceiling
    p[ParamId::limit] = 1.0f;

    constexpr int kLen = 8192;
    std::vector<float> l(kLen), r(kLen);
    for (int i = 0; i < kLen; ++i) {
        const float s = static_cast<float>(0.65 * std::sin(kTwoPi * 997.0 * static_cast<double>(i) / kSr));
        l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] = s;
    }
    Transport tr{};
    float maxGr = 0.0f;
    for (int off = 0; off < kLen; off += 128) {
        eng.process(p, tr, l.data() + off, r.data() + off, 128);
        maxGr = std::max(maxGr, eng.telemetry().gainReductionDb);
    }
    std::vector<float> interleaved(static_cast<std::size_t>(kLen - 4096) * 2u);
    for (int i = 4096; i < kLen; ++i) {
        interleaved[static_cast<std::size_t>(i - 4096) * 2u] = l[static_cast<std::size_t>(i)];
        interleaved[static_cast<std::size_t>(i - 4096) * 2u + 1u] = r[static_cast<std::size_t>(i)];
    }
    const double tpDb = 20.0 * std::log10(std::max(hba::dsp::stereoTruePeak(interleaved), 1.0e-9));
    INFO("TruePeak=" << tpDb << " dBTP maxGr=" << maxGr << " dB");
    CHECK(tpDb <= -0.75); // Strictly holds -1.0 dBTP ceiling within 0.25 dB margin
    CHECK(maxGr > 4.0f);  // Positive GR telemetry reflects real limiting

    // 2. Zipper-free / click-free fast parameter automation & guardrail toggles on a pure sine wave
    eng.reset();
    Params ap = Params::defaults();
    ap[ParamId::engineMode] = static_cast<float>(EngineMode::corpus);
    ap[ParamId::morph] = 0.0f;
    ap[ParamId::mix] = 1.0f;
    ap[ParamId::limit] = 0.0f;
    ap[ParamId::subShield] = 0.0f;

    std::vector<float> out;
    out.reserve(16384);
    for (int b = 0; b < 128; ++b) {
        const float u = static_cast<float>(b) / 127.0f;
        ap[ParamId::filterHz] = 250.0f * std::exp2(u * 5.0f);
        ap[ParamId::toneTilt] = -9.0f + 18.0f * u;
        ap[ParamId::outputGain] = -6.0f + 12.0f * u;
        ap[ParamId::mix] = u;
        ap[ParamId::width] = 0.2f + 1.6f * u;
        ap[ParamId::subSplit] = 50.0f + 130.0f * u;
        ap[ParamId::subShield] = (b >= 48 && b < 96) ? 1.0f : 0.0f;
        ap[ParamId::limit] = (b >= 64) ? 1.0f : 0.0f;
        std::array<float, 128> bl{}, br{};
        for (int i = 0; i < 128; ++i) {
            const double t = static_cast<double>(b * 128 + i) / kSr;
            bl[static_cast<std::size_t>(i)] = static_cast<float>(0.4 * std::sin(kTwoPi * 300.0 * t));
            br[static_cast<std::size_t>(i)] = static_cast<float>(0.4 * std::cos(kTwoPi * 300.0 * t));
        }
        eng.process(ap, tr, bl.data(), br.data(), 128);
        for (float s : bl) {
            REQUIRE(std::isfinite(s));
            out.push_back(s);
        }
    }
    float maxStep = 0.0f;
    for (std::size_t i = 4096; i < out.size(); ++i)
        maxStep = std::max(maxStep, std::abs(out[i] - out[i - 1]));
    INFO("Max per-sample delta during fast automation & toggles=" << maxStep);
    CHECK(maxStep < 0.08f); // Smooth per-sample modulation, zero hard step clicks!
}

TEST_CASE("Engine C Giant-FFT Spectral Echo wraps pre-echoes sample-exact on beat at non-power-of-2 BPM (172 BPM)",
          "[engine][precision]") {
    constexpr double kSr = 48000.0;
    constexpr double kBpm = 172.0;
    // 1 bar at 172 BPM = 66977 samples (NOT a power of 2 -> fftN = 131072!)
    const int phraseLen = static_cast<int>(std::lround(4.0 * (60.0 / kBpm) * kSr));
    std::vector<float> inL(static_cast<std::size_t>(phraseLen), 0.0f);
    std::vector<float> inR(static_cast<std::size_t>(phraseLen), 0.0f);
    const int pulseCenter = 4000;
    for (int i = -48; i <= 48; ++i) {
        const double w = 0.5 + 0.5 * std::cos(hba::dsp::kPi * static_cast<double>(i) / 48.0);
        inL[static_cast<std::size_t>(pulseCenter + i)] = static_cast<float>(w);
        inR[static_cast<std::size_t>(pulseCenter + i)] = static_cast<float>(w);
    }

    const auto echoed = sculptStereoPhrase(inL.data(), inR.data(), phraseLen, kSr, kBpm, 1, SculptMode::spectralEcho,
                                           0.85, 4.0, 0.0, 0.5);
    REQUIRE(echoed.valid());

    // Pre-echo wraps backward across 0 onto exact beat: phraseLen + pulseCenter - phraseLen/4
    const int echoOffset = phraseLen / 4;
    const int expectedPre = phraseLen + pulseCenter - echoOffset;
    int bestIdx = expectedPre;
    float bestPeak = 0.0f;
    for (int i = expectedPre - 1500; i <= expectedPre + 1500; ++i) {
        const float v = std::abs(echoed.left[static_cast<std::size_t>(i)]);
        if (v > bestPeak) {
            bestPeak = v;
            bestIdx = i;
        }
    }
    INFO("172 BPM pre-echo expected=" << expectedPre << " actual=" << bestIdx << " peak=" << bestPeak);
    CHECK(bestPeak > 0.15f);
    CHECK(std::abs(bestIdx - expectedPre) <= 96);
}

TEST_CASE("A new sculpture fades in from the one it replaces instead of jumping mid-loop", "[engine][precision]") {
    // Worst case: the new loop is the old one inverted. A hard swap mid-loop jumps by up to twice the amplitude;
    // the fade passes through zero. Re-renders land like this while a macro sweeps Warp or Spread.
    constexpr double kSr = 48000.0;
    constexpr double kBpm = 172.0;
    Engine eng;
    eng.prepare(kSr, 128, 2048);
    eng.setRoutes(ModRoutes{});
    Params p = Params::defaults();
    p[ParamId::engineMode] = static_cast<float>(EngineMode::sculpt);
    p[ParamId::morph] = 1.0f;
    p[ParamId::mix] = 1.0f;
    p[ParamId::subShield] = 0.0f;
    p[ParamId::limit] = 0.0f;
    p[ParamId::transientBypass] = 0.0f;
    p[ParamId::sculptSync] = 1.0f;

    auto loop = [&](float sign) {
        auto b = std::make_shared<SculptBuffer>();
        b->sampleRate = kSr;
        b->bpm = kBpm;
        b->bars = 2;
        b->phraseBeats = 8.0;
        b->fftSize = 2048;
        b->length = static_cast<int>(std::lround(8.0 * 60.0 / kBpm * kSr));
        b->left.resize(static_cast<std::size_t>(b->length));
        for (int i = 0; i < b->length; ++i)
            b->left[static_cast<std::size_t>(i)] =
                sign * static_cast<float>(0.4 * std::sin(kTwoPi * 220.0 * static_cast<double>(i) / kSr));
        b->right = b->left;
        return SculptHandle(b);
    };

    Transport tr{};
    tr.bpm = kBpm;
    tr.playing = true;
    std::vector<float> out;
    auto run = [&](int blocks) {
        for (int b = 0; b < blocks; ++b) {
            std::array<float, 128> bl{}, br{};
            eng.process(p, tr, bl.data(), br.data(), 128);
            tr.ppq += 128.0 * kBpm / 60.0 / kSr;
            for (float s : bl) {
                REQUIRE(std::isfinite(s));
                out.push_back(s);
            }
        }
    };

    eng.publishSculpt(loop(1.0f));
    run(160); // 0.43 s: the swap below lands at a loop position where the sine is about -0.28, not a zero crossing
    const std::size_t swapAt = out.size();
    eng.publishSculpt(loop(-1.0f));
    run(120);

    auto rmsOf = [&](std::size_t from, std::size_t n) {
        double acc = 0.0;
        for (std::size_t i = from; i < from + n; ++i)
            acc += static_cast<double>(out[i]) * out[i];
        return std::sqrt(acc / static_cast<double>(n));
    };
    float maxStep = 0.0f;
    for (std::size_t i = swapAt - 2048; i < out.size(); ++i)
        maxStep = std::max(maxStep, std::abs(out[i] - out[i - 1]));
    const double before = rmsOf(swapAt - 4800, 4800);
    const double after = rmsOf(out.size() - 4800, 4800);
    INFO("max step " << maxStep << ", rms before " << before << ", after " << after);
    CHECK(before > 0.1);
    CHECK(maxStep < 0.03f); // the sine's own largest step is 0.4 * 2pi * 220 / 48000 = 0.0115
    CHECK(after == Catch::Approx(before).epsilon(0.05));
}

TEST_CASE("A cancelled render stops inside its automatic sculpt", "[engine]") {
    constexpr double kSr = 48000.0;
    constexpr int kLen = 32768;
    std::vector<float> inL(kLen, 0.0f), inR(kLen, 0.0f);
    for (int i = 0; i < kLen; ++i)
        inL[static_cast<std::size_t>(i)] = inR[static_cast<std::size_t>(i)] =
            static_cast<float>(0.3 * std::sin(kTwoPi * 220.0 * static_cast<double>(i) / kSr));

    // Cancelled once the forward FFT is done: the bins are never sculpted.
    int asked = 0;
    const auto sculpted = sculptStereoPhrase(inL.data(), inR.data(), kLen, kSr, 120.0, 1, SculptMode::groupDelay, 0.45,
                                             4.0, 0.45, 0.55, "Sculpt", [&asked] { return ++asked > 1; });
    CHECK_FALSE(sculpted.valid());
    CHECK(asked >= 2);

    // A render in Sculpt mode bakes its own sculpture first; cancelled during it, it renders no block.
    Params p = Params::defaults();
    p[ParamId::engineMode] = static_cast<float>(EngineMode::sculpt);
    const ModRoutes routes{};
    const ModCurves curves{};
    std::vector<float> outL, outR;
    int checks = 0;
    CHECK_FALSE(Engine::renderOffline(p, routes, curves, kSr, 120.0, 1, inL.data(), inR.data(), kLen, nullptr, nullptr,
                                      0, nullptr, nullptr, outL, outR, AuditionLoop::neuroBass,
                                      [&checks] { return ++checks > 1; }));
    CHECK(outL.empty());
    CHECK(outR.empty());
}

namespace {

// Seconds from a full-scale impulse to the last output sample above -90 dBFS, after a pre-roll of silence that lets
// every smoother settle.
double impulseTailSeconds(Engine& eng, const Params& p, double sr, double renderSeconds) {
    constexpr int kBlk = 256;
    const int preRoll = kBlk * static_cast<int>(0.5 * sr / kBlk);
    const int total = preRoll + static_cast<int>(renderSeconds * sr);
    const float threshold = static_cast<float>(std::pow(10.0, -90.0 / 20.0));
    std::vector<float> l(kBlk), r(kBlk);
    Transport tr{};
    int lastLoud = preRoll;
    for (int off = 0; off < total; off += kBlk) {
        std::fill(l.begin(), l.end(), 0.0f);
        std::fill(r.begin(), r.end(), 0.0f);
        if (off == preRoll)
            l[0] = r[0] = 1.0f;
        eng.process(p, tr, l.data(), r.data(), kBlk);
        for (int i = 0; i < kBlk; ++i)
            if (std::max(std::abs(l[static_cast<std::size_t>(i)]), std::abs(r[static_cast<std::size_t>(i)])) >
                threshold)
                lastLoud = std::max(lastLoud, off + i);
    }
    return static_cast<double>(lastLoud - preRoll) / sr;
}

} // namespace

TEST_CASE("Continuum's reported tail covers an impulse's decay to -90 dBFS wherever it is finite", "[engine][tail]") {
    constexpr double kSr = 44100.0; // the lowest rate stretches the corpus partitions longest
    const ModRoutes noRoutes{};
    struct Case {
        const char* name;
        EngineMode mode;
        FilterMode filter;
        float filterHz;
    };
    for (const Case c : {Case{"corpus", EngineMode::corpus, FilterMode::lowpass, 30.0f},
                         Case{"cascade", EngineMode::cascade, FilterMode::bandpass, 30.0f},
                         Case{"transport", EngineMode::transport, FilterMode::lowpass, 30.0f},
                         Case{"transport, filter open", EngineMode::transport, FilterMode::lowpass, 18000.0f},
                         Case{"sculpt, none loaded", EngineMode::sculpt, FilterMode::bandpass, 30.0f}}) {
        Engine eng;
        eng.prepare(kSr, 256, 2048);
        eng.setRoutes(noRoutes);
        Params p = Params::defaults();
        p[ParamId::engineMode] = static_cast<float>(c.mode);
        p[ParamId::feedback] = 0.0f;
        p[ParamId::morph] = 1.0f;
        p[ParamId::kernelLen] = 240.0f;
        p[ParamId::corpusDamp] = 0.0f;
        p[ParamId::filterMode] = static_cast<float>(c.filter);
        p[ParamId::filterHz] = c.filterHz;
        p[ParamId::filterRes] = 0.90f;
        p[ParamId::subSplit] = 40.0f;
        p[ParamId::outputGain] = 12.0f;
        const double reported = eng.tailSeconds(p, noRoutes, false);
        REQUIRE(std::isfinite(reported));
        const double measured = impulseTailSeconds(eng, p, kSr, reported + 2.0);
        INFO(c.name << ": the impulse rings for " << measured << " s; getTailLengthSeconds() reports " << reported
                    << " s. Engine::tailSeconds must cover every tail source the engine has");
        CHECK(measured > 0.0);
        CHECK(measured <= reported);
    }
}

TEST_CASE("Continuum reports an infinite tail where it sounds on its own, and Bloom really does", "[engine][tail]") {
    constexpr double kSr = 48000.0;
    const ModRoutes noRoutes{};
    Engine eng;
    eng.prepare(kSr, 256, 2048);
    eng.setRoutes(noRoutes);

    Params p = Params::defaults();
    p[ParamId::engineMode] = static_cast<float>(EngineMode::transport);
    p[ParamId::feedback] = 0.0f;
    CHECK(std::isfinite(eng.tailSeconds(p, noRoutes, false)));

    auto frozen = p;
    frozen[ParamId::freeze] = 1.0f;
    CHECK(std::isinf(eng.tailSeconds(frozen, noRoutes, false)));
    auto auditioning = p;
    auditioning[ParamId::auditionLoop] = static_cast<float>(AuditionLoop::choirPad);
    CHECK(std::isinf(eng.tailSeconds(auditioning, noRoutes, false)));
    auto sculpting = p;
    sculpting[ParamId::engineMode] = static_cast<float>(EngineMode::sculpt);
    CHECK(std::isfinite(eng.tailSeconds(sculpting, noRoutes, false)));
    CHECK(std::isinf(eng.tailSeconds(sculpting, noRoutes, true)));

    // A route that can open Bloom counts as Bloom.
    ModRoutes bloomRoute{};
    bloomRoute[0] = ModMatrix::route(ModSource::macro1, ParamId::feedback, 0.5f);
    CHECK(std::isinf(eng.tailSeconds(p, bloomRoute, false)));

    auto blooming = p;
    blooming[ParamId::feedback] = 0.14f;
    REQUIRE(std::isinf(eng.tailSeconds(blooming, noRoutes, false)));
    INFO("Bloom at its default no longer sustains after the input stops: Engine::tailSeconds can report it finite");
    CHECK(impulseTailSeconds(eng, blooming, kSr, 6.0) > 5.5);
}

TEST_CASE("Auto-Track, Centroid/Flux modulation sources, and Capture B stay live in Corpus and Sculpt modes",
          "[engine][analysis]") {
    constexpr double kSr = 48000.0;
    constexpr int kBlk = 256;
    const Transport tr{};

    for (const EngineMode mode : {EngineMode::corpus, EngineMode::sculpt}) {
        Engine eng;
        eng.prepare(kSr, kBlk, 1024);
        Params p = Params::defaults();
        p[ParamId::engineMode] = static_cast<float>(mode);
        p[ParamId::corpusFollow] = 1.0f;
        p[ParamId::subShield] = 0.0f;

        auto feedTone = [&](double hz, int blocks) {
            std::vector<float> bufL(kBlk), bufR(kBlk);
            double phase = 0.0;
            const double inc = kTwoPi * hz / kSr;
            for (int b = 0; b < blocks; ++b) {
                for (int i = 0; i < kBlk; ++i) {
                    const float s = static_cast<float>(0.45 * std::sin(phase));
                    bufL[static_cast<std::size_t>(i)] = s;
                    bufR[static_cast<std::size_t>(i)] = s;
                    phase += inc;
                }
                eng.process(p, tr, bufL.data(), bufR.data(), kBlk);
            }
        };

        // Low tone -> low centroid; jump to bright tone -> high centroid + non-zero onset flux.
        feedTone(220.0, 40);
        const float lowCentroid = eng.telemetry().corpusTrackedX;
        feedTone(4400.0, 4);
        const float jumpFlux = eng.telemetry().sourceValues[static_cast<std::size_t>(ModSource::flux)];
        feedTone(4400.0, 36);
        const float highCentroid = eng.telemetry().corpusTrackedX;

        INFO("mode=" << static_cast<int>(mode) << " low=" << lowCentroid << " high=" << highCentroid
                     << " flux=" << jumpFlux);
        CHECK(lowCentroid < 0.25f);
        CHECK(highCentroid > 0.70f);
        CHECK(jumpFlux > 0.05f);

        // Capture B triggered while in Corpus/Sculpt must be serviced immediately (not wait for Transport).
        eng.triggerCaptureB();
        feedTone(4400.0, 8);
        // Switching to Transport with TargetSource::captureB on silence should retain the captured 4.4 kHz target.
        p[ParamId::engineMode] = static_cast<float>(EngineMode::transport);
        p[ParamId::targetSource] = static_cast<float>(TargetSource::captureB);
        std::vector<float> zeroL(kBlk, 0.0f), zeroR(kBlk, 0.0f);
        for (int b = 0; b < 8; ++b)
            eng.process(p, tr, zeroL.data(), zeroR.data(), kBlk);
        const auto& specTarget = eng.telemetry().specTarget;
        const float hiBand = *std::max_element(specTarget.begin() + 20, specTarget.end());
        const float loBand = *std::max_element(specTarget.begin(), specTarget.begin() + 8);
        CHECK(hiBand > loBand + 0.15f);
    }
}
