// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <hba/dsp/extrema_ola.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

using Catch::Approx;

TEST_CASE("YIN CMNDF estimates fundamental pitch within 1.5 cents across 4 octaves", "[dsp][extrema_ola]") {
    constexpr double kSr = 48000.0;
    constexpr std::size_t kLen = 4096u;
    const double freqs[] = {65.406, 110.0, 220.0, 329.628, 440.0, 880.0};

    for (double f0 : freqs) {
        std::vector<float> buf(kLen);
        for (std::size_t i = 0u; i < kLen; ++i) {
            const double t = static_cast<double>(i) / kSr;
            // Rich harmonic waveform (fundamental + 2nd + 3rd + 4th)
            const double s = 0.60 * std::sin(hba::dsp::kTwoPi * f0 * t) +
                             0.25 * std::sin(hba::dsp::kTwoPi * 2.0 * f0 * t + 0.4) +
                             0.12 * std::sin(hba::dsp::kTwoPi * 3.0 * f0 * t + 1.1) +
                             0.06 * std::sin(hba::dsp::kTwoPi * 4.0 * f0 * t);
            buf[i] = static_cast<float>(s);
        }
        const auto est = hba::dsp::estimateYinPitch(buf.data(), buf.size(), kSr);
        const double cents = 1200.0 * std::log2(est.hz / f0);
        REQUIRE(est.confidence > 0.95);
        REQUIRE(std::abs(cents) < 1.5);
    }

    // Exact boundary window + maxLag == count (count = 2048 at 48/96/192 kHz, minHz = 50 Hz) must succeed.
    for (double sr : {48000.0, 96000.0, 192000.0}) {
        std::vector<float> buf(2048u);
        constexpr double f0 = 220.0;
        for (std::size_t i = 0u; i < buf.size(); ++i)
            buf[i] = static_cast<float>(0.8 * std::sin(hba::dsp::kTwoPi * f0 * static_cast<double>(i) / sr));
        const auto est = hba::dsp::estimateYinPitch(buf.data(), buf.size(), sr, 50.0, 1200.0);
        REQUIRE(est.confidence > 0.95);
        REQUIRE(std::abs(1200.0 * std::log2(est.hz / f0)) < 2.0);
    }

    // Non-finite targetPos must return finite 0.0 without passing NaN to std::clamp.
    std::vector<float> dummy(128u, 0.0f);
    const double nanPos = std::numeric_limits<double>::quiet_NaN();
    CHECK(hba::dsp::bestWsolaAlignedStart(dummy.data(), dummy.size(), 0.0, 1.0, nanPos, 1.0, 16.0) == 0.0);
}

TEST_CASE("YIN's lags come out the same added eight at a time or one by one", "[dsp][extrema_ola]") {
    constexpr std::size_t window = 511u;
    std::array<float, window + 9u> samples{};
    std::uint32_t seed = 1u;
    for (std::size_t i = 0u; i < samples.size(); ++i) {
        seed = seed * 1664525u + 1013904223u;
        samples[i] =
            static_cast<float>(std::sin(0.07 * static_cast<double>(i))) + static_cast<float>(seed >> 8) * 1e-8f;
    }
    std::array<double, 8> together{}, alone{};
    hba::dsp::lagDifferences<8>(samples.data(), window, 2u, together.data());
    for (std::size_t k = 0u; k < alone.size(); ++k)
        hba::dsp::lagDifferences<1>(samples.data(), window, 2u + k, &alone[k]);
    CHECK(together == alone);
}

TEST_CASE("Rate-aware WSOLA aligns phase across differing native fundamentals with zero comb cancellation",
          "[dsp][extrema_ola]") {
    constexpr double kSr = 48000.0;
    constexpr std::size_t kLen = 48000u;
    // First half of buffer is A3 (220 Hz); second half is E4 (329.628 Hz).
    std::vector<float> buf(kLen);
    for (std::size_t i = 0u; i < kLen; ++i) {
        const double t = static_cast<double>(i) / kSr;
        const double f = (i < kLen / 2u) ? 220.0 : 329.628;
        buf[i] = static_cast<float>(0.7 * std::sin(hba::dsp::kTwoPi * f * t) +
                                    0.3 * std::sin(hba::dsp::kTwoPi * 2.0 * f * t));
    }

    // Play both halves pitch-locked to C4 (261.626 Hz):
    const double targetHz = 261.626;
    const double refRate = targetHz / 220.0;
    const double candRate = targetHz / 329.628;
    const double refPos = 4000.0;
    const double targetPos = 30000.0;
    const double searchRadius = (kSr / 329.628) * 0.65;

    double corr = 0.0;
    const double aligned = hba::dsp::bestWsolaAlignedStart(buf.data(), buf.size(), refPos, refRate, targetPos, candRate,
                                                           searchRadius, &corr);
    REQUIRE(corr > 0.98);

    // Constructive sum of aligned grains must have near-2x RMS (~+6 dB), whereas worst anti-phase cancels!
    double sumAlignedSq = 0.0;
    double refSq = 0.0;
    for (int k = 0; k < 256; ++k) {
        const double a = hba::dsp::readCatmullRom(buf.data(), buf.size(), refPos + static_cast<double>(k) * refRate);
        const double b = hba::dsp::readCatmullRom(buf.data(), buf.size(), aligned + static_cast<double>(k) * candRate);
        sumAlignedSq += (a + b) * (a + b);
        refSq += a * a;
    }
    const double gainRatio = std::sqrt(sumAlignedSq / refSq);
    REQUIRE(gainRatio > 1.95);
}

