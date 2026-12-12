// Unit tests for the individual DSP pieces under engine/src.
#include "helpers.h"

#include "feedback_delay.h"
#include "fold.h"
#include "harmonic.h"
#include "ramp_bank.h"
#include "tf/modulators.h"
#include "limiter.h"
#include "squash.h"
#include "tf/feel.h"
#include "vocal_tract.h"
#include "voice.h"
#include "voice_core.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/svf.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <bit>
#include <cmath>
#include <cstdint>
#include <random>

using namespace tf;
using namespace tf::dsp;
using namespace hba::dsp;
using analysis::Signal;

namespace {

bool sameBits(double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }

// Magnitude response in dB of an impulse response, per FFT bin.
Signal magnitudeDb(const Signal& impulse, std::size_t n) {
    std::vector<std::complex<double>> buf(n);
    for (std::size_t i = 0; i < std::min(n, impulse.size()); ++i) buf[i] = impulse[i];
    analysis::fft(buf);
    Signal db(n / 2 + 1);
    for (std::size_t i = 0; i < db.size(); ++i) db[i] = 20.0 * std::log10(std::abs(buf[i]) + 1e-300);
    return db;
}

template <class F>
Signal impulseResponse(std::size_t n, F&& process) {
    Signal y(n);
    for (std::size_t i = 0; i < n; ++i) y[i] = process(i == 0 ? 1.0 : 0.0);
    return y;
}

double bandDeviationDb(const Signal& db, double sampleRate, std::size_t n, double loHz, double hiHz) {
    double worst = 0.0;
    for (std::size_t i = 1; i < db.size(); ++i) {
        const double hz = static_cast<double>(i) * sampleRate / static_cast<double>(n);
        if (hz < loHz || hz > hiHz) continue;
        worst = std::max(worst, std::abs(db[i]));
    }
    return worst;
}

}

TEST_CASE("an LR4 low-pass and high-pass pair sums to a flat all-pass", "[dsp][crossover]") {
    const double fs = GENERATE(44100.0, 48000.0, 96000.0);
    const double hz = GENERATE(40.0, 100.0, 200.0, 2500.0);
    CAPTURE(fs, hz);
    const auto c = butterworth(hz, fs);
    constexpr std::size_t n = 1 << 16;

    Lr4Lowpass lp;
    Lr4Highpass hp;
    const auto sum = impulseResponse(n, [&](double x) { return lp.process(c, x) + hp.process(c, x); });
    CHECK(bandDeviationDb(magnitudeDb(sum, n), fs, n, 10.0, 0.49 * fs) < 0.05);

    Lr4Split split;
    const auto splitSum = impulseResponse(n, [&](double x) {
        double lo, hi;
        split.process(c, x, lo, hi);
        return lo + hi;
    });
    CHECK(bandDeviationDb(magnitudeDb(splitSum, n), fs, n, 10.0, 0.49 * fs) < 0.05);

    // And the pair is really a crossover: -6 dB each at the split frequency.
    Lr4Lowpass lp2;
    const auto lowOnly = impulseResponse(n, [&](double x) { return lp2.process(c, x); });
    const auto db = magnitudeDb(lowOnly, n);
    const auto bin = static_cast<std::size_t>(std::lround(hz * n / fs));
    CHECK(db[bin] == Catch::Approx(-6.02).margin(0.2));
}

TEST_CASE("the SVF band-pass peaks at its frequency with unity gain", "[dsp][svf]") {
    const double fs = GENERATE(48000.0, 192000.0);
    const double hz = GENERATE(100.0, 1000.0, 5000.0, 15000.0);
    const double q = GENERATE(2.0, 20.0);
    CAPTURE(fs, hz, q);
    const auto c = SvfCoefs::make(hz, q, fs);
    constexpr std::size_t n = 1 << 18;
    SvfState s;
    const auto y = impulseResponse(n, [&](double x) { return s.bandpass(c, x); });
    const auto db = magnitudeDb(y, n);
    std::size_t peak = 1;
    for (std::size_t i = 1; i < db.size(); ++i)
        if (db[i] > db[peak]) peak = i;
    const double peakHz = static_cast<double>(peak) * fs / n;
    CHECK(std::abs(peakHz - hz) / hz < 0.005);
    // Gain at exactly `hz` (DTFT of the impulse response, not the nearest bin).
    std::complex<double> h { 0, 0 };
    for (std::size_t i = 0; i < n; ++i) h += y[i] * std::polar(1.0, -2.0 * kPi * hz / fs * static_cast<double>(i));
    CHECK(20 * std::log10(std::abs(h)) == Catch::Approx(0.0).margin(0.01));
}

