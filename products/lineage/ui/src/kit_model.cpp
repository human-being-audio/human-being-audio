// SPDX-License-Identifier: AGPL-3.0-or-later
// Studio kit Model forwarding for Lineage 2.0: parameter table, engraving ticks,
// modulation destinations, grouped menus, and shared motion timing.
#include "ln/ui/model.h"

#include "ln/modulators.h"

#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace ln::ui {

namespace {

std::string_view unitText(Unit unit) {
    switch (unit) {
    case Unit::percent:
        return "%";
    case Unit::ms:
        return "ms";
    case Unit::cents:
        return "ct";
    case Unit::degrees:
        return "\xc2\xb0";
    case Unit::dB:
        return "dB";
    case Unit::hz:
        return "Hz";
    case Unit::semitones:
        return "st";
    case Unit::multiplier:
        return "\xc3\x97";
    default:
        return {};
    }
}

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
            p.unit = unitText(s.unit);
            p.choices = s.choices;
            p.mutate = s.mutate;
        }
        const auto engrave = [&t](ParamId id, float major, float minor, float pxPerUnit = 0.0f) {
            auto& p = t[static_cast<std::size_t>(id)];
            p.major = major;
            p.minor = minor;
            p.pxPerUnit = pxPerUnit;
        };
        engrave(ParamId::strataPitch, 12.0f, 1.0f, 8.0f);
        engrave(ParamId::strataFine, 50.0f, 10.0f);
        engrave(ParamId::grainStretch, 1.0f, 0.25f);
        engrave(ParamId::detune, 20.0f, 5.0f);
        engrave(ParamId::outputGain, 6.0f, 1.0f);
        engrave(ParamId::ceiling, 3.0f, 0.5f);
        engrave(ParamId::subPhase, 90.0f, 15.0f, 1.2f);
        for (int m = 0; m < kModCount; ++m)
            engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
        return t;
    }();
    return table;
}

std::string_view groupOf(ParamId id) {
    switch (id) {
    case ParamId::unison:
    case ParamId::detune:
    case ParamId::tone:
        return "Core";
    case ParamId::filt1Hz:
    case ParamId::filt1Res:
    case ParamId::filt1Keytrack:
        return "Filter 1";
    case ParamId::drive:
    case ParamId::asym:
        return "Drive";
    case ParamId::filt2Hz:
    case ParamId::filt2Res:
        return "Filter 2";
    case ParamId::genMix:
    case ParamId::strataPos:
    case ParamId::strataSpan:
    case ParamId::strataPitch:
    case ParamId::strataFine:
    case ParamId::strataFade:
    case ParamId::strataSplit:
    case ParamId::postDrive:
    case ParamId::postTone:
        return "Strata";
    case ParamId::grainLen:
    case ParamId::grainOverlap:
    case ParamId::grainStretch:
    case ParamId::grainShape:
    case ParamId::grainSpray:
    case ParamId::grainReverse:
    case ParamId::grainSpread:
        return "Grain";
    case ParamId::subLevel:
    case ParamId::subWarmth:
    case ParamId::subSplit:
    case ParamId::subPhase:
        return "Sub";
    case ParamId::disperse:
    case ParamId::density:
    case ParamId::width:
    case ParamId::outputGain:
    case ParamId::glide:
    case ParamId::attack:
    case ParamId::decay:
    case ParamId::sustain:
    case ParamId::release:
    case ParamId::ampVelocity:
        return "Space & Amp";
    default:
        return "Motion";
    }
}

std::string_view tagOf(ModSource s) {
    static constexpr std::array<std::string_view, kModSourceCount> kTags{
        "Off",   "Mod 1", "Mod 2", "Mod 3", "Mod 4", "Mod 5", "Mod 6", "Vel", "Note", "Wheel", "Press",
        "Slide", "Rand",  "M1",    "M2",    "M3",    "M4",    "M5",    "M6",  "M7",   "M8"};
    return kTags[std::min(static_cast<std::size_t>(s), kTags.size() - 1)];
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

ModConfigs readModConfigs(const Model& model) {
    ModConfigs mods{};
    for (int i = 0; i < kModCount; ++i) {
        auto& cfg = mods[static_cast<std::size_t>(i)];
        const auto ch = [&model, i](ModField f) { return static_cast<int>(std::lround(model.get(modParam(i, f)))); };
        cfg.on = model.get(modParam(i, ModField::on)) >= 0.5f;
        cfg.rateIndex = ch(ModField::rate);
        cfg.phaseDeg = static_cast<double>(model.get(modParam(i, ModField::phase)));
        cfg.depth = static_cast<double>(model.get(modParam(i, ModField::depth)));
        cfg.shape = std::clamp(ch(ModField::shape), 0, static_cast<int>(ModShape::adsr));
        cfg.follow = ch(ModField::follow);
        cfg.ratioIndex = ch(ModField::ratio);
        cfg.mode = static_cast<ModMode>(std::clamp(ch(ModField::mode), 0, static_cast<int>(ModMode::freeRetrig)));
        cfg.hz = static_cast<double>(model.get(modParam(i, ModField::hz)));
        cfg.sustain = static_cast<double>(model.get(modParam(i, ModField::sustain)));
        cfg.loop = model.get(modParam(i, ModField::loop)) >= 0.5f;
        cfg.rates = kModRateQuarters;
        cfg.feel = std::clamp(ch(ModField::feel), 0, static_cast<int>(hba::dsp::kLaneFeelFactors.size()) - 1);
        cfg.speed = static_cast<double>(model.get(modParam(i, ModField::speed)));
        cfg.swing = static_cast<double>(model.get(modParam(i, ModField::swing)));
    }
    return mods;
}

} // namespace

