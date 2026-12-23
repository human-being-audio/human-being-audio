// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of HBA-3X12 beyond its tables: the scales with ticks of their own, the matrix's groups,
// what plays at rest, the engine's telemetry and the filters' responses.
#include "hx/ui/model.h"

#include <hba/dsp/picture_grid.h>
#include <cstddef>

namespace hx::ui {

namespace {

ModSourceValues restingSources(const Params& set, const TelemetrySnapshot& snap) {
    ModSourceValues s{};
    for (int m = 0; m < kMacroCount; ++m)
        s[static_cast<std::size_t>(hx::macroSource(m))] = static_cast<double>(set[hx::macroParam(m)]);
    s[static_cast<std::size_t>(ModSource::key)] = snap.source[static_cast<std::size_t>(ModSource::key)];
    s[static_cast<std::size_t>(ModSource::bend)] = snap.source[static_cast<std::size_t>(ModSource::bend)];
    s[static_cast<std::size_t>(ModSource::wheel)] = snap.source[static_cast<std::size_t>(ModSource::wheel)];
    s[static_cast<std::size_t>(ModSource::slide)] = snap.source[static_cast<std::size_t>(ModSource::slide)];
    s[static_cast<std::size_t>(ModSource::pressure)] = snap.source[static_cast<std::size_t>(ModSource::pressure)];
    return s;
}

FilterSpec filterSpec1(const Params& p) {
    return FilterSpec{filt1ModelAt(p.choice(ParamId::filt1Model)), static_cast<double>(p[ParamId::filt1Cutoff]),
                      static_cast<double>(p[ParamId::filt1Res]), static_cast<double>(p[ParamId::filt1Shape]),
                      p.on(ParamId::filtGainComp)};
}

FilterSpec filterSpec2(const Params& p) {
    return FilterSpec{filt2ModelAt(p.choice(ParamId::filt2Model)), static_cast<double>(p[ParamId::filt2Cutoff]),
                      static_cast<double>(p[ParamId::filt2Res]), static_cast<double>(p[ParamId::filt2Shape]),
                      p.on(ParamId::filtGainComp)};
}

} // namespace

void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    engrave(ParamId::outputGain, 6.0f, 1.0f);
    engrave(ParamId::ceiling, 3.0f, 0.5f);
    engrave(ParamId::oscBPitch, 12.0f, 2.0f);
    engrave(ParamId::oscBFine, 25.0f, 5.0f);
    for (const auto id : {ParamId::lowRate, ParamId::midRate, ParamId::highRate})
        engrave(id, 4.0f, 1.0f);
    for (const auto id : {ParamId::lowGain, ParamId::midGain, ParamId::highGain})
        engrave(id, 6.0f, 1.0f);
    engrave(ParamId::detune, 6.0f, 1.0f);
    engrave(ParamId::oscAOctave, 1.0f, 1.0f);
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

// The three responses as the pictures draw them: kPicturePoints from 20 Hz to 20 kHz.
static const double kPictureStep = hba::dsp::pictureStep(20.0, 20000.0);

double Model::probeFilter1Db(const Params& p, double hz) const {
    return hba::dsp::dual::pictureDb(filterSpec1(p), hz, kPictureStep, filterRate());
}

double Model::probeFilter2Db(const Params& p, double hz) const {
    return hba::dsp::dual::pictureDb(filterSpec2(p), hz, kPictureStep, filterRate());
}

double Model::probeDualFilterDb(const Params& p, double hz) const {
    const auto routing = static_cast<FilterRouting>(p.choice(ParamId::filtRouting));
    return hba::dsp::dual::dualPictureDb(filterSpec1(p), filterSpec2(p), routing,
                                         static_cast<double>(p[ParamId::filtBalance]), hz, kPictureStep, filterRate());
}

std::string_view Model::destGroup(int param) const {
    switch (spec(static_cast<ParamId>(param)).section) {
    case Section::osc:
        return "Osc";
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
    case Section::arp:
        return "Arpeggiator";
    case Section::motion:
        return "Motion";
    case Section::setup:
    case Section::macro:
        return "Output";
    }
    return "Osc";
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Osc", "Filter", "Envelopes", "Space", "Voicing", "Motion", "Arpeggiator", "Vowel"};
}

} // namespace hx::ui
