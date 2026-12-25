// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "Exporter.h"
#include "Matrix.h"
#include "bn/params.h"
#include "Presets.h"
#include "bn/engine.h"

#include <hba/core/history.h>
#include <hba/dsp/control.h>
#include <hba/dsp/note_stack.h>
#include <hba/host/cpu_load.h>
#include <hba/host/dry_delay.h>
#include <hba/host/effect_buses.h>
#include <hba/host/host_programs.h>
#include <hba/host/host_transport.h>
#include <hba/host/midi_expression.h>
#include <hba/host/midi_learn.h>
#include <hba/host/parameters.h>
#include <hba/host/peak_meter.h>
#include <hba/host/render_midi_block.h>
#include <hba/host/render_quality.h>
#include <hba/host/studio_processor.h>
#include <hba/host/telemetry_channel.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <string>

namespace bn {

class PluginProcessor final : public hba::host::StudioProcessor<PluginProcessor>,
                              private juce::AudioProcessorValueTreeState::Listener,
                              private juce::Timer {
  public:
    PluginProcessor();
    ~PluginProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    double getTailLengthSeconds() const override;

    void getStateInformation(juce::MemoryBlock& destination) override;
    bool restoreSession(const void* data, int size) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }

    double currentSampleRate() const noexcept { return sampleRate_.load(std::memory_order_relaxed); }
    double currentBpm() const noexcept { return lastBpm_.load(std::memory_order_relaxed); }
    Params currentParams() const noexcept { return values_.snapshot(); }

    EngineTelemetry readTelemetry() const { return telemetry_.read(); }
    void consumeMeterPeaks(float& peakL, float& peakR, float& grDb) noexcept {
        peakL = std::max(peakL, meterPeakL_.takePeak());
        peakR = std::max(peakR, meterPeakR_.takePeak());
        grDb = std::max(grDb, meterGrDb_.takePeak());
    }
    // What was played with no editor open, or before a bypass, is not shown.
    void discardMeterPeaks() noexcept {
        meterPeakL_.takePeak();
        meterPeakR_.takePeak();
        meterGrDb_.takePeak();
    }
    bool hasLiveTelemetry() const noexcept { return liveTelemetry_.load(std::memory_order_acquire); }

    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        ModCurves curves = defaultModCurves();
        ModRoutes routes = defaultRoutes();
        MapCurve lutCurve = defaultLutCurve();
        MacroNames macroNames = defaultMacroNames();
        hba::host::DepthAutomation::Held depths;
        std::string presetName;

        bool operator==(const HistorySnapshot&) const = default;
    };

    juce::AudioProcessorValueTreeState state;
    // After `state`, whose tree keeps it.
    hba::host::RenderQuality renderQuality{state.state, static_cast<int>(kQualityChoices.size())};
    hba::host::CpuLoad cpuLoad;

  private:
    hba::host::ParameterSnapshotter<Params, decltype(kParams)> values_;
    Engine engine_;
    std::atomic<double> sampleRate_{48000.0};
    std::atomic<double> lastBpm_{128.0};
    std::atomic<bool> liveTelemetry_{false};
    hba::host::PeakSinceLastRead meterPeakL_, meterPeakR_, meterGrDb_;
    bool meteringBypass_ = false; // audio thread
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
    void handleMidi(const juce::MidiMessage& message) noexcept;

    hba::host::MidiExpressionParser midiParser_{2.0f};
    MidiState midiState_{};
    std::array<int, 128> presses_{}; // of each note, on any channel
    hba::dsp::NoteStack notes_;
    int blockSize_ = 512;
    hba::host::StandaloneClock standaloneClock_{128.0};
    ModCurves audioCurves_ = defaultModCurves();
    ModRoutes audioRoutes_ = defaultRoutes();
    MapCurve audioLutCurve_ = defaultLutCurve();
    hba::host::StereoDryDelay dryDelay_;
    std::array<float, kMaxSubBlock> monoScratchR_{};
    std::atomic<bool> pendingPrepare_{false};
    std::atomic<bool> pendingStateRestore_{false};
    std::atomic<bool> suppressParamPrepare_{false};

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace bn
