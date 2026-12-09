// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"
#include "ts/ui/model.h"

#include <hba/host/preset_save_dialog.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>
#include <string>

namespace ts {

class PluginModel final : public ui::Model {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    float get(ParamId id) const override;
    void begin(ParamId id) override;
    void beginNudge(ParamId id) override;
    void beginJoined(ParamId id) override;
    void beginPair(ParamId a, ParamId b) override;
    void set(ParamId id, float real) override;
    void end(ParamId id) override;
    void endPair(ParamId a, ParamId b) override;

    ModRoute modRoute(int slot) const override;
    void beginMatrixEdit() override { recordUndoBoundary(); }
    void endMatrixEdit() override { processor_.history.dropIfUnchanged(captureSnapshot()); }
    void setModRoute(int slot, const ModRoute& route) override;

    hba::dsp::Curve modCurve(int mod) const override { return processor_.curves.get(mod); }
    void beginCurveEdit() override { recordUndoBoundary(); }
    void setModCurve(int mod, const hba::dsp::Curve& curve) override;

    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;

    std::vector<std::string> favourites() const override;
    bool setFavourites(const std::vector<std::string>& names) override;
    std::vector<hba::kit::Shape> userShapes() const override;
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override;
    hba::kit::ShapeLibrary shapeLibrary() const override;
    bool setShapeLibrary(const hba::kit::ShapeLibrary& library) override;

    void refreshVisuals() override;
    const TelemetrySnapshot& visuals() const override { return visuals_; }
    const Terrain& activeTerrain() const override;
    std::uint64_t terrainGeneration() const override;
    std::string userSampleName() const override { return processor_.samples.name(); }
    bool hasUserSample() const override { return processor_.samples.hasSample(); }

    void setTouchPlay(bool active, float x, float y, int midiNote, int chordMode = 0) override;
    void openSampleBrowser() override;
    void clearUserSample() override;
    bool importSampleFile(const juce::File& file);
    bool isDraggingFileOver() const override { return draggingFileOver_; }
    void setDraggingFileOver(bool over) { draggingFileOver_ = over; }

    ui::BounceState bounceState() const override { return processor_.bouncer.state(); }
    void prepareWavBounce(bool force = false) override;
    void startWavDrag() override;
    void setDragSource(juce::Component* source) { dragSource_ = source; }

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    hba::core::MidiLearn* midiLearn() const override { return &processor_.midiLearn().table(); }
    std::string presetName() const override { return processor_.presets.currentName(); }
    std::vector<ui::PresetInfo> presets() const override { return processor_.presets.entries(); }
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override;

    bool canUndo() const override { return processor_.history.canUndo(); }
    bool canRedo() const override { return processor_.history.canRedo(); }
    void undo() override;
    void redo() override;
    bool isSlotB() const override { return processor_.history.isSlotB(); }
    void toggleAB() override;
    void copyAB() override;

    float mutateAmount() const override;
    void setMutateAmount(float amount) override;
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    hba::core::Level noteLevel(const Params& params) const;

  private:
    using Snapshot = PluginProcessor::HistorySnapshot;

    Snapshot captureSnapshot() const;
    void applySnapshot(const Snapshot& snapshot);
    void recordUndoBoundary();

    PluginProcessor& processor_;
    std::array<juce::RangedAudioParameter*, kParamCount> params_{};
    TelemetrySnapshot visuals_{};
    mutable std::shared_ptr<const Terrain> cachedUserTerrain_;
    bool applyingSnapshot_ = false;
    bool draggingFileOver_ = false;
    int gestureDepth_ = 0;
    juce::Component* dragSource_ = nullptr;
    hba::host::PresetSaveDialog saveDialog_;
    std::unique_ptr<juce::FileChooser> fileChooser_;
};

} // namespace ts
