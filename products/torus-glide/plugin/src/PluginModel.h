// SPDX-License-Identifier: AGPL-3.0-or-later
// The interface's model over the processor: host parameters with gestures and undo, the matrix and the macros'
// names, the Motion modulators' curves, the chord scenes, the engine's telemetry, presets, the user's library
// and the loop's WAV and MIDI.
#pragma once

#include "PluginProcessor.h"
#include "tg/ui/model.h"

#include <hba/host/preset_save_dialog.h>
#include <hba/host/user_library.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>

namespace tg {

class PluginModel final : public ui::Model {
  public:
    explicit PluginModel(PluginProcessor& processor);

    void setDragSource(juce::Component* source) { dragSource_ = source; }

    float get(ParamId id) const override;
    void begin(ParamId id) override;
    void beginNudge(ParamId id) override;
    // A second parameter's gesture inside an edit already begun: no undo step of its own.
    void beginJoined(ParamId id) override;
    void set(ParamId id, float real) override;
    void end(ParamId id) override;

    // The matrix (a matrix edit is one undo step: begin, set slots, end), the macros' names (a rename is one
    // step) and the drawn curves (begin a curve edit, then set as the hand moves).
    ModRoute modRoute(int slot) const override;
    void setModRoute(int slot, const ModRoute& route) override;
    void beginMatrixEdit() override { recordUndoBoundary(); }
    void endMatrixEdit() override { dropIfUnchanged(); }
    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;
    hba::dsp::Curve modCurve(int mod) const override;
    void setModCurve(int mod, const hba::dsp::Curve& curve) override;
    void beginCurveEdit() override { recordUndoBoundary(); }

    SceneMatrix sceneMatrix() const override { return processor_.matrix.get(); }
    void beginSceneEdit() override { recordUndoBoundary(); }
    void setSceneMatrix(const SceneMatrix& next) override;
    void endSceneEdit() override { dropIfUnchanged(); }
    void optimizeVoiceLeading() override;
    void resetSceneMatrix() override;
    bool captureHeldChord(int sceneIndex) override;
    void jumpToScene(int sceneIndex) override;

    const TelemetrySnapshot& visuals() const override { return visuals_; }
    void refreshVisuals() override;
    hba::core::MidiLearn* midiLearn() const override { return &processor_.midiLearn().table(); }

    void setAudition(bool active) override { processor_.setAudition(active); }
    ui::ResampleState resampleState() const override { return processor_.resampler.state(); }
    void startResample() override;
    void dragResampledWav() override;
    void dragExportedMidi() override;

    // Each factory or user preset's fingerprint for the library: its sound, rendered through the engine on a worker.
    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    std::string presetName() const override { return processor_.presets.currentName(); }
    std::vector<ui::PresetEntry> presets() const override { return processor_.presets.entries(); }
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override {
        const auto current = processor_.presets.currentName();
        saveDialog_.open(
            current.empty() ? std::string("Custom Torus") : current,
            [this](const std::string& name, bool replace) { return processor_.presets.save(name, replace); },
            dragSource_);
    }

    // The player's favourites and saved shapes, kept in their user library across sessions.
    std::vector<std::string> favourites() const override { return library_.favourites(); }
    bool setFavourites(const std::vector<std::string>& keys) override { return library_.setFavourites(keys); }
    std::vector<hba::kit::Shape> userShapes() const override { return library_.shapes(); }
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override { return library_.setShapes(shapes); }
    hba::kit::ShapeLibrary shapeLibrary() const override { return library_.shapeLibrary(); }
    bool setShapeLibrary(const hba::kit::ShapeLibrary& library) override { return library_.setShapeLibrary(library); }

    bool canUndo() const override { return processor_.history.canUndo(); }
    bool canRedo() const override { return processor_.history.canRedo(); }
    void undo() override;
    void redo() override;
    bool isSlotB() const override { return processor_.history.isSlotB(); }
    void toggleAB() override;
    void copyAB() override;

    // Mutate's amount lives in the session (hba/host/mutate_amount.h); a variation is measured as a held note plays.
    float mutateAmount() const override;
    void setMutateAmount(float amount) override;
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    // Two bars of the held F2 the loop bounces play, at 2x at `params` with the matrix, curves and chord scenes as they
    // are: what mutateLevel measures.
    hba::core::Level noteLevel(const Params& params) const;

    // How long what is set must hold still before a finished (or running) resample of something else is made stale:
    // a knob turned re-renders, automation that keeps moving does not cancel every render.
    static constexpr double kExportSettleMs = 150.0;

  private:
    using Snapshot = PluginProcessor::HistorySnapshot;
    // Invalidates the resample once what is set has moved away from what it rendered and held still (above).
    void keepResampleCurrent();
    Snapshot captureSnapshot() const;
    void applySnapshot(const Snapshot& snapshot);
    void recordUndoBoundary();
    void dropIfUnchanged();
    void readMatrix();
    void setInGesture(ParamId id, float real);

    PluginProcessor& processor_;
    std::array<juce::RangedAudioParameter*, kParamCount> params_{};
    juce::Component* dragSource_ = nullptr;
    TelemetrySnapshot visuals_{};
    // The matrix and the names as the processor last had them, read once a frame.
    ModRoutes routes_ = defaultRoutes();
    MacroNames names_ = defaultMacroNames();
    std::uint64_t routesRevision_ = 0;
    hba::host::UserLibrary library_{"Torus Glide"};
    hba::host::PresetSaveDialog saveDialog_;
    bool applyingSnapshot_ = false;
    int gestureDepth_ = 0;
    bool gesturePushedHistory_ = false;
    // What the resample would render now, and since when (message thread only).
    std::uint64_t resampleSeenKey_ = 0;
    double resampleSeenAt_ = 0.0;
};

} // namespace tg
