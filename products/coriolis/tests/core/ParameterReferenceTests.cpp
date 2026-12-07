#include "co/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>

namespace {

std::string sectionOf(const co::ParamSpec& spec, std::size_t) {
    using co::ParamId;
    using co::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::field:
        return "Morph Field";
    case Section::nodeA:
        return "Node A";
    case Section::nodeB:
        return "Node B";
    case Section::nodeC:
        return "Node C";
    case Section::nodeD:
        return "Node D";
    case Section::tone:
        return "Tone & Space";
    case Section::output:
    case Section::setup:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < co::kModCount; ++mod)
            for (int field = 0; field < co::kModFieldCount; ++field)
                if (spec.id == co::modParam(mod, static_cast<co::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "coriolis", co::kParams, [](const co::ParamSpec& spec, float value) { return co::formatValue(spec, value); },
        sectionOf);
    const std::string problem = hba::core::checkParameterReference(CO_PARAMETER_REFERENCE, "coriolis", json);
    INFO(problem);
    CHECK(problem.empty());
}
