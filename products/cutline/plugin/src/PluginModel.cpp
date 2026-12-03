// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"

#include <hba/host/external_file_drag.h>

#include "Library.h"
#include "Parameters.h"
#include "cl/preset.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace cl {

PluginModel::PluginModel(PluginProcessor& processor) : processor_(processor) {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        parameters_[i] = processor_.state.getParameter(toJuce(kParams[i].key));
        jassert(parameters_[i] != nullptr);
    }
    processor_.telemetry.discardSentNotes(); // what was sent while the editor was closed is long gone
    refreshVisuals();
}

PluginModel::~PluginModel() {
    endGrooveEdit(); // an editor closed mid-drag still saves what the drag did
    *alive_ = false;
    if (saveDialog_)
        saveDialog_->exitModalState(0);
}

// ---- Parameters -------------------------------------------------------------------------------------------------

float PluginModel::get(ParamId id) const {
    const auto* parameter = parameters_[static_cast<std::size_t>(id)];
    return parameter->convertFrom0to1(parameter->getValue());
}

void PluginModel::begin(ParamId id) {
    if (!isPerformanceParam(id))
        recordUndoBoundary();
    parameters_[static_cast<std::size_t>(id)]->beginChangeGesture();
}

void PluginModel::beginNudge(ParamId id) {
    if (!applyingSnapshot_ && !isPerformanceParam(id))
        processor_.history.pushCoalesced(captureSnapshot(), hba::studio::parameterTag(id),
                                         static_cast<std::int64_t>(juce::Time::currentTimeMillis()));
    parameters_[static_cast<std::size_t>(id)]->beginChangeGesture();
}

void PluginModel::beginJoined(ParamId id) { parameters_[static_cast<std::size_t>(id)]->beginChangeGesture(); }

void PluginModel::set(ParamId id, float real) {
    auto* parameter = parameters_[static_cast<std::size_t>(id)];
    parameter->setValueNotifyingHost(parameter->convertTo0to1(real));
}

void PluginModel::end(ParamId id) {
    parameters_[static_cast<std::size_t>(id)]->endChangeGesture();
    if (!isPerformanceParam(id) && !applyingSnapshot_)
        processor_.history.dropIfUnchanged(captureSnapshot()); // a click that changed nothing leaves no step
}

// ---- Modulation -------------------------------------------------------------------------------------------------

ModRoute PluginModel::modRoute(int slot) const {
    if (slot < 0 || slot >= kModSlotCount)
        return {};
    return processor_.matrix.routes()[static_cast<std::size_t>(slot)];
}

void PluginModel::setModRoute(int slot, const ModRoute& route) {
    if (slot < 0 || slot >= kModSlotCount)
        return;
    ModRoutes routes = processor_.matrix.routes();
    if (routes[static_cast<std::size_t>(slot)] == route)
        return;
    // Outside a matrix edit a route change is its own undo step.
    if (matrixEditDepth_ == 0)
        recordUndoBoundary();
    routes[static_cast<std::size_t>(slot)] = route;
    processor_.matrix.setRoutes(routes);
}

void PluginModel::beginMatrixEdit() {
    if (matrixEditDepth_++ == 0)
        recordUndoBoundary();
}

void PluginModel::endMatrixEdit() {
    if (matrixEditDepth_ == 0)
        return;
    if (--matrixEditDepth_ == 0 && !applyingSnapshot_)
        processor_.history.dropIfUnchanged(captureSnapshot());
}

ModRoutes PluginModel::routes() const { return processor_.matrix.routes(); }

MotionCurves PluginModel::motionCurves() const { return processor_.curves.all(); }

Curve PluginModel::motionCurve(int motion) const {
    return processor_.curves.get(std::clamp(motion, 0, kMotionCount - 1));
}

void PluginModel::setMotionCurve(int motion, const Curve& curve) {
    if (motion < 0 || motion >= kMotionCount)
        return;
    processor_.curves.set(motion, curve);
}

