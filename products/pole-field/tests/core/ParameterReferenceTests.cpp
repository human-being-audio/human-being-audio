#include "pf/params.h"

#include <hba/core/param_reference.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): the table's section, with the cube
// on Morph where it is chosen, the FM on Drive, the setup in the voicing column on Output, Motion's amount on the
// Matrix page and each Motion modulator on its own page.
std::string sectionOf(const pf::ParamSpec& spec, std::size_t) {
    using pf::ParamId;
    using pf::Section;
    if (spec.id == ParamId::cube)
        return "Morph";
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::morph:
        return "Morph";
    case Section::filter:
        return "Filter";
    case Section::drive:
    case Section::fm:
        return "Drive";
    case Section::sub:
        return "Sub";
    case Section::follow:
        return "Follow";
    case Section::output:
    case Section::setup:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < pf::kModCount; ++mod)
            for (int field = 0; field < pf::kModFieldCount; ++field)
                if (spec.id == pf::modParam(mod, static_cast<pf::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

} // namespace

TEST_CASE("The parameter reference matches the table", "[reference]") {
    const std::string json = hba::core::parameterReferenceJson(
        "pole-field", pf::kParams, [](const pf::ParamSpec& spec, float value) { return pf::formatValue(spec, value); },
        sectionOf);
    const std::string problem = hba::core::checkParameterReference(PF_PARAMETER_REFERENCE, "pole-field", json);
    INFO(problem);
    CHECK(problem.empty());
}
