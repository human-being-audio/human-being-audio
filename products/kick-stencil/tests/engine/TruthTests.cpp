// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Truth tests: the formulas the editor draws (dt/kick.h, dt/shaper.h) against what the engine plays. Filters
// are the engine's classes at its rates and constants, probed with hba::dsp::probe; the shaper is the engine's
// own BodyShaper; the envelopes, partials, modes, the beater and the split are measured from the engine's
// output.
#include "body_shaper.h"
#include "dt/kick.h"
#include "dt/shaper.h"
#include "helpers.h"

#include <hba/dsp/allpass.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/probe.h>
#include <hba/dsp/svf.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <complex>
#include <vector>

using namespace dt;
using namespace dt::test;
using Catch::Approx;
namespace probe = hba::dsp::probe;

namespace {
constexpr double kFs = 48000.0;

double wrapDeg(double d) { return std::remainder(d, 360.0); }

// A patch whose output is the core alone: no impact, no shaping, box, cavity or master colour, below the clip.
Setup cleanCore(CoreTopology core) {
    Setup s;
    s.patch.routes = {};
    auto& p = s.params;
    p[ParamId::coreTopology] = static_cast<float>(core);
    p[ParamId::clickAmt] = 0.0f;
    p[ParamId::drive] = 0.0f;
    p[ParamId::shaperGlue] = 0.0f;
    p[ParamId::boxCutDb] = 0.0f;
    p[ParamId::tight] = 0.0f;
    p[ParamId::tension] = 0.0f;
    p[ParamId::cavityQ] = 0.0f;
    p[ParamId::disperseAmt] = 0.0f;
    p[ParamId::phaseRotate] = 0.0f;
    p[ParamId::limitOn] = 0.0f;
    p[ParamId::outputDb] = -12.0f;
    p[ParamId::subLevel] = 1.0f;
    p[ParamId::bodyLevel] = 1.0f;
    p[ParamId::zeroCross] = 0.0f;
    p[ParamId::envAttack] = 0.0f;
    p[ParamId::envPunch] = 0.0f;
    p[ParamId::envTail] = 0.0f;
    s.factor = 16;
    return s;
}

struct Played {
    Render out;
    TelemetrySnapshot tel;
    double latency = 0.0;
};

Played play(const Setup& s, float velocity = 1.0f, int total = 9600) {
    Engine eng;
    Played r;
    r.out = render(s, {{0, 0, velocity}}, total, &eng);
    r.tel = eng.telemetry();
    r.latency = eng.latencyExact();
    return r;
}

// Times (in samples of the engine's own clock) of the output's upward and downward zero crossings.
std::vector<double> zeroCrossings(const std::vector<float>& y, double latency, std::size_t from) {
    std::vector<double> t;
    for (std::size_t i = std::max<std::size_t>(from, 1); i < y.size(); ++i) {
        const double a = y[i - 1], b = y[i];
        if ((a < 0.0 && b >= 0.0) || (a > 0.0 && b <= 0.0))
            t.push_back(static_cast<double>(i - 1) + a / (a - b) - latency);
    }
    return t;
}

// The cycles the formula's oscillator has turned through `t` seconds into a hit of `lengthSec`.
double cyclesAt(const hba::dsp::PreparedEnvelope& curve, double t, double lengthSec, double base, double endY,
                double sweep) {
    const double u = std::min(1.0, t / lengthSec);
    constexpr int kPanels = 64;
    double cycles = 0.0;
    for (int i = 0; i < kPanels; ++i)
        cycles += kick::pitchCycles(curve, u * i / kPanels, u * (i + 1) / kPanels, base, endY, sweep);
    return cycles * lengthSec;
}

// Amplitude of the component at `hz` in y[from, from + n): a Hann-windowed single-bin DFT, x2 / window sum.
double amplitudeAt(const std::vector<float>& y, double hz, std::size_t from, std::size_t n) {
    std::complex<double> acc{};
    double wsum = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * kick::kPi * static_cast<double>(i) / static_cast<double>(n));
        acc += w * static_cast<double>(y[from + i]) *
               std::polar(1.0, -2.0 * kick::kPi * hz * static_cast<double>(i) / kFs);
        wsum += w;
    }
    return 2.0 * std::abs(acc) / wsum;
}
} // namespace