TEST_CASE("vocal tract modes stay finite, stable, and sub-locked across the 2D X/Y field", "[dsp][tract]") {
    const int factor = GENERATE(2, 4, 8);
    const double fs = 48000.0 * factor;
    CAPTURE(factor);
    std::mt19937 rng(7);
    std::normal_distribution<double> noise(0.0, 0.1);
    Signal in(static_cast<std::size_t>(fs * 0.4));
    for (auto& v : in)
        v = noise(rng);

    for (const auto mode : {VocalTractMode::tube, VocalTractMode::formant, VocalTractMode::cavity}) {
        std::vector<double> levels;
        for (const auto& [x, y] :
             std::array<std::pair<double, double>, 5>{{{0.0, 0.0}, {0.0, 1.0}, {1.0, 0.0}, {1.0, 1.0}, {0.5, 0.5}}}) {
            VocalTractChannel ch;
            ch.prepare(fs);
            ch.update(mode, mode, x, y, -2.0, 0.55, 0, true);
            Signal out(in.size());
            for (std::size_t i = 0; i < in.size(); ++i)
                out[i] = ch.process(mode, mode, 1.0, 1.0, in[i]);
            REQUIRE(test::allFinite(out));
            const auto skip = static_cast<std::size_t>(0.05 * fs);
            levels.push_back(analysis::rmsDb(test::slice(out, skip, out.size())));
        }
        const double lo = *std::min_element(levels.begin(), levels.end());
        const double hi = *std::max_element(levels.begin(), levels.end());
        CHECK(hi - lo <= 14.0);
    }
}

TEST_CASE("stereo tract targets match independent channels during automation and mode crossfades",
          "[engine][dsp][tract]") {
    constexpr double rate = 192000.0;
    constexpr int steps = 16;
    constexpr auto tube = VocalTractMode::tube;
    const auto side = GENERATE(0u, 1u);
    VocalTractChannel shared, independent;
    shared.prepare(rate);
    independent.prepare(rate);

    auto from = tube;
    for (const auto to : {tube, VocalTractMode::formant, tube, VocalTractMode::cavity, tube}) {
        if (from != to) {
            shared.resetMode(to);
            independent.resetMode(to);
        }
        for (int tick = 0; tick < 64; ++tick) {
            const double x = static_cast<double>(tick) / 63.0;
            const double y = 1.0 - x;
            const double size = 16.0 * x - 8.0;
            const double spread = 0.28 * x;
            const int vowel = tick < 32 ? 2 : 4;
            const bool snap = tick == 0 && from == to;
            const auto apply = [&](VocalTractMode mode) {
                const auto pair = stereoTractTargets(mode, x, y, size, spread, y, rate, 5, vowel);
                shared.applyTargets(mode, pair[side], steps, snap);
            };
            apply(to);
            if (from != to)
                apply(from);
            independent.update(from, to, x, y, side == 0 ? size + spread : size - spread, y, steps, snap, 5, vowel);
            for (int i = 0; i < steps; ++i) {
                const double input = 0.25 * std::sin(0.07 * (tick * steps + i));
                const double expected = independent.process(from, to, x, 1.0, input);
                REQUIRE(shared.process(from, to, x, 1.0, input) == expected);
            }
        }
        from = to;
    }
}

TEST_CASE("vocal tract modes remain stable down to 8 kHz and Glottal oscillator has zero DC", "[dsp][tract]") {
    const double fs = 8000.0;
    for (const auto mode : {VocalTractMode::tube, VocalTractMode::formant, VocalTractMode::cavity}) {
        VocalTractChannel ch;
        ch.prepare(fs);
        ch.update(mode, mode, 0.85, 0.90, 12.0, 1.0, 0, true);
        double peak = 0.0;
        for (int i = 0; i < 4000; ++i)
            peak = std::max(peak, std::abs(ch.process(mode, mode, 1.0, 1.0, i == 0 ? 1.0 : 0.0)));
        CHECK(std::isfinite(peak));
        CHECK(peak < 20.0);
    }

    // Glottal pulse must have exact zero DC across all Shape values (open quotient O_q).
    for (const double shp : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        const auto ms = modelShape(shp, 440.0 / 192000.0);
        double sum = 0.0;
        constexpr int kN = 4096;
        for (int i = 0; i < kN; ++i)
            sum += modelSample(VoiceModel::glottal, ms, static_cast<double>(i) / kN, 1.0 / kN);
        CAPTURE(shp);
        CHECK(std::abs(sum / kN) < 1.0e-4);
    }
}

TEST_CASE("each shaper's antiderivative matches the shaper", "[dsp][fold]") {
    const auto type =
        GENERATE(FoldType::fold, FoldType::sine, FoldType::tube, FoldType::buchla, FoldType::clip, FoldType::parabolic,
                 FoldType::asymSoft, FoldType::asymTube, FoldType::wrap, FoldType::rectifier, FoldType::bounce);
    for (double u = -40.0; u <= 40.0; u += 0.0137) {
        if (type == FoldType::wrap && std::abs(std::remainder(u + 1.0, 2.0)) < 1e-4)
            continue;
        if (type == FoldType::rectifier && std::abs(u) < 1e-4)
            continue;
        const double h = 1e-6;
        const double numeric = (shapeAntiderivative(type, u + h) - shapeAntiderivative(type, u - h)) / (2 * h);
        CHECK(numeric == Catch::Approx(shape(type, u)).margin(1e-5));
        CHECK(std::abs(shape(type, u)) <= 1.2);
    }
}

