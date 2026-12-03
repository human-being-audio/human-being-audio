// SPDX-License-Identifier: AGPL-3.0-or-later
// Background worker thread for Continuum: Giant-FFT Time Sculpture (cached forward FFT so parameter tweaks
// re-sculpt rapidly), asynchronous User WAV Corpus 6x6 auto-segmentation, and Capture B WAV import.
#pragma once

#include "cn/engine.h"
#include "cn/sculpt.h"
#include "cn/ui/model.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace cn {

class SculptStore final : private juce::Thread {
  public:
    using OnPublishSculpt = std::function<void(SculptHandle)>;
    using OnPublishCorpus = std::function<void(CorpusHandle)>;
    using OnPublishCaptureB = std::function<void(CaptureBHandle)>;

    SculptStore(OnPublishSculpt onSculpt, OnPublishCorpus onCorpus, OnPublishCaptureB onCapB);
    ~SculptStore() override;

    ui::SculptState state() const noexcept { return state_.load(std::memory_order_acquire); }
    std::uint64_t revision() const noexcept { return revision_.load(std::memory_order_acquire); }
    std::string label() const;
    std::array<std::uint8_t, kSculptHeatCols * kSculptHeatRows> heatmap() const;
    std::array<SculptBuffer::PeakShift, 16> shifts() const;
    int shiftCount() const noexcept { return shiftCount_.load(std::memory_order_acquire); }

    SculptHandle currentSculpt() const;
    CorpusHandle currentUserCorpus() const;
    bool hasUserCorpus() const noexcept { return hasUserCorpus_.load(std::memory_order_acquire); }
    std::string userCorpusLabel() const;

    // Captures raw PCM (from Engine capture ring or audition stem), runs Giant-FFT analysis + sculpt asynchronously.
    void submitCapture(std::vector<float> left, std::vector<float> right, double sampleRate, double bpm, int bars,
                       SculptMode mode, double delayWarp, double echoRate, double sculptSpread, double sculptAmpWeight,
                       std::string label);

    // Where live captures are kept, and the file one is kept in: named by its audio, so the same audio is written
    // once.
    static juce::File captureDirectory();
    static juce::File captureFileFor(const std::vector<float>& left, const std::vector<float>& right, double sampleRate,
                                     const std::string& label);
    // Writes a live capture to `file` as a float WAV, unless it is already there. Called before a session refers to
    // the file, so a session saved, or a plug-in closed, before the sculpture is ready still finds it.
    static bool saveCapture(const juce::File& file, const std::vector<float>& left, const std::vector<float>& right,
                            double sampleRate);

    // Sculpts a capture written by submitCapture again, as a capture: no User Corpus or Capture B.
    bool loadCapture(const juce::File& file, double targetSampleRate, double bpm, int bars, SculptMode mode,
                     double delayWarp, double echoRate, double sculptSpread, double sculptAmpWeight, std::string label);

    // Re-sculpts instantly from cached forward Giant-FFT source when sculpt parameters move!
    void requestResculpt(SculptMode mode, double delayWarp, double echoRate, double sculptSpread,
                         double sculptAmpWeight);

    // Loads WAV/AIFF/FLAC and builds Sculpt, User Corpus (6x6), and Capture B asynchronously on the worker thread!
    bool loadAudioFile(const juce::File& file, double targetSampleRate, int fftSize, double bpm, int bars,
                       SculptMode mode, double delayWarp, double echoRate, double sculptSpread, double sculptAmpWeight);

    // Rebuilds cached User Corpus & Capture B when Quality (1024 <-> 2048 pt) or sample rate changes!
    void rebuildUserAudioForFft(int fftSize, double targetSampleRate);

    void browseAudioFileAsync(std::function<void(const juce::File&)> onChosen);

    void clearSculpt();
    void clearUserCorpus();
    bool waitForIdle(int timeoutMs = 5000);

  private:
    struct SculptJob {
        bool hasNewPcm = false;
        std::vector<float> left;
        std::vector<float> right;
        double sampleRate = 48000.0;
        double bpm = 172.0;
        int bars = 2;
        std::string label{"Captured Loop"};
        SculptMode mode = SculptMode::groupDelay;
        double delayWarp = 0.45;
        double echoRate = 4.0;
        double sculptSpread = 0.45;
        double sculptAmpWeight = 0.55;
        std::uint64_t ticket = 0;
    };

    struct CorpusJob {
        std::vector<float> rawL;
        std::vector<float> rawR;
        double srcSampleRate = 48000.0;
        double targetSampleRate = 48000.0;
        int fftSize = 2048;
        std::string label;
        std::uint64_t ticket = 0;
    };

    void run() override;
    void commitSculpt(SculptBuffer buf, std::uint64_t ticket);

    OnPublishSculpt onSculpt_;
    OnPublishCorpus onCorpus_;
    OnPublishCaptureB onCapB_;

    mutable juce::CriticalSection lock_;
    std::shared_ptr<SculptSource> cachedSource_;
    SculptHandle currentSculpt_;
    CorpusHandle currentCorpus_;
    std::string userCorpusLabel_;
    std::vector<float> cachedUserL_;
    std::vector<float> cachedUserR_;
    double cachedUserSr_ = 48000.0;
    SculptJob pendingJob_;
    bool hasPendingJob_ = false;
    CorpusJob pendingCorpusJob_;
    bool hasPendingCorpusJob_ = false;
    juce::WaitableEvent wakeEvent_;

    std::atomic<std::uint64_t> ticketCounter_{0};
    std::atomic<std::uint64_t> corpusTicketCounter_{0};
    std::atomic<std::uint64_t> revision_{0};
    std::atomic<ui::SculptState> state_{ui::SculptState::idle};
    std::atomic<int> shiftCount_{0};
    std::atomic<bool> hasUserCorpus_{false};

    std::unique_ptr<juce::FileChooser> chooser_;
    std::shared_ptr<bool> alive_{std::make_shared<bool>(true)};
};

} // namespace cn
