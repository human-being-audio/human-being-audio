// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Truth tests: the engine's own filter, all-pass and shaper objects, driven as the engine drives them and
// measured with hba::dsp::probe, against the core formulas the editor draws (sb/formulas.h).
#include "sb/engine.h"
#include "sb/formulas.h"

#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <complex>

using hba::dsp::probe::gainDbAt;
using hba::dsp::probe::phaseDegAt;
using hba::dsp::probe::toDb;

namespace {
constexpr double kHz[] = {40.0, 120.0, 380.0, 1000.0, 2500.0, 6200.0, 11000.0, 17000.0};

double phaseDiff(double a, double b) { return std::remainder(a - b, 360.0); }
} // namespace

TEST_CASE("The click's filter is what the editor draws, across its tone range", "[engine][truth]") {
    for (double fs : {48000.0, 192000.0}) {
        for (double tone : {800.0, 2400.0, 4800.0, 12000.0}) {
            const auto c = sb::clickCoefs(tone, fs);
            for (double hz : kHz) {
                hba::dsp::SvfState state;
                sb::WireLowpass output(fs);
                const auto drawn = sb::clickResponse(hz, tone, fs);
                CAPTURE(fs, tone, hz);
                CHECK(gainDbAt([&](double x) { return output.process(sb::clickFilterTick(state, c, x)); }, hz, fs) ==
                      Catch::Approx(toDb(std::abs(drawn))).margin(0.05));
            }
        }
    }
}

TEST_CASE("Each wire colour's filters are what the editor draws, across its tone range", "[engine][truth]") {
    for (double fs : {48000.0, 192000.0}) {
        for (int colour = 0; colour < 3; ++colour) {
            const auto wc = static_cast<sb::WireColor>(colour);
            for (double tone : {600.0, 3000.0, 6000.0, 14000.0}) {
                const auto bp = sb::wireBandCoefs(wc, tone, fs);
                const auto hp = sb::wireHighpassCoefs(tone, fs);
                for (double hz : kHz) {
                    hba::dsp::SvfState b, h;
                    const auto drawn = sb::wireResponse(hz, wc, tone, fs);
                    sb::WireLowpass output(fs);
                    const auto tick = [&](double x) { return output.process(sb::wireFilterTick(wc, b, h, bp, hp, x)); };
                    CAPTURE(fs, colour, tone, hz);
                    CHECK(gainDbAt(tick, hz, fs) == Catch::Approx(toDb(std::abs(drawn))).margin(0.05));
                    hba::dsp::SvfState b2, h2;
                    sb::WireLowpass output2(fs);
                    const auto tick2 = [&](double x) {
                        return output2.process(sb::wireFilterTick(wc, b2, h2, bp, hp, x));
                    };
                    if (std::abs(drawn) > 0.05) // phase where there is level to have one
                        CHECK(phaseDiff(phaseDegAt(tick2, hz, fs), std::arg(drawn) * 180.0 / hba::dsp::kPi) ==
                              Catch::Approx(0.0).margin(1.0));
                }
            }
        }
    }
}

TEST_CASE("The Scoop's bell and shelf are what the editor draws, both ways", "[engine][truth]") {
    for (double fs : {44100.0, 48000.0, 192000.0}) {
        for (double scoop : {-1.0, -0.4, 0.2, 0.6, 1.0}) {
            sb::Biquad bell, shelf;
            bell.coefs = sb::scoopBellCoefs(scoop, fs);
            shelf.coefs = sb::scoopShelfCoefs(scoop, fs);
            for (double hz : kHz) {
                bell.reset();
                shelf.reset();
                const auto drawn = sb::scoopResponse(hz, scoop, fs);
                CAPTURE(fs, scoop, hz);
                CHECK(gainDbAt([&](double x) { return shelf.process(bell.process(x)); }, hz, fs) ==
                      Catch::Approx(toDb(std::abs(drawn))).margin(0.05));
            }
        }
    }
    // The extremes as labelled: -5.5 dB at 380 Hz and +4.2 dB at the top at +100%.
    CHECK(toDb(std::abs(sb::scoopResponse(380.0, 1.0, 48000.0))) == Catch::Approx(-5.5).margin(0.25));
    CHECK(toDb(std::abs(sb::scoopResponse(18000.0, 1.0, 48000.0))) == Catch::Approx(4.2).margin(0.2));
    CHECK(sb::scoopResponse(1000.0, 0.005, 48000.0) == std::complex<double>(1.0)); // within 1% of zero: off
}