TEST_CASE("The shaper the engine runs is the transfer the picture draws", "[engine][truth]") {
    // DC steps through the engine's own BodyShaper (its oversampler, ADAA2 and mix): once settled, the output is
    // shaper::transfer exactly, to the float the oversampler carries. The DC blockers after Asym 7:1, Asym 4:1 and
    // Rectifier are parked for the measurement (a static curve cannot show a high-pass).
    for (const int factor : {4, 16}) {
        for (int t = 0; t < static_cast<int>(choices::shaperType.size()); ++t) {
            const auto type = static_cast<ShaperType>(t);
            for (const double drive : {0.0, 0.02, 0.36, 0.7, 1.0}) {
                for (const double x : {-1.1, -0.6, -0.25, 0.1, 0.45, 0.8, 1.15}) {
                    CAPTURE(factor, t, drive, x);
                    engine_detail::BodyShaper sh;
                    sh.prepare(factor, kFs);
                    for (auto& dc : sh.dc)
                        dc.prepare(0.0, kFs * factor);
                    double y = 0.0;
                    for (int n = 0; n < 400; ++n)
                        y = sh.shape(x, 0.8, drive, t);
                    CHECK(y == Approx(shaper::transfer(type, x, drive, 0.8)).margin(1.0e-5));
                }
            }
        }
    }
}

TEST_CASE("The box cut, beater, noise and cavity filters are their prototypes at the bilinear ratio",
          "[engine][truth]") {
    for (const double fs : {44100.0, 48000.0, 96000.0, 192000.0}) {
        for (const double fc : {180.0, 310.0, 520.0}) {
            for (const double depth : {2.0, 6.0, 18.0}) {
                // The engine's minimum-phase box: body + (gain - 1) x band-pass(Q 1.35).
                hba::dsp::SvfState box;
                const auto c = hba::dsp::SvfCoefs::make(fc, kick::kBoxQ, fs);
                const double g = hba::dsp::dbToGain(-depth);
                const auto process = [&](double x) { return x + (g - 1.0) * box.bandpass(c, x); };
                for (const double hz : {40.0, 0.5 * fc, fc, 2.0 * fc, 4000.0, 15000.0}) {
                    CAPTURE(fs, fc, depth, hz);
                    CHECK(probe::gainDbAt(process, hz, fs) ==
                          Approx(kick::boxCutGainDb(hz, fc, depth, false, fs)).margin(0.05));
                }
            }
        }
        // Beater low-pass and the noise filter's three modes.
        for (const double tone : {800.0, 4160.0, 12000.0}) {
            hba::dsp::SvfState lp;
            const auto c = hba::dsp::SvfCoefs::make(kick::beaterFilterHz(tone, fs), kick::kBeaterQ, fs);
            for (const double hz : {200.0, tone, 2.0 * tone}) {
                if (hz >= 0.45 * fs)
                    continue;
                CHECK(probe::gainDbAt([&](double x) { return lp.lowpass(c, x); }, hz, fs) ==
                      Approx(kick::gainDb(kick::svfLowpass(hz, kick::beaterFilterHz(tone, fs), kick::kBeaterQ, fs)))
                          .margin(0.05));
            }
            const double q = kick::noiseFilterQ(0.35);
            const auto n = hba::dsp::SvfCoefs::make(kick::noiseFilterHz(tone, fs), q, fs);
            hba::dsp::SvfState a, b, h;
            for (const double hz : {300.0, tone, 1.7 * tone}) {
                if (hz >= 0.45 * fs)
                    continue;
                const double f = kick::noiseFilterHz(tone, fs);
                CHECK(probe::gainDbAt([&](double x) { return a.lowpass(n, x); }, hz, fs) ==
                      Approx(kick::gainDb(kick::svfLowpass(hz, f, q, fs))).margin(0.05));
                CHECK(probe::gainDbAt([&](double x) { return b.bandpass(n, x); }, hz, fs) ==
                      Approx(kick::gainDb(kick::svfBandpass(hz, f, q, fs))).margin(0.05));
                CHECK(probe::gainDbAt([&](double x) { return h.highpass(n, x); }, hz, fs) ==
                      Approx(kick::gainDb(kick::svfHighpass(hz, f, q, fs))).margin(0.05));
            }
        }
    }
}