void PluginModel::setMacroNames(const MacroNames& names) {
    if (processor_.matrix.macroNames() == names)
        return;
    recordUndoBoundary();
    processor_.matrix.setMacroNames(names);
}

// ---- What the engine reported -------------------------------------------------------------------------------------

void PluginModel::refreshVisuals() {
    nextFrame();
    processor_.telemetry.read(visuals_);
    visuals_.sentCount = processor_.telemetry.drainSentNotes(visuals_.sent.data(), ui::kMaxSentPerRefresh);
    if (visuals_.playing)
        return;
    // Stopped: show what the parameters say will play from the top of the pattern, with the routes applied as the
    // engine reads them.
    const Params p = playedParams();
    const int scene = std::clamp(p.choice(ParamId::scene), 0, kSceneCount - 1);
    const double bpm = processor_.telemetry.lastBpm();
    visuals_.activeScene = scene;
    visuals_.pendingScene = -1;
    visuals_.pendingPadProgram = -1;
    visuals_.padEngaged = p.on(ParamId::padTouch) || p.on(ParamId::padHold);
    visuals_.position = {};
    const int padProgram = std::clamp(p.choice(ParamId::padProgram), 0, kPerfPadCount - 1);
    const bool densityPad = visuals_.padEngaged && padProgram == static_cast<int>(PadProgram::density) &&
                            p.choice(ParamId::engineMode) == static_cast<int>(EngineMode::drum);
    visuals_.position.density = densityPad ? p[ParamId::padX] : p[ParamId::density];
    visuals_.position.dynamics = densityPad ? p[ParamId::padY] : p[ParamId::dynamics];
    visuals_.position.velocity = p[ParamId::velocity];
    visuals_.position.swing = p[ParamId::swing];
    visuals_.position.rate =
        static_cast<float>(kSeqRateMultipliers[static_cast<std::size_t>(std::clamp(p.choice(ParamId::seqRate), 0, 2))]);
    visuals_.bpm = bpm;
    if (p.choice(ParamId::engineMode) == static_cast<int>(EngineMode::slicer)) {
        // The preview phrase: recompiled only when something it depends on changed, not on every UI tick.
        const GrooveState& state = groove();
        const SlicerInputs now = slicerInputs(p, scene, visuals_.heldNotes, bpm, grooveRevision_);
        if (!now.sameAs(previewInputs_)) {
            compileSlicer(p, state, scene, visuals_.heldNotes, bpm, previewPlan_);
            previewInputs_ = now;
            previewSerial_ = (previewSerial_ + 1u) & 0x7fffffffu;
        }
        const std::uint32_t previewTag = 0x80000000u | previewSerial_;
        if (visuals_.slicerPlanRevision != previewTag) {
            visuals_.slicerPlan = previewPlan_;
            visuals_.slicerPlanRevision = previewTag;
        }
    }
}

// ---- The groove ---------------------------------------------------------------------------------------------------

// The model keeps a copy of the published GrooveState and refetches it only when the store changed.
const GrooveState& PluginModel::groove() const {
    const std::uint32_t revision = processor_.patterns.revision();
    if (revision != grooveRevision_) {
        groove_ = processor_.patterns.get();
        grooveRevision_ = revision;
    }
    return groove_;
}

// One grid gesture is one undo step: its first edit takes the snapshot, every edit is heard at once, and the plugin
// state is written once when the gesture ends. An edit outside a gesture is its own undo step.
void PluginModel::setGrooveBank(const GrooveBank& bank) {
    if (!applyingSnapshot_ && !(inGrooveEdit_ && grooveEditSnapshot_))
        processor_.history.push(captureSnapshot());
    if (!inGrooveEdit_) {
        processor_.patterns.set(bank);
        return;
    }
    grooveEditSnapshot_ = true;
    grooveEditDirty_ = true;
    processor_.patterns.setLive(bank);
}

