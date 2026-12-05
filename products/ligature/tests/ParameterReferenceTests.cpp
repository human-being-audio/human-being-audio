#include "lg/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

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
    // Ligature's toggles name no choices: the reference lists the two its formatter writes.
    static constexpr std::array<std::string_view, 2> kOffOn{"Off", "On"};
    const auto table = lg::paramTable();
    std::vector<lg::ParamSpec> specs(table.begin(), table.end());
    for (auto& spec : specs)
        if (spec.kind == lg::ParamKind::toggle)
            spec.choices = kOffOn;
    const std::string json = hba::core::parameterReferenceJson(
        "ligature", specs,
        [&specs](const lg::ParamSpec& spec, float value) {
            return lg::formatValue(static_cast<lg::ParamId>(&spec - specs.data()), value);
        },
        sectionOf);
    const std::string problem = hba::core::checkParameterReference(LG_PARAMETER_REFERENCE, "ligature", json);
    INFO(problem);
    CHECK(problem.empty());
}
