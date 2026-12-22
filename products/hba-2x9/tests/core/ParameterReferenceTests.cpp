#include "vl/param_help.h"
#include "vl/params.h"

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

// The page each parameter is on (ui/src/deck.cpp; the routing is the bench's Route row, ui/src/bench.cpp), where a
// parameter shown on several pages goes to the one it belongs to: the voicing is the kit's section on the Output
// page, the filter envelope is Env F's, and the LFOs each have a page of their own.
const std::array<Section, 10> kSections{{
    {"Macros", {"macro1", "macro2", "macro3", "macro4", "macro5", "macro6", "macro7", "macro8"}},
    {"Source",
     {"osc1Mode", "osc1Wave", "hyperDensity", "hyperDetune", "hyperSpread", "wtMorph", "osc1Shape", "osc2Mode",
      "osc2Wave", "osc2Semi", "osc2Fine", "oscBalance", "syncAmount", "fmAmount", "ringMod", "subShape", "subLevel",
      "noiseLevel"}},
    {"Route", {"filterRouting"}},
    {"Filter 1", {"filt1Type", "cutoff1", "res1", "keyTrack", "ladderPreSat"}},
    {"Saturate", {"satType", "satPost", "drive", "filterBalance", "vintageAir"}},
    {"Filter 2", {"filt2Type", "cutoff2", "res2", "cutoffLink"}},
    {"Space", {"phaserMix", "phaserRate", "chorusMix", "delayMix", "delayTime", "reverbMix", "reverbDecay"}},
    {"Output",
     {"playMode", "glide", "bendRange", "octave", "refPitch", "quality", "outputGain", "monoSubHz", "touchPlay"}},
    {"Env A", {"ampAttack", "ampDecay", "ampSustain", "ampRelease"}},
    {"Env F", {"filtAttack", "filtDecay", "filtSustain", "filtRelease", "filtEnvAmt"}},
}};

std::string sectionOf(const vl::ParamSpec& spec, std::size_t index) {
    const auto first = static_cast<std::size_t>(vl::ParamId::lfo1Shape);
    if (index >= first && index < first + static_cast<std::size_t>(vl::kLfoLaneCount * vl::kLfoFieldCount))
        return "LFO " + std::to_string(1 + (index - first) / static_cast<std::size_t>(vl::kLfoFieldCount));
    for (const auto& section : kSections)
        for (const auto key : section.keys)
            if (key == spec.key)
                return std::string(section.name);
    return {};
}

const hba::core::test::ParameterTable<vl::ParamSpec> kTable{
    .slug = "hba-2x9",
    .reference = VL_PARAMETER_REFERENCE,
    .specs = vl::kParams,
    .help = vl::kParamHelp,
    .format = vl::formatValue,
    .parse = vl::parseValueText,
    .toNormalised = vl::toNormalised,
    .fromNormalised = vl::fromNormalised,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