TEST_CASE("Adaptive Hann COLA sums flat within 0.01 dB and keeps splice discontinuities below -84 dB",
          "[dsp][extrema_ola]") {
    // 4x overlap Hann (smoothness = 0.5) must sum to 1.0000 after overlapCompensationGain!
    constexpr int kGrainLen = 2048;
    constexpr int kOverlap = 4;
    constexpr int kHop = kGrainLen / kOverlap;
    const double comp = hba::dsp::overlapCompensationGain(static_cast<double>(kOverlap), 1.0, 0.5, 0.0);

    double minSum = 10.0;
    double maxSum = 0.0;
    for (int n = 0; n < kHop; ++n) {
        double s = 0.0;
        for (int g = 0; g < kOverlap; ++g) {
            const double u = static_cast<double>(n + g * kHop) / static_cast<double>(kGrainLen);
            s += hba::dsp::adaptiveGrainWindow(u, 0.5, 0.0) * comp;
        }
        minSum = std::min(minSum, s);
        maxSum = std::max(maxSum, s);
    }
    REQUIRE(minSum == Approx(1.0).margin(1.0e-3));
    REQUIRE(maxSum == Approx(1.0).margin(1.0e-3));

    // The first sample inside a 2048-sample grain (~42 ms @ 48 kHz) is near silence, and its ends are silent:
    for (double sm : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        const double wEdge = hba::dsp::adaptiveGrainWindow(1.0 / 2048.0, sm, 0.0);
        const double edgeDb = 20.0 * std::log10(std::max(1.0e-12, wEdge));
        REQUIRE(edgeDb < (sm >= 0.25 ? -84.0 : -74.0));
        REQUIRE(hba::dsp::adaptiveGrainWindow(0.0, sm, 0.0) == 0.0);
        REQUIRE(hba::dsp::adaptiveGrainWindow(1.0, sm, 0.0) == 0.0);
    }

    // Empirical 100 grains/sec splice discontinuity check on a 220 Hz sine wave:
    // Maximum second-difference deviation from the pure reference sine must stay < -84 dB!
    constexpr double kSr = 48000.0;
    constexpr int kTotal = 9600; // 200 ms -> 20 grains at 100 grains/sec
    constexpr int kFastHop = 480;
    constexpr int kFastLen = 1920; // 4x COLA Hann
    std::vector<float> src(kTotal + kFastLen);
    for (std::size_t i = 0u; i < src.size(); ++i)
        src[i] = static_cast<float>(std::sin(hba::dsp::kTwoPi * 220.0 * static_cast<double>(i) / kSr));

    std::vector<double> out(kTotal, 0.0);
    const double gComp = hba::dsp::overlapCompensationGain(4.0, 1.0, 0.5, 0.0);
    for (int start = 0; start < kTotal; start += kFastHop) {
        for (int k = 0; k < kFastLen && start + k < kTotal; ++k) {
            const double u = static_cast<double>(k) / static_cast<double>(kFastLen);
            const double w = hba::dsp::adaptiveGrainWindow(u, 0.5, 0.0) * gComp;
            out[static_cast<std::size_t>(start + k)] +=
                hba::dsp::readCatmullRom(src.data(), src.size(), static_cast<double>(start + k)) * w;
        }
    }
    double maxErr = 0.0;
    for (int i = kFastLen; i < kTotal - kFastLen; ++i) {
        const double err =
            std::abs(out[static_cast<std::size_t>(i)] - static_cast<double>(src[static_cast<std::size_t>(i)]));
        maxErr = std::max(maxErr, err);
    }
    const double errDb = 20.0 * std::log10(std::max(1.0e-12, maxErr));
    REQUIRE(errDb < -84.0);
}

TEST_CASE("Extrema keyframes detect peaks and valleys accurately with sub-sample precision", "[dsp][extrema_ola]") {
    constexpr double kSr = 48000.0;
    constexpr std::size_t kLen = 1024u;
    std::vector<float> buf(kLen);
    const double freq = 440.0;
    for (std::size_t i = 0u; i < kLen; ++i)
        buf[i] = static_cast<float>(std::sin(hba::dsp::kTwoPi * freq * static_cast<double>(i) / kSr));

    std::array<hba::dsp::ExtremaKeyframe, 64> keys{};
    const std::size_t n = hba::dsp::findExtremaKeyframes(buf.data(), buf.size(), keys.data(), keys.size());
    // 1024 / 48000 s * 440 Hz = 9.39 cycles -> ~18-19 peaks + valleys
    REQUIRE(n >= 16u);
    REQUIRE(n <= 22u);

    // Adjacent peak-to-valley spacing must equal half period within 0.05 samples!
    const double halfPeriod = 0.5 * (kSr / freq);
    for (std::size_t i = 1u; i < n; ++i) {
        REQUIRE(keys[i].isPeak != keys[i - 1u].isPeak);
        REQUIRE(std::abs((keys[i].position - keys[i - 1u].position) - halfPeriod) < 0.05);
    }
}

TEST_CASE("YIN rejects a descending boundary but keeps a complete period at the last lag", "[dsp]") {
    constexpr double sr = 96000.;
    std::array<float, 2048> samples{};
    for (double hz : {82.40689, 93.75, 196.}) {
        for (std::size_t i = 0; i < samples.size(); ++i)
            samples[i] = static_cast<float>(std::sin(hba::dsp::kTwoPi * hz * static_cast<double>(i) / sr));
        const auto pitch = hba::dsp::estimateYinPitch(samples.data(), samples.size(), sr, 50., 1200.);
        CAPTURE(hz, pitch.hz, pitch.confidence);
        if (hz < 93.75) {
            CHECK(pitch.confidence == 0.);
            CHECK(pitch.hz == 0.);
        } else {
            CHECK(pitch.confidence > 0.95);
            CHECK(pitch.hz == Approx(hz).margin(0.01));
        }
    }
}
