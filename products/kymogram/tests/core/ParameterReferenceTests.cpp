// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "vn/param_help.h"
#include "vn/params.h"

#include <hba/core/test/parameter_reference.h>

#include <string>

namespace {

std::string sectionOf(const vn::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(vn::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(vn::kModCount * vn::kModParamStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(vn::kModParamStride));
    switch (spec.section) {
    case vn::Section::macro:
        return "Macros";
    case vn::Section::source:
        return "Source";
    case vn::Section::engine:
        return "Engine";
    case vn::Section::time:
        return "Time";
    case vn::Section::dac:
        return "Converter";
    case vn::Section::filter:
        return "Z-Plane Filter";
    case vn::Section::envelopes:
        return "Envelopes";
    case vn::Section::space:
        return "Space";
    case vn::Section::voicing:
        return "Voicing";
    case vn::Section::motion:
        return "Motion";
    case vn::Section::setup:
        return "Setup";
    }
    return "Source";
}

const hba::core::test::ParameterTable<vn::ParamSpec> kTable{
    .slug = "kymogram",
    .reference = VN_PARAMETER_REFERENCE,
    .specs = vn::kParams,
    .help = vn::kParamHelp,
    .format = vn::formatValue,
    .parse = vn::parseValue,
    .toNormalised = vn::toNormalized,
    .fromNormalised = vn::fromNormalized,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
