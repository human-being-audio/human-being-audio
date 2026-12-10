#include "dp/param_help.h"
#include "dp/params.h"

#include <hba/core/test/parameter_reference.h>

#include <cstddef>
#include <string>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): the table's section, with the
// setup in the voicing column on Output, Motion's amount on the Matrix page and each Motion modulator on its own
// page.
std::string sectionOf(const dp::ParamSpec& spec, std::size_t) {
    using dp::ParamId;
    using dp::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::filter1:
        return "Filter 1";
    case Section::filter2:
        return "Filter 2";
    case Section::circuit:
        return "Circuit";
    case Section::follow:
        return "Follow";
    case Section::output:
    case Section::setup:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < dp::kModCount; ++mod)
            for (int field = 0; field < dp::kModFieldCount; ++field)
                if (spec.id == dp::modParam(mod, static_cast<dp::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

const hba::core::test::ParameterTable<dp::ParamSpec> kTable{
    .slug = "diptych",
    .reference = DP_PARAMETER_REFERENCE,
    .specs = dp::kParams,
    .help = dp::kParamHelp,
    .format = dp::formatValue,
    .parse = dp::parseValueText,
    .toNormalised = dp::toNormalised,
    .fromNormalised = dp::fromNormalised,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
