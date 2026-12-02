// SPDX-License-Identifier: AGPL-3.0-or-later
// Truth tests: every picture Pole Field's editor draws is measured against the engine's own classes, playing sines
// through them (hba/dsp/probe.h) or reading their impulse responses, with the tolerance stated in each test.
//
//   - The filterbank's magnitude and phase (pf::response::latticeResponse) against the engine's PoleZeroLattice
//     (pole_zero.h) running the sections the engine builds, every topology, pole count and drive position, at
//     2x, 4x and 8x of 44.1, 48 and 96 kHz.
//   - The poles and zeros drawn on the z-plane (pf::response::zPoint) against the poles and zeros of a section's
//     measured impulse response (Prony's method on the engine's own section).
//   - The drive: its small-signal response and its static transfer (pf::response::driveResponse, driveTransfer)
//     against the engine's Saturator (fold.h).
//   - The sub lock: the LR4 split, its all-pass and the Fit rotator against hba::dsp's classes the engine runs.
//   - The whole effect (pf::response::EffectResponse, magnitude and phase in each channel) against Engine::process.
#include "fold.h"
#include "pole_zero.h"

#include "pf/engine.h"
#include "pf/response.h"

#include <hba/dsp/crossover.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <memory>
#include <numbers>
#include <vector>

namespace {

using Complex = std::complex<double>;
namespace probe = hba::dsp::probe;
namespace response = pf::response;

constexpr double kPi = std::numbers::pi;

double dbOf(Complex h) { return probe::toDb(std::abs(h)); }
double phaseDiffDeg(Complex measured, Complex drawn) { return std::arg(measured / drawn) * 180.0 / kPi; }

// Frequencies a picture draws, 30 Hz .. 18 kHz, log spaced.
std::vector<double> pictureFrequencies(int count) {
    std::vector<double> out;
    for (int i = 0; i < count; ++i)
        out.push_back(30.0 * std::pow(18000.0 / 30.0, static_cast<double>(i) / (count - 1)));
    return out;
}

struct Worst {
    double db = 0.0, deg = 0.0;
    void take(Complex measured, Complex drawn) {
        db = std::max(db, std::abs(dbOf(measured) - dbOf(drawn)));
        deg = std::max(deg, std::abs(phaseDiffDeg(measured, drawn)));
    }
};

// The engine's lattice playing `lattice` at `osRate` with `setting`, one sample at a time at a tiny level (the
// sections, guards and shapers are linear there).
Complex measureLattice(const pf::ResolvedLattice& lattice, const response::LatticeSetting& setting, double hz,
                       double osRate) {
    auto lat = std::make_unique<pf::dsp::PoleZeroLattice>();
    lat->prepare(osRate);
    std::array<pf::dsp::PoleZeroCoefs, pf::kNumStages> coefs{};
    std::array<double, pf::kNumStages> mix{};
    for (int s = 0; s < pf::kNumStages; ++s) {
        coefs[static_cast<std::size_t>(s)] =
            pf::dsp::PoleZeroCoefs::make(lattice.stages[static_cast<std::size_t>(s)], osRate);
        mix[static_cast<std::size_t>(s)] = s < setting.stages ? 1.0 : 0.0;
    }
    constexpr double kLevel = 1.0e-4;
    const auto process = [&](double x) {
        return lat->process(x * kLevel, coefs, mix, static_cast<double>(setting.stages), setting.topology,
                            static_cast<double>(lattice.makeupLinear), setting.drive, setting.asym, setting.foldType,
                            setting.drivePos) /
               kLevel;
    };
    return probe::responseAt(process, hz, osRate, 0.6, 24);
}

} // namespace

