// SPDX-License-Identifier: AGPL-3.0-or-later
// Torus Glide's parameters, modulation and Motion modulators as the studio kit reads them, from the core's tables
// (tg/params.h, tg/modulation.h, tg/modulators.h) and the engine's telemetry.
#include "tg/ui/model.h"

#include "tg/manifold.h"
#include "tg/pad.h"

#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

namespace tg::ui {

namespace {

// Quality names the factor it runs, as every kit product's does; Möbius has its umlaut on screen.
constexpr std::array<std::string_view, 3> kQualityLabels{"2\xc3\x97", "4\xc3\x97", "8\xc3\x97"};
constexpr std::array<std::string_view, 3> kModeLabels{"Spiral", "Copedent",
                                                      "M\xc3\xb6"
                                                      "bius"};
constexpr std::array<std::string_view, kPadProgramCount> kWorldLabels{"Spiral",
                                                                      "M\xc3\xb6"
                                                                      "bius",
                                                                      "Copedent",
                                                                      "Abyss",
                                                                      "Risset",
                                                                      "Void"};
constexpr std::array<std::string_view, 8> kPackLabels{"Phrygian Tension",
                                                      "Unison Bloom",
                                                      "Neo-Riemann PLR",
                                                      "Neuro Cluster",
                                                      "Slide Steel Dark",
                                                      "Quartal Drift",
                                                      "M\xc3\xb6"
                                                      "bius Dim7",
                                                      "M\xc3\xb6"
                                                      "bius Whole-Tone"};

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
            const ParamSpec& s = kParamSpecs[i];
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
        engrave(ParamId::detune, 10.0f, 1.0f);
        engrave(ParamId::outputDb, 6.0f, 1.0f);
        for (int m = 0; m < kModCount; ++m)
            engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
        t[static_cast<std::size_t>(ParamId::quality)].choices = kQualityLabels;
        t[static_cast<std::size_t>(ParamId::mode)].choices = kModeLabels;
        t[static_cast<std::size_t>(ParamId::padProgram)].choices = kWorldLabels;
        t[static_cast<std::size_t>(ParamId::voicingPack)].choices = kPackLabels;
        return t;
    }();
    return table;
}

std::string_view groupOf(ParamId id) {
    switch (spec(id).section) {
    case Section::spiral:
        return "Spiral";
    case Section::copedent:
        return "Chords";
    case Section::tone:
        return "Sound";
    case Section::sub:
        return "Sub";
    case Section::filter:
    case Section::drive:
        return "Shape";
    case Section::space:
        return "Space";
    case Section::envelope:
    case Section::play:
        return "Play & Output";
    case Section::motion:
        return "Motion";
    default:
        return "Play & Output";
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
    for (std::size_t i = 0; i < kParamCount; ++i)
        p.values[i] = model.get(static_cast<ParamId>(i));
    return p;
}

} // namespace

Params Model::playedParams() const {
    if (visuals().sounding) {
        Params p = Params::defaults();
        p.values = visuals().played;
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

namespace {
bool padPlays(const Params& set) { return set.flag(ParamId::padTouch) || set.flag(ParamId::padHold); }
} // namespace

Params Model::restFrom(const Params& set) const { return restOf(set, routesNow(), padPlays(set)); }

const Params& Model::restParams() const {
    const Params set = setParams(*this);
    const ModRoutes routes = routesNow();
    if (restValid_ && set.values == restSet_.values && routes == restRoutes_)
        return rest_;
    restSet_ = set;
    restRoutes_ = routes;
    rest_ = restOf(set, routes, padPlays(set));
    std::uint64_t h = 1469598103934665603ull;
    for (float v : rest_.values) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        h = (h ^ bits) * 1099511628211ull;
    }
    restKey_ = static_cast<float>(h % 1000003ull);
    restValid_ = true;
    return rest_;
}

Params Model::restOf(const Params& set, const ModRoutes& routes, bool withPad) const {
    const ModSourceValues sources = restingSources(set, 0.95, static_cast<int>(std::lround(rootMidi())));
    // The engine's order: every route, the pad's world (fully engaged, where the pad is), the ranges, then Möbius'
    // morph (an offset round the torus, not held to 0..1).
    Params rest = applySumsUnclamped(set, modSums(routes, sources));
    if (withPad)
        (void)pad::apply(static_cast<PadProgram>(set.choice(ParamId::padProgram)), 1.0,
                         std::clamp(static_cast<double>(set[ParamId::padX]), 0.0, 1.0),
                         std::clamp(static_cast<double>(set[ParamId::padY]), 0.0, 1.0), rest);
    const double morphBeforeClamp = static_cast<double>(rest[ParamId::morph]);
    clampDestinations(rest);
    if (manifold::modeOf(set) == Mode::mobius)
        rest[ParamId::morph] = static_cast<float>(mobiusMorph(set, routes, sources, morphBeforeClamp));
    for (const auto& info : kModDests) // phases shown wrapped, as the telemetry reports them
        if (info.scale == ModScale::wrap)
            rest[info.param] =
                static_cast<float>(hba::dsp::frac(static_cast<double>(rest[info.param]) / 360.0) * 360.0);
    for (int m = 0; m < kModCount; ++m) { // a swept speed plays its step
        const ParamId speed = modParam(m, ModField::speed);
        rest[speed] = static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(rest[speed])));
    }
    return rest;
}