TEST_CASE("The phase rotator's phase is the I chain's plus the angle", "[engine][truth]") {
    for (const double fs : {44100.0, 48000.0, 96000.0, 192000.0}) {
        for (const double deg : {1.0, 45.0, 90.0, 180.0, 300.0}) {
            hba::dsp::PhaseRotator rot;
            rot.prepare(fs);
            const double rad = deg * kick::kPi / 180.0;
            const auto process = [&](double x) { return rot.processCosSin(x, std::cos(rad), std::sin(rad)); };
            for (const double hz : {30.0, 50.0, 100.0, 250.0, 1000.0, 5000.0, 15000.0}) {
                CAPTURE(fs, deg, hz);
                const auto measured = probe::responseAt(process, hz, fs);
                const auto drawn = kick::rotatorResponse(hz, deg, fs);
                CHECK(probe::toDb(std::abs(measured)) == Approx(kick::gainDb(drawn)).margin(0.05));
                CHECK(wrapDeg(std::arg(measured) * 180.0 / kick::kPi - kick::rotatorPhaseDeg(hz, deg, fs)) ==
                      Approx(0.0).margin(0.1));
            }
        }
    }
    CHECK_FALSE(kick::rotatorActive(0.2));
    CHECK_FALSE(kick::rotatorActive(359.9));
    CHECK(kick::rotatorResponse(100.0, 0.0, kFs) == std::complex<double>(1.0, 0.0));
}

TEST_CASE("The disperser's response and group delay are the drawn ones (and its mix is not flat)", "[engine][truth]") {
    for (const double fs : {44100.0, 48000.0, 192000.0}) {
        for (const double tune : {90.0, 340.0, 1200.0}) {
            for (const double amount : {0.14, 0.5, 1.0}) {
                std::array<hba::dsp::AllpassPair, kick::kDisperserPairs> pairs{};
                for (int k = 0; k < kick::kDisperserPairs; ++k)
                    pairs[static_cast<std::size_t>(k)].setFreq(kick::disperserStageHz(tune, k), fs);
                const auto process = [&](double x) {
                    double d = x;
                    for (auto& ap : pairs)
                        d = ap.process(d);
                    return x * (1.0 - amount) + d * amount;
                };
                for (const double hz : {40.0, 0.7 * tune, tune, 2.0 * tune, 8000.0}) {
                    CAPTURE(fs, tune, amount, hz);
                    const auto measured = probe::responseAt(process, hz, fs);
                    const auto drawn = kick::disperserResponse(hz, amount, tune, fs);
                    CHECK(probe::toDb(std::abs(measured)) == Approx(kick::gainDb(drawn)).margin(0.05));
                    CHECK(wrapDeg((std::arg(measured) - std::arg(drawn)) * 180.0 / kick::kPi) ==
                          Approx(0.0).margin(0.5));
                }
            }
        }
    }
    // Group delay: minus the phase's slope.
    const double tune = 340.0, hz = 300.0;
    const double d = 2.0;
    const double slope =
        std::arg(kick::disperserResponse(hz + d, 1.0, tune, kFs) / kick::disperserResponse(hz - d, 1.0, tune, kFs)) /
        (2.0 * kick::kPi * 2.0 * d);
    CHECK(kick::disperserGroupDelayMs(hz, 1.0, tune, kFs) == Approx(-slope * 1000.0).epsilon(1e-3));
    // At the default 14% the mix dips: about -2.9 dB where the chain is half a turn round.
    double lowest = 0.0;
    for (double f = 20.0; f < 20000.0; f *= 1.01)
        lowest = std::min(lowest, kick::gainDb(kick::disperserResponse(f, 0.14, tune, kFs)));
    CHECK(lowest == Approx(kick::gainDb(std::complex<double>(1.0 - 2.0 * 0.14))).margin(0.05));
}

