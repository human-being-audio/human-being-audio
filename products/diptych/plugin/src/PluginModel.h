// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The interface's model over the processor: host parameters with gestures and undo, the matrix and the macros'
// names, the Motion modulators' curves, the engine's telemetry and the measured audio,
// presets and the user's library.
#pragma once

#include "PluginProcessor.h"
#include "dp/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace dp {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);

    const ui::Visuals& visuals() const override { return visuals_; }
    void refreshVisuals() override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    hba::core::Level signalLevel(const Params& params) const;

  private:
    ui::Visuals visuals_{};
    juce::int64 lastUpdateTicks_ = 0;
};

} // namespace dp
