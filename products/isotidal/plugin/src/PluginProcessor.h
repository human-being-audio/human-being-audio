// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "Bouncer.h"
#include "ImageLoader.h"
#include <hba/host/latest_render.h>
#include "so/params.h"
#include "Presets.h"
#include "RouteStore.h"
#include "Telemetry.h"
#include "so/engine.h"

#include <optional>
#include <hba/core/history.h>
#include <hba/host/cpu_load.h>
#include <hba/host/host_programs.h>
#include <hba/host/host_transport.h>
#include <hba/host/midi_expression.h>
#include <hba/host/midi_learn.h>
#include <hba/host/mpe.h>
#include <hba/host/parameters.h>
#include <hba/host/realtime_updater.h>
#include <hba/host/render_quality.h>
#include <hba/host/studio_processor.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <string>

namespace so {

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
    double getTailLengthSeconds() const override { return engine_.tailSeconds(currentParams(), playedRoutes()); }

    void getStateInformation(juce::MemoryBlock& destination) override;
    bool restoreSession(const void* data, int size) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }

    Params currentParams() const noexcept { return values_.snapshot(); }
    const Engine& engine() const noexcept { return engine_; }
    Engine& engine() noexcept { return engine_; }
    double sampleRate() const noexcept { return sampleRate_.load(std::memory_order_relaxed); }
    double lastBar() const noexcept { return lastBar_.load(std::memory_order_relaxed); }
    double lastBpm() const noexcept { return lastBpm_.load(std::memory_order_relaxed); }

    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        ModCurves curves = defaultModCurves();
        ModRoutes routes = defaultRoutes();
        MacroNames macroNames = defaultMacroNames();
        ImagePtr image;
        hba::host::DepthAutomation::Held depths;
        std::string presetName;

        bool operator==(const HistorySnapshot&) const = default;
    };

    juce::AudioProcessorValueTreeState state;
    hba::host::RenderQuality renderQuality{state.state, static_cast<int>(kQualityFactors.size())};
    hba::host::MpeSwitch mpe{state.state};
    hba::host::CpuLoad cpuLoad;

  private:
    hba::host::ParameterSnapshotter<Params, decltype(kParams)> values_;
    Engine engine_;

  public:
    CurveStore curves;
    RouteStore modulation;
    ImageStore images;
    struct ImageImport {
        struct Request {
            juce::File file;
            std::uint64_t id;
        };
        struct Result {
            ImageResult data;
            std::uint64_t id;
        };
        std::uint64_t next = 0, pending = 0, revision = 0;
        std::string status;
        std::optional<hba::host::LatestRender<Request, Result>> analysis;
    } imageImport;
    Bouncer bouncer;
    Presets presets;
    hba::host::HostPrograms programs{*this, presets, [this] { bouncer.invalidate(); }};
    TelemetryChannel telemetry;
    hba::core::History<HistorySnapshot> history;

  private:
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    void handleAsyncUpdate() override;
    void syncQualityLatency();
    Transport readTransport(int numSamples);
    void renderBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, bool bypassed);
    void handleMidi(const juce::MidiMessage& message) noexcept;

    std::atomic<double> sampleRate_{48000.0};
    int blockSize_ = 512;
    hba::host::StandaloneClock clock_;
    std::atomic<double> lastBar_{4.0};
    std::atomic<double> lastBpm_{120.0};
    std::array<float, 2048> monoScratchR_{};

    hba::host::MidiExpressionParser midiParser_{2.0f};
    Expression expression_{};
    ModRoutes audioRoutes_ = defaultRoutes();
    ModCurves audioCurves_ = defaultModCurves();
    int lastBendChoice_ = 0;
    bool lastMpe_ = false;

    // After `state`, whose parameters it moves. Never learn CC1 (Mod Wheel), CC64 (Sustain), CC74 (MPE Slide).
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSustainCc, hba::core::kSlideCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace so
