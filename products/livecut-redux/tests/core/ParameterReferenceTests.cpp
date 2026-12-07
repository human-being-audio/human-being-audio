#include "lc/param_help.h"
#include "lc/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp, ui/src/effects.cpp): the table's
// section, with every procedure's settings on the Cut pages, the procedure and the gates where those pages show
// them, Fade on Shape, and each Motion modulator on its own page.
std::string sectionOf(const lc::ParamSpec& spec, std::size_t) {
    using lc::ParamId;
    using lc::Section;
    if (spec.id == ParamId::procedure || spec.id == ParamId::gate || spec.id == ParamId::fillGate)
        return "Cut";
    if (spec.id == ParamId::fade)
        return "Shape";
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::phrase:
        return "Phrase";
    case Section::cutProc11:
    case Section::warpCut:
    case Section::sqPusher:
    case Section::bounce:
    case Section::rush:
    case Section::loops:
        return "Cut";
    case Section::shape:
        return "Shape";
    case Section::glitch:
        return "Glitch";
    case Section::impact:
        return "Impact";
    case Section::texture:
        return "Texture";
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

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(lc::kParamSpecs, lc::kParamHelp))
        FAIL_CHECK("lc/param_help.h: " << problem);
}
