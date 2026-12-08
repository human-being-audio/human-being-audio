#include "pv/param_help.h"
#include "pv/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): the table's section, with each
// engine's own settings on the Colour pages, Chords From and Quality on the Chords page, each Motion modulator on
// its own page, and Latency and Demo Loop, which no page shows, under Setup.
std::string sectionOf(const pv::ParamSpec& spec, std::size_t) {
    using pv::ParamId;
    using pv::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::colour:
    case Section::engine:
        return "Colour";
    case Section::chords:
        return "Chords";
    case Section::space:
        return "Space";
    case Section::vowel:
        return "Vowel";
    case Section::shield:
        return "Shield";
    case Section::sub:
        return "Sub";
    case Section::tame:
        return "Tame";
    case Section::output:
        return "Output";
    case Section::motion:
        for (int mod = 0; mod < pv::kModCount; ++mod)
            for (int field = 0; field < pv::kModFieldCount; ++field)
                if (spec.id == pv::modParam(mod, static_cast<pv::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    case Section::setup:
        if (spec.id == ParamId::chordSource || spec.id == ParamId::quality)
            return "Chords";
        if (spec.id == ParamId::latencyMode || spec.id == ParamId::demo)
            return "Setup";
        return {};
    }
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "prism-vein", pv::kParamSpecs,
        [](const pv::ParamSpec& spec, float value) { return pv::formatValue(spec, value); }, sectionOf,
        [](const pv::ParamSpec& spec) { return hba::core::describe(pv::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(PV_PARAMETER_REFERENCE, "prism-vein", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             pv::kParamSpecs, [](const pv::ParamSpec& s, float v) { return pv::toNormalised(s, v); },
             [](const pv::ParamSpec& s, float n) { return pv::fromNormalised(s, n); },
             [](const pv::ParamSpec& s, float v) { return pv::formatValue(s, v); },
             [](const pv::ParamSpec& s, const std::string& text) { return pv::parseValueText(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(pv::kParamSpecs, pv::kParamHelp))
        FAIL_CHECK("pv/param_help.h: " << problem);
}
