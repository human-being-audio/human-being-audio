// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/param_help.h"
#include "tl/params.h"

#include <hba/core/test/parameter_reference.h>

#include <cstddef>
#include <string>

namespace {
std::string sectionOf(const tl::ParamSpec& spec, std::size_t) {
    using tl::ParamId;
    using tl::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::time:
        return "Time";
    case Section::traces:
        return "Traces";
    case Section::splice:
        return "Splice";
    case Section::bands:
        return "Bands";
    case Section::gate:
        return "Gate";
    case Section::tone:
        return "Tone";
    case Section::output:
    case Section::setup:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < tl::kModCount; ++mod)
            for (int field = 0; field < tl::kModFieldCount; ++field)
                if (spec.id == tl::modParam(mod, static_cast<tl::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

const hba::core::test::ParameterTable<tl::ParamSpec> kTable{
    .slug = "timeslip",
    .reference = TL_PARAMETER_REFERENCE,
    .specs = tl::kParams,
    .help = tl::kParamHelp,
    .format = tl::formatValue,
    .parse = tl::parseValueText,
    .toNormalised = tl::toNormalised,
    .fromNormalised = tl::fromNormalised,
    .section = sectionOf,
};
} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