TEST_CASE("Truth: the filterbank's magnitude and phase are the engine's lattice, 0.05 dB and 1 degree", "[truth]") {
    // Tolerance 0.05 dB and 1 degree: the formula is the exact digital response of the sections the engine builds
    // (bilinear TPT sections at the oversampled rate, the makeup spread as the engine spreads it, the shapers'
    // small-signal gain, the exit DC blocker and the two-sample alignment). Measured at -80 dBFS, where the
    // sections' resonance damping and the soft guards are linear.
    struct Case {
        int cube;
        float x, y, z, freq, res, transform;
        pf::Topology topology;
        int stages;
        pf::DrivePos pos;
        double drive, asym;
        pf::FoldType fold;
        double rate;
        int factor;
    };
    using T = pf::Topology;
    using D = pf::DrivePos;
    using F = pf::FoldType;
    const std::array<Case, 12> cases{{
        {0, 0.36f, 0.28f, 0.18f, 0.0f, 0.62f, 0.0f, T::serial, 7, D::inter, 0.0, 0.0, F::tube, 48000.0, 4},
        {0, 0.0f, 1.0f, 0.0f, -12.0f, 1.0f, 0.4f, T::serial, 7, D::inter, 0.34, 0.14, F::tube, 48000.0, 4},
        {5, 1.0f, 0.0f, 1.0f, 7.0f, 0.2f, -0.6f, T::hybrid, 6, D::inter, 0.5, 0.3, F::buchla, 44100.0, 2},
        {10, 0.5f, 0.5f, 0.5f, 0.0f, 0.55f, 0.0f, T::parallel, 7, D::inter, 0.2, 0.0, F::sine, 48000.0, 8},
        {3, 0.2f, 0.8f, 0.6f, 24.0f, 0.9f, 1.0f, T::serial, 4, D::pre, 0.6, 0.5, F::clip, 96000.0, 2},
        {7, 0.9f, 0.1f, 0.3f, -24.0f, 0.4f, -1.0f, T::serial, 2, D::post, 0.15, 0.8, F::asymSoft, 44100.0, 4},
        {2, 0.6f, 0.6f, 0.0f, 0.0f, 0.7f, 0.2f, T::hybrid, 7, D::pre, 0.0, 0.0, F::tube, 48000.0, 2},
        {8, 0.3f, 0.7f, 1.0f, 3.0f, 0.62f, 0.0f, T::parallel, 4, D::post, 0.45, 0.2, F::parabolic, 96000.0, 4},
        {6, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, T::serial, 7, D::inter, 0.9, 0.0, F::fold, 48000.0, 8},
        {9, 1.0f, 1.0f, 1.0f, -6.0f, 1.0f, 0.5f, T::hybrid, 4, D::post, 0.25, 1.0, F::bounce, 44100.0, 8},
        {4, 0.5f, 0.2f, 0.8f, 12.0f, 0.5f, -0.3f, T::parallel, 6, D::pre, 0.7, 0.0, F::wrap, 48000.0, 4},
        {1, 0.4f, 0.9f, 0.4f, 0.0f, 0.8f, 0.0f, T::serial, 6, D::inter, 0.05, 0.0, F::asymTube, 96000.0, 4},
    }};
    Worst worst;
    for (const auto& c : cases) {
        const auto lattice = pf::resolveLattice(c.cube, c.x, c.y, c.z, c.freq, c.res, c.transform, 0.0f, nullptr,
                                                c.stages, static_cast<int>(c.topology));
        response::LatticeSetting setting;
        setting.topology = c.topology;
        setting.stages = c.stages;
        setting.drivePos = c.pos;
        setting.drive = c.drive;
        setting.asym = c.asym;
        setting.foldType = c.fold;
        const double osRate = c.rate * c.factor;
        for (double hz : pictureFrequencies(14)) {
            const Complex measured = measureLattice(lattice, setting, hz, osRate);
            const Complex drawn = response::latticeResponse(lattice, setting, hz, osRate);
            CAPTURE(c.cube, static_cast<int>(c.topology), c.stages, static_cast<int>(c.pos), c.drive, c.rate, c.factor,
                    hz, dbOf(measured), dbOf(drawn), phaseDiffDeg(measured, drawn));
            CHECK(std::abs(dbOf(measured) - dbOf(drawn)) < 0.05);
            CHECK(std::abs(phaseDiffDeg(measured, drawn)) < 1.0);
            worst.take(measured, drawn);
        }
    }
    WARN("filterbank: worst " << worst.db << " dB, " << worst.deg << " degrees over 12 settings x 14 frequencies");
}

