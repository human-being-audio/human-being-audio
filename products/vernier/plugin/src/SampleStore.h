// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "vn/engine.h"
#include "vn/sample.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace vn {

// The player's own sample. A file is decoded and analysed on the loader thread, then handed to the engine; the mono
// audio it was built from is kept in the session, and rebuilt from there (the build is deterministic) on recall.
class SampleStore {
  public:
    explicit SampleStore(Engine& engine);
    ~SampleStore();

    // Starts reading `file` on the loader thread. False when Vernier does not read files of its kind.
    bool load(const juce::File& file);
    // Opens the system's file chooser and loads what the player picks.
    void choose();

    std::shared_ptr<const SampleData> current() const;
    // What the last load did, in a few words, or why it failed.
    std::string note() const;
    // Counts the files the player has loaded (not sessions recalled), so the editor can switch to what they loaded.
    std::uint32_t loads() const noexcept { return loads_.load(std::memory_order_acquire); }

    void appendState(juce::ValueTree& session) const;
    // Takes the saved sample out of `session` (it never belongs in the parameters' state) and rebuilds it here; a
    // session without one leaves Vernier with none.
    void restoreState(juce::ValueTree& session);

    // Frees the samples the engine has let go of.
    void collect();

  private:
    struct Source {
        std::vector<float> mono;
        double rate = 0.0;
        std::string name;
    };

    // token: the load request this sample answers, or 0 for a recalled session, which always wins.
    void publish(std::shared_ptr<const SampleData> sample, Source source, std::string note, bool loaded,
                 std::uint32_t token = 0);
    static bool decode(juce::AudioFormatManager& formats, const juce::File& file, Source& out, std::string& why);
    static std::string describe(const Source& source, const ImportReport& report);

    Engine& engine_;
    mutable std::mutex lock_;
    std::shared_ptr<const SampleData> current_;
    Source source_;
    std::string note_;
    std::uint32_t generation_ = 0;
    struct Retired {
        std::shared_ptr<const SampleData> sample;
        std::uint32_t until; // freed once the engine has taken this generation
    };
    std::vector<Retired> retired_;

    std::atomic<std::uint32_t> request_{0};
    std::atomic<std::uint32_t> loads_{0};
    juce::ThreadPool loader_{juce::ThreadPoolOptions{}.withThreadName("Vernier sample loader").withNumberOfThreads(1)};
    std::unique_ptr<juce::FileChooser> chooser_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace vn
