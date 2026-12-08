#include "ap/param_help.h"
#include "ap/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>

namespace {

std::string sectionOf(const ap::ParamSpec& spec, std::size_t) {
    using ap::ParamId;
    using ap::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::envelope:
        return "Envelope";
    case Section::space:
        return "Space";
    case Section::shimmer:
        return "Shimmer";
    case Section::tone:
        return "Tone";
    case Section::output:
    case Section::setup:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < ap::kModCount; ++mod)
            for (int field = 0; field < ap::kModFieldCount; ++field)
                if (spec.id == ap::modParam(mod, static_cast<ap::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "aperture", ap::kParams, [](const ap::ParamSpec& spec, float value) { return ap::formatValue(spec, value); },
        sectionOf, [](const ap::ParamSpec& spec) { return hba::core::describe(ap::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(AP_PARAMETER_REFERENCE, "aperture", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             ap::kParams, [](const ap::ParamSpec& s, float v) { return ap::toNormalised(s, v); },
             [](const ap::ParamSpec& s, float n) { return ap::fromNormalised(s, n); },
             [](const ap::ParamSpec& s, float v) { return ap::formatValue(s, v); },
             [](const ap::ParamSpec& s, const std::string& text) { return ap::parseValueText(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(ap::kParams, ap::kParamHelp))
        FAIL_CHECK("ap/param_help.h: " << problem);
}
