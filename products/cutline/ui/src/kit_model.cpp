// SPDX-License-Identifier: AGPL-3.0-or-later
// The studio kit's view of Cutline: its parameter table, modulation sources and routes, macros and the Motion
// modulators' time and shapes. The table already follows the kit's conventions (kit skew, % stored 0..1), so this
// only maps it.
#include "cl/ui/model.h"

#include <hba/core/value_text.h>
#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace cl::ui {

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
        // Scales whose ticks are information: Shift in milliseconds either side of the grid, the phases in quarters.
        const auto engrave = [&t](ParamId id, float major, float minor, float pxPerUnit = 0.0f) {
            auto& p = t[static_cast<std::size_t>(id)];
            p.major = major;
            p.minor = minor;
            p.pxPerUnit = pxPerUnit;
        };
        engrave(ParamId::shiftMs, 5.0f, 1.0f);
        engrave(ParamId::motion1Phase, 90.0f, 15.0f, 1.2f);
        engrave(ParamId::motion2Phase, 90.0f, 15.0f, 1.2f);
        return t;
    }();
    return table;
}

ParamId pid(int id) { return static_cast<ParamId>(std::clamp(id, 0, kParamCount - 1)); }
int motionIndex(int index) { return std::clamp(index, 0, kMotionCount - 1); }

} // namespace

const hba::kit::ParamInfo& Model::param(int id) const {
    return paramTable()[static_cast<std::size_t>(std::clamp(id, 0, kParamCount - 1))];
}

std::string Model::format(int id, float real) const { return formatValue(pid(id), real); }

std::optional<float> Model::parse(int id, std::string_view text) const { return parseValue(pid(id), text); }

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

// The Motion modulators' levels as the engine reports them (the macros' are their own parameters).
bool Model::sourceLevel(int s, float& value) const {
    if (s <= 0 || s >= kModSourceCount || isMacro(s))
        return false;
    const auto& v = visuals();
    value = v.source[static_cast<std::size_t>(s)];
    return v.playing;
}

// How far a full-depth route moves a control, as a share of its whole range (octaves for a log parameter, degrees
// round the circle for a phase, its own units otherwise).
float Model::reach(int param) const {
    const auto dest = modDestFor(pid(param));
    if (!dest)
        return 0.0f;
    const auto& info = modDestInfo(*dest);
    double span = info.max - info.min;
    if (info.scale == ModScale::octaves)
        span = info.min > 0.0 ? std::log2(info.max / info.min) : 0.0;
    else if (info.scale == ModScale::wrap)
        span = 360.0;
    return span > 0.0 ? std::max(1.0e-6f, static_cast<float>(info.reach / span)) : 1.0e-6f;
}

// Reach bars end where the engine's own apply function takes the value (octaves on the log Speed scale).
std::optional<float> Model::moved(int param, float base, float sum) const {
    const auto dest = modDestFor(pid(param));
    if (!dest)
        return std::nullopt;
    const auto& info = modDestInfo(*dest);
    return static_cast<float>(
        hba::core::displayValue(info, hba::core::applyModulation(info, static_cast<double>(base), sum)));
}

std::string_view Model::destGroup(int param) const { return destGroupName(pid(param)); }

std::vector<std::string> Model::destGroupOrder() const { return {"Groove", "MIDI Slicer", "Motion 1", "Motion 2"}; }

hba::kit::Route Model::route(int slot) const {
    const ModRoute r = modRoute(slot);
    if (r.source == ModSource::off)
        return {hba::kit::kNoSource, -1, 0.0f, r.map};
    return {static_cast<int>(r.source), static_cast<int>(modDestInfo(r.dest).param), r.amount, r.map};
}

void Model::setRoute(int slot, const hba::kit::Route& route) {
    const auto dest = route.dest >= 0 ? modDestFor(pid(route.dest)) : std::nullopt;
    if (route.source == hba::kit::kNoSource && !dest) {
        setModRoute(slot, ModRoute{});
        return;
    }
    if (!dest)
        return;
    setModRoute(slot, ModRoute{static_cast<ModSource>(std::clamp(route.source, 0, kModSourceCount - 1)), *dest,
                               route.amount, route.map});
}

bool Model::routeLevel(int slot, float& value) const {
    if (slot < 0 || slot >= kModSlotCount)
        return false;
    const auto& v = visuals();
    value = v.route[static_cast<std::size_t>(slot)];
    return v.playing;
}

float Model::played(int id) {
    const auto& v = visuals();
    if (v.playing)
        return v.played[static_cast<std::size_t>(std::clamp(id, 0, kParamCount - 1))];
    return playedParams()[pid(id)];
}

std::string Model::macroName(int k) const {
    const auto names = macroNames();
    return names[static_cast<std::size_t>(std::clamp(k, 0, kMacroCount - 1))];
}

void Model::setMacroName(int k, const std::string& name) {
    auto names = macroNames();
    auto& slot = names[static_cast<std::size_t>(std::clamp(k, 0, kMacroCount - 1))];
    if (slot == name)
        return;
    slot = name;
    setMacroNames(names);
}

// ---- The Motion modulators ------------------------------------------------------------------------------------

std::string Model::curveName(int index) const { return "Motion " + std::to_string(motionIndex(index) + 1); }