TEST_CASE("The ceiling is the drawn soft clip and holds the sample peak", "[engine][truth]") {
    for (const double ceilDb : {-6.0, -0.3, 0.0}) {
        for (const bool on : {true, false}) {
            const auto c = kick::ceiling(ceilDb, on);
            for (double x = -3.0; x <= 3.0; x += 0.05) {
                double l = x, r = 0.25 * x;
                hba::dsp::softClipLinked(l, r, c.knee, c.bound);
                CHECK(l == Approx(kick::ceilingTransfer(x, ceilDb, on)).margin(1.0e-12));
            }
        }
    }
    // A hot kick through the engine: no sample above the ceiling.
    Setup s;
    s.params[ParamId::outputDb] = 6.0f;
    s.params[ParamId::drive] = 1.0f;
    s.params[ParamId::ceilingDb] = -3.0f;
    const auto out = render(s, {{0, 0, 1.0f}}, 9600);
    CHECK(peakOf(out.left) <= hba::dsp::dbToGain(-3.0) + 1.0e-6);
    CHECK(peakOf(out.left) > hba::dsp::dbToGain(-3.5));
}

TEST_CASE("The pitch envelope the engine plays is the drawn one", "[engine][truth]") {
    // The oscillator's zero crossings fall where the formula's phase crosses whole half-cycles.
    for (const auto core : {CoreTopology::sine, CoreTopology::harmonic}) {
        Setup s = cleanCore(core);
        s.params[ParamId::harm2] = 0.0f;
        s.params[ParamId::harm3] = 0.0f;
        s.params[ParamId::harm4] = 0.0f;
        s.params[ParamId::harm5] = 0.0f;
        s.params[ParamId::harm6] = 0.0f;
        if (core == CoreTopology::harmonic)
            s.params[ParamId::bodyLevel] = 0.0f; // the pure sub
        const auto r = play(s);
        const hba::dsp::PreparedEnvelope curve{s.patch.pitchCurve};
        const double length = static_cast<double>(r.tel.hit.lengthMs) * 0.001;
        const double base = r.tel.hit.baseHz;
        const double sweep = r.tel.hit.sweepOctaves;
        const double endY = static_cast<double>(s.patch.pitchCurve.nodes[3].y);
        CHECK(sweep == Approx(kick::sweepOctaves(0.65, 0.62, 1.0)).epsilon(1e-6));
        CHECK(r.tel.hit.startHz == Approx(kick::pitchHz(curve, 0.0, base, endY, sweep)).epsilon(1e-5));
        const auto crossings = zeroCrossings(r.out.left, r.latency, 24);
        REQUIRE(crossings.size() > 20);
        int checked = 0;
        for (std::size_t n = 0; n < crossings.size(); ++n) {
            const double t = crossings[n] / kFs;
            if (t < 0.002 || t > 0.9 * length)
                continue;
            const double cycles = cyclesAt(curve, t, length, base, endY, sweep);
            CAPTURE(static_cast<int>(core), t, cycles);
            CHECK(std::abs(cycles * 2.0 - std::round(cycles * 2.0)) < 0.01); // within 1.8 degrees
            ++checked;
        }
        CHECK(checked > 10);
    }
}

