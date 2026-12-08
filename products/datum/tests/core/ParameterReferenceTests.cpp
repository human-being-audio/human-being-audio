#include "dt/modulators.h"
#include "dt/param_help.h"
#include "dt/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <cctype>
#include <string>
#include <string_view>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): the table's section, with the
// setup placed where the editor shows it (the voicing column on the Play page, Zero-X and Headroom on Core's
// pages, the reference bass on Compose) and each modulator on its own Motion page.
std::string sectionOf(const dt::ParamSpec& spec, std::size_t) {
    using dt::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::core:
        return "Core";
    case Section::impact:
        return "Impact";
    case Section::shape:
        return "Shape";
    case Section::master:
        return "Master";
    case Section::compose:
        return "Compose";
    case Section::modulators:
        for (std::size_t i = 0; i < dt::kModulatorNames.size(); ++i) {
            std::string prefix(dt::kModulatorNames[i]);
            std::erase(prefix, ' ');
            for (auto& c : prefix)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (spec.key.starts_with(prefix))
                return std::string(dt::kModulatorNames[i]);
        }
        return {};
    case Section::setup:
        if (spec.key == "keyTrack" || spec.key == "chokeMode" || spec.key == "quality")
            return "Play";
        if (spec.key == "zeroCross" || spec.key == "headroomMode")
            return "Core";
        if (spec.key == "refBassMode")
            return "Compose";
        return {};
    }
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "datum", dt::kParamSpecs, [](const dt::ParamSpec& spec, float value) { return dt::formatValue(spec, value); },
        sectionOf, [](const dt::ParamSpec& spec) { return hba::core::describe(dt::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(DT_PARAMETER_REFERENCE, "datum", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             dt::kParamSpecs, [](const dt::ParamSpec& s, float v) { return dt::toNormalised(s, v); },
             [](const dt::ParamSpec& s, float n) { return dt::fromNormalised(s, n); },
             [](const dt::ParamSpec& s, float v) { return dt::formatValue(s, v); },
             [](const dt::ParamSpec& s, const std::string& text) { return dt::parseValueText(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(dt::kParamSpecs, dt::kParamHelp))
        FAIL_CHECK("dt/param_help.h: " << problem);
}
