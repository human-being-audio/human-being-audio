// SPDX-License-Identifier: AGPL-3.0-or-later
// The interface's model over the processor: host parameters with gestures and undo, the matrix and the macros'
// names, the Motion modulators' curves, the Imprint Cube's corners, the engine's telemetry and the measured audio,
// presets and the user's library.
#pragma once

#include "PluginProcessor.h"
#include "pf/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace pf {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    ImprintData imprint() const override { return processor_.imprint.get(); }
    std::string imprintSlotLabel(int slot) const override { return processor_.imprint.slotLabel(slot); }
    void browseImprintAudioSlot(int slot) override;
    bool captureLiveImprint(int slot) override;
    void clearImprintSlot(int slot) override;
    // A file dropped on the editor: imprinted into `slot` as one undo step. False if it could not be read.
    bool imprintFileToSlot(const juce::File& file, int slot);
    // The audio files an imprint reads: what the file dialog lists and a drop takes.
    static constexpr std::array<const char*, 4> kImprintExtensions{".wav", ".aiff", ".aif", ".flac"};
    static bool isImprintFile(const juce::File& file);

    const ui::Visuals& visuals() const override { return visuals_; }
    void refreshVisuals() override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

  private:
    // The Imprint Cube's corners and their names are part of every step.
    Snapshot captureSnapshot() const override;
    void applySnapshot(const Snapshot& snapshot) override;
    void switchToImprintCube();

    ui::Visuals visuals_{};
    juce::int64 lastUpdateTicks_ = 0;
    std::unique_ptr<juce::FileChooser> fileChooser_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace pf
