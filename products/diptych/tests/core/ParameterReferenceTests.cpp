#include "dp/param_help.h"
#include "dp/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): the table's section, with the
// setup in the voicing column on Output, Motion's amount on the Matrix page and each Motion modulator on its own
// page.
std::string sectionOf(const dp::ParamSpec& spec, std::size_t) {
    using dp::ParamId;
    using dp::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::filter1:
        return "Filter 1";
    case Section::filter2:
        return "Filter 2";
    case Section::circuit:
        return "Circuit";
    case Section::follow:
        return "Follow";
    case Section::output:
    case Section::setup:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < dp::kModCount; ++mod)
            for (int field = 0; field < dp::kModFieldCount; ++field)
                if (spec.id == dp::modParam(mod, static_cast<dp::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "diptych", dp::kParams, [](const dp::ParamSpec& spec, float value) { return dp::formatValue(spec, value); },
        sectionOf, [](const dp::ParamSpec& spec) { return hba::core::describe(dp::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(DP_PARAMETER_REFERENCE, "diptych", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             dp::kParams, [](const dp::ParamSpec& s, float v) { return dp::toNormalised(s, v); },
             [](const dp::ParamSpec& s, float n) { return dp::fromNormalised(s, n); },
             [](const dp::ParamSpec& s, float v) { return dp::formatValue(s, v); },
             [](const dp::ParamSpec& s, const std::string& text) { return dp::parseValueText(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(dp::kParams, dp::kParamHelp))
        FAIL_CHECK("dp/param_help.h: " << problem);
}
