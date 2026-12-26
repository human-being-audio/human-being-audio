// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Hatflux beyond its tables: engraved ticks, matrix destination groups,
// resting modulation sources, engine telemetry, and analytical Metal BP / Master Tone Bode curves.
#include "ss/ui/model.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace ss::ui {

namespace {

ModSourceValues restingSources(const Params& set, const Telemetry& snap) {
    ModSourceValues s{};
    for (int m = 0; m < kMacroCount; ++m)
        s[static_cast<std::size_t>(ss::macroSource(m))] = static_cast<double>(set[ss::macroParam(m)]);
    s[static_cast<std::size_t>(ModSource::clutch)] = snap.clutchGap;
    s[static_cast<std::size_t>(ModSource::plateEnv)] = snap.shimmerGlow;
    s[static_cast<std::size_t>(ModSource::shaker)] = snap.shakerEnergy;
    s[static_cast<std::size_t>(ModSource::hitEnv)] = snap.source[static_cast<std::size_t>(ModSource::hitEnv)];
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
    engrave(ParamId::toneTilt, 4.0f, 1.0f);
    engrave(ParamId::pitchTune, 12.0f, 2.0f);
    engrave(ParamId::grooveHatLen, 8.0f, 1.0f);
    engrave(ParamId::grooveShkLen, 8.0f, 1.0f);
    engrave(ParamId::grooveCymLen, 8.0f, 1.0f);
    engrave(ParamId::grooveMetLen, 8.0f, 1.0f);
    for (int m = 0; m < kModCount; ++m)
        engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
}

Params Kit::rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources) {
    return Matrix::apply(set, Matrix::sums(routes, sources));
}

ModSourceValues Model::sourcesAtRest(const Params& set) const { return restingSources(set, visuals()); }

float Model::reportedSource(int s) const {
    if (s < 0 || s >= kModSourceCount)
        return 0.0f;
    return visuals().source[static_cast<std::size_t>(s)];
}

hba::kit::LaneReport Model::reportedLane(int m) const {
    const auto& v = visuals();
    const auto i = static_cast<std::size_t>(std::clamp(m, 0, kModCount - 1));
    return {v.modPhases[i], v.modClock[i], v.modValues[i], v.modTime[i]};
}

double Model::metalBandHz(const Params& p) const {
    return static_cast<double>(visuals().active ? visuals().effectiveBpHz : p[ParamId::metalBpFreq]);
}

double Model::metalBaseHz(const Params& p) const {
    if (visuals().active)
        return static_cast<double>(visuals().metalHz);
    return static_cast<double>(p[ParamId::metalFreq]) * std::exp2(static_cast<double>(p[ParamId::pitchTune]) / 12.0);
}

double Model::probeMetalBpDb(const Params& p, double hz) const {
    const double fc = metalBandHz(p);
    const double q = static_cast<double>(p[ParamId::metalBpQ]);
    const auto h = law::svfBandpassResponse(fc, q, hz, engineRate());
    return 20.0 * std::log10(std::max(std::abs(h), 1.0e-5));
}

double Model::probeMasterToneDb(const Params& p, double hz) const {
    const auto& v = visuals();
    const double hp = v.active ? std::clamp(static_cast<double>(v.effectiveHpHz), 20.0, 14000.0)
                               : static_cast<double>(p[ParamId::hpCutoff]);
    const double res = static_cast<double>(p[ParamId::hpRes]);
    const double tilt = static_cast<double>(p[ParamId::toneTilt]);
    const auto h = law::masterToneResponse(hp, res, tilt, hz, sampleRate());
    return 20.0 * std::log10(std::max(std::abs(h), 1.0e-5));
}

law::PlateHit Model::plateHit(const Params& p) const {
    if (visuals().plateRings)
        return visuals().plate;
    law::PlateHit hit;
    hit.alloy = static_cast<PlateAlloy>(p.choice(ParamId::plateAlloy));
    hit.pitchHz =
        static_cast<double>(p[ParamId::platePitch]) * std::exp2(static_cast<double>(p[ParamId::pitchTune]) / 12.0);
    hit.stretch = p[ParamId::plateStretch];
    hit.shimmer = p[ParamId::plateShimmer];
    hit.strike = std::clamp(static_cast<double>(p[ParamId::plateStrike]), 0.0, 1.0);
    hit.hardness = std::clamp(static_cast<double>(p[ParamId::stickHardness]), 0.0, 1.0);
    hit.open = std::clamp(static_cast<double>(p[ParamId::clutchOpen]), 0.0, 1.0);
    hit.brush = static_cast<StickType>(p.choice(ParamId::stickType)) == StickType::brushWire;
    return hit;
}

std::string_view Model::destGroup(int param) const {
    switch (specOf(static_cast<ParamId>(param)).section) {
    case Section::matrix:
        return "Metallic Matrix";
    case Section::cymbal:
        return "Bronze Plate";
    case Section::shaker:
        return "PhISEM Shaker";
    case Section::tone:
        return "Stick & Tone";
    case Section::envelopes:
        return "Envelopes";
    case Section::groove:
        return "Micro-Groove";
    case Section::space:
        return "Drive & Room";
    case Section::voicing:
        return "Voicing";
    case Section::motion:
        return "Motion";
    case Section::setup:
    case Section::macro:
        return "Output";
    }
    return "Metallic Matrix";
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Metallic Matrix", "Bronze Plate", "PhISEM Shaker", "Stick & Tone", "Envelopes",
            "Micro-Groove",    "Drive & Room", "Voicing",       "Motion"};
}

} // namespace ss::ui
