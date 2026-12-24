// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Truth tests: the engine's own objects, measured with sines (hba/dsp/probe.h) and impulses, against the formulas the
// editor draws (pv/resonator.h). Each states its tolerance; the worst case seen is noted where it is not the
// tolerance itself.
#include "pv/banks.h"
#include "pv/engine.h"
#include "pv/resonator.h"

#include <hba/dsp/biquad.h>
#include <hba/dsp/control.h>
#include <hba/dsp/random.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/probe.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/transient_split.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <memory>
#include <numbers>
#include <vector>

using Catch::Approx;
using namespace pv;
namespace probe = hba::dsp::probe;

namespace {

Voices fm9Voices(double fs, double detune = 8.0) {
    std::array<int, kMaxVoices> notes{};
    const int n = chordNotes(defaultChords()[0], 0, notes);
    return chordVoices(notes, n, 0.0, Tuning::equal, detune, fs);
}

double db(std::complex<double> h) { return probe::toDb(std::abs(h)); }

// The phase difference in degrees, wrapped to -180..180.
double phaseDiff(std::complex<double> a, std::complex<double> b) {
    double d = (std::arg(a) - std::arg(b)) * 180.0 / std::numbers::pi;
    while (d > 180.0)
        d -= 360.0;
    while (d < -180.0)
        d += 360.0;
    return d;
}

} // namespace

TEST_CASE("The Lattice plays the response the editor draws: every mode's band-pass, summed, each side",
          "[engine][truth]") {
    // Tolerance 0.05 dB and 0.5 degrees wherever the response is above -60 dB of its peak; worst seen 0.003 dB.
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        const Voices voices = fm9Voices(fs);
        LatticeShape shape;
        shape.decayMs = 250.0; // short, so the ring has died away in about a second
        shape.partials = 6.0;
        shape.width = 0.8;
        shape.series = Series::harmonic;
        ModeTable modes;
        buildModes(voices, shape, fs, modes);

        auto bank = std::make_unique<ModalBank>();
        bank->prepare(fs);
        bank->setModes(modes, 1);
        std::vector<double> probes;
        for (int v = 0; v < voices.count; ++v)
            for (int n = 1; n <= 3; ++n) {
                const double hz = voices.voice[static_cast<std::size_t>(v)].hz * n;
                probes.push_back(hz);          // on a mode
                probes.push_back(hz * 1.0123); // on its skirt
            }
        probes.push_back(1000.0);
        probes.push_back(9000.0);
        double peak = 0.0;
        for (double hz : probes) {
            std::complex<double> l, r;
            latticeResponse(modes, hz, fs, l, r);
            peak = std::max(peak, std::max(std::abs(l), std::abs(r)));
        }
        // One impulse reads both sides at every probe.
        constexpr double kImpulseLimit = 10.0;
        const auto sides = probe::impulseResponses(
            [&](double x) {
                double ol = 0.0, orr = 0.0;
                bank->process(x, ol, orr);
                return std::array<double, 2>{ol, orr};
            },
            fs, kImpulseLimit);
        {
            INFO("fs " << fs << " still rings after " << kImpulseLimit
                       << " s: raise kImpulseLimit, or measure this setting with sines");
            REQUIRE(sides[0].diedAway);
        }
        for (double hz : probes) {
            std::complex<double> l, r;
            latticeResponse(modes, hz, fs, l, r);
            for (int side = 0; side < 2; ++side) {
                const auto measured = sides[static_cast<std::size_t>(side)].responseAt(hz);
                const auto drawn = side == 0 ? l : r;
                if (std::abs(drawn) < peak * 1.0e-3)
                    continue;
                INFO("fs " << fs << " hz " << hz << " side " << side);
                CHECK(db(measured) == Approx(db(drawn)).margin(0.05));
                CHECK(phaseDiff(measured, drawn) == Approx(0.0).margin(0.5));
            }
        }
    }
}

