// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

namespace hba::host {

// Reads the host's tempo, position and play state into an engine's transport (bpm, ppq, playing). A tempo the host
// does not give keeps the transport's own, a position it does not give is the start. False, and the transport
// untouched, where there is no position to read: no play head, or a standalone app's.
template <typename Transport> bool readHostTransport(const juce::AudioPlayHead* playHead, Transport& transport) {
    if (playHead == nullptr)
        return false;
    const auto position = playHead->getPosition();
    if (!position)
        return false;
    transport.bpm = position->getBpm().orFallback(transport.bpm);
    transport.ppq = position->getPpqPosition().orFallback(0.0);
    transport.playing = position->getIsPlaying();
    return true;
}

} // namespace hba::host
