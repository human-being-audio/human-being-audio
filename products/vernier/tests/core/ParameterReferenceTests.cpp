// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vn/param_help.h"
#include "vn/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

namespace {

std::string sectionOf(const vn::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(vn::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(vn::kModCount * vn::kModParamStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(vn::kModParamStride));
    switch (spec.section) {
    case vn::Section::macro:
        return "Macros";
    case vn::Section::source:
        return "Source";
    case vn::Section::time:
        return "Time";
    case vn::Section::dac:
        return "Converter";
    case vn::Section::filter:
        return "Z-Plane Filter";
    case vn::Section::envelopes:
        return "Envelopes";
    case vn::Section::space:
        return "Space";
    case vn::Section::voicing:
        return "Voicing";
    case vn::Section::motion:
        return "Motion";
    case vn::Section::setup:
        return "Setup";
    }
    return "Source";
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "vernier", vn::kParams, [](const vn::ParamSpec& spec, float value) { return vn::formatValue(spec, value); },
        sectionOf, [](const vn::ParamSpec& spec) { return hba::core::describe(vn::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(VN_PARAMETER_REFERENCE, "vernier", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             vn::kParams, [](const vn::ParamSpec& s, float v) { return vn::toNormalized(s, v); },
             [](const vn::ParamSpec& s, float n) { return vn::fromNormalized(s, n); },
             [](const vn::ParamSpec& s, float v) { return vn::formatValue(s, v); },
             [](const vn::ParamSpec& s, const std::string& text) { return vn::parseValue(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(vn::kParams, vn::kParamHelp))
        FAIL_CHECK("vn/param_help.h: " << problem);
}
