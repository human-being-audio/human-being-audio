// The studio kit's view of Tract Form: its parameter table, modulation sources and routes, macros
// and modulator curves.
#include "tf/ui/model.h"

#include "tf/modulators.h"
#include "tf/param_help.h"

#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace tf::ui {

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
            p.description = hba::core::describe(kParamHelp, s.key);
            p.mutate = s.mutate;
        }
        const auto engrave = [&t](ParamId id, float major, float minor, float pxPerUnit = 0.0f) {
            auto& p = t[static_cast<std::size_t>(id)];
            p.major = major;
            p.minor = minor;
            p.pxPerUnit = pxPerUnit;
        };
        engrave(ParamId::tractShift, 12.0f, 1.0f, 9.0f); // octaves of semitones
        engrave(ParamId::punchAmt, 12.0f, 1.0f, 9.0f);
        engrave(ParamId::aDetune, 25.0f, 5.0f);
        engrave(ParamId::bDetune, 25.0f, 5.0f);
        engrave(ParamId::midGain, 6.0f, 1.0f);
        engrave(ParamId::sideGain, 6.0f, 1.0f);
        engrave(ParamId::ceiling, 3.0f, 0.5f);
        engrave(ParamId::crossFm, 0.5f, 0.25f);
        engrave(ParamId::glideCurve, 0.5f, 0.25f);
        engrave(ParamId::fEnvCutoff, 0.5f, 0.25f);
        engrave(ParamId::fEnvTract, 0.5f, 0.25f);
        for (ParamId id : {ParamId::aPhase, ParamId::bPhase, ParamId::fit})
            engrave(id, 90.0f, 15.0f, 1.2f);
        return t;
    }();
    return table;
}

// Sections of the instrument, for grouped menus.
std::string_view groupOf(ParamId id) {
    switch (id) {
    case ParamId::coupling:
    case ParamId::aDetune:
    case ParamId::bDetune:
    case ParamId::aRatio:
    case ParamId::bRatio:
    case ParamId::aPhase:
    case ParamId::bPhase:
    case ParamId::aPm:
    case ParamId::bPm:
    case ParamId::aShape:
    case ParamId::bShape:
    case ParamId::oscBalance:
    case ParamId::spread:
    case ParamId::fbAmount:
    case ParamId::beat:
    case ParamId::punchAmt:
    case ParamId::punchMs:
    case ParamId::reeseCross:
    case ParamId::crossFm:
    case ParamId::drift:
        return "Voices";
    case ParamId::glide:
    case ParamId::glideCurve:
    case ParamId::ampAttack:
    case ParamId::ampDecay:
    case ParamId::ampSustain:
    case ParamId::ampRelease:
    case ParamId::ampVelocity:
    case ParamId::fEnvAttack:
    case ParamId::fEnvDecay:
    case ParamId::fEnvSustain:
    case ParamId::fEnvRelease:
    case ParamId::fEnvCutoff:
    case ParamId::fEnvTract:
    case ParamId::fEnvVel:
        return "Play";
    case ParamId::tract:
    case ParamId::vowelA:
    case ParamId::vowelB:
    case ParamId::morphX:
    case ParamId::morphY:
    case ParamId::tractShift:
    case ParamId::tractQ:
    case ParamId::unvoiced:
        return "Tract";
    case ParamId::warp:
    case ParamId::drive:
    case ParamId::asym:
    case ParamId::weight:
        return "Fold";
    case ParamId::cutoff:
    case ParamId::filterKeytrack:
    case ParamId::filterRes:
    case ParamId::filterDrive:
    case ParamId::filter2Cutoff:
    case ParamId::filter2Res:
    case ParamId::filterMix:
        return "Filter";
    case ParamId::sculpt:
    case ParamId::sculptDepth:
    case ParamId::sculptSpread:
    case ParamId::sculptRes:
    case ParamId::chorus:
    case ParamId::chorusRate:
    case ParamId::air:
        return "Sculpt";
    case ParamId::subSplit:
    case ParamId::fit:
    case ParamId::subWarmth:
    case ParamId::subLevel:
    case ParamId::subFuse:
    case ParamId::growlLevel:
    case ParamId::xover:
        return "Sub";
    case ParamId::width:
    case ParamId::midGain:
    case ParamId::sideGain:
    case ParamId::squash:
    case ParamId::ceiling:
        return "Output";
    default:
        return "Movement";
    }
}