TEST_CASE("the triangle fold is the identity inside +-1 and folds outside", "[dsp][fold]") {
    CHECK(shape(FoldType::fold, 0.5) == Catch::Approx(0.5));
    CHECK(shape(FoldType::fold, 1.0) == Catch::Approx(1.0));
    CHECK(shape(FoldType::fold, 1.5) == Catch::Approx(0.5));
    CHECK(shape(FoldType::fold, 3.0) == Catch::Approx(-1.0));
    CHECK(shape(FoldType::fold, -1.25) == Catch::Approx(-0.75));
}

TEST_CASE("ADAA lowers the aliasing of a hard fold", "[dsp][fold]") {
    // A 1.2 kHz sine folded hard (gain 12) at 96 kHz: compare the inharmonic
    // energy below 20 kHz with and without antiderivative anti-aliasing.
    const double fs = 96000.0, f = 1234.5;
    constexpr std::size_t n = 1 << 16;
    Signal naive(n), smooth(n);
    Folder folder;
    folder.prepare(fs);
    DcBlocker dc;
    dc.prepare(10.0, fs);
    for (std::size_t i = 0; i < n + 4096; ++i) {
        const double x = std::sin(2 * kPi * f * static_cast<double>(i) / fs);
        const double a = folder.process(x, 12.0, 0.1, 1.0, FoldType::fold, FoldType::fold, 1.0);
        const double b = dc.process(shape(FoldType::fold, 12.0 * x + 0.1));
        if (i >= 4096) {
            smooth[i - 4096] = a;
            naive[i - 4096] = b;
        }
    }
    const auto inharmonicDb = [&](const Signal& y) {
        const auto p = analysis::powerSpectrum(y.data(), n, analysis::blackmanHarris(n));
        double harmonic = 0, other = 0;
        for (std::size_t i = 1; i < p.size(); ++i) {
            const double hz = static_cast<double>(i) * fs / n;
            if (hz > 20000.0) break;
            const double k = std::round(hz / f);
            (std::abs(hz - k * f) < 6.0 * fs / n && k >= 1 ? harmonic : other) += p[i];
        }
        return 10 * std::log10(other / harmonic);
    };
    const double a = inharmonicDb(smooth), b = inharmonicDb(naive);
    INFO("ADAA " << a << " dB, naive " << b << " dB");
    CHECK(a < b - 12.0);
}

TEST_CASE("the decimator keeps the audio band and rejects images", "[dsp][decimator]") {
    const int factor = GENERATE(2, 4, 8, 16);
    CAPTURE(factor);
    const double fs = 44100.0, fo = fs * factor;
    Decimator d;
    d.prepare(factor);

    const auto levelDb = [&](double hz) {
        d.reset();
        std::array<float, kMaxOversampling> buf {};
        Signal y;
        long long q = 0;
        for (int n = 0; n < 16384; ++n) {
            for (int j = 0; j < factor; ++j, ++q)
                buf[static_cast<std::size_t>(j)] = static_cast<float>(std::sin(2 * kPi * hz * static_cast<double>(q) / fo));
            y.push_back(d.process(buf.data()));
        }
        return analysis::rmsDb(test::slice(y, 4096, y.size())) + 3.0103;  // relative to a full-scale sine
    };
    // Pass band flat to 20 kHz.
    for (double hz : { 50.0, 1000.0, 10000.0, 19000.0 }) CHECK(std::abs(levelDb(hz)) < 0.01);
    // Anything that would alias into 0..20 kHz is at least 120 dB down (float noise floor ~ -130 dB).
    for (double alias : { 1000.0, 7000.0, 19000.0 })
        for (int k = 1; k < factor; ++k)
            for (double hz : { k * fs - alias, k * fs + alias })
                if (hz < fo / 2) {
                    CAPTURE(hz);
                    CHECK(levelDb(hz) < -120.0);
                }
}

TEST_CASE("modulator shapes", "[dsp][lanes]") {
    CHECK(modShapeValue(ModShape::sine, 0.25, 0) == Catch::Approx(1.0));
    CHECK(modShapeValue(ModShape::triangle, 0.25, 0) == Catch::Approx(1.0));
    CHECK(modShapeValue(ModShape::triangle, 0.75, 0) == Catch::Approx(-1.0));
    CHECK(modShapeValue(ModShape::triangle, 0.1, 0) == Catch::Approx(0.4));
    CHECK(modShapeValue(ModShape::rampUp, 0.0, 0) == Catch::Approx(-1.0));
    CHECK(modShapeValue(ModShape::rampDown, 0.0, 0) == Catch::Approx(1.0));
    CHECK(modShapeValue(ModShape::square, 0.2, 0) == 1.0);
    CHECK(modShapeValue(ModShape::square, 0.7, 0) == -1.0);
    for (int lane = 0; lane < kModCount; ++lane) {
        double sum = 0;
        for (int step = 0; step < kLaneStepsPerCycle; ++step) {
            const double v = modShapeValue(ModShape::steps, (step + 0.5) / kLaneStepsPerCycle, lane);
            CHECK(v >= -1.0);
            CHECK(v <= 1.0);
            CHECK(v == laneStepValue(lane, step));
            sum += std::abs(v);
        }
        CHECK(sum > 0.5);  // not all zero
    }
    CHECK(laneStepValue(0, 0) != laneStepValue(1, 0));
}

