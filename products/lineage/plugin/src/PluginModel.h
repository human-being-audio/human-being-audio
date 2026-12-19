// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginProcessor.h"
#include "ln/renamed.h"
#include "ln/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>

namespace ln {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    void refreshVisuals() override;
    const ui::Visuals& visuals() override { return visuals_; }

    void setModCurve(int mod, const Curve& curve) override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    ui::PrintState printState() const override { return processor_.printStore.state(); }
    std::uint64_t printRevision() const override { return processor_.printStore.revision(); }
    std::string printLabel() const override { return processor_.printStore.label(); }
    std::array<float, PrintBuffer::kWaveformPoints> printPeaks() const override { return peaks_; }
    bool canStepBackPrint() const override { return processor_.printStore.canStepBack(); }
    bool hasClearablePrint() const override { return processor_.printStore.hasClearablePrint(); }
    void triggerPrint(bool stackGeneration) override;
    void stepBackPrint() override;
    void clearPrint() override;
    void loadAudioFile() override;
    bool loadAudioFile(const juce::File& file);

    ui::ResampleState resampleState() const override { return processor_.resampler.state(); }
    void resample() override;
    void dragResampledFile() override;
    void setAudition(bool down) override { processor_.setAudition(down); }

    // A variation is measured as a held note plays.
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    // A bar of the held F1 the library's prints play, at 2x at `params` with the matrix, curves and print as they are:
    // what mutateLevel measures.
    hba::core::Level noteLevel(const Params& params) const;

  private:
    // The print is part of the sound Undo and A/B take back.
    Snapshot captureSnapshot() const override;
    void applySnapshot(const Snapshot& snapshot) override;
    // A finished resample no longer plays what is set.
    void restored() override { processor_.resampler.invalidate(); }

    ui::Visuals visuals_{};
    std::array<float, PrintBuffer::kWaveformPoints> peaks_{};
    std::uint64_t lastPrintRev_ = ~std::uint64_t{0};
    bool cachedHasPrint_ = false;
    int cachedPrintGen_ = 0;
    int cachedPrintRoot_ = 29;
    juce::int64 lastUpdateTicks_ = 0;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace ln
