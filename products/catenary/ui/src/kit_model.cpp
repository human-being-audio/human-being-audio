// SPDX-License-Identifier: AGPL-3.0-or-later
// Bridges Catenary's core parameter/modulation tables & telemetry onto hba::kit::Model.
#include "ct/ui/model.h"

#include "ct/param_help.h"

#include <hba/core/hash.h>
#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

namespace ct::ui {

namespace {

hba::kit::Kind kindOf(ParamKind k) {
    switch (k) {
    case ParamKind::toggle:
        return hba::kit::Kind::toggle;
    case ParamKind::choice:
        return hba::kit::Kind::choice;
    default:
        return hba::kit::Kind::continuous;
    }
}

const std::array<hba::kit::ParamInfo, kParamCount>& paramTable() {
    static const auto table = [] {
        std::array<hba::kit::ParamInfo, kParamCount> t{};
        for (std::size_t i = 0; i < kParamCount; ++i) {
            const ParamSpec& s = kParams[i];
            auto& p = t[i];
            p.key = s.key;
            p.name = s.name;
            p.kind = kindOf(s.kind);
            p.min = s.min;
            p.max = s.max;
            p.def = s.def;
            p.skew = s.skew;
            p.unit = hba::core::unitSymbol(s.unit);
            p.choices = s.choices;
            p.mutate = s.mutate;
            p.description = hba::core::describe(kParamHelp, s.key);
        }
        const auto engrave = [&t](ParamId id, float major, float minor, float pxPerUnit = 0.0f) {
            auto& p = t[static_cast<std::size_t>(id)];
            p.major = major;
            p.minor = minor;
            p.pxPerUnit = pxPerUnit;
        };
        engrave(ParamId::outputGain, 6.0f, 1.0f);
        engrave(ParamId::ceiling, 3.0f, 0.5f);
        engrave(ParamId::vpmRatio, 12.0f, 2.0f);
        engrave(ParamId::vpmFine, 25.0f, 5.0f);
        engrave(ParamId::bodyTune, 12.0f, 2.0f);
        engrave(ParamId::formantShift, 12.0f, 2.0f);
        engrave(ParamId::tankGlide, 6.0f, 1.0f);
        for (int m = 0; m < kModCount; ++m)
            engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
        return t;
    }();
    return table;
}

std::string_view groupOf(ParamId id) {
    switch (specOf(id).section) {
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

std::size_t modIndex(int index) { return static_cast<std::size_t>(std::clamp(index, 0, kModCount - 1)); }

int shapeOwner(const Model& model, int index) {
    if (index < 0 || index >= kModCount)
        return 0;
    int source = index;
    for (int hop = 0; hop < kModCount; ++hop) {
        const int follow = static_cast<int>(std::lround(model.get(modParam(source, ModField::follow)))) - 1;
        if (follow < 0 || follow >= kModCount || follow == source)
            return source;
        source = follow;
    }
    return index;
}

Params setParams(const Model& model) {
    Params p{};
    for (std::size_t i = 0; i < kParamCount; ++i)
        p.values[i] = model.get(static_cast<ParamId>(i));
    return p;
}

ModSourceValues restingSources(const Params& set, const TelemetrySnapshot& snap) {
    ModSourceValues s{};
    for (int m = 0; m < kMacroCount; ++m)
        s[static_cast<std::size_t>(ct::macroSource(m))] = static_cast<double>(set[ct::macroParam(m)]);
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

Params Model::playedParams() const {
    if (visuals().active)
        return visuals().modulated;
    return restParams();
}

Params Model::setValues() const { return setParams(*this); }

ModRoutes Model::routesNow() const {
    ModRoutes routes{};
    for (int slot = 0; slot < kModSlotCount; ++slot)
        routes[static_cast<std::size_t>(slot)] = modRoute(slot);
    return routes;
}

const Params& Model::restParams() const {
    const Params set = setParams(*this);
    const ModRoutes routes = routesNow();
    const ModSourceValues held = restingSources(set, visuals());
    if (restValid_ && set.values == restSet_.values && routes == restRoutes_ && held == restHeld_)
        return rest_;
    restSet_ = set;
    restRoutes_ = routes;
    restHeld_ = held;
    const auto sums = Matrix::sums(routes, held);
    rest_ = Matrix::apply(set, sums);
    hba::core::Fnv1a h;
    for (float v : rest_.values)
        h.add(v);
    restKey_ = static_cast<float>(h.value() % 1000003ull);
    restValid_ = true;
    return rest_;
}

float Model::throughRoutes(ParamId id, double target) const {
    const auto& p = param(static_cast<int>(id));
    Params set = setValues();
    const ModRoutes routes = routesNow();
    const ModSourceValues held = restingSources(set, visuals());
    const auto at = [&](double v) {
        set[id] = static_cast<float>(v);
        return static_cast<double>(Matrix::apply(set, Matrix::sums(routes, held))[id]);
    };
    const double fLo = at(p.min), fHi = at(p.max);
    if (!(std::abs(fHi - fLo) > 1.0e-7 * std::max(1.0, std::abs(fHi))))
        return get(id);
    const double reachLo = std::min(fLo, fHi), reachHi = std::max(fLo, fHi);
    const bool up = fHi > fLo;
    if (target <= reachLo)
        return up ? p.min : p.max;
    if (target >= reachHi)
        return up ? p.max : p.min;
    const bool log = p.log();
    const auto toU = [log](double v) { return log ? std::log(v) : v; };
    const auto fromU = [log](double u) { return log ? std::exp(u) : u; };
    double a = toU(p.min), b = toU(p.max);
    for (int i = 0; i < 48; ++i) {
        const double m = 0.5 * (a + b);
        if ((at(fromU(m)) < target) == up)
            a = m;
        else
            b = m;
    }
    return static_cast<float>(std::clamp(fromU(0.5 * (a + b)), static_cast<double>(p.min), static_cast<double>(p.max)));
}

float Model::wiredKey() const {
    (void)restParams();
    return restKey_;
}

const hba::kit::ParamInfo& Model::param(int id) const {
    return paramTable()[static_cast<std::size_t>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1))];
}

std::string Model::format(int id, float real) const {
    return formatValue(specOf(static_cast<ParamId>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1))), real);
}

std::optional<float> Model::parse(int id, std::string_view text) const {
    return parseValue(specOf(static_cast<ParamId>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1))), text);
}

