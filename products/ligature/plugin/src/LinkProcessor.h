// SPDX-License-Identifier: AGPL-3.0-or-later
// Lightweight breakout satellite plugin ("Ligature Link"): syncs sample-accurately to a Ligature Lead instance
// over cross-process shared memory (LinkHub), auto-assigns the next unused part (Chords -> Bass -> Melody -> Arp),
// outputs that single part cleanly on MIDI CH 1 (for zero-friction Ableton Live routing & offline Freeze/Export),
// and forwards remote edits (Shape, Mutate, Lock, Mute, Solo, Register) back to Lead.
#pragma once

#include "LinkHub.h"
#include "lg/document.h"
#include "lg/engine.h"

#include <hba/host/telemetry_channel.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>

namespace lg {

class LinkProcessor final : public juce::AudioProcessor, private juce::Timer {
  public:
    LinkProcessor();
    ~LinkProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Ligature Link"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return wrapperType == wrapperType_AudioUnit; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destination) override;
    void setStateInformation(const void* data, int size) override;

    // Message-thread accessors for UI & tests.
    Document& document() noexcept { return document_; }
    int role() const;
    void setRole(int role);
    int linkGroup() const;
    void setLinkGroup(int group);
    int midiOutChannel() const;
    void setMidiOutChannel(int ch);
    bool audition() const;
    void setAudition(bool on);
    bool leaderFound() const;
    std::string leaderSongName() const;
    int linkedSatelliteCount() const;
    EngineTelemetry telemetry() const { return telemetry_.read(); }

    // Bidirectional remote commands sent to the group's Leader.
    void sendRemote(const RemoteCommand& cmd);
    void serviceMessageThread();

    juce::AudioProcessorValueTreeState state;

  private:
    static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();
    void timerCallback() override { serviceMessageThread(); }
    void publishSong();
    void applyRestore(std::optional<Song> song);
    void applyPendingRestore();
    void setParam(const char* id, float val);
    float getParam(const char* id, float fallback) const;

    Document document_;
    Engine engine_;
    MidiOutBuffer out_;
    hba::host::TelemetryChannel<EngineTelemetry> telemetry_;
    std::uint64_t instanceId_ = 0;
    std::uint64_t seenSongGeneration_ = 0;
    std::uint64_t publishedPatterns_ = ~0ull;
    struct PendingRestore {
        std::optional<Song> song;
    };
    juce::CriticalSection restoreLock_;
    std::optional<PendingRestore> pendingRestore_;
    int lastLinkGroup_ = 0;
    int lastMidiCh_ = 1; // audio thread only
    std::atomic<double> fallbackBpm_{120.0};
    double sampleRate_ = 48000.0;

    std::atomic<float>* roleParam_ = nullptr;
    std::atomic<float>* groupParam_ = nullptr;
    std::atomic<float>* channelParam_ = nullptr;
    std::atomic<float>* auditionParam_ = nullptr;
    std::atomic<float>* levelParam_ = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LinkProcessor)
};

} // namespace lg