// The Core page draws the fundamental as it turns: the sweep times the Berger glide for the voice's level
// (kick::glidedPitchHz). Membrane glides strongly with Tension; the output's zero crossings fall where the drawn
// frequency's phase crosses whole half-cycles, and the unglided sweep misses them.
TEST_CASE("The pitch the engine plays is the sweep with its Berger glide", "[engine][truth]") {
    for (const float tension : {0.3f, 0.8f}) {
        Setup s = cleanCore(CoreTopology::membrane);
        s.params[ParamId::tension] = tension;
        s.params[ParamId::bodyLevel] = 0.0f; // the fundamental alone
        const auto r = play(s);
        const hba::dsp::PreparedEnvelope curve{s.patch.pitchCurve};
        const hba::dsp::PreparedEnvelope amp{s.patch.ampCurve};
        const double length = static_cast<double>(r.tel.hit.lengthMs) * 0.001;
        const double base = r.tel.hit.baseHz;
        const double sweep = r.tel.hit.sweepOctaves;
        const double endY = static_cast<double>(s.patch.pitchCurve.nodes[3].y);
        // Cycles turned by the end of each sample, as the drawn frequency integrates them sample by sample.
        std::vector<double> glided{0.0}, plain{0.0};
        for (int n = 0; static_cast<double>(n) / kFs < length; ++n) {
            const double t = static_cast<double>(n) / kFs;
            const double u0 = t / length, u1 = std::min(1.0, (t + 1.0 / kFs) / length);
            const double cycles = kick::pitchCycles(curve, u0, u1, base, endY, sweep) * length;
            const double level = kick::envelope(amp, t, length, 0.0, 0.0, 0.0, 0.0);
            const double glide =
                kick::glidedPitchHz(curve, u0, base, endY, sweep, CoreTopology::membrane, tension, level) /
                kick::pitchHz(curve, u0, base, endY, sweep);
            glided.push_back(glided.back() + cycles * glide);
            plain.push_back(plain.back() + cycles);
        }
        const auto at = [](const std::vector<double>& c, double samples) {
            const auto i = static_cast<std::size_t>(std::clamp(samples, 0.0, static_cast<double>(c.size() - 2)));
            return c[i] + (c[i + 1] - c[i]) * (samples - static_cast<double>(i));
        };
        const auto crossings = zeroCrossings(r.out.left, r.latency, 24);
        int checked = 0;
        double plainMiss = 0.0;
        for (const double x : crossings) {
            const double t = x / kFs;
            if (t < 0.002 || t > 0.85 * length)
                continue;
            const double g = at(glided, x) * 2.0, p = at(plain, x) * 2.0;
            CAPTURE(tension, t, g);
            CHECK(std::abs(g - std::round(g)) < 0.02); // within 3.6 degrees
            plainMiss = std::max(plainMiss, std::abs(p - std::round(p)));
            ++checked;
        }
        CHECK(checked > 10);
        CHECK(plainMiss > 0.1); // the glide is audible: without it the crossings are missed
    }
}

TEST_CASE("The amplitude envelope the engine plays is the drawn one", "[engine][truth]") {
    // Force 0 holds the pitch at Tune: each half-cycle's peak is the envelope there.
    Setup s = cleanCore(CoreTopology::sine);
    s.params[ParamId::force] = 0.0f;
    s.params[ParamId::envAttack] = 0.6f;
    s.params[ParamId::envPunch] = -0.4f;
    s.params[ParamId::envTail] = 0.5f;
    s.params[ParamId::lengthMs] = 200.0f;
    const auto r = play(s, 0.8f);
    const hba::dsp::PreparedEnvelope amp{s.patch.ampCurve};
    const double length = static_cast<double>(r.tel.hit.lengthMs) * 0.001;
    const double out = hba::dsp::dbToGain(-12.0);
    const double f0 = r.tel.hit.baseHz;
    int checked = 0;
    for (std::size_t i = 96; i < static_cast<std::size_t>(0.95 * length * kFs); i += 7) {
        const double t = (static_cast<double>(i) - r.latency) / kFs;
        const double phase = std::sin(2.0 * kick::kPi * f0 * t);
        if (std::abs(phase) < 0.7)
            continue;
        const double drawn = kick::envelope(amp, t, length, 0.0, 0.6, -0.4, 0.5) * 0.8 * out * phase;
        CAPTURE(t, drawn);
        CHECK(static_cast<double>(r.out.left[i]) == Approx(drawn).epsilon(0.01));
        ++checked;
    }
    CHECK(checked > 400);
}

