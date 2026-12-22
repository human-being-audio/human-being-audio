// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Orbit Tension beyond its tables: the scales with ticks of their own, the matrix's groups,
// what plays at rest and the engine's telemetry.
#include "co/ui/model.h"

#include <cstddef>

namespace co::ui {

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
    engrave(ParamId::tilt, 6.0f, 1.0f);
    engrave(ParamId::inputGain, 6.0f, 1.0f);
    engrave(ParamId::outputGain, 6.0f, 1.0f);
    engrave(ParamId::ceiling, 3.0f, 0.5f);
    engrave(ParamId::envSens, 6.0f, 1.0f);
    engrave(ParamId::fbBtoA, 0.5f, 0.1f);
    engrave(ParamId::fbDtoC, 0.5f, 0.1f);
    engrave(ParamId::fbSpiral, 0.5f, 0.1f);
    engrave(ParamId::envToMorph, 0.5f, 0.1f);
    for (int m = 0; m < kModCount; ++m)
        engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
}

Params Kit::rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources) {
    // Mirror the engine's two-pass Morph/Swirl evaluation so chained routes (Macro -> Morph -> Dest) match audio.
    auto src = sources;
    const auto pre = modSums(routes, src);
    src[static_cast<std::size_t>(ModSource::morph)] = Matrix::moved(set, pre, ParamId::morph);
    src[static_cast<std::size_t>(ModSource::swirl)] = Matrix::moved(set, pre, ParamId::swirl);
    Params rest = co::playedParams(set, modSums(routes, src));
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
    case Section::field:
        return "Morph Field";
    case Section::nodeA:
        return "Node A";
    case Section::nodeB:
        return "Node B";
    case Section::nodeC:
        return "Node C";
    case Section::nodeD:
        return "Node D";
    case Section::tone:
        return "Tone & Space";
    case Section::motion:
        return "Motion";
    default:
        return "Output";
    }
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Morph Field", "Node A", "Node B", "Node C", "Node D", "Tone & Space", "Output", "Motion"};
}

} // namespace co::ui
