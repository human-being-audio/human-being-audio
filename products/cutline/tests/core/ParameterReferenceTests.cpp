#include "cl/param_help.h"
#include "cl/params.h"

#include <hba/core/test/parameter_reference.h>

#include <string>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): the table's group, with the fill
// on the Fill page, the pad's CC rate on Output, each Motion modulator on its own page, the voices on the Kit page
// and the bus on its Bus tab.
std::string sectionOf(const cl::ParamSpec& spec, std::size_t) {
    using cl::ParamGroup;
    switch (spec.group) {
    case ParamGroup::macros:
        return "Macros";
    case ParamGroup::groove:
        if (spec.key == "fillEvery" || spec.key == "fillNow")
            return "Fill";
        return "Groove";
    case ParamGroup::slicer:
        return "Slicer";
    case ParamGroup::pad:
        if (spec.key == "ccThinMs")
            return "Output";
        return "Play";
    case ParamGroup::sound:
        return "Output";
    case ParamGroup::motion1:
        return "Motion 1";
    case ParamGroup::motion2:
        return "Motion 2";
    case ParamGroup::voice1:
    case ParamGroup::voice2:
    case ParamGroup::voice3:
    case ParamGroup::voice4:
    case ParamGroup::voice5:
    case ParamGroup::voice6:
    case ParamGroup::voice7:
    case ParamGroup::voice8:
        return "Kit";
    case ParamGroup::bus:
        return "Bus";
    }
    return {};
}

const hba::core::test::ParameterTable<cl::ParamSpec> kTable{
    .slug = "cutline",
    .reference = CL_PARAMETER_REFERENCE,
    .specs = cl::kParams,
    .help = cl::kParamHelp,
    .format = cl::formatValue,
    .parse = cl::parseValue,
    .toNormalised = cl::toNormalised,
    .fromNormalised = cl::fromNormalised,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
