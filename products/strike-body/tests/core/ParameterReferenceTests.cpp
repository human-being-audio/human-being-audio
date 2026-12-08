#include "sb/param_help.h"
#include "sb/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): the table's group, with the click
// on the Wire page, the room on Output, the setup where the editor shows it (the voicing column and Solo on Play,
// each layer's Mute on its own page) and each modulator on its own Motion page. Bypass is the host's switch.
std::string sectionOf(const sb::ParamSpec& spec, std::size_t) {
    using sb::ParamGroup;
    using sb::ParamId;
    switch (spec.group) {
    case ParamGroup::macros:
        return "Macros";
    case ParamGroup::performance:
        return "Play";
    case ParamGroup::body:
        return "Body";
    case ParamGroup::shell:
        return "Shell";
    case ParamGroup::wire:
    case ParamGroup::click:
        return "Wire";
    case ParamGroup::punch:
        return spec.id == ParamId::roomAmt ? "Output" : "Punch";
    case ParamGroup::drive:
        return "Drive";
    case ParamGroup::output:
        return "Output";
    case ParamGroup::modulators:
        if (spec.id == ParamId::env1Time)
            return "Env 1";
        if (spec.id == ParamId::env2Time)
            return "Env 2";
        return "LFO";
    case ParamGroup::setup:
        switch (spec.id) {
        case ParamId::keyTrack:
        case ParamId::chokeMode:
        case ParamId::quality:
        case ParamId::ghostBelow:
        case ParamId::layerSolo:
            return "Play";
        case ParamId::bodyMute:
            return "Body";
        case ParamId::shellMute:
            return "Shell";
        case ParamId::wireMute:
            return "Wire";
        case ParamId::bypass:
            return "Host";
        default:
            return {};
        }
    }
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "strike-body", sb::kParams, [](const sb::ParamSpec& spec, float value) { return sb::formatValue(spec, value); },
        sectionOf, [](const sb::ParamSpec& spec) { return hba::core::describe(sb::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(SB_PARAMETER_REFERENCE, "strike-body", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             sb::kParams, [](const sb::ParamSpec& s, float v) { return sb::toNormalised(s, v); },
             [](const sb::ParamSpec& s, float n) { return sb::fromNormalised(s, n); },
             [](const sb::ParamSpec& s, float v) { return sb::formatValue(s, v); },
             [](const sb::ParamSpec& s, const std::string& text) { return sb::parseValueText(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(sb::kParams, sb::kParamHelp))
        FAIL_CHECK("sb/param_help.h: " << problem);
}