TEST_CASE("The harmonic partials decay as drawn, relative to the fundamental", "[engine][truth]") {
    for (const int k : {3, 5}) {
        Setup s = cleanCore(CoreTopology::harmonic);
        s.params[ParamId::force] = 0.0f;
        s.params[ParamId::harmTilt] = 0.4f;
        s.params[ParamId::lengthMs] = 300.0f;
        for (const auto id : {ParamId::harm2, ParamId::harm3, ParamId::harm4, ParamId::harm5, ParamId::harm6})
            s.params[id] = 0.0f;
        s.params[static_cast<ParamId>(static_cast<int>(ParamId::harm2) + k - 2)] = 0.5f;
        s.params[ParamId::headroomMode] = static_cast<float>(HeadroomMode::zero);
        Setup sub = s;
        sub.params[ParamId::bodyLevel] = 0.0f;
        Setup body = s;
        body.params[ParamId::subLevel] = 0.0f;
        const auto a = play(sub, 1.0f, 14400);
        const auto b = play(body, 1.0f, 14400);
        const double f0 = a.tel.hit.baseHz;
        const double length = static_cast<double>(a.tel.hit.lengthMs) * 0.001;
        // The drawn partial and fundamental, synthesised from the formulas and measured the same way.
        const hba::dsp::PreparedEnvelope amp{s.patch.ampCurve};
        std::vector<float> drawnSub(a.out.left.size()), drawnBody(a.out.left.size());
        for (std::size_t i = 0; i < drawnSub.size(); ++i) {
            const double t = (static_cast<double>(i) - a.latency) / kFs;
            if (t < 0.0 || t >= length)
                continue;
            const double e = kick::envelope(amp, t, length, 0.0, 0.0, 0.0, 0.0);
            drawnSub[i] = static_cast<float>(e * std::sin(2.0 * kick::kPi * f0 * t));
            drawnBody[i] = static_cast<float>(0.5 * kick::harmonicDecay(k, t / length, 0.4) * e *
                                              std::sin(2.0 * kick::kPi * k * f0 * t));
        }
        for (const double t : {0.03, 0.08, 0.15}) {
            const auto n = static_cast<std::size_t>(2.0 * kFs / f0);
            const auto from = static_cast<std::size_t>(t * kFs + a.latency) - n / 2;
            const double ratio = amplitudeAt(b.out.left, k * f0, from, n) / amplitudeAt(a.out.left, f0, from, n);
            const double drawn = amplitudeAt(drawnBody, k * f0, from, n) / amplitudeAt(drawnSub, f0, from, n);
            CAPTURE(k, t, ratio, drawn);
            CHECK(ratio == Approx(drawn).epsilon(0.01));
        }
    }
}

TEST_CASE("The membrane's modes sit at the drawn ratios, levels and decays", "[engine][truth]") {
    // The modes alone (a held pitch leaves the fundamental no Body share), against the modes synthesised from
    // the formulas, measured the same way at each mode's frequency.
    for (const double tension : {0.0, 0.5, 1.0}) {
        Setup s = cleanCore(CoreTopology::membrane);
        s.params[ParamId::force] = 0.0f;
        s.params[ParamId::tension] = static_cast<float>(tension);
        s.params[ParamId::subLevel] = 0.0f;
        const auto r = play(s, 1.0f, 9600);
        const double f0 = r.tel.hit.baseHz;
        const double length = static_cast<double>(r.tel.hit.lengthMs) * 0.001;
        const hba::dsp::PreparedEnvelope amp{s.patch.ampCurve};
        const double out = hba::dsp::dbToGain(-12.0);
        std::vector<float> drawn(r.out.left.size(), 0.0f);
        for (std::size_t i = 0; i < drawn.size(); ++i) {
            const double t = (static_cast<double>(i) - r.latency) / kFs;
            if (t < 0.0 || t >= length)
                continue;
            double sum = 0.0;
            for (int m = 1; m < kick::kMembraneModes; ++m) {
                const double hz = f0 * kick::membraneRatio(m, tension);
                // The engine's mode phase leads by one sample (it advances before it plays).
                sum += kick::membraneLevel(m, tension) * std::exp(-t / kick::membraneDecaySec(m)) *
                       std::sin(2.0 * kick::kPi * hz * (t + 1.0 / kFs));
            }
            drawn[i] = static_cast<float>(sum * kick::envelope(amp, t, length, 0.0, 0.0, 0.0, 0.0) * out);
        }
        for (int m = 1; m < kick::kMembraneModes; ++m) {
            const double hz = f0 * kick::membraneRatio(m, tension);
            for (const double offsetHz : {-6.0, 0.0, 6.0}) {
                CAPTURE(tension, m, hz, offsetHz);
                CHECK(amplitudeAt(r.out.left, hz + offsetHz, 200, 2400) ==
                      Approx(amplitudeAt(drawn, hz + offsetHz, 200, 2400)).epsilon(0.02));
            }
        }
    }
}

