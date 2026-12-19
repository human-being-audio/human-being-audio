// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Vitrelith beyond its tables: the scales with ticks of their own, the matrix's groups,
// what plays at rest, the engine's telemetry, and the formant, filter & modal responses.
#include "vt/ui/model.h"

#include <algorithm>
#include <cstddef>

namespace vt::ui {

namespace {

ModSourceValues restingSources(const Params& set, const TelemetrySnapshot& snap) {
    ModSourceValues s{};
    for (int m = 0; m < kMacroCount; ++m)
        s[static_cast<std::size_t>(vt::macroSource(m))] = static_cast<double>(set[vt::macroParam(m)]);
    s[static_cast<std::size_t>(ModSource::morph)] = static_cast<double>(std::clamp(set[ParamId::morph], 0.0f, 1.0f));
    s[static_cast<std::size_t>(ModSource::key)] = snap.source[static_cast<std::size_t>(ModSource::key)];
    s[static_cast<std::size_t>(ModSource::bend)] = snap.source[static_cast<std::size_t>(ModSource::bend)];
    s[static_cast<std::size_t>(ModSource::wheel)] = snap.source[static_cast<std::size_t>(ModSource::wheel)];
    s[static_cast<std::size_t>(ModSource::slide)] = snap.source[static_cast<std::size_t>(ModSource::slide)];
    s[static_cast<std::size_t>(ModSource::pressure)] = snap.source[static_cast<std::size_t>(ModSource::pressure)];
    return s;
}

FormantSpec formantSpecFrom(const Params& p) {
    const double mSweep = static_cast<double>(std::clamp(p[ParamId::morph], 0.0f, 1.0f)) *
                          static_cast<double>(std::clamp(p[ParamId::morphDepth], 0.0f, 1.0f));
    return FormantSpec{static_cast<double>(p[ParamId::formantMix]),
                       std::clamp(static_cast<double>(p[ParamId::formantVowel]) + 0.34 * mSweep, 0.0, 1.0),
                       static_cast<double>(p[ParamId::formantShift]),
                       std::clamp(static_cast<double>(p[ParamId::formantSkirt]) + 0.16 * mSweep, 0.0, 1.0)};
}

PostFilterSpec postFilterSpecFrom(const Params& p, const TelemetrySnapshot& snap) {
    const double cutHz = snap.active ? std::clamp(static_cast<double>(snap.effectiveFiltHz), 20.0, 20000.0)
                                     : static_cast<double>(p[ParamId::filtCutoff]);
    return PostFilterSpec{static_cast<FilterModel>(p.choice(ParamId::filtModel)), cutHz,
                          static_cast<double>(p[ParamId::filtRes]), static_cast<double>(p[ParamId::filtDrive])};
}

ModalSpec modalSpecFrom(const Params& p, double noteHz) {
    const double mSweep = static_cast<double>(std::clamp(p[ParamId::morph], 0.0f, 1.0f)) *
                          static_cast<double>(std::clamp(p[ParamId::morphDepth], 0.0f, 1.0f));
    return ModalSpec{static_cast<BodyMaterial>(p.choice(ParamId::bodyMaterial)),
                     std::clamp(static_cast<double>(p[ParamId::bodyMorph]) + 0.55 * mSweep, 0.0, 1.0),
                     std::clamp(static_cast<double>(p[ParamId::bodyInharm]) + 0.22 * mSweep, -1.0, 1.0),
                     static_cast<double>(p[ParamId::bodyDecay]) * 0.001,
                     std::clamp(static_cast<double>(p[ParamId::bodyTilt]) + 0.18 * mSweep, -1.0, 1.0),
                     static_cast<double>(p[ParamId::bodyTune]),
                     noteHz,
                     std::clamp(static_cast<double>(p[ParamId::excPos]) + 0.18 * mSweep, 0.05, 0.95)};
}

} // namespace

void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    engrave(ParamId::outputGain, 6.0f, 1.0f);
    engrave(ParamId::ceiling, 3.0f, 0.5f);
    engrave(ParamId::vpmRatio, 12.0f, 2.0f);
    engrave(ParamId::vpmFine, 25.0f, 5.0f);
    engrave(ParamId::bodyTune, 12.0f, 2.0f);
    engrave(ParamId::formantShift, 12.0f, 2.0f);
    engrave(ParamId::tankGlide, 6.0f, 1.0f);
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

double Model::probeFormantDb(const Params& p, double hz) const {
    return formantMagnitudeDb(formantSpecFrom(p), hz, engineRate());
}

double Model::probeFilterDb(const Params& p, double hz) const {
    return postFilterMagnitudeDb(postFilterSpecFrom(p, visuals()), hz, engineRate());
}

double Model::probeCombinedPostDb(const Params& p, double hz) const {
    return combinedFormantFilterDb(formantSpecFrom(p), postFilterSpecFrom(p, visuals()), hz, engineRate());
}

double Model::probeModalDb(const Params& p, double hz) const {
    const double noteHz = std::clamp(static_cast<double>(visuals().effectiveNoteHz), 55.0, 1200.0);
    const auto bank = resolveModalBank(modalSpecFrom(p, noteHz), engineRate());
    return modalBankMagnitudeDb(bank, hz, engineRate());
}

std::string_view Model::destGroup(int param) const {
    switch (specOf(static_cast<ParamId>(param)).section) {
    case Section::exciter:
        return "Exciter";
    case Section::resonator:
        return "Waveguide";
    case Section::body:
        return "Modal Body";
    case Section::formant:
        return "Formant & Filter";
    case Section::envelopes:
        return "Envelopes";
    case Section::space:
        return "Chamber";
    case Section::voicing:
        return "Voicing";
    case Section::gestures:
        return "Morph & EG";
    case Section::motion:
        return "Motion";
    case Section::setup:
    case Section::macro:
        return "Output";
    }
    return "Exciter";
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Exciter", "Waveguide",  "Modal Body", "Formant & Filter", "Envelopes", "Chamber",
            "Voicing", "Morph & EG", "Motion"};
}

} // namespace vt::ui
