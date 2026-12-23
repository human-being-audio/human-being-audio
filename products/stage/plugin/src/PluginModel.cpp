// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include "st/ui/preset_print.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace st {

PluginModel::PluginModel(PluginProcessor& processor) : StudioPluginModel(processor, [](ParamId) { return true; }) {
    refreshVisuals();
}

void PluginModel::refreshVisuals() {
    const auto now = juce::Time::getHighResolutionTicks();
    const double seconds =
        lastUpdateTicks_ == 0 ? 0.0 : juce::Time::highResolutionTicksToSeconds(now - lastUpdateTicks_);
    lastUpdateTicks_ = now;
    visuals_.take(processor_.telemetry.read(), static_cast<float>(std::min(seconds, 0.25)));
    visuals_.connected = processor_.screenConnected();
    invalidateRest();
}

#if JUCE_MAC && !JUCE_IOS
bool PluginModel::canOpenScreen() const { return true; }
void PluginModel::openScreen() {
    if (!opener_.isRunning())
        opener_.start(juce::StringArray{"/usr/bin/open", "-a", "Stage Screen"});
}
#else
bool PluginModel::canOpenScreen() const { return false; }
void PluginModel::openScreen() {}
#endif

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    return ui::presetPrintJob(all[static_cast<std::size_t>(index)], key, job);
}

} // namespace st