TEST_CASE("The beater rings at its drawn partial and decay", "[engine][truth]") {
    Setup s;
    s.patch.routes = {};
    auto& p = s.params;
    p[ParamId::subLevel] = 0.0f;
    p[ParamId::bodyLevel] = 0.0f;
    p[ParamId::clickLevel] = 1.0f;
    p[ParamId::fmDepth] = 0.0f;
    p[ParamId::noiseLevel] = 0.0f;
    p[ParamId::beaterType] = static_cast<float>(BeaterType::felt);
    p[ParamId::beaterHard] = 0.2f;
    p[ParamId::beaterTone] = 16000.0f;
    p[ParamId::disperseAmt] = 0.0f;
    p[ParamId::limitOn] = 0.0f;
    p[ParamId::outputDb] = -6.0f;
    const auto r = play(s, 1.0f, 4800);
    const auto spectrum = kick::beaterSpectrum(BeaterType::felt, 0.2);
    REQUIRE(spectrum.count == 1);
    const double hz = spectrum.partials[0].hz;
    CHECK(hz == Approx(140.0 + 420.0 * 0.2));
    // Its envelope falls by exp(-dt / tau) between two windows a time constant apart.
    const double tau = spectrum.partials[0].tauMs * 0.001;
    const auto n = static_cast<std::size_t>(2.0 * kFs / hz);
    const auto at = [&](double t) {
        return amplitudeAt(r.out.left, hz, static_cast<std::size_t>(t * kFs + r.latency), n);
    };
    const double t0 = 0.004;
    CHECK(at(t0 + tau) / at(t0) == Approx(std::exp(-1.0)).epsilon(0.05));
}

// The Impact page draws the Dirac beater as the spectrum of one sine cycle (kick::oneCycleMagnitude) through the
// beater's low-pass: the engine's click layer, alone, has that shape.
TEST_CASE("The Dirac beater's spectrum is one sine cycle's, through its tone filter", "[engine][truth]") {
    Setup s;
    s.patch.routes = {};
    auto& p = s.params;
    p[ParamId::subLevel] = 0.0f;
    p[ParamId::bodyLevel] = 0.0f;
    p[ParamId::clickLevel] = 1.0f;
    p[ParamId::fmDepth] = 0.0f;
    p[ParamId::noiseLevel] = 0.0f;
    p[ParamId::beaterType] = static_cast<float>(BeaterType::dirac);
    p[ParamId::beaterHard] = 0.5f;
    p[ParamId::beaterTone] = 9000.0f;
    p[ParamId::disperseAmt] = 0.0f;
    p[ParamId::phaseRotate] = 0.0f;
    p[ParamId::limitOn] = 0.0f;
    p[ParamId::outputDb] = -12.0f;
    const auto r = play(s, 1.0f, 4800);
    const auto spectrum = kick::beaterSpectrum(BeaterType::dirac, 0.5);
    const double width = spectrum.diracWidthMs, f0 = 1000.0 / width;
    const auto measured = [&](double hz) {
        std::complex<double> x;
        for (std::size_t n = 0; n < r.out.left.size(); ++n)
            x += static_cast<double>(r.out.left[n]) *
                 std::polar(1.0, -2.0 * kick::kPi * hz * static_cast<double>(n) / kFs);
        return std::abs(x);
    };
    const auto drawn = [&](double hz) {
        const double fc = kick::beaterFilterHz(9000.0, kFs);
        return kick::oneCycleMagnitude(hz, width) * std::abs(kick::svfLowpass(hz, fc, kick::kBeaterQ, kFs));
    };
    // Away from the shape's nulls (whole multiples of 1 / width above the first), within 0.25 dB.
    for (const double hz : {200.0, 500.0, 0.75 * f0, 1.5 * f0, 2.5 * f0, 3.5 * f0}) {
        INFO(hz << " Hz");
        CHECK(20.0 * std::log10(measured(hz) / measured(f0)) ==
              Approx(20.0 * std::log10(drawn(hz) / drawn(f0))).margin(0.25));
    }
}

