#include "pf/param_help.h"
#include "pf/params.h"

#include <hba/core/test/parameter_reference.h>

#include <cstddef>
#include <string>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): the table's section, with the cube
// on Morph where it is chosen, the FM on Drive, the setup in the voicing column on Output, Motion's amount on the
// Matrix page and each Motion modulator on its own page.
std::string sectionOf(const pf::ParamSpec& spec, std::size_t) {
    using pf::ParamId;
    using pf::Section;
    if (spec.id == ParamId::cube)
        return "Morph";
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::morph:
        return "Morph";
    case Section::filter:
        return "Filter";
    case Section::drive:
    case Section::fm:
        return "Drive";
    case Section::sub:
        return "Sub";
    case Section::follow:
        return "Follow";
    case Section::output:
    case Section::setup:
        return "Output";
    case Section::motion:
        if (spec.id == ParamId::motion)
            return "Matrix";
        for (int mod = 0; mod < pf::kModCount; ++mod)
            for (int field = 0; field < pf::kModFieldCount; ++field)
                if (spec.id == pf::modParam(mod, static_cast<pf::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

const hba::core::test::ParameterTable<pf::ParamSpec> kTable{
    .slug = "pole-field",
    .reference = PF_PARAMETER_REFERENCE,
    .specs = pf::kParams,
    .help = pf::kParamHelp,
    .format = pf::formatValue,
    .parse = pf::parseValueText,
    .toNormalised = pf::toNormalised,
    .fromNormalised = pf::fromNormalised,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
