// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Exporter.h"
#include "Matrix.h"
#include "Parameters.h"
#include "Presets.h"
#include "SculptStore.h"
#include "cn/engine.h"

#include <hba/core/history.h>
#include <hba/dsp/control.h>
#include <hba/host/cpu_load.h>
#include <hba/host/midi_learn.h>
#include <hba/host/effect_buses.h>
#include <hba/host/host_programs.h>
#include <hba/host/midi_expression.h>
#include <hba/host/telemetry_channel.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <string>

namespace cn {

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

    void triggerCaptureSculpt();
    void triggerCaptureB() noexcept { engine_.triggerCaptureB(); }
    bool loadAudioFile(const juce::File& file);
    void clearUserAudio();
    TelemetrySnapshot readTelemetry() const { return telemetry_.read(); }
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
        MacroNames macroNames = defaultMacroNames();
        std::string presetName;

        bool operator==(const HistorySnapshot&) const = default;
    };

    // Declaration order guarantees engine_ outlives sculptStore & exporter (worker threads stop before engine_).
    juce::AudioProcessorValueTreeState state;
    hba::host::CpuLoad cpuLoad;

  private:
    ParameterValues values_;
    Engine engine_;
    std::atomic<double> sampleRate_{48000.0};
    std::atomic<double> lastBpm_{172.0};
    std::atomic<bool> liveTelemetry_{false};
    std::atomic<float> meterPeakL_{0.0f};
    std::atomic<float> meterPeakR_{0.0f};
    std::atomic<float> meterGrDb_{0.0f};
    hba::host::TelemetryChannel<TelemetrySnapshot> telemetry_;

  public:
    CurveStore curves;
    Matrix matrix;
    SculptStore sculptStore;
    Presets presets;
    hba::host::HostPrograms programs{*this, presets, [this] { exporter.invalidate(); }};
    Exporter exporter;
    hba::core::History<HistorySnapshot> history;

    // The message-thread work the 30 Hz timer does: re-prepare, finish a state restore, re-render the sculpture
    // when its bake settings move. Hosts without a message loop (and tests) call it directly.
    void servicePendingTasks();

  private:
    static constexpr int kMaxSubBlock = 128;

    // The capture the sculpture was made from, kept in state so a session can bring it back: a live capture's WAV,
    // or the AuditionLoop of the built-in stem, which is rendered again (-1 when the capture is a file).
    struct CaptureRef {
        juce::String path;
        juce::String name;
        double bpm = 172.0;
        int bars = 2;
        int stem = -1;
    };
    static CaptureRef captureRefIn(const juce::ValueTree& tree);
    void rememberCapture(const CaptureRef& capture);
    void forgetCapture();
    bool restoreCapture(const CaptureRef& capture);

    void parameterChanged(const juce::String& id, float value) override;
    void timerCallback() override;
    SculptBake currentBake() const { return sculptBakeAtMacros(values_.snapshot(), matrix.routes()); }
    void prepareEngine(bool rebuildUserAudio = true);
    Transport readTransport(int numSamples);
    void handleMidi(const juce::MidiMessage& message) noexcept;
    void advanceDryDelay(juce::AudioBuffer<float>& buffer, int channels, bool bypassed);

    hba::host::MidiExpressionParser midiParser_{2.0f};
    int blockSize_ = 512;
    double standalonePpq_ = 0.0;
    ModCurves audioCurves_ = defaultModCurves();
    ModRoutes audioRoutes_ = defaultRoutes();
    std::array<hba::dsp::DelayLine<float>, 2> dryDelay_{};
    hba::host::MonoInputWidener widener_;
    std::array<float, kMaxSubBlock> monoScratchR_{};
    std::atomic<bool> pendingPrepare_{false};
    std::atomic<bool> pendingStateRestore_{false};
    SculptBake lastBake_{}; // message thread: the settings of the last sculpture asked for
    std::atomic<bool> suppressParamPrepare_{false};
    juce::CriticalSection restoreLock_;
    juce::String pendingUserAudioPath_;
    CaptureRef pendingCapture_;
    bool pendingClearUserAudio_ = false;
    bool wasBypassed_ = false;

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace cn