TEST_CASE("The sweep splits between Sub and Body as drawn", "[engine][truth]") {
    Setup s = cleanCore(CoreTopology::sine);
    Setup subOnly = s;
    subOnly.params[ParamId::bodyLevel] = 0.0f;
    Setup bodyOnly = s;
    bodyOnly.params[ParamId::subLevel] = 0.0f;
    const auto a = play(subOnly);
    const auto b = play(bodyOnly);
    const hba::dsp::PreparedEnvelope curve{s.patch.pitchCurve};
    const double length = static_cast<double>(a.tel.hit.lengthMs) * 0.001;
    const double base = a.tel.hit.baseHz;
    const double sweep = a.tel.hit.sweepOctaves;
    const double endY = static_cast<double>(s.patch.pitchCurve.nodes[3].y);
    int checked = 0;
    for (std::size_t i = 100; i < static_cast<std::size_t>(0.05 * kFs); ++i) {
        if (std::abs(a.out.left[i]) < 0.05)
            continue;
        const double t = (static_cast<double>(i) - a.latency) / kFs;
        const double hz = kick::pitchHz(curve, t / length, base, endY, sweep);
        const auto split = kick::fundamentalSplit(CoreTopology::sine, hz, base);
        CAPTURE(t, hz);
        CHECK(static_cast<double>(b.out.left[i]) / static_cast<double>(a.out.left[i]) ==
              Approx(split.body / split.sub).margin(0.02));
        ++checked;
    }
    CHECK(checked > 200);
}

TEST_CASE("The zero-phase box turns each partial down by the drawn bell as its pitch passes", "[engine][truth]") {
    Setup s = cleanCore(CoreTopology::sine);
    s.params[ParamId::subLevel] = 0.0f;
    Setup boxed = s;
    boxed.params[ParamId::boxCutDb] = 9.0f;
    boxed.params[ParamId::boxCutHz] = 300.0f;
    const auto a = play(s);
    const auto b = play(boxed);
    const hba::dsp::PreparedEnvelope curve{s.patch.pitchCurve};
    const double length = static_cast<double>(a.tel.hit.lengthMs) * 0.001;
    const double endY = static_cast<double>(s.patch.pitchCurve.nodes[3].y);
    int checked = 0;
    for (std::size_t i = 60; i < static_cast<std::size_t>(0.03 * kFs); ++i) {
        if (std::abs(a.out.left[i]) < 0.02)
            continue;
        const double t = (static_cast<double>(i) - a.latency) / kFs;
        const double hz = kick::pitchHz(curve, t / length, a.tel.hit.baseHz, endY, a.tel.hit.sweepOctaves);
        CAPTURE(t, hz);
        CHECK(static_cast<double>(b.out.left[i]) / static_cast<double>(a.out.left[i]) ==
              Approx(kick::zeroPhaseDip(hz, 300.0, 9.0)).epsilon(0.02));
        ++checked;
    }
    CHECK(checked > 100);
}
