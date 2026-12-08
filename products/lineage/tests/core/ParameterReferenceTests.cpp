#include "ln/param_help.h"
#include "ln/params.h"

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

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp), where a parameter shown on
// several pages goes to the one it belongs to: the voicing is the kit's section on the Play page, the pad and its
// worlds are the stage's XY World, and the modulators each have a page of their own.
const std::array<Section, 11> kSections{{
    {"Macros", {"macro1", "macro2", "macro3", "macro4", "macro5", "macro6", "macro7", "macro8"}},
    {"Play",
     {"glide", "attack", "decay", "sustain", "release", "ampVelocity", "droneNote", "padHold", "playMode", "glideMode",
      "bendRange", "octave", "quality"}},
    {"XY World", {"padX", "padY", "padProgram", "padTouch"}},
    {"Core", {"unison", "detune", "tone", "coreMode"}},
    {"Filter 1", {"filt1Hz", "filt1Res", "filt1Keytrack", "filt1Mode"}},
    {"Drive", {"drive", "asym", "driveType", "postDrive", "postTone"}},
    {"Filter 2", {"filt2Hz", "filt2Res", "filt2Mode"}},
    {"Strata",
     {"genMix",       "strataPos",   "strataSpan",  "strataPitch",    "strataFine",  "strataFade", "strataSplit",
      "strataDir",    "strataBlend", "strataRoute", "strataKeytrack", "printBars",   "grainLen",   "grainOverlap",
      "grainStretch", "grainShape",  "grainSpray",  "grainReverse",   "grainSpread", "grainSync"}},
    {"Sub", {"subLevel", "subWarmth", "subSplit", "subPhase"}},
    {"Space", {"disperse", "density", "width", "outputGain", "limit", "ceiling"}},
    {"Matrix", {"motion"}},
}};

std::string sectionOf(const ln::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(ln::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(ln::kModCount * ln::kModFieldCount))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(ln::kModFieldCount));
    for (const auto& section : kSections)
        for (const auto key : section.keys)
            if (key == spec.key)
                return std::string(section.name);
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "lineage", ln::kParams, [](const ln::ParamSpec& spec, float value) { return ln::formatValue(spec, value); },
        sectionOf, [](const ln::ParamSpec& spec) { return hba::core::describe(ln::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(LN_PARAMETER_REFERENCE, "lineage", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             ln::kParams, [](const ln::ParamSpec& s, float v) { return ln::toNormalised(s, v); },
             [](const ln::ParamSpec& s, float n) { return ln::fromNormalised(s, n); },
             [](const ln::ParamSpec& s, float v) { return ln::formatValue(s, v); },
             [](const ln::ParamSpec& s, const std::string& text) { return ln::parseValueText(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(ln::kParams, ln::kParamHelp))
        FAIL_CHECK("ln/param_help.h: " << problem);
}