TEST_CASE("lane phase follows the host position", "[dsp][lanes]") {
    // 1/4 lane (index 5) with a 90 degree offset.
    CHECK(lanePhase(0.0, hba::dsp::kLaneRateQuarters[5], 90.0) == Catch::Approx(0.25));
    CHECK(lanePhase(2.5, hba::dsp::kLaneRateQuarters[5], 0.0) == Catch::Approx(0.5));
    CHECK(lanePhase(-0.25, hba::dsp::kLaneRateQuarters[5], 0.0) == Catch::Approx(0.75));
    // 8 bars = 32 quarters.
    CHECK(lanePhase(16.0, hba::dsp::kLaneRateQuarters[0], 0.0) == Catch::Approx(0.5));
}

TEST_CASE("glide is linear in pitch over its time", "[dsp][voice]") {
    Glide g;
    g.jump(40);
    g.glideTo(52, 1000.0);
    CHECK(g.advance(500.0) == Catch::Approx(46.0));
    CHECK(g.advance(499.0) == Catch::Approx(51.988));
    CHECK(g.advance(10.0) == Catch::Approx(52.0));
    g.glideTo(40, 0.0);
    CHECK(g.current() == 40.0);
}

TEST_CASE("the gate ramps 2 ms up, 30 ms down and fades in 1 ms", "[dsp][voice]") {
    Gate g;
    g.prepare(48000.0);
    g.open();
    int n = 0;
    while (g.value() < 1.0) {
        g.step();
        ++n;
    }
    CHECK(std::abs(n - 96) <= 1);
    g.close();
    n = 0;
    while (g.value() > 0.0) {
        g.step();
        ++n;
    }
    CHECK(std::abs(n - 1440) <= 1);
    g.open();
    for (int i = 0; i < 200; ++i) g.step();
    g.fade();
    n = 0;
    bool done = false;
    double first = -1.0, last = 1.0;
    while (!done) {
        done = g.step();
        if (first < 0.0)
            first = g.value();
        if (!done)
            last = g.value();
        ++n;
    }
    CHECK(std::abs(n - 48) <= 1);
    // A raised cosine: it leaves full level and lands on zero with no slope (a linear
    // ramp would move 1/48 on its first and last steps).
    CHECK(first > 0.998);
    CHECK(last < 0.002);
}

TEST_CASE("Punch falls exponentially to 1 % of its throw over Punch time", "[dsp][voice]") {
    PitchPunch punch;
    punch.prepare(48000.0);
    for (const double ms : {5.0, 32.0, 180.0}) {
        CAPTURE(ms);
        punch.trigger(1.0);
        const double samples = ms * 48.0;
        punch.advance(samples / 2.0, ms);
        CHECK(punch.value() == Catch::Approx(0.1).epsilon(1e-6));
        punch.advance(samples / 2.0, ms);
        CHECK(punch.value() == Catch::Approx(0.01).epsilon(1e-6));
    }
}

TEST_CASE("squash at 0 is flat", "[dsp][squash]") {
    const double fs = GENERATE(44100.0, 48000.0, 96000.0);
    Squash s;
    s.prepare(fs);
    constexpr std::size_t n = 1 << 16;
    const auto y = impulseResponse(n, [&](double x) {
        double l = x, r = x;
        s.process(l, r, 0.0);
        return l;
    });
    CHECK(bandDeviationDb(magnitudeDb(y, n), fs, n, 10.0, 0.49 * fs) < 0.05);
}

TEST_CASE("squash compresses loud bands and lifts quiet ones", "[dsp][squash]") {
    CHECK(SquashCurve::gainDb(-5.0, 1.0) < -20.0);
    CHECK(SquashCurve::gainDb(-60.0, 1.0) > 6.0);
    CHECK(SquashCurve::gainDb(-200.0, 1.0) == 0.0);
    CHECK(SquashCurve::gainDb(-5.0, 0.0) == 0.0);
}

