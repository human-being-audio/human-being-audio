// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"
#include "cn/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace cn {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    void set(ParamId id, float real) override;

    void refreshVisuals() override;
    const ui::Visuals& visuals() override { return visuals_; }

    ModRoute modRoute(int slot) const override;
    void setModRoute(int slot, const ModRoute& route) override;
    void setModCurve(int mod, const Curve& curve) override;

    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    ui::SculptState sculptState() const override { return processor_.sculptStore.state(); }
    std::uint64_t sculptRevision() const override { return processor_.sculptStore.revision(); }
    std::string sculptLabel() const override { return processor_.sculptStore.label(); }
    std::array<std::uint8_t, kSculptHeatCols * kSculptHeatRows> sculptHeatmap() const override {
        return processor_.sculptStore.heatmap();
    }
    std::array<SculptBuffer::PeakShift, 16> sculptShifts() const override { return processor_.sculptStore.shifts(); }
    int sculptShiftCount() const override { return processor_.sculptStore.shiftCount(); }
    bool hasUserCorpus() const override { return processor_.sculptStore.hasUserCorpus(); }
    std::string corpusLabel() const override;

    void triggerCaptureSculpt() override { processor_.triggerCaptureSculpt(); }
    void triggerCaptureB() override { processor_.triggerCaptureB(); }
    void clearUserCorpus() override { processor_.clearUserAudio(); }
    void browseAudioFile() override;
    bool loadAudioFile(const juce::File& file);

    ui::ExportState exportState() const override { return processor_.exporter.state(); }
    void bounceExport() override;
    void dragExportedFile() override;

  private:
    // A finished export no longer plays what is set.
    void restored() override { processor_.exporter.invalidate(); }

    ui::Visuals visuals_{};
    TelemetrySnapshot lastTel_{};
};

} // namespace cn
