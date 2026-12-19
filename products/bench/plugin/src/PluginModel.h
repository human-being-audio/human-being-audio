// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginProcessor.h"
#include "bn/renamed.h"
#include "bn/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>

namespace bn {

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

    MapCurve lutCurve() const override { return processor_.matrix.lutCurve(); }
    void setLutCurve(const MapCurve& curve) override;
    void beginLutEdit() override { recordUndoBoundary(); }
    void endLutEdit() override { dropIfUnchanged(); }
    std::uint64_t lutRevision() const override { return processor_.matrix.lutRevision(); }

    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    // Measures a candidate setting over the studio test signal so Mutate keeps level within bounds.
    hba::core::Level signalLevel(const Params& params) const;

    ui::ExportState exportState() const override { return processor_.exporter.state(); }
    void bounceExport() override;
    void dragExportedFile() override;

  private:
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    // The drawn LUT is part of the sound Undo and A/B take back.
    Snapshot captureSnapshot() const override;
    void applySnapshot(const Snapshot& snapshot) override;
    // A finished export no longer plays what is set.
    void restored() override { processor_.exporter.invalidate(); }

    ui::Visuals visuals_{};
    EngineTelemetry lastTel_{};
};

} // namespace bn