TEST_CASE("the LEVEL picture is Squash's transfer for a band at its operating point", "[dsp][squash][truth]") {
    // A sine in the middle band (1 kHz) held at L: the gain that band applies is the static curve the Output
    // page draws, and with the make-up the engine reports the band comes out at
    // tf::feel::squashNetDb(L, amount, make-up). (A pure tone also leaks through the crossovers' skirts
    // into the other two bands, which Squash lifts on their own, so the tone as a whole reads up to
    // ~4 dB louder than its band at amount 1: the picture is one band's transfer, as it says.)
    const double fs = 48000.0;
    const double amount = GENERATE(0.3, 0.6, 1.0);
    const double level = GENERATE(-6.0, -18.0, -30.0, -45.0, -60.0);
    CAPTURE(amount, level);
    Squash s;
    s.prepare(fs);
    const double a = std::sqrt(2.0) * std::pow(10.0, level / 20.0); // RMS `level`
    double band = 0.0;
    int count = 0;
    for (int i = 0; i < static_cast<int>(3.0 * fs); ++i) {
        double l = a * std::sin(2.0 * kPi * 1000.0 * i / fs), r = l;
        s.process(l, r, amount);
        if (i >= static_cast<int>(2.5 * fs)) {
            band += s.bandGainDb(1);
            ++count;
        }
    }
    band /= count;
    // The band's level at 1 kHz is the sine's, less the LR4 low-pass at 2.5 kHz on it (0.11 dB).
    const double inBand = level + 20.0 * std::log10(1.0 / (1.0 + std::pow(1000.0 / 2500.0, 4.0)));
    std::printf("[squash truth] amount %.1f at %+.0f dB: band gain %+.2f (curve %+.2f), drawn out %+.2f\n", amount,
                level, band, feel::squashGainDb(inBand, amount), feel::squashNetDb(inBand, amount, s.makeupDb()));
    CHECK(band == Catch::Approx(feel::squashGainDb(inBand, amount)).margin(0.05));
}

TEST_CASE("squash make-up never lowers the level, loud or quiet", "[dsp][squash]") {
    // A loud and a quiet two-tone through Squash at increasing amounts: the
    // output RMS never drops as the amount rises.
    const double fs = 48000.0;
    for (double level : { 0.9, 0.003 }) {
        CAPTURE(level);
        double previous = -1e9;
        for (double amount : { 0.0, 0.25, 0.5, 0.75, 1.0 }) {
            Squash s;
            s.prepare(fs);
            Signal out;
            for (int i = 0; i < 96000; ++i) {
                const double t = i / fs;
                double l = level * (0.7 * std::sin(2 * kPi * 330 * t) + 0.3 * std::sin(2 * kPi * 3300 * t));
                double r = l;
                s.process(l, r, amount);
                if (i >= 48000) out.push_back(l);
            }
            const double db = analysis::rmsDb(out);
            INFO("amount " << amount << ": " << db << " dB");
            CHECK(db >= previous - 0.05);
            CHECK(std::isfinite(db));
            previous = db;
        }
    }
}

TEST_CASE("the limiter holds a hot signal under the ceiling, true peak included", "[dsp][limiter]") {
    const double ceilingDb = GENERATE(-0.3, -6.0);
    const double fs = 48000.0;
    Limiter lim;
    lim.prepare(fs);
    CHECK(lim.latency() == 72 - 1 + TruePeakDetector::kDelay);
    std::mt19937 rng(3);
    std::normal_distribution<double> noise(0.0, 1.0);
    Signal outL;
    const double ceiling = std::pow(10.0, ceilingDb / 20.0);
    for (int i = 0; i < 96000; ++i) {
        // Bursts of loud tones near Nyquist (strong inter-sample peaks) and noise.
        const double t = i / fs;
        const double burst = (i / 4800) % 2 == 0 ? 4.0 : 0.3;
        double l = burst * (std::sin(2 * kPi * 11025.0 * 1.003 * t + 0.4) + 0.2 * noise(rng));
        double r = 0.5 * l;
        std::array<double, 2> taps { 0, 0 };
        lim.process(l, r, taps, ceiling, 1.0);
        outL.push_back(l);
    }
    const double tp = analysis::truePeak4x(outL);
    INFO("true peak " << analysis::toDb(tp) << " dBFS, ceiling " << ceilingDb);
    CHECK(analysis::toDb(tp) <= ceilingDb + 0.1);
}

TEST_CASE("the limiter's delay is the same whether it limits or not", "[dsp][limiter]") {
    Limiter on, off;
    on.prepare(48000.0);
    off.prepare(48000.0);
    for (int i = 0; i < 1000; ++i) {
        double l1 = i == 500 ? 0.5 : 0.0, r1 = 0, l2 = l1, r2 = 0;
        std::array<double, 2> t1 { 0, 0 }, t2 { 0, 0 };
        on.process(l1, r1, t1, 1.0, 1.0);
        off.process(l2, r2, t2, 1.0, 0.0);
        CHECK(l1 == l2);
        if (i == 500 + on.latency()) CHECK(l1 == 0.5);
    }
}

TEST_CASE("the soft clip is transparent below its knee and bounded above", "[dsp][limiter]") {
    CHECK(softClip(0.5) == 0.5);
    CHECK(softClip(-0.8) == -0.8);
    CHECK(softClip(0.9) < 0.9);
    CHECK(softClip(100.0) <= 1.0);
    CHECK(softClip(-100.0) >= -1.0);
    // Continuous slope at the knee.
    const double h = 1e-7;
    CHECK((softClip(kSoftClipKnee + h) - softClip(kSoftClipKnee)) / h == Catch::Approx(1.0).margin(1e-4));
}

