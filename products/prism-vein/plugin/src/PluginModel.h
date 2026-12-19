// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The interface's model over the processor: host parameters with gestures and undo, the matrix and the macros'
// names, the Motion modulators' curves, the chords, the engine's telemetry, presets and the user's library.
#pragma once

#include "PluginProcessor.h"
#include "pv/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <optional>

namespace pv {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);

    void setModRoute(int slot, const ModRoute& route) override;

    Chords chords() const override;
    void setChord(int slot, const Chord& chord) override;
    bool captureHeldChord(int slot) override;

    const TelemetrySnapshot& visuals() const override { return visuals_; }
    void refreshVisuals() override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    hba::core::Level signalLevel(const Params& params) const;

    void savePreset() override { savePresetAs("My Prism"); }

  private:
    // The chords are part of every step.
    Snapshot captureSnapshot() const override;
    void applySnapshot(const Snapshot& snapshot) override;

    TelemetrySnapshot visuals_{};
    // The chords as the processor last had them, read again only when they have changed.
    mutable Chords chords_ = defaultChords();
    mutable std::optional<std::uint64_t> chordsRevision_;
};

} // namespace pv
