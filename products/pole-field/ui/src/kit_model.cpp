// SPDX-License-Identifier: AGPL-3.0-or-later
// Pole Field's parameters, modulation and Motion modulators as the studio kit reads them, from the core's tables
// (pf/params.h, pf/modulation.h, pf/modulators.h) and the engine's telemetry.
#include "pf/ui/model.h"

#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

namespace pf::ui {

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
        for (std::size_t i = 0; i < kParams.size(); ++i) {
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
        }
        const auto engrave = [&t](ParamId id, float major, float minor, float pxPerUnit = 0.0f) {
            auto& p = t[static_cast<std::size_t>(id)];
            p.major = major;
            p.minor = minor;
            p.pxPerUnit = pxPerUnit;
        };
        engrave(ParamId::freq, 12.0f, 1.0f, 3.0f);
        engrave(ParamId::fit, 90.0f, 15.0f, 1.2f);
        engrave(ParamId::inputGain, 6.0f, 1.0f);
        engrave(ParamId::outputGain, 6.0f, 1.0f);
        engrave(ParamId::ceiling, 3.0f, 0.5f);
        engrave(ParamId::envSens, 6.0f, 1.0f);
        for (int m = 0; m < kModCount; ++m)
            engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
        return t;
    }();
    return table;
}

std::string_view groupOf(ParamId id) {
    switch (spec(id).section) {
    case Section::morph:
        return "Morph";
    case Section::filter:
        return "Filter";
    case Section::drive:
        return "Drive";
    case Section::fm:
        return "FM";
    case Section::sub:
        return "Sub";
    case Section::follow:
        return "Follower";
    case Section::output:
        return "Output";
    case Section::motion:
        return "Motion";
    default:
        return "Output";
    }
}

std::size_t modIndex(int index) { return static_cast<std::size_t>(std::clamp(index, 0, kModCount - 1)); }

// The modulator whose shape a modulator plays (Follow: another's), as the shared lanes resolve it.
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
    Params p = Params::defaults();
    for (std::size_t i = 0; i < kParams.size(); ++i)
        p.values[i] = model.get(static_cast<ParamId>(i));
    return p;
}

// The MIDI sources the engine holds (the last note, the bend, the wheel, slide and pressure), as it last reported.
ModSourceValues heldMidi(const Visuals& visuals) {
    ModSourceValues held{};
    for (const ModSource source : kHeldMidiSources)
        held[static_cast<std::size_t>(source)] =
            static_cast<double>(visuals.engine.source[static_cast<std::size_t>(source)]);
    return held;
}

// What the routes play at rest from `set`: the modulators and the follower at rest, the MIDI sources where the engine
// holds them (pf::restingSources), held to the ranges, phases wrapped and speeds on their steps, as the engine
// reports them.
Params restOf(const Params& set, const ModRoutes& routes, const ModSourceValues& held) {
    Params rest = applySums(set, modSums(routes, restingSources(set, held)));
    for (const auto& info : kModDests)
        if (info.scale == ModScale::wrap)
            rest[info.param] = static_cast<float>(hba::core::displayValue(info, static_cast<double>(rest[info.param])));
    for (int m = 0; m < kModCount; ++m) {
        const ParamId speed = modParam(m, ModField::speed);
        rest[speed] = static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(rest[speed])));
    }
    return rest;
}

} // namespace

Params Model::playedParams() const {
    if (visuals().engine.active) {
        Params p = Params::defaults();
        p.values = visuals().engine.played;
        return p;
    }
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
    const ModSourceValues held = heldMidi(visuals());
    if (restValid_ && set.values == restSet_.values && routes == restRoutes_ && held == restHeld_)
        return rest_;
    restSet_ = set;
    restRoutes_ = routes;
    restHeld_ = held;
    rest_ = restOf(set, routes, held);
    std::uint64_t h = 1469598103934665603ull;
    for (float v : rest_.values) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        h = (h ^ bits) * 1099511628211ull;
    }
    restHash_ = h;
    restValid_ = true;
    return rest_;
}

