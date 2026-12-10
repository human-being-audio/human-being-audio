#include "tg/param_help.h"
#include "tg/params.h"

#include <hba/core/test/parameter_reference.h>

#include <cstddef>
#include <string>

namespace {

// The station or page each parameter is on (ui/src/stage.cpp, ui/src/deck.cpp): the table's section, with the
// envelope, the setup and the pad's world on the Play page (the pad is played on the stage), the filter and the
// drive on Shape, the level, limiter and MPE range on Output, and each Motion modulator on its own page.
std::string sectionOf(const tg::ParamSpec& spec, std::size_t) {
    using tg::ParamId;
    using tg::Section;
    if (spec.id == ParamId::outputDb || spec.id == ParamId::limiter || spec.id == ParamId::mpeRange)
        return "Output";
    switch (spec.section) {
    case Section::macro:
        return "Macros";
    case Section::play:
    case Section::envelope:
    case Section::pad:
    case Section::setup:
        return "Play";
    case Section::spiral:
        return "Spiral";
    case Section::copedent:
        return "Chords";
    case Section::tone:
        return "Sound";
    case Section::filter:
    case Section::drive:
        return "Shape";
    case Section::sub:
        return "Sub";
    case Section::space:
        return "Space";
    case Section::motion:
        for (int mod = 0; mod < tg::kModCount; ++mod)
            for (int field = 0; field < tg::kModFieldCount; ++field)
                if (spec.id == tg::modParam(mod, static_cast<tg::ModField>(field)))
                    return "Mod " + std::to_string(mod + 1);
        return {};
    }
    return {};
}

const hba::core::test::ParameterTable<tg::ParamSpec> kTable{
    .slug = "torus-glide",
    .reference = TG_PARAMETER_REFERENCE,
    .specs = tg::kParamSpecs,
    .help = tg::kParamHelp,
    .format = tg::formatValue,
    .parse = tg::parseValueText,
    .toNormalised = tg::toNormalised,
    .fromNormalised = tg::fromNormalised,
    .section = sectionOf,
};

} // namespace

HBA_PARAMETER_REFERENCE_TESTS(kTable)
