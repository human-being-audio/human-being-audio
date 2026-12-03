// SPDX-License-Identifier: GPL-3.0-or-later
// Livecut Redux's parameters, modulation and Motion modulators as the studio kit reads them, from the core's tables
// (lc/params.h, lc/modulation.h, lc/modulators.h) and the engine's telemetry.
#include "lc/ui/model.h"

#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

namespace lc::ui {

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
        // Whole numbers tick (and so snap) at every whole number.
        for (const auto& s : kParamSpecs)
            if (s.integer) {
                const float span = s.max - s.min;
                engrave(s.id, span > 40.0f ? 100.0f : (span > 12.0f ? 4.0f : 1.0f), 1.0f);
            }
        engrave(ParamId::seed, 100.0f, 10.0f);
        engrave(ParamId::output, 6.0f, 1.0f);
        engrave(ParamId::pitchMin, 1200.0f, 100.0f);
        engrave(ParamId::pitchMax, 1200.0f, 100.0f);
        engrave(ParamId::rollPitch, 600.0f, 100.0f);
        engrave(ParamId::subAnchor, 40.0f, 10.0f);
        for (int m = 0; m < kModCount; ++m)
            engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
        return t;
    }();
    return table;
}

std::string_view groupOf(ParamId id) {
    switch (spec(id).section) {
    case Section::phrase:
        return "Phrase";
    case Section::cutProc11:
        return "CutProc11";
    case Section::warpCut:
        return "WarpCut";
    case Section::sqPusher:
        return "SQPusher";
    case Section::bounce:
        return "Bounce";
    case Section::rush:
        return "Rush";
    case Section::loops:
        return "Loops";
    case Section::shape:
        return "Shape";
    case Section::glitch:
        return "Glitch";
    case Section::impact:
        return "Impact";
    case Section::texture:
        return "Texture";
    case Section::resonance:
        return "Resonance";
    case Section::motion:
        return "Motion";
    case Section::output:
    case Section::macro:
        break;
    }
    return "Output";
}

std::size_t modIndex(int index) { return static_cast<std::size_t>(std::clamp(index, 0, kModCount - 1)); }

ModShape shapeOf(const Model& model, int index) {
    return static_cast<ModShape>(std::clamp(static_cast<int>(std::lround(model.get(modParam(index, ModField::shape)))),
                                            0, static_cast<int>(ModShape::adsr)));
}

} // namespace

Params Model::setValues() const {
    Params p = Params::defaults();
    for (std::size_t i = 0; i < kParamCount; ++i)
        p.values[i] = get(static_cast<ParamId>(i));
    return p;
}

ModRoutes Model::routesNow() const {
    ModRoutes routes{};
    for (int slot = 0; slot < kModSlotCount; ++slot)
        routes[static_cast<std::size_t>(slot)] = modRoute(slot);
    return routes;
}

ModCurves Model::curvesNow() const {
    ModCurves curves{};
    for (int m = 0; m < kModCount; ++m)
        curves[static_cast<std::size_t>(m)] = modCurve(m);
    return curves;
}

Params Model::playedParams() const {
    if (visuals().cutting) {
        Params p = Params::defaults();
        p.values = visuals().played;
        return p;
    }
    return restParams();
}

const Params& Model::restParams() const {
    const Params set = setValues();
    const ModRoutes routes = routesNow();
    if (restValid_ && set == restSet_ && routes == restRoutes_)
        return rest_;
    restSet_ = set;
    restRoutes_ = routes;
    rest_ = applySums(set, modSums(routes, restingSources(set)));
    for (int m = 0; m < kModCount; ++m) { // a swept speed plays its step
        const ParamId speed = modParam(m, ModField::speed);
        rest_[speed] = static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(rest_[speed])));
    }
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

float Model::wiredKey() const {
    (void)restParams();
    return restKey_;
}

const hba::kit::ParamInfo& Model::param(int id) const {
    return paramTable()[static_cast<std::size_t>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1))];
}

std::string Model::format(int id, float real) const {
    const auto pid = static_cast<ParamId>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1));
    return formatValue(spec(pid), real);
}

std::optional<float> Model::parse(int id, std::string_view text) const {
    const auto pid = static_cast<ParamId>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1));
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
    value = v.sources[static_cast<std::size_t>(s)];
    return v.cutting;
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
    return {"Phrase", "CutProc11", "WarpCut", "SQPusher", "Bounce",    "Rush",   "Loops",
            "Shape",  "Glitch",    "Impact",  "Texture",  "Resonance", "Output", "Motion"};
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
    value = visuals().sends[static_cast<std::size_t>(slot)];
    return visuals().cutting;
}

bool Model::curvePlayed(int index) const { return shapeOf(*this, index) == ModShape::custom; }

void Model::playCurve(int index) {
    if (curvePlayed(index))
        return;
    const ParamId id = modParam(index, ModField::shape);
    beginJoined(id);
    set(id, static_cast<float>(ModShape::custom));
    end(id);
}

float Model::curvePhase(int index) const {
    if (!visuals().cutting)
        return -1.0f;
    return visuals().modPhase[modIndex(index)];
}

float Model::played(int id) {
    const auto pid = static_cast<ParamId>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1));
    if (!modDestFor(pid))
        return get(pid);
    if (visuals().cutting)
        return visuals().played[static_cast<std::size_t>(pid)];
    return restParams()[pid];
}

std::optional<hba::dsp::LaneTime> Model::curveTime(int index) const {
    if (index < 0 || index >= kModCount)
        return std::nullopt;
    if (visuals().cutting)
        return modTime(visuals().mods, index);
    return modTime(liveModConfigs(setValues(), routesNow(), restingSources(setValues())), index);
}

bool Model::curveClock(int index, double& clock) const {
    if (!visuals().cutting || index < 0 || index >= kModCount)
        return false;
    clock = visuals().modClock[modIndex(index)];
    return true;
}

bool Model::curveSend(int index, float& value) const {
    if (!visuals().cutting || index < 0 || index >= kModCount)
        return false;
    value = visuals().modSend[modIndex(index)];
    return true;
}

float Model::curveDepth(int index) const {
    if (index < 0 || index >= kModCount || get(modParam(index, ModField::on)) < 0.5f)
        return 0.0f;
    return const_cast<Model&>(*this).played(static_cast<int>(modParam(index, ModField::depth)));
}

std::string Model::stockName(int index) const {
    return std::string(choices::modShape[static_cast<std::size_t>(shapeOf(*this, index))]);
}

bool Model::stockValue(int index, double phase, float& value) const {
    const auto shape = shapeOf(*this, index);
    if (shape == ModShape::drift)
        return false;
    if (shape == ModShape::custom) {
        value = hba::dsp::evaluate(modCurve(index), phase);
        return true;
    }
    value = static_cast<float>(hba::dsp::laneWaveform(shape, phase, index));
    return true;
}

hba::dsp::Curve Model::stockCurve(int index) const {
    const auto shape = shapeOf(*this, index);
    using hba::dsp::Segment;
    switch (shape) {
    case ModShape::adsr:
        return hba::dsp::curves::make(
            {{0.0f, 0.0f}, {0.1f, 1.0f}, {0.3f, 0.6f}, {0.7f, 0.6f}, {0.9999f, 0.0f, 0.0f, Segment::line}});
    case ModShape::drift:
    case ModShape::custom:
        return modCurve(index);
    default:
        return hba::ui::edit::startingCurve(shape, index);
    }
}

bool Model::setCurveQuarters(int index, double quarters) {
    if (index < 0 || index >= kModCount || !(quarters > 0.0))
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

} // namespace lc::ui
