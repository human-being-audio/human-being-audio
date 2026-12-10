// SPDX-License-Identifier: AGPL-3.0-or-later
// What Vernier's editor model adds to the kit's typed model: its scales, groups, sources at rest and engine reports.
#include "vn/ui/model.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

namespace vn::ui {

namespace {

std::string_view groupOf(ParamId id) {
    switch (spec(id).section) {
    case Section::source:
        return "Source";
    case Section::time:
        return "Time";
    case Section::dac:
        return "Converter";
    case Section::filter:
        return "Filter";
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
    return "Source";
}

ModSourceValues restingSources(const Params& set, const TelemetrySnapshot& snap) {
    ModSourceValues s{};
    for (int m = 0; m < kMacroCount; ++m)
        s[static_cast<std::size_t>(vn::macroSource(m))] = static_cast<double>(set[vn::macroParam(m)]);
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
    engrave(ParamId::tune, 12.0f, 1.0f);
    engrave(ParamId::fine, 25.0f, 5.0f);
    engrave(ParamId::bits, 2.0f, 1.0f);
    engrave(ParamId::octave, 1.0f, 1.0f);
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

bool Model::readsAudioFile(std::string_view path) {
    const auto dot = path.rfind('.');
    if (dot == std::string_view::npos)
        return false;
    std::string ext(path.substr(dot + 1));
    for (char& c : ext)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == "wav" || ext == "aif" || ext == "aiff" || ext == "flac";
}

const SampleData* Model::sourceData(int index) const {
    if (index >= kUserSource)
        return userSample();
    return vault()[static_cast<std::size_t>(std::clamp(index, 0, kVaultCount - 1))].get();
}

double Model::filterRate() const {
    return std::max(
        8000.0, static_cast<double>(visuals().filterRate > 0.0f ? visuals().filterRate : visuals().sampleRate * 2.0f));
}

zplane::Setting Model::zSetting(const Params& p, bool played) const {
    zplane::Setting s;
    s.model = p.choice(ParamId::zModel);
    s.morph = static_cast<double>(p[ParamId::zMorph]);
    s.freq = static_cast<double>(p[ParamId::zFreq]);
    s.transform = static_cast<double>(p[ParamId::zTransform]);
    s.twelve = p.choice(ParamId::zPoles) == 1;
    s.scale = played && visuals().active ? static_cast<double>(visuals().zScale) : 1.0;
    return s;
}

double Model::probeZPlaneDb(const Params& p, double hz, bool played) const {
    const double fs = filterRate();
    return zplane::magnitudeDb(zplane::design(zSetting(p, played), fs), hz, fs);
}

double Model::probeReconDb(const Params& p, double hz) const {
    const double fs = filterRate();
    const auto d =
        dac::reconDesign(static_cast<Recon>(p.choice(ParamId::recon)), static_cast<double>(p[ParamId::dacClock]), fs);
    return 20.0 * std::log10(std::max(dac::reconMagnitude(d, hz, fs), 1.0e-9));
}

std::string_view Model::destGroup(int param) const { return groupOf(static_cast<ParamId>(param)); }

std::vector<std::string> Model::destGroupOrder() const {
    return {"Source", "Time", "Converter", "Filter", "Envelopes", "Space", "Voicing", "Motion"};
}

} // namespace vn::ui
