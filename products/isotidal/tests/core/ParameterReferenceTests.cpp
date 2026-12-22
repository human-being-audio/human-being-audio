// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "so/param_help.h"
#include "so/params.h"

#include <hba/core/test/parameter_reference.h>

#include <string>

namespace {

std::string sectionOf(const so::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(so::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(so::kModCount * so::kModParamStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(so::kModParamStride));
    switch (spec.section) {
    case so::Section::macro:
        return "Macros";
    case so::Section::osc:
        return "Source";
    case so::Section::filter:
        return "Filters";
    case so::Section::envelopes:
        return "Envelopes";
    case so::Section::space:
        return "Space";
    case so::Section::voicing:
        return "Voicing";
    case so::Section::motion:
        return "Motion";
    case so::Section::vowel:
        return "Vowel";
    case so::Section::flow:
        return "Flow";
    case so::Section::setup:
        return "Setup";
    }
    return "Source";
}

const hba::core::test::ParameterTable<so::ParamSpec> kTable{
    .slug = "isotidal",
    .reference = SO_PARAMETER_REFERENCE,
    .specs = so::kParams,
    .help = so::kParamHelp,
    .format = so::formatValue,
    .parse = so::parseValue,
    .toNormalised = so::toNormalized,
    .fromNormalised = so::fromNormalized,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
