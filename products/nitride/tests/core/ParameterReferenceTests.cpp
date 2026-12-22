// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "hl/param_help.h"
#include "hl/params.h"

#include <hba/core/test/parameter_reference.h>

#include <string>

namespace {

std::string sectionOf(const hl::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(hl::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(hl::kModCount * hl::kModParamStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(hl::kModParamStride));
    switch (spec.section) {
    case hl::Section::macro:
        return "Macros";
    case hl::Section::osc:
        return "Oscillators";
    case hl::Section::filter:
        return "Filters";
    case hl::Section::envelopes:
        return "Envelopes";
    case hl::Section::space:
        return "Space";
    case hl::Section::voicing:
        return "Voicing";
    case hl::Section::motion:
        return "Motion";
    case hl::Section::setup:
        return "Setup";
    }
    return "Oscillators";
}

const hba::core::test::ParameterTable<hl::ParamSpec> kTable{
    .slug = "nitride",
    .reference = HL_PARAMETER_REFERENCE,
    .specs = hl::kParams,
    .help = hl::kParamHelp,
    .format = hl::formatValue,
    .parse = hl::parseValue,
    .toNormalised = hl::toNormalized,
    .fromNormalised = hl::fromNormalized,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