const hba::kit::ParamInfo& Model::param(int id) const {
    return paramTable()[static_cast<std::size_t>(std::clamp(id, 0, kParamCount - 1))];
}

std::string Model::format(int id, float real) const { return formatValue(spec(static_cast<ParamId>(id)), real); }

std::optional<float> Model::parse(int id, std::string_view text) const {
    return parseValueText(spec(static_cast<ParamId>(id)), text);
}

hba::kit::SourceInfo Model::source(int s) const {
    const auto src = static_cast<ModSource>(std::clamp(s, 0, kModSourceCount - 1));
    hba::kit::SourceInfo info;
    info.name = modSourceInfo(src).name;
    info.tag = tagOf(src);
    info.bipolar = modSourceInfo(src).bipolar;
    const int k = s - static_cast<int>(ModSource::macro1);
    info.macro = k >= 0 && k < kMacroCount ? k : -1;
    return info;
}

bool Model::sourceLevel(int s, float& value) const {
    if (s <= 0 || s >= kModSourceCount || isMacro(s))
        return false;
    const auto& v = const_cast<Model&>(*this).visuals();
    value = v.mod.source[static_cast<std::size_t>(s)];
    return v.gate;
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
    return static_cast<float>(applyModulation(modDestInfo(*dest), static_cast<double>(base), static_cast<double>(sum)));
}

std::string_view Model::destGroup(int param) const { return groupOf(static_cast<ParamId>(param)); }

std::vector<std::string> Model::destGroupOrder() const {
    return {"Core", "Filter 1", "Drive", "Filter 2", "Strata", "Grain", "Sub", "Space & Amp", "Motion"};
}

hba::kit::Route Model::route(int slot) const {
    const ModRoute r = modRoute(slot);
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
    const auto& v = const_cast<Model&>(*this).visuals();
    if (slot < 0 || slot >= kModSlotCount)
        return false;
    value = v.mod.route[static_cast<std::size_t>(slot)];
    return v.gate;
}

bool Model::sounding() const { return const_cast<Model&>(*this).visuals().gate; }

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
    const auto& v = const_cast<Model&>(*this).visuals();
    if (!v.gate)
        return -1.0f;
    return v.mod.modPhase[modIndex(index)];
}

float Model::played(int id) {
    const auto& v = visuals();
    const float value = v.gate ? v.mod.effective[static_cast<std::size_t>(id)] : get(id);
    for (int m = 0; m < kModCount; ++m) {
        if (id == static_cast<int>(modParam(m, ModField::speed)))
            return static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(value)));
    }
    return value;
}

std::optional<hba::dsp::LaneTime> Model::curveTime(int index) const {
    if (index < 0 || index >= kModCount)
        return std::nullopt;
    const auto& v = const_cast<Model&>(*this).visuals();
    if (v.gate)
        return v.mod.modTime[modIndex(index)];
    return hba::dsp::resolveLaneTime(readModConfigs(*this), index);
}

bool Model::curveClock(int index, double& clock) const {
    const auto& v = const_cast<Model&>(*this).visuals();
    if (!v.gate || index < 0 || index >= kModCount)
        return false;
    clock = v.mod.modClock[modIndex(index)];
    return true;
}

bool Model::curveSend(int index, float& value) const {
    const auto& v = const_cast<Model&>(*this).visuals();
    if (!v.gate || index < 0 || index >= kModCount)
        return false;
    value = v.mod.modValue[modIndex(index)];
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
    const int shapeIdx = std::clamp(static_cast<int>(std::lround(get(modParam(leader, ModField::shape)))), 0,
                                    static_cast<int>(ModShape::adsr));
    return std::string(choices::modShape[static_cast<std::size_t>(shapeIdx)]);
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
    value = static_cast<float>(modShapeValue(shape, phase, leader));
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

} // namespace ln::ui