float Model::throughRoutes(ParamId id, double target, bool wrap) const {
    return throughRoutes(setValues(), id, target, wrap);
}

float Model::throughRoutes(const Params& from, ParamId id, double target, bool wrap) const {
    const auto& p = param(static_cast<int>(id));
    Params set = from;
    const ModRoutes routes = routesNow();
    const bool pad = padPlays(set);
    const auto at = [&](double v) {
        set[id] = static_cast<float>(v);
        return static_cast<double>(restOf(set, routes, pad)[id]);
    };
    const double fLo = at(p.min), fHi = at(p.max);
    if (!(std::abs(fHi - fLo) > 1.0e-7 * std::max(1.0, std::abs(fHi))))
        return from[id]; // held: nothing stored here plays
    const double reachLo = std::min(fLo, fHi), reachHi = std::max(fLo, fHi);
    if (wrap) { // the whole turn nearest what can be reached
        double best = target, miss = 1.0e30;
        for (int k = -3; k <= 3; ++k) {
            const double t = target + k;
            const double d = t < reachLo ? reachLo - t : (t > reachHi ? t - reachHi : 0.0);
            if (d < miss - 1.0e-12) {
                miss = d;
                best = t;
            }
        }
        target = best;
    }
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

bool Model::heldByPad(ParamId id) const {
    if ((get(ParamId::padTouch) < 0.5f && get(ParamId::padHold) < 0.5f) || !modDestFor(id))
        return false;
    Params set = setValues();
    const auto& p = param(static_cast<int>(id));
    const ModRoutes routes = routesNow();
    const auto spread = [&](bool withPad) {
        set[id] = p.min;
        const double lo = restOf(set, routes, withPad)[id];
        set[id] = p.max;
        return std::abs(static_cast<double>(restOf(set, routes, withPad)[id]) - lo);
    };
    return spread(true) <= 1.0e-6 * std::max(1.0, static_cast<double>(std::abs(p.max))) && spread(false) > 1.0e-6;
}

float Model::sceneMorph(int scene) const {
    Params set = setValues();
    set[ParamId::morphAuto] = 0.0f;
    const bool mobius = manifold::modeOf(set) == Mode::mobius;
    const int segs = mobius ? kSceneCount : kSceneCount - 1;
    const double target = static_cast<double>(std::clamp(scene, 0, kSceneCount - 1)) / segs;
    return throughRoutes(set, ParamId::morph, target, mobius);
}

float Model::wiredKey() const {
    (void)restParams();
    return restKey_;
}

const hba::kit::ParamInfo& Model::param(int id) const {
    return paramTable()[static_cast<std::size_t>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1))];
}

std::string Model::format(int id, float real) const {
    const auto pid = static_cast<ParamId>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1));
    if (pid == ParamId::quality || pid == ParamId::mode || pid == ParamId::padProgram || pid == ParamId::voicingPack) {
        const auto& labels = param(id).choices;
        return std::string(labels[static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(real)), 0, static_cast<int>(labels.size()) - 1))]);
    }
    return formatValue(spec(pid), real);
}

std::optional<float> Model::parse(int id, std::string_view text) const {
    const auto pid = static_cast<ParamId>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1));
    if (pid == ParamId::quality) {
        for (std::size_t i = 0; i < kQualityLabels.size(); ++i)
            if (text == kQualityLabels[i] || (!text.empty() && text[0] == "248"[i]))
                return static_cast<float>(i);
    }
    return parseValueText(spec(pid), text);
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
    const auto& v = visuals();
    value = v.source[static_cast<std::size_t>(s)];
    return v.sounding;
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
    return {"Play & Output", "Spiral", "Chords", "Sound", "Sub", "Shape", "Space", "Motion"};
}

hba::kit::Route Model::route(int slot) const {
    const ModRoute r = modRoute(slot);
    // An empty slot shows the destination picked for it before its source, if one was.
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
    value = visuals().route[static_cast<std::size_t>(slot)];
    return visuals().sounding;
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
    if (!visuals().sounding)
        return -1.0f;
    return visuals().modPhase[modIndex(index)];
}

float Model::played(int id) {
    const auto pid = static_cast<ParamId>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1));
    if (!modDestFor(pid))
        return get(pid);
    if (visuals().sounding)
        return visuals().played[static_cast<std::size_t>(pid)];
    return restParams()[pid];
}

std::optional<hba::dsp::LaneTime> Model::curveTime(int index) const {
    if (index < 0 || index >= kModCount)
        return std::nullopt;
    if (visuals().sounding)
        return visuals().modTime[modIndex(index)];
    return modTime(setParams(*this), index);
}

bool Model::curveClock(int index, double& clock) const {
    if (!visuals().sounding || index < 0 || index >= kModCount)
        return false;
    clock = visuals().modClock[modIndex(index)];
    return true;
}

bool Model::curveSend(int index, float& value) const {
    if (!visuals().sounding || index < 0 || index >= kModCount)
        return false;
    value = visuals().modValue[modIndex(index)];
    return true;
}

float Model::curveDepth(int index) const {
    if (index < 0 || index >= kModCount || get(modParam(index, ModField::on)) < 0.5f)
        return 0.0f;
    return const_cast<Model&>(*this).played(static_cast<int>(modParam(index, ModField::depth)));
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

} // namespace tg::ui