TEST_CASE("A Lattice mode rings for exactly its T60", "[engine][truth]") {
    // Tolerance 1% of the T60 (the -60 dB point found from the decay's slope, read from each window's peak). Rings of
    // at least twenty cycles: a lower-Q mode's ring is not a clean exponential sine over a two-period window (its
    // poles are checked exactly in the core tests).
    for (double fs : {44100.0, 96000.0})
        for (double t60 : {0.08, 0.6, 3.0})
            for (double hz : {110.0, 1500.0, 9000.0}) {
                if (t60 * hz < 20.0)
                    continue;
                ModeTable modes;
                modes.count = 1;
                auto& m = modes.mode[0];
                m.hz = hz;
                m.g = std::tan(std::numbers::pi * hz / fs);
                m.k = m.kOut = svfKForT60(hz, t60, fs);
                m.gainL = m.gainR = 1.0;
                ModalBank bank;
                bank.prepare(fs);
                bank.setModes(modes, 1);
                // The envelope's level at t1 and t2 after an impulse: a straight line in dB.
                const auto envelopeAt = [&](double seconds) {
                    const auto n = static_cast<long>(seconds * fs);
                    return n;
                };
                const long n1 = envelopeAt(t60 * 0.1), n2 = envelopeAt(t60 * 0.6);
                const long period = static_cast<long>(std::ceil(fs / hz)) * 2;
                double peak1 = 0.0, peak2 = 0.0;
                for (long i = 0; i < n2 + period; ++i) {
                    double l = 0.0, r = 0.0;
                    bank.process(i == 0 ? 1.0 : 0.0, l, r);
                    if (i >= n1 && i < n1 + period)
                        peak1 = std::max(peak1, std::abs(l));
                    if (i >= n2 && i < n2 + period)
                        peak2 = std::max(peak2, std::abs(l));
                }
                const double slope = (probe::toDb(peak2) - probe::toDb(peak1)) / (static_cast<double>(n2 - n1) / fs);
                INFO("fs " << fs << " t60 " << t60 << " hz " << hz);
                CHECK(-60.0 / slope == Approx(t60).epsilon(0.01));
            }
}

TEST_CASE("The Comb plays the response the editor draws, in tune and ringing its T60", "[engine][truth]") {
    // Small signal (the loop's soft clip is linear below its knee): tolerance 0.1 dB above -40 dB of the peak
    // (the loop is sharply resonant: a 1e-4 relative error in a coefficient moves a peak's top by hundredths of a dB);
    // the fundamental within 1 cent of the note.
    for (double fs : {48000.0, 96000.0}) {
        const Voices voices = fm9Voices(fs, 0.0);
        LatticeShape shape;
        shape.decayMs = 400.0;
        shape.damp = 0.4;
        shape.width = 0.5;
        CombTable table;
        buildCombs(voices, shape, fs, table);
        // One voice at a time, so its peak is found unambiguously.
        for (int v = 0; v < voices.count; ++v) {
            CombTable one;
            one.count = 1;
            one.voice[0] = table.voice[static_cast<std::size_t>(v)];
            const double f0 = voices.voice[static_cast<std::size_t>(v)].hz;
            // The loop rings its T60 at the note.
            CHECK(one.voice[0].loop.t60 == Approx(modeT60Seconds(f0, shape.decayMs, shape.damp)).epsilon(1.0e-6));
            auto bank = std::make_unique<CombBank>();
            bank->prepare(fs);
            double peakDrawn = 0.0;
            for (double hz : {f0, f0 * 1.5, f0 * 2.0, f0 * 3.0}) {
                std::complex<double> l, r;
                combBankResponse(one, hz, fs, l, r);
                peakDrawn = std::max(peakDrawn, std::abs(l));
            }
            for (double hz : {f0, f0 * 1.004, f0 * 1.5, f0 * 2.0, f0 * 2.5, f0 * 3.0}) {
                std::complex<double> l, r;
                combBankResponse(one, hz, fs, l, r);
                if (std::abs(l) < peakDrawn * 0.01)
                    continue;
                bank->reset();
                bank->set(one, 1.0, 1);
                const auto measured = probe::responseAt(
                    [&](double x) {
                        double ol = 0.0, orr = 0.0;
                        bank->process(1.0e-3 * x, ol, orr);
                        return ol * 1.0e3;
                    },
                    hz, fs, 3.0, 64);
                INFO("fs " << fs << " voice " << v << " hz " << hz);
                CHECK(db(measured) == Approx(db(l)).margin(0.1));
            }
            // In tune: the response's peak near the note is within a cent of it.
            double bestHz = f0, best = 0.0;
            for (double cents = -20.0; cents <= 20.0; cents += 0.25) {
                const double hz = f0 * std::exp2(cents / 1200.0);
                std::complex<double> l, r;
                combBankResponse(one, hz, fs, l, r);
                if (std::abs(l) > best) {
                    best = std::abs(l);
                    bestHz = hz;
                }
            }
            CHECK(std::abs(1200.0 * std::log2(bestHz / f0)) <= 1.0);
        }
    }
}

