// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"

#include <hba/host/user_library.h>

namespace vl {

namespace {
// Shared by every instance and every session: ~/Music/Human Being Audio/Valence/.
const hba::host::UserLibrary& library() {
    static const hba::host::UserLibrary lib("Valence");
    return lib;
}
} // namespace

void PluginModel::setMacroName(int k, const std::string& name) {
    if (k < 0 || k >= kMacroCount)
        return;
    auto names = processor_.macroNames();
    if (names[static_cast<std::size_t>(k)] == name)
        return;
    recordUndoBoundary();
    names[static_cast<std::size_t>(k)] = name;
    processor_.setMacroNames(names);
}

std::vector<std::string> PluginModel::favourites() const { return library().favourites(); }
bool PluginModel::setFavourites(const std::vector<std::string>& names) { return library().setFavourites(names); }
std::vector<hba::kit::Shape> PluginModel::userShapes() const { return library().shapes(); }
bool PluginModel::setUserShapes(const std::vector<hba::kit::Shape>& shapes) { return library().setShapes(shapes); }
hba::kit::ShapeLibrary PluginModel::shapeLibrary() const { return library().shapeLibrary(); }
bool PluginModel::setShapeLibrary(const hba::kit::ShapeLibrary& lib) { return library().setShapeLibrary(lib); }

PluginModel::PluginModel(PluginProcessor& processor) : processor_(processor) {
    for (std::size_t i = 0; i < kParamCount; ++i)
        params_[i] = processor_.state.getParameter(std::string(kParams[i].key));
}

PluginModel::~PluginModel() {
    *alive_ = false;
    if (saveDialog_)
        saveDialog_->exitModalState(0);
}

float PluginModel::get(ParamId id) const {
    const auto idx = static_cast<std::size_t>(id);
    if (params_[idx] == nullptr)
        return kParams[idx].def;
    return params_[idx]->convertFrom0to1(params_[idx]->getValue());
}

// Quality is not in the snapshot, so a step for it would undo nothing and clear redo.
void PluginModel::begin(ParamId id) {
    if (!applyingSnapshot_ && id != ParamId::quality)
        recordUndoBoundary();
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginNudge(ParamId id) {
    if (!applyingSnapshot_ && id != ParamId::quality) {
        processor_.history.pushCoalesced(captureSnapshot(), hba::studio::parameterTag(id),
                                         static_cast<std::int64_t>(juce::Time::currentTimeMillis()));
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

// The name is typed into a native dialog: text entry inside a plugin's own view is unreliable in some hosts.
void PluginModel::savePreset() {
    const auto current = processor_.presets.currentName();
    saveDialog_ = std::make_unique<juce::AlertWindow>("Save preset", juce::String(), juce::MessageBoxIconType::NoIcon);
    saveDialog_->addTextEditor("name", juce::String(current.empty() ? "Custom Valence" : current));
    saveDialog_->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    saveDialog_->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    std::weak_ptr<bool> guard = alive_;
    saveDialog_->enterModalState(true, juce::ModalCallbackFunction::create([this, guard](int result) {
                                     const auto alive = guard.lock();
                                     if (!alive || !*alive || !saveDialog_)
                                         return;
                                     if (result == 1)
                                         processor_.presets.save(saveDialog_->getTextEditorContents("name"));
                                 }));
}

// The import switches oscillator 1 to the User WAV bank (and to Wavetable from a mode without tables): one undo step
// takes both back. The table itself is not in the snapshot: like a preset load, Undo leaves it in the User WAV bank.
bool PluginModel::importUserWav(const juce::File& file) {
    const auto before = captureSnapshot();
    if (!processor_.importUserWavFile(file))
        return false;
    if (!applyingSnapshot_ && !(captureSnapshot() == before))
        processor_.history.push(before);
    return true;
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
    s.macroNames = processor_.macroNames();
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
    processor_.setMacroNames(snapshot.macroNames);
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
