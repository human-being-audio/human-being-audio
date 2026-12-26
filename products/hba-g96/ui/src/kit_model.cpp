// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of HBAG96 beyond its tables: the scales with ticks of their own, the matrix's groups, what
// plays at rest, the engine's telemetry and the filters' responses.
#include "ts/ui/model.h"

#include <hba/dsp/filter.h>
#include <hba/dsp/filter_response.h>
#include <hba/dsp/picture_grid.h>

#include <cmath>
#include <cstddef>

namespace ts::ui {

namespace {

ModSourceValues restingSources(const Params& set, const TelemetrySnapshot& snap) {
    ModSourceValues s{};
    for (int m = 0; m < kMacroCount; ++m)
        s[static_cast<std::size_t>(ts::macroSource(m))] = static_cast<double>(set[ts::macroParam(m)]);
    s[static_cast<std::size_t>(ModSource::key)] = snap.source[static_cast<std::size_t>(ModSource::key)];
    s[static_cast<std::size_t>(ModSource::bend)] = snap.source[static_cast<std::size_t>(ModSource::bend)];
    s[static_cast<std::size_t>(ModSource::wheel)] = snap.source[static_cast<std::size_t>(ModSource::wheel)];
    s[static_cast<std::size_t>(ModSource::slide)] = snap.source[static_cast<std::size_t>(ModSource::slide)];
    s[static_cast<std::size_t>(ModSource::pressure)] = snap.source[static_cast<std::size_t>(ModSource::pressure)];
    return s;
}

} // namespace

void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    engrave(ParamId::outputGain, 6.0f, 1.0f);
    engrave(ParamId::ceiling, 3.0f, 0.5f);
    engrave(ParamId::grainPitch, 12.0f, 2.0f);
    for (int m = 0; m < kModCount; ++m)
        engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
}

Params Kit::rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources) {
    return Matrix::apply(set, Matrix::sums(routes, sources));
}

ModSourceValues Model::sourcesAtRest(const Params& set) const { return restingSources(set, visuals()); }

hba::kit::LaneReport Model::reportedLane(int m) const {
    const auto& v = visuals();
    const auto i = static_cast<std::size_t>(m);
    return {v.modPhases[i], v.modClock[i], v.modValues[i], v.modTime[i]};
}

Params Model::playedFilter() const {
    Params p = playedParams();
    if (const auto& v = visuals(); v.activeVoices > 0)
        p[ParamId::filterCutoff] = v.effectiveCutoffHz;
    return p;
}

void Model::filterCurve(const Params& p, float lowHz, float highHz, std::span<float> db) const {
    const auto model = filterModelAt(p.choice(ParamId::filterModel));
    const auto rate = hba::dsp::FilterRate::make(filterRate());
    hba::dsp::FilterCoefs coefs;
    coefs.set({model, static_cast<double>(p[ParamId::filterCutoff]), static_cast<double>(p[ParamId::filterRes]),
               static_cast<double>(p[ParamId::filterShape])},
              rate);
    const hba::dsp::FilterResponse response(coefs);
    const double low = static_cast<double>(lowHz);
    const double step = hba::dsp::pictureStep(low, static_cast<double>(highHz), static_cast<int>(db.size()));
    double hz = low;
    for (float& at : db) {
        at = static_cast<float>(response.db(response.pictureRead(hz, step).hz));
        hz *= step;
    }
}

std::string_view Model::destGroup(int param) const {
    switch (spec(static_cast<ParamId>(param)).section) {
    case Section::terrain:
        return "Terrain";
    case Section::grain:
        return "Grain";
    case Section::filter:
        return "Filter";
    case Section::envelopes:
        return "Envelopes";
    case Section::halo:
        return "Halo";
    case Section::voicing:
        return "Voicing";
    case Section::motion:
        return "Motion";
    case Section::setup:
    case Section::macro:
        return "Output";
    }
    return "Terrain";
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Terrain", "Grain", "Filter", "Envelopes", "Halo", "Voicing", "Output", "Motion"};
}

} // namespace ts::ui
