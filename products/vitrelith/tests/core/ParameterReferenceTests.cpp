// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "vt/param_help.h"
#include "vt/params.h"

#include <hba/core/test/parameter_reference.h>

#include <string>

namespace {

std::string sectionOf(const vt::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(vt::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(vt::kModCount * vt::kModParamStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(vt::kModParamStride));
    switch (spec.section) {
    case vt::Section::macro:
        return "Macros";
    case vt::Section::exciter:
        return "Exciter";
    case vt::Section::resonator:
        return "Waveguide";
    case vt::Section::body:
        return "Modal Body";
    case vt::Section::formant:
        return "Formant & Filter";
    case vt::Section::envelopes:
        return "Envelopes";
    case vt::Section::space:
        return "Chamber & Output";
    case vt::Section::voicing:
        return "Voicing";
    case vt::Section::motion:
        return "Motion";
    case vt::Section::gestures:
        return "Morph & Gestures";
    case vt::Section::setup:
        return "Setup";
    }
    return "Exciter";
}

const hba::core::test::ParameterTable<vt::ParamSpec> kTable{
    .slug = "vitrelith",
    .reference = VT_PARAMETER_REFERENCE,
    .specs = vt::kParams,
    .help = vt::kParamHelp,
    .format = vt::formatValue,
    .parse = vt::parseValue,
    .toNormalised = vt::toNormalized,
    .fromNormalised = vt::fromNormalized,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
