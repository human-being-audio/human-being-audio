// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"
#include "StudioHistory.h"
#include "pf/ui/model.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>
#include <string>

namespace pf {

class PluginModel final : public ui::Model {
public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    float get(ParamId id) const override;
    void begin(ParamId id) override;
    void beginNudge(ParamId id) override;
    void set(ParamId id, float real) override;
    void end(ParamId id) override;

    void refreshVisuals() override;
    const ui::Visuals& visuals() override;

    Curve laneCurve(int lane) const override;
    void setLaneCurve(int lane, const Curve& curve) override;
    void setCustomLaneCurve(int lane, const Curve& curve) override;

    ImprintData imprint() const override;
    std::string imprintLabel() const override;
    std::string imprintSlotLabel(int slot) const override;
    void browseImprintAudio() override;
    void browseImprintAudioSlot(int slot) override;
    void captureLiveImprint(int slot = 0) override;
    void clearImprint() override;
    void clearImprintSlot(int slot) override;
    bool imprintFileToSlot(const juce::File& file, int slot);

    std::string presetName() const override;
    std::vector<ui::PresetInfo> presets() const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override;

    bool canUndo() const override { return processor_.history.canUndo(); }
    bool canRedo() const override { return processor_.history.canRedo(); }
    void undo() override;
    void redo() override;
    bool isSlotB() const override { return processor_.history.isSlotB(); }
    void toggleAB() override;
    void copyAB() override;

  private:
    using Snapshot = PluginProcessor::HistorySnapshot;

    Snapshot captureSnapshot() const;
    void applySnapshot(const Snapshot& snapshot);

    PluginProcessor& processor_;
    std::array<juce::RangedAudioParameter*, kParamCount> parameters_ {};
    ui::Visuals visuals_{};
    bool applyingSnapshot_ = false;
    juce::int64 lastUpdateTicks_ = 0;
    std::unique_ptr<juce::AlertWindow> saveDialog_;
    std::unique_ptr<juce::FileChooser> fileChooser_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

}
