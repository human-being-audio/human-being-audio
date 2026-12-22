// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>

#include "hba/core/lane_params.h"

#include <array>
#include <string_view>

using hba::core::LaneField;

namespace {
inline constexpr auto kTexts = hba::core::laneTexts<2>();
inline constexpr hba::core::LaneDesign kQuiet{.nameStem = "Motion",
                                              .words = {"", "length", "phase", "depth", "shape", "follow", "ratio",
                                                        "mode", "Hz", "sustain", "loop", "feel", "speed", "swing"},
                                              .hzFloor = hba::dsp::kLaneFloorHz,
                                              .depthMin = -1.0f};
inline constexpr auto kQuietText = hba::core::laneText(1, kQuiet);
} // namespace

namespace numbering {
enum class Fewer : std::uint8_t { on, rate, phase, depth, shape, follow };
enum class Moved : std::uint8_t { on, mode, rate, feel, phase, depth };
} // namespace numbering

// A product casts a row's field to its own enum (hba::core::laneField), which is right only where the two agree.
static_assert(hba::core::numbersLaneFields<hba::core::LaneField>());
static_assert(hba::core::numbersLaneFields<numbering::Fewer>());
static_assert(!hba::core::numbersLaneFields<numbering::Moved>());
static_assert(hba::core::laneField<numbering::Fewer>(hba::core::LaneField::shape) == numbering::Fewer::shape);

TEST_CASE("A lane's keys and names come from its number and the product's words", "[core][lanes]") {
    STATIC_CHECK(kTexts[0].key(LaneField::on) == "mod1On");
    STATIC_CHECK(kTexts[1].key(LaneField::swing) == "mod2Swing");
    STATIC_CHECK(kTexts[0].name(LaneField::rate) == "Mod 1 Length");
    STATIC_CHECK(kTexts[1].name(LaneField::hz) == "Mod 2 Rate (Hz)");
    STATIC_CHECK(kQuietText.name(LaneField::on) == "Motion 2");
    STATIC_CHECK(kQuietText.name(LaneField::rate) == "Motion 2 length");
}

TEST_CASE("Swing and the free rate offer only the travel the lane plays", "[core][lanes]") {
    constexpr auto rows = hba::core::laneRows(kTexts[0], 0, hba::core::kLaneOrder, {});
    for (const auto& row : rows) {
        if (row.field == LaneField::swing) {
            CHECK(row.min == static_cast<float>(hba::dsp::kLaneSwingMin));
            CHECK(row.max == static_cast<float>(hba::dsp::kLaneSwingMax));
            CHECK(row.def == row.min);
        }
        if (row.field == LaneField::hz) {
            CHECK(row.min == hba::dsp::kLaneMinHz);
            CHECK(row.max == hba::dsp::kLaneMaxHz);
        }
    }
    constexpr auto floor = hba::core::laneRow(kQuietText, 1, LaneField::hz, {}, kQuiet);
    STATIC_CHECK(floor.min == hba::dsp::kLaneFloorHz);
    STATIC_CHECK(hba::core::laneRow(kQuietText, 1, LaneField::depth, {}, kQuiet).min == -1.0f);
}

TEST_CASE("A lane's rows keep the product's order and defaults", "[core][lanes]") {
    constexpr std::array order{LaneField::on, LaneField::mode, LaneField::speed};
    constexpr auto rows = hba::core::laneRows(kTexts[1], 1, order, {.on = 1.0f, .mode = 2.0f});
    STATIC_CHECK(rows[0].key == "mod2On");
    STATIC_CHECK(rows[0].def == 1.0f);
    STATIC_CHECK(rows[1].def == 2.0f);
    STATIC_CHECK(rows[1].max == 0.0f); // a choice's top is its labels'
    STATIC_CHECK(rows[2].min == hba::dsp::kLaneSpeedMin);
    STATIC_CHECK(rows[2].lane == 1);
}

TEST_CASE("joinRows lays parts end to end", "[core][lanes]") {
    constexpr auto joined = hba::core::joinRows(std::array{1, 2}, std::array{3}, std::array{4, 5});
    STATIC_CHECK(joined == std::array{1, 2, 3, 4, 5});
}
