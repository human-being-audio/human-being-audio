// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/ui/model.h"

#include <algorithm>
#include <cstddef>

namespace tl::ui {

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
    engrave(ParamId::traceDelay, 1.0f, 0.125f);
    engrave(ParamId::padScan, 1.0f, 0.125f);
    engrave(ParamId::pitchShift, 12.0f, 1.0f);
    engrave(ParamId::cyclePhase, 90.0f, 15.0f, 1.2f);
    engrave(ParamId::inputGain, 6.0f, 1.0f);
    engrave(ParamId::outputGain, 6.0f, 1.0f);
    engrave(ParamId::ceiling, 3.0f, 0.5f);
    engrave(ParamId::tilt, 3.0f, 1.0f);
    engrave(ParamId::envSens, 6.0f, 1.0f);
    for (int m = 0; m < kModCount; ++m)
        engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
}

Params Kit::rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources) {
    Params rest = Matrix::apply(set, modSums(routes, sources));
    for (const auto& info : kModDests)
        if (info.scale == ModScale::wrap)
            rest[info.param] = static_cast<float>(hba::core::displayValue(info, static_cast<double>(rest[info.param])));
    rest[ParamId::cycleSpeed] =
        static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(rest[ParamId::cycleSpeed])));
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

Section Model::destSection(ParamId id) {
    if (id == ParamId::bodyShift)
        return Section::time;
    if (id == ParamId::scrubOffset || id == ParamId::tapeFlutter)
        return Section::gate;
    return spec(id).section;
}

std::string_view Model::destGroup(int param) const {
    switch (destSection(static_cast<ParamId>(param))) {
    case Section::time:
        return "Time";
    case Section::bands:
        return "Bands";
    case Section::gate:
        return "Gate";
    case Section::tone:
        return "Tone";
    case Section::traces:
        return "Traces";
    case Section::splice:
        return "Splice";
    case Section::motion:
        return "Motion";
    default:
        return "Output";
    }
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Time", "Splice", "Traces", "Bands", "Gate", "Tone", "Output", "Motion"};
}

} // namespace tl::ui
