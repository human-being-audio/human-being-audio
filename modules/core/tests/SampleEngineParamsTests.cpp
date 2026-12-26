// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>

#include "hba/core/sample_engine_params.h"

#include <array>
#include <string_view>

using hba::core::SampleField;

namespace {
constexpr auto pad(int index) { return hba::core::sampleText(index, {.keyStem = "pad", .nameStem = "Pad"}); }
inline constexpr auto kPad1 = pad(0);
inline constexpr auto kPad2 = pad(1);
inline constexpr auto kPad9 = pad(8);
inline constexpr auto kAlone = hba::core::sampleText(-1);
inline constexpr auto kStemmed = hba::core::sampleText(-1, {.keyStem = "eng", .nameStem = "Engine"});
} // namespace

TEST_CASE("A sample engine row's key and name come from the product's stem and number", "[core][sample]") {
    STATIC_CHECK(kPad1.key(SampleField::size) == "pad1Size");
    STATIC_CHECK(kPad9.key(SampleField::oddEven) == "pad9OddEven");
    STATIC_CHECK(kPad2.key(SampleField::taper) == "pad2Taper");
    STATIC_CHECK(kPad2.name(SampleField::taper) == "Pad 2 Taper");
    STATIC_CHECK(kPad9.name(SampleField::formant) == "Pad 9 Formant");
    STATIC_CHECK(kPad1.name(SampleField::oddEven) == "Pad 1 Odd/Even");
    STATIC_CHECK(kAlone.key(SampleField::size) == "size");
    STATIC_CHECK(kAlone.key(SampleField::oddEven) == "oddEven");
    STATIC_CHECK(kAlone.name(SampleField::low) == "Low");
    STATIC_CHECK(kStemmed.key(SampleField::low) == "engLow");
    STATIC_CHECK(kStemmed.name(SampleField::low) == "Engine Low");
}

TEST_CASE("The rows carry the spec's ranges, defaults, skews and units", "[core][sample]") {
    using hba::core::Unit;
    constexpr auto rows = hba::core::sampleRows(kPad1, 4);
    STATIC_CHECK(rows.size() == hba::core::kSampleFieldCount);
    STATIC_CHECK(rows[0].index == 4);
    const auto row = [&](SampleField f) {
        for (const auto& r : rows)
            if (r.field == f)
                return r;
        FAIL("missing row");
        return rows[0];
    };
    CHECK(row(SampleField::size).min == 2.0f);
    CHECK(row(SampleField::size).max == 250.0f);
    CHECK(row(SampleField::size).def == 40.0f);
    CHECK(row(SampleField::size).skew == 0.0f);
    CHECK(row(SampleField::size).unit == Unit::ms);
    CHECK(row(SampleField::density).max == 10.0f);
    CHECK(row(SampleField::density).def == 2.0f);
    CHECK(row(SampleField::jitter).def == 0.03f);
    CHECK(row(SampleField::smooth).def == 1.0f);
    CHECK(row(SampleField::taps).choices.size() == 8);
    CHECK(row(SampleField::taps).max == 7.0f);
    CHECK(row(SampleField::taper).choices.size() == 4);
    CHECK(row(SampleField::taper).choices[3] == "Swell");
    CHECK(row(SampleField::low).def == 20.0f);
    CHECK(row(SampleField::high).def == 20000.0f);
    CHECK(row(SampleField::high).unit == Unit::hz);
    CHECK(row(SampleField::partials).max == static_cast<float>(hba::core::kPartialLimit));
    CHECK(row(SampleField::partials).def == 128.0f);
    CHECK(row(SampleField::partials).whole);
    CHECK(row(SampleField::wobble).def == 1.0f);
    CHECK(row(SampleField::oddEven).min == -1.0f);
    CHECK(row(SampleField::shift).max == 1000.0f);
    CHECK(row(SampleField::noise).max == 2.0f);
    CHECK(row(SampleField::noise).def == 1.0f);
    CHECK(row(SampleField::formant).unit == Unit::semitones);
    for (const auto& r : rows) {
        CHECK(r.min <= r.def);
        CHECK(r.def <= r.max);
        CHECK((r.choices.empty() || r.max == static_cast<float>(r.choices.size() - 1)));
    }
}

TEST_CASE("Each row names the engines that read it", "[core][sample]") {
    using hba::core::readBy;
    STATIC_CHECK(readBy(SampleField::spacing, hba::core::kGranularBit));
    STATIC_CHECK(!readBy(SampleField::spacing, hba::core::kSpectralBit));
    STATIC_CHECK(readBy(SampleField::formant, hba::core::kSpectralBit));
    STATIC_CHECK(readBy(SampleField::formant, hba::core::kAdditiveBit));
    STATIC_CHECK(!readBy(SampleField::formant, hba::core::kGranularBit));
    STATIC_CHECK(readBy(SampleField::noise, hba::core::kAdditiveBit));
    // 19 continuous destinations and the Taps and Taper choices.
    int continuous = 0;
    for (const auto& r : hba::core::kSampleRanges)
        continuous += r.choices.empty() ? 1 : 0;
    CHECK(continuous == 19);
}

TEST_CASE("A product's order and its own ParamSpec", "[core][sample]") {
    struct Spec {
        std::string_view key;
        float max = 0.0f;
    };
    constexpr std::array order{SampleField::formant, SampleField::size};
    constexpr auto rows = hba::core::sampleRows(kAlone, -1, order);
    constexpr auto specs =
        hba::core::writeSampleRows<Spec>(rows, [](const hba::core::SampleRow& r) { return Spec{r.key, r.max}; });
    STATIC_CHECK(specs[0].key == "formant");
    STATIC_CHECK(specs[1].max == 250.0f);
}
