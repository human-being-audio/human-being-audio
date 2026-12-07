#include "lg/param_help.h"
#include "lg/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>

namespace {

// The page each parameter is on (ui/src/deck.cpp, deck_harmony.cpp, stage.cpp): the table's group, with the
// performance, the feel and the song's settings on Perform (Land on the strip above it) and voice leading on Harmony.
std::string sectionOf(const lg::ParamSpec& spec, std::size_t index) {
    if (static_cast<lg::ParamId>(index) == lg::ParamId::voiceLead)
        return "Harmony";
    if (spec.group == "Performance" || spec.group == "Feel" || spec.group == "Song")
        return "Perform";
    return std::string(spec.group);
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const auto table = lg::paramTable();
    const std::string json = hba::core::parameterReferenceJson(
        "ligature", table,
        [&table](const lg::ParamSpec& spec, float value) {
            return lg::formatValue(static_cast<lg::ParamId>(&spec - table.data()), value);
        },
        sectionOf, [](const lg::ParamSpec& spec) { return hba::core::describe(lg::kParamHelp, spec.key); });
    const std::string problem = hba::core::checkParameterReference(LG_PARAMETER_REFERENCE, "ligature", json);
    INFO(problem);
    CHECK(problem.empty());
}

TEST_CASE("Every parameter's sentence describes a parameter in the table, once", "[reference]") {
    for (const auto& problem : hba::core::helpProblems(lg::paramTable(), lg::kParamHelp))
        FAIL_CHECK("lg/param_help.h: " << problem);
}
