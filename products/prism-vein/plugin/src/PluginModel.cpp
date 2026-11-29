// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"

namespace pv {

namespace {
constexpr std::uint64_t kChordMaskTag = 301u;
constexpr std::uint64_t laneCurveTag(int lane) { return 310u + static_cast<std::uint64_t>(lane); }
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : processor_(processor) {
    for (std::size_t i = 0; i < kParamCount; ++i)
        params_[i] = processor_.state.getParameter(std::string(kParamSpecs[i].key));
}

float PluginModel::get(ParamId id) const {
    const auto idx = static_cast<std::size_t>(id);
    if (params_[idx] == nullptr)
        return kParamSpecs[idx].def;
    return params_[idx]->convertFrom0to1(params_[idx]->getValue());
}

void PluginModel::begin(ParamId id) {
    if (!applyingSnapshot_ && id != ParamId::demoAudition)
        recordUndoBoundary();
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginNudge(ParamId id) {
    if (!applyingSnapshot_ && id != ParamId::demoAudition)
        processor_.history.pushCoalesced(captureSnapshot(), hba::studio::parameterTag(id),
                                         juce::Time::currentTimeMillis());
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::set(ParamId id, float real) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->setValueNotifyingHost(p->convertTo0to1(clampParam(spec(id), real)));
}

void PluginModel::end(ParamId id) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->endChangeGesture();
}

void PluginModel::setChordMask(std::uint16_t mask) {
    if (!applyingSnapshot_)
        processor_.history.pushCoalesced(captureSnapshot(), kChordMaskTag, juce::Time::currentTimeMillis());
    processor_.stateStore.setChordMask(mask);
}

void PluginModel::setLaneCurve(int lane, const hba::dsp::Curve& curve) {
    if (!applyingSnapshot_)
        processor_.history.pushCoalesced(captureSnapshot(), laneCurveTag(lane), juce::Time::currentTimeMillis());
    processor_.stateStore.setLaneCurve(lane, curve);
}

void PluginModel::setCustomLaneCurve(int lane, const hba::dsp::Curve& curve) {
    if (lane < 0 || lane >= kLaneCount)
        return;
    setLaneCurve(lane, curve); // the one coalesced undo step for this edit
    const auto shapeId = laneParam(lane, LaneField::shape);
    auto* shape = params_[static_cast<std::size_t>(shapeId)];
    if (shape == nullptr || static_cast<int>(get(shapeId) + 0.5f) == static_cast<int>(LaneShape::custom))
        return;
    shape->beginChangeGesture();
    shape->setValueNotifyingHost(shape->convertTo0to1(static_cast<float>(LaneShape::custom)));
    shape->endChangeGesture();
}

void PluginModel::loadPreset(int index) {
    recordUndoBoundary();
    processor_.presets.load(index);
}

void PluginModel::stepPreset(int delta) {
    recordUndoBoundary();
    processor_.presets.step(delta);
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    Snapshot s;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::demoAudition)
            continue;
        s.params[i] = params_[i] != nullptr ? params_[i]->convertFrom0to1(params_[i]->getValue()) : kParamSpecs[i].def;
    }
    s.extra = processor_.stateStore.all();
    s.presetName = processor_.presets.currentName();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    applyingSnapshot_ = true;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::demoAudition || params_[i] == nullptr)
            continue;
        params_[i]->setValueNotifyingHost(params_[i]->convertTo0to1(snapshot.params[i]));
    }
    processor_.stateStore.setAll(snapshot.extra);
    if (!snapshot.presetName.empty())
        processor_.presets.setCurrentName(snapshot.presetName);
    applyingSnapshot_ = false;
}

void PluginModel::recordUndoBoundary() {
    if (!applyingSnapshot_)
        processor_.history.push(captureSnapshot());
}

void PluginModel::undo() {
    if (const auto target = processor_.history.undo(captureSnapshot()))
        applySnapshot(*target);
}

void PluginModel::redo() {
    if (const auto target = processor_.history.redo(captureSnapshot()))
        applySnapshot(*target);
}

void PluginModel::toggleAB() { applySnapshot(processor_.history.toggleAB(captureSnapshot())); }

void PluginModel::copyAB() { processor_.history.copyActiveToOther(captureSnapshot()); }

} // namespace pv
