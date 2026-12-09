// SPDX-License-Identifier: AGPL-3.0-or-later
#include "hl/param_help.h"
#include "hl/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

namespace {

std::string sectionOf(const hl::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(hl::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(hl::kModCount * hl::kModParamStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(hl::kModParamStride));
    switch (spec.section) {
    case hl::Section::macro:
        return "Macros";
    case hl::Section::osc:
        return "Oscillators";
    case hl::Section::filter:
        return "Filters";
    case hl::Section::envelopes:
        return "Envelopes";
    case hl::Section::space:
        return "Space";
    case hl::Section::voicing:
        return "Voicing";
    case hl::Section::motion:
        return "Motion";
    case hl::Section::setup:
        return "Setup";
    }
    return "Oscillators";
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "halide", hl::kParams, [](const hl::ParamSpec& spec, float value) { return hl::formatValue(spec, value); },
        sectionOf, [](const hl::ParamSpec& spec) { return hba::core::describe(hl::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(HL_PARAMETER_REFERENCE, "halide", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             hl::kParams, [](const hl::ParamSpec& s, float v) { return hl::toNormalized(s, v); },
             [](const hl::ParamSpec& s, float n) { return hl::fromNormalized(s, n); },
             [](const hl::ParamSpec& s, float v) { return hl::formatValue(s, v); },
             [](const hl::ParamSpec& s, const std::string& text) { return hl::parseValue(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(hl::kParams, hl::kParamHelp))
        FAIL_CHECK("hl/param_help.h: " << problem);
}
