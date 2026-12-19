// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ts/param_help.h"
#include "ts/params.h"

#include <hba/core/test/parameter_reference.h>

#include <string>

namespace {

std::string sectionOf(const ts::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(ts::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(ts::kModCount * ts::kModParamStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(ts::kModParamStride));
    switch (spec.section) {
    case ts::Section::macro:
        return "Macros";
    case ts::Section::terrain:
        return "Terrain";
    case ts::Section::grain:
        return "Grain";
    case ts::Section::filter:
        return "Filter";
    case ts::Section::envelopes:
        return "Envelopes";
    case ts::Section::halo:
        return "Halo";
    case ts::Section::voicing:
        return "Voicing";
    case ts::Section::motion:
        return "Motion";
    case ts::Section::setup:
        return "Setup";
    }
    return "Terrain";
}

const hba::core::test::ParameterTable<ts::ParamSpec> kTable{
    .slug = "tessera",
    .reference = TS_PARAMETER_REFERENCE,
    .specs = ts::kParams,
    .help = ts::kParamHelp,
    .format = ts::formatValue,
    .parse = ts::parseValue,
    .toNormalised = ts::toNormalized,
    .fromNormalised = ts::fromNormalized,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