hba::kit::SourceInfo Model::source(int s) const {
    const auto src = static_cast<ModSource>(std::clamp(s, 0, static_cast<int>(kModSourceCount) - 1));
    hba::kit::SourceInfo info;
    info.name = modSourceInfo(src).name;
    info.tag = modSourceInfo(src).tag;
    info.bipolar = modSourceInfo(src).bipolar;
    const int k = s - static_cast<int>(ModSource::macro1);
    info.macro = (k >= 0 && k < kMacroCount) ? k : -1;
    return info;
}

bool Model::sourceLevel(int s, float& value) const {
    if (s <= 0 || s >= static_cast<int>(kModSourceCount) || isMacro(s))
        return false;
    value = visuals().source[static_cast<std::size_t>(s)];
    return visuals().active;
}

float Model::reach(int param) const {
    const auto dest = Matrix::destFor(static_cast<ParamId>(param));
    if (!dest)
        return 0.0f;
    const auto& info = Matrix::destInfo(*dest);
    const auto& s = specOf(info.param);
    const double span = info.scale == ModScale::octaves
                            ? std::log2(static_cast<double>(s.max) / static_cast<double>(s.min))
                            : static_cast<double>(s.max - s.min);
    return span > 0.0 ? std::max(1.0e-6f, static_cast<float>(info.reach / span)) : 1.0e-6f;
}

std::optional<float> Model::moved(int param, float base, float sum) const {
    const auto dest = Matrix::destFor(static_cast<ParamId>(param));
    if (!dest)
        return std::nullopt;
    return static_cast<float>(
        hba::core::applyModulation(Matrix::destInfo(*dest), static_cast<double>(base), static_cast<double>(sum)));
}

std::string_view Model::destGroup(int param) const { return groupOf(static_cast<ParamId>(param)); }

std::vector<std::string> Model::destGroupOrder() const {
    return {"Exciter", "Waveguide",  "Modal Body", "Formant & Filter", "Envelopes", "Chamber",
            "Voicing", "Morph & EG", "Motion"};
}

hba::kit::Route Model::route(int slot) const {
    const ModRoute r = modRoute(slot);
    if (r.source == ModSource::off)
        return {hba::kit::kNoSource, -1, r.amount, r.map, hba::kit::kNoSource};
    return {static_cast<int>(r.source), static_cast<int>(Matrix::destInfo(r.dest).param), r.amount, r.map,
            r.via != ModSource::off ? static_cast<int>(r.via) : hba::kit::kNoSource};
}

