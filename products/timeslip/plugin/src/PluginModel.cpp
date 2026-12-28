// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include "tl/ui/preset_print.h"

#include <algorithm>

namespace tl {

namespace {
bool inHistory(ParamId id) { return id != ParamId::quality; }
using BaseModel = hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId>;
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : BaseModel(processor, inHistory) { refreshVisuals(); }

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    auto s = BaseModel::captureSnapshot();
    s.slots = processor_.slots.all();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    BaseModel::applySnapshot(snapshot);
    if (processor_.slots.all() != snapshot.slots)
        processor_.slots.setAll(snapshot.slots);
}

void PluginModel::refreshVisuals() {
    const auto now = juce::Time::getHighResolutionTicks();
    const double seconds =
        lastUpdateTicks_ == 0 ? 0.0 : juce::Time::highResolutionTicksToSeconds(now - lastUpdateTicks_);
    lastUpdateTicks_ = now;
    processor_.analysis.update(visuals_, static_cast<float>(std::min(seconds, 0.25)));
    invalidateRest();
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    return ui::presetPrintJob(all[static_cast<std::size_t>(index)], key, job);
}

} // namespace tl
