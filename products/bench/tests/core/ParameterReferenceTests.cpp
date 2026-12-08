#include "bn/param_help.h"
#include "bn/params.h"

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

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): Audition sits beside the split
// tokens on the stage's top strip, and Mix and Output, which the Split and LUT Lab pages repeat, belong to Master.
const std::array<Section, 5> kSections{{
    {"Macros", {"macro1", "macro2", "macro3", "macro4", "macro5", "macro6", "macro7", "macro8"}},
    {"Split",
     {"splitMode", "splitFocus", "splitLowHz", "splitHighHz", "perfX", "perfY", "busFeedback", "quality",
      "auditionLoop"}},
    {"LUT Lab", {"curveDrive"}},
    {"Master",
     {"filterMode", "filterHz", "filterRes", "toneTilt", "subShield", "subSplit", "width", "limit", "ceiling", "mix",
      "outputGain"}},
    {"Matrix", {"motion"}},
}};

// A lane's page shows the parameters its own lookups name (ui/src/deck.cpp lanePage).
bool onLanePage(bn::ParamId id, int lane) {
    using namespace bn;
    for (int slot = 0; slot < kSlotsPerLane; ++slot)
        if (id == laneModParam(lane, slot) || id == laneAmtParam(lane, slot) || id == laneToneParam(lane, slot) ||
            id == laneCharParam(lane, slot))
            return true;
    return id == laneGainParam(lane) || id == laneWidthParam(lane) || id == laneMuteParam(lane) ||
           id == laneSoloParam(lane);
}

std::string sectionOf(const bn::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(bn::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(bn::kModCount * bn::kModStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(bn::kModStride));
    const auto id = static_cast<bn::ParamId>(index);
    for (int lane = 0; lane < bn::kLaneCount; ++lane)
        if (onLanePage(id, lane))
            return std::string("Lane ") + static_cast<char>('A' + lane);
    for (const auto& section : kSections)
        for (const auto key : section.keys)
            if (key == spec.key)
                return std::string(section.name);
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "bench", bn::kParams, [](const bn::ParamSpec& spec, float value) { return bn::formatValue(spec, value); },
        sectionOf, [](const bn::ParamSpec& spec) { return hba::core::describe(bn::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(BN_PARAMETER_REFERENCE, "bench", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             bn::kParams, [](const bn::ParamSpec& s, float v) { return bn::toNormalised(s, v); },
             [](const bn::ParamSpec& s, float n) { return bn::fromNormalised(s, n); },
             [](const bn::ParamSpec& s, float v) { return bn::formatValue(s, v); },
             [](const bn::ParamSpec& s, const std::string& text) { return bn::parseValueText(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(bn::kParams, bn::kParamHelp))
        FAIL_CHECK("bn/param_help.h: " << problem);
}
