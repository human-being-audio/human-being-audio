// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Stage Sound, the companion for the main track: the mix passes through bit for bit and goes to the Stage Screen, with
// what the ear makes of it, so scenes hear the whole song and a take keeps its real sound.
#pragma once

#include "BlockSender.h"
#include "ScreenLink.h"
#include "st/ear.h"

#include <hba/host/session_processor.h>

#include <memory>

namespace st {

class SoundProcessor final : public hba::host::SessionProcessor {
  public:
    explicit SoundProcessor(const juce::File& hub = ScreenLink::hubFile());

    const juce::String getName() const override { return JucePlugin_Name; }
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { ear_.reset(); }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    // Only its name: there is nothing to set, but a CLAP host takes an empty session for one that failed to load.
    void getStateInformation(juce::MemoryBlock& destination) override;
    bool restoreSession(const void* data, int size) override {
        const auto xml = sessionXml(data, size);
        return xml && xml->hasTagName("StageSound");
    }

    bool screenConnected() const noexcept { return link_.connected(); }

  private:
    // A mono input plays both sides of a stereo output.
    void passThrough(juce::AudioBuffer<float>& buffer) const noexcept;

    double sampleRate_ = 48000.0;
    Ear ear_;
    std::unique_ptr<Wire> wire_ = std::make_unique<Wire>();
    BlockSender sender_{*wire_};
    ScreenLink link_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SoundProcessor)
};

} // namespace st
