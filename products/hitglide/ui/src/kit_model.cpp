// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Hitglide beyond its tables: the scales with ticks of their own, the matrix's groups, what
// plays at rest and the engine's telemetry.
#include "rc/ui/model.h"

#include <cstddef>

namespace rc::ui {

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
    engrave(ParamId::targetNote, 12.0f, 1.0f);
    engrave(ParamId::fineTune, 25.0f, 5.0f);
    engrave(ParamId::curve, 0.5f, 0.1f);
    engrave(ParamId::dynamics, 0.5f, 0.1f);
    engrave(ParamId::grainPitch, 12.0f, 1.0f);
    engrave(ParamId::pitchTrack, 0.5f, 0.1f);
    engrave(ParamId::filterFusion, 0.5f, 0.1f);
    engrave(ParamId::inputGain, 6.0f, 1.0f);
    engrave(ParamId::outputGain, 6.0f, 1.0f);
    engrave(ParamId::ceiling, 3.0f, 0.5f);
    engrave(ParamId::envSens, 6.0f, 1.0f);
    engrave(ParamId::audioThresh, 12.0f, 3.0f);
    engrave(ParamId::internalBpm, 20.0f, 1.0f);
    for (int m = 0; m < kModCount; ++m)
        engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
}

Params Kit::rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources) {
    Params rest = rc::playedParams(set, modSums(routes, sources));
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
    case Section::trajectory:
        return "Trajectory";
    case Section::capture:
        return "Capture";
    case Section::fusion:
        return "Fusion";
    case Section::filter:
        return "Filter";
    case Section::space:
        return "Space";
    case Section::motion:
        return "Motion";
    default:
        return "Output";
    }
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Trajectory", "Capture", "Fusion", "Filter", "Space", "Output", "Motion"};
}

} // namespace rc::ui
