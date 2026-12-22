#include "dt/modulators.h"
#include "dt/param_help.h"
#include "dt/params.h"

#include <hba/core/test/parameter_reference.h>

#include <cctype>
#include <string>
#include <string_view>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): the table's section, with the
// setup placed where the editor shows it (the voicing column on the Play page, Zero-X and Headroom on Core's
// pages, the reference bass on Compose) and each modulator on its own Motion page.
std::string sectionOf(const dt::ParamSpec& spec, std::size_t) {
    using dt::Section;
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::core:
        return "Core";
    case Section::impact:
        return "Impact";
    case Section::shape:
        return "Shape";
    case Section::master:
        return "Master";
    case Section::compose:
        return "Compose";
    case Section::modulators:
        for (std::size_t i = 0; i < dt::kModulatorNames.size(); ++i) {
            std::string prefix(dt::kModulatorNames[i]);
            std::erase(prefix, ' ');
            for (auto& c : prefix)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (spec.key.starts_with(prefix))
                return std::string(dt::kModulatorNames[i]);
        }
        return {};
    case Section::setup:
        if (spec.key == "keyTrack" || spec.key == "chokeMode" || spec.key == "quality")
            return "Play";
        if (spec.key == "zeroCross" || spec.key == "headroomMode")
            return "Core";
        if (spec.key == "refBassMode")
            return "Compose";
        return {};
    }
    return {};
}

const hba::core::test::ParameterTable<dt::ParamSpec> kTable{
    .slug = "kick-stencil",
    .reference = DT_PARAMETER_REFERENCE,
    .specs = dt::kParamSpecs,
    .help = dt::kParamHelp,
    .format = dt::formatValue,
    .parse = dt::parseValueText,
    .toNormalised = dt::toNormalised,
    .fromNormalised = dt::fromNormalised,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
