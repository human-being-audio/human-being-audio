// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"
#include "ct/ui/model.h"

#include <hba/host/preset_save_dialog.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <string>

namespace ct {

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

    hba::dsp::Curve freeCurve(int lane) const override { return processor_.freeCurves.get(lane); }
    void beginFreeEdit() override { recordUndoBoundary(); }
    void endFreeEdit() override { processor_.history.dropIfUnchanged(captureSnapshot()); }
    void setFreeCurve(int lane, const hba::dsp::Curve& curve) override;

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

    void setTouchPlay(bool active, int midiNote, int chordMode = 0) override;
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
    bool applyingSnapshot_ = false;
    juce::Component* dragSource_ = nullptr;
    hba::host::PresetSaveDialog saveDialog_;
};

} // namespace ct