TEST_CASE("Truth: the z-plane's poles and zeros are where the engine's sections ring and cancel", "[truth]") {
    // Prony's method on a section's impulse response, run through the engine's own lattice (one section, makeup 1,
    // the drive bypassed): the exit DC blocker and the two-sample alignment are divided out exactly, the tail's
    // recursion gives the poles and the first three samples the zeros, at the oversampled rate. Unwarped (the
    // bilinear transform's inverse) they give each section's pole and zero frequency and Q, which zPoint maps to
    // the host rate; the drawn point must be that point: angle within 0.001 rad, radius within 0.001.
    double worstAngle = 0.0, worstRadius = 0.0;
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        const double osRate = rate * 4.0;
        for (int cube : {0, 3, 5, 10}) {
            for (float res : {0.0f, 0.62f, 1.0f}) {
                const auto lattice = pf::resolveLattice(cube, 0.3f, 0.6f, 0.4f, 0.0f, res, 0.2f, 0.0f);
                for (int s = 0; s < pf::kNumStages; ++s) {
                    const auto& spec = lattice.stages[static_cast<std::size_t>(s)];
                    auto lat = std::make_unique<pf::dsp::PoleZeroLattice>();
                    lat->prepare(osRate);
                    std::array<pf::dsp::PoleZeroCoefs, pf::kNumStages> coefs{};
                    coefs[0] = pf::dsp::PoleZeroCoefs::make(spec, osRate);
                    std::array<double, pf::kNumStages> mix{1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
                    constexpr int kLength = 1 << 16;
                    std::vector<double> y(kLength);
                    for (int n = 0; n < kLength; ++n)
                        y[static_cast<std::size_t>(n)] =
                            lat->process(n == 0 ? 1.0e-3 : 0.0, coefs, mix, 1.0, pf::Topology::serial, 1.0, 0.0, 0.0,
                                         pf::FoldType::tube, pf::DrivePos::inter) *
                            1.0e3;
                    // Undo the exit DC blocker (y = h - h[-1] + r y[-1]) and the two samples of alignment.
                    const double r = std::exp(-2.0 * kPi * 10.0 / osRate);
                    std::vector<double> h(kLength - 2);
                    double prevH = 0.0;
                    for (int n = 2; n < kLength; ++n) {
                        const double yn = y[static_cast<std::size_t>(n)];
                        const double yp = y[static_cast<std::size_t>(n - 1)];
                        prevH = yn - r * yp + prevH;
                        h[static_cast<std::size_t>(n - 2)] = prevH;
                    }
                    // Poles: h[n] = -a1 h[n-1] - a2 h[n-2] for n >= 3, least squares over the ringing.
                    double s11 = 0, s12 = 0, s22 = 0, t1 = 0, t2 = 0;
                    const int fit = std::min<int>(static_cast<int>(h.size()), 4000);
                    for (int n = 3; n < fit; ++n) {
                        const double h1 = h[static_cast<std::size_t>(n - 1)], h2 = h[static_cast<std::size_t>(n - 2)];
                        const double hn = h[static_cast<std::size_t>(n)];
                        s11 += h1 * h1;
                        s12 += h1 * h2;
                        s22 += h2 * h2;
                        t1 += -hn * h1;
                        t2 += -hn * h2;
                    }
                    const double det = s11 * s22 - s12 * s12;
                    const double a1 = (t1 * s22 - t2 * s12) / det, a2 = (s11 * t2 - s12 * t1) / det;
                    const double b0 = h[0], b1 = h[1] + a1 * h[0], b2 = h[2] + a1 * h[1] + a2 * h[0];
                    // Each quadratic's upper root, back through the bilinear transform to frequency and Q.
                    const auto unwarp = [osRate](double c2, double c1, double c0) {
                        const Complex disc = std::sqrt(Complex{c1 * c1 - 4.0 * c2 * c0});
                        Complex z = (-c1 + disc) / (2.0 * c2);
                        if (z.imag() < 0.0)
                            z = std::conj(z);
                        const Complex sn = (z - 1.0) / (z + 1.0);
                        const double g = std::abs(sn);
                        const double k = -2.0 * sn.real() / g;
                        return std::pair{std::atan(g) * osRate / kPi, 1.0 / k};
                    };
                    const auto [poleHz, poleQ] = unwarp(1.0, a1, a2);
                    const auto [zeroHz, zeroQ] = unwarp(b0, b1, b2);
                    pf::SectionSpec measured{static_cast<float>(poleHz), static_cast<float>(poleQ),
                                             static_cast<float>(zeroHz), static_cast<float>(zeroQ)};
                    const auto drawn = response::zPoint(spec, rate);
                    const auto heard = response::zPoint(measured, rate);
                    CAPTURE(rate, cube, res, s, spec.poleHz, poleHz, spec.poleQ, poleQ, spec.zeroHz, zeroHz, spec.zeroQ,
                            zeroQ);
                    CHECK(std::abs(drawn.poleTheta - heard.poleTheta) < 1.0e-3f);
                    CHECK(std::abs(drawn.poleR - heard.poleR) < 1.0e-3f);
                    CHECK(std::abs(drawn.zeroTheta - heard.zeroTheta) < 1.0e-3f);
                    CHECK(std::abs(drawn.zeroR - heard.zeroR) < 1.0e-3f);
                    worstAngle = std::max({worstAngle, static_cast<double>(std::abs(drawn.poleTheta - heard.poleTheta)),
                                           static_cast<double>(std::abs(drawn.zeroTheta - heard.zeroTheta))});
                    worstRadius = std::max({worstRadius, static_cast<double>(std::abs(drawn.poleR - heard.poleR)),
                                            static_cast<double>(std::abs(drawn.zeroR - heard.zeroR))});
                }
            }
        }
    }
    WARN("z-plane: worst angle " << worstAngle << " rad, worst radius " << worstRadius);
}