TEST_CASE("The Comb's loop is in tune, peaks at its note and stays below one everywhere", "[engine][truth]") {
    // Every note from the lowest a chord plays to the top of the range, every Damp, Decays down to the shortest and up
    // to Freeze's: the loop's gain, read on a log grid and at every harmonic, stays below one, and no frequency keeps
    // more of its level per round trip than the note does, past the share the high-pass's floor allows (1.085 seen).
    // In tune: the loop's phase at the note within 1e-6 rad of a whole period, where the delay fits the buffer.
    for (double fs : {44100.0, 48000.0, 96000.0, 192000.0})
        for (int i = 0; i < 40; ++i) {
            const double note = 24.0 * std::pow(0.35 * fs / 24.0, static_cast<double>(i) / 39.0);
            for (double damp : {0.0, 0.25, 0.5, 0.75, 1.0}) {
                const CombLoop tuning = combTuning(note, damp, fs);
                INFO("fs " << fs << " note " << note << " damp " << damp << " high-pass " << tuning.highPassHz);
                if (tuning.delay < 8180.0)
                    CHECK(std::abs(std::arg(combLoopFilter(tuning, note, fs))) < 1.0e-6);
                double widest = 0.0;
                const auto read = [&](double hz) {
                    widest = std::max(widest, std::abs(combLoopFilter(tuning, hz, fs)));
                };
                for (int k = 0; k < 4000; ++k)
                    read(0.5 * std::pow(0.4999 * fs / 0.5, static_cast<double>(k) / 3999.0));
                for (int h = 1; h <= 256 && h * note < 0.5 * fs; ++h)
                    read(h * note);
                for (double t60 : {0.03, 1.2, 12.0, kFreezeT60Seconds}) {
                    CombLoop loop = tuning;
                    setCombDecay(loop, t60);
                    const double atNote = loop.feedback * loop.gainAtNote;
                    const double peak = loop.feedback * widest;
                    INFO("t60 " << t60 << ": the loop's gain " << atNote << " at the note, " << peak << " at most");
                    CHECK(peak < 1.0);
                    CHECK(std::log(peak) <= std::log(atNote) / 1.1);
                }
            }
        }
}

TEST_CASE("A Comb voice rings its note's T60, and a low note at the longest Decay dies away", "[engine][truth]") {
    // Excited by twenty periods of the note (an impulse would ring every harmonic, and the top ones, which the
    // interpolation and the damping shorten, would steepen the start), the decay's slope between 0.1 and 0.6 of the
    // T60 after it (each window's peak over two periods): within 2% of the T60 (1e-4 seen).
    for (double fs : {44100.0, 96000.0})
        for (double t60 : {1.0, 3.0})
            for (double hz : {110.0, 1500.0, 6000.0})
                for (double damp : {0.0, 0.6}) {
                    CombTable one;
                    one.count = 1;
                    one.voice[0].loop = combLoop(hz, t60, damp, fs);
                    one.voice[0].gainL = one.voice[0].gainR = 1.0;
                    auto bank = std::make_unique<CombBank>();
                    bank->prepare(fs);
                    bank->set(one, 1.0, 1);
                    const auto burst = static_cast<long>(std::round(20.0 * fs / hz));
                    const long n1 = burst + static_cast<long>(t60 * 0.1 * fs);
                    const long n2 = burst + static_cast<long>(t60 * 0.6 * fs);
                    const long period = static_cast<long>(std::ceil(fs / hz)) * 2;
                    double peak1 = 0.0, peak2 = 0.0;
                    for (long i = 0; i < n2 + period; ++i) {
                        const double t = static_cast<double>(i);
                        const double hann =
                            0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * t / static_cast<double>(burst - 1));
                        const double x =
                            i < burst ? 1.0e-3 * std::sin(2.0 * std::numbers::pi * hz * t / fs) * hann : 0.0;
                        double l = 0.0, r = 0.0;
                        bank->process(x, l, r);
                        if (i >= n1 && i < n1 + period)
                            peak1 = std::max(peak1, std::abs(l));
                        if (i >= n2 && i < n2 + period)
                            peak2 = std::max(peak2, std::abs(l));
                    }
                    const double slope =
                        (probe::toDb(peak2) - probe::toDb(peak1)) / (static_cast<double>(n2 - n1) / fs);
                    INFO("fs " << fs << " t60 " << t60 << " hz " << hz << " damp " << damp);
                    CHECK(-60.0 / slope == Approx(t60).epsilon(0.02));
                }

    // The lowest notes at Decay's top and no damping, where the loop's feedback is highest: it never rises past its
    // first second's peak, second by second it falls (within 1 dB, for the beating of its modes), and by Decay it is
    // 60 dB down from its start (57 allowed for the windows' ripple).
    constexpr double fs = 48000.0;
    const double decaySeconds = 0.001 * static_cast<double>(spec(ParamId::decay).max);
    for (double hz : {24.0, 41.2})
        for (double damp : {0.0, 1.0}) {
            CombTable one;
            one.count = 1;
            one.voice[0].loop = combLoop(hz, modeT60Seconds(hz, 1000.0 * decaySeconds, damp), damp, fs);
            one.voice[0].gainL = one.voice[0].gainR = 1.0;
            auto bank = std::make_unique<CombBank>();
            bank->prepare(fs);
            bank->set(one, 1.0, 1);
            const auto second = static_cast<long>(fs);
            const auto seconds = static_cast<int>(std::ceil(decaySeconds)) + 1;
            std::vector<double> peaks(static_cast<std::size_t>(seconds), 0.0);
            for (long n = 0; n < seconds * second; ++n) {
                double l = 0.0, r = 0.0;
                bank->process(n == 0 ? 0.1 : 0.0, l, r);
                auto& peak = peaks[static_cast<std::size_t>(n / second)];
                peak = std::max(peak, std::abs(l));
            }
            INFO(hz << " Hz, damp " << damp << ": peak " << peaks.front() << " in the first second, "
                    << peaks[static_cast<std::size_t>(seconds - 2)] << " after Decay (" << 1000.0 * decaySeconds
                    << " ms)");
            CHECK(*std::max_element(peaks.begin(), peaks.end()) == peaks.front());
            for (int s = 2; s < seconds; ++s)
                CHECK(peaks[static_cast<std::size_t>(s)] <= 1.12 * peaks[static_cast<std::size_t>(s - 1)]);
            CHECK(probe::toDb(peaks[static_cast<std::size_t>(seconds - 1)] / peaks.front()) <= -57.0);
        }
}