void PluginModel::beginGrooveEdit() {
    if (inGrooveEdit_)
        endGrooveEdit(); // a press whose release never arrived
    inGrooveEdit_ = true;
    grooveEditSnapshot_ = false;
    grooveEditDirty_ = false;
}

void PluginModel::endGrooveEdit() {
    if (inGrooveEdit_ && grooveEditDirty_)
        processor_.patterns.writeState();
    if (inGrooveEdit_ && grooveEditSnapshot_ && !applyingSnapshot_)
        processor_.history.dropIfUnchanged(captureSnapshot()); // dragged away and back: no step
    inGrooveEdit_ = false;
    grooveEditSnapshot_ = false;
    grooveEditDirty_ = false;
}

const std::vector<ui::LibraryPattern>& PluginModel::patternLibrary() const { return factoryLibrary().patterns; }

const std::vector<ui::LibraryFill>& PluginModel::fillLibrary() const { return factoryLibrary().fills; }

void PluginModel::strikeLane(int lane, float velocity) {
    processor_.strikeLane(lane, std::clamp(static_cast<int>(std::lround(velocity * 127.0f)), 1, 127));
}

// ---- The clip as a file -------------------------------------------------------------------------------------------

RenderRequest PluginModel::renderRequest() const {
    RenderRequest request;
    request.params = processor_.currentParams();
    request.routes = processor_.matrix.routes();
    request.curves = processor_.curves.all();
    request.bank = processor_.patterns.bank();
    request.held = visuals_.heldNotes;
    request.bpm = processor_.telemetry.lastBpm();
    request.sampleRate = processor_.engineSampleRate();
    return request;
}

// The edited scene: the Scene parameter's, the one the grid shows and the corner counts the bars of.
int PluginModel::exportScene() const {
    return std::clamp(static_cast<int>(get(ParamId::scene) + 0.5f), 0, kSceneCount - 1);
}

ui::ExportState PluginModel::exportState(ui::ExportKind kind) const {
    const auto i = static_cast<std::size_t>(kind);
    if (exportFailed_[i])
        return ui::ExportState::failed;
    return exported_[i].existsAsFile() ? ui::ExportState::ready : ui::ExportState::idle;
}

// A render holds the message thread until the file is written: a few milliseconds for MIDI; for a WAV about 1/80 of
// the audio, the clip played twice (0.2 s for four bars at 172 BPM, 9 s for sixteen at half rate and 20 BPM).
void PluginModel::renderExport(ui::ExportKind kind) {
    const auto i = static_cast<std::size_t>(kind);
    const RenderRequest request = renderRequest();
    const auto name = toJuce(processor_.presets.currentName());
    exported_[i] = kind == ui::ExportKind::midi ? processor_.exporter.writeTempFile(request, exportScene(), name)
                                                : processor_.exporter.writeTempWav(request, exportScene(), name);
    exportFailed_[i] = !exported_[i].existsAsFile();
}

// A drag hands over the clip as it is now: rendered again first, so it never carries an older pattern.
void PluginModel::dragExport(ui::ExportKind kind) {
    renderExport(kind);
    const auto i = static_cast<std::size_t>(kind);
    if (dragSource_ == nullptr || !exported_[i].existsAsFile())
        return;
    hba::host::dragExternalFile(exported_[i], dragSource_);
}