TEST_CASE("Truth: the drive's small-signal response is the engine's shaper, 0.05 dB and 1 degree", "[truth]") {
    Worst worst;
    for (const double osRate : {88200.0, 192000.0, 384000.0}) {
        for (int type = 0; type < static_cast<int>(pf::choices::foldType.size()); ++type) {
            if (static_cast<pf::FoldType>(type) == pf::FoldType::rectifier)
                continue; // even: no slope at rest, no small-signal fundamental to draw
            for (const double drive : {0.0, 0.1, 0.34, 0.8}) {
                for (const double asym : {0.0, 0.5}) {
                    pf::dsp::Saturator sat;
                    sat.prepare(osRate);
                    constexpr double kLevel = 1.0e-4;
                    const auto fold = static_cast<pf::FoldType>(type);
                    const auto process = [&](double x) { return sat.process(x * kLevel, drive, asym, fold) / kLevel; };
                    for (double hz : {40.0, 200.0, 1000.0, 5000.0, 16000.0}) {
                        const Complex measured = probe::responseAt(process, hz, osRate, 0.3, 24);
                        const Complex drawn = response::driveResponse(fold, drive, asym, hz, osRate);
                        CAPTURE(osRate, type, drive, asym, hz, dbOf(measured), dbOf(drawn));
                        CHECK(std::abs(dbOf(measured) - dbOf(drawn)) < 0.05);
                        CHECK(std::abs(phaseDiffDeg(measured, drawn)) < 1.0);
                        worst.take(measured, drawn);
                    }
                }
            }
        }
    }
    WARN("drive small-signal: worst " << worst.db << " dB, " << worst.deg << " degrees");
}