TEST_CASE("The sub crossover is the LR4 pair drawn, and the two bands sum to an all-pass", "[engine][truth]") {
    // Tolerance 0.05 dB and 0.5 degrees from 20 Hz to 18 kHz, crossover 40..300 Hz, at 44.1, 48 and 192 kHz.
    for (double fs : {44100.0, 48000.0, 192000.0})
        for (double fc : {40.0, 110.0, 300.0})
            for (double hz : {20.0, 55.0, 110.0, 250.0, 1000.0, 6000.0, 18000.0}) {
                const auto c = hba::dsp::butterworth(fc, fs);
                for (int band = 0; band < 2; ++band) {
                    hba::dsp::Lr4Split split;
                    const auto measured = probe::responseAt(
                        [&](double x) {
                            double lo = 0.0, hi = 0.0;
                            split.process(c, x, lo, hi);
                            return band == 0 ? lo : hi;
                        },
                        hz, fs);
                    const auto drawn = band == 0 ? crossoverLow(hz, fc, fs) : crossoverHigh(hz, fc, fs);
                    if (db(drawn) < -80.0)
                        continue;
                    INFO("fs " << fs << " fc " << fc << " hz " << hz << " band " << band);
                    CHECK(db(measured) == Approx(db(drawn)).margin(0.05));
                    CHECK(phaseDiff(measured, drawn) == Approx(0.0).margin(0.5));
                }
                CHECK(std::abs(crossoverLow(hz, fc, fs) + crossoverHigh(hz, fc, fs)) == Approx(1.0).margin(1.0e-9));
            }
}

TEST_CASE("With no colour the engine is the crossover's all-pass, delayed by the latency it reports",
          "[engine][truth]") {
    // Color 0, no grit, flat air, no tame or shield: what comes out is the input through the LR4 bands' sum (an
    // all-pass), the 12 Hz DC blocker and the reported latency. Tolerance 0.05 dB, 1 degree, 40 Hz .. 16 kHz.
    for (int quality : {0, 1, 2}) {
        Params p = Params::defaults();
        p.set(ParamId::color, 0.0f);
        p.set(ParamId::grit, 0.0f);
        p.set(ParamId::airDb, 0.0f);
        p.set(ParamId::tame, 0.0f);
        p.set(ParamId::shield, 0.0f);
        p.set(ParamId::limitOn, 0.0f);
        p.set(ParamId::quality, static_cast<float>(quality));
        auto engine = std::make_unique<Engine>();
        const double fs = 48000.0;
        engine->setParams(p);
        engine->prepare(fs, 64, qualityFactor(p));
        engine->setRoutes({});
        const int latency = engine->latencySamples();
        const double dcPole = std::exp(-2.0 * std::numbers::pi * 12.0 / fs);
        for (double hz : {40.0, 110.0, 400.0, 2500.0, 9000.0, 16000.0}) {
            engine->reset();
            const auto measured = probe::responseAt(
                [&](double x) {
                    const float in = static_cast<float>(x);
                    float l = 0.0f, r = 0.0f;
                    engine->process(&in, &in, nullptr, nullptr, &l, &r, 1);
                    return static_cast<double>(l);
                },
                hz, fs, 0.5, 64);
            const auto zi = std::polar(1.0, -2.0 * std::numbers::pi * hz / fs);
            const auto dc = (1.0 - zi) / (1.0 - dcPole * zi);
            const auto drawn = (crossoverLow(hz, 110.0, fs) + crossoverHigh(hz, 110.0, fs)) * dc *
                               std::pow(zi, static_cast<double>(latency));
            INFO("quality " << quality << " hz " << hz);
            // At 2x and 4x the grit's oversampler (polyphase IIR half-bands) adds its own phase and a little droop
            // near the top: there the magnitude is checked to 0.05 dB up to 10 kHz (0.25 dB above), the phase only at
            // 1x, where nothing but the crossover, the DC blocker and the latency remain.
            CHECK(db(measured) == Approx(db(drawn)).margin(hz > 10000.0 ? 0.25 : 0.05));
            if (quality == 0)
                CHECK(phaseDiff(measured, drawn) == Approx(0.0).margin(1.0));
        }
    }
}

