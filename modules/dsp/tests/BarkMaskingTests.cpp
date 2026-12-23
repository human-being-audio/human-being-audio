// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/bark_masking.h>
#include <hba/dsp/control.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numeric>
#include <vector>

namespace {

using namespace hba::dsp;

std::vector<float> makeSine(double hz, double amp, int samples, double sr) {
    std::vector<float> out(static_cast<std::size_t>(samples), 0.0f);
    for (int i = 0; i < samples; ++i)
        out[static_cast<std::size_t>(i)] = static_cast<float>(amp * std::sin(kTwoPi * hz * i / sr));
    return out;
}

} // namespace

TEST_CASE("Zwicker Bark scale and Terhardt ATH follow psychoacoustic reference bounds", "[dsp][bark]") {
    CHECK(hzToBark(0.0) == Catch::Approx(0.0).margin(1.0e-9));
    CHECK(hzToBark(1000.0) == Catch::Approx(8.51).margin(0.15));
    CHECK(hzToBark(4000.0) == Catch::Approx(17.15).margin(0.25));
    CHECK(hzToBark(15500.0) == Catch::Approx(24.0).margin(0.5));

    // Monotonic edges and centers.
    for (int b = 0; b < kBarkCount; ++b) {
        const auto ub = static_cast<std::size_t>(b);
        CHECK(kBarkEdgesHz[ub] < kBarkCentersHz[ub]);
        CHECK(kBarkCentersHz[ub] < kBarkEdgesHz[ub + 1]);
    }

    // Ear sensitivity peaks around 3..4 kHz and rolls off sharply at 30 Hz and 16 kHz.
    const double ath30 = terhardtAthDbSpl(30.0);
    const double ath1k = terhardtAthDbSpl(1000.0);
    const double ath3k5 = terhardtAthDbSpl(3500.0);
    const double ath16k = terhardtAthDbSpl(16000.0);
    CHECK(ath3k5 < ath1k);
    CHECK(ath3k5 < 0.0);
    CHECK(ath30 > 40.0);
    CHECK(ath16k > 50.0);
}

TEST_CASE("Schroeder spreading function peaks at 0 dB and spreads more strongly upward than downward", "[dsp][bark]") {
    CHECK(schroederSpreadingDb(0.0) == Catch::Approx(0.0).margin(0.02));
    // Upward masking (+3 Bark) is shallower (~ -10 dB/Bark) than downward masking (-3 Bark, ~ -25 dB/Bark).
    const double up3 = schroederSpreadingDb(+3.0);
    const double down3 = schroederSpreadingDb(-3.0);
    CHECK(up3 < -15.0);
    CHECK(up3 > -40.0);
    CHECK(down3 < up3 - 20.0);

    const auto mat = makeSpreadingMatrix();
    for (int r = 0; r < kBarkCount; ++r) {
        double sum = 0.0;
        for (int c = 0; c < kBarkCount; ++c)
            sum += mat[static_cast<std::size_t>(r)][static_cast<std::size_t>(c)];
        CHECK(sum == Catch::Approx(1.0).margin(1.0e-12));
    }
}

TEST_CASE("BarkMaskingAnalyzer satisfies exact Parseval energy conservation across 44.1..192 kHz", "[dsp][bark]") {
    for (double sr : {44100.0, 48000.0, 96000.0, 192000.0}) {
        BarkMaskingAnalyzer ana;
        ana.prepare(sr);
        const int n = ana.fftSize();
        const auto sine = makeSine(1000.0, 1.0, n, sr);
        ana.analyzeFrame(sine.data(), sine.data());

        double totalBandPower = 0.0;
        for (double p : ana.bandPower())
            totalBandPower += p;

        // Unit-amplitude sine has exact RMS power = 0.5 (-3.0103 dBFS).
        const double totalDb = 10.0 * std::log10(totalBandPower);
        INFO("sampleRate=" << sr << " totalDb=" << totalDb);
        CHECK(totalBandPower == Catch::Approx(0.5).margin(0.01));
        CHECK(totalDb == Catch::Approx(-3.0103).margin(0.1));

        // Band 8 (920..1080 Hz) carries nearly all of the 1 kHz sine energy.
        CHECK(ana.bandDb()[8] > -4.0);
        // Pure tone yields high tonality index and asymmetric upward masking.
        CHECK(ana.tonality() > 0.65);
        CHECK(ana.maskDb()[11] > ana.maskDb()[5] + 10.0);
    }
}

