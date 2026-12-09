// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "LinkHub.h"
#include "Parameters.h"
#include "Presets.h"
#include "lg/document.h"
#include "lg/engine.h"
#include "lg/midi_file.h"
#if LG_HAS_STUDIO_VOICES
#include "lg/studio_voices.h"
#endif

#include <hba/host/cpu_load.h>
#include <hba/host/midi_learn.h>
#include <hba/host/host_programs.h>
#include <hba/host/telemetry_channel.h>

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <bitset>
#include <map>
#include <optional>
#include <vector>

namespace lg {

class PluginProcessor final : public juce::AudioProcessor, public hba::host::MidiLearnHost, private juce::Timer {
  public:
    PluginProcessor();
    ~PluginProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return wrapperType == wrapperType_AudioUnit; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return programs.count(); }
    int getCurrentProgram() override { return programs.current(); }
    void setCurrentProgram(int index) override { programs.select(index); }
    const juce::String getProgramName(int index) override { return programs.name(index); }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destination) override;
    void setStateInformation(const void* data, int size) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }

    // Message thread.
    Document& document() noexcept { return document_; }
    // After any change to the document: compile and publish to the engine, save into the state, share with followers.
    void songChanged();
    void loadPreset(int index);
    std::string presetName() const;
    void pushCommand(const Command& c);
    EngineTelemetry telemetry() const { return telemetry_.read(); }
    int outputRole() const; // -1 leads
    void setOutputRole(int role);
    int linkGroup() const; // 0..3 (Group A..D)
    void setLinkGroup(int group);
    bool leaderFound() const;
    int linkedSatelliteCount() const;
    std::optional<Chord> playedChord() const; // the chord last held on the MIDI input, if three or more notes
    bool sidechainActive() const noexcept { return sidechainActive_.load(std::memory_order_relaxed); }
    std::uint16_t detectedKickMask() const noexcept { return sidechainKickMask_.load(std::memory_order_relaxed); }
    bool riffRecording() const noexcept { return recordingRiff_.load(std::memory_order_relaxed); }
    int capturedRiffNoteCount() const noexcept { return static_cast<int>(riffNotes_.size()); }
    void toggleRiffCapture(int section);
    std::vector<TimedNote> capturedPerformance() const { return capture_; }
    float paramValue(ParamId id) const;
    void setParamValue(ParamId id, float value);
    juce::RangedAudioParameter* hostParameter(ParamId id) const; // null for a song parameter
    // Message thread, 20 times a second: collects the captured performance and keeps linked instances in step.
    void serviceMessageThread();

    // The state property holding the name of the preset last loaded or saved.
    static inline const juce::Identifier kPresetNameProp{"presetName"};

    juce::AudioProcessorValueTreeState state;
    Presets presets;
    hba::host::HostPrograms programs{*this, state.state, programBank(), hba::product::programs};
    hba::host::CpuLoad cpuLoad;

  private:
    hba::host::HostPrograms::Bank programBank();
    struct CaptureEvent {
        double beat = 0.0;
        std::uint8_t status = 0;
        std::uint8_t pitch = 0;
        std::uint8_t velocity = 0;
        bool reset = false; // the transport started: begin a new capture
    };

    static BusesProperties busesProperties();
    void timerCallback() override;
    void publishSong();
    void handleInput(const juce::MidiBuffer& midi, int numSamples, bool perform, bool leading);
    void drainCapture();
    void drainRiffCapture();
    void drainRemoteCommands();
    // Message thread: the restored song (none: the default preset) becomes the document and is published.
    void applyRestore(std::optional<Song> song);
    void applyPendingRestore();
    void analyzeSidechain(const juce::AudioBuffer<float>& sc, double beatStart, double beatsPerSample) noexcept;

    struct RiffEvent {
        float step = 0.0f;
        std::uint8_t pitch = 60;
        bool on = false;
    };

    Document document_;
    Engine engine_;
#if LG_HAS_STUDIO_VOICES
    StudioVoices voices_; // installed in the engine; prepared with it
#endif
    ParameterValues values_;
    MidiOutBuffer out_;
    hba::host::TelemetryChannel<EngineTelemetry> telemetry_;

    juce::AbstractFifo commandFifo_{256};
    std::array<Command, 256> commands_{};

    juce::AbstractFifo captureFifo_{8192};
    std::array<CaptureEvent, 8192> captured_{};
    std::vector<TimedNote> capture_;
    std::map<std::pair<int, int>, std::pair<double, int>> captureOpen_; // (channel, pitch) -> (start, velocity)
    bool wasPlaying_ = false;
    double captureBeat_ = 0.0; // the capture clock: host beat at Play, then advanced by every block that plays

    juce::MidiBuffer bypassMidi_;                      // note-offs then the pass-through input, while bypassed
    std::array<std::bitset<128>, 16> passedThrough_{}; // notes whose note-on passed through while bypassed
    std::bitset<128> heldInput_;                       // notes held on the MIDI input (outside the one-key chord range)
    std::atomic<std::uint32_t> heldChord_{0};          // pitch-class mask | lowest note << 16 | count << 24
    std::uint64_t instanceId_ = 0;
    // A session restored off the message thread, waiting for serviceMessageThread() to apply it.
    struct PendingRestore {
        std::optional<Song> song;
    };
    juce::CriticalSection restoreLock_;
    std::optional<PendingRestore> pendingRestore_;
    int lastLinkGroup_ = 0;
    std::atomic<int> lastScene_{0}; // written on the message thread by prepare/restore, read by processBlock
    std::uint64_t followerSongGeneration_ = 0;
    std::uint64_t publishedPatterns_ = ~0ull; // the Document::patternRevision() the engine has compiled
    std::atomic<double> lastBpm_{122.0};
    double sampleRate_ = 48000.0;

    // Sidechain kick onset detector: audio-thread state, published through the two atomics
    float scLp_ = 0.0f;
    float scEnvFast_ = 0.0f;
    float scEnvSlow_ = 0.0f;
    int scCooldown_ = 0;
    int scQuietBlocks_ = 200;
    std::array<float, 16> scStepHeat_{};
    std::atomic<bool> sidechainActive_{false};
    std::atomic<std::uint16_t> sidechainKickMask_{0x1111u};
    std::uint16_t lastAppliedSidechainMask_ = 0u;

    // Live MIDI riff capture (one section long, up to 64 notes) -> lock Melody & reharmonize. The audio thread
    // writes riffFifo_; the message thread drains it.
    std::atomic<bool> recordingRiff_{false};
    juce::AbstractFifo riffFifo_{512};
    std::array<RiffEvent, 512> riffRing_{};
    std::vector<Pin> riffNotes_;
    std::map<int, float> riffOpen_; // pitch -> start step
    int riffTargetSection_ = 0;

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace lg