void Model::setRoute(int slot, const hba::kit::Route& route) {
    const auto dest = route.dest >= 0 ? Matrix::destFor(static_cast<ParamId>(route.dest)) : std::nullopt;
    if (route.source == hba::kit::kNoSource && !dest) {
        setModRoute(slot, ModRoute{});
        return;
    }
    if (!dest)
        return;
    const bool scaled = route.via > hba::kit::kNoSource && route.via < static_cast<int>(kModSourceCount);
    setModRoute(slot, ModRoute{static_cast<ModSource>(route.source), *dest, route.amount, route.map,
                               scaled ? static_cast<ModSource>(route.via) : ModSource::off});
}

hba::dsp::Curve Model::curve(int index) const { return modCurve(shapeOwner(*this, index)); }
void Model::setCurve(int index, const hba::dsp::Curve& c) { setModCurve(shapeOwner(*this, index), c); }

bool Model::curvePlayed(int index) const {
    return static_cast<int>(std::lround(get(modParam(shapeOwner(*this, index), ModField::shape)))) ==
           static_cast<int>(ModShape::custom);
}

void Model::playCurve(int index) {
    if (curvePlayed(index))
        return;
    const ParamId id = modParam(shapeOwner(*this, index), ModField::shape);
    beginJoined(id);
    set(id, static_cast<float>(ModShape::custom));
    end(id);
}

float Model::curvePhase(int index) const {
    if (!visuals().active)
        return -1.0f;
    return visuals().modPhases[modIndex(index)];
}

float Model::played(int id) {
    const auto pid = static_cast<ParamId>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1));
    if (!Matrix::destFor(pid))
        return get(pid);
    if (visuals().active)
        return visuals().modulated[pid];
    return restParams()[pid];
}

std::optional<hba::dsp::LaneTime> Model::curveTime(int index) const {
    if (index < 0 || index >= kModCount)
        return std::nullopt;
    if (visuals().active)
        return visuals().modTime[modIndex(index)];
    return hba::core::modTime<MotionTraits>(restParams(), index);
}

bool Model::curveClock(int index, double& clock) const {
    if (!visuals().active || index < 0 || index >= kModCount)
        return false;
    clock = visuals().modClock[modIndex(index)];
    return true;
}

bool Model::curveSend(int index, float& value) const {
    if (!visuals().active || index < 0 || index >= kModCount)
        return false;
    value = visuals().modValues[modIndex(index)];
    return true;
}

float Model::curveDepth(int index) const {
    if (index < 0 || index >= kModCount || get(modParam(index, ModField::on)) < 0.5f)
        return 0.0f;
    auto& self = const_cast<Model&>(*this);
    return self.played(static_cast<int>(modParam(index, ModField::depth))) *
           self.played(static_cast<int>(ParamId::motion));
}

std::string Model::stockName(int index) const {
    const int leader = shapeOwner(*this, index);
    const int shape = std::clamp(static_cast<int>(std::lround(get(modParam(leader, ModField::shape)))), 0,
                                 static_cast<int>(ModShape::adsr));
    return std::string(choices::modShape[static_cast<std::size_t>(shape)]);
}

bool Model::stockValue(int index, double phase, float& value) const {
    const int leader = shapeOwner(*this, index);
    const auto shape = static_cast<ModShape>(std::clamp(
        static_cast<int>(std::lround(get(modParam(leader, ModField::shape)))), 0, static_cast<int>(ModShape::adsr)));
    if (shape == ModShape::drift)
        return false;
    if (shape == ModShape::custom) {
        value = hba::dsp::evaluate(modCurve(leader), phase);
        return true;
    }
    value = static_cast<float>(hba::dsp::laneWaveform(shape, phase, leader));
    return true;
}

hba::dsp::Curve Model::stockCurve(int index) const {
    const int leader = shapeOwner(*this, index);
    const auto shape = static_cast<ModShape>(std::clamp(
        static_cast<int>(std::lround(get(modParam(leader, ModField::shape)))), 0, static_cast<int>(ModShape::adsr)));
    using hba::dsp::Segment;
    switch (shape) {
    case ModShape::adsr:
        return hba::dsp::curves::make(
            {{0.0f, 0.0f}, {0.1f, 1.0f}, {0.3f, 0.6f}, {0.7f, 0.6f}, {0.9999f, 0.0f, 0.0f, Segment::line}});
    case ModShape::drift:
    case ModShape::custom:
        return modCurve(leader);
    default:
        return hba::ui::edit::startingCurve(shape, leader);
    }
}

bool Model::setCurveQuarters(int index, double quarters) {
    if (index < 0 || index >= kModCount || shapeOwner(*this, index) != index)
        return false;
    return setRateAndFeel(quarters, kModRateQuarters, static_cast<int>(modParam(index, ModField::rate)),
                          static_cast<int>(modParam(index, ModField::feel)));
}

} // namespace ct::ui
