// SPDX-License-Identifier: AGPL-3.0-or-later
// Studio kit Model forwarding for Bench: parameter table, engraving ticks,
// modulation destinations, grouped menus, and shared musical-time motion timing.
#include "bn/ui/model.h"

#include "bn/modulators.h"

#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace bn::ui {

namespace {

std::string_view unitText(Unit unit) {
    switch (unit) {
    case Unit::percent:
        return "%";
    case Unit::ms:
        return "ms";
    case Unit::degrees:
        return "\xc2\xb0";
    case Unit::dB:
        return "dB";
    case Unit::hz:
        return "Hz";
    case Unit::semitones:
        return "st";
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
        }
        const auto engrave = [&t](ParamId id, float major, float minor, float pxPerUnit = 0.0f) {
            auto& p = t[static_cast<std::size_t>(id)];
            p.major = major;
            p.minor = minor;
            p.pxPerUnit = pxPerUnit;
        };
        engrave(ParamId::toneTilt, 6.0f, 1.0f);
        engrave(ParamId::outputGain, 6.0f, 1.0f);
        engrave(ParamId::laneAGain, 6.0f, 1.0f);
        engrave(ParamId::laneBGain, 6.0f, 1.0f);
        engrave(ParamId::laneCGain, 6.0f, 1.0f);
        engrave(ParamId::ceiling, 3.0f, 0.5f);
        for (int m = 0; m < kModCount; ++m)
            engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
        return t;
    }();
    return table;
}

std::string_view groupOf(ParamId id) {
    switch (id) {
    case ParamId::splitFocus:
    case ParamId::splitLowHz:
    case ParamId::splitHighHz:
    case ParamId::perfX:
    case ParamId::perfY:
    case ParamId::busFeedback:
    case ParamId::curveDrive:
        return "Split & LUT";
    case ParamId::laneAAmt1:
    case ParamId::laneATone1:
    case ParamId::laneAChar1:
    case ParamId::laneAAmt2:
    case ParamId::laneATone2:
    case ParamId::laneAChar2:
    case ParamId::laneAGain:
    case ParamId::laneAWidth:
        return "Lane A";
    case ParamId::laneBAmt1:
    case ParamId::laneBTone1:
    case ParamId::laneBChar1:
    case ParamId::laneBAmt2:
    case ParamId::laneBTone2:
    case ParamId::laneBChar2:
    case ParamId::laneBGain:
    case ParamId::laneBWidth:
        return "Lane B";
    case ParamId::laneCAmt1:
    case ParamId::laneCTone1:
    case ParamId::laneCChar1:
    case ParamId::laneCAmt2:
    case ParamId::laneCTone2:
    case ParamId::laneCChar2:
    case ParamId::laneCGain:
    case ParamId::laneCWidth:
        return "Lane C";
    case ParamId::filterHz:
    case ParamId::filterRes:
    case ParamId::toneTilt:
    case ParamId::subSplit:
    case ParamId::width:
    case ParamId::mix:
    case ParamId::outputGain:
        return "Master";
    default:
        return "Motion";
    }
}

std::string_view tagOf(ModSource s) {
    static constexpr std::array<std::string_view, kModSourceCount> kTags{
        "Off", "Mod 1", "Mod 2", "Mod 3", "Mod 4", "Mod 5", "Mod 6", "Env A", "Env B", "Env C", "Cent", "Flux",
        "Whl", "Prs",   "Note",  "M1",    "M2",    "M3",    "M4",    "M5",    "M6",    "M7",    "M8"};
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
    return source;
}

Params readParams(const Model& model) {
    Params p = Params::defaults();
    for (std::size_t i = 0; i < kParamCount; ++i)
        p.values[i] = model.get(static_cast<ParamId>(i));
    return p;
}

} // namespace

const hba::kit::ParamInfo& Model::param(int id) const {
    return paramTable()[static_cast<std::size_t>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1))];
}

std::string Model::format(int id, float real) const {
    return formatValue(spec(static_cast<ParamId>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1))), real);
}

std::optional<float> Model::parse(int id, std::string_view text) const {
    return parseValueText(spec(static_cast<ParamId>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1))), text);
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
    value = v.sourceValues[static_cast<std::size_t>(s)];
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
    return static_cast<float>(applyMod(*dest, static_cast<double>(base), static_cast<double>(sum)));
}

std::string_view Model::destGroup(int param) const { return groupOf(static_cast<ParamId>(param)); }

std::vector<std::string> Model::destGroupOrder() const {
    return {"Split & LUT", "Lane A", "Lane B", "Lane C", "Master", "Motion"};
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
    value = v.routeLevels[static_cast<std::size_t>(slot)];
    return v.sounding;
}

bool Model::sounding() const { return const_cast<Model&>(*this).visuals().sounding; }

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
    if (!v.sounding)
        return -1.0f;
    return v.modPhases[modIndex(index)];
}

float Model::played(int id) {
    const auto pid = static_cast<ParamId>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1));
    const auto& v = visuals();
    const auto dest = modDestFor(pid);
    float value = (v.sounding && dest) ? v.playedDests[static_cast<std::size_t>(*dest)] : get(pid);
    for (int m = 0; m < kModCount; ++m) {
        if (pid == modParam(m, ModField::speed))
            return static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(value)));
    }
    return value;
}

std::optional<hba::dsp::LaneTime> Model::curveTime(int index) const {
    if (index < 0 || index >= kModCount)
        return std::nullopt;
    const auto& v = const_cast<Model&>(*this).visuals();
    if (v.sounding)
        return v.modTimes[static_cast<std::size_t>(index)];
    return modTime(readParams(*this), index);
}

bool Model::curveClock(int index, double& clock) const {
    const auto& v = const_cast<Model&>(*this).visuals();
    if (!v.sounding || index < 0 || index >= kModCount)
        return false;
    clock = v.modClocks[static_cast<std::size_t>(index)];
    return true;
}

bool Model::curveSend(int index, float& value) const {
    const auto& v = const_cast<Model&>(*this).visuals();
    if (!v.sounding || index < 0 || index >= kModCount)
        return false;
    value = v.sourceValues[static_cast<std::size_t>(modulatorSource(index))];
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
                                    static_cast<int>(kModShapeChoices.size()) - 1);
    return std::string(kModShapeChoices[static_cast<std::size_t>(shapeIdx)]);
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

} // namespace bn::ui
