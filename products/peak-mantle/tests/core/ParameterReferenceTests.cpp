// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cr/param_help.h"
#include "cr/params.h"

#include <hba/core/test/parameter_reference.h>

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

const hba::core::test::ParameterTable<cr::ParamSpec> kTable{
    .slug = "peak-mantle",
    .reference = CR_PARAMETER_REFERENCE,
    .specs = cr::kParams,
    .help = cr::kParamHelp,
    .format = cr::formatValue,
    .parse = cr::parseValueText,
    .toNormalised = cr::toNormalised,
    .fromNormalised = cr::fromNormalised,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
