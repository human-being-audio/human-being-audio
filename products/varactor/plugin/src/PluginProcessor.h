// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "Bouncer.h"
#include "Presets.h"
#include "RouteStore.h"
#include "SeqStore.h"
#include "Telemetry.h"
#include "vr/engine.h"
#include "vr/params.h"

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

namespace vr {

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

    juce::AudioProcessorEditor* createEditor() override;
    double getTailLengthSeconds() const override { return engine_.tailSeconds(currentParams(), playedRoutes()); }

    void getStateInformation(juce::MemoryBlock& destination) override;
    bool restoreSession(const void* data, int size) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }

    Params currentParams() const noexcept { return values_.snapshot(); }
    const Engine& engine() const noexcept { return engine_; }
    Engine& engine() noexcept { return engine_; }
    double sampleRate() const noexcept { return sampleRate_.load(std::memory_order_relaxed); }
    double lastBpm() const noexcept { return lastBpm_.load(std::memory_order_relaxed); }

    // Thread-safe message-thread UI triggers polled on the audio thread.
    void enqueuePing(float strength) noexcept {
        const float clamped = std::clamp(strength, 0.1f, 1.4f);
        float cur = pendingPing_.load(std::memory_order_relaxed);
        while (cur < clamped && !pendingPing_.compare_exchange_weak(cur, clamped, std::memory_order_acq_rel)) {
        }
    }
    void enqueueTouchPlay(bool active, int midiNote, int chordMode) noexcept {
        touchCmd_.store(packTouchCmd(active, midiNote, chordMode), std::memory_order_release);
    }

    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        ModCurves curves = defaultModCurves();
        SeqPattern sequence = defaultSeqPattern();
        ModRoutes routes = defaultRoutes();
        MacroNames macroNames = defaultMacroNames();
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
    SeqStore sequence;
    RouteStore modulation;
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
    void handleMidi(const juce::MidiMessage& message) noexcept;

    static constexpr std::uint32_t kNoTouchCmd = 0xffffffffu;
    static constexpr std::uint32_t packTouchCmd(bool active, int midiNote, int chordMode) noexcept {
        const auto note = static_cast<std::uint32_t>(std::clamp(midiNote, 0, 127));
        const auto chord = static_cast<std::uint32_t>(std::clamp(chordMode, 0, 3));
        return (active ? 0x10000u : 0u) | (chord << 8) | note;
    }

    std::atomic<double> sampleRate_{48000.0};
    int blockSize_ = 512;
    hba::host::StandaloneClock clock_{132.0};
    std::atomic<double> lastBpm_{132.0};
    std::atomic<float> pendingPing_{0.0f};
    // What the editor holds, and what of it the engine was last told: forgotten with the engine's notes, so that a
    // chord still held starts again.
    std::atomic<std::uint32_t> touchCmd_{kNoTouchCmd};
    std::uint32_t touchPlayed_ = kNoTouchCmd;
    std::array<float, 2048> monoScratchR_{};

    hba::host::MidiExpressionParser midiParser_{2.0f};
    Expression expression_{};
    ModRoutes audioRoutes_ = defaultRoutes();
    ModCurves audioCurves_ = defaultModCurves();
    SeqPattern audioSequence_ = defaultSeqPattern();
    int lastBendChoice_ = 0;
    bool lastMpe_ = false;

    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSustainCc, hba::core::kSlideCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace vr
