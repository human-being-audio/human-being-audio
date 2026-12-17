// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The parameter rows of the three sample engines (Granular, hba/dsp/grain_engine.h; Spectral,
// hba/dsp/spectral_engine.h; Additive, hba/dsp/partial_engine.h) and the Formant row Spectral and Additive share,
// written once for every product's table.
//
// The lane_params.h pattern: a product names its stems (Kindred's "pad" and "Pad", numbered per pad) and the order
// it wants; sampleRows gives back neutral rows (field, key, name, range, default, skew, unit, labels, the engines
// that read it) that the product writes in its own ParamSpec, which knows its kinds, modulation scales and sections,
// so every product that plays these engines offers the same rows. The engines clamp to these same ranges (the
// modules suite holds them equal), so no product can offer travel an engine takes away.

#include <hba/core/value_text.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace hba::core {

enum class SampleField : std::uint8_t {
    // Granular
    size,
    density,
    jitter,
    spread,
    smooth,
    spacing,
    taps,
    taper,
    // Spectral
    fill,
    blur,
    sift,
    low,
    high,
    comb,
    // Additive
    partials,
    wobble,
    oddEven,
    inharmonic,
    shift,
    noise,
    // Spectral and Additive
    formant,
};
inline constexpr std::size_t kSampleFieldCount = 21;

// Which engines read a row, as bits: an editor shows only the chosen engine's rows.
enum SampleEngineBit : std::uint8_t {
    kGranularBit = 1u << 0,
    kSpectralBit = 1u << 1,
    kAdditiveBit = 1u << 2,
};

// Additive's most partials: nine voices of 256 cost about a tenth of a core at 48 kHz. The row's maximum reads this;
// hba_dsp, which does not depend on hba_core, keeps its own hba::dsp::kPartialLimit for the bank's clamp, and the
// modules suite's static_assert holds the two equal.
inline constexpr int kPartialLimit = 256;

// The choice rows' labels: Taps 1..8 (index 0 is one tap), and the grain window Taper in the engine's order.
// ("Shape" is the design system's word for a modulator's cycle.)
inline constexpr std::array<std::string_view, 8> kGrainTapLabels{"1", "2", "3", "4", "5", "6", "7", "8"};
inline constexpr std::array<std::string_view, 4> kGrainTaperLabels{"Smooth", "Sharp", "Pluck", "Swell"};

// A row's range, default, skew and unit, by field: what every product offers.
struct SampleRange {
    float min = 0.0f;
    float max = 1.0f;  // a choice's maximum is its label count less one
    float def = 0.0f;  // a choice's default is its index
    float skew = 1.0f; // 0 = logarithmic, as hba::core::fromNormalisedLogSkew reads it
    Unit unit = Unit::none;
    std::span<const std::string_view> choices{}; // empty for a continuous row
    bool whole = false;                          // a continuous row played in whole numbers
    std::uint8_t engines = 0;                    // SampleEngineBit
};

