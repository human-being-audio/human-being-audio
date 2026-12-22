// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The parameter rows of a Motion lane, written once for every product's table.
//
// A product names its lane's fields, their order and their defaults in a LaneDesign; laneRows
// gives back neutral rows (field, key, name, range, default) that the product writes in its own
// ParamSpec, which knows its kinds, units, choices and modulation scales. Swing and the Free rate
// take their ranges from lane_math, so no product can offer travel the lane clamps away.

#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace hba::core {

enum class LaneField : std::uint8_t {
    on,
    rate,
    phase,
    depth,
    shape,
    follow,
    ratio,
    mode,
    hz,
    sustain,
    loop,
    feel,
    speed,
    swing,
};
inline constexpr std::size_t kLaneFieldCount = 14;

// Whether a product's own lane-field enum numbers every field it has as LaneField does.
template <typename Field> consteval bool numbersLaneFields() {
    const auto is = [](Field field, LaneField lane) { return static_cast<int>(field) == static_cast<int>(lane); };
    bool same = true;
    if constexpr (requires { Field::on; })
        same = same && is(Field::on, LaneField::on);
    if constexpr (requires { Field::rate; })
        same = same && is(Field::rate, LaneField::rate);
    if constexpr (requires { Field::phase; })
        same = same && is(Field::phase, LaneField::phase);
    if constexpr (requires { Field::depth; })
        same = same && is(Field::depth, LaneField::depth);
    if constexpr (requires { Field::shape; })
        same = same && is(Field::shape, LaneField::shape);
    if constexpr (requires { Field::follow; })
        same = same && is(Field::follow, LaneField::follow);
    if constexpr (requires { Field::ratio; })
        same = same && is(Field::ratio, LaneField::ratio);
    if constexpr (requires { Field::mode; })
        same = same && is(Field::mode, LaneField::mode);
    if constexpr (requires { Field::hz; })
        same = same && is(Field::hz, LaneField::hz);
    if constexpr (requires { Field::sustain; })
        same = same && is(Field::sustain, LaneField::sustain);
    if constexpr (requires { Field::loop; })
        same = same && is(Field::loop, LaneField::loop);
    if constexpr (requires { Field::feel; })
        same = same && is(Field::feel, LaneField::feel);
    if constexpr (requires { Field::speed; })
        same = same && is(Field::speed, LaneField::speed);
    if constexpr (requires { Field::swing; })
        same = same && is(Field::swing, LaneField::swing);
    return same;
}

// A lane row's field as the product's own enum names it, which a product may do only where the two number alike.
template <typename Field> constexpr Field laneField(LaneField field) noexcept {
    static_assert(numbersLaneFields<Field>(),
                  "number the product's lane fields as hba::core::LaneField does, or map them field by field");
    return static_cast<Field>(field);
}

// The key suffix of each field: "mod1" + "Swing".
inline constexpr std::array<std::string_view, kLaneFieldCount> kLaneKeySuffixes{
    "On",   "Rate", "Phase",   "Depth", "Shape", "Follow", "Ratio",
    "Mode", "Hz",   "Sustain", "Loop",  "Feel",  "Speed",  "Swing"};

// Each field's word after "Mod 1" in its display name; an empty word names the row "Mod 1" alone.
using LaneWords = std::array<std::string_view, kLaneFieldCount>;
inline constexpr LaneWords kLaneWords{"On",   "Length",    "Phase",   "Depth", "Shape", "Follow", "Ratio",
                                      "Mode", "Rate (Hz)", "Sustain", "Loop",  "Feel",  "Speed",  "Swing"};

// A lane's defaults; a toggle's and a choice's are their index.
struct LaneDefaults {
    float on = 0.0f;
    float rate = 0.0f;
    float phase = 0.0f;
    float depth = 1.0f;
    float shape = 0.0f;
    float follow = 0.0f;
    float ratio = 3.0f;
    float mode = 0.0f;
    float hz = hba::dsp::kLaneDefaultHz;
    float sustain = 1.0f;
    float loop = 0.0f;
    float feel = 0.0f;
    float speed = 1.0f;
    float swing = hba::dsp::kLaneSwingMin;

    constexpr float of(LaneField field) const {
        switch (field) {
        case LaneField::on:
            return on;
        case LaneField::rate:
            return rate;
        case LaneField::phase:
            return phase;
        case LaneField::depth:
            return depth;
        case LaneField::shape:
            return shape;
        case LaneField::follow:
            return follow;
        case LaneField::ratio:
            return ratio;
        case LaneField::mode:
            return mode;
        case LaneField::hz:
            return hz;
        case LaneField::sustain:
            return sustain;
        case LaneField::loop:
            return loop;
        case LaneField::feel:
            return feel;
        case LaneField::speed:
            return speed;
        case LaneField::swing:
            return swing;
        }
        return 0.0f;
    }
};

struct LaneRow {
    LaneField field{};
    int lane = 0; // 0-based
    std::string_view key;
    std::string_view name;
    float min = 0.0f;
    float max = 1.0f; // a choice's maximum is its product's label count less one
    float def = 0.0f;
};

// What every lane of one product shares.
struct LaneDesign {
    std::string_view keyStem = "mod";
    std::string_view nameStem = "Mod";
    LaneWords words = kLaneWords;
    float hzFloor = hba::dsp::kLaneMinHz;
    float depthMin = 0.0f; // -1 where Depth is bipolar
};