float Model::throughRoutes(ParamId id, double target) const {
    const auto& p = param(static_cast<int>(id));
    Params set = setValues();
    const ModRoutes routes = routesNow();
    const ModSourceValues held = heldMidi(visuals());
    const auto at = [&](double v) {
        set[id] = static_cast<float>(v);
        return static_cast<double>(restOf(set, routes, held)[id]);
    };
    // A wrapping value (Fit) turns by what the routes add, around the circle: store the target less that turn.
    if (const auto dest = modDestFor(id); dest && modDestInfo(*dest).scale == ModScale::wrap) {
        const double span = static_cast<double>(p.max - p.min);
        const double turn = at(p.min) - static_cast<double>(p.min);
        const double stored = std::fmod(std::fmod(target - turn - static_cast<double>(p.min), span) + span, span);
        return static_cast<float>(static_cast<double>(p.min) + stored);
    }
    const double fLo = at(p.min), fHi = at(p.max);
    if (!(std::abs(fHi - fLo) > 1.0e-7 * std::max(1.0, std::abs(fHi))))
        return get(id); // held: nothing stored here plays
    const double reachLo = std::min(fLo, fHi), reachHi = std::max(fLo, fHi);
    const bool up = fHi > fLo;
    if (target <= reachLo)
        return up ? p.min : p.max;
    if (target >= reachHi)
        return up ? p.max : p.min;
    // What plays rises (or falls) with what is stored: bisect along the range, in log on a log range.
    const bool log = p.log();
    const auto toU = [log](double v) { return log ? std::log(v) : v; };
    const auto fromU = [log](double u) { return log ? std::exp(u) : u; };
    double a = toU(p.min), b = toU(p.max);
    for (int i = 0; i < 52; ++i) {
        const double m = 0.5 * (a + b);
        if ((at(fromU(m)) < target) == up)
            a = m;
        else
            b = m;
    }
    return static_cast<float>(std::clamp(fromU(0.5 * (a + b)), static_cast<double>(p.min), static_cast<double>(p.max)));
}

std::uint64_t Model::imprintKey() const {
    const ImprintData data = imprint();
    std::uint64_t h = 1469598103934665603ull;
    const auto mix = [&h](float v) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        h = (h ^ bits) * 1099511628211ull;
    };
    for (int s = 0; s < kNumImprintSlots; ++s) {
        if (!data.slotEnabled(s)) {
            mix(-1.0f);
            continue;
        }
        const auto& corner = data.slotCorner(s);
        for (const auto& st : corner.stages) {
            mix(st.poleHz);
            mix(st.poleQ);
            mix(st.zeroHz);
            mix(st.zeroQ);
        }
        mix(corner.makeupDb);
    }
    return h;
}

float Model::wiredKey() const {
    (void)restParams();
    return static_cast<float>((restHash_ ^ (imprintKey() * 31ull)) % 1000003ull);
}

const hba::kit::ParamInfo& Model::param(int id) const {
    return paramTable()[static_cast<std::size_t>(std::clamp(id, 0, kParamCount - 1))];
}

std::string Model::format(int id, float real) const {
    return formatValue(spec(static_cast<ParamId>(std::clamp(id, 0, kParamCount - 1))), real);
}

std::optional<float> Model::parse(int id, std::string_view text) const {
    return parseValueText(spec(static_cast<ParamId>(std::clamp(id, 0, kParamCount - 1))), text);
}

hba::kit::SourceInfo Model::source(int s) const {
    const auto src = static_cast<ModSource>(std::clamp(s, 0, kModSourceCount - 1));
    hba::kit::SourceInfo info;
    info.name = modSourceInfo(src).name;
    info.tag = modSourceInfo(src).tag;
    info.bipolar = modSourceInfo(src).bipolar;
    const int k = s - static_cast<int>(ModSource::macro1);
    info.macro = k >= 0 && k < kMacroCount ? k : -1;
    return info;
}

bool Model::sourceLevel(int s, float& value) const {
    if (s <= 0 || s >= kModSourceCount || isMacro(s))
        return false;
    value = visuals().engine.source[static_cast<std::size_t>(s)];
    return visuals().engine.active;
}

float Model::reach(int param) const {
    const auto dest = modDestFor(static_cast<ParamId>(param));
    if (!dest)
        return 0.0f;
    const auto& info = modDestInfo(*dest);
    const auto& s = spec(info.param);
    const double span = info.scale == ModScale::octaves
                            ? std::log2(static_cast<double>(s.max) / static_cast<double>(s.min))
                            : static_cast<double>(s.max - s.min);
    return span > 0.0 ? std::max(1.0e-6f, static_cast<float>(info.reach / span)) : 1.0e-6f;
}