inline constexpr std::array<SampleRange, kSampleFieldCount> kSampleRanges{{
    {.min = 2.0f, .max = 250.0f, .def = 40.0f, .skew = 0.0f, .unit = Unit::ms, .engines = kGranularBit},
    {.min = 1.0f, .max = 10.0f, .def = 2.0f, .engines = kGranularBit},
    {.def = 0.03f, .unit = Unit::percent, .engines = kGranularBit},
    {.unit = Unit::percent, .engines = kGranularBit},
    {.def = 1.0f, .unit = Unit::percent, .engines = kGranularBit},
    {.unit = Unit::percent, .engines = kGranularBit},
    {.max = 7.0f, .choices = kGrainTapLabels, .engines = kGranularBit},
    {.max = 3.0f, .choices = kGrainTaperLabels, .engines = kGranularBit},

    {.unit = Unit::percent, .engines = kSpectralBit},
    {.unit = Unit::percent, .engines = kSpectralBit},
    {.unit = Unit::percent, .engines = kSpectralBit},
    {.min = 20.0f, .max = 20000.0f, .def = 20.0f, .skew = 0.0f, .unit = Unit::hz, .engines = kSpectralBit},
    {.min = 20.0f, .max = 20000.0f, .def = 20000.0f, .skew = 0.0f, .unit = Unit::hz, .engines = kSpectralBit},
    {.unit = Unit::percent, .engines = kSpectralBit},

    // Partials is logarithmic so the first dozen, where the sound changes most, have room on the travel; 128 by
    // default, so a 41 Hz saw keeps its partials to 5 kHz.
    {.min = 1.0f,
     .max = static_cast<float>(kPartialLimit),
     .def = 128.0f,
     .skew = 0.0f,
     .whole = true,
     .engines = kAdditiveBit},
    {.def = 1.0f, .unit = Unit::percent, .engines = kAdditiveBit},
    {.min = -1.0f, .unit = Unit::percent, .engines = kAdditiveBit},
    {.min = -1.0f, .unit = Unit::percent, .engines = kAdditiveBit},
    {.min = -1000.0f, .max = 1000.0f, .unit = Unit::hz, .engines = kAdditiveBit},
    {.max = 2.0f, .def = 1.0f, .unit = Unit::percent, .engines = kAdditiveBit},

    {.min = -24.0f, .max = 24.0f, .unit = Unit::semitones, .engines = kSpectralBit | kAdditiveBit},
}};

constexpr const SampleRange& sampleRange(SampleField field) { return kSampleRanges[static_cast<std::size_t>(field)]; }

// The key suffix of each field: "pad1" + "Size".
inline constexpr std::array<std::string_view, kSampleFieldCount> kSampleKeySuffixes{
    "Size", "Density", "Jitter", "Spread",   "Smooth", "Spacing", "Taps",       "Taper", "Fill",  "Blur",   "Sift",
    "Low",  "High",    "Comb",   "Partials", "Wobble", "OddEven", "Inharmonic", "Shift", "Noise", "Formant"};

// Each field's display word, after the product's stem: "Pad 1" + "Size".
using SampleWords = std::array<std::string_view, kSampleFieldCount>;
inline constexpr SampleWords kSampleWords{
    "Size", "Density", "Jitter", "Spread",   "Smooth", "Spacing",  "Taps",       "Taper", "Fill",  "Blur",   "Sift",
    "Low",  "High",    "Comb",   "Partials", "Wobble", "Odd/Even", "Inharmonic", "Shift", "Noise", "Formant"};

// What every row of one product's instance shares. With an empty key stem and no number the key is the suffix
// with its first letter lowered ("size"); with an empty name stem and no number the name is the word alone.
struct SampleDesign {
    std::string_view keyStem = "";
    std::string_view nameStem = "";
    SampleWords words = kSampleWords;
};

struct SampleRow {
    SampleField field{};
    int index = -1; // the product's numbered instance (Kindred's pad), 0-based; -1 where it has only one
    std::string_view key;
    std::string_view name;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    float skew = 1.0f;
    Unit unit = Unit::none;
    std::span<const std::string_view> choices{};
    bool whole = false;
    std::uint8_t engines = 0;
};

namespace sample_detail {
inline constexpr std::size_t kTextCapacity = 1024;

constexpr std::size_t append(std::array<char, kTextCapacity>& out, std::size_t at, std::string_view text,
                             bool lowerFirst = false) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        out[at++] = lowerFirst && i == 0 && c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return at;
}
} // namespace sample_detail

// The keys and names of one instance, kept where the rows' string_views can point for good: declare it as a
// namespace-scope constexpr variable.
struct SampleText {
    std::array<char, sample_detail::kTextCapacity> chars{};
    std::array<std::uint16_t, kSampleFieldCount * 2> ends{};

    constexpr std::string_view at(std::size_t i) const {
        const std::size_t begin = i == 0 ? 0 : ends[i - 1];
        return {chars.data() + begin, static_cast<std::size_t>(ends[i] - begin)};
    }
    constexpr std::string_view key(SampleField f) const { return at(static_cast<std::size_t>(f) * 2); }
    constexpr std::string_view name(SampleField f) const { return at(static_cast<std::size_t>(f) * 2 + 1); }
};