TEST_CASE("The disperser's eight pairs are what the editor draws: flat, with the drawn phase", "[engine][truth]") {
    for (double fs : {48000.0, 96000.0}) {
        for (double amount : {0.1, 0.37, 0.8, 1.0}) {
            for (double cornerHz : {70.0, 380.0, 2400.0}) {
                // The engine's pairs at rest at this amount and corner.
                std::array<hba::dsp::AllpassPair, sb::kDisperserPairs> pairs{};
                std::array<bool, sb::kDisperserPairs> inPlay{};
                const double budget = sb::disperserBudget(amount);
                for (int p = 0; p < sb::kDisperserPairs; ++p) {
                    const double target = sb::disperserTargetCoef(sb::disperserCornerHz(p, cornerHz, fs), fs);
                    pairs[static_cast<std::size_t>(p)].c =
                        sb::disperserPairCoef(p, budget, target, inPlay[static_cast<std::size_t>(p)]);
                }
                const auto chain = [&](double x) {
                    for (int p = 0; p < sb::kDisperserPairs; ++p)
                        if (inPlay[static_cast<std::size_t>(p)])
                            x = pairs[static_cast<std::size_t>(p)].process(x);
                    return x;
                };
                for (double hz : kHz) {
                    for (auto& pr : pairs)
                        pr.reset();
                    const auto drawn = sb::disperserResponse(hz, amount, cornerHz, fs);
                    CAPTURE(fs, amount, cornerHz, hz);
                    CHECK(gainDbAt(chain, hz, fs) == Catch::Approx(0.0).margin(0.01));
                    for (auto& pr : pairs)
                        pr.reset();
                    CHECK(phaseDiff(phaseDegAt(chain, hz, fs), std::arg(drawn) * 180.0 / hba::dsp::kPi) ==
                          Catch::Approx(0.0).margin(1.0));
                }
                // The group delay the editor draws is the phase's slope.
                const double h = 2.0;
                const double slope = -(std::arg(sb::disperserResponse(cornerHz + h, amount, cornerHz, fs) /
                                                sb::disperserResponse(cornerHz - h, amount, cornerHz, fs))) /
                                     (2.0 * hba::dsp::kTwoPi * h) * 1000.0;
                CHECK(sb::disperserGroupDelayMs(cornerHz, amount, cornerHz, fs) == Catch::Approx(slope).epsilon(0.01));
            }
        }
    }
}

TEST_CASE("The drive's static transfer is the engine's shaper, gain staging included", "[engine][truth]") {
    for (int choice = 0; choice < 11; ++choice) {
        const auto model = sb::shaperModelFor(choice);
        for (double drive : {0.0, 0.2, 0.5, 1.0}) {
            hba::dsp::MultiShaperAdaa2 shaper;
            // Hold each input long enough for ADAA2's averaging to settle on the static curve.
            for (double x = -1.2; x <= 1.2; x += 0.1) {
                double y = 0.0;
                for (int i = 0; i < 8; ++i) {
                    if (drive > sb::kDriveOn) {
                        double dry = 0.0;
                        const double wet = shaper.process(x, sb::driveGain(drive), 0.0, model, model, 1.0, dry);
                        y = dry + sb::driveWetMix(drive) * (wet * sb::kDriveTrim - dry);
                    } else {
                        y = shaper.bypass(x);
                    }
                }
                CAPTURE(choice, drive, x);
                CHECK(y == Catch::Approx(sb::driveTransfer(model, drive, x)).margin(1e-6));
            }
        }
    }
}

TEST_CASE("The room's taps are the lengths in the core table at every rate", "[engine][truth]") {
    for (double fs : {44100.0, 48000.0, 96000.0, 192000.0}) {
        sb::MicroRoom room;
        room.prepare(fs);
        for (int k = 0; k < 4; ++k)
            CHECK(room.lens[static_cast<std::size_t>(k)] == sb::roomLineSamples(k, fs));
        CHECK(sb::roomLineSeconds(3, fs) == Catch::Approx(1531.0 / 48000.0).margin(1.0 / fs));
    }
    CHECK(sb::shellModeCeilingHz(48000.0) == sb::kShellBalanceHz);
}
