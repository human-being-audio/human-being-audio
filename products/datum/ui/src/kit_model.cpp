// SPDX-License-Identifier: AGPL-3.0-or-later
// The studio kit's view of Datum: its parameter table, modulation sources and routes, macros and drawn
// curves. The table already follows the kit's conventions (kit skew, % stored 0..1), so this only maps it.
#include "dt/ui/model.h"

#include "dt/param_help.h"

#include <hba/core/value_text.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace dt::ui {

namespace {

hba::kit::Kind kindOf(ParamKind k) {
    switch (k) {
    case ParamKind::toggle:
        return hba::kit::Kind::toggle;
    case ParamKind::choice:
        return hba::kit::Kind::choice;
    case ParamKind::continuous:
        break;
    }
    return hba::kit::Kind::continuous;
}

const std::array<hba::kit::ParamInfo, kParamCount>& paramTable() {
    static const auto table = [] {
        std::array<hba::kit::ParamInfo, kParamCount> t{};
        for (std::size_t i = 0; i < kParamSpecs.size(); ++i) {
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
            p.description = hba::core::describe(kParamHelp, s.key);
            p.mutate = s.mutate;
        }
        // Scales whose ticks are information: phases in quarter turns, levels in decibels.
        const auto engrave = [&t](ParamId id, float major, float minor, float pxPerUnit = 0.0f) {
            auto& p = t[static_cast<std::size_t>(id)];
            p.major = major;
            p.minor = minor;
            p.pxPerUnit = pxPerUnit;
        };
        for (ParamId id : {ParamId::startPhase, ParamId::phaseRotate, ParamId::lfoPhase})
            engrave(id, 90.0f, 15.0f, 1.2f);
        engrave(ParamId::outputDb, 6.0f, 1.0f);
        engrave(ParamId::ceilingDb, 1.0f, 0.1f, 40.0f);
        engrave(ParamId::boxCutDb, 6.0f, 1.0f);
        return t;
    }();
    return table;
}

// The tags drawn after a control's label and on the source strip.
constexpr std::array<std::string_view, kModSourceCount> kTags{
    "", "Env 1", "Env 2", "LFO", "Vel", "Note", "Rnd", "M1", "M2", "M3", "M4", "M5", "M6", "M7", "M8",
};

} // namespace

const hba::kit::ParamInfo& Model::param(int id) const {
    return paramTable()[static_cast<std::size_t>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1))];
}

std::string Model::format(int id, float real) const { return formatValue(spec(static_cast<ParamId>(id)), real); }

std::optional<float> Model::parse(int id, std::string_view text) const {
    return parseValueText(spec(static_cast<ParamId>(id)), text);
}

hba::kit::SourceInfo Model::source(int s) const {
    const auto src = static_cast<ModSource>(std::clamp(s, 0, kModSourceCount - 1));
    hba::kit::SourceInfo info;
    info.name = modSourceInfo(src).name;
    info.tag = kTags[static_cast<std::size_t>(src)];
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

// How far a full-depth route moves a control, as a share of its whole range (octaves for a log parameter,
// degrees round the circle for a phase, its own units otherwise).
float Model::reach(int param) const {
    const auto dest = modDestFor(static_cast<ParamId>(param));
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

std::string_view Model::destGroup(int param) const {
    return kDestGroupNames[static_cast<std::size_t>(dt::destGroup(static_cast<ParamId>(param)))];
}

std::vector<std::string> Model::destGroupOrder() const {
    return {std::string(kDestGroupNames[0]), std::string(kDestGroupNames[1]), std::string(kDestGroupNames[2]),
            std::string(kDestGroupNames[3])};
}

hba::kit::Route Model::route(int slot) const {
    const ModRoute r = modRoute(slot);
    if (r.source == ModSource::off)
        return {hba::kit::kNoSource, -1, 0.0f, r.map};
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
    const auto& v = visuals();
    value = v.route[static_cast<std::size_t>(slot)];
    return v.sounding;
}

std::string Model::curveName(int index) const {
    return std::string(kModulatorNames[static_cast<std::size_t>(std::clamp(index, 0, kModulatorCount - 1))]);
}

// The envelopes always play their drawn curve; the LFO plays it when its shape is Custom.
bool Model::curvePlayed(int index) const {
    if (index != static_cast<int>(Modulator::lfo))
        return true;
    return std::lround(get(ParamId::lfoShape)) == static_cast<long>(hba::dsp::LaneWaveform::custom);
}

// Switches the LFO to its drawn curve inside the edit already begun, so one Undo takes back both.
void Model::playCurve(int index) {
    if (curvePlayed(index))
        return;
    beginJoined(ParamId::lfoShape);
    set(ParamId::lfoShape, static_cast<float>(hba::dsp::LaneWaveform::custom));
    end(ParamId::lfoShape);
}

float Model::curvePhase(int index) const {
    if (!visuals().sounding) // the LFO runs free with no note: a playhead at rest would redraw the page every frame
        return -1.0f;
    return visuals().modPhase[static_cast<std::size_t>(std::clamp(index, 0, kModulatorCount - 1))];
}

float Model::played(int id) {
    const auto& v = visuals();
    return v.sounding ? v.played[static_cast<std::size_t>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1))]
                      : get(id);
}

} // namespace dt::ui
