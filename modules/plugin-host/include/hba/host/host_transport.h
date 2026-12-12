// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <cmath>

namespace hba::host {

namespace detail {
template <bool Continuous, typename Transport>
bool readPosition(const juce::AudioPlayHead* playHead, Transport& transport) {
    if (playHead == nullptr)
        return false;
    const auto position = playHead->getPosition();
    if (!position)
        return false;
    const auto bpm = position->getBpm();
    const auto ppq = position->getPpqPosition();
    const bool anchored = ppq && (!Continuous || std::isfinite(*ppq));
    if constexpr (Continuous) {
        if (bpm && std::isfinite(*bpm))
            transport.bpm = std::clamp(*bpm, 20., 400.);
    } else {
        transport.bpm = bpm.orFallback(transport.bpm);
    }
    transport.ppq = anchored ? *ppq : 0.;
    transport.playing = position->getIsPlaying() && (!Continuous || anchored);
    if constexpr (requires {
                      transport.barQuarters;
                      transport.barStart;
                  }) {
        if (const auto sig = position->getTimeSignature(); sig && sig->numerator > 0 && sig->denominator > 0)
            transport.barQuarters = 4.0 * sig->numerator / sig->denominator;
        const auto start = position->getPpqPositionOfLastBarStart();
        transport.barStart = start && (!Continuous || std::isfinite(*start)) ? *start : 0.;
    }
    return true;
}
} // namespace detail

// Without a play head or position the transport is untouched. With a position but no PPQ,
// the host still plays and time begins at zero.
template <typename Transport> bool readHostTransport(const juce::AudioPlayHead* playHead, Transport& transport) {
    return detail::readPosition<false>(playHead, transport);
}

// For engines with a continuous clock at 20–400 BPM, playing means a real PPQ anchors
// this block. A tempo-only host advances the engine's own clock from the previous block.
template <typename Transport> bool readClockTransport(const juce::AudioPlayHead* playHead, Transport& transport) {
    return detail::readPosition<true>(playHead, transport);
}

} // namespace hba::host
