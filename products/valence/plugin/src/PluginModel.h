// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"
#include "vl/ui/model.h"

#include <hba/host/preset_save_dialog.h>

#include <array>
#include <memory>

namespace vl {

class PluginModel final : public ui::Model {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    float get(ParamId id) const override;
    void begin(ParamId id) override;
    void beginNudge(ParamId id) override;
    void beginPair(ParamId a, ParamId b) override;
    void beginJoined(ParamId id) override;
    void set(ParamId id, float real) override;
    void end(ParamId id) override;
    void endPair(ParamId a, ParamId b) override;

    hba::dsp::Curve customLfoCurve(int lane) const override { return processor_.curves.get(lane); }
    void beginCurveEdit() override { recordUndoBoundary(); }
    void setCustomLfoCurve(int lane, const hba::dsp::Curve& curve) override { processor_.curves.set(lane, curve); }

    std::string macroName(int k) const override {
        return k >= 0 && k < kMacroCount ? processor_.macroNames()[static_cast<std::size_t>(k)] : std::string();
    }
    void setMacroName(int k, const std::string& name) override;
    std::vector<std::string> favourites() const override;
    bool setFavourites(const std::vector<std::string>& names) override;

    std::vector<hba::kit::Shape> userShapes() const override;
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override;
    hba::kit::ShapeLibrary shapeLibrary() const override;
    bool setShapeLibrary(const hba::kit::ShapeLibrary& library) override;

    ModSlot modSlot(int index) const override {
        const auto& m = processor_.modMatrix();
        return (index >= 0 && index < kModSlotCount) ? m[static_cast<std::size_t>(index)] : ModSlot{};
    }
    void beginMatrixEdit() override { recordUndoBoundary(); }
    void endMatrixEdit() override { processor_.history.dropIfUnchanged(captureSnapshot()); }
    void setModSlot(int index, const ModSlot& slot) override { processor_.setModSlot(index, slot); }
    std::string userWavName() const override { return processor_.userWavName(); }
    // A dropped WAV, as one undo step.
    bool importUserWav(const juce::File& file);

    const StageScope* stageScope() const override { return &processor_.engine().stageScope(); }
    double sampleRate() const override { return processor_.engine().sampleRate(); }

    void refreshVisuals() override { visuals_ = processor_.telemetry.read(); }
    hba::core::MidiLearn* midiLearn() const override { return &processor_.midiLearn().table(); }
    const TelemetrySnapshot& visuals() override { return visuals_; }

    std::string presetName() const override { return processor_.presets.currentName(); }
    std::vector<ui::PresetInfo> presets() const override { return processor_.presets.entries(); }
    bool presetParams(int index, Params& out) const override { return processor_.presets.params(index, out); }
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

    // Mutate's amount lives in the session (hba/host/mutate_amount.h); a variation is measured as a held note plays.
    float mutateAmount() const override;
    void setMutateAmount(float amount) override;
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    // A held C3 at `params` with the matrix, LFO curves and the player's WAV table as they are, at the session's rate
    // and Quality: what mutateLevel measures.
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
    hba::host::PresetSaveDialog saveDialog_;
};

} // namespace vl
