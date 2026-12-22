// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Peak Mantle beyond its tables: the scales with ticks of their own, the matrix's groups,
// what plays at rest and the engine's telemetry.
#include "cr/ui/model.h"

#include <cstddef>

namespace cr::ui {

namespace {

ModSourceValues heldMidi(const Visuals& visuals) {
    ModSourceValues held{};
    for (const ModSource source : kHeldMidiSources)
        held[static_cast<std::size_t>(source)] =
            static_cast<double>(visuals.engine.source[static_cast<std::size_t>(source)]);
    return held;
}

} // namespace

void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    engrave(ParamId::inputGain, 6.0f, 1.0f);
    engrave(ParamId::outputGain, 6.0f, 1.0f);
    engrave(ParamId::ottTilt, 3.0f, 0.5f);
    engrave(ParamId::lowGain, 6.0f, 1.0f);
    engrave(ParamId::midGain, 6.0f, 1.0f);
    engrave(ParamId::highGain, 6.0f, 1.0f);
    engrave(ParamId::lowDownThresh, 12.0f, 3.0f);
    engrave(ParamId::midDownThresh, 12.0f, 3.0f);
    engrave(ParamId::highDownThresh, 12.0f, 3.0f);
    engrave(ParamId::lowUpThresh, 12.0f, 3.0f);
    engrave(ParamId::midUpThresh, 12.0f, 3.0f);
    engrave(ParamId::highUpThresh, 12.0f, 3.0f);
    engrave(ParamId::clipDrive, 6.0f, 1.0f);
    engrave(ParamId::clipThresh, 3.0f, 0.5f);
    engrave(ParamId::clipPostTilt, 3.0f, 0.5f);
    engrave(ParamId::ceiling, 3.0f, 0.5f);
    engrave(ParamId::envSens, 6.0f, 1.0f);
    for (int m = 0; m < kModCount; ++m)
        engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
}

Params Kit::rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources) {
    Params rest = cr::playedParams(set, modSums(routes, sources));
    for (const auto& info : kModDests)
        if (info.scale == ModScale::wrap)
            rest[info.param] = static_cast<float>(hba::core::displayValue(info, static_cast<double>(rest[info.param])));
    for (int m = 0; m < kModCount; ++m) {
        const ParamId speed = modParam(m, ModField::speed);
        rest[speed] = static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(rest[speed])));
    }
    return rest;
}

ModSourceValues Model::sourcesAtRest(const Params& set) const { return restingSources(set, heldMidi(visuals())); }

hba::kit::LaneReport Model::reportedLane(int m) const {
    const auto& e = visuals().engine;
    const auto i = static_cast<std::size_t>(m);
    return {e.modPhase[i], e.modClock[i], e.modValue[i], e.modTime[i]};
}

std::string_view Model::destGroup(int param) const {
    switch (spec(static_cast<ParamId>(param)).section) {
    case Section::chirp:
        return "Chirp";
    case Section::multiband:
        return "Multiband";
    case Section::clip:
        return "Clip";
    case Section::limit:
        return "Limit";
    case Section::motion:
        return "Motion";
    default:
        return "Output";
    }
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Chirp", "Multiband", "Clip", "Limit", "Output", "Motion"};
}

} // namespace cr::ui