// A library print: the preset's groove, its notes summed per sixteenth over the first one and a half bars of scene A
// at its own Density (24 bands: the rhythm, its first sixteenth lowest).
bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    const Preset preset = all[static_cast<std::size_t>(index)];
    // Keyed on everything the preset holds, so a preset saved again under its name with another Density or bank
    // draws again.
    key = std::hash<std::string>{}(serialisePreset(preset));
    job = [preset] {
        std::array<float, 24> out{};
        const GrooveState groove(preset.bank);
        const Pattern& pattern = groove.bank.scenes[0];
        const Params& p = preset.params;
        for (int i = 0; i < 24; ++i) {
            const int bar = (i / kStepsPerBar) % patternBars(pattern);
            ResolvedBar resolved;
            resolveBar(pattern, groove.maps[0], bar,
                       {p[ParamId::density], p[ParamId::dynamics], false, p[ParamId::velocity]}, resolved);
            float sum = 0.0f;
            for (const auto& lane : resolved.lanes)
                sum += static_cast<float>(lane[static_cast<std::size_t>(i % kStepsPerBar)].velocity) / 127.0f;
            out[static_cast<std::size_t>(i)] = sum;
        }
        const float most = std::max(1.0e-6f, *std::max_element(out.begin(), out.end()));
        for (auto& v : out)
            v /= most;
        return out;
    };
    return true;
}

// ---- Presets ------------------------------------------------------------------------------------------------------

std::vector<hba::kit::PresetInfo> PluginModel::presets() const {
    std::vector<hba::kit::PresetInfo> result;
    for (const auto& preset : processor_.presets.all())
        result.push_back({preset.name, preset.category});
    return result;
}

void PluginModel::loadPreset(int index) {
    recordUndoBoundary();
    processor_.presets.load(index);
}

void PluginModel::stepPreset(int delta) {
    recordUndoBoundary();
    processor_.presets.step(delta);
}

void PluginModel::savePreset() {
    saveDialog_ = std::make_unique<juce::AlertWindow>("Save preset", juce::String(), juce::MessageBoxIconType::NoIcon);
    saveDialog_->addTextEditor("name", toJuce(processor_.presets.currentName()));
    saveDialog_->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    saveDialog_->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    auto alive = alive_;
    saveDialog_->enterModalState(true, juce::ModalCallbackFunction::create([this, alive](int result) {
                                     if (!*alive)
                                         return;
                                     if (result == 1 && saveDialog_ != nullptr)
                                         processor_.presets.save(saveDialog_->getTextEditorContents("name"));
                                 }));
}

// ---- History ------------------------------------------------------------------------------------------------------

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    Snapshot s;
    for (std::size_t i = 0; i < kParams.size(); ++i)
        s.params[i] = isPerformanceParam(static_cast<ParamId>(i))
                          ? kParams[i].def // not part of a snapshot: see isPerformanceParam
                          : parameters_[i]->convertFrom0to1(parameters_[i]->getValue());
    s.curves = processor_.curves.all();
    s.routes = processor_.matrix.routes();
    s.macroNames = processor_.matrix.macroNames();
    s.bank = processor_.patterns.bank();
    s.presetName = processor_.presets.currentName();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    applyingSnapshot_ = true;
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (!isPerformanceParam(static_cast<ParamId>(i)))
            parameters_[i]->setValueNotifyingHost(parameters_[i]->convertTo0to1(snapshot.params[i]));
    processor_.curves.setAll(snapshot.curves);
    processor_.matrix.setRoutes(snapshot.routes);
    processor_.matrix.setMacroNames(snapshot.macroNames);
    processor_.patterns.set(snapshot.bank);
    if (!snapshot.presetName.empty())
        processor_.presets.setCurrentName(snapshot.presetName);
    applyingSnapshot_ = false;
}

void PluginModel::recordUndoBoundary() {
    if (!applyingSnapshot_)
        processor_.history.push(captureSnapshot());
}

void PluginModel::undo() {
    endGrooveEdit();
    if (const auto target = processor_.history.undo(captureSnapshot()))
        applySnapshot(*target);
}

void PluginModel::redo() {
    endGrooveEdit();
    if (const auto target = processor_.history.redo(captureSnapshot()))
        applySnapshot(*target);
}

void PluginModel::toggleAB() { applySnapshot(processor_.history.toggleAB(captureSnapshot())); }

void PluginModel::copyAB() { processor_.history.copyActiveToOther(captureSnapshot()); }

} // namespace cl
