// SPDX-License-Identifier: GPL-3.0-or-later
// Shared JUCE AudioProcessorValueTreeState parameter layout & lock-free snapshot helpers.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <type_traits>

#include <array>
#include <atomic>
#include <cstddef>
#include <memory>
#include <string_view>

namespace hba::host {

inline juce::String toJuce(std::string_view utf8) {
    return juce::String::fromUTF8(utf8.data(), static_cast<int>(utf8.size()));
}

// Builds one JUCE parameter per spec. A spec needs key, name, kind (toggle / choice / continuous), def,
// choices and automatable; makeRange(spec) gives a continuous parameter's NormalisableRange and
// formatValue(spec, real) its display text.
//
// The overload taking parseValue(spec, text) -> std::optional<float> also reads typed text back (JUCE's
// valueFromString), so a host's own value entry accepts what the editor shows ("2.4k", "350 ms").
template <typename SpecRangeT, typename MakeRangeFn, typename FormatFn, typename ParseFn>
inline juce::AudioProcessorValueTreeState::ParameterLayout
makeParameterLayout(const SpecRangeT& specs, MakeRangeFn&& makeRange, FormatFn&& formatValue, ParseFn&& parseValue,
                    int parameterVersion = 1) {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& spec : specs) {
        using Kind = decltype(spec.kind);
        const juce::ParameterID pid{toJuce(spec.key), parameterVersion};
        const auto name = toJuce(spec.name);

        if (spec.kind == Kind::toggle) {
            layout.add(std::make_unique<juce::AudioParameterBool>(
                pid, name, spec.def >= 0.5f, juce::AudioParameterBoolAttributes().withAutomatable(spec.automatable)));
        } else if (spec.kind == Kind::choice) {
            juce::StringArray labels;
            for (const auto label : spec.choices)
                labels.add(toJuce(label));
            layout.add(std::make_unique<juce::AudioParameterChoice>(
                pid, name, labels, static_cast<int>(spec.def),
                juce::AudioParameterChoiceAttributes().withAutomatable(spec.automatable)));
        } else {
            const juce::NormalisableRange<float> range = makeRange(spec);
            auto attributes = juce::AudioParameterFloatAttributes()
                                  .withAutomatable(spec.automatable)
                                  .withStringFromValueFunction(
                                      [spec, formatValue](float real, int) { return toJuce(formatValue(spec, real)); });
            if constexpr (!std::is_same_v<std::decay_t<ParseFn>, std::nullptr_t>) {
                attributes = attributes.withValueFromStringFunction([spec, parseValue](const juce::String& text) {
                    if (const auto real = parseValue(spec, text.toStdString()))
                        return *real;
                    return text.getFloatValue(); // JUCE's own reading, for anything else
                });
            }
            layout.add(std::make_unique<juce::AudioParameterFloat>(pid, name, range, spec.def, std::move(attributes)));
        }
    }
    return layout;
}

template <typename SpecRangeT, typename MakeRangeFn, typename FormatFn>
inline juce::AudioProcessorValueTreeState::ParameterLayout
makeParameterLayout(const SpecRangeT& specs, MakeRangeFn&& makeRange, FormatFn&& formatValue,
                    int parameterVersion = 1) {
    return makeParameterLayout(specs, std::forward<MakeRangeFn>(makeRange), std::forward<FormatFn>(formatValue),
                               nullptr, parameterVersion);
}

// Caches each spec's raw APVTS value pointer at construction (message thread). snapshot() only loads
// atomics, so it is safe on the audio thread; it fills ParamsT::values in spec order. `specs` must
// outlive the snapshotter.
template <typename ParamsT, typename SpecArrayT> class ParameterSnapshotter {
  public:
    static constexpr std::size_t kCount = std::tuple_size_v<SpecArrayT>;

    ParameterSnapshotter(const juce::AudioProcessorValueTreeState& state, const SpecArrayT& specs) : specs_(&specs) {
        for (std::size_t i = 0; i < kCount; ++i) {
            raw_[i] = state.getRawParameterValue(toJuce(specs[i].key));
            jassert(raw_[i] != nullptr);
        }
    }

    ParameterSnapshotter(const juce::AudioProcessorValueTreeState&, const SpecArrayT&&) = delete;

    ParamsT snapshot() const noexcept {
        ParamsT out;
        for (std::size_t i = 0; i < kCount; ++i)
            out.values[i] = raw_[i] != nullptr ? raw_[i]->load(std::memory_order_relaxed) : (*specs_)[i].def;
        return out;
    }

  private:
    const SpecArrayT* specs_ = nullptr;
    std::array<std::atomic<float>*, kCount> raw_{};
};

} // namespace hba::host