TEST_CASE("BarkMaskingAnalyzer silence rests strictly at Terhardt ATH without NaN", "[dsp][bark]") {
    BarkMaskingAnalyzer ana;
    ana.prepare(48000.0);
    for (int i = 0; i < 4096; ++i)
        (void)ana.processSample(0.0f, 0.0f);
    CHECK(ana.frameCount() > 0);
    for (int b = 0; b < kBarkCount; ++b) {
        const auto ub = static_cast<std::size_t>(b);
        CHECK(std::isfinite(ana.bandDb()[ub]));
        CHECK(std::isfinite(ana.maskDb()[ub]));
        const double expectedAth = terhardtAthDbfs(kBarkCentersHz[ub]);
        CHECK(ana.maskDb()[ub] == Catch::Approx(expectedAth).margin(0.05));
    }
}

TEST_CASE("measureAudibleDistortion distinguishes masked in-band errors from unmasked out-of-band harmonics",
          "[dsp][bark]") {
    constexpr double sr = 48000.0;
    constexpr int n = 8192;
    const auto tone = makeSine(1000.0, 0.5, n, sr);
    const auto maskedErr = makeSine(1150.0, 0.015, n, sr);  // ~-30 dB below 1 kHz inside upward masking slope
    const auto audibleErr = makeSine(6000.0, 0.015, n, sr); // same RMS energy, far above masking slope

    std::vector<float> procMasked(n), procAudible(n);
    for (int i = 0; i < n; ++i) {
        const auto ui = static_cast<std::size_t>(i);
        procMasked[ui] = tone[ui] + maskedErr[ui];
        procAudible[ui] = tone[ui] + audibleErr[ui];
    }

    const auto repMasked =
        measureAudibleDistortion(tone.data(), tone.data(), procMasked.data(), procMasked.data(), n, sr);
    const auto repAudible =
        measureAudibleDistortion(tone.data(), tone.data(), procAudible.data(), procAudible.data(), n, sr);

    // Same total distortion power, dramatically lower audible distortion above masking threshold.
    CHECK(repMasked.totalDistortionDb == Catch::Approx(repAudible.totalDistortionDb).margin(0.5));
    CHECK(repAudible.audibleDistortionDb > repMasked.audibleDistortionDb + 12.0);
    CHECK(repMasked.maskedFraction > 0.90);
    CHECK(repAudible.maskedFraction < 0.25);
}

TEST_CASE("LoudnessMeter matches ITU-R BS.1770-4 calibration across 44.1..192 kHz", "[dsp][bark][lufs]") {
    for (double sr : {44100.0, 48000.0, 96000.0, 192000.0}) {
        const int n = static_cast<int>(sr * 3.5);
        // -20 dBFS stereo 997 Hz sine: ITU-R BS.1770-4 stereo reference reads exactly -20.0 LUFS.
        const double amp = dbToGain(-20.0);
        const auto s = makeSine(997.0, amp, n, sr);

        LoudnessMeter meter;
        meter.prepare(sr);
        for (int i = 0; i < n; ++i)
            meter.processSample(static_cast<double>(s[static_cast<std::size_t>(i)]),
                                static_cast<double>(s[static_cast<std::size_t>(i)]));

        INFO("sr=" << sr << " M=" << meter.momentaryLufs() << " S=" << meter.shortTermLufs()
                   << " I=" << meter.integratedLufs() << " PSR=" << meter.psrDb());
        CHECK(meter.momentaryLufs() == Catch::Approx(-20.0).margin(0.08));
        CHECK(meter.shortTermLufs() == Catch::Approx(-20.0).margin(0.08));
        CHECK(meter.integratedLufs() == Catch::Approx(-20.0).margin(0.12));
        CHECK(meter.peakDbfs() == Catch::Approx(-20.0).margin(0.05));
        // Loudness sums the two sides' power, so a sine in both peaks at its LUFS and 3.01 dB over its RMS.
        CHECK(meter.psrDb() == Catch::Approx(0.0).margin(0.1));
        CHECK(meter.crestDb() == Catch::Approx(3.01).margin(0.1));
    }
}

