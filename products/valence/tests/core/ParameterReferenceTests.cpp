#include "vl/param_help.h"
#include "vl/params.h"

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

// The page each parameter is on (ui/src/deck.cpp; the routing is the bench's Route row, ui/src/bench.cpp), where a
// parameter shown on several pages goes to the one it belongs to: the voicing is the kit's section on the Output
// page, the filter envelope is Env F's, and the LFOs each have a page of their own.
const std::array<Section, 10> kSections{{
    {"Macros", {"macro1", "macro2", "macro3", "macro4", "macro5", "macro6", "macro7", "macro8"}},
    {"Source",
     {"osc1Mode", "osc1Wave", "hyperDensity", "hyperDetune", "hyperSpread", "wtMorph", "osc1Shape", "osc2Mode",
      "osc2Wave", "osc2Semi", "osc2Fine", "oscBalance", "syncAmount", "fmAmount", "ringMod", "subShape", "subLevel",
      "noiseLevel"}},
    {"Route", {"filterRouting"}},
    {"Filter 1", {"filt1Type", "cutoff1", "res1", "keyTrack", "ladderPreSat"}},
    {"Saturate", {"satType", "satPost", "drive", "filterBalance", "vintageAir"}},
    {"Filter 2", {"filt2Type", "cutoff2", "res2", "cutoffLink"}},
    {"Space", {"phaserMix", "phaserRate", "chorusMix", "delayMix", "delayTime", "reverbMix", "reverbDecay"}},
    {"Output", {"playMode", "glide", "bendRange", "octave", "quality", "outputGain", "monoSubHz"}},
    {"Env A", {"ampAttack", "ampDecay", "ampSustain", "ampRelease"}},
    {"Env F", {"filtAttack", "filtDecay", "filtSustain", "filtRelease", "filtEnvAmt"}},
}};

std::string sectionOf(const vl::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(vl::ParamId::lfo1Shape);
    if (index >= first && index < first + static_cast<std::size_t>(vl::kLfoLaneCount * vl::kLfoFieldCount))
        return "LFO " + std::to_string(1 + (index - first) / static_cast<std::size_t>(vl::kLfoFieldCount));
    for (const auto& section : kSections)
        for (const auto key : section.keys)
            if (key == spec.key)
                return std::string(section.name);
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "valence", vl::kParams, [](const vl::ParamSpec& spec, float value) { return vl::formatValue(spec, value); },
        sectionOf, [](const vl::ParamSpec& spec) { return hba::core::describe(vl::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(VL_PARAMETER_REFERENCE, "valence", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             vl::kParams, [](const vl::ParamSpec& s, float v) { return vl::toNormalised(s, v); },
             [](const vl::ParamSpec& s, float n) { return vl::fromNormalised(s, n); },
             [](const vl::ParamSpec& s, float v) { return vl::formatValue(s, v); },
             [](const vl::ParamSpec& s, const std::string& text) { return vl::parseValueText(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(vl::kParams, vl::kParamHelp))
        FAIL_CHECK("vl/param_help.h: " << problem);
}
