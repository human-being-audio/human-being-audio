// SPDX-License-Identifier: GPL-3.0-or-later
// What the studio kit reads of Livecut Redux beyond its tables: the scales with ticks of their own, the matrix's
// groups, what plays at rest and the engine's telemetry.
#include "lc/ui/model.h"

#include <cstddef>

namespace lc::ui {

void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    // Whole numbers tick (and so snap) at every whole number.
    for (const auto& s : kParamSpecs)
        if (s.integer) {
            const float span = s.max - s.min;
            engrave(s.id, span > 40.0f ? 100.0f : (span > 12.0f ? 4.0f : 1.0f), 1.0f);
        }
    engrave(ParamId::seed, 100.0f, 10.0f);
    engrave(ParamId::output, 6.0f, 1.0f);
    engrave(ParamId::pitchMin, 1200.0f, 100.0f);
    engrave(ParamId::pitchMax, 1200.0f, 100.0f);
    engrave(ParamId::rollPitch, 600.0f, 100.0f);
    engrave(ParamId::subAnchor, 40.0f, 10.0f);
    for (int m = 0; m < kModCount; ++m)
        engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
}

// A swept speed plays its step.
Params Kit::rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources) {
    Params rest = applySums(set, modSums(routes, sources));
    for (int m = 0; m < kModCount; ++m) {
        const ParamId speed = modParam(m, ModField::speed);
        rest[speed] = static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(rest[speed])));
    }
    return rest;
}

hba::kit::LaneReport Model::reportedLane(int m) const {
    const auto& v = visuals();
    const auto i = static_cast<std::size_t>(m);
    return {v.modPhase[i], v.modClock[i], v.modSend[i], modTime(v.mods, m)};
}

std::optional<hba::dsp::LaneTime> Model::curveTime(int index) const {
    if (index < 0 || index >= kModCount)
        return std::nullopt;
    if (visuals().cutting)
        return modTime(visuals().mods, index);
    const Params set = setValues();
    return modTime(liveModConfigs(set, routesNow(), restingSources(set)), index);
}

ModCurves Model::curvesNow() const {
    ModCurves curves{};
    for (int m = 0; m < kModCount; ++m)
        curves[static_cast<std::size_t>(m)] = modCurve(m);
    return curves;
}

std::string_view Model::destGroup(int param) const {
    switch (spec(static_cast<ParamId>(param)).section) {
    case Section::phrase:
        return "Phrase";
    case Section::cutProc11:
        return "CutProc11";
    case Section::warpCut:
        return "WarpCut";
    case Section::sqPusher:
        return "SQPusher";
    case Section::bounce:
        return "Bounce";
    case Section::rush:
        return "Rush";
    case Section::loops:
        return "Loops";
    case Section::grain:
        return "Grain";
    case Section::tape:
        return "Tape";
    case Section::slice:
        return "Slice";
    case Section::glitch:
        return "Glitch";
    case Section::impact:
        return "Impact";
    case Section::resonance:
        return "Resonance";
    case Section::motion:
        return "Motion";
    case Section::output:
    case Section::macro:
        break;
    }
    return "Output";
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Phrase", "CutProc11", "WarpCut", "SQPusher", "Bounce",    "Rush",   "Loops", "Grain",
            "Tape",   "Slice",     "Impact",  "Glitch",   "Resonance", "Output", "Motion"};
}

} // namespace lc::ui
