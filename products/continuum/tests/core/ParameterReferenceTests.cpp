#include "cn/param_help.h"
#include "cn/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <initializer_list>
#include <string>
#include <string_view>

namespace {

struct Section {
    std::string_view name;
    std::initializer_list<std::string_view> keys;
};

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): Top Strip is the stage's top strip
// (the engine tokens, Freeze, Audition), and a value two pages show sits with the part of the chain that uses it.
const std::array<Section, 8> kSections{{
    {"Macros", {"macro1", "macro2", "macro3", "macro4", "macro5", "macro6", "macro7", "macro8"}},
    {"Top Strip", {"engineMode", "freeze", "auditionLoop"}},
    {"Transport",
     {"targetSource", "targetBank", "morph", "transportShift", "phaseCoherence", "otSharpness", "ampLock", "otFormant",
      "feedback"}},
    {"Corpus",
     {"corpusWorld", "corpusX", "corpusY", "corpusFollow", "kernelLen", "corpusDamp", "stereoDecor", "cascadeBalance"}},
    {"Sculpt",
     {"sculptMode", "captureBars", "sculptSync", "delayWarp", "echoRate", "sculptSpread", "sculptAmpWeight",
      "sculptPos"}},
    {"Guard",
     {"subShield", "limit", "quality", "subSplit", "transientBypass", "transientSens", "ceiling", "mix", "outputGain"}},
    {"Filter", {"filterMode", "filterHz", "filterRes", "toneTilt", "width"}},
    {"Matrix", {"motion"}},
}};

std::string sectionOf(const cn::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(cn::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(cn::kModCount * cn::kModStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(cn::kModStride));
    for (const auto& section : kSections)
        for (const auto key : section.keys)
            if (key == spec.key)
                return std::string(section.name);
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "continuum", cn::kParams, [](const cn::ParamSpec& spec, float value) { return cn::formatValue(spec, value); },
        sectionOf, [](const cn::ParamSpec& spec) { return hba::core::describe(cn::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(CN_PARAMETER_REFERENCE, "continuum", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             cn::kParams, [](const cn::ParamSpec& s, float v) { return cn::toNormalised(s, v); },
             [](const cn::ParamSpec& s, float n) { return cn::fromNormalised(s, n); },
             [](const cn::ParamSpec& s, float v) { return cn::formatValue(s, v); },
             [](const cn::ParamSpec& s, const std::string& text) { return cn::parseValueText(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(cn::kParams, cn::kParamHelp))
        FAIL_CHECK("cn/param_help.h: " << problem);
}
