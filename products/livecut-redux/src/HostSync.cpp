// SPDX-License-Identifier: GPL-3.0-or-later

#include "HostSync.h"

#include <cmath>

namespace livecut
{

std::optional<HostSync> hostSync (const juce::AudioPlayHead::PositionInfo& info)
{
    const auto ppq = info.getPpqPosition();
    const auto bpm = info.getBpm();
    const auto meter = info.getTimeSignature();

    if (! info.getIsPlaying() || ! ppq || ! bpm || ! meter)
        return std::nullopt;

    // A tempo or time signature that gives a bar no length can't be followed either.
    if (! std::isfinite (*ppq) || ! std::isfinite (*bpm) || ! (*bpm > 0.0) || meter->numerator <= 0 || meter->denominator <= 0)
        return std::nullopt;

    HostSync sync;
    sync.timing.bpm = *bpm;
    sync.timing.beatsPerBar = 4.0 * meter->numerator / meter->denominator;

    // Hosts that don't report where the bar started are taken to have kept the
    // same meter from the start of the song, which is what JUCE documents.
    const auto barStart = info.getPpqPositionOfLastBarStart()
                              .orFallback (std::floor (*ppq / sync.timing.beatsPerBar) * sync.timing.beatsPerBar);
    sync.position.beatsIntoBar = *ppq - barStart;
    sync.position.bar = info.getBarCount()
                            .orFallback (static_cast<std::int64_t> (std::llround (barStart / sync.timing.beatsPerBar)));
    // The loop brace, while the host plays toward its end: the host wraps before the end's place comes.
    if (const auto loop = info.getLoopPoints(); info.getIsLooping() && loop && std::isfinite(loop->ppqStart) &&
                                                std::isfinite(loop->ppqEnd) && loop->ppqEnd > loop->ppqStart &&
                                                *ppq < loop->ppqEnd)
        sync.beatsToLoopEnd = loop->ppqEnd - *ppq;
    return sync;
}

} // namespace livecut
