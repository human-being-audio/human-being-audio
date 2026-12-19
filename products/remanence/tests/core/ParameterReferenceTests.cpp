// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "rm/param_help.h"
#include "rm/params.h"

#include <hba/core/test/parameter_reference.h>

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
    case Section::space:
        return "Space";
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

const hba::core::test::ParameterTable<rm::ParamSpec> kTable{
    .slug = "remanence",
    .reference = RM_PARAMETER_REFERENCE,
    .specs = rm::kParams,
    .help = rm::kParamHelp,
    .format = rm::formatValue,
    .parse = rm::parseValueText,
    .toNormalised = rm::toNormalised,
    .fromNormalised = rm::fromNormalised,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
