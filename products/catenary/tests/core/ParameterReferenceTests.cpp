// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ct/param_help.h"
#include "ct/params.h"

#include <hba/core/test/parameter_reference.h>

#include <string>

namespace {

std::string sectionOf(const ct::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(ct::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(ct::kModCount * ct::kModParamStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(ct::kModParamStride));
    switch (spec.section) {
    case ct::Section::macro:
        return "Macros";
    case ct::Section::exciter:
        return "Exciter";
    case ct::Section::resonator:
        return "Waveguide";
    case ct::Section::body:
        return "Modal Body";
    case ct::Section::formant:
        return "Formant & Filter";
    case ct::Section::envelopes:
        return "Envelopes";
    case ct::Section::space:
        return "Chamber & Output";
    case ct::Section::voicing:
        return "Voicing";
    case ct::Section::motion:
        return "Motion";
    case ct::Section::gestures:
        return "Morph & Gestures";
    case ct::Section::setup:
        return "Setup";
    }
    return "Exciter";
}

const hba::core::test::ParameterTable<ct::ParamSpec> kTable{
    .slug = "catenary",
    .reference = CT_PARAMETER_REFERENCE,
    .specs = ct::kParams,
    .help = ct::kParamHelp,
    .format = ct::formatValue,
    .parse = ct::parseValue,
    .toNormalised = ct::toNormalized,
    .fromNormalised = ct::fromNormalized,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
