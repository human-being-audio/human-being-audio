// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <chrono>
#include <thread>

namespace hba::host::test {

// Some hosts call process back to back while still advertising real time.
enum class Playback { device, accelerated, offline };

template <typename Play>
void playBlocks(juce::AudioProcessor& processor, Playback mode, int frames, int block, double rate, Play play) {
    processor.setNonRealtime(mode == Playback::offline);
    const auto start = std::chrono::steady_clock::now();
    for (int at = 0; at < frames; at += block) {
        if (mode == Playback::device)
            std::this_thread::sleep_until(start + std::chrono::duration<double>(at / rate));
        play(at, std::min(block, frames - at));
    }
}

} // namespace hba::host::test