TEST_CASE("Truth: the drive's transfer curve is what the engine's shaper does to a slow full-scale sine", "[truth]") {
    // A 30 Hz sine at +-1.5 (past full scale) at 192 kHz through the engine's Saturator, against the drawn transfer
    // applied to the input one sample late, its shaped part through the same 10 Hz DC blocker the shaper has (the
    // curve is drawn with the offset's DC removed at rest). Tolerance 0.01 of full scale: ADAA2 reads the curve as
    // the mean over three samples, which rounds the hard clip's corners and the folds' peaks by about that much at
    // this rate.
    constexpr double osRate = 192000.0;
    double worstErr = 0.0;
    for (int type = 0; type < static_cast<int>(pf::choices::foldType.size()); ++type) {
        for (const double drive : {0.1, 0.34, 0.7}) {
            for (const double asym : {0.0, 0.6}) {
                const auto fold = static_cast<pf::FoldType>(type);
                pf::dsp::Saturator sat;
                sat.prepare(osRate);
                hba::dsp::DcBlocker dc;
                dc.prepare(10.0, osRate);
                const auto stage = response::driveStage(drive, asym);
                const int total = static_cast<int>(osRate * 0.5);
                std::vector<double> diff(static_cast<std::size_t>(total)), shapedAt(diff.size());
                double prevX = 0.0;
                for (int n = 0; n < total; ++n) {
                    const double x = 1.5 * std::sin(2.0 * kPi * 30.0 * n / osRate);
                    const double y = sat.process(x, drive, asym, fold);
                    // The drawn curve split back into its dry and shaped parts.
                    const double curve = response::driveTransfer(fold, drive, asym, prevX);
                    const double shaped = (curve - (1.0 - stage.blend) * prevX) / (stage.blend * stage.comp);
                    const double expected = (1.0 - stage.blend) * prevX + stage.blend * stage.comp * dc.process(shaped);
                    diff[static_cast<std::size_t>(n)] = std::abs(y - expected);
                    shapedAt[static_cast<std::size_t>(n)] = shaped;
                    prevX = x;
                }
                double err = 0.0;
                for (int n = total / 2; n < total - 2; ++n) { // the DC blocker settled
                    bool nearJump = false;
                    for (int k = n - 2; k <= n + 2; ++k)
                        nearJump = nearJump || std::abs(shapedAt[static_cast<std::size_t>(k)] -
                                                        shapedAt[static_cast<std::size_t>(k - 1)]) > 0.25;
                    if (!nearJump)
                        err = std::max(err, diff[static_cast<std::size_t>(n)]);
                }
                CAPTURE(type, drive, asym, err);
                CHECK(err < 0.01);
                worstErr = std::max(worstErr, err);
            }
        }
    }
    WARN("drive transfer: worst " << worstErr << " of full scale");
}

