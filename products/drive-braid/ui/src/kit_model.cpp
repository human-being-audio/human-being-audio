// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Drive Braid beyond its tables (xd/params.h, xd/modulation.h, xd/modulators.h): the
// scales with ticks of their own, the matrix's groups, what plays at rest and the engine's telemetry.
#include "xd/ui/model.h"

#include <algorithm>
#include <cstddef>

namespace xd::ui {

namespace {

// The MIDI sources the engine holds (the last note, the bend, the wheel, slide and pressure), as it last reported.
ModSourceValues heldMidi(const Visuals& visuals) {
    ModSourceValues held{};
    for (const ModSource source : kHeldMidiSources)
        held[static_cast<std::size_t>(source)] =
            static_cast<double>(visuals.engine.source[static_cast<std::size_t>(source)]);
    return held;
}

} // namespace

void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    for (auto id : kFeeds)
        engrave(id, 6.0f, 1.0f);
    for (auto id : kReturns)
        engrave(id, 6.0f, 1.0f);
    engrave(ParamId::drive, 6.0f, 1.0f);
    engrave(ParamId::inputGain, 6.0f, 1.0f);
    engrave(ParamId::outputGain, 6.0f, 1.0f);
    engrave(ParamId::ceiling, 3.0f, 0.5f);
    engrave(ParamId::envSens, 6.0f, 1.0f);
    for (int m = 0; m < kModCount; ++m)
        engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
}

// Routes applied (Matrix::apply), held to the ranges, phases wrapped and speeds on their steps, as the engine
// reports them.
Params Kit::rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources) {
    Params rest = Matrix::apply(set, modSums(routes, sources));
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
    case Section::links:
        return "Links";
    case Section::bands:
        return "Bands";
    case Section::curve:
        return "Curve";
    case Section::follow:
        return "Follower";
    case Section::motion:
        return "Motion";
    default:
        return "Output";
    }
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Links", "Bands", "Curve", "Follower", "Output", "Motion"};
}

} // namespace xd::ui
