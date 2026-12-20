// SPDX-License-Identifier: GPL-3.0-or-later
#include "Parameters.h"

#include <hba/core/param_math.h>
#include <hba/host/parameters.h>

#include <cmath>
#include <cstddef>

namespace livecut {

namespace {
bool continuous(const lc::ParamSpec& s) noexcept { return s.kind == lc::ParamKind::continuous; }
} // namespace

// A value back from the host's 0..1, settled: float's arithmetic loses a few units in the last place on the way there
// and back (80 ms read 79.9999924 ms, 100 Hz 99.9999008 Hz), and the value a preset, the editor or a typed entry set is
// the value that plays. A linear or power range holds a millionth of its span's decade (the round trip's error is
// under a tenth of that); a logarithmic one five significant figures (its error is relative, under a tenth of that).
float settled(const lc::ParamSpec& s, float real) noexcept {
    if (s.kind != lc::ParamKind::continuous || s.integer)
        return lc::clampValue(s, real);
    const auto span = static_cast<double>(s.max) - static_cast<double>(s.min);
    const auto exact = static_cast<double>(real);
    if (!std::isfinite(real) || !(span > 0.0) || real == 0.0f)
        return lc::clampValue(s, real);
    const auto logarithmic = s.skew == 0.0f && s.min > 0.0f;
    const auto decade = std::floor(std::log10(logarithmic ? std::abs(exact) : span));
    const auto quantum = std::pow(10.0, decade - (logarithmic ? 4.0 : 6.0));
    return lc::clampValue(s, static_cast<float>(std::round(exact / quantum) * quantum));
}

lc::Params settled(lc::Params params) noexcept {
    for (std::size_t i = 0; i < lc::kParamCount; ++i)
        params.values[i] = settled(lc::kParamSpecs[i], params.values[i]);
    return params;
}

float toNormalised(const lc::ParamSpec& s, float real) noexcept {
    return hba::core::toNormalisedLogSkew(lc::clampValue(s, real), s.min, s.max, s.def, s.skew, continuous(s));
}

float fromNormalised(const lc::ParamSpec& s, float normalised) noexcept {
    return settled(s, hba::core::fromNormalisedLogSkew(normalised, s.min, s.max, s.def, s.skew, continuous(s)));
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout(juce::AudioProcessor::WrapperType wrapper) {
    // Pro Tools lists the controls without their editor sections, including non-automatable ones.
    static constexpr auto aaxSpecs = [] {
        auto specs = lc::kParamSpecs;
        using P = lc::ParamId;
        specs[static_cast<std::size_t>(P::activity)].name = "SQPusher Activity";
        specs[static_cast<std::size_t>(P::grainActivity)].name = "Grain Activity";
        specs[static_cast<std::size_t>(P::sliceAttack)].name = "Slice Attack";
        specs[static_cast<std::size_t>(P::transientAttack)].name = "Impact Attack";
        specs[static_cast<std::size_t>(P::rollCurve)].name = "Rush Curve";
        specs[static_cast<std::size_t>(P::sliceCurve)].name = "Fade Curve";
        specs[static_cast<std::size_t>(P::tapeCurve)].name = "Tape Curve";
        return specs;
    }();

    // The table's own normalisation, its text and its typed values ("2.4k", "-3 dB", "D7" for the cutoff) reach the
    // host as they reach the editor. makeParameterLayout hands each lambda its own copy of the spec.
    return hba::host::makeParameterLayout(
        wrapper == juce::AudioProcessor::wrapperType_AAX ? aaxSpecs : lc::kParamSpecs,
        [](const lc::ParamSpec& s) {
            return juce::NormalisableRange<float>(
                s.min, s.max, [s](float, float, float norm) { return fromNormalised(s, norm); },
                [s](float, float, float real) { return toNormalised(s, real); },
                [s](float, float, float real) { return lc::clampValue(s, real); });
        },
        [](const lc::ParamSpec& s, float real) { return lc::formatValue(s, real); },
        [](const lc::ParamSpec& s, std::string_view text) { return lc::parseValueText(s, text); });
}

ParameterReader::ParameterReader(const juce::AudioProcessorValueTreeState& state) {
    for (std::size_t i = 0; i < lc::kParamCount; ++i) {
        read_[i] = hba::host::ParameterReadout(state, hba::host::toJuce(lc::kParamSpecs[i].key));
        jassert(read_[i].valid());
    }
}

lc::Params ParameterReader::read() const noexcept HBA_NONBLOCKING {
    lc::Params p;
    for (std::size_t i = 0; i < lc::kParamCount; ++i) {
        const auto& s = lc::kParamSpecs[i];
        const auto raw = read_[i].value(s.def);
        p.values[i] = std::isfinite(raw) ? lc::clampValue(s, raw) : s.def;
    }
    return p;
}

} // namespace livecut