TEST_CASE("The vowel's formants are the band-passes the engine runs", "[engine][truth]") {
    // Tolerance 0.05 dB, 0.5 degrees, every vowel and a shift each way.
    for (double fs : {44100.0, 96000.0})
        for (double vowel : {0.0, 1.5, 2.0, 3.7, 4.0})
            for (double size : {-7.0, 0.0, 5.0}) {
                const Formants f = vowelFormants(vowel, size, fs);
                std::array<hba::dsp::SvfCoefs, 3> coefs{};
                for (std::size_t i = 0; i < 3; ++i)
                    coefs[i] = hba::dsp::SvfCoefs::make(f[i].hz, f[i].q, fs);
                for (double hz : {150.0, f[0].hz, f[1].hz, 1500.0, f[2].hz, 5000.0}) {
                    std::array<hba::dsp::SvfState, 3> state{};
                    const auto measured = probe::responseAt(
                        [&](double x) {
                            double y = 0.0;
                            for (std::size_t i = 0; i < 3; ++i)
                                y += f[i].gain * state[i].bandpass(coefs[i], x);
                            return y;
                        },
                        hz, fs);
                    const auto drawn = formantResponse(f, hz, fs);
                    CHECK(db(measured) == Approx(db(drawn)).margin(0.05));
                    CHECK(phaseDiff(measured, drawn) == Approx(0.0).margin(0.5));
                }
            }
}

TEST_CASE("The Comb's tame cut is the peaking filter drawn and reported per Bark band", "[engine][truth]") {
    // Tolerance 0.05 dB.
    for (double fs : {44100.0, 48000.0})
        for (double focus : {900.0, 3400.0, 8000.0})
            for (double cut : {0.0, 4.0, 10.0}) {
                const double select = 0.6;
                const auto c = hba::dsp::BiquadCoefs::peak(focus, combTameQ(select), -cut, fs);
                for (int band = 3; band < kBarkBands; band += 4) {
                    const double hz = barkCentreHz(band);
                    hba::dsp::BiquadState state;
                    const double measured = probe::gainDbAt([&](double x) { return state.process(c, x); }, hz, fs);
                    CHECK(measured == Approx(db(combTameResponse(focus, select, cut, hz, fs))).margin(0.05));
                    CHECK(measured == Approx(probe::toDb(combTameGain(focus, select, cut, hz, fs))).margin(0.05));
                }
            }
}

TEST_CASE("The shield's transfer drawn is the mask it computes, and its two halves sum to the input",
          "[engine][truth]") {
    hba::dsp::TransientSplit split;
    split.prepare(48000.0);
    hba::dsp::XorShift32 rng(7u);
    const double attack = hba::dsp::onePoleCoef(0.0004, 1.0 / 48000.0);
    const double release = hba::dsp::onePoleCoef(0.022, 1.0 / 48000.0);
    double maxErr = 0.0;
    for (int i = 0; i < 48000; ++i) {
        // A burst every 6000 samples over a quiet tone.
        const double env = (i % 6000) < 300 ? std::exp(-static_cast<double>(i % 6000) / 60.0) : 0.0;
        const double l = 0.1 * std::sin(0.03 * i) + env * rng.nextBipolar();
        const double r = 0.1 * std::sin(0.031 * i) + env * rng.nextBipolar();
        double tl = 0.0, tr = 0.0, bl = 0.0, br = 0.0;
        const double before = split.mask();
        (void)split.process(l, r, 0.8, 0.6, tl, tr, bl, br);
        // Exact but for one rounding: body is computed as input - transient.
        CHECK(std::abs(tl + bl - l) <= 2.0e-16 * std::max(1.0, std::abs(l)));
        CHECK(std::abs(tr + br - r) <= 2.0e-16 * std::max(1.0, std::abs(r)));
        // The smoothed mask moved toward exactly the target the drawn transfer gives for this ratio: by its attack or
        // its release coefficient.
        const double target = hba::dsp::TransientSplit::maskTarget(split.ratio(), 0.6);
        if (std::abs(target - before) > 1.0e-6) {
            const double coef = (split.mask() - before) / (target - before);
            maxErr = std::max(maxErr, std::min(std::abs(coef - attack), std::abs(coef - release)));
        }
    }
    CHECK(maxErr < 1.0e-9);
}

