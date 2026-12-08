// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ts/param_help.h"
#include "ts/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

namespace {

std::string sectionOf(const ts::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(ts::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(ts::kModCount * ts::kModParamStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(ts::kModParamStride));
    switch (spec.section) {
    case ts::Section::macro:
        return "Macros";
    case ts::Section::terrain:
        return "Terrain";
    case ts::Section::grain:
        return "Grain";
    case ts::Section::filter:
        return "Filter";
    case ts::Section::envelopes:
        return "Envelopes";
    case ts::Section::halo:
        return "Halo";
    case ts::Section::voicing:
        return "Voicing";
    case ts::Section::motion:
        return "Motion";
    case ts::Section::setup:
        return "Setup";
    }
    return "Terrain";
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "tessera", ts::kParams, [](const ts::ParamSpec& spec, float value) { return ts::formatValue(spec, value); },
        sectionOf, [](const ts::ParamSpec& spec) { return hba::core::describe(ts::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(TS_PARAMETER_REFERENCE, "tessera", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             ts::kParams, [](const ts::ParamSpec& s, float v) { return ts::toNormalized(s, v); },
             [](const ts::ParamSpec& s, float n) { return ts::fromNormalized(s, n); },
             [](const ts::ParamSpec& s, float v) { return ts::formatValue(s, v); },
             [](const ts::ParamSpec& s, const std::string& text) { return ts::parseValue(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(ts::kParams, ts::kParamHelp))
        FAIL_CHECK("ts/param_help.h: " << problem);
}