// The text of instance `index` (0-based, shown from 1; -1 for a product with one instance).
constexpr SampleText sampleText(int index, const SampleDesign& design = {}) {
    SampleText text;
    const char digit[1]{static_cast<char>('0' + index + 1)};
    const std::string_view number = index >= 0 ? std::string_view{digit, 1} : std::string_view{};
    std::size_t at = 0;
    for (std::size_t f = 0; f < kSampleFieldCount; ++f) {
        at = sample_detail::append(text.chars, at, design.keyStem);
        at = sample_detail::append(text.chars, at, number);
        const bool bare = design.keyStem.empty() && number.empty();
        at = sample_detail::append(text.chars, at, kSampleKeySuffixes[f], bare);
        text.ends[f * 2] = static_cast<std::uint16_t>(at);
        const std::size_t nameStart = at;
        at = sample_detail::append(text.chars, at, design.nameStem);
        if (!number.empty()) {
            if (at > nameStart)
                at = sample_detail::append(text.chars, at, " ");
            at = sample_detail::append(text.chars, at, number);
        }
        if (at > nameStart)
            at = sample_detail::append(text.chars, at, " ");
        at = sample_detail::append(text.chars, at, design.words[f]);
        text.ends[f * 2 + 1] = static_cast<std::uint16_t>(at);
    }
    return text;
}

// The texts of instances 1..Count.
template <std::size_t Count> constexpr std::array<SampleText, Count> sampleTexts(const SampleDesign& design = {}) {
    static_assert(Count <= 9, "an instance's number is one digit in its key");
    std::array<SampleText, Count> texts{};
    for (std::size_t i = 0; i < Count; ++i)
        texts[i] = sampleText(static_cast<int>(i), design);
    return texts;
}

constexpr SampleRow sampleRow(const SampleText& text, int index, SampleField field) {
    const SampleRange& r = sampleRange(field);
    return {field, index,  text.key(field), text.name(field), r.min,   r.max,
            r.def, r.skew, r.unit,          r.choices,        r.whole, r.engines};
}

// Every field in the order the engines list them: Granular, Spectral, Additive, then Formant.
inline constexpr std::array<SampleField, kSampleFieldCount> kSampleOrder{
    SampleField::size,    SampleField::density, SampleField::jitter,     SampleField::spread, SampleField::smooth,
    SampleField::spacing, SampleField::taps,    SampleField::taper,      SampleField::fill,   SampleField::blur,
    SampleField::sift,    SampleField::low,     SampleField::high,       SampleField::comb,   SampleField::partials,
    SampleField::wobble,  SampleField::oddEven, SampleField::inharmonic, SampleField::shift,  SampleField::noise,
    SampleField::formant};

// One instance's rows in the product's order.
template <std::size_t N>
constexpr std::array<SampleRow, N> sampleRows(const SampleText& text, int index,
                                              const std::array<SampleField, N>& order) {
    std::array<SampleRow, N> rows{};
    for (std::size_t i = 0; i < N; ++i)
        rows[i] = sampleRow(text, index, order[i]);
    return rows;
}

// All of one instance's rows, in kSampleOrder.
constexpr std::array<SampleRow, kSampleFieldCount> sampleRows(const SampleText& text, int index) {
    return sampleRows(text, index, kSampleOrder);
}

// An instance's rows written in the product's own ParamSpec.
template <typename Spec, std::size_t N, typename Write>
constexpr std::array<Spec, N> writeSampleRows(const std::array<SampleRow, N>& rows, Write write) {
    std::array<Spec, N> specs{};
    for (std::size_t i = 0; i < N; ++i)
        specs[i] = write(rows[i]);
    return specs;
}

// Whether a row is read by `engine` (one SampleEngineBit).
constexpr bool readBy(SampleField field, SampleEngineBit engine) { return (sampleRange(field).engines & engine) != 0; }

} // namespace hba::core