std::string_view tagOf(ModSource s) {
    static constexpr std::array<std::string_view, kModSourceCount> kTags{
        "Off",   "Mod 1", "Mod 2", "Mod 3", "Mod 4", "Mod 5", "Mod 6", "Env 2", "Pad X", "Pad Y", "Vel", "Note",
        "Wheel", "Press", "Slide", "Rand",  "M1",    "M2",    "M3",    "M4",    "M5",    "M6",    "M7",  "M8"};
    return kTags[std::min(static_cast<std::size_t>(s), kTags.size() - 1)];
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
    const auto& v = const_cast<Model&>(*this).visuals(); // reading the latest snapshot changes nothing
    value = v.mod.source[static_cast<std::size_t>(s)];
    return v.gate;
}

// How far a full-depth route moves a control, as a share of its whole range.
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

// Reach bars end where the engine takes the value: Tract Form's octave destinations sit on power-skewed
// rails, so a share of the range in octaves is not a share of the rail.
std::optional<float> Model::moved(int param, float base, float sum) const {
    const auto dest = modDestFor(static_cast<ParamId>(param));
    if (!dest)
        return std::nullopt;
    // Unwrapped (a phase pushed past 360 degrees stays past it), so the rail clamps the bar at its end.
    return static_cast<float>(applyModulation(modDestInfo(*dest), static_cast<double>(base), static_cast<double>(sum)));
}

std::string_view Model::destGroup(int param) const { return groupOf(static_cast<ParamId>(param)); }

std::vector<std::string> Model::destGroupOrder() const {
    return {"Play", "Voices", "Tract", "Fold", "Filter", "Sculpt", "Sub", "Output", "Movement"};
}

hba::kit::Route Model::route(int slot) const {
    const ModRoute r = modRoute(slot);
    return {static_cast<int>(r.source), static_cast<int>(modDestInfo(r.dest).param), r.amount, r.map,
            static_cast<int>(r.via)};
}

void Model::setRoute(int slot, const hba::kit::Route& route) {
    const auto dest = route.dest >= 0 ? modDestFor(static_cast<ParamId>(route.dest)) : std::nullopt;
    if (route.source == hba::kit::kNoSource && !dest) {
        setModRoute(slot, ModRoute{});
        return;
    }
    if (!dest)
        return;
    const auto via = route.via > 0 && route.via < kModSourceCount ? static_cast<ModSource>(route.via) : ModSource::off;
    setModRoute(slot, ModRoute{static_cast<ModSource>(route.source), *dest, route.amount, route.map, via});
}

bool Model::routeLevel(int slot, float& value) const {
    const auto& v = const_cast<Model&>(*this).visuals();
    if (slot < 0 || slot >= kModSlotCount)
        return false;
    value = v.mod.route[static_cast<std::size_t>(slot)];
    return v.gate;
}

bool Model::sounding() const { return const_cast<Model&>(*this).visuals().gate; }

namespace {
Params currentParams(const Model& model) {
    Params p;
    for (int i = 0; i < kParamCount; ++i)
        p.values[static_cast<std::size_t>(i)] = model.get(static_cast<ParamId>(i));
    return p;
}
std::size_t modIndex(int index) { return static_cast<std::size_t>(std::clamp(index, 0, kModCount - 1)); }
// The modulator whose shape `index` plays: itself, or the leader it follows.
int shapeOwner(const Model& model, int index) { return modLeader(currentParams(model), index); }
} // namespace

hba::dsp::Curve Model::curve(int index) const { return modCurve(shapeOwner(*this, index)); }
void Model::setCurve(int index, const hba::dsp::Curve& c) { setModCurve(shapeOwner(*this, index), c); }

bool Model::curvePlayed(int index) const {
    return static_cast<int>(std::lround(get(modParam(shapeOwner(*this, index), ModField::shape)))) ==
           static_cast<int>(ModShape::custom);
}

