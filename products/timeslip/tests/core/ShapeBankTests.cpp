// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/preset.h"
#include "tl/shape_banks.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <string_view>

TEST_CASE("Both Timeslip shape shelves keep the original stamps and bound all lookups", "[core][shapes]") {
    using namespace tl;
    for (const bool gate : {false, true}) {
        for (const int bad : {-1, kShapeCount}) {
            CHECK(bankShape(gate, bad) == bankShape(gate, 0));
            CHECK(shapeName(gate, bad) == shapeName(gate, 0));
        }
        CHECK(bankName(gate, -1) == bankName(gate, 0));
        CHECK(bankName(gate, kShapeBanks) == bankName(gate, 0));
    }
    for (int i = 0; i < kTimeMoveCount; ++i) {
        CHECK(bankShape(false, i) == makeTimeMove(static_cast<TimeMove>(i)));
        CHECK(shapeName(false, i) == kTimeMoveNames[static_cast<std::size_t>(i)]);
    }
    for (int i = 0; i < kGateMoveCount; ++i) {
        CHECK(bankShape(true, i) == makeGateMove(static_cast<GateMove>(i)));
        CHECK(shapeName(true, i) == kGateMoveNames[static_cast<std::size_t>(i)]);
    }
}

TEST_CASE("Each Timeslip shape has its own contour, fits the picker and survives saving the pad", "[core][shapes]") {
    using namespace tl;
    static_assert(kShapesPerBank == kSlotCount, "Keep one paired bank on the twelve performance pads");
    using Trace = std::array<float, 512>;
    for (const bool gate : {false, true}) {
        std::set<std::string_view> banks;
        std::set<std::string_view> names;
        std::array<Trace, kShapeCount> traces{};
        for (int bank = 0; bank < kShapeBanks; ++bank) {
            const auto title = bankName(gate, bank);
            CAPTURE(gate, title);
            REQUIRE_FALSE(title.empty());
            CHECK(title.size() <= 10);
            CHECK(banks.insert(title).second);
            SlotBank slots{};
            for (int pad = 0; pad < kShapesPerBank; ++pad) {
                const int index = bank * kShapesPerBank + pad;
                const auto name = shapeName(gate, index);
                CAPTURE(index, name);
                REQUIRE_FALSE(name.empty());
                CHECK(name.size() <= 13);
                CHECK(names.insert(name).second);
                auto& slot = slots[static_cast<std::size_t>(pad)];
                slot.name.assign(name);
                slot.timeCurve = bankShape(false, index);
                slot.gateCurve = bankShape(true, index);
                const auto& curve = gate ? slot.gateCurve : slot.timeCurve;
                REQUIRE(curve.count > 0);
                REQUIRE(curve.count < hba::dsp::kMaxCurvePoints);
                float previous = -1.0f;
                for (int p = 0; p < curve.count; ++p) {
                    const auto& point = curve.points[static_cast<std::size_t>(p)];
                    CHECK(point.x >= 0.0f);
                    CHECK(point.x <= 0.9999f);
                    CHECK(point.x > previous);
                    CHECK(std::abs(point.y) <= 1.0f);
                    CHECK(std::abs(point.tension) <= 1.0f);
                    previous = point.x;
                }

                auto& trace = traces[static_cast<std::size_t>(index)];
                for (std::size_t p = 0; p < trace.size(); ++p)
                    trace[p] = hba::dsp::evaluate(curve, static_cast<double>(p) / static_cast<double>(trace.size()));
                for (int other = 0; other < index; ++other) {
                    const auto& reference = traces[static_cast<std::size_t>(other)];
                    CAPTURE(other);
                    REQUIRE_FALSE(std::equal(trace.begin(), trace.end(), reference.begin(),
                                             [](float a, float b) { return std::abs(a - b) < 0.001f; }));
                }
            }
            CHECK(parseSlotBank(serialiseSlotBank(slots)) == slots);
        }
    }
}

TEST_CASE("Paired Timeslip shapes place the repeat, accent, pitch and duck where their names say", "[core][shapes]") {
    using namespace tl;
    const auto timeAt = [](int index, double phase) {
        return evalBandDelayBeats(bankShape(false, index), phase, 4.0, 1.0, 1.0, BandScale::unity, 0.0);
    };
    const auto speedAt = [](int index, double phase) {
        return evalBandVelocity(bankShape(false, index), phase, 4.0, 1.0, 1.0, BandScale::unity, 0.0);
    };
    const auto gainAt = [](int index, double phase) { return evalGateGain(bankShape(true, index), phase, 1.0); };

    REQUIRE(shapeName(false, 24) == "Ghost Snare");
    CHECK(timeAt(24, 4.1 / 16.0) == Catch::Approx(0.0));
    CHECK(timeAt(24, 5.6 / 16.0) == Catch::Approx(0.375));
    CHECK(gainAt(24, 5.6 / 16.0) < gainAt(24, 4.1 / 16.0));
    CHECK(gainAt(24, 5.6 / 16.0) > 0.0);

    REQUIRE(shapeName(false, 57) == "Five Reverse");
    for (int i = 0; i < 5; ++i) {
        CHECK(speedAt(57, (i + 0.25) / 5.0) == Catch::Approx(-1.0).margin(0.0001));
        CHECK(gainAt(57, (i + 0.25) / 5.0) > gainAt(57, (i + 0.95) / 5.0));
    }

    REQUIRE(shapeName(false, 72) == "Up a Fifth");
    CHECK(speedAt(72, 0.35) == Catch::Approx(std::exp2(7.0 / 12.0)).margin(0.0001));
    REQUIRE(shapeName(false, 84) == "Micro Wow");
    for (int i = 0; i < 128; ++i)
        CHECK(std::abs(speedAt(84, i / 128.0) - 1.0) < 0.01);
    CHECK(gainAt(84, 0.0) < gainAt(84, 0.18));
    CHECK(gainAt(84, 0.0) > 0.75);
}