std::optional<float> Model::moved(int param, float base, float sum) const {
    const auto dest = modDestFor(static_cast<ParamId>(param));
    if (!dest)
        return std::nullopt;
    return static_cast<float>(
        hba::core::applyModulation(modDestInfo(*dest), static_cast<double>(base), static_cast<double>(sum)));
}

std::string_view Model::destGroup(int param) const { return groupOf(static_cast<ParamId>(param)); }

std::vector<std::string> Model::destGroupOrder() const {
    return {"Morph", "Filter", "Drive", "FM", "Sub", "Follower", "Output", "Motion"};
}

hba::kit::Route Model::route(int slot) const {
    const ModRoute r = modRoute(slot);
    if (r.source == ModSource::off && r.dest == ModDest{})
        return {hba::kit::kNoSource, -1, r.amount, r.map};
    return {static_cast<int>(r.source), static_cast<int>(modDestInfo(r.dest).param), r.amount, r.map};
}

void Model::setRoute(int slot, const hba::kit::Route& route) {
    const auto dest = route.dest >= 0 ? modDestFor(static_cast<ParamId>(route.dest)) : std::nullopt;
    if (route.source == hba::kit::kNoSource && !dest) {
        setModRoute(slot, ModRoute{});
        return;
    }
    if (!dest)
        return;
    setModRoute(slot, ModRoute{static_cast<ModSource>(route.source), *dest, route.amount, route.map});
}

bool Model::routeLevel(int slot, float& value) const {
    if (slot < 0 || slot >= kModSlotCount)
        return false;
    value = visuals().engine.route[static_cast<std::size_t>(slot)];
    return visuals().engine.active;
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
    if (!visuals().engine.active)
        return -1.0f;
    return visuals().engine.modPhase[modIndex(index)];
}

float Model::played(int id) {
    const auto pid = static_cast<ParamId>(std::clamp(id, 0, kParamCount - 1));
    if (!modDestFor(pid))
        return get(pid);
    if (visuals().engine.active)
        return visuals().engine.played[static_cast<std::size_t>(pid)];
    return restParams()[pid];
}

std::optional<hba::dsp::LaneTime> Model::curveTime(int index) const {
    if (index < 0 || index >= kModCount)
        return std::nullopt;
    if (visuals().engine.active)
        return visuals().engine.modTime[modIndex(index)];
    return modTime(restParams(), index);
}

bool Model::curveClock(int index, double& clock) const {
    if (!visuals().engine.active || index < 0 || index >= kModCount)
        return false;
    clock = visuals().engine.modClock[modIndex(index)];
    return true;
}

bool Model::curveSend(int index, float& value) const {
    if (!visuals().engine.active || index < 0 || index >= kModCount)
        return false;
    value = visuals().engine.modValue[modIndex(index)];
    return true;
}

float Model::curveDepth(int index) const {
    if (index < 0 || index >= kModCount || get(modParam(index, ModField::on)) < 0.5f)
        return 0.0f;
    auto& self = const_cast<Model&>(*this);
    // What the modulator sends at the top of its shape: its depth times Motion.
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
    if (index < 0 || index >= kModCount || !(quarters > 0.0) || shapeOwner(*this, index) != index)
        return false;
    for (int feel = 0; feel < static_cast<int>(hba::dsp::kLaneFeelFactors.size()); ++feel) {
        for (std::size_t i = 0; i < kModRateQuarters.size(); ++i) {
            if (std::abs(kModRateQuarters[i] * hba::dsp::kLaneFeelFactors[static_cast<std::size_t>(feel)] - quarters) >
                1.0e-9)
                continue;
            for (const auto [id, value] : {std::pair{modParam(index, ModField::rate), static_cast<float>(i)},
                                           std::pair{modParam(index, ModField::feel), static_cast<float>(feel)}}) {
                if (get(id) == value)
                    continue;
                beginJoined(id);
                set(id, value);
                end(id);
            }
            return true;
        }
    }
    return false;
}

} // namespace pf::ui
