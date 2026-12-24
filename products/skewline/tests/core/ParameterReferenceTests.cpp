// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "sk/param_help.h"
#include "sk/params.h"

#include <hba/core/test/parameter_reference.h>

#include <cstddef>
#include <string>

namespace {
std::string sectionOf(const sk::ParamSpec& spec, std::size_t) {
    using sk::ParamId;
    using sk::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::field:
        return "Field";
    case Section::phase:
        return "Phase";
    case Section::warp:
        return "Warp";
    case Section::space:
        return "Space";
    case Section::output:
    case Section::setup:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < sk::kModCount; ++mod)
            for (int field = 0; field < sk::kModFieldCount; ++field)
                if (spec.id == sk::modParam(mod, static_cast<sk::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

const hba::core::test::ParameterTable<sk::ParamSpec> kTable{
    .slug = "skewline",
    .reference = SK_PARAMETER_REFERENCE,
    .specs = sk::kParams,
    .help = sk::kParamHelp,
    .format = sk::formatValue,
    .parse = sk::parseValueText,
    .toNormalised = sk::toNormalised,
    .fromNormalised = sk::fromNormalised,
    .section = sectionOf,
};
} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
