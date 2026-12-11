// SPDX-License-Identifier: AGPL-3.0-or-later
// Truth tests: every picture Pole Field's editor draws is measured against the engine's own classes, reading their
// impulse responses or playing sines through them (hba/dsp/probe.h), with the tolerance stated in each test.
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

// How long an impulse may ring before a test gives up on it: the sharpest section here, low and at full
// resonance, takes a few seconds.
constexpr double kImpulseLimit = 30.0;

// The engine's lattice playing `lattice` at `osRate` with `setting`: its impulse response at a tiny level (the
// sections, guards and shapers are linear there). A shaper with Asym rests off centre and its DC blocker takes
// 0.6 s to forget that it started, so the lattice plays silence that long first; two of it then play opposite
// impulses and half their difference is kept, which leaves out what the shapers add that is even.
probe::Impulse latticeImpulse(const pf::ResolvedLattice& lattice, const response::LatticeSetting& setting,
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
    const auto play = [&](pf::dsp::PoleZeroLattice& l, double x) {
        return l.process(x, coefs, mix, static_cast<double>(setting.stages), setting.topology,
                         static_cast<double>(lattice.makeupLinear), setting.drive, setting.asym, setting.foldType,
                         setting.drivePos);
    };
    for (long i = 0, settle = std::lround(0.6 * osRate); i < settle; ++i)
        (void)play(*lat, 0.0);
    const auto twin = std::make_unique<pf::dsp::PoleZeroLattice>(*lat);
    return probe::impulseResponse(
        [&](double x) { return (play(*lat, kLevel * x) - play(*twin, -kLevel * x)) / (2.0 * kLevel); }, osRate,
        kImpulseLimit);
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
    double longest = 0.0;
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
        const auto impulse = latticeImpulse(lattice, setting, osRate);
        {
            INFO("cube " << c.cube << " at " << c.rate << " Hz x" << c.factor << " still rings after " << kImpulseLimit
                         << " s: raise kImpulseLimit, or measure this setting with sines");
            REQUIRE(impulse.diedAway);
        }
        longest = std::max(longest, impulse.seconds());
        for (double hz : pictureFrequencies(14)) {
            const Complex measured = impulse.responseAt(hz);
            const Complex drawn = response::latticeResponse(lattice, setting, hz, osRate);
            CAPTURE(c.cube, static_cast<int>(c.topology), c.stages, static_cast<int>(c.pos), c.drive, c.rate, c.factor,
                    hz, dbOf(measured), dbOf(drawn), phaseDiffDeg(measured, drawn));
            CHECK(std::abs(dbOf(measured) - dbOf(drawn)) < 0.05);
            CHECK(std::abs(phaseDiffDeg(measured, drawn)) < 1.0);
            worst.take(measured, drawn);
        }
    }
    WARN("filterbank: worst " << worst.db << " dB, " << worst.deg
                              << " degrees over 12 settings x 14 frequencies; longest impulse " << longest << " s");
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
                    // As latticeImpulse: silence until the DC blocker has forgotten the start, then opposite
                    // impulses through two of it.
                    for (long i = 0, settle = std::lround(0.3 * osRate); i < settle; ++i)
                        (void)sat.process(0.0, drive, asym, fold);
                    pf::dsp::Saturator twin = sat;
                    const auto impulse = probe::impulseResponse(
                        [&](double x) {
                            return (sat.process(kLevel * x, drive, asym, fold) -
                                    twin.process(-kLevel * x, drive, asym, fold)) /
                                   (2.0 * kLevel);
                        },
                        osRate, kImpulseLimit);
                    {
                        INFO("fold " << type << " drive " << drive << " asym " << asym << " at " << osRate
                                     << " Hz still rings after " << kImpulseLimit
                                     << " s: raise kImpulseLimit, or measure this setting with sines");
                        REQUIRE(impulse.diedAway);
                    }
                    for (double hz : {40.0, 200.0, 1000.0, 5000.0, 16000.0}) {
                        const Complex measured = impulse.responseAt(hz);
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
// The whole engine's impulse response, left and right, with its limiter's look-ahead to divide out (the formula
// leaves it out; the host compensates the latency the plug-in reports). Two engines play 0.6 s of silence, which
// brings every smoother to its target, then opposite impulses at -60 dBFS in both channels; half their difference
// is kept, as latticeImpulse keeps it.
struct EngineImpulse {
    probe::Impulse left, right;
    int limiterLatency = 0;
    response::Stereo at(double hz) const {
        const Complex undo = std::polar(1.0, 2.0 * kPi * hz / left.sampleRate * limiterLatency);
        return {left.responseAt(hz) * undo, right.responseAt(hz) * undo};
    }
};

EngineImpulse engineImpulse(const pf::Params& params, double rate, int factor) {
    constexpr int kBlock = 64;
    constexpr double kLevel = 1.0e-3;
    struct Side {
        std::unique_ptr<pf::Engine> engine = std::make_unique<pf::Engine>();
        std::array<float, kBlock> l{}, r{};
    };
    std::array<Side, 2> sides;
    const auto playBlock = [&](Side& side, float first) {
        side.l.fill(0.0f);
        side.r.fill(0.0f);
        side.l[0] = side.r[0] = first;
        side.engine->process(params, {172.0, 0.0, false}, side.l.data(), side.r.data(), kBlock);
    };
    for (auto& side : sides) {
        side.engine->prepare(rate, kBlock, factor);
        side.engine->setRoutes({});
        for (int pos = 0; pos < static_cast<int>(0.6 * rate); pos += kBlock)
            playBlock(side, 0.0f);
    }
    std::size_t played = 0;
    const auto channels = probe::impulseResponses(
        [&](double x) {
            const std::size_t i = played++ % kBlock;
            if (i == 0) {
                playBlock(sides[0], static_cast<float>(kLevel * x));
                playBlock(sides[1], static_cast<float>(-kLevel * x));
            }
            const auto half = [&](const std::array<float, kBlock>& a, const std::array<float, kBlock>& b) {
                return (static_cast<double>(a[i]) - static_cast<double>(b[i])) / (2.0 * kLevel);
            };
            return std::array<double, 2>{half(sides[0].l, sides[1].l), half(sides[0].r, sides[1].r)};
        },
        rate, kImpulseLimit);
    EngineImpulse out{channels[0], channels[1]};
    hba::dsp::Oversampler os;
    os.prepare(factor);
    const double osLatency = os.latencyExact() + static_cast<double>(pf::dsp::PoleZeroLattice::kFixedOsLatency) /
                                                     static_cast<double>(factor);
    out.limiterLatency = sides[0].engine->latencySamples() - static_cast<int>(std::lround(osLatency));
    return out;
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
        const auto impulse = engineImpulse(p, c.rate, factor);
        {
            INFO("cube " << c.cube << " at " << c.rate << " Hz x" << factor << " still rings after " << kImpulseLimit
                         << " s: raise kImpulseLimit, or measure this setting with sines");
            REQUIRE(impulse.left.diedAway);
        }
        for (double hz : pictureFrequencies(10)) {
            const auto measured = impulse.at(hz);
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

namespace {
// What a slow sweep moves at one step: the largest change of any section's pole and zero (frequency and Q, as
// ratios) and of the makeup. They are everything the response depends on, through the formulas the tests above
// hold to the engine, so the picture moves only as they do. Its dB at one frequency is no measure of a jump: a
// notch or a narrow resonance sliding past it moves it 20 dB in a quarter semitone.
struct SweepStep {
    double section = 0.0; // |delta ln| of a section's pole or zero frequency or Q
    double makeupDb = 0.0;
    void take(const SweepStep& s) {
        section = std::max(section, s.section);
        makeupDb = std::max(makeupDb, s.makeupDb);
    }
};

SweepStep stepBetween(const pf::Params& a, const pf::Params& b) {
    SweepStep s;
    const auto la = response::playedLattice(a, nullptr, -1.0), lb = response::playedLattice(b, nullptr, -1.0);
    const auto ratio = [](float x, float y) { return std::abs(std::log(static_cast<double>(y) / x)); };
    for (std::size_t i = 0; i < la.stages.size(); ++i) {
        const auto &x = la.stages[i], &y = lb.stages[i];
        s.section = std::max({s.section, ratio(x.poleHz, y.poleHz), ratio(x.poleQ, y.poleQ), ratio(x.zeroHz, y.zeroHz),
                              ratio(x.zeroQ, y.zeroQ)});
    }
    s.makeupDb = std::abs(probe::toDb(lb.makeupLinear) - probe::toDb(la.makeupLinear));
    return s;
}

// The makeup is steep in places (0.4 dB in a quarter semitone, where poles leave the band it weighs) but a slope:
// split the step from `a` to `b` (which differ in `id` only) in 16 and each part moves it a 16th as much, where a
// jump would move it the whole way in one of them.
double makeupStepClose(const pf::Params& a, const pf::Params& b, pf::ParamId id) {
    double worst = 0.0;
    auto c = a;
    for (int j = 1; j <= 16; ++j) {
        auto d = a;
        d[id] = a[id] + (b[id] - a[id]) * static_cast<float>(j) / 16.0f;
        worst = std::max(worst, stepBetween(c, d).makeupDb);
        c = d;
    }
    return worst;
}

pf::Params sweepBase(int cube) {
    auto p = pf::Params::defaults();
    p[pf::ParamId::cube] = static_cast<float>(cube);
    p[pf::ParamId::motion] = 0.0f;
    p[pf::ParamId::drive] = 0.0f;
    return p;
}

double centreStepSt(const pf::Params& a, const pf::Params& b) {
    return 12.0 * std::log2(response::poleCentreHz(b, nullptr) / response::poleCentreHz(a, nullptr));
}
} // namespace

TEST_CASE("Truth: a slow sweep of X, Y, Z or Freq moves every section and the makeup a little at each step, never "
          "a jump",
          "[truth]") {
    // Every cube, X, Y and Z across their range in steps of 0.25% and Freq across +-48 semitones in quarter
    // semitones: whatever is set, the next step is a small move. A hop (a section changing which corner it
    // follows, a makeup that switches) moves these by octaves and decibels.
    SweepStep morph, shift;
    for (int cube = 0; cube < pf::kNumCubes; ++cube) {
        for (const auto id : {pf::ParamId::morphX, pf::ParamId::morphY, pf::ParamId::morphZ}) {
            auto a = sweepBase(cube);
            a[id] = 0.0f;
            for (int k = 1; k <= 400; ++k) {
                auto b = a;
                b[id] = static_cast<float>(k) / 400.0f;
                const auto s = stepBetween(a, b);
                CAPTURE(cube, static_cast<int>(id), b[id], s.section, s.makeupDb);
                CHECK(s.section < 0.01);
                CHECK(s.makeupDb < 0.5);
                if (s.makeupDb > 0.05)
                    CHECK(makeupStepClose(a, b, id) < 0.25 * s.makeupDb);
                morph.take(s);
                a = b;
            }
        }
        auto a = sweepBase(cube);
        a[pf::ParamId::freq] = -48.0f;
        for (int k = 1; k <= 384; ++k) {
            auto b = a;
            b[pf::ParamId::freq] = -48.0f + 0.25f * static_cast<float>(k);
            const auto s = stepBetween(a, b);
            CAPTURE(cube, b[pf::ParamId::freq], s.section, s.makeupDb);
            CHECK(s.section < 0.0145); // a quarter semitone is ln 2 / 48 = 0.0144
            CHECK(s.makeupDb < 0.5);
            if (s.makeupDb > 0.05)
                CHECK(makeupStepClose(a, b, pf::ParamId::freq) < 0.25 * s.makeupDb);
            shift.take(s);
            a = b;
        }
    }
    WARN("a 0.25% morph step: sections " << morph.section << ", makeup " << morph.makeupDb
                                         << " dB; a quarter-semitone Freq step: sections " << shift.section
                                         << ", makeup " << shift.makeupDb << " dB");
}

TEST_CASE("Truth: Freq's handle sits on the centre of the poles, never hops, and a drag lands it where it is dropped",
          "[truth]") {
    double worstMorph = 0.0, worstDrag = 0.0;
    for (int cube = 0; cube < pf::kNumCubes; ++cube) {
        // As the morph moves, the handle moves a little each step: never to another resonance.
        for (const auto id : {pf::ParamId::morphX, pf::ParamId::morphY, pf::ParamId::morphZ}) {
            auto a = sweepBase(cube);
            a[id] = 0.0f;
            for (int k = 1; k <= 400; ++k) {
                auto b = a;
                b[id] = static_cast<float>(k) / 400.0f;
                const double st = std::abs(centreStepSt(a, b));
                CAPTURE(cube, static_cast<int>(id), b[id], st);
                CHECK(st < 0.15);
                worstMorph = std::max(worstMorph, st);
                a = b;
            }
        }
        // With Freq it moves by Freq's own shift, never more and never back (less only where the poles meet their
        // 30 Hz..18.5 kHz bounds).
        auto a = sweepBase(cube);
        a[pf::ParamId::freq] = -pf::kFreqPlayedLimit;
        for (int k = 1; k <= 768; ++k) {
            auto b = a;
            b[pf::ParamId::freq] = -pf::kFreqPlayedLimit + 0.25f * static_cast<float>(k);
            const double st = centreStepSt(a, b);
            CAPTURE(cube, b[pf::ParamId::freq], st);
            CHECK(st > -1.0e-6);
            CHECK(st < 0.25 + 1.0e-4);
            a = b;
        }
        // Dragged across the picture in steps of a 40th of an octave, it lands under the pointer wherever Freq can
        // put it there, and Freq moves at most seven times the pointer's travel (one pole of seven still free).
        const auto base = sweepBase(cube);
        auto low = base, high = base;
        low[pf::ParamId::freq] = -pf::kFreqPlayedLimit;
        high[pf::ParamId::freq] = pf::kFreqPlayedLimit;
        const double reachLo = response::poleCentreHz(low, nullptr), reachHi = response::poleCentreHz(high, nullptr);
        double previous = response::freqForPoleCentre(base, nullptr, 20.0);
        for (int k = 1; k <= 400; ++k) {
            const double hz = 20.0 * std::pow(2.0, static_cast<double>(k) / 40.0);
            const double freq = response::freqForPoleCentre(base, nullptr, hz);
            auto at = base;
            at[pf::ParamId::freq] = static_cast<float>(freq);
            const double landed = response::poleCentreHz(at, nullptr);
            const double want = std::clamp(hz, reachLo, reachHi);
            CAPTURE(cube, hz, freq, previous, landed, want);
            CHECK(freq >= -pf::kFreqPlayedLimit);
            CHECK(freq <= pf::kFreqPlayedLimit);
            CHECK(std::abs(12.0 * std::log2(landed / want)) < 0.01);
            CHECK(freq - previous > -1.0e-6);
            CHECK(freq - previous < 7.0 * 0.3 + 0.01);
            worstDrag = std::max(worstDrag, freq - previous);
            previous = freq;
        }
    }
    WARN("Freq's handle: worst " << worstMorph << " semitones per 0.25% morph step; a 0.3-semitone drag step moves "
                                 << "Freq at most " << worstDrag << " semitones");
}

TEST_CASE("Truth: X, Y, Z and Freq swept slowly by the host play what the picture draws all the way, never a step",
          "[truth]") {
    // Three sines (750, 1500 and 3000 Hz: whole cycles in 64 samples) at -60 dBFS through the engine while the host
    // moves one parameter across its range, a new value every 64-sample block, over two seconds. Each block's level
    // at the three frequencies is what the picture draws at the value the engine plays by then, and moves only a
    // little from one block to the next. Levels are compared as gains against the louder of the picture and unity:
    // a notch passing a sine is deep in decibels and nothing to hear.
    constexpr double kRate = 48000.0;
    constexpr int kBlock = 64, kBlocks = 1500;
    constexpr double kLevel = 1.0e-3;
    constexpr std::array<double, 3> kHz{750.0, 1500.0, 3000.0};
    // The engine's two smoothers in a row (4 ms per sample, then 6 ms per 8-sample step) lag a ramp by the sum of
    // their times; the host's values are a staircase half a block behind the ramp through them. A resonance's own
    // ringing (its group delay, a few milliseconds) lags what plays a little more, which the tolerance takes: these
    // sweeps stay within 0.24 of the picture, and the host leaping 3 semitones mid-sweep breaks both bounds.
    constexpr double kSmoothedBlocks = (0.004 + 0.006) * kRate / kBlock + (4.0 + 0.5 * kBlock) / kBlock;
    const response::OversamplerResponse os(4, kRate);
    std::array<Complex, kHz.size()> osAt{};
    for (std::size_t f = 0; f < kHz.size(); ++f)
        osAt[f] = os.at(kHz[f]);
    struct Sweep {
        pf::ParamId id;
        float from, to;
    };
    double worstGain = 0.0, worstStep = 0.0;
    for (int cube : {0, 3, 9}) {
        for (const auto& sweep : {Sweep{pf::ParamId::morphX, 0.0f, 1.0f}, Sweep{pf::ParamId::morphY, 0.0f, 1.0f},
                                  Sweep{pf::ParamId::morphZ, 0.0f, 1.0f}, Sweep{pf::ParamId::freq, -24.0f, 24.0f}}) {
            auto p = sweepBase(cube);
            p[pf::ParamId::limit] = 0.0f;
            auto engine = std::make_unique<pf::Engine>();
            engine->prepare(kRate, kBlock, 4);
            engine->setRoutes({});
            const double behind = kSmoothedBlocks + static_cast<double>(engine->latencySamples()) / kBlock;
            const auto valueAt = [&](double block) {
                const double t = std::clamp(block / (kBlocks - 1), 0.0, 1.0);
                return static_cast<float>(sweep.from + (sweep.to - sweep.from) * t);
            };
            std::array<float, kBlock> l{}, r{};
            std::array<double, kHz.size()> before{};
            const int settle = 200; // the first value held while the engine settles
            for (int b = -settle; b < kBlocks + 20; ++b) {
                for (int i = 0; i < kBlock; ++i) {
                    const double n = static_cast<double>((b + settle) * kBlock + i);
                    double x = 0.0;
                    for (double hz : kHz)
                        x += kLevel * std::sin(2.0 * kPi * hz * n / kRate);
                    l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] = static_cast<float>(x);
                }
                p[sweep.id] = valueAt(b);
                engine->process(p, {172.0, 0.0, false}, l.data(), r.data(), kBlock);
                auto drawnAt = p;
                drawnAt[sweep.id] = valueAt(static_cast<double>(b) - behind);
                const response::EffectResponse drawn(drawnAt, nullptr, kRate, 4, &os);
                for (std::size_t f = 0; f < kHz.size(); ++f) {
                    Complex y{};
                    for (int i = 0; i < kBlock; ++i) {
                        const double n = static_cast<double>((b + settle) * kBlock + i);
                        y += static_cast<double>(l[static_cast<std::size_t>(i)]) *
                             std::polar(2.0 / kBlock, -2.0 * kPi * kHz[f] * n / kRate);
                    }
                    const double gain = std::abs(y) / kLevel;
                    const double want = std::abs(drawn.atWith(kHz[f], osAt[f]).left);
                    const double scale = std::max(1.0, want);
                    const double step = std::abs(gain - before[f]) / scale;
                    before[f] = gain;
                    if (b < 1)
                        continue;
                    CAPTURE(cube, static_cast<int>(sweep.id), p[sweep.id], kHz[f], gain, want, step);
                    CHECK(std::abs(gain - want) / scale < 0.35);
                    CHECK(step < 0.15);
                    worstGain = std::max(worstGain, std::abs(gain - want) / scale);
                    worstStep = std::max(worstStep, step);
                }
            }
        }
    }
    WARN("a slow host sweep: the level off the picture by at most " << worstGain << ", and moving at most " << worstStep
                                                                    << " from one block to the next (of the louder of"
                                                                    << " the picture and unity)");
}
