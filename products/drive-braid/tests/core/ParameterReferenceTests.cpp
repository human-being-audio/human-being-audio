#include "xd/param_help.h"
#include "xd/params.h"

#include <hba/core/test/parameter_reference.h>

#include <cstddef>
#include <string>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): the table's section, with the
// setup in the voicing column on Output, Motion's amount on the Matrix page and each Motion modulator on its own
// page.
std::string sectionOf(const xd::ParamSpec& spec, std::size_t) {
    using xd::ParamId;
    using xd::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::links:
        return "Links";
    case Section::bands:
        return "Bands";
    case Section::curve:
        return "Curve";
    case Section::follow:
        return "Follow";
    case Section::output:
    case Section::setup:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < xd::kModCount; ++mod)
            for (int field = 0; field < xd::kModFieldCount; ++field)
                if (spec.id == xd::modParam(mod, static_cast<xd::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

const hba::core::test::ParameterTable<xd::ParamSpec> kTable{
    .slug = "drive-braid",
    .reference = XD_PARAMETER_REFERENCE,
    .specs = xd::kParams,
    .help = xd::kParamHelp,
    .format = xd::formatValue,
    .parse = xd::parseValueText,
    .toNormalised = xd::toNormalised,
    .fromNormalised = xd::fromNormalised,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
