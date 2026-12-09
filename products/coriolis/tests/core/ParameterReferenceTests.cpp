#include "co/param_help.h"
#include "co/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>

namespace {

std::string sectionOf(const co::ParamSpec& spec, std::size_t) {
    using co::ParamId;
    using co::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::field:
        return "Morph Field";
    case Section::nodeA:
        return "Node A";
    case Section::nodeB:
        return "Node B";
    case Section::nodeC:
        return "Node C";
    case Section::nodeD:
        return "Node D";
    case Section::tone:
        return "Tone & Space";
    case Section::output:
    case Section::setup:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < co::kModCount; ++mod)
            for (int field = 0; field < co::kModFieldCount; ++field)
                if (spec.id == co::modParam(mod, static_cast<co::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "coriolis", co::kParams, [](const co::ParamSpec& spec, float value) { return co::formatValue(spec, value); },
        sectionOf, [](const co::ParamSpec& spec) { return hba::core::describe(co::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(CO_PARAMETER_REFERENCE, "coriolis", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             co::kParams, [](const co::ParamSpec& s, float v) { return co::toNormalised(s, v); },
             [](const co::ParamSpec& s, float n) { return co::fromNormalised(s, n); },
             [](const co::ParamSpec& s, float v) { return co::formatValue(s, v); },
             [](const co::ParamSpec& s, const std::string& text) { return co::parseValueText(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(co::kParams, co::kParamHelp))
        FAIL_CHECK("co/param_help.h: " << problem);
}