TEST_CASE("LoudnessMeter relative gate rejects quiet passages per ITU-R BS.1770-4", "[dsp][bark][lufs]") {
    constexpr double sr = 48000.0;
    const int segSamples = static_cast<int>(sr * 2.0);
    std::vector<float> buf(static_cast<std::size_t>(segSamples * 2), 0.0f);
    const double loudAmp = dbToGain(-14.0);
    const double quietAmp = dbToGain(-34.0); // 20 LU below loud segment -> excluded by -10 LU relative gate!

    for (int i = 0; i < segSamples; ++i) {
        const auto ui = static_cast<std::size_t>(i);
        buf[ui] = static_cast<float>(loudAmp * std::sin(kTwoPi * 997.0 * i / sr));
        buf[ui + static_cast<std::size_t>(segSamples)] =
            static_cast<float>(quietAmp * std::sin(kTwoPi * 997.0 * i / sr));
    }

    const double integrated = LoudnessMeter::measureIntegratedLufs(buf.data(), buf.data(), segSamples * 2, sr);
    // Exact ITU-R BS.1770-4 analytical value: 17 full -14 LUFS blocks + 3 boundary overlap blocks
    // (0.75, 0.50, 0.25 energy) survive the -10 LU relative gate while all 17 quiet (-34 LUFS) blocks
    // are rejected: 10*log10(18.5 / 20.0) - 14.0 = -14.339 LUFS (vs -16.95 LUFS ungated).
    CHECK(integrated == Catch::Approx(-14.34).margin(0.12));
    CHECK(integrated > -15.0);
}

TEST_CASE("LoudnessMeter's PSR is the last 3 s' peak over Short-Term, not the programme's peak over Integrated",
          "[dsp][bark][lufs]") {
    constexpr double sr = 48000.0;
    LoudnessMeter meter;
    meter.prepare(sr);
    double peak = 0.0;
    const auto play = [&](double seconds, double floorDb, double burstDb) {
        for (int i = 0; i < static_cast<int>(sr * seconds); ++i) {
            const double t = i / sr;
            const double level = std::fmod(t, 0.5) < 0.02 ? burstDb : floorDb; // a 20 ms burst every half second
            const double x = dbToGain(level) * std::sin(kTwoPi * 997.0 * t);
            peak = std::max(peak, std::abs(x));
            meter.processSample(x, x);
        }
    };
    play(8.0, -30.0, -6.0);
    CHECK(meter.psrDb() == Catch::Approx(-6.0 - meter.shortTermLufs()).margin(0.05));
    CHECK(meter.psrDb() > 10.0);
    play(4.0, -14.0, -14.0);
    INFO("PSR " << meter.psrDb() << ", PLR " << gainToDb(peak) - meter.integratedLufs());
    CHECK(meter.psrDb() == Catch::Approx(0.0).margin(0.1)); // the bursts are over 3 s past
    CHECK(gainToDb(peak) - meter.integratedLufs() > 8.0);
}

TEST_CASE("BarkMaskingAnalyzer and measureAudibleDistortion handle non-finite samples safely", "[dsp][bark]") {
    constexpr double sr = 48000.0;
    const auto ref = makeSine(1000.0, 0.25, 4096, sr);
    auto proc = ref;
    proc[512] = std::numeric_limits<float>::quiet_NaN();
    const auto rep = measureAudibleDistortion(ref.data(), ref.data(), proc.data(), proc.data(), 4096, sr);
    CHECK_FALSE(std::isfinite(rep.totalDistortionDb));
    CHECK_FALSE(std::isfinite(rep.audibleDistortionDb));
    CHECK(rep.maskedFraction == 0.0);

    BarkMaskingAnalyzer ana;
    ana.prepare(sr);
    std::vector<float> left(static_cast<std::size_t>(ana.fftSize()), 0.5f);
    std::vector<float> rightNan(static_cast<std::size_t>(ana.fftSize()), std::numeric_limits<float>::quiet_NaN());
    std::vector<float> rightZero(static_cast<std::size_t>(ana.fftSize()), 0.0f);
    ana.analyzeFrame(left.data(), rightNan.data());
    const auto pNan = ana.bandPower();
    ana.analyzeFrame(left.data(), rightZero.data());
    const auto pZero = ana.bandPower();
    for (std::size_t b = 0; b < kBarkCount; ++b)
        CHECK(pNan[b] == Catch::Approx(pZero[b]));
}
