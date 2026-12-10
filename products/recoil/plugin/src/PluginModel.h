// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"
#include "rc/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace rc {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    const ui::Visuals& visuals() const override { return visuals_; }
    void refreshVisuals() override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    bool hasUserSample() const override { return processor_.samples.hasSample(); }
    std::string userSampleName() const override { return processor_.samples.name(); }
    bool fileDragActive() const override { return fileDragActive_; }
    void browseUserSample() override;
    void clearUserSample() override;
    void pinLiveCapture() override;
    void selectHitSlot(int slot) override { processor_.selectHitSlot(slot); }
    void auditionHit() override { processor_.auditionHit(); }

    hba::kit::DragOut::Status wavExportStatus() const override;
    void renderPhraseWav() override;
    void dragPhraseWav() override;
    void dragPhraseMidi() override;

    void setDragSource(juce::Component* source) noexcept { dragSource_ = source; }
    void setFileDragActive(bool active) noexcept { fileDragActive_ = active; }
    bool loadSampleFile(const juce::File& file);

  private:
    void applySnapshot(const Snapshot& snapshot) override;
    // A finished bounce no longer plays what is set.
    void restored() override { processor_.bouncer.invalidate(); }
    std::uint64_t currentBounceKey() const;
    void keepBounceCurrent();

    ui::Visuals visuals_{};
    bool fileDragActive_ = false;
    juce::int64 lastUpdateTicks_ = 0;
    juce::Component* dragSource_ = nullptr;
    std::uint64_t bounceSeenKey_ = 0;
    double bounceSeenAtMs_ = 0.0;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace rc
