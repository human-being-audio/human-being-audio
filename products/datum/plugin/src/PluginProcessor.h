// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ClickStore.h"
#include "dt/params.h"
#include "Presets.h"
#include "Resampler.h"
#include "StateStore.h"
#include "Telemetry.h"
#include "dt/engine.h"

#include <hba/core/history.h>
#include <hba/host/cpu_load.h>
#include <hba/host/host_programs.h>
#include <hba/host/midi_learn.h>
#include <hba/host/parameters.h>
#include <hba/host/realtime_updater.h>
#include <hba/host/render_quality.h>
#include <hba/host/sidechain.h>
#include <hba/host/studio_processor.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <string>
#include <vector>

namespace dt {

class PluginProcessor final : public hba::host::StudioProcessor<PluginProcessor>,
                              private juce::AudioProcessorValueTreeState::Listener,
                              private hba::host::RealtimeAsyncUpdater {
  public:
    PluginProcessor();
    ~PluginProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return &auxSidechainExt_; }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    double getTailLengthSeconds() const override { return 1.5; }

    void getStateInformation(juce::MemoryBlock& destination) override;
    void setStateInformation(const void* data, int size) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }

    Params currentParams() const noexcept { return values_.snapshot(); }
    double lastBpm() const noexcept { return lastBpm_.load(std::memory_order_relaxed); }
    // The rate the engine runs at, for the editor's pictures of its filters and for exports.
    double engineSampleRate() const noexcept { return sampleRate_.load(std::memory_order_relaxed); }

    // Lock-free UI audition request processed on next audio callback.
    void requestAudition(int slotIndex, float velocity) noexcept;

    // One undo step's state: everything a preset carries (the parameters, the patch with its routes, maps
    // and curves, the macros' names) and the preset's name.
    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        AudioStateBundle bundle{};
        MacroNames macroNames = defaultMacroNames();
        std::string presetName;

        bool operator==(const HistorySnapshot&) const = default;
    };

    // Declaration order guarantees engine_ outlives clickStore (engine receives callbacks).
    juce::AudioProcessorValueTreeState state;
    // After `state`, whose tree keeps it.
    hba::host::RenderQuality renderQuality{state.state, static_cast<int>(kQualityFactors.size())};
    hba::host::CpuLoad cpuLoad;

  private:
    hba::host::ParameterSnapshotter<Params, decltype(kParamSpecs)> values_;
    Engine engine_;

  public:
    StateStore stateStore;
    ClickStore clickStore;
    Presets presets;
    hba::host::HostPrograms programs{*this, presets, [this] { resampler.invalidate(); }};
    Resampler resampler;
    TelemetryChannel telemetry;
    hba::core::History<HistorySnapshot> history;

  private:
    void parameterChanged(const juce::String& id, float value) override;
    void handleAsyncUpdate() override;
    void prepareEngine();
    Transport readTransport(int numSamples);
    void handleMidi(const juce::MidiMessage& message) noexcept;

    hba::host::AuxSidechainExtension auxSidechainExt_;
    std::atomic<double> sampleRate_{48000.0}; // written in prepareToPlay, read by the editor and the audio thread
    int blockSize_ = 512;
    double standalonePpq_ = 0.0;

    AudioStateBundle audioBundle_{};
    std::array<float, 1024> monoScratchR_{};
    std::array<float, 1024> scScratchL_{};
    std::array<float, 1024> scScratchR_{};

    std::atomic<double> lastBpm_{172.0};
    std::atomic<bool> pendingPrepare_{false};
    std::atomic<int> pendingAuditionSlot_{-2}; // -2 = none, -1 = activeSlot, 0..3 = specific slot
    std::atomic<float> pendingAuditionVel_{kFullVelocity};

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace dt
