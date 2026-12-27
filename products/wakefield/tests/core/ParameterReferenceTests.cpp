// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "wk/param_help.h"
#include "wk/params.h"

#include <hba/core/test/parameter_reference.h>

#include <cstddef>
#include <string>

namespace {
std::string sectionOf(const wk::ParamSpec& spec, std::size_t) {
    using wk::ParamId;
    using wk::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::surface:
        return "Surface";
    case Section::kinetic:
        return "Kinetic";
    case Section::clamp:
        return "Clamp";
    case Section::pickups:
        return "Pickups";
    case Section::output:
    case Section::setup:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < wk::kModCount; ++mod)
            for (int field = 0; field < wk::kModFieldCount; ++field)
                if (spec.id == wk::modParam(mod, static_cast<wk::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

const hba::core::test::ParameterTable<wk::ParamSpec> kTable{
    .slug = "wakefield",
    .reference = WK_PARAMETER_REFERENCE,
    .specs = wk::kParams,
    .help = wk::kParamHelp,
    .format = wk::formatValue,
    .parse = wk::parseValueText,
    .toNormalised = wk::toNormalised,
    .fromNormalised = wk::fromNormalised,
    .section = sectionOf,
};
} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
