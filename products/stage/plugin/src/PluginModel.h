// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The interface's model over the processor: host parameters with gestures and undo, the matrix and the macros'
// names, the Motion modulators' curves, the engine's telemetry, what the track plays, presets and the user's library.
#pragma once

#include "PluginProcessor.h"
#include "st/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace st {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);

    const ui::Visuals& visuals() const override { return visuals_; }
    void refreshVisuals() override;

    int trackRole() const override { return processor_.role(); }
    void setTrackRole(int role) override { processor_.setRole(role); }
    bool canOpenScreen() const override;
    void openScreen() override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

  private:
    ui::Visuals visuals_{};
    juce::int64 lastUpdateTicks_ = 0;
    juce::ChildProcess opener_;
};

} // namespace st
