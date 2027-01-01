// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "vn/engine.h"
#include "vn/sample.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace vn {

// The loader prepares the sound and its session together. Every published sample already has its Additive model
// and a lossless copy of exactly the audio the model heard.
class SampleStore {
  public:
    explicit SampleStore(Engine& engine);
    ~SampleStore();

    // Starts reading `file` on the loader thread. False when Kymogram does not read files of its kind.
    bool load(const juce::File& file);
    // Opens the system's file chooser and loads what the player picks.
    void choose();

    std::shared_ptr<const SampleData> current() const;
    // What the last load did, in a few words, or why it failed.
    std::string note() const;
    // Counts the files the player has loaded (not sessions recalled).
    std::uint32_t loads() const noexcept { return loads_.load(std::memory_order_acquire); }
    // True once after the player loads a file, so the editor can switch to it, and one opened after its analysis can
    // too. A session recalled since is left as it was saved.
    bool takeLoad() noexcept { return selectLoaded_.exchange(false, std::memory_order_acq_rel); }
    void keepPresetSource();

    void appendState(juce::ValueTree& session) const;
    // Takes the saved sample out of `session` (it never belongs in the parameters' state) and rebuilds it here; a
    // session without one leaves Kymogram with none.
    void restoreState(juce::ValueTree& session);

  private:
    struct Source {
        std::vector<float> left, right;
        double rate = 0.0;
        std::string name;
    };

    // token: the load request this sample answers, or 0 for a recalled session, which always wins.
    void publish(std::shared_ptr<const SampleData> sample, const juce::ValueTree& packed, std::string note, bool loaded,
                 std::uint32_t token = 0);
    // Reads `file` into `out`, or says in a sentence why it did not load.
    static std::string decode(const juce::File& file, Source& out);
    static juce::ValueTree pack(const Source& source, const hba::dsp::PartialModel& model);
    static bool unpack(const juce::ValueTree& child, Source& source);
    static std::string describe(const Source& source, const ImportReport& report);

    Engine& engine_;
    mutable std::mutex lock_;
    std::shared_ptr<const SampleData> current_;
    juce::ValueTree packed_;
    std::string note_;
    std::uint32_t generation_ = 0;

    std::atomic<std::uint32_t> request_{0};
    std::atomic<std::uint32_t> loads_{0};
    bool selectWhenReady_ = false;
    std::atomic<bool> selectLoaded_{false};
    juce::ThreadPool loader_{juce::ThreadPoolOptions{}.withThreadName("Kymogram sample loader").withNumberOfThreads(1)};
    std::unique_ptr<juce::FileChooser> chooser_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace vn
