// SPDX-License-Identifier: GPL-3.0-or-later
// The Impact page's filter picture is the filter: the engine's own ImpactEffects, struck by a cut and left to rest,
// measured from its impulse response (hba/dsp/probe.h) against restingFilterGain, which the page draws, for every type
// (Suction's and Sweep's level hold included) across cutoffs, resonances, mixes and rates.
#include "engine/ImpactEffects.h"

#include <hba/core/test/sweep.h>
#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <memory>

using livecut::engine::ImpactEffects;
using livecut::engine::ImpactParameters;
namespace probe = hba::dsp::probe;

namespace {

constexpr double kImpulseLimit = 10.0;

// The filter alone, struck once (its envelope decays in 5 ms, its octaves are 0), as a mono process: its impulse
// response once the strike has passed and its mix has come up, a quarter of a second in.
probe::Impulse restingImpulse(const ImpactParameters::Filter& filter, double rate) {
    auto fx = std::make_unique<ImpactEffects>();
    fx->prepare(rate);
    ImpactParameters p;
    p.filter = filter;
    p.filter.enabled = true;
    p.filter.chance = 1.0f;
    p.attackMs = 0.0f;
    p.decayMs = 5.0f;
    fx->setParameters(p);
    fx->startCut({1, 0, 0.0, 0.0, 0, 1});
    const auto play = [&fx](double x) {
        auto l = static_cast<float>(x), r = static_cast<float>(x);
        fx->process(l, r);
        return static_cast<double>(l);
    };
    for (int i = 0; i < static_cast<int>(0.25 * rate); ++i)
        (void)play(0.0);
    return probe::impulseResponse(play, rate, kImpulseLimit);
}

} // namespace

TEST_CASE("The Impact filter's picture is what the filter plays at rest, within 0.05 dB", "[picture]") {
    using Type = ImpactParameters::Filter::Type;
    const auto type = GENERATE(Type::lowPass, Type::bandPass, Type::highPass, Type::band, Type::sweep);
    const auto rate = HBA_SWEEP(44100.0, 48000.0, 96000.0);
    const auto cutoff = HBA_SWEEP(120.0f, 1000.0f, 9000.0f);
    const auto q = HBA_SWEEP(0.707f, 3.0f);
    const auto mix = GENERATE(1.0f, 0.5f);
    CAPTURE(static_cast<int>(type), rate, cutoff, q, mix);
    ImpactParameters::Filter f;
    f.type = type;
    f.cutoffHz = cutoff;
    f.q = q;
    f.mix = mix;
    // Suction's edges as the parameters give them (squeeze 0.5 about the cutoff).
    f.bandLowHz = static_cast<float>(std::sqrt(30.0 * cutoff));
    f.bandHighHz = static_cast<float>(std::sqrt(18000.0 * cutoff));
    auto worst = 0.0;
    const auto impulse = restingImpulse(f, rate);
    {
        INFO("still rings after " << kImpulseLimit << " s: raise kImpulseLimit, or measure this setting with sines");
        REQUIRE(impulse.diedAway);
    }
    for (const double hz : {40.0, 90.0, 250.0, 700.0, 1500.0, 4000.0, 11000.0, 18000.0}) {
        if (hz >= 0.45 * rate)
            continue;
        const auto drawn = probe::toDb(livecut::engine::restingFilterGain(f, hz, rate));
        if (drawn < -60.0)
            continue; // the probe's own floor
        const auto measured = impulse.gainDbAt(hz);
        CAPTURE(hz, drawn, measured);
        CHECK(measured == Catch::Approx(drawn).margin(0.05));
        worst = std::max(worst, std::abs(measured - drawn));
    }
    CHECK(worst < 0.05);
}