bool Model::curvePlayed(int index) const {
    return std::lround(get(motionParam(motionIndex(index), MotionField::shape))) ==
           static_cast<long>(hba::dsp::LaneWaveform::custom);
}

// Switches the modulator to its drawn curve inside the edit already begun, so one Undo takes back both.
void Model::playCurve(int index) {
    if (curvePlayed(index))
        return;
    const ParamId shape = motionParam(motionIndex(index), MotionField::shape);
    beginJoined(shape);
    set(shape, static_cast<float>(hba::dsp::LaneWaveform::custom));
    end(shape);
}

float Model::curvePhase(int index) const {
    const auto& v = visuals();
    if (!v.playing)
        return -1.0f;
    const auto i = static_cast<std::size_t>(motionIndex(index));
    return static_cast<float>(hba::dsp::laneTimePhaseAt(v.motionTime[i], v.ppq));
}

std::optional<hba::dsp::LaneTime> Model::curveTime(int index) const {
    const auto& v = visuals();
    if (v.playing)
        return v.motionTime[static_cast<std::size_t>(motionIndex(index))];
    return motionTime(paramsAt(v.ppq), motionIndex(index));
}

bool Model::curveClock(int index, double& clock) const {
    (void)index;
    const auto& v = visuals();
    if (!v.playing)
        return false;
    clock = v.ppq;
    return true;
}

bool Model::curveSend(int index, float& value) const {
    const auto& v = visuals();
    if (!v.playing)
        return false;
    value = v.motionSend[static_cast<std::size_t>(motionIndex(index))];
    return true;
}

float Model::curveDepth(int index) const {
    return const_cast<Model&>(*this).played(static_cast<int>(motionParam(motionIndex(index), MotionField::depth)));
}

std::string Model::stockName(int index) const {
    const int shape =
        std::clamp(static_cast<int>(std::lround(get(motionParam(motionIndex(index), MotionField::shape)))), 0,
                   static_cast<int>(choices::motionShape.size()) - 1);
    return std::string(choices::motionShape[static_cast<std::size_t>(shape)]);
}

bool Model::stockValue(int index, double phase, float& value) const {
    value = static_cast<float>(motionShapeValue(setParams(), motionCurves(), motionIndex(index), phase));
    return true;
}

hba::dsp::Curve Model::stockCurve(int index) const {
    const int m = motionIndex(index);
    const auto shape = motionShape(setParams(), m);
    if (shape == hba::dsp::LaneWaveform::custom)
        return motionCurve(m);
    return hba::ui::edit::startingCurve(shape, m);
}

// A shape made for a length longer than a bar sets the modulator's length and feel to it, in the same undo step.
bool Model::setCurveQuarters(int index, double quarters) {
    const int m = motionIndex(index);
    if (!(quarters > 0.0))
        return false;
    for (int feel = 0; feel < static_cast<int>(hba::dsp::kLaneFeelFactors.size()); ++feel) {
        for (std::size_t i = 0; i < hba::dsp::kLaneLengthQuarters.size(); ++i) {
            const double q =
                hba::dsp::kLaneLengthQuarters[i] * hba::dsp::kLaneFeelFactors[static_cast<std::size_t>(feel)];
            if (std::abs(q - quarters) > 1.0e-9)
                continue;
            for (const auto& [field, value] : {std::pair{MotionField::length, static_cast<float>(i)},
                                               std::pair{MotionField::feel, static_cast<float>(feel)}}) {
                const ParamId id = motionParam(m, field);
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

// ---- The values the pictures draw -----------------------------------------------------------------------------

Params Model::setParams() const {
    Params p;
    for (int i = 0; i < kParamCount; ++i)
        p.values[static_cast<std::size_t>(i)] = get(static_cast<ParamId>(i));
    return p;
}

ModRoutes Model::routes() const {
    ModRoutes r{};
    for (int slot = 0; slot < kModSlotCount; ++slot)
        r[static_cast<std::size_t>(slot)] = modRoute(slot);
    return r;
}

MotionCurves Model::motionCurves() const {
    MotionCurves c;
    for (int m = 0; m < kMotionCount; ++m)
        c[static_cast<std::size_t>(m)] = motionCurve(m);
    return c;
}

Params Model::paramsAt(double ppq) const {
    const auto& v = visuals();
    std::array<double, kMotionCount> previous{};
    for (int m = 0; m < kMotionCount; ++m)
        previous[static_cast<std::size_t>(m)] = static_cast<double>(v.motionSend[static_cast<std::size_t>(m)]);
    ModReading reading;
    readModulation(setParams(), routes(), motionCurves(), ppq, previous, reading);
    return reading.played;
}

Params Model::playedParams() const {
    const auto& v = visuals();
    if (v.playing) {
        Params p;
        p.values = v.played;
        return p;
    }
    // Stopped: every picture and tape asks, every frame. The routes and curves are read once a frame; a value set
    // since is seen at once.
    const Params set = setParams();
    if (played_.frame != frame_ || played_.ppq != v.ppq || !(played_.set == set)) {
        played_.frame = frame_;
        played_.ppq = v.ppq;
        played_.set = set;
        played_.played = paramsAt(v.ppq);
    }
    return played_.played;
}

} // namespace cl::ui
