// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginProcessor.h"
#include "vl/ui/model.h"

#include <hba/host/studio_plugin_model.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>

namespace vl {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    hba::dsp::Curve customLfoCurve(int lane) const override { return processor_.curves.get(lane); }
    void setCustomLfoCurve(int lane, const hba::dsp::Curve& curve) override { processor_.curves.set(lane, curve); }

    std::string macroName(int k) const override {
        return k >= 0 && k < kMacroCount ? processor_.macroNames()[static_cast<std::size_t>(k)] : std::string();
    }
    void setMacroName(int k, const std::string& name) override;

    ModSlot modSlot(int index) const override {
        const auto& m = processor_.modMatrix();
        return (index >= 0 && index < kModSlotCount) ? m[static_cast<std::size_t>(index)] : ModSlot{};
    }
    void setModSlot(int index, const ModSlot& slot) override { processor_.setModSlot(index, slot); }
    std::string userWavName() const override { return processor_.userWavName(); }
    // A dropped WAV, as one undo step. One that does not load says why in a dialog.
    bool importUserWav(const juce::File& file);

    const StageScope* stageScope() const override { return &processor_.engine().stageScope(); }
    double sampleRate() const override { return processor_.engine().sampleRate(); }
    void setTouchPlay(bool active, int midiNote, int chordMode = 0) override {
        processor_.setTouchPlay(active, midiNote, chordMode);
    }

    void refreshVisuals() override { visuals_ = processor_.telemetry.read(); }
    const TelemetrySnapshot& visuals() override { return visuals_; }

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    void savePreset() override { savePresetAs("Custom HBA-2X9"); }

    // A variation is measured as a held note plays.
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    // A held C3 at `params` with the matrix, LFO curves and the player's WAV table as they are, at the session's rate
    // and Quality: what mutateLevel measures.
    hba::core::Level noteLevel(const Params& params) const;

  private:
    // The matrix is part of the sound Undo and A/B take back.
    Snapshot captureSnapshot() const override;
    void applySnapshot(const Snapshot& snapshot) override;

    TelemetrySnapshot visuals_{};
};

} // namespace vl
