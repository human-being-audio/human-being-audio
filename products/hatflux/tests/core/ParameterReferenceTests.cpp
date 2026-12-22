// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ss/param_help.h"
#include "ss/params.h"

#include <hba/core/test/parameter_reference.h>

#include <string>

namespace {

std::string sectionOf(const ss::ParamSpec& s, std::size_t index) {
    const auto first = static_cast<std::size_t>(ss::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(ss::kModCount * ss::kModParamStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(ss::kModParamStride));
    switch (s.section) {
    case ss::Section::macro:
        return "Macros";
    case ss::Section::matrix:
        return "Metallic Matrix";
    case ss::Section::cymbal:
        return "Bronze Plate & Clutch";
    case ss::Section::shaker:
        return "Granular Shaker";
    case ss::Section::tone:
        return "Stick, Air & Filter";
    case ss::Section::envelopes:
        return "Envelopes & Choke";
    case ss::Section::groove:
        return "Micro-Groove Sequencer";
    case ss::Section::space:
        return "Drive, Room & Output";
    case ss::Section::voicing:
        return "Voicing & Kit Map";
    case ss::Section::motion:
        return "Motion";
    case ss::Section::setup:
        return "Setup";
    }
    return "Metallic Matrix";
}

const hba::core::test::ParameterTable<ss::ParamSpec> kTable{
    .slug = "hatflux",
    .reference = SS_PARAMETER_REFERENCE,
    .specs = ss::kParams,
    .help = ss::kParamHelp,
    .format = ss::formatValue,
    .parse = ss::parseValue,
    .toNormalised = ss::toNormalized,
    .fromNormalised = ss::fromNormalized,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
