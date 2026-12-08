#include "lc/param_help.h"
#include "lc/params.h"

#include <hba/core/param_math.h>
#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp, ui/src/effects.cpp): the six
// stations (Cut, Slice, Impact, Glitch, Resonance, Output) plus Macros and Mod 1 / Mod 2.
std::string sectionOf(const lc::ParamSpec& spec, std::size_t) {
    using lc::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::phrase:
    case Section::cutProc11:
    case Section::warpCut:
    case Section::sqPusher:
    case Section::bounce:
    case Section::rush:
    case Section::loops:
    case Section::grain:
    case Section::tape:
        return "Cut";
    case Section::slice:
        return "Slice";
    case Section::glitch:
        return "Glitch";
    case Section::impact:
        return "Impact";
    case Section::resonance:
        return "Resonance";
    case Section::output:
        return "Output";
    case Section::motion:
        for (int mod = 0; mod < lc::kModCount; ++mod)
            for (int field = 0; field <= static_cast<int>(lc::ModField::speed); ++field)
                if (spec.id == lc::modParam(mod, static_cast<lc::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[core][reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "livecut-redux", lc::kParamSpecs,
        [](const lc::ParamSpec& spec, float value) { return lc::formatValue(spec, value); }, sectionOf,
        [](const lc::ParamSpec& spec) { return hba::core::describe(lc::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(LC_PARAMETER_REFERENCE, "livecut-redux", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             lc::kParamSpecs,
             [](const lc::ParamSpec& s, float v) {
                 return hba::core::toNormalisedLogSkew(lc::clampValue(s, v), s.min, s.max, s.def, s.skew,
                                                       s.kind == lc::ParamKind::continuous);
             },
             [](const lc::ParamSpec& s, float n) {
                 return hba::core::fromNormalisedLogSkew(n, s.min, s.max, s.def, s.skew,
                                                         s.kind == lc::ParamKind::continuous);
             },
             [](const lc::ParamSpec& s, float v) { return lc::formatValue(s, v); },
             [](const lc::ParamSpec& s, const std::string& text) { return lc::parseValueText(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(lc::kParamSpecs, lc::kParamHelp))
        FAIL_CHECK("lc/param_help.h: " << problem);
}
