// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Library.h"
#include "Family.h"
#include <kd/sampler.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <mutex>

namespace kd {
class Browser;
struct KitState {
    std::array<juce::String, kPads> hashes{}, references{};
    std::array<bool, kPads> locked{};
    Mix mix{};
    juce::String name;
    bool open = false;
    KitState() {
        mix.matchHits = true;
        for (auto& pad : mix.pads)
            pad.independent = true;
        for (auto i : {2u, 3u, 4u})
            mix.pads[i].bus = 1;
    }
    bool operator==(const KitState&) const = default;
};
struct Session {
    KitState kit;
    bool kitMidi = false;
    juce::String location, mapId, pin, query;
    float zoom = 1, x = 0, y = 0;
    bool nearby = false, reduceMotion = false, highContrast = false;
    Match match = Match::overall;
    int width = 0, height = 0;
    // The map's family filter, its starred-only view and the results list's order.
    std::uint32_t families = kAllFamilies;
    bool starredOnly = false;
    Sort sort = Sort::map;
    bool operator==(const Session&) const = default;
};

class Processor final : public juce::AudioProcessor, private juce::AsyncUpdater {
  public:
    explicit Processor(juce::File cache = {});
    ~Processor() override;
    const juce::String getName() const override { return "Kindred"; }
    void prepareToPlay(double rate, int frames) override;
    void releaseResources() override;
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override;
    bool isBusesLayoutSupported(const BusesLayout& buses) const override;
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double
    getTailLengthSeconds() const override { // A held loop can release over every segment after the sustain point.
        return (AmpShape::capacity - 1) * 10.0 + .01;
    }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    void getStateInformation(juce::MemoryBlock& data) override;
    void setStateInformation(const void* data, int bytes) override;

    Engine engine;
    Sampler sampler;
    juce::AudioParameterFloat& level;
    Session session() const;
    void setSession(Session next);
    juce::String error() const;
    void clearError();
    Browser& browser();
    bool prepared() const { return ready.load(); }

  private:
    void handleAsyncUpdate() override;
    juce::File folder;
    mutable std::mutex stateLock;
    Session state;
    juce::String failure;
    std::atomic<bool> ready{}, restore{}, kitMidi{};
    std::unique_ptr<Browser> instance;
};
} // namespace kd
