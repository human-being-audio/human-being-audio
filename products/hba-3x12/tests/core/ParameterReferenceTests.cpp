// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "hx/param_help.h"
#include "hx/params.h"

#include <hba/core/test/parameter_reference.h>

#include <string>

namespace {

std::string sectionOf(const hx::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(hx::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(hx::kModCount * hx::kModParamStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(hx::kModParamStride));
    switch (spec.section) {
    case hx::Section::macro:
        return "Macros";
    case hx::Section::osc:
        return "Oscillators";
    case hx::Section::filter:
        return "Filters";
    case hx::Section::envelopes:
        return "Envelopes";
    case hx::Section::space:
        return "Space";
    case hx::Section::voicing:
        return "Voicing";
    case hx::Section::motion:
        return "Motion";
    case hx::Section::vowel:
        return "Vowel";
    case hx::Section::arp:
        return "Arpeggiator";
    case hx::Section::setup:
        return "Setup";
    }
    return "Oscillators";
}

const hba::core::test::ParameterTable<hx::ParamSpec> kTable{
    .slug = "hba-3x12",
    .reference = HX_PARAMETER_REFERENCE,
    .specs = hx::kParams,
    .help = hx::kParamHelp,
    .format = hx::formatValue,
    .parse = hx::parseValue,
    .toNormalised = hx::toNormalized,
    .fromNormalised = hx::fromNormalized,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
