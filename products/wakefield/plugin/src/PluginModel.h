// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginProcessor.h"
#include "wk/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <string>

namespace wk {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);

    const ui::Visuals& visuals() const override { return visuals_; }
    void refreshVisuals() override;
    void strike(float amplitude = 1.6f) override { processor_.triggerStrike(amplitude); }
    void damp() override { processor_.triggerDamp(); }
    std::string backendDeviceName() const override { return processor_.backendDeviceName(); }
    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

  private:
    ui::Visuals visuals_{};
    juce::int64 lastUpdateTicks_ = 0;
};

} // namespace wk