TEST_CASE("the feedback delay interpolates fractional delays", "[dsp][feedback]") {
    FeedbackDelay d;
    d.prepare(1000);
    // A ramp makes Lagrange interpolation exact.
    for (int i = 0; i < 200; ++i) d.write(static_cast<float>(i));
    // Most recent write (199) is delay 1.
    CHECK(d.read(1.0 + 1.0) == Catch::Approx(198.0));
    CHECK(d.read(10.25) == Catch::Approx(199.0 - 9.25));
    CHECK(d.read(57.5) == Catch::Approx(199.0 - 56.5));
    d.clear();
    CHECK(d.read(10.0) == 0.0);
}

TEST_CASE("Folder A->B->A switch after crossfade settles stays click-free", "[dsp][fold]") {
    Folder folder;
    folder.prepare(48000.0 * 16.0);
    double prev = 0.0;
    double maxJump = 0.0;
    int sampleIdx = 0;
    const auto run = [&](FoldType from, FoldType to, double mix, int n, bool track) {
        for (int i = 0; i < n; ++i) {
            const double x = 0.65 * std::sin(2.0 * kPi * 220.0 * static_cast<double>(sampleIdx++) / (48000.0 * 16.0));
            const double y = folder.process(x, 6.0, 0.2, 1.0, from, to, mix);
            REQUIRE(std::isfinite(y));
            if (track)
                maxJump = std::max(maxJump, std::abs(y - prev));
            prev = y;
        }
    };
    run(FoldType::fold, FoldType::fold, 1.0, 2048, false);
    run(FoldType::fold, FoldType::tube, 0.5, 256, false);
    run(FoldType::fold, FoldType::tube, 1.0, 2048, false);
    // Switching back to Fold must re-prime Fold instead of using stale state from 2048 samples ago.
    for (int i = 0; i <= 100; ++i)
        run(FoldType::tube, FoldType::fold, static_cast<double>(i) / 100.0, 1, true);
    CHECK(maxJump < 0.05);
}

TEST_CASE("Squash ramping amount to zero has no 1-sample gain pop", "[dsp][squash]") {
    Squash squash;
    squash.prepare(48000.0);
    for (int i = 0; i < 4800; ++i) {
        double l = 0.7 * std::sin(2.0 * kPi * 440.0 * i / 48000.0);
        double r = l;
        squash.process(l, r, 0.8);
    }
    double prevMakeup = squash.makeupDb();
    double maxMakeupStep = 0.0;
    for (int i = 0; i <= 500; ++i) {
        const double amt = 0.8 * (1.0 - static_cast<double>(i) / 500.0);
        double l = 0.7 * std::sin(2.0 * kPi * 440.0 * (4800 + i) / 48000.0);
        double r = l;
        squash.process(l, r, amt);
        const double m = squash.makeupDb();
        maxMakeupStep = std::max(maxMakeupStep, std::abs(m - prevMakeup));
        prevMakeup = m;
    }
    CHECK(squash.makeupDb() == 0.0);
    CHECK(maxMakeupStep < 0.5);
}

TEST_CASE("Stage2Tube preserves saturation headroom and resets DC cleanly", "[dsp][fold]") {
    Stage2Tube tube;
    const double fo = 192000.0;
    tube.prepare(fo);
    constexpr int kSettle = 16384;
    constexpr int kEval = 16384;
    double sumSq = 0.0;
    double sum = 0.0;
    for (int i = 0; i < kSettle + kEval; ++i) {
        const double x = std::sin(2.0 * kPi * 220.0 * static_cast<double>(i) / fo);
        const double y = tube.process(x, 1.0);
        REQUIRE(std::isfinite(y));
        if (i >= kSettle) {
            sumSq += y * y;
            sum += y;
        }
    }
    const double rmsDb = 20.0 * std::log10(std::sqrt(sumSq / kEval));
    const double dc = std::abs(sum / kEval);
    // Unit sine is -3.01 dBFS RMS; warm tube saturation holds near unity instead of collapsing by -9.5 dB.
    CHECK(rmsDb > -5.0);
    CHECK(rmsDb < 0.5);
    CHECK(dc < 0.01);
    CHECK(tube.process(0.42, 0.0) == Catch::Approx(0.42).margin(1e-12));
}

TEST_CASE("Cytomic Butterworth Air high-shelf anchors half-gain at its corner frequency", "[dsp][air]") {
    const double fo = GENERATE(192000.0, 384000.0);
    const double cornerHz = 2800.0;
    const double airA = std::pow(10.0, 9.0 / 40.0); // +9 dB shelf -> +4.5 dB midpoint
    const double gShelf = SvfCoefs::prewarp(cornerHz, fo) * std::sqrt(airA);
    constexpr double kAirK = 1.4142135623730951;
    const auto cAir = SvfCoefs::fromGK(gShelf, kAirK);
    const double a2 = airA * airA;
    SvfState st;
    constexpr std::size_t n = 1 << 16;
    const auto y = impulseResponse(n, [&](double x) {
        double v1 = 0.0, v2 = 0.0;
        st.tick(cAir, x, v1, v2);
        const double hp = x - kAirK * v1 - v2;
        return v2 + airA * kAirK * v1 + a2 * hp;
    });
    const auto gainAt = [&](double hz) {
        std::complex<double> h{0.0, 0.0};
        for (std::size_t i = 0; i < n; ++i)
            h += y[i] * std::polar(1.0, -2.0 * kPi * hz / fo * static_cast<double>(i));
        return 20.0 * std::log10(std::max(std::abs(h), 1e-12));
    };
    CHECK(gainAt(60.0) == Catch::Approx(0.0).margin(0.02));
    CHECK(gainAt(cornerHz) == Catch::Approx(4.5).margin(0.05));
    CHECK(gainAt(18000.0) == Catch::Approx(9.0).margin(0.05));
}

