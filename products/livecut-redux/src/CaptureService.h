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
// Capture and Save run on the worker. Dragging writes synchronously on the UI thread.
class CaptureService
{
public:
    ~CaptureService();
    PhraseCapture& rolling() { return recorder; }
    const PhraseCapture& rolling() const { return recorder; }
    RollingBarCapture& bars() { return barRecorder; }
    const RollingBarCapture& bars() const { return barRecorder; }

    bool requestCapture();
    bool requestSave (const juce::File& target);
    // Each drag publishes a new stereo float WAV. Hosts may retain its path in saved sessions.
    juce::Result prepareDragWav(const juce::String& label, const juce::File& directory, juce::File& output);
    juce::Result prepareBarRangeDragWav(std::uint64_t fromSerial, std::uint64_t toSerial, const juce::File& directory,
                                        juce::File& output);
    juce::Result preparePinnedDragWav(std::uint64_t pinId, const juce::File& directory, juce::File& output);
    juce::Result prepareRecentBarsDragWav(int barCount, const juce::File& directory, juce::File& output);

    // Pinning: copies an immutable bar snapshot into one of up to kMaxPinnedBars protected slots.
    bool togglePinBar(std::uint64_t serial);
    bool unpinBar(std::uint64_t pinId);
    std::uint64_t barHistoryRevision() const noexcept;
    lc::BarHistoryView barHistoryView(std::uint64_t auditionId = 0, bool auditionIsPin = false,
                                      float auditionProgress = 0.0f) const;
    bool extractBarAudio(std::uint64_t id, bool isPin, CapturedPhrase& out) const;
    bool hasAnyBar() const noexcept;

    bool hasPhraseReady() const { return recorder.hasLatest() || captured() != nullptr; }
    bool isBusy() const { return working.load (std::memory_order_acquire); }
    std::shared_ptr<const CapturedPhrase> captured() const;
    juce::String statusText() const;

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

    enum class Operation { idle, capturing, captured, saving, saved, empty, busy, error };
    void finish (Operation, const juce::String& error = {});
    static juce::Result exportBarClip(const CapturedPhrase& audio, const lc::BarSummary& meta, int barCount,
                                      const juce::File& directory, juce::File& output);

    PhraseCapture recorder;
    RollingBarCapture barRecorder;
    mutable std::mutex snapshotMutex;
    std::shared_ptr<const CapturedPhrase> snapshot;
    std::vector<PinnedClip> pinnedClips;
    std::uint64_t nextPinId = 1;
    std::atomic<std::uint64_t> pinRevision{0};
    juce::String errorMessage;
    std::atomic<bool> working { false };
    std::atomic<Operation> operation { Operation::idle };
    juce::ThreadPool worker { 1 };
};
} // namespace livecut