TEST_CASE("The stage's spectrum reads 0 dBFS for a full-scale sine, at its column", "[engine][truth]") {
    // A sine between FFT bins loses up to 1.42 dB to the Hann window's scalloping: tolerance 1.5 dB, worst seen 1.1.
    for (double hz : {100.0, 440.0, 1000.0, 3150.0, 7000.0}) {
        Params p = Params::defaults();
        p.set(ParamId::color, 0.0f);
        p.set(ParamId::grit, 0.0f);
        p.set(ParamId::airDb, 0.0f);
        p.set(ParamId::limitOn, 0.0f);
        p.set(ParamId::tame, 0.0f);
        p.set(ParamId::shield, 0.0f);
        auto engine = std::make_unique<Engine>();
        engine->setParams(p);
        engine->prepare(48000.0, 256, 2);
        std::vector<float> in(256), l(256), r(256);
        double phase = 0.0;
        for (int b = 0; b < 60; ++b) {
            for (auto& s : in) {
                s = static_cast<float>(std::sin(phase));
                phase += 2.0 * std::numbers::pi * hz / 48000.0;
            }
            engine->process(in.data(), in.data(), nullptr, nullptr, l.data(), r.data(), 256);
        }
        const auto& t = engine->telemetry();
        const int col = static_cast<int>(std::lround(12.0 * std::log2(hz / kSpectrumLowHz)));
        INFO("hz " << hz);
        CHECK(t.inSpectrum[static_cast<std::size_t>(col)] == Approx(0.0).margin(1.5));
        CHECK(t.outSpectrum[static_cast<std::size_t>(col)] == Approx(0.0).margin(1.6));
        // A quarter octave away it has fallen to the window's sidelobes (more than 25 dB down).
        if (hz >= 400.0)
            CHECK(t.inSpectrum[static_cast<std::size_t>(col + 3)] < -25.0f);
    }
}

TEST_CASE("The spectral tail rings each bin for its T60", "[engine][truth]") {
    // The Vocoder's tail: retention 10^(-3 hop / (T60 fs)) per hop. A steady bin-centred tone, then silence: the
    // output's level falls 60 dB in the bin's T60. Tolerance 2%.
    const double fs = 48000.0;
    for (double decayMs : {300.0, 1500.0}) {
        Params p = Params::defaults();
        p.set(ParamId::engine, static_cast<float>(EngineMode::vocoder));
        p.set(ParamId::carrier, static_cast<float>(Carrier::saw));
        p.set(ParamId::color, 1.0f);
        p.set(ParamId::decay, static_cast<float>(decayMs));
        p.set(ParamId::damp, 0.0f);
        p.set(ParamId::airDb, 0.0f);
        p.set(ParamId::grit, 0.0f);
        p.set(ParamId::tame, 0.0f);
        p.set(ParamId::shield, 0.0f);
        p.set(ParamId::shimmer, 0.0f);
        p.set(ParamId::limitOn, 0.0f);
        p.set(ParamId::subLevelDb, -24.0f);
        auto engine = std::make_unique<Engine>();
        engine->setParams(p);
        engine->prepare(fs, 256, 2);
        engine->setRoutes({});
        engine->holdLevelMatch(true);
        const double hz = fs / spectralFftSize(fs) * 20.0; // bin 20
        std::vector<float> in(256), l(256), r(256);
        double phase = 0.0;
        std::vector<double> levels;
        for (int b = 0; b < 1200; ++b) {
            const bool on = b < 300;
            double sum = 0.0;
            for (auto& s : in) {
                s = on ? static_cast<float>(0.3 * std::sin(phase)) : 0.0f;
                phase += 2.0 * std::numbers::pi * hz / fs;
            }
            engine->process(in.data(), in.data(), nullptr, nullptr, l.data(), r.data(), 256);
            for (float s : l)
                sum += static_cast<double>(s) * static_cast<double>(s);
            levels.push_back(10.0 * std::log10(sum / 256.0 + 1.0e-30));
        }
        // After the input stops and the latency has passed: the slope of a least-squares line through the levels
        // (the per-block level steps with the hop, so two points would read the staircase, not the slope).
        const int start = 300 + 16, span = static_cast<int>(decayMs * 0.0004 * fs / 256.0) + 8;
        double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
        for (int i = 0; i < span; ++i) {
            const double x = static_cast<double>(i) * 256.0 / fs;
            const double y = levels[static_cast<std::size_t>(start + i)];
            sx += x;
            sy += y;
            sxx += x * x;
            sxy += x * y;
        }
        const double n = static_cast<double>(span);
        const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
        INFO("decay " << decayMs);
        CHECK(-60.0 / slope == Approx(decayMs * 0.001).epsilon(0.02));
    }
}

