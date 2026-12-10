// SPDX-License-Identifier: AGPL-3.0-or-later
// What the studio kit reads of Cutline beyond its tables: the scales with ticks of their own, the matrix's groups, its
// macros' names, and its two Motion modulators, played at the host's position while the transport is stopped.
#include "cl/ui/model.h"

#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace cl::ui {

namespace {

ParamId pid(int id) { return static_cast<ParamId>(std::clamp(id, 0, kParamCount - 1)); }
int motionIndex(int index) { return std::clamp(index, 0, kMotionCount - 1); }

} // namespace

// Scales whose ticks are information: Shift in milliseconds either side of the grid, the phases in quarters.
void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    engrave(ParamId::shiftMs, 5.0f, 1.0f);
    engrave(ParamId::motion1Phase, 90.0f, 15.0f, 1.2f);
    engrave(ParamId::motion2Phase, 90.0f, 15.0f, 1.2f);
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
    return setRateAndFeel(quarters, hba::dsp::kLaneLengthQuarters,
                          static_cast<int>(motionParam(m, MotionField::length)),
                          static_cast<int>(motionParam(m, MotionField::feel)));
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

Params Model::setParams() const {
    Params p;
    for (int i = 0; i < kParamCount; ++i)
        p.values[static_cast<std::size_t>(i)] = get(static_cast<ParamId>(i));
    return p;
}

} // namespace cl::ui
