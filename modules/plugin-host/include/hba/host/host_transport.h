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
    const bool anchored = ppq && std::isfinite(*ppq);
    const bool timed = bpm && std::isfinite(*bpm) && *bpm > 0.;
    if (!anchored && !timed && !position->getIsPlaying())
        return false;
    if (timed)
        transport.bpm = std::clamp(*bpm, 20., 400.);
    transport.ppq = anchored ? *ppq : 0.;
    if constexpr (requires { transport.hasPpq; })
        transport.hasPpq = anchored;
    transport.playing = position->getIsPlaying() && (!Continuous || anchored);
    if constexpr (requires {
                      transport.barQuarters;
                      transport.barStart;
                  }) {
        if (const auto sig = position->getTimeSignature(); sig && sig->numerator > 0 && sig->denominator > 0)
            transport.barQuarters = 4.0 * sig->numerator / sig->denominator;
        const auto start = position->getPpqPositionOfLastBarStart();
        transport.barStart = start && std::isfinite(*start) ? *start : 0.;
    }
    if constexpr (requires { transport.loop.start; }) {
        transport.loop = {};
        if (const auto points = position->getLoopPoints(); points && position->getIsLooping() && anchored &&
                                                           std::isfinite(points->ppqStart) &&
                                                           std::isfinite(points->ppqEnd))
            transport.loop = {points->ppqStart, points->ppqEnd};
    }
    return true;
}

template <typename Transport>
concept TakesBlockLength = requires(Transport& transport) { transport.blockSeconds; };

template <typename Transport> void setBlockLength(Transport& transport, double sampleRate, int numSamples) noexcept {
    if constexpr (TakesBlockLength<Transport>)
        if (sampleRate > 0.0)
            transport.blockSeconds = std::max(numSamples, 0) / sampleRate;
}
} // namespace detail

// Without a play head or position the transport is untouched. A position with no tempo, no PPQ and not playing
// counts as none: JUCE's own player gives an app one each block, with only the time. With a position but no PPQ,
// the host still plays and time begins at zero.
//
// An engine that tells a loop from a change of tempo (hba/dsp/transport_run.h) has a `blockSeconds` in its Transport
// and is told how long the host's whole block is, play head or not. One that plays round the host's loop
// (hba/dsp/song_loop.h) has a `loop` there, which is empty while the host isn't looping or doesn't say where.
template <typename Transport> bool readHostTransport(const juce::AudioPlayHead* playHead, Transport& transport) {
    static_assert(!detail::TakesBlockLength<Transport>, "Pass the sample rate and the length of the host's block");
    return detail::readPosition<false>(playHead, transport);
}
template <typename Transport>
bool readHostTransport(const juce::AudioPlayHead* playHead, Transport& transport, double sampleRate, int numSamples) {
    detail::setBlockLength(transport, sampleRate, numSamples);
    return detail::readPosition<false>(playHead, transport);
}

// For engines with a continuous clock at 20–400 BPM, playing means a real PPQ anchors
// this block. A tempo-only host advances the engine's own clock from the previous block.
template <typename Transport> bool readClockTransport(const juce::AudioPlayHead* playHead, Transport& transport) {
    static_assert(!detail::TakesBlockLength<Transport>, "Pass the sample rate and the length of the host's block");
    return detail::readPosition<true>(playHead, transport);
}
template <typename Transport>
bool readClockTransport(const juce::AudioPlayHead* playHead, Transport& transport, double sampleRate, int numSamples) {
    detail::setBlockLength(transport, sampleRate, numSamples);
    return detail::readPosition<true>(playHead, transport);
}

// Synthetic quarter-note clock for Standalone builds when no host play head provides a position.
class StandaloneClock {
  public:
    explicit constexpr StandaloneClock(double bpm = 120.0) noexcept : bpm_(bpm) {}

    void reset() noexcept { ppq_ = 0.0; }

    template <typename Transport> void advance(Transport& transport, double sampleRate, int numSamples) noexcept {
        transport.bpm = bpm_;
        transport.ppq = ppq_;
        transport.playing = true;
        if constexpr (requires { transport.hasPpq; })
            transport.hasPpq = true;
        if (sampleRate > 0.0 && numSamples > 0)
            ppq_ += (bpm_ / 60.0 / sampleRate) * static_cast<double>(numSamples);
    }

    // Reads the host's transport when present; otherwise, in Standalone, advances this clock.
    template <typename Transport>
    bool readOrAdvance(const juce::AudioPlayHead* playHead, bool standalone, Transport& transport, double sampleRate,
                       int numSamples) {
        if (readHostTransport(playHead, transport, sampleRate, numSamples))
            return true;
        if (standalone) {
            advance(transport, sampleRate, numSamples);
            return true;
        }
        return false;
    }

  private:
    double bpm_ = 120.0;
    double ppq_ = 0.0;
};

} // namespace hba::host