namespace lane_detail {
inline constexpr std::size_t kTextCapacity = 640;

constexpr std::size_t append(std::array<char, kTextCapacity>& out, std::size_t at, std::string_view text) {
    for (const char c : text)
        out[at++] = c;
    return at;
}
} // namespace lane_detail

// The keys and names of one lane, kept where the rows' string_views can point for good: declare it
// as a namespace-scope constexpr variable.
struct LaneText {
    std::array<char, lane_detail::kTextCapacity> chars{};
    std::array<std::uint16_t, kLaneFieldCount * 2 + 1> ends{};

    constexpr std::string_view at(std::size_t i) const {
        const std::size_t begin = i == 0 ? 0 : ends[i - 1];
        return {chars.data() + begin, static_cast<std::size_t>(ends[i] - begin)};
    }
    constexpr std::string_view key(LaneField f) const { return at(static_cast<std::size_t>(f) * 2); }
    constexpr std::string_view name(LaneField f) const { return at(static_cast<std::size_t>(f) * 2 + 1); }
};

constexpr LaneText laneText(int lane, const LaneDesign& design = {}) {
    LaneText text;
    const char digit[1]{static_cast<char>('0' + lane + 1)};
    const std::string_view number{digit, 1};
    std::size_t at = 0;
    for (std::size_t f = 0; f < kLaneFieldCount; ++f) {
        at = lane_detail::append(text.chars, at, design.keyStem);
        at = lane_detail::append(text.chars, at, number);
        at = lane_detail::append(text.chars, at, kLaneKeySuffixes[f]);
        text.ends[f * 2] = static_cast<std::uint16_t>(at);
        at = lane_detail::append(text.chars, at, design.nameStem);
        at = lane_detail::append(text.chars, at, " ");
        at = lane_detail::append(text.chars, at, number);
        if (!design.words[f].empty()) {
            at = lane_detail::append(text.chars, at, " ");
            at = lane_detail::append(text.chars, at, design.words[f]);
        }
        text.ends[f * 2 + 1] = static_cast<std::uint16_t>(at);
    }
    return text;
}

// The texts of lanes 1..Count.
template <std::size_t Count> constexpr std::array<LaneText, Count> laneTexts(const LaneDesign& design = {}) {
    static_assert(Count <= 9, "a lane's number is one digit in its key");
    std::array<LaneText, Count> texts{};
    for (std::size_t i = 0; i < Count; ++i)
        texts[i] = laneText(static_cast<int>(i), design);
    return texts;
}

constexpr LaneRow laneRow(const LaneText& text, int lane, LaneField field, const LaneDefaults& defaults,
                          const LaneDesign& design = {}) {
    LaneRow row{field, lane, text.key(field), text.name(field), 0.0f, 1.0f, defaults.of(field)};
    switch (field) {
    case LaneField::phase:
        row.max = 360.0f;
        break;
    case LaneField::depth:
        row.min = design.depthMin;
        break;
    case LaneField::hz:
        row.min = design.hzFloor;
        row.max = hba::dsp::kLaneMaxHz;
        break;
    case LaneField::speed:
        row.min = hba::dsp::kLaneSpeedMin;
        row.max = hba::dsp::kLaneSpeedMax;
        break;
    case LaneField::swing:
        row.min = static_cast<float>(hba::dsp::kLaneSwingMin);
        row.max = static_cast<float>(hba::dsp::kLaneSwingMax);
        break;
    case LaneField::rate:
    case LaneField::shape:
    case LaneField::follow:
    case LaneField::ratio:
    case LaneField::mode:
    case LaneField::feel:
        row.max = 0.0f;
        break;
    default:
        break;
    }
    return row;
}

// One lane's rows in the product's order.
template <std::size_t N>
constexpr std::array<LaneRow, N> laneRows(const LaneText& text, int lane, const std::array<LaneField, N>& order,
                                          const LaneDefaults& defaults, const LaneDesign& design = {}) {
    std::array<LaneRow, N> rows{};
    for (std::size_t i = 0; i < N; ++i)
        rows[i] = laneRow(text, lane, order[i], defaults, design);
    return rows;
}

// The order most products keep; Speed is automatable and sits with the product's other rate rows.
inline constexpr std::array<LaneField, 13> kLaneOrder{
    LaneField::on,     LaneField::rate,  LaneField::phase, LaneField::depth, LaneField::shape,
    LaneField::follow, LaneField::ratio, LaneField::mode,  LaneField::hz,    LaneField::sustain,
    LaneField::loop,   LaneField::feel,  LaneField::swing};

// A lane's rows written in the product's own ParamSpec.
template <typename Spec, std::size_t N, typename Write>
constexpr std::array<Spec, N> writeLane(const std::array<LaneRow, N>& rows, Write write) {
    std::array<Spec, N> specs{};
    for (std::size_t i = 0; i < N; ++i)
        specs[i] = write(rows[i]);
    return specs;
}

// One table from its parts in order.
template <typename T, std::size_t... N> constexpr auto joinRows(const std::array<T, N>&... parts) {
    std::array<T, (N + ... + 0)> out{};
    std::size_t at = 0;
    ((std::copy(parts.begin(), parts.end(), out.begin() + static_cast<std::ptrdiff_t>(at)), at += N), ...);
    return out;
}

} // namespace hba::core
