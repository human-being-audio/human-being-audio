// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Strike Body beyond its tables: the scales with ticks of their own, the matrix's groups
// and its own modulators, the envelopes and the LFO, each a drawn curve.
#include "sb/ui/model.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace sb::ui {

namespace {
hba::dsp::LaneWaveform lfoShape(const Model& model) {
    return static_cast<hba::dsp::LaneWaveform>(std::clamp(static_cast<int>(std::lround(model.get(ParamId::lfoShape))),
                                                          0, static_cast<int>(choices::lfoShape.size()) - 1));
}
} // namespace

// Scales whose ticks are information: semitones in octaves, degrees in quarters, the ±5 ms alignment.
void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    engrave(ParamId::pitchDrop, 12.0f, 1.0f, 9.0f);
    engrave(ParamId::shellTune, 12.0f, 1.0f, 9.0f);
    engrave(ParamId::bodyPhase, 90.0f, 15.0f, 1.2f);
    engrave(ParamId::lfoPhase, 90.0f, 15.0f, 1.2f);
    for (ParamId id : {ParamId::shellOffsetMs, ParamId::wireOffsetMs})
        engrave(id, 1.0f, 0.25f, 34.0f);
    engrave(ParamId::outputDb, 6.0f, 1.0f);
}

std::string_view Model::destGroup(int param) const { return destGroupName(static_cast<ParamId>(param)); }

std::vector<std::string> Model::destGroupOrder() const {
    return {"Performance", "Body", "Shell", "Wire", "Click", "Punch", "Drive", "Output"};
}

std::string Model::curveName(int index) const {
    return std::string(kModCurveNames[static_cast<std::size_t>(std::clamp(index, 0, kModCurveCount - 1))]);
}

// The envelopes always play their drawn curve; the LFO plays it when its shape is Custom.
bool Model::curvePlayed(int index) const {
    if (index != static_cast<int>(ModCurve::lfo))
        return true;
    return lfoShape(*this) == hba::dsp::LaneWaveform::custom;
}

// Switches the LFO to its drawn curve inside the edit already begun, so one Undo takes back both.
void Model::playCurve(int index) {
    if (curvePlayed(index))
        return;
    beginJoined(ParamId::lfoShape);
    set(ParamId::lfoShape, static_cast<float>(hba::dsp::LaneWaveform::custom));
    end(ParamId::lfoShape);
}

std::string Model::stockName(int /*index*/) const {
    return std::string(choices::lfoShape[static_cast<std::size_t>(lfoShape(*this))]);
}

// The shape a modulator plays: its drawn curve, or the LFO's built-in one from the function the engine plays. Drift has
// no single cycle to draw.
bool Model::stockValue(int index, double phase, float& value) const {
    const auto shape = lfoShape(*this);
    if (curvePlayed(index))
        value = hba::dsp::evaluate(curve(index), phase);
    else if (shape == hba::dsp::LaneWaveform::drift)
        return false;
    else
        value = static_cast<float>(hba::dsp::laneWaveform(shape, phase, 0));
    return true;
}

hba::dsp::Curve Model::stockCurve(int index) const {
    const auto shape = lfoShape(*this);
    if (curvePlayed(index) || shape == hba::dsp::LaneWaveform::drift)
        return curve(index);
    return hba::ui::edit::startingCurve(shape, 0);
}

float Model::curvePhase(int index) const {
    const auto& v = visuals();
    return v.curvePhase[static_cast<std::size_t>(std::clamp(index, 0, kModCurveCount - 1))];
}

} // namespace sb::ui
