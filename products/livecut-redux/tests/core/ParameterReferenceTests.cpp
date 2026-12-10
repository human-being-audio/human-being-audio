#include "lc/param_help.h"
#include "lc/params.h"

#include <hba/core/test/parameter_reference.h>

#include <hba/core/param_math.h>

#include <cstddef>
#include <string>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp, ui/src/effects.cpp): the six
// stations (Cut, Slice, Impact, Glitch, Resonance, Output) plus Macros and Mod 1 / Mod 2.
std::string sectionOf(const lc::ParamSpec& spec, std::size_t) {
    using lc::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::phrase:
    case Section::cutProc11:
    case Section::warpCut:
    case Section::sqPusher:
    case Section::bounce:
    case Section::rush:
    case Section::loops:
    case Section::grain:
    case Section::tape:
        return "Cut";
    case Section::slice:
        return "Slice";
    case Section::glitch:
        return "Glitch";
    case Section::impact:
        return "Impact";
    case Section::resonance:
        return "Resonance";
    case Section::output:
        return "Output";
    case Section::motion:
        for (int mod = 0; mod < lc::kModCount; ++mod)
            for (int field = 0; field <= static_cast<int>(lc::ModField::speed); ++field)
                if (spec.id == lc::modParam(mod, static_cast<lc::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

const hba::core::test::ParameterTable<lc::ParamSpec> kTable{
    .slug = "livecut-redux",
    .reference = LC_PARAMETER_REFERENCE,
    .specs = lc::kParamSpecs,
    .help = lc::kParamHelp,
    .format = lc::formatValue,
    .parse = lc::parseValueText,
    .toNormalised = [](const lc::ParamSpec& s, float v) -> float {
        return hba::core::toNormalisedLogSkew(lc::clampValue(s, v), s.min, s.max, s.def, s.skew,
                                              s.kind == lc::ParamKind::continuous);
    },
    .fromNormalised = [](const lc::ParamSpec& s, float n) -> float {
        return hba::core::fromNormalisedLogSkew(n, s.min, s.max, s.def, s.skew, s.kind == lc::ParamKind::continuous);
    },
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
