// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Apside beyond its tables: engraved scales, matrix groups, resting modulation,
// telemetry, and exact Tone / LR4 Sub-Mono filter responses.
#include "aps/ui/model.h"

#include <cstddef>

namespace aps::ui {

namespace {

ModSourceValues restingSources(const Params& set, const TelemetrySnapshot& snap) {
    ModSourceValues s{};
    for (int m = 0; m < kMacroCount; ++m)
        s[static_cast<std::size_t>(aps::macroSource(m))] = static_cast<double>(set[aps::macroParam(m)]);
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
    engrave(ParamId::oscOctave, 1.0f, 1.0f);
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

Params Model::playedTone() const {
    Params p = playedParams();
    if (const auto& v = visuals(); v.activeVoices > 0)
        p[ParamId::toneCutoff] = v.effectiveToneHz;
    return p;
}

double Model::probeToneDb(const Params& p, double hz) const {
    return toneFilterDb(static_cast<ToneModel>(p.choice(ParamId::toneModel)),
                        static_cast<double>(p[ParamId::toneCutoff]), static_cast<double>(p[ParamId::toneRes]), hz,
                        sampleRate());
}

double Model::probeMonoLowDb(const Params& p, double hz) const {
    return monoCrossoverLowDb(static_cast<double>(p[ParamId::monoBelow]), hz, sampleRate());
}

double Model::probeMonoHighDb(const Params& p, double hz) const {
    return monoCrossoverHighDb(static_cast<double>(p[ParamId::monoBelow]), hz, sampleRate());
}

std::string_view Model::destGroup(int param) const {
    switch (spec(static_cast<ParamId>(param)).section) {
    case Section::orbit:
        return "Orbit";
    case Section::bridge:
        return "Bridge";
    case Section::tone:
        return "Tone";
    case Section::envelopes:
        return "Envelopes";
    case Section::space:
        return "Space";
    case Section::voicing:
        return "Voicing";
    case Section::motion:
        return "Motion";
    case Section::setup:
    case Section::macro:
        return "Output";
    }
    return "Orbit";
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Orbit", "Bridge", "Tone", "Envelopes", "Space", "Voicing", "Motion"};
}

} // namespace aps::ui
