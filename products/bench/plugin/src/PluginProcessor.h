// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Exporter.h"
#include "Matrix.h"
#include "Parameters.h"
#include "Presets.h"
#include "bn/engine.h"

#include <hba/core/history.h>
#include <hba/dsp/control.h>
#include <hba/host/cpu_load.h>
#include <hba/host/midi_learn.h>
#include <hba/host/effect_buses.h>
#include <hba/host/host_programs.h>
#include <hba/host/midi_expression.h>
#include <hba/host/render_quality.h>
#include <hba/host/telemetry_channel.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <string>

namespace bn {

class PluginProcessor final : public juce::AudioProcessor,
                              public hba::host::MidiLearnHost,
                              private juce::AudioProcessorValueTreeState::Listener,
                              private juce::Timer {
  public:
    PluginProcessor();
    ~PluginProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return programs.count(); }
    int getCurrentProgram() override { return programs.current(); }
    void setCurrentProgram(int index) override { programs.select(index); }
    const juce::String getProgramName(int index) override { return programs.name(index); }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destination) override;
    void setStateInformation(const void* data, int size) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }

    double currentSampleRate() const noexcept { return sampleRate_.load(std::memory_order_relaxed); }
    double currentBpm() const noexcept { return lastBpm_.load(std::memory_order_relaxed); }
    Params currentParams() const noexcept { return values_.snapshot(); }

    EngineTelemetry readTelemetry() const { return telemetry_.read(); }
    void consumeMeterPeaks(float& peakL, float& peakR, float& grDb) noexcept {
        peakL = std::max(peakL, meterPeakL_.exchange(0.0f, std::memory_order_acq_rel));
        peakR = std::max(peakR, meterPeakR_.exchange(0.0f, std::memory_order_acq_rel));
        grDb = std::max(grDb, meterGrDb_.exchange(0.0f, std::memory_order_acq_rel));
    }
    bool hasLiveTelemetry() const noexcept { return liveTelemetry_.load(std::memory_order_acquire); }

    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        ModCurves curves = defaultModCurves();
        ModRoutes routes = defaultRoutes();
        MapCurve lutCurve = defaultLutCurve();
        MacroNames macroNames = defaultMacroNames();
        std::string presetName;

        bool operator==(const HistorySnapshot&) const = default;
    };

    juce::AudioProcessorValueTreeState state;
    // After `state`, whose tree keeps it.
    hba::host::RenderQuality renderQuality{state.state, static_cast<int>(kQualityChoices.size())};
    hba::host::CpuLoad cpuLoad;

  private:
    ParameterValues values_;
    Engine engine_;
    std::atomic<double> sampleRate_{48000.0};
    std::atomic<double> lastBpm_{128.0};
    std::atomic<bool> liveTelemetry_{false};
    std::atomic<float> meterPeakL_{0.0f};
    std::atomic<float> meterPeakR_{0.0f};
    std::atomic<float> meterGrDb_{0.0f};
    hba::host::TelemetryChannel<EngineTelemetry> telemetry_;

  public:
    CurveStore curves;
    Matrix matrix;
    Presets presets;
    hba::host::HostPrograms programs{*this, presets, [this] { exporter.invalidate(); }};
    Exporter exporter;
    hba::core::History<HistorySnapshot> history;

    void servicePendingTasks();

  private:
    static constexpr int kMaxSubBlock = 128;

    void parameterChanged(const juce::String& id, float value) override;
    void timerCallback() override;
    void prepareEngine();
    TransportState readTransport(int numSamples);
    void handleMidi(const juce::MidiMessage& message) noexcept;
    void advanceDryDelay(juce::AudioBuffer<float>& buffer, int channels, bool bypassed);

    hba::host::MidiExpressionParser midiParser_{2.0f};
    MidiState midiState_{};
    int heldNotes_ = 0;
    int blockSize_ = 512;
    double standalonePpq_ = 0.0;
    ModCurves audioCurves_ = defaultModCurves();
    ModRoutes audioRoutes_ = defaultRoutes();
    MapCurve audioLutCurve_ = defaultLutCurve();
    std::array<hba::dsp::DelayLine<float>, 2> dryDelay_{};
    hba::host::MonoInputWidener widener_;
    std::array<float, kMaxSubBlock> monoScratchR_{};
    std::atomic<bool> pendingPrepare_{false};
    std::atomic<bool> pendingStateRestore_{false};
    std::atomic<bool> suppressParamPrepare_{false};
    bool wasBypassed_ = false;

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace bn