TEST_CASE("a ramp bank moves every value bit for bit as its own Ramp would", "[dsp][ramp]") {
    // The bank is retargeted whole, over periods cut short or run past their end, while single values
    // settle on their own; zeros of both signs must keep their sign.
    constexpr std::size_t n = 7;
    std::mt19937 rng(20261212u);
    std::uniform_real_distribution<double> value(-2.0, 2.0);
    std::uniform_int_distribution<int> steps(0, 20);
    std::uniform_int_distribution<int> die(0, 9);
    const auto draw = [&] {
        const int d = die(rng);
        return d == 0 ? -0.0 : d == 1 ? 0.0 : value(rng);
    };
    RampBank<n> bank;
    std::array<Ramp, n> ramps{};
    for (int period = 0; period < 3000; ++period) {
        std::array<double, n> end{};
        for (auto& e : end)
            e = draw();
        if (die(rng) == 0) {
            bank.snap(end);
            for (std::size_t i = 0; i < n; ++i)
                ramps[i].snap(end[i]);
        } else {
            const int count = steps(rng);
            bank.to(end, count);
            for (std::size_t i = 0; i < n; ++i)
                ramps[i].to(end[i], count);
        }
        const int run = steps(rng) + 1;
        for (int k = 0; k < run; ++k) {
            if (die(rng) == 0) {
                const auto i = static_cast<std::size_t>(die(rng)) % n;
                const double v = draw();
                bank.snap(i, v);
                ramps[i].snap(v);
            }
            bank.next();
            for (auto& r : ramps)
                r.next();
            for (std::size_t i = 0; i < n; ++i) {
                CAPTURE(period, k, i);
                REQUIRE(sameBits(bank.value[i], ramps[i].value));
            }
        }
    }
}

TEST_CASE("the tube with its controls ramped as a bank plays bit for bit as with a Ramp each", "[dsp][tract]") {
    // The reference: the tube's own recursion, its controls stepped by one hba::dsp::Ramp each.
    struct ReferenceTube {
        std::array<Ramp, kTubeJunctions> r{};
        Ramp delay, wallLoss, rLip, invDc;
        std::array<std::array<double, kTubeSections>, kMaxTubeSectionDelay> fwd{}, bwd{};
        std::array<double, kTubeSections> wallLp{};
        double lip = 0.0, wallC = 0.0, lipC = 0.0;
        int wp = 0;
        double process(double x) {
            for (auto& rv : r)
                rv.next();
            delay.next();
            wallLoss.next();
            rLip.next();
            invDc.next();
            const double d = delay.value;
            const int di = static_cast<int>(d);
            const double df = d - static_cast<double>(di);
            constexpr int kMask = kMaxTubeSectionDelay - 1;
            const auto idx0 = static_cast<std::size_t>((wp - di) & kMask);
            const auto idx1 = static_cast<std::size_t>((wp - di - 1) & kMask);
            const double wl = wallLoss.value;
            const double rl = rLip.value;
            std::array<double, kTubeSections> fArr{}, bArr{};
            for (std::size_t s = 0; s < kTubeSections; ++s) {
                const double fRaw = (1.0 - df) * fwd[idx0][s] + df * fwd[idx1][s];
                const double bRaw = (1.0 - df) * bwd[idx0][s] + df * bwd[idx1][s];
                wallLp[s] += wallC * (fRaw - wallLp[s]);
                fArr[s] = wl * (0.72 * fRaw + 0.28 * wallLp[s]);
                bArr[s] = wl * bRaw;
            }
            std::array<double, kTubeSections> fNext{}, bNext{};
            fNext[0] = x + kTubeGlottisReflection * bArr[0];
            for (std::size_t i = 0; i < kTubeJunctions; ++i) {
                const double w = r[i].value * (fArr[i] - bArr[i + 1]);
                fNext[i + 1] = fArr[i] + w;
                bNext[i] = bArr[i + 1] + w;
            }
            bNext[kTubeSections - 1] = rl * fArr[kTubeSections - 1];
            const double outRaw = (1.0 - rl) * fArr[kTubeSections - 1] * invDc.value;
            lip += lipC * (outRaw - lip);
            fwd[static_cast<std::size_t>(wp)] = fNext;
            bwd[static_cast<std::size_t>(wp)] = bNext;
            wp = (wp + 1) & kMask;
            return lip;
        }
    };
    const double fo = 192000.0;
    KellyLochbaumTube tube;
    tube.prepare(fo);
    ReferenceTube ref;
    ref.wallC = tubeOnePoleCoef(kTubeWallLpHz, fo);
    ref.lipC = tubeOnePoleCoef(kTubeLipLpHz, fo);
    std::mt19937 rng(7u);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    double phase = 0.0;
    for (int period = 0; period < 600; ++period) {
        const auto t = VocalTractTargets::compute(VocalTractMode::tube, unit(rng), unit(rng), 24.0 * unit(rng) - 12.0,
                                                  unit(rng), fo, period % 6, (period / 6) % 6);
        const double delay = std::clamp(t.tubeDelay, 1.0, static_cast<double>(kMaxTubeSectionDelay - 2));
        const bool snap = period == 0 || period % 97 == 0;
        const int steps = period % 13 == 0 ? 0 : 16;
        if (snap)
            tube.snap(t.tubeR, t.tubeDelay, t.tubeWallLoss, t.tubeRLip, t.tubeInvDc);
        else
            tube.setTarget(t.tubeR, t.tubeDelay, t.tubeWallLoss, t.tubeRLip, t.tubeInvDc, steps);
        const auto set = [&](Ramp& r, double v) {
            if (snap)
                r.snap(v);
            else
                r.to(v, steps);
        };
        for (std::size_t i = 0; i < kTubeJunctions; ++i)
            set(ref.r[i], t.tubeR[i]);
        set(ref.delay, delay);
        set(ref.wallLoss, t.tubeWallLoss);
        set(ref.rLip, t.tubeRLip);
        set(ref.invDc, t.tubeInvDc);
        // A period cut short by the next control point as often as one that runs out.
        const int run = period % 3 == 0 ? 11 : 16;
        for (int k = 0; k < run; ++k) {
            phase += 55.0 / fo;
            const double x = std::sin(kTwoPi * phase) + 0.25 * (unit(rng) - 0.5);
            CAPTURE(period, k);
            REQUIRE(sameBits(tube.process(x), ref.process(x)));
        }
    }
}