TEST_CASE("The Freeze engine writes each partial through the window's exact transform", "[engine][truth]") {
    // A sine at fractional bin c, windowed and transformed, against the kernel (A/2) e^{j phi} W(0) K(k - c): within
    // 1e-3 of the peak bin in every bin of the main lobe and the first sidelobes.
    constexpr int kN = 1024;
    for (double c : {7.25, 20.5, 63.9, 200.01})
        for (double phi : {0.0, 1.1, -2.7}) {
            std::vector<double> x(kN);
            for (int n = 0; n < kN; ++n) {
                const double w = 0.5 * (1.0 - std::cos(2.0 * std::numbers::pi * n / kN));
                x[static_cast<std::size_t>(n)] = w * std::cos(2.0 * std::numbers::pi * c * n / kN + phi);
            }
            const double peak = kN / 4.0;
            for (int k = static_cast<int>(c) - 2; k <= static_cast<int>(c) + 3; ++k) {
                std::complex<double> dft{};
                for (int n = 0; n < kN; ++n)
                    dft += x[static_cast<std::size_t>(n)] * std::polar(1.0, -2.0 * std::numbers::pi * k * n / kN);
                double kr = 0.0, ki = 0.0;
                hannBinKernel(static_cast<double>(k), c, kN, kr, ki);
                const std::complex<double> drawn = peak * std::complex<double>(kr, ki) * std::polar(1.0, phi);
                INFO("c " << c << " phi " << phi << " k " << k);
                CHECK(std::abs(dft - drawn) < 1.0e-3 * peak);
            }
        }
}

TEST_CASE("Freeze and the Vocoder's tail sing at the chord's partials, not at the FFT's bins", "[engine][truth]") {
    // A held A2 + E3 (no detune), the input a noisy saw: the output's partials found by a fine search (a quarter cent
    // over +/-40 cents of each, 2 s of output) sit within 2 cents of n x the note. FFT bins are 46.9 Hz apart, so a
    // bin-centre resynthesis would miss most of these by 10 to 50 cents.
    const double fs = 48000.0;
    for (int mode : {static_cast<int>(EngineMode::freeze), static_cast<int>(EngineMode::vocoder)}) {
        Params p = Params::defaults();
        p.set(ParamId::engine, static_cast<float>(mode));
        p.set(ParamId::carrier, static_cast<float>(Carrier::saw));
        p.set(ParamId::color, 1.0f);
        p.set(ParamId::decay, 2000.0f);
        p.set(ParamId::damp, 0.0f);
        p.set(ParamId::detune, 0.0f);
        p.set(ParamId::shimmer, 0.0f);
        p.set(ParamId::shield, 0.0f);
        p.set(ParamId::tame, 0.0f);
        p.set(ParamId::grit, 0.0f);
        p.set(ParamId::subLevelDb, -24.0f);
        auto engine = std::make_unique<Engine>();
        engine->setParams(p);
        engine->prepare(fs, 256, 2);
        engine->setRoutes({});
        Chords chords{};
        chords[0] = makeChord(9, {7}); // A and E
        engine->setChords(chords);
        hba::dsp::XorShift32 rng(5u);
        std::vector<float> in(256), l(256), r(256), out;
        double ph = 0.0;
        for (int b = 0; b < static_cast<int>(4.0 * fs / 256.0); ++b) {
            for (auto& s : in) {
                ph += 98.0 / fs;
                ph -= std::floor(ph);
                s = static_cast<float>(0.2 * (2.0 * ph - 1.0) + 0.05 * rng.nextBipolar());
            }
            engine->process(in.data(), in.data(), nullptr, nullptr, l.data(), r.data(), 256);
            // Both sides: a partial may be panned hard to one.
            if (b * 256 >= static_cast<int>(2.0 * fs))
                for (std::size_t i = 0; i < l.size(); ++i)
                    out.push_back(l[i] + r[i]);
        }
        const auto level = [&](double hz) {
            std::complex<double> acc{};
            const double w = 2.0 * std::numbers::pi * hz / fs;
            for (std::size_t n = 0; n < out.size(); ++n) {
                const double hann = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * static_cast<double>(n) /
                                                         static_cast<double>(out.size()));
                acc += static_cast<double>(out[n]) * hann * std::polar(1.0, -w * static_cast<double>(n));
            }
            return std::abs(acc);
        };
        for (double note : {110.0, 440.0 * std::exp2((52.0 - 69.0) / 12.0)})
            for (int partial : {1, 2, 3}) {
                const double target = note * partial;
                double best = 0.0, bestCents = 0.0;
                for (double cents = -40.0; cents <= 40.0; cents += 0.25) {
                    const double v = level(target * std::exp2(cents / 1200.0));
                    if (v > best) {
                        best = v;
                        bestCents = cents;
                    }
                }
                INFO("engine " << mode << " partial " << partial << " of " << note << " Hz");
                CHECK(std::abs(bestCents) <= 2.0);
                // And it is there: 12 dB over the spectrum a semitone either side.
                CHECK(best >
                      4.0 * std::max(level(target * std::exp2(1.0 / 12.0)), level(target * std::exp2(-1.0 / 12.0))));
            }
    }
}

