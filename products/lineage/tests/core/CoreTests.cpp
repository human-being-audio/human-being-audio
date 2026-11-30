// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ln/lanes.h"
#include "ln/params.h"
#include "ln/preset.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdint>

TEST_CASE("Lineage parameter table maps, clamps, and formats cleanly", "[core]") {
    for (int i = 0; i < ln::kParamCount; ++i) {
        const auto id = static_cast<ln::ParamId>(i);
        const auto& s = ln::spec(id);
        REQUIRE(ln::findParam(s.key) == id);
        const float norm = ln::toNormalised(s, s.def);
        REQUIRE(norm >= 0.0f);
        REQUIRE(norm <= 1.0f);
        const float back = ln::fromNormalised(s, norm);
        REQUIRE(back == Catch::Approx(s.def).margin(1e-3f));
        REQUIRE(!ln::formatValue(s, s.def).empty());
    }
    CHECK(ln::formatValue(ln::spec(ln::ParamId::filt1Hz), 1850.0f) == "1.85 kHz");
    CHECK(ln::formatValue(ln::spec(ln::ParamId::subSplit), 105.0f) == "105 Hz");
    CHECK(ln::formatValue(ln::spec(ln::ParamId::lane1Hz), 0.50f) == "0.50 Hz");
}

TEST_CASE("Lineage preset JSON round-trips parameters, custom curves, and autoPrint", "[core]") {
    ln::Preset p;
    p.name = "Molten Strata";
    p.category = "Strata";
    p.params[ln::ParamId::coreMode] = static_cast<float>(ln::CoreMode::softSync);
    p.params[ln::ParamId::genMix] = 0.72f;
    p.params[ln::ParamId::lane1Mode] = static_cast<float>(ln::LaneMode::freeRun);
    p.params[ln::ParamId::lane1Hz] = 0.65f;
    p.params[ln::ParamId::lane1Shape] = static_cast<float>(ln::LaneShape::custom);
    p.curves[0] = ln::curves::triangle();
    p.autoPrint = true;

    const auto text = ln::serialisePreset(p);
    std::string err;
    const auto loaded = ln::parsePreset(text, &err);
    REQUIRE(loaded.has_value());
    CHECK(loaded->name == "Molten Strata");
    CHECK(loaded->autoPrint);
    CHECK(loaded->params.choice(ln::ParamId::coreMode) == static_cast<int>(ln::CoreMode::softSync));
    CHECK(loaded->params[ln::ParamId::genMix] == Catch::Approx(0.72f).margin(1e-4f));
    CHECK(loaded->params[ln::ParamId::lane1Hz] == Catch::Approx(0.65f).margin(1e-4f));
    CHECK(loaded->curves[0] == p.curves[0]);
}

TEST_CASE("Lineage Free-Hz linked follower inherits clock and scales ratio", "[core]") {
    auto p = ln::Params::defaults();
    p[ln::ParamId::lane1Mode] = static_cast<float>(ln::LaneMode::freeRun);
    p[ln::ParamId::lane1Hz] = 0.80f;
    p[ln::ParamId::lane2Follow] = 1.0f; // Follow Lane 1
    p[ln::ParamId::lane2Ratio] = 4.0f;  // x2
    p[ln::ParamId::lane2Mode] = static_cast<float>(ln::LaneMode::sync);

    CHECK(ln::laneUsesFreeClock(p, 0));
    CHECK(ln::laneUsesFreeClock(p, 1));
    CHECK(ln::laneRateHz(p, 0) == Catch::Approx(0.80).margin(1e-6));
    CHECK(ln::laneRateHz(p, 1) == Catch::Approx(1.60).margin(1e-6));
}

TEST_CASE("Lineage per-block lane routing matches the per-target lane scan exactly", "[core]") {
    // The engine reads the lane destinations once per block and sums the sends in one pass. That must
    // equal scanning all lanes for each of the 11 targets (with a pow for the octave targets).
    const auto referenceSum = [](const ln::Params& params, const std::array<float, ln::kLaneCount>& sends,
                                 ln::LaneTarget target) {
        float sum = 0.0f;
        for (int lane = 0; lane < ln::kLaneCount; ++lane)
            if (ln::laneTargetOf(params, lane) == target)
                sum += sends[static_cast<std::size_t>(lane)];
        return sum;
    };
    const auto referenceApply = [](ln::LaneTarget target, float base, float sum) {
        const auto span = ln::kLaneSpans[static_cast<std::size_t>(target)];
        return span.octaves ? base * std::pow(2.0f, span.amount * sum) : base + span.amount * sum;
    };

    std::uint32_t seed = 0x1234567u;
    const auto next = [&seed] {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(seed >> 8) / static_cast<float>(1u << 24);
    };
    for (int trial = 0; trial < 500; ++trial) {
        auto p = ln::Params::defaults();
        std::array<float, ln::kLaneCount> sends{};
        for (int lane = 0; lane < ln::kLaneCount; ++lane) {
            // Four candidate destinations per trial, rotated across trials: lanes often share one.
            const int target = (static_cast<int>(next() * 4.0f) * 3 + trial) % ln::kLaneTargetCount;
            p[ln::laneParam(lane, ln::LaneField::target)] = static_cast<float>(target);
            sends[static_cast<std::size_t>(lane)] = trial % 7 == 0 ? 0.0f : next() * 2.0f - 1.0f;
        }
        const auto sums = ln::laneSums(ln::laneTargetsOf(p), sends);
        for (int t = 0; t < ln::kLaneTargetCount; ++t) {
            const auto target = static_cast<ln::LaneTarget>(t);
            const float expected = referenceSum(p, sends, target);
            REQUIRE(sums[static_cast<std::size_t>(t)] == expected);
            const float base = 0.37f + 900.0f * next();
            REQUIRE(ln::laneApply(target, base, expected) == referenceApply(target, base, expected));
        }
    }
}
