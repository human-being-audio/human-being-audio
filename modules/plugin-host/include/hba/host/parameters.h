// SPDX-License-Identifier: GPL-3.0-or-later
// Shared JUCE AudioProcessorValueTreeState parameter layout & lock-free snapshot helpers.
#pragma once
#include <hba/host/depth_automation.h>

#include <juce_audio_processors/juce_audio_processors.h>

#include <type_traits>

#include <array>
#include <atomic>
#include <concepts>
#include <cstddef>
#include <memory>
#include <optional>
#include <ranges>
#include <string_view>
#include <unordered_set>

namespace hba::host {

inline juce::String toJuce(std::string_view utf8) {
    return juce::String::fromUTF8(utf8.data(), static_cast<int>(utf8.size()));
}

// Call after any product migrations, before replaceState. JUCE creates absent children with the live
// parameter value, so a previous sound would otherwise leak into a session saved before a row existed.
template <typename Specs> void defaultMissingParameters(juce::ValueTree& session, const Specs& specs) {
    std::unordered_set<juce::String> present;
    for (const auto& node : session)
        if (node.hasType("PARAM"))
            present.insert(node.getProperty("id").toString());
    for (const auto& spec : specs) {
        const auto id = toJuce(spec.key);
        if (!present.contains(id))
            session.appendChild(juce::ValueTree("PARAM", {{"id", id}, {"value", spec.def}}), nullptr);
    }
}

// A saved value loads back as itself, bit for bit, so saving again writes the same state (clap-validator's
// state-reproducibility-binary): JUCE keeps a parameter's real value and takes it to 0..1 and back on every load, and
// a skewed or logarithmic range's two float conversions are not exact inverses. So every value the parameter takes is
// snapped to where that round trip settles; both conversions are monotonic, so it does, in a step or two. A stepped
// range already snaps to its steps.
inline juce::NormalisableRange<float> withRoundTripSnap(juce::NormalisableRange<float> raw) {
    if (raw.interval > 0.0f)
        return raw;
    const auto settle = [raw](float value) {
        value = raw.snapToLegalValue(value);
        for (int step = 0; step < 8; ++step) {
            const float next = raw.snapToLegalValue(raw.convertFrom0to1(raw.convertTo0to1(value)));
            if (juce::exactlyEqual(next, value))
                break;
            value = next;
        }
        return value;
    };
    return {raw.start, raw.end, [raw](float, float, float norm) { return raw.convertFrom0to1(norm); },
            [raw](float, float, float real) { return raw.convertTo0to1(real); },
            [settle](float, float, float value) { return settle(value); }};
}

// Builds one JUCE parameter per spec. A spec needs key, name, kind (toggle / choice / continuous), def,
// choices and automatable; makeRange(spec) gives a continuous parameter's NormalisableRange and
// formatValue(spec, real) its display text. A spec may have a versionHint, the release it came with: an Audio Unit
// lists its parameters by that first, so one added with the hint of those before it would move them.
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
        int versionHint = parameterVersion;
        if constexpr (requires { spec.versionHint; })
            versionHint = spec.versionHint;
        const juce::ParameterID pid{toJuce(spec.key), versionHint};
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
            const juce::NormalisableRange<float> range = withRoundTripSnap(makeRange(spec));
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
    for (int i = 0; i < hba::core::kDepthSlots; ++i) {
        const auto attributes =
            juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction([](float value, int) { return juce::String(value * 100.0f, 1) + "%"; })
                .withValueFromStringFunction([](const juce::String& value) { return value.getFloatValue() / 100.0f; });
        layout.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{depthId(i), parameterVersion}, "Route Depth " + juce::String(i + 1),
            withRoundTripSnap(juce::NormalisableRange<float>(-1.0f, 1.0f)), 0.0f, attributes));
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

