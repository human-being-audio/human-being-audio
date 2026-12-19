// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "kd/param_help.h"
#include "kd/params.h"

#include <hba/core/test/parameter_reference.h>

#include <string>

namespace {

std::string sectionOf(const kd::ParamSpec& spec, std::size_t index) {
    const auto id = static_cast<kd::ParamId>(index);
    if (const int pad = kd::padOf(id); pad >= 0)
        return std::string(kd::kPadNames[static_cast<std::size_t>(pad)]);
    const auto first = static_cast<std::size_t>(kd::modParam(0, kd::ModField{}));
    const auto stride = static_cast<std::size_t>(kd::modParam(1, kd::ModField{})) - first;
    if (index >= first && index < first + static_cast<std::size_t>(kd::kModCount) * stride)
        return "Mod " + std::to_string(1 + (index - first) / stride);
    switch (spec.section) {
    case kd::Section::macro:
        return "Macros";
    case kd::Section::kit:
    case kd::Section::sample:
    case kd::Section::envelope:
    case kd::Section::playback:
    case kd::Section::engine:
        return "Kit";
    case kd::Section::pattern:
        return "Pattern";
    case kd::Section::output:
        return "Output";
    case kd::Section::motion:
        return "Motion";
    }
    return "Kit";
}

const hba::core::test::ParameterTable<kd::ParamSpec> kTable{
    .slug = "kindred",
    .reference = KD_PARAMETER_REFERENCE,
    .specs = kd::kParams,
    .help = kd::kParamHelp,
    .format = kd::formatValue,
    .parse = kd::parseValueText,
    .toNormalised = kd::toNormalised,
    .fromNormalised = kd::fromNormalised,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
