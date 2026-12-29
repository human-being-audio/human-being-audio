// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "Presets.h"
#include "RouteStore.h"
#include "wk/engine.h"
#include "wk/gpu_backend.h"
#include "wk/params.h"
#include "wk/ui/model.h"

#include <hba/core/history.h>
#include <hba/dsp/control.h>
#include <hba/host/cpu_load.h>
#include <hba/host/dry_delay.h>
#include <hba/host/effect_buses.h>
#include <hba/host/host_programs.h>
#include <hba/host/midi_expression.h>
#include <hba/host/midi_learn.h>
#include <hba/host/parameters.h>
#include <hba/host/realtime_updater.h>
#include <hba/host/render_quality.h>
#include <hba/host/stereo_analysis_channel.h>
#include <hba/host/studio_processor.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace wk {

using hba::host::toJuce;
using Analysis =
    hba::host::StereoAnalysisChannel<ui::Visuals, hba::host::SpectrumOf::input, hba::host::MeterSource::telemetry>;

class PluginProcessor final : public hba::host::StudioProcessor<PluginProcessor>,
                              private juce::AudioProcessorValueTreeState::Listener,
                              private hba::host::RealtimeAsyncUpdater {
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

    Params currentParams() const noexcept { return values_.snapshot(); }
    ModRoutes routes() const { return modulation.routes(); }
    void setRoutes(const ModRoutes& routes) { modulation.setRoutes(routes); }
    MacroNames macroNames() const { return modulation.macroNames(); }
    void setMacroNames(const MacroNames& names) { modulation.setMacroNames(names); }

    int preparedGridN() const noexcept { return engine_.gridN(); }
    ComputeBackend activeBackend() const noexcept { return worker_.backendKind(); }
    std::uint64_t publishedWorkerBatches() const noexcept { return worker_.publishedBatches(); }
    std::string backendDeviceName() const { return worker_.deviceName(); }
    void triggerStrike(float amplitude = 1.6f) noexcept { engine_.triggerStrike(amplitude); }
    void triggerDamp() noexcept { engine_.triggerDamp(); }

    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        ModCurves curves = defaultModCurves();
        ModRoutes routes = defaultRoutes();
        MacroNames macroNames = defaultMacroNames();
        hba::host::DepthAutomation::Held depths;
        std::string presetName;

        bool operator==(const HistorySnapshot&) const = default;
    };

    juce::AudioProcessorValueTreeState state;
    hba::host::RenderQuality renderQuality{state.state, static_cast<int>(kGridSizes.size())};
    hba::host::CpuLoad cpuLoad;
    CurveStore curves;
    RouteStore modulation;
    Presets presets;
    hba::host::HostPrograms programs{*this, presets};
    Analysis analysis;
    hba::core::History<HistorySnapshot> history;

  private:
    class WavefieldWorker final : public juce::Thread {
      public:
        explicit WavefieldWorker(PluginProcessor& owner) : Thread("Wakefield GPU Wavefield"), owner_(owner) {}

        void prepare(int gridN, bool forceCpu, double sampleRate);
        void startWorker();
        void stopWorker();
        void setOffline(bool offline) noexcept { offline_.store(offline, std::memory_order_release); }
        void pumpOffline(Engine& engine);
        void run() override;

        ComputeBackend backendKind() const noexcept { return backendKind_.load(std::memory_order_relaxed); }
        std::uint64_t publishedBatches() const noexcept { return publishedBatches_.load(std::memory_order_acquire); }
        bool isForceCpu() const noexcept { return lastForceCpu_; }
        std::string deviceName() const;

      private:
        PluginProcessor& owner_;
        std::unique_ptr<GpuComputeBackend> hwGpu_;
        std::unique_ptr<GpuComputeBackend> cpuGpu_;
        GpuComputeBackend* gpu_ = nullptr;
        mutable std::mutex gpuMutex_;
        bool hasPrepared_ = false;
        bool lastForceCpu_ = false;
        double sampleRate_ = 48000.0;
        std::atomic<bool> offline_{false};
        std::atomic<bool> cancel_{false};
        std::atomic<ComputeBackend> backendKind_{ComputeBackend::cpu};
        std::atomic<std::uint64_t> publishedBatches_{0};
        BatchJob workerJob_{};
        BatchJob offlineJob_{};
#if JUCE_WINDOWS
        std::thread windowsThread_;
#endif
    };

    void parameterChanged(const juce::String& id, float value) override;
    void handleAsyncUpdate() override;
    void prepareEngine();
    Transport readTransport(int numSamples) const;
    void handleMidi(const juce::MidiMessage& message) noexcept;

    hba::host::ParameterSnapshotter<Params, decltype(kParams)> values_;
    Engine engine_;
    WavefieldWorker worker_{*this};
    std::atomic<bool> recallPending_{false};
    hba::host::StereoDryDelay dryDelay_;
    hba::host::MidiExpressionParser midiParser_{2.0f};
    double sampleRate_ = 48000.0;
    int blockSize_ = 512;
    bool prepared_ = false;
    std::vector<float> monoScratchR_;
    std::vector<float> inScratchL_, inScratchR_;
    ModCurves audioCurves_ = defaultModCurves();
    ModRoutes audioRoutes_ = defaultRoutes();
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSlideCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace wk
