// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"

#include <hba/host/preset_bank.h>

namespace vl {

namespace {
// Shared by every instance and every session: ~/Music/Human Being Audio/Valence/Curves.
juce::File userCurveFile() { return hba::host::studioUserDirectory("Valence", "Curves").getChildFile("Shapes.json"); }
} // namespace

std::vector<CurveShape> PluginModel::userCurves() const {
    const juce::File file = userCurveFile();
    if (!file.existsAsFile())
        return {};
    return parseCurveShapes(file.loadFileAsString().toStdString());
}

bool PluginModel::setUserCurves(const std::vector<CurveShape>& shapes) {
    const juce::File file = userCurveFile();
    return file.getParentDirectory().createDirectory() &&
           file.replaceWithText(juce::String::fromUTF8(serialiseCurveShapes(shapes).c_str()));
}

PluginModel::PluginModel(PluginProcessor& processor) : processor_(processor) {
    for (std::size_t i = 0; i < kParamCount; ++i)
        params_[i] = processor_.state.getParameter(std::string(kParams[i].key));
}

float PluginModel::get(ParamId id) const {
    const auto idx = static_cast<std::size_t>(id);
    if (params_[idx] == nullptr)
        return kParams[idx].def;
    return params_[idx]->convertFrom0to1(params_[idx]->getValue());
}

void PluginModel::begin(ParamId id) {
    if (!applyingSnapshot_)
        recordUndoBoundary();
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginNudge(ParamId id) {
    if (!applyingSnapshot_) {
        processor_.history.pushCoalesced(captureSnapshot(), hba::studio::parameterTag(id),
                                         static_cast<std::int64_t>(juce::Time::getMillisecondCounter()));
    }
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginPair(ParamId a, ParamId b) {
    if (!applyingSnapshot_)
        recordUndoBoundary();
    if (auto* pa = params_[static_cast<std::size_t>(a)])
        pa->beginChangeGesture();
    if (auto* pb = params_[static_cast<std::size_t>(b)])
        pb->beginChangeGesture();
}

void PluginModel::beginJoined(ParamId id) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::set(ParamId id, float real) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->setValueNotifyingHost(p->convertTo0to1(clampToRange(spec(id), real)));
}

void PluginModel::end(ParamId id) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->endChangeGesture();
}

void PluginModel::endPair(ParamId a, ParamId b) {
    end(a);
    end(b);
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
        if (id == ParamId::quality)
            continue;
        s.params[i] = params_[i] != nullptr ? params_[i]->convertFrom0to1(params_[i]->getValue()) : kParams[i].def;
    }
    s.curves = processor_.curves.all();
    s.modMatrix = processor_.modMatrix();
    s.presetName = processor_.presets.currentName();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    applyingSnapshot_ = true;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || params_[i] == nullptr)
            continue;
        params_[i]->setValueNotifyingHost(params_[i]->convertTo0to1(snapshot.params[i]));
    }
    processor_.curves.setAll(snapshot.curves);
    processor_.setModMatrix(snapshot.modMatrix);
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

} // namespace vl
