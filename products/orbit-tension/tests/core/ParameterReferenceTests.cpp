#include "co/param_help.h"
#include "co/params.h"

#include <hba/core/test/parameter_reference.h>

#include <cstddef>
#include <string>

namespace {

std::string sectionOf(const co::ParamSpec& spec, std::size_t) {
    using co::ParamId;
    using co::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::field:
        return "Morph Field";
    case Section::nodeA:
        return "Node A";
    case Section::nodeB:
        return "Node B";
    case Section::nodeC:
        return "Node C";
    case Section::nodeD:
        return "Node D";
    case Section::tone:
        return "Tone & Space";
    case Section::output:
    case Section::setup:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < co::kModCount; ++mod)
            for (int field = 0; field < co::kModFieldCount; ++field)
                if (spec.id == co::modParam(mod, static_cast<co::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

const hba::core::test::ParameterTable<co::ParamSpec> kTable{
    .slug = "orbit-tension",
    .reference = CO_PARAMETER_REFERENCE,
    .specs = co::kParams,
    .help = co::kParamHelp,
    .format = co::formatValue,
    .parse = co::parseValueText,
    .toNormalised = co::toNormalised,
    .fromNormalised = co::fromNormalised,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
