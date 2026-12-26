// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include <hba/host/external_file_drag.h>

#include "Library.h"
#include <hba/host/parameters.h>
#include "cl/preset.h"
#include "cl/smf.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace cl {

namespace {
// The performance pads play the groove live; they are not part of the sound Undo and A/B restore.
bool inHistory(ParamId id) { return !isPerformanceParam(id); }
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : StudioPluginModel(processor, inHistory, kRenamedFavourites) {
    processor_.telemetry.discardSentNotes(); // what was sent while the editor was closed is long gone
    refreshVisuals();
}

PluginModel::~PluginModel() {
    endGrooveEdit(); // an editor closed mid-drag still saves what the drag did
}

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
    if (matrixEditDepth_ == 1)
        depthControls()->finish();
    if (matrixEditDepth_ == 0)
        return;
    if (--matrixEditDepth_ == 0 && !applyingSnapshot_)
        dropIfUnchanged();
}

ModRoutes PluginModel::routes() const { return processor_.playedRoutes(); }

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
        dropIfUnchanged(); // dragged away and back: no step
    inGrooveEdit_ = false;
    grooveEditSnapshot_ = false;
    grooveEditDirty_ = false;
}

const std::vector<ui::LibraryPattern>& PluginModel::patternLibrary() const { return factoryLibrary().patterns; }

const std::vector<ui::LibraryFill>& PluginModel::fillLibrary() const { return factoryLibrary().fills; }

void PluginModel::strikeLane(int lane, float velocity) {
    processor_.strikeLane(lane, std::clamp(static_cast<int>(std::lround(velocity * 127.0f)), 1, 127));
}

RenderRequest PluginModel::renderRequest() const {
    RenderRequest request;
    request.params = processor_.currentParams();
    request.routes = processor_.playedRoutes();
    request.curves = processor_.curves.all();
    request.bank = processor_.patterns.bank();
    request.held = visuals_.heldNotes;
    request.bpm = processor_.telemetry.lastBpm();
    request.sampleRate = processor_.engineSampleRate();
    return request;
}

double PluginModel::sampleRate() const {
    const double rate = processor_.engineSampleRate();
    return rate > 8000.0 ? rate : 48000.0;
}

std::optional<hba::core::Level> PluginModel::mutateLevel(std::span<const float> values) const {
    RenderRequest request = renderRequest();
    for (std::size_t i = 0; i < kParamCount && i < values.size(); ++i)
        request.params.values[i] = values[i];
    request.params[ParamId::audition] = 1.0f;
    // A slicer scene plays the chord held. With none held, a minor triad stands in, so a press is measured as it will
    // sound when the player plays one, not as silence before and after.
    if (request.held.count == 0 && request.params.choice(ParamId::engineMode) == static_cast<int>(EngineMode::slicer))
        for (const int note : {48, 51, 55})
            request.held.push(note);
    if (!(request.sampleRate > 8000.0))
        request.sampleRate = 48000.0;
    const double beats = std::min(clipBeats(request.params, request.bank), 8.0);
    return hba::core::measureLevel(renderAudio(request, beats), request.sampleRate);
}

// The edited scene: the Scene parameter's, the one the grid shows and the corner counts the bars of.
int PluginModel::exportScene() const {
    return std::clamp(static_cast<int>(get(ParamId::scene) + 0.5f), 0, kSceneCount - 1);
}

// The clip is what was heard: the mod wheel and the pitch bend where they are, for the routes that read them, and the
// travel a wheel no route reads adds to Macro 1.
RenderRequest PluginModel::clipRequest() const {
    RenderRequest request = renderRequest();
    request.controls = {.modWheel = static_cast<double>(reportedSource(static_cast<int>(ModSource::modWheel))),
                        .pitchBend = static_cast<double>(reportedSource(static_cast<int>(ModSource::pitchBend)))};
    float& macro = request.params[cl::macroParam(0)];
    macro += (1.0f - macro) * processor_.midiLearn().table().macroWheel();
    request.params[ParamId::scene] = static_cast<float>(exportScene());
    return request;
}

bool PluginModel::nothingToExport(ui::ExportKind kind) const {
    RenderRequest request = clipRequest();
    if (!(request == exportAsked_)) {
        exportAsked_ = std::move(request);
        // A clip with nothing for MIDI has no note for a WAV either; an empty one is what costs a play through.
        const bool midi = clipIsEmpty(*exportAsked_, ClipFile::midi);
        exportEmpty_ = {midi, midi || clipIsEmpty(*exportAsked_, ClipFile::wav)};
    }
    return exportEmpty_[static_cast<std::size_t>(kind)];
}

ui::ExportState PluginModel::exportState(ui::ExportKind kind) const {
    if (nothingToExport(kind))
        return ui::ExportState::nothing;
    const auto i = static_cast<std::size_t>(kind);
    if (exportFailed_[i])
        return ui::ExportState::failed;
    return exported_[i].existsAsFile() ? ui::ExportState::ready : ui::ExportState::idle;
}

// A render holds the message thread until the file is written: a few milliseconds for MIDI; for a WAV about 1/80 of
// the audio, the clip played twice (0.2 s for four bars at 172 BPM, 9 s for sixteen at half rate and 20 BPM).
void PluginModel::renderExport(ui::ExportKind kind) {
    if (nothingToExport(kind))
        return;
    const auto i = static_cast<std::size_t>(kind);
    const RenderRequest request = clipRequest();
    const auto name = hba::host::toJuce(processor_.presets.currentName());
    exported_[i] = kind == ui::ExportKind::midi ? processor_.exporter.writeTempFile(request, exportScene(), name)
                                                : processor_.exporter.writeTempWav(request, exportScene(), name);
    exportFailed_[i] = !exported_[i].existsAsFile();
}

// A drag hands over the clip as it is now: rendered again first, so it never carries an older pattern.
void PluginModel::dragExport(ui::ExportKind kind) {
    if (nothingToExport(kind))
        return;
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

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    auto s = StudioPluginModel::captureSnapshot();
    s.bank = processor_.patterns.bank();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    StudioPluginModel::applySnapshot(snapshot);
    if (!(processor_.patterns.bank() == snapshot.bank))
        processor_.patterns.set(snapshot.bank);
}

void PluginModel::undo() {
    endGrooveEdit();
    StudioPluginModel::undo();
}

void PluginModel::redo() {
    endGrooveEdit();
    StudioPluginModel::redo();
}

} // namespace cl
