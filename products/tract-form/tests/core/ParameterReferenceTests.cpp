// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tf/param_help.h"
#include "tf/params.h"

#include <hba/core/test/parameter_reference.h>

#include <string>

namespace {

std::string sectionOf(const tf::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(tf::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(tf::kModCount * tf::kModParamStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(tf::kModParamStride));
    switch (spec.section) {
    case tf::Section::macro:
        return "Macros";
    case tf::Section::osc:
        return "Voice";
    case tf::Section::filter:
        return "Filters";
    case tf::Section::envelopes:
        return "Envelopes";
    case tf::Section::space:
        return "Space";
    case tf::Section::voicing:
        return "Voicing";
    case tf::Section::motion:
        return "Motion";
    case tf::Section::operators:
        return "Operators";
    case tf::Section::sequence:
        return "Fseq";
    case tf::Section::pattern:
        return "Pattern";
    case tf::Section::setup:
        return "Setup";
    }
    return "Voice";
}

const hba::core::test::ParameterTable<tf::ParamSpec> kTable{
    .slug = "tract-form",
    .reference = TF_PARAMETER_REFERENCE,
    .specs = tf::kParams,
    .help = tf::kParamHelp,
    .format = tf::formatValue,
    .parse = tf::parseValue,
    .toNormalised = tf::toNormalized,
    .fromNormalised = tf::fromNormalized,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
