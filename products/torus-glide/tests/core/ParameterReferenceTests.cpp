#include "tg/param_help.h"
#include "tg/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): the table's section, with the
// envelope, the setup and the pad's world on the Play page (the pad is played on the stage), the filter and the
// drive on Shape, the level, limiter and MPE range on Output, and each Motion modulator on its own page.
std::string sectionOf(const tg::ParamSpec& spec, std::size_t) {
    using tg::ParamId;
    using tg::Section;
    if (spec.id == ParamId::outputDb || spec.id == ParamId::limiter || spec.id == ParamId::mpeRange)
        return "Output";
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::play:
    case Section::envelope:
    case Section::pad:
    case Section::setup:
        return "Play";
    case Section::spiral:
        return "Spiral";
    case Section::copedent:
        return "Chords";
    case Section::tone:
        return "Sound";
    case Section::filter:
    case Section::drive:
        return "Shape";
    case Section::sub:
        return "Sub";
    case Section::space:
        return "Space";
    case Section::motion:
        for (int mod = 0; mod < tg::kModCount; ++mod)
            for (int field = 0; field < tg::kModFieldCount; ++field)
                if (spec.id == tg::modParam(mod, static_cast<tg::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "torus-glide", tg::kParamSpecs,
        [](const tg::ParamSpec& spec, float value) { return tg::formatValue(spec, value); }, sectionOf,
        [](const tg::ParamSpec& spec) { return hba::core::describe(tg::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(TG_PARAMETER_REFERENCE, "torus-glide", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("A host's float round trip leaves every parameter's text as it was", "[reference]") {
    for (const auto& problem : hba::core::roundTripTextProblems(
             tg::kParamSpecs, [](const tg::ParamSpec& s, float v) { return tg::toNormalised(s, v); },
             [](const tg::ParamSpec& s, float n) { return tg::fromNormalised(s, n); },
             [](const tg::ParamSpec& s, float v) { return tg::formatValue(s, v); },
             [](const tg::ParamSpec& s, const std::string& text) { return tg::parseValueText(s, text); }))
        FAIL_CHECK(problem);
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(tg::kParamSpecs, tg::kParamHelp))
        FAIL_CHECK("tg/param_help.h: " << problem);
}
