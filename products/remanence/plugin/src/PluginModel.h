// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginProcessor.h"
#include "rm/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace rm {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);

    const ui::Visuals& visuals() const override { return visuals_; }
    void refreshVisuals() override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    // Measures a candidate setting over the studio test signal so Mutate keeps level within bounds.
    hba::core::Level signalLevel(const Params& params) const;

  private:
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    ui::Visuals visuals_{};
    juce::int64 lastUpdateTicks_ = 0;
};

} // namespace rm
