// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "vr/param_help.h"
#include "vr/params.h"

#include <hba/core/test/parameter_reference.h>

#include <string>

namespace {

std::string sectionOf(const vr::ParamSpec& s, std::size_t index) {
    const auto first = static_cast<std::size_t>(vr::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(vr::kModCount * vr::kModParamStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(vr::kModParamStride));
    switch (s.section) {
    case vr::Section::macro:
        return "Macros";
    case vr::Section::osc:
        return "Complex Oscillator";
    case vr::Section::fold:
        return "Wavefolder";
    case vr::Section::lpg:
        return "Vactrol LPG";
    case vr::Section::acid:
        return "Acid Filter";
    case vr::Section::envelopes:
        return "Envelopes";
    case vr::Section::seq:
        return "Sequencer & Arp";
    case vr::Section::space:
        return "Space & Output";
    case vr::Section::voicing:
        return "Voicing";
    case vr::Section::motion:
        return "Motion";
    case vr::Section::setup:
        return "Setup";
    }
    return "Complex Oscillator";
}

const hba::core::test::ParameterTable<vr::ParamSpec> kTable{
    .slug = "varactor",
    .reference = VR_PARAMETER_REFERENCE,
    .specs = vr::kParams,
    .help = vr::kParamHelp,
    .format = vr::formatValue,
    .parse = vr::parseValue,
    .toNormalised = vr::toNormalized,
    .fromNormalised = vr::fromNormalized,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
