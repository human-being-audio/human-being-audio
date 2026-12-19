// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Varactor beyond its tables: engraved ticks, matrix destination groups,
// resting modulation sources, engine telemetry, and analytical Acid/LPG Bode curves.
#include "vr/ui/model.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace vr::ui {

namespace {

ModSourceValues restingSources(const Params& set, const TelemetrySnapshot& snap) {
    ModSourceValues s{};
    for (int m = 0; m < kMacroCount; ++m)
        s[static_cast<std::size_t>(vr::macroSource(m))] = static_cast<double>(set[vr::macroParam(m)]);
    s[static_cast<std::size_t>(ModSource::vactrol)] = snap.vactrolGlow;
    s[static_cast<std::size_t>(ModSource::seqFold)] = snap.source[static_cast<std::size_t>(ModSource::seqFold)];
    s[static_cast<std::size_t>(ModSource::seqCut)] = snap.source[static_cast<std::size_t>(ModSource::seqCut)];
    s[static_cast<std::size_t>(ModSource::seqAcc)] = snap.source[static_cast<std::size_t>(ModSource::seqAcc)];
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
    engrave(ParamId::modRatio, 12.0f, 2.0f);
    engrave(ParamId::modFine, 25.0f, 5.0f);
    engrave(ParamId::pitchPunch, 12.0f, 2.0f);
    engrave(ParamId::seqTranspose, 12.0f, 1.0f);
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

double Model::probeAcidDb(const Params& p, double hz) const {
    const auto& v = visuals();
    const auto model = static_cast<AcidModel>(p.choice(ParamId::acidModel));
    const double cutHz = v.active ? std::clamp(static_cast<double>(v.effectiveAcidHz), 20.0, 20000.0)
                                  : static_cast<double>(p[ParamId::acidCutoff]);
    const double res = v.active ? static_cast<double>(v.effectiveAcidRes) : static_cast<double>(p[ParamId::acidRes]);
    const double mix = std::clamp(static_cast<double>(p[ParamId::acidMix]), 0.0, 1.0);
    const auto h = (1.0 - mix) + mix * law::acidResponse(model, cutHz, res, hz, engineRate());
    return 20.0 * std::log10(std::max(std::abs(h), 1.0e-5));
}

double Model::probeLpgDb(const Params& p, double hz) const {
    const auto& v = visuals();
    const auto mode = static_cast<LpgMode>(p.choice(ParamId::lpgMode));
    const double cond = v.active ? static_cast<double>(v.vactrolGlow) : 0.45;
    const auto h = law::lpgResponse(mode, static_cast<double>(p[ParamId::lpgCutoff]),
                                    static_cast<double>(p[ParamId::lpgRes]), cond, hz, engineRate());
    return 20.0 * std::log10(std::max(std::abs(h), 1.0e-5));
}

double Model::probeCombinedDb(const Params& p, double hz) const {
    const auto& v = visuals();
    const auto route = static_cast<CircuitRoute>(p.choice(ParamId::circuitRoute));
    const auto lpgMode = static_cast<LpgMode>(p.choice(ParamId::lpgMode));
    const auto acidModel = static_cast<AcidModel>(p.choice(ParamId::acidModel));
    const double cond = v.active ? static_cast<double>(v.vactrolGlow) : 0.45;
    const double cutHz = v.active ? std::clamp(static_cast<double>(v.effectiveAcidHz), 20.0, 20000.0)
                                  : static_cast<double>(p[ParamId::acidCutoff]);
    const double res = v.active ? static_cast<double>(v.effectiveAcidRes) : static_cast<double>(p[ParamId::acidRes]);
    const auto h = law::circuitResponse(route, lpgMode, static_cast<double>(p[ParamId::lpgCutoff]),
                                        static_cast<double>(p[ParamId::lpgRes]), cond, acidModel, cutHz, res,
                                        static_cast<double>(p[ParamId::acidMix]), hz, engineRate());
    return 20.0 * std::log10(std::max(std::abs(h), 1.0e-5));
}

std::string_view Model::destGroup(int param) const {
    switch (specOf(static_cast<ParamId>(param)).section) {
    case Section::osc:
        return "Complex Osc";
    case Section::fold:
        return "Wavefolder";
    case Section::lpg:
        return "Vactrol LPG";
    case Section::acid:
        return "Acid Filter";
    case Section::envelopes:
        return "Envelopes";
    case Section::seq:
        return "Seq & Arp";
    case Section::space:
        return "Space & Drive";
    case Section::voicing:
        return "Voicing";
    case Section::motion:
        return "Motion";
    case Section::setup:
    case Section::macro:
        return "Output";
    }
    return "Complex Osc";
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Complex Osc", "Wavefolder",    "Vactrol LPG", "Acid Filter", "Envelopes",
            "Seq & Arp",   "Space & Drive", "Voicing",     "Motion"};
}

} // namespace vr::ui