TEST_CASE("Sculpt plays the same when only the coefficients its modes read are made", "[dsp][sculpt]") {
    // Reference: every band below the count made every sample. Under test: only what this sample's
    // modes read. Modes switch with a crossfade, bands fade in and out, the count and depth move.
    const double fo = 192000.0;
    SculptCoefs every, read;
    std::array<SculptChannel, 2> everyCh, readCh; // the current mode's slot and the one fading out
    for (auto* ch : {&everyCh, &readCh})
        for (auto& c : *ch)
            c.prepare(fo);
    std::mt19937 rng(3u);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    std::uniform_int_distribution<int> die(0, 5);
    auto cur = SculptMode::bell, prev = SculptMode::bell;
    double xfade = 1.0;
    std::size_t slot = 0;
    double phase = 0.0;
    for (int period = 0; period < 3000; ++period) {
        if (die(rng) == 0) {
            const auto next = static_cast<SculptMode>(die(rng) % 4);
            if (next != cur) {
                prev = cur;
                cur = next;
                slot ^= 1;
                everyCh[slot].reset();
                readCh[slot].reset();
                xfade = 0.0;
            }
        }
        const int steps = period % 23 == 0 ? 0 : 16;
        const int count = 1 + die(rng);
        const double depth = die(rng) == 0 ? 0.0 : 2.0 * unit(rng) - 1.0;
        const double res = unit(rng);
        const double comb = 40.0 + 400.0 * unit(rng);
        for (auto* c : {&every, &read}) {
            c->setSpecial(count, depth, res, comb, steps);
        }
        for (int band = 0; band < kSculptMaxBands; ++band) {
            const double g = 0.01 + unit(rng);
            const double k = 0.05 + 2.0 * unit(rng);
            const int d = die(rng);
            const double m = d < 2 ? 0.0 : d == 2 ? -0.5 * unit(rng) : unit(rng);
            every.setTarget(band, g, k, m, steps);
            read.setTarget(band, g, k, m, steps);
        }
        for (int n = 0; n < 16; ++n) {
            if (xfade < 1.0) {
                xfade = std::min(1.0, xfade + 1.0 / 40.0);
                if (xfade >= 1.0)
                    prev = cur;
            }
            every.advance(true);
            read.advance(SculptCoefs::readsEveryBand(cur) || (xfade < 1.0 && SculptCoefs::readsEveryBand(prev)));
            phase += 110.0 / fo;
            const double x = std::sin(kTwoPi * phase) + 0.3 * (unit(rng) - 0.5);
            CAPTURE(period, n, static_cast<int>(cur), static_cast<int>(prev));
            REQUIRE(sameBits(everyCh[slot].process(every, x, cur), readCh[slot].process(read, x, cur)));
            if (xfade < 1.0)
                REQUIRE(sameBits(everyCh[slot ^ 1].process(every, x, prev), readCh[slot ^ 1].process(read, x, prev)));
        }
    }
}