TEST_CASE("Truth: the sub lock's split, all-pass and Fit are the engine's classes, 0.01 dB and 0.1 degree", "[truth]") {
    Worst worst;
    double worstLead = 0.0;
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        for (const double split : {40.0, 110.0, 250.0}) {
            const auto c = hba::dsp::butterworth(split, rate);
            for (double hz : {20.0, 40.0, 80.0, 110.0, 160.0, 300.0, 1000.0, 5000.0}) {
                hba::dsp::Lr4Split lowSplit, highSplit;
                const Complex low = probe::responseAt(
                    [&](double x) {
                        double lo = 0.0, hi = 0.0;
                        lowSplit.process(c, x, lo, hi);
                        return lo;
                    },
                    hz, rate);
                const Complex high = probe::responseAt(
                    [&](double x) {
                        double lo = 0.0, hi = 0.0;
                        highSplit.process(c, x, lo, hi);
                        return hi;
                    },
                    hz, rate);
                hba::dsp::Lr4Allpass ap;
                const Complex all = probe::responseAt([&](double x) { return ap.process(c, x); }, hz, rate);
                CAPTURE(rate, split, hz);
                for (const auto& [m, d] : {std::pair{low, response::lr4Low(hz, split, rate)},
                                           std::pair{high, response::lr4High(hz, split, rate)},
                                           std::pair{all, response::lr4Allpass(hz, split, rate)}}) {
                    if (std::abs(d) < 1.0e-3) // below -60 dB: the band is gone, its phase meaningless
                        continue;
                    CHECK(std::abs(dbOf(m) - dbOf(d)) < 0.01);
                    CHECK(std::abs(phaseDiffDeg(m, d)) < 0.1);
                    worst.take(m, d);
                }
            }
        }
        for (const double fit : {0.0, 45.0, 90.0, 180.0, 270.0}) {
            for (double hz : {20.0, 50.0, 110.0, 250.0, 400.0, 2000.0}) {
                hba::dsp::PhaseRotator rot, ref;
                rot.prepare(rate);
                ref.prepare(rate);
                const double a = fit * kPi / 180.0;
                const Complex turned = probe::responseAt(
                    [&](double x) { return rot.processCosSin(x, std::cos(a), std::sin(a)); }, hz, rate);
                const Complex reference =
                    probe::responseAt([&](double x) { return ref.processReference(x); }, hz, rate);
                CAPTURE(rate, fit, hz);
                CHECK(std::abs(dbOf(turned) - dbOf(response::rotatorResponse(hz, rate, fit))) < 0.01);
                CHECK(std::abs(phaseDiffDeg(turned, response::rotatorResponse(hz, rate, fit))) < 0.1);
                CHECK(std::abs(phaseDiffDeg(reference, response::rotatorReference(hz, rate))) < 0.1);
                // What the editor says Fit does below the split: the sub leads the body by Fit, within the rotator's
                // stated 0.15 degrees from 20 to 400 Hz.
                if (hz <= 400.0) {
                    const double lead = std::arg(turned / reference) * 180.0 / kPi;
                    const double want = std::remainder(fit, 360.0);
                    CHECK(std::abs(std::remainder(lead - want, 360.0)) < 0.2);
                    CHECK(std::abs(std::remainder(response::subPhaseLead(hz, rate, fit) - want, 360.0)) < 0.2);
                    worstLead = std::max(worstLead, std::abs(std::remainder(lead - want, 360.0)));
                }
            }
        }
    }
    WARN("sub lock: worst " << worst.db << " dB, " << worst.deg << " degrees; Fit off by at most " << worstLead
                            << " degrees from 20 to 400 Hz");
}

namespace {
// The whole engine at `hz`, left and right, from a mono sine at -60 dBFS, its latency's limiter look-ahead divided
// out (the formula leaves it out; the host compensates the latency the plug-in reports).
response::Stereo measureEngine(const pf::Params& params, double rate, int factor, double hz) {
    auto engine = std::make_unique<pf::Engine>();
    engine->prepare(rate, 64, factor);
    engine->setRoutes({});
    constexpr double kLevel = 1.0e-3;
    const double w = 2.0 * kPi * hz / rate;
    const double period = rate / hz;
    const auto settle = static_cast<int>(std::ceil(std::max(0.6 * rate, 40.0 * period)));
    const auto n = static_cast<int>(std::lround(24.0 * period));
    const int total = settle + n;
    std::vector<float> l(static_cast<std::size_t>(total)), r(l.size());
    for (int i = 0; i < total; ++i)
        l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] =
            static_cast<float>(kLevel * std::sin(w * static_cast<double>(i)));
    std::vector<float> outL = l, outR = r;
    for (int pos = 0; pos < total; pos += 64)
        engine->process(params, {172.0, 0.0, false}, outL.data() + pos, outR.data() + pos, std::min(64, total - pos));
    Complex in{}, yl{}, yr{};
    for (int i = 0; i < n; ++i) {
        const auto k = static_cast<std::size_t>(settle + i);
        const double hann = 0.5 - 0.5 * std::cos(2.0 * kPi * i / n);
        const Complex bin = std::polar(hann, -w * static_cast<double>(settle + i));
        in += static_cast<double>(l[k]) * bin;
        yl += static_cast<double>(outL[k]) * bin;
        yr += static_cast<double>(outR[k]) * bin;
    }
    hba::dsp::Oversampler os;
    os.prepare(factor);
    const double osLatency = os.latencyExact() + static_cast<double>(pf::dsp::PoleZeroLattice::kFixedOsLatency) /
                                                     static_cast<double>(factor);
    const int limiterLatency = engine->latencySamples() - static_cast<int>(std::lround(osLatency));
    const Complex undo = std::polar(1.0, w * limiterLatency);
    return {yl / in * undo, yr / in * undo};
}
} // namespace

