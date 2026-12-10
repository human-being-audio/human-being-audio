// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ct/param_help.h"
#include "ct/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

namespace {

std::string sectionOf(const ct::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(ct::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(ct::kModCount * ct::kModParamStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(ct::kModParamStride));
    switch (spec.section) {
    case ct::Section::macro:
        return "Macros";
    case ct::Section::exciter:
        return "Exciter";
    case ct::Section::resonator:
        return "Waveguide";
    case ct::Section::body:
        return "Modal Body";
    case ct::Section::formant:
        return "Formant & Filter";
    case ct::Section::envelopes:
        return "Envelopes";
    case ct::Section::space:
        return "Chamber & Output";
    case ct::Section::voicing:
        return "Voicing";
    case ct::Section::motion:
        return "Motion";
    case ct::Section::gestures:
        return "Morph & Gestures";
    case ct::Section::setup:
        return "Setup";
    }
    return "Exciter";
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "catenary", ct::kParams, [](const ct::ParamSpec& spec, float value) { return ct::formatValue(spec, value); },
        sectionOf, [](const ct::ParamSpec& spec) { return hba::core::describe(ct::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(CT_PARAMETER_REFERENCE, "catenary", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             ct::kParams, [](const ct::ParamSpec& s, float v) { return ct::toNormalized(s, v); },
             [](const ct::ParamSpec& s, float n) { return ct::fromNormalized(s, n); },
             [](const ct::ParamSpec& s, float v) { return ct::formatValue(s, v); },
             [](const ct::ParamSpec& s, const std::string& text) { return ct::parseValue(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(ct::kParams, ct::kParamHelp))
        FAIL_CHECK("ct/param_help.h: " << problem);
}
