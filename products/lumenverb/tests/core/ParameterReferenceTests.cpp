#include "ap/param_help.h"
#include "ap/params.h"

#include <hba/core/test/parameter_reference.h>

#include <cstddef>
#include <string>

namespace {

std::string sectionOf(const ap::ParamSpec& spec, std::size_t) {
    using ap::ParamId;
    using ap::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::envelope:
        return "Envelope";
    case Section::space:
        return "Space";
    case Section::shimmer:
        return "Shimmer";
    case Section::tone:
        return "Tone";
    case Section::output:
    case Section::setup:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < ap::kModCount; ++mod)
            for (int field = 0; field < ap::kModFieldCount; ++field)
                if (spec.id == ap::modParam(mod, static_cast<ap::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

const hba::core::test::ParameterTable<ap::ParamSpec> kTable{
    .slug = "lumenverb",
    .reference = AP_PARAMETER_REFERENCE,
    .specs = ap::kParams,
    .help = ap::kParamHelp,
    .format = ap::formatValue,
    .parse = ap::parseValueText,
    .toNormalised = ap::toNormalised,
    .fromNormalised = ap::fromNormalised,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