// A product's parameter table as the host's parameters, through the table's own functions, found beside its
// ParamSpec: fromNormalised and toNormalised its 0..1, formatValue its text and parseValueText typed values. A host
// shows and reads what the editor does ("2.4k", "-3 dB").
template <typename SpecRangeT>
inline juce::AudioProcessorValueTreeState::ParameterLayout makeParameterLayout(const SpecRangeT& specs) {
    using Spec = std::ranges::range_value_t<SpecRangeT>;
    static_assert(
        requires(const Spec& spec, float value, std::string_view text) {
            { fromNormalised(spec, value) } -> std::convertible_to<float>;
            { toNormalised(spec, value) } -> std::convertible_to<float>;
            formatValue(spec, value);
            { parseValueText(spec, text) } -> std::convertible_to<std::optional<float>>;
        }, "Give the product's ParamSpec fromNormalised, toNormalised, formatValue and parseValueText in its own "
           "namespace, or pass the table's functions to the makeParameterLayout overload that takes them.");
    return makeParameterLayout(
        specs,
        [](const Spec& spec) {
            return juce::NormalisableRange<float>(
                spec.min, spec.max, [spec](float, float, float norm) { return fromNormalised(spec, norm); },
                [spec](float, float, float real) { return toNormalised(spec, real); });
        },
        [](const Spec& spec, float real) { return formatValue(spec, real); },
        [](const Spec& spec, std::string_view text) { return parseValueText(spec, text); });
}

// One parameter's value as the engine reads it, in its own units (a choice's index, a toggle's 0 or 1): the
// parameter's own atomic, which host automation and a learned controller (hba/host/midi_learn.h) both set on the
// audio thread. APVTS's copy (getRawParameterValue) follows only when the parameter's listeners are told, which a
// learned controller leaves to the message thread. Built on the message thread; value() loads one atomic through
// JUCE's inline getters, so it is safe on the audio thread. A parameter of a kind JUCE does not ship reads APVTS's
// copy; an ID the state does not hold is not valid() and reads `fallback`.
class ParameterReadout {
  public:
    ParameterReadout() = default;
    ParameterReadout(const juce::AudioProcessorValueTreeState& state, const juce::String& id)
        : raw_(state.getRawParameterValue(id)) {
        auto* parameter = state.getParameter(id);
        float_ = dynamic_cast<juce::AudioParameterFloat*>(parameter);
        choice_ = dynamic_cast<juce::AudioParameterChoice*>(parameter);
        toggle_ = dynamic_cast<juce::AudioParameterBool*>(parameter);
        whole_ = dynamic_cast<juce::AudioParameterInt*>(parameter);
    }

    bool valid() const noexcept { return raw_ != nullptr; }
    float value(float fallback) const noexcept {
        if (float_ != nullptr)
            return float_->get();
        if (choice_ != nullptr)
            return static_cast<float>(choice_->getIndex());
        if (toggle_ != nullptr)
            return toggle_->get() ? 1.0f : 0.0f;
        if (whole_ != nullptr)
            return static_cast<float>(whole_->get());
        return raw_ != nullptr ? raw_->load(std::memory_order_relaxed) : fallback;
    }

  private:
    const std::atomic<float>* raw_ = nullptr;
    const juce::AudioParameterFloat* float_ = nullptr;
    const juce::AudioParameterChoice* choice_ = nullptr;
    const juce::AudioParameterBool* toggle_ = nullptr;
    const juce::AudioParameterInt* whole_ = nullptr;
};

// Resolves each spec's parameter at construction (message thread). snapshot() only loads atomics, so it is safe on
// the audio thread; it fills ParamsT::values in spec order. `specs` must outlive the snapshotter.
template <typename ParamsT, typename SpecArrayT> class ParameterSnapshotter {
  public:
    static constexpr std::size_t kCount = std::tuple_size_v<SpecArrayT>;

    ParameterSnapshotter(const juce::AudioProcessorValueTreeState& state, const SpecArrayT& specs) : specs_(&specs) {
        for (std::size_t i = 0; i < kCount; ++i) {
            read_[i] = ParameterReadout(state, toJuce(specs[i].key));
            jassert(read_[i].valid());
        }
    }

    ParameterSnapshotter(const juce::AudioProcessorValueTreeState&, const SpecArrayT&&) = delete;

    ParamsT snapshot() const noexcept {
        ParamsT out;
        for (std::size_t i = 0; i < kCount; ++i)
            out.values[i] = read_[i].value((*specs_)[i].def);
        return out;
    }

  private:
    const SpecArrayT* specs_ = nullptr;
    std::array<ParameterReadout, kCount> read_{};
};

} // namespace hba::host
