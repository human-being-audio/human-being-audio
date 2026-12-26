// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The order an Audio Unit lists its parameters in, by which a host may keep automation.

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <string>
#include <tuple>
#include <vector>

namespace hba::host {

// The parameters' IDs as JUCE's wrapper sorts them (juce_audio_plugin_client_AU_1.mm, GetParameterList): by version
// hint, then by the hash of the ID with its sign bit cleared.
inline std::vector<std::string> audioUnitOrder(const juce::AudioProcessor& processor) {
    std::vector<std::tuple<int, juce::uint32, std::string>> sorted;
    for (const auto* parameter : processor.getParameters())
        if (const auto* hosted = dynamic_cast<const juce::HostedAudioProcessorParameter*>(parameter)) {
            const auto id = hosted->getParameterID();
            sorted.emplace_back(parameter->getVersionHint(), static_cast<juce::uint32>(id.hashCode()) & 0x7fffffffu,
                                id.toStdString());
        }
    std::sort(sorted.begin(), sorted.end());
    std::vector<std::string> ids;
    ids.reserve(sorted.size());
    for (const auto& entry : sorted)
        ids.push_back(std::get<2>(entry));
    return ids;
}

} // namespace hba::host
