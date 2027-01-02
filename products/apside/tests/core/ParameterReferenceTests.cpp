// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "aps/param_help.h"
#include "aps/params.h"

#include <hba/core/test/parameter_reference.h>

#include <string>

namespace {

std::string sectionOf(const aps::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(aps::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(aps::kModCount * aps::kModParamStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(aps::kModParamStride));
    switch (spec.section) {
    case aps::Section::macro:
        return "Macros";
    case aps::Section::orbit:
        return "Orbit";
    case aps::Section::bridge:
        return "Bridge";
    case aps::Section::tone:
        return "Tone";
    case aps::Section::envelopes:
        return "Envelopes";
    case aps::Section::space:
        return "Space";
    case aps::Section::voicing:
        return "Voicing";
    case aps::Section::motion:
        return "Motion";
    case aps::Section::setup:
        return "Setup";
    }
    return "Orbit";
}

const hba::core::test::ParameterTable<aps::ParamSpec> kTable{
    .slug = "apside",
    .reference = APS_PARAMETER_REFERENCE,
    .specs = aps::kParams,
    .help = aps::kParamHelp,
    .format = aps::formatValue,
    .parse = aps::parseValue,
    .toNormalised = aps::toNormalized,
    .fromNormalised = aps::fromNormalized,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
