#include "cl/param_help.h"
#include "cl/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): the table's group, with the fill
// on the Fill page, the pad's CC rate on Output, and each Motion modulator on its own page.
std::string sectionOf(const cl::ParamSpec& spec, std::size_t) {
    using cl::ParamGroup;
    switch (spec.group) {
    case ParamGroup::macros:
        return "Macros";
    case ParamGroup::groove:
        if (spec.key == "fillEvery" || spec.key == "fillNow")
            return "Fill";
        return "Groove";
    case ParamGroup::slicer:
        return "Slicer";
    case ParamGroup::pad:
        if (spec.key == "ccThinMs")
            return "Output";
        return "Play";
    case ParamGroup::sound:
        return "Output";
    case ParamGroup::motion1:
        return "Motion 1";
    case ParamGroup::motion2:
        return "Motion 2";
    }
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "cutline", cl::kParams, [](const cl::ParamSpec& spec, float value) { return cl::formatValue(spec, value); },
        sectionOf, [](const cl::ParamSpec& spec) { return hba::core::describe(cl::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(CL_PARAMETER_REFERENCE, "cutline", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             cl::kParams, [](const cl::ParamSpec& s, float v) { return cl::toNormalised(s, v); },
             [](const cl::ParamSpec& s, float n) { return cl::fromNormalised(s, n); },
             [](const cl::ParamSpec& s, float v) { return cl::formatValue(s, v); },
             [](const cl::ParamSpec& s, const std::string& text) { return cl::parseValue(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(cl::kParams, cl::kParamHelp))
        FAIL_CHECK("cl/param_help.h: " << problem);
}
