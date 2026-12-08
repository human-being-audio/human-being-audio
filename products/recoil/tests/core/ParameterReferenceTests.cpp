// SPDX-License-Identifier: AGPL-3.0-or-later
#include "rc/param_help.h"
#include "rc/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>

namespace {

std::string sectionOf(const rc::ParamSpec& spec, std::size_t) {
    using rc::ParamId;
    using rc::Section;
    switch (spec.section) {
    case Section::macros:
        return "Macros";
    case Section::trajectory:
        return "Trajectory";
    case Section::fusion:
        return "Fusion";
    case Section::capture:
        return "Capture";
    case Section::filter:
        return "Filter";
    case Section::space:
        return "Space";
    case Section::output:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < rc::kModCount; ++mod)
            for (int field = 0; field < rc::kModFieldCount; ++field)
                if (spec.id == rc::modParam(mod, static_cast<rc::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "recoil", rc::kParams, [](const rc::ParamSpec& spec, float value) { return rc::formatValue(spec, value); },
        sectionOf, [](const rc::ParamSpec& spec) { return hba::core::describe(rc::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(RC_PARAMETER_REFERENCE, "recoil", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             rc::kParams, [](const rc::ParamSpec& s, float v) { return rc::toNormalised(s, v); },
             [](const rc::ParamSpec& s, float n) { return rc::fromNormalised(s, n); },
             [](const rc::ParamSpec& s, float v) { return rc::formatValue(s, v); },
             [](const rc::ParamSpec& s, const std::string& text) { return rc::parseValueText(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(rc::kParams, rc::kParamHelp))
        FAIL_CHECK("rc/param_help.h: " << problem);
}
