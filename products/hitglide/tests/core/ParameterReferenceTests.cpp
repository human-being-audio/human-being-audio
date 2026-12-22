// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "rc/param_help.h"
#include "rc/params.h"

#include <hba/core/test/parameter_reference.h>

#include <cstddef>
#include <string>

namespace {

std::string sectionOf(const rc::ParamSpec& spec, std::size_t) {
    using rc::ParamId;
    using rc::Section;
    switch (spec.section) {
    case Section::macros:
        return "Macros";
    case Section::trajectory:
        return "Trajectory";
    case Section::fusion:
        return "Fusion";
    case Section::capture:
        return "Capture";
    case Section::filter:
        return "Filter";
    case Section::space:
        return "Space";
    case Section::output:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < rc::kModCount; ++mod)
            for (int field = 0; field < rc::kModFieldCount; ++field)
                if (spec.id == rc::modParam(mod, static_cast<rc::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

const hba::core::test::ParameterTable<rc::ParamSpec> kTable{
    .slug = "hitglide",
    .reference = RC_PARAMETER_REFERENCE,
    .specs = rc::kParams,
    .help = rc::kParamHelp,
    .format = rc::formatValue,
    .parse = rc::parseValueText,
    .toNormalised = rc::toNormalised,
    .fromNormalised = rc::fromNormalised,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