// Switches the modulator (its leader, when it follows one) to its drawn curve inside the edit already begun,
// so one Undo takes back both.
void Model::playCurve(int index) {
    if (curvePlayed(index))
        return;
    const ParamId id = modParam(shapeOwner(*this, index), ModField::shape);
    beginJoined(id);
    set(id, static_cast<float>(ModShape::custom));
    end(id);
}

// The modulators keep their clocks while nothing plays (so a note lands in phase), but with no note
// there is nothing to show: no playhead, and every control where it is set. That also keeps a silent
// editor from repainting every frame.
float Model::curvePhase(int index) const {
    const auto& v = const_cast<Model&>(*this).visuals();
    if (!v.gate)
        return -1.0f;
    return v.mod.modPhase[static_cast<std::size_t>(std::clamp(index, 0, kModCount - 1))];
}

float Model::played(int id) {
    const auto& v = visuals();
    const float value = v.gate ? v.mod.effective[static_cast<std::size_t>(id)] : get(id);
    // A speed plays the step nearest what the routes make of it: the dot sits on the step heard.
    for (int m = 0; m < kModCount; ++m) {
        if (id == static_cast<int>(modParam(m, ModField::speed)))
            return static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(value)));
    }
    return value;
}

// While a note sounds, the time as the engine played it this period (routes moving its speed and swing
// included); silent, the time the controls set.
std::optional<hba::dsp::LaneTime> Model::curveTime(int index) const {
    if (index < 0 || index >= kModCount)
        return std::nullopt;
    const auto& v = const_cast<Model&>(*this).visuals();
    if (v.gate)
        return v.mod.modTime[modIndex(index)];
    return modTime(currentParams(*this), index);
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

// What it can send at most: its depth, scaled by Motion, as the engine sends it (played values while a note
// sounds).
float Model::curveDepth(int index) const {
    auto& self = const_cast<Model&>(*this);
    return self.played(static_cast<int>(modParam(index, ModField::depth))) *
           self.played(static_cast<int>(ParamId::motion));
}

std::string Model::stockName(int index) const {
    const Params p = currentParams(*this);
    return std::string(choices::modShape[static_cast<std::size_t>(
        std::clamp(p.choice(modParam(modLeader(p, index), ModField::shape)), 0, static_cast<int>(ModShape::adsr)))]);
}

// The built-in shape the modulator plays (its leader's, when it follows one): drawn from the same function
// the engine plays. Drift has no single cycle to draw.
bool Model::stockValue(int index, double phase, float& value) const {
    const Params p = currentParams(*this);
    const int leader = modLeader(p, index);
    const auto shape = static_cast<ModShape>(
        std::clamp(p.choice(modParam(leader, ModField::shape)), 0, static_cast<int>(ModShape::adsr)));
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
    const Params p = currentParams(*this);
    const int leader = modLeader(p, index);
    const auto shape = static_cast<ModShape>(
        std::clamp(p.choice(modParam(leader, ModField::shape)), 0, static_cast<int>(ModShape::adsr)));
    using hba::dsp::Segment;
    switch (shape) {
    case ModShape::adsr: // the shared ADSR cycle: up in a tenth, down to 0.6 by 0.3, held, released to 0
        return hba::dsp::curves::make(
            {{0.0f, 0.0f}, {0.1f, 1.0f}, {0.3f, 0.6f}, {0.7f, 0.6f}, {0.9999f, 0.0f, 0.0f, Segment::line}});
    case ModShape::drift:
    case ModShape::custom:
        return modCurve(leader);
    default:
        return hba::ui::edit::startingCurve(shape, leader);
    }
}

// A shape made for a length sets the modulator to it, joining the edit already begun: the nearest length and
// feel that make it exactly (four bars, or a bar dotted).
bool Model::setCurveQuarters(int index, double quarters) {
    // A follower's length is its leader's over its ratio: a shape's own length is not its to set.
    if (index < 0 || index >= kModCount || shapeOwner(*this, index) != index)
        return false;
    return setRateAndFeel(quarters, kModRateQuarters, static_cast<int>(modParam(index, ModField::rate)),
                          static_cast<int>(modParam(index, ModField::feel)));
}

} // namespace tf::ui
