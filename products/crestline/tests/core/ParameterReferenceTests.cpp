// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cr/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>

namespace {

std::string sectionOf(const cr::ParamSpec& spec, std::size_t) {
    using cr::ParamId;
    using cr::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::chirp:
        return "Chirp";
    case Section::multiband:
        return "Multiband";
    case Section::clip:
        return "Clip";
    case Section::limit:
        return "Limit";
    case Section::output:
    case Section::setup:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < cr::kModCount; ++mod)
            for (int field = 0; field < cr::kModFieldCount; ++field)
                if (spec.id == cr::modParam(mod, static_cast<cr::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "crestline", cr::kParams, [](const cr::ParamSpec& spec, float value) { return cr::formatValue(spec, value); },
        sectionOf);
    const std::string problem = hba::core::checkParameterReference(CR_PARAMETER_REFERENCE, "crestline", json);
    INFO(problem);
    CHECK(problem.empty());
}
