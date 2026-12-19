// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "sn/param_help.h"
#include "sn/params.h"

#include <hba/core/test/parameter_reference.h>

#include <string>

namespace {

std::string sectionOf(const sn::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(sn::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(sn::kModCount * sn::kModParamStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(sn::kModParamStride));
    switch (spec.section) {
    case sn::Section::macro:
        return "Macros";
    case sn::Section::osc:
        return "Oscillators";
    case sn::Section::filter:
        return "Filters";
    case sn::Section::envelopes:
        return "Envelopes";
    case sn::Section::space:
        return "Space";
    case sn::Section::voicing:
        return "Voicing";
    case sn::Section::motion:
        return "Motion";
    case sn::Section::vowel:
        return "Vowel";
    case sn::Section::arp:
        return "Arpeggiator";
    case sn::Section::setup:
        return "Setup";
    }
    return "Oscillators";
}

const hba::core::test::ParameterTable<sn::ParamSpec> kTable{
    .slug = "strand",
    .reference = SN_PARAMETER_REFERENCE,
    .specs = sn::kParams,
    .help = sn::kParamHelp,
    .format = sn::formatValue,
    .parse = sn::parseValue,
    .toNormalised = sn::toNormalized,
    .fromNormalised = sn::fromNormalized,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
