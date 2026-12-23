#include "st/param_help.h"
#include "st/params.h"

#include <hba/core/test/parameter_reference.h>

#include <cstddef>
#include <string>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): the table's section, with Motion's
// amount on the Matrix page and each Motion modulator on its own page.
std::string sectionOf(const st::ParamSpec& spec, std::size_t) {
    using st::ParamId;
    using st::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::knobs:
        return "Knobs";
    case Section::sound:
        return "Sound";
    case Section::setup:
        return "Track";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < st::kModCount; ++mod)
            for (int field = 0; field < st::kModFieldCount; ++field)
                if (spec.id == st::modParam(mod, static_cast<st::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

const hba::core::test::ParameterTable<st::ParamSpec> kTable{
    .slug = "stage",
    .reference = ST_PARAMETER_REFERENCE,
    .specs = st::kParams,
    .help = st::kParamHelp,
    .format = st::formatValue,
    .parse = st::parseValueText,
    .toNormalised = st::toNormalised,
    .fromNormalised = st::fromNormalised,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
