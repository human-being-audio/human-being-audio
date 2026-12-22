// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Isotidal beyond its tables: the scales with ticks of their own, the matrix's groups,
// what plays at rest, the engine's telemetry.
#include "so/ui/model.h"

#include <cstddef>

namespace so::ui {

namespace {

ModSourceValues restingSources(const Params& set, const TelemetrySnapshot& snap) {
    ModSourceValues s{};
    for (int m = 0; m < kMacroCount; ++m)
        s[static_cast<std::size_t>(so::macroSource(m))] = static_cast<double>(set[so::macroParam(m)]);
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
    engrave(ParamId::detune, 10.f, 1.f);
    engrave(ParamId::scanRate, 1.f, .1f);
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

std::string_view Model::destGroup(int param) const {
    switch (spec(static_cast<ParamId>(param)).section) {
    case Section::osc:
        return "Source";
    case Section::filter:
        return "Filter";
    case Section::envelopes:
        return "Envelopes";
    case Section::space:
        return "Space";
    case Section::voicing:
        return "Voicing";
    case Section::vowel:
        return "Vowel";
    case Section::flow:
        return "Flow";
    case Section::motion:
        return "Motion";
    case Section::setup:
    case Section::macro:
        return "Output";
    }
    return "Source";
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Source", "Filter", "Envelopes", "Space", "Voicing", "Motion", "Flow", "Vowel"};
}

} // namespace so::ui
