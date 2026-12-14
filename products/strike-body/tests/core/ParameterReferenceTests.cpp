#include "sb/param_help.h"
#include "sb/params.h"

#include <hba/core/test/parameter_reference.h>

#include <string>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): the table's group, with the click
// on the Wire page, the room on Output, the setup where the editor shows it (the voicing column and Solo on Play,
// each layer's Mute on its own page) and each modulator on its own Motion page. Bypass is the host's switch.
std::string sectionOf(const sb::ParamSpec& spec, std::size_t) {
    using sb::ParamGroup;
    using sb::ParamId;
    switch (spec.group) {
    case ParamGroup::macros:
        return "Macros";
    case ParamGroup::performance:
        return "Play";
    case ParamGroup::body:
        return "Body";
    case ParamGroup::shell:
        return "Shell";
    case ParamGroup::wire:
        return spec.id >= ParamId::attackWidth ? "Strike" : "Wire";
    case ParamGroup::click:
        return "Wire";
    case ParamGroup::punch:
        return spec.id == ParamId::roomAmt ? "Output" : "Punch";
    case ParamGroup::drive:
        return "Drive";
    case ParamGroup::output:
        return "Output";
    case ParamGroup::modulators:
        if (spec.id == ParamId::env1Time)
            return "Env 1";
        if (spec.id == ParamId::env2Time)
            return "Env 2";
        return "LFO";
    case ParamGroup::setup:
        switch (spec.id) {
        case ParamId::keyTrack:
        case ParamId::chokeMode:
        case ParamId::quality:
        case ParamId::ghostBelow:
        case ParamId::layerSolo:
            return "Play";
        case ParamId::bodyMute:
            return "Body";
        case ParamId::shellMute:
            return "Shell";
        case ParamId::wireMute:
            return "Wire";
        case ParamId::bypass:
            return "Host";
        default:
            return {};
        }
    }
    return {};
}

const hba::core::test::ParameterTable<sb::ParamSpec> kTable{
    .slug = "strike-body",
    .reference = SB_PARAMETER_REFERENCE,
    .specs = sb::kParams,
    .help = sb::kParamHelp,
    .format = sb::formatValue,
    .parse = sb::parseValueText,
    .toNormalised = sb::toNormalised,
    .fromNormalised = sb::fromNormalised,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
