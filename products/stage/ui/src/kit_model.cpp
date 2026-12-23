// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Stage beyond its tables (st/params.h, st/modulation.h, st/modulators.h): the scales with
// ticks of their own, the matrix's groups, what plays at rest, and the engine's telemetry as the pictures take it.
#include "st/ui/model.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace st::ui {

namespace {
// The sources the engine holds (the heard pitch, the last note and the controllers), as it last reported.
ModSourceValues heldSources(const Visuals& visuals) {
    ModSourceValues held{};
    for (const ModSource source : kHeldSources)
        held[static_cast<std::size_t>(source)] =
            static_cast<double>(visuals.engine.source[static_cast<std::size_t>(source)]);
    return held;
}

void shift(std::array<float, Visuals::kHistory>& lane, float value) {
    std::rotate(lane.begin(), lane.begin() + 1, lane.end());
    lane.back() = value;
}

float fallingDb(float shown, float peak, float seconds) {
    const float db = peak > 1.0e-5f ? 20.0f * std::log10(peak) : -100.0f;
    return std::max(db, std::max(-100.0f, shown - 26.0f * seconds)); // the studio meters' fall, in dB a second
}
} // namespace

void Visuals::take(const TelemetrySnapshot& report, float seconds) {
    engine = report;
    inPeakDbLeft = fallingDb(inPeakDbLeft, report.inPeakL, seconds);
    inPeakDbRight = fallingDb(inPeakDbRight, report.inPeakR, seconds);
    if (!report.active)
        return;
    // The first frame fills the lanes, so they open level instead of rising from nothing.
    const bool first = !std::exchange(started, true);
    for (std::size_t i = 0; i < 8; ++i) {
        const ModSource source = kHeardSources[i];
        const float value = report.source[static_cast<std::size_t>(source)];
        const std::pair<std::array<float, kHistory>*, float> lanes[]{
            {&knobs[i], report.played[static_cast<std::size_t>(knobParam(static_cast<int>(i)))]},
            {&heard[i], modSourceInfo(source).bipolar ? 0.5f + 0.5f * value : value}};
        for (const auto& [lane, now] : lanes) {
            if (first)
                lane->fill(now);
            shift(*lane, now);
        }
    }
}

void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    for (int k = 0; k < kKnobCount; ++k)
        engrave(knobParam(k), 0.25f, 0.05f);
    engrave(ParamId::sens, 6.0f, 1.0f);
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

ModSourceValues Model::sourcesAtRest(const Params& set) const { return restingSources(set, heldSources(visuals())); }

hba::kit::LaneReport Model::reportedLane(int m) const {
    const auto& e = visuals().engine;
    const auto i = static_cast<std::size_t>(m);
    return {e.modPhase[i], e.modClock[i], e.modValue[i], e.modTime[i]};
}

std::string_view Model::destGroup(int param) const {
    switch (spec(static_cast<ParamId>(param)).section) {
    case Section::knobs:
        return "Scene";
    case Section::sound:
        return "Sound";
    default:
        return "Motion";
    }
}

std::vector<std::string> Model::destGroupOrder() const { return {"Scene", "Sound", "Motion"}; }

} // namespace st::ui