TEST_CASE("With Limit on below the knee, dry pass-through stays flat with zero extra latency up to 16 kHz",
          "[engine][truth]") {
    for (int quality : {0, 1, 2}) {
        Params p = Params::defaults();
        p.set(ParamId::color, 0.0f);
        p.set(ParamId::grit, 0.0f);
        p.set(ParamId::airDb, 0.0f);
        p.set(ParamId::tame, 0.0f);
        p.set(ParamId::shield, 0.0f);
        p.set(ParamId::limitOn, 1.0f);
        p.set(ParamId::quality, static_cast<float>(quality));
        auto engine = std::make_unique<Engine>();
        const double fs = 48000.0;
        engine->setParams(p);
        engine->prepare(fs, 64, qualityFactor(p));
        engine->setRoutes({});
        const int latency = engine->latencySamples();
        const double dcPole = std::exp(-2.0 * std::numbers::pi * 12.0 / fs);
        for (double hz : {40.0, 400.0, 2500.0, 12000.0, 16000.0}) {
            engine->reset();
            const auto measured = probe::responseAt(
                [&](double x) {
                    const float in = static_cast<float>(0.1 * x);
                    float l = 0.0f, r = 0.0f;
                    engine->process(&in, &in, nullptr, nullptr, &l, &r, 1);
                    return 10.0 * static_cast<double>(l);
                },
                hz, fs, 0.5, 64);
            const auto zi = std::polar(1.0, -2.0 * std::numbers::pi * hz / fs);
            const auto dc = (1.0 - zi) / (1.0 - dcPole * zi);
            const auto drawn = (crossoverLow(hz, 110.0, fs) + crossoverHigh(hz, 110.0, fs)) * dc *
                               std::pow(zi, static_cast<double>(latency));
            INFO("limitOn=1 quality " << quality << " hz " << hz);
            CHECK(db(measured) == Approx(db(drawn)).margin(hz > 10000.0 && quality > 0 ? 0.25 : 0.05));
            if (quality == 0)
                CHECK(phaseDiff(measured, drawn) == Approx(0.0).margin(1.0));
        }
    }
}

TEST_CASE("Switching between Freeze and Lattice never injects Vocoder sidechain carrier audio", "[engine][truth]") {
    constexpr double fs = 48000.0;
    constexpr int blk = 256;
    Params p = Params::defaults();
    p.set(ParamId::engine, static_cast<float>(EngineMode::freeze));
    p.set(ParamId::carrier, static_cast<float>(Carrier::sidechain));
    p.set(ParamId::color, 1.0f);
    p.set(ParamId::grit, 0.0f);
    p.set(ParamId::tame, 0.0f);
    p.set(ParamId::shield, 0.0f);
    p.set(ParamId::shimmer, 0.0f);
    p.set(ParamId::freeze, 0.0f);
    p.set(ParamId::quality, 0.0f);

    auto engine = std::make_unique<Engine>();
    engine->setParams(p);
    engine->prepare(fs, blk, 1);
    engine->setRoutes({});

    // Main input at 440 Hz; loud distinct sidechain carrier at 7000 Hz.
    std::vector<float> in(blk), sc(blk), l(blk), r(blk);
    double phIn = 0.0, phSc = 0.0;
    const auto runCapture = [&](int blocks, std::vector<float>& out) {
        for (int b = 0; b < blocks; ++b) {
            for (int i = 0; i < blk; ++i) {
                in[static_cast<std::size_t>(i)] = static_cast<float>(0.25 * std::sin(2.0 * std::numbers::pi * phIn));
                sc[static_cast<std::size_t>(i)] = static_cast<float>(0.70 * std::sin(2.0 * std::numbers::pi * phSc));
                phIn += 440.0 / fs;
                phIn -= std::floor(phIn);
                phSc += 7000.0 / fs;
                phSc -= std::floor(phSc);
            }
            engine->process(in.data(), in.data(), sc.data(), sc.data(), l.data(), r.data(), blk);
            out.insert(out.end(), l.begin(), l.end());
        }
    };
    const auto toneLevel = [&](const std::vector<float>& buf, double hz) {
        std::complex<double> acc{};
        const double w = 2.0 * std::numbers::pi * hz / fs;
        for (std::size_t n = 0; n < buf.size(); ++n)
            acc += static_cast<double>(buf[n]) * std::polar(1.0, -w * static_cast<double>(n));
        return std::abs(acc) / std::max<double>(1.0, static_cast<double>(buf.size()));
    };

    std::vector<float> warmup, frzToLat, latToFrz;
    runCapture(30, warmup);
    // Switch Freeze -> Lattice: capture the ~150 ms crossfade window.
    p.set(ParamId::engine, static_cast<float>(EngineMode::lattice));
    engine->setParams(p);
    runCapture(30, frzToLat);
    // Switch Lattice -> Freeze: capture the ~150 ms crossfade window.
    p.set(ParamId::engine, static_cast<float>(EngineMode::freeze));
    engine->setParams(p);
    runCapture(30, latToFrz);

    // Neither transition should leak the 7 kHz Vocoder sidechain carrier.
    CHECK(toneLevel(frzToLat, 7000.0) < 1.0e-3);
    CHECK(toneLevel(latToFrz, 7000.0) < 1.0e-3);
}