TEST_CASE("Truth: the whole effect's response is what Engine::process plays, 0.05 dB and 1 degree", "[truth]") {
    // The drawn response of every path (the lattice in each channel, the sub lock's split, rotation and reference,
    // the routing, mix, input and output gain, and the oversampler's own measured round trip) against the engine.
    struct Case {
        int cube, topology, stages, routing, drivePos;
        float spread, drive, mix, fit, inGain, outGain;
        bool subLock;
        double rate;
        int quality;
    };
    const std::array<Case, 8> cases{{
        {0, 0, 3, 0, 1, 0.22f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, true, 48000.0, 1},
        {0, 0, 3, 0, 1, 0.6f, 0.34f, 1.0f, 90.0f, 3.0f, -2.0f, true, 48000.0, 1},
        {5, 1, 2, 0, 0, 0.0f, 0.2f, 0.5f, 0.0f, 0.0f, 0.0f, false, 44100.0, 0},
        {10, 2, 3, 1, 2, 0.4f, 0.1f, 1.0f, 200.0f, 0.0f, 0.0f, true, 96000.0, 0},
        {3, 0, 1, 2, 1, 0.3f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, true, 48000.0, 2},
        {7, 1, 3, 0, 1, 1.0f, 0.5f, 0.3f, 330.0f, -6.0f, 4.0f, true, 44100.0, 2},
        {8, 2, 2, 0, 0, 0.1f, 0.0f, 0.75f, 0.0f, 0.0f, 0.0f, false, 48000.0, 1},
        {1, 0, 3, 1, 1, 0.5f, 0.25f, 1.0f, 45.0f, 0.0f, 0.0f, true, 96000.0, 1},
    }};
    Worst worst;
    for (const auto& c : cases) {
        auto p = pf::Params::defaults();
        p[pf::ParamId::cube] = static_cast<float>(c.cube);
        p[pf::ParamId::topology] = static_cast<float>(c.topology);
        p[pf::ParamId::stages] = static_cast<float>(c.stages);
        p[pf::ParamId::stereoMode] = static_cast<float>(c.routing);
        p[pf::ParamId::drivePos] = static_cast<float>(c.drivePos);
        p[pf::ParamId::spread] = c.spread;
        p[pf::ParamId::drive] = c.drive;
        p[pf::ParamId::mix] = c.mix;
        p[pf::ParamId::fit] = c.fit;
        p[pf::ParamId::inputGain] = c.inGain;
        p[pf::ParamId::outputGain] = c.outGain;
        p[pf::ParamId::subLock] = c.subLock ? 1.0f : 0.0f;
        p[pf::ParamId::quality] = static_cast<float>(c.quality);
        p[pf::ParamId::motion] = 0.0f;
        const int factor = pf::kQualityFactors[static_cast<std::size_t>(c.quality)];
        const response::OversamplerResponse os(factor, c.rate);
        const response::EffectResponse drawn(p, nullptr, c.rate, factor, &os);
        for (double hz : pictureFrequencies(10)) {
            const auto measured = measureEngine(p, c.rate, factor, hz);
            const auto want = drawn.at(hz);
            CAPTURE(c.cube, c.topology, c.routing, c.subLock, c.mix, c.rate, factor, hz, dbOf(measured.left),
                    dbOf(want.left), phaseDiffDeg(measured.left, want.left), dbOf(measured.right), dbOf(want.right));
            CHECK(std::abs(dbOf(measured.left) - dbOf(want.left)) < 0.05);
            CHECK(std::abs(dbOf(measured.right) - dbOf(want.right)) < 0.05);
            CHECK(std::abs(phaseDiffDeg(measured.left, want.left)) < 1.0);
            CHECK(std::abs(phaseDiffDeg(measured.right, want.right)) < 1.0);
            worst.take(measured.left, want.left);
            worst.take(measured.right, want.right);
        }
    }
    WARN("whole effect: worst " << worst.db << " dB, " << worst.deg << " degrees over 8 settings x 10 frequencies");
}
