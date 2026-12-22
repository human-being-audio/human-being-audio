// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include "xd/ui/preset_print.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace xd {

namespace {
// Undo and A/B hold the sound, not the CPU: Quality is never recorded, restored or compared.
bool inHistory(ParamId id) { return id != ParamId::quality; }

} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : StudioPluginModel(processor, inHistory) { refreshVisuals(); }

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

} // namespace xd
