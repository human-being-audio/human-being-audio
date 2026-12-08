#include "cd/param_help.h"
#include "cd/params.h"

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

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): the focus band is the Field
// page's handles, and Mix, Auto Makeup and Output, which the Peer Bus page repeats, belong to Master.
const std::array<Section, 8> kSections{{
    {"Macros", {"macro1", "macro2", "macro3", "macro4", "macro5", "macro6", "macro7", "macro8"}},
    {"Field",
     {"triggerSource", "deltaListen", "force", "sensitivity", "attackMs", "releaseMs", "spread", "keyTilt",
      "duckFloorDb", "attractCeilDb", "focusLowHz", "focusHighHz"}},
    {"Parting",
     {"partMode", "parting", "partWidth", "partFreqHz", "partSlope", "magnetHarm", "magnetGlue", "stereoLink"}},
    {"Sub Phase",
     {"subPolarity", "subShield", "subLock", "subFreq", "subPhaseDeg", "phaseSpeed", "phaseConf", "subGain", "subDuck",
      "subDuckRelMs"}},
    {"STN & Glue",
     {"stnFocus", "transPunch", "bodyGlue", "sineWeight", "sineGain", "transWeight", "transGain", "noiseWeight",
      "noiseGain", "drive", "driveTone"}},
    {"Peer Bus", {"peerSendBus", "monitorTrigger", "peerRole", "auditionScene", "perfX", "perfY"}},
    {"Master",
     {"filterMode", "quality", "limit", "filterHz", "filterRes", "toneTilt", "width", "autoGain", "ceiling", "mix",
      "outputGain"}},
    {"Matrix", {"motion"}},
}};

std::string sectionOf(const cd::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(cd::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(cd::kModCount * cd::kModStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(cd::kModStride));
    for (const auto& section : kSections)
        for (const auto key : section.keys)
            if (key == spec.key)
                return std::string(section.name);
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "conduit", cd::kParams, [](const cd::ParamSpec& spec, float value) { return cd::formatValue(spec, value); },
        sectionOf, [](const cd::ParamSpec& spec) { return hba::core::describe(cd::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(CD_PARAMETER_REFERENCE, "conduit", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             cd::kParams, [](const cd::ParamSpec& s, float v) { return cd::toNormalised(s, v); },
             [](const cd::ParamSpec& s, float n) { return cd::fromNormalised(s, n); },
             [](const cd::ParamSpec& s, float v) { return cd::formatValue(s, v); },
             [](const cd::ParamSpec& s, const std::string& text) { return cd::parseValueText(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(cd::kParams, cd::kParamHelp))
        FAIL_CHECK("cd/param_help.h: " << problem);
}
