// SPDX-License-Identifier: AGPL-3.0-or-later
#include "rm/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>

namespace {

std::string sectionOf(const rm::ParamSpec& spec, std::size_t) {
    using rm::ParamId;
    using rm::Section;
    switch (spec.section) {
    case Section::macros:
        return "Macros";
    case Section::tape:
        return "Tape";
    case Section::heads:
        return "Heads";
    case Section::dub:
        return "Dub Loop";
    case Section::tone:
        return "Tone";
    case Section::output:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < rm::kModCount; ++mod)
            for (int field = 0; field < rm::kModFieldCount; ++field)
                if (spec.id == rm::modParam(mod, static_cast<rm::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "remanence", rm::kParams, [](const rm::ParamSpec& spec, float value) { return rm::formatValue(spec, value); },
        sectionOf);
    const std::string problem = hba::core::checkParameterReference(RM_PARAMETER_REFERENCE, "remanence", json);
    INFO(problem);
    CHECK(problem.empty());
}
