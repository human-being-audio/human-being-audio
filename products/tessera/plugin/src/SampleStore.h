// SPDX-License-Identifier: AGPL-3.0-or-later
// Drag-and-drop & browser user audio sample importer + compact ValueTree session persistence + wait-free
// SampleExchange publishing to Tessera's Engine. Message thread only.
#pragma once

#include "ts/engine.h"
#include "ts/terrain.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <cstdint>
#include <string>

namespace ts {

class SampleStore {
  public:
    SampleStore(juce::AudioProcessorValueTreeState& state, Engine& engine);

    static bool isSupportedFile(const juce::File& file);

    // Decodes WAV/AIFF/FLAC/OGG/MP3 (up to 30 s), tessellates into a 2D Voronoi terrain, publishes wait-free
    // to the engine, stores compact stereo 16-bit PCM into the session tree, and switches Source to User Sample.
    bool importFile(const juce::File& file);
    bool loadRawPcm(std::string name, double sampleRate, const std::vector<float>& left,
                    const std::vector<float>& right, bool switchSource = true);
    void clear();

    void reloadFromState();

    bool hasSample() const noexcept { return uiTerrain_.valid() && uiTerrain_.isUserSample; }
    std::string name() const { return uiTerrain_.name; }
    const Terrain& uiTerrain() const noexcept { return uiTerrain_; }
    std::uint64_t generation() const noexcept { return generation_.load(std::memory_order_acquire); }

  private:
    void publishTerrain(Terrain&& analyzed);
    void writeToState();

    juce::AudioProcessorValueTreeState& state_;
    Engine& engine_;
    juce::AudioFormatManager formats_;
    Terrain uiTerrain_{};
    std::atomic<std::uint64_t> generation_{1u};
};

} // namespace ts
