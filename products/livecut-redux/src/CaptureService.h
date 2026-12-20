// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "PhraseCapture.h"
#include "RollingBarCapture.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <lc/bar_history.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace livecut
{
// Synchronous WAV drag-out and pinned-bar management over the lock-free rolling recorders.
class CaptureService
{
  public:
    PhraseCapture& rolling() { return recorder; }
    const PhraseCapture& rolling() const { return recorder; }
    RollingBarCapture& bars() { return barRecorder; }
    const RollingBarCapture& bars() const { return barRecorder; }

    // Each drag publishes a new stereo float WAV. Hosts may retain its path in saved sessions.
    juce::Result prepareDragWav(const juce::String& label, const juce::File& directory, juce::File& output);
    juce::Result prepareBarRangeDragWav(std::uint64_t fromSerial, std::uint64_t toSerial, const juce::File& directory,
                                        juce::File& output);
    juce::Result preparePinnedDragWav(std::uint64_t pinId, const juce::File& directory, juce::File& output);
    juce::Result prepareHitDragWav(std::uint64_t id, bool pinned, double fraction, const juce::File& dir,
                                   juce::File& output);
    juce::Result prepareRecentBarsDragWav(int barCount, const juce::File& directory, juce::File& output);

    // Pinning: copies an immutable bar snapshot into one of up to kMaxPinnedBars protected slots.
    bool togglePinBar(std::uint64_t serial);
    bool unpinBar(std::uint64_t pinId);
    std::uint64_t barHistoryRevision() const noexcept;
    lc::BarHistoryView barHistoryView(std::uint64_t auditionId = 0, bool auditionIsPin = false,
                                      float auditionProgress = 0.0f) const;
    bool extractBarAudio(std::uint64_t id, bool isPin, CapturedPhrase& out) const;
    bool hasAnyBar() const noexcept;

    bool hasPhraseReady() const { return recorder.hasLatest(); }

    // Never call from the audio callback.
    static juce::Result writeWav(const CapturedPhrase&, const juce::File& target, double bpm = 0.0,
                                 double totalBeats = 0.0, double beatsPerBar = 4.0);

  private:
    struct PinnedClip {
        std::uint64_t pinId = 0;
        std::uint64_t sourceSerial = 0;
        lc::BarSummary meta;
        std::shared_ptr<const CapturedPhrase> audio;
    };

    static juce::Result exportBarClip(const CapturedPhrase& audio, const lc::BarSummary& meta, int barCount,
                                      const juce::File& directory, juce::File& output);

    PhraseCapture recorder;
    RollingBarCapture barRecorder;
    mutable std::mutex snapshotMutex;
    std::vector<PinnedClip> pinnedClips;
    std::uint64_t nextPinId = 1;
    std::atomic<std::uint64_t> pinRevision{0};
};
} // namespace livecut
