// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Drag-and-drop & browser user audio sample importer + compact ValueTree session persistence + wait-free
// SampleExchange publishing to HBAG96's Engine. The player loads and clears on the message thread; a host may
// restore a session on a thread of its own.
#pragma once

#include "ts/engine.h"
#include "ts/terrain.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace ts {

class SampleStore {
  public:
    SampleStore(juce::AudioProcessorValueTreeState& state, Engine& engine);

    // Decodes an audio file hba::host::isAudioFile takes (up to 16 s at 48 kHz / 768k frames), tessellates into a 2D
    // Voronoi terrain, publishes wait-free to the engine, stores compact stereo 16-bit PCM into the session tree, and
    // switches Source to User Sample. False when the file does not load, with the reason, in words for the player, in
    // `error`.
    bool importFile(const juce::File& file, std::string* error = nullptr);
    bool loadRawPcm(std::string name, double sampleRate, const std::vector<float>& left,
                    const std::vector<float>& right, bool switchSource = true, bool writeState = true);
    void clear();

    void reloadFromState();

    bool hasSample() const;
    std::string name() const;
    std::shared_ptr<const Terrain> uiTerrainSnapshot() const;
    std::uint64_t generation() const noexcept { return generation_.load(std::memory_order_acquire); }

  private:
    bool load(std::string name, double sampleRate, const std::vector<float>& left, const std::vector<float>& right,
              bool writeState);
    void unload();
    void publishTerrain(Terrain&& analyzed);
    void writeToState(const Terrain& terrain);

    juce::AudioProcessorValueTreeState& state_;
    Engine& engine_;
    // Held from reading the session's sample to publishing it: the engine's slot takes one writer at a time, and the
    // sample that plays is then the one the session saves. Never held while telling the host of a parameter.
    std::mutex loadMutex_;
    mutable std::mutex uiMutex_; // guards uiTerrain_ alone, so drawing never waits for a load
    std::shared_ptr<const Terrain> uiTerrain_ = std::make_shared<Terrain>();
    std::atomic<std::uint64_t> generation_{1u};
};

} // namespace ts
