#include "cn/param_help.h"
#include "cn/params.h"

#include <hba/core/test/parameter_reference.h>

#include <array>
#include <initializer_list>
#include <string>
#include <string_view>

namespace {

struct Section {
    std::string_view name;
    std::initializer_list<std::string_view> keys;
};

// The page each parameter is on (ui/src/deck.cpp).
const std::array<Section, 7> kSections{{
    {"Macros", {"macro1", "macro2", "macro3", "macro4", "macro5", "macro6", "macro7", "macro8"}},
    {"Glide", {"morph", "glide", "reach", "focus", "shift", "stretch", "formant", "detune", "hold"}},
    {"Target", {"target", "root", "notes", "octave", "odd", "follow", "texture", "customNotes"}},
    {"Stack", {"stack", "voicing", "stackRegister", "spread", "bloom", "strum", "drift", "shade"}},
    {"Echo", {"echo", "echoTime", "echoFeedback", "resolve", "climb", "echoTilt", "pingPong", "duck"}},
    {"Output", {"guard", "guardHz", "tilt", "width", "mix", "outputGain", "limit", "ceiling", "audition"}},
    {"Matrix", {"motion"}},
}};

std::string sectionOf(const cn::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(cn::ParamId::mod1On);
    if (index >= first && index < first + static_cast<std::size_t>(cn::kModCount * cn::kModStride))
        return "Mod " + std::to_string(1 + (index - first) / static_cast<std::size_t>(cn::kModStride));
    for (const auto& section : kSections)
        for (const auto key : section.keys)
            if (key == spec.key)
                return std::string(section.name);
    return {};
}

const hba::core::test::ParameterTable<cn::ParamSpec> kTable{
    .slug = "continuum",
    .reference = CN_PARAMETER_REFERENCE,
    .specs = cn::kParams,
    .help = cn::kParamHelp,
    .format = cn::formatValue,
    .parse = cn::parseValueText,
    .toNormalised = cn::toNormalised,
    .fromNormalised = cn::fromNormalised,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
