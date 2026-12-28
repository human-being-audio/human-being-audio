// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginProcessor.h"
#include "tl/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace tl {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);

    const ui::Visuals& visuals() const override { return visuals_; }
    void refreshVisuals() override;

    SlotData slotData(int index) const override { return processor_.slots.get(index); }
    void setSlotData(int index, const SlotData& data) override { processor_.slots.set(index, data); }
    void setSlotBank(const SlotBank& bank) override { processor_.slots.setAll(bank); }
    std::uint64_t slotsRevision() const override { return processor_.slots.revision(); }
    bool slotEditing() const override { return slotEdit_; }
    void beginSlotEdit() override { this->openEdit(slotEdit_); }
    void endSlotEdit() override { this->closeEdit(slotEdit_); }
    void pressStagePad(int slot, bool down) override { processor_.postStagePad(slot, down); }

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

  protected:
    Snapshot captureSnapshot() const override;
    void applySnapshot(const Snapshot& snapshot) override;

  private:
    ui::Visuals visuals_{};
    juce::int64 lastUpdateTicks_ = 0;
    bool slotEdit_ = false;
};

} // namespace tl
