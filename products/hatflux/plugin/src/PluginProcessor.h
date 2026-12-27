// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "Bouncer.h"
#include "GrooveStore.h"
#include "Presets.h"
#include "RouteStore.h"
#include "Telemetry.h"
#include "ss/engine.h"
#include "ss/params.h"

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

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <string>

namespace ss {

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

    // Lock-free message-thread UI triggers polled on the audio thread.
    void enqueueHit(int lane, float velocity, float openOverride) noexcept {
        hitCmd_.store(packHitCmd(lane, velocity, openOverride), std::memory_order_release);
    }
    void enqueuePedalChick(float velocity) noexcept {
        chickVel_.store(std::clamp(velocity, 0.1f, 1.0f), std::memory_order_release);
    }
    void enqueueTouchPlay(bool active, float strikePos, float clutchOpen) noexcept {
        touchCmd_.store(packTouchCmd(active, strikePos, clutchOpen), std::memory_order_release);
    }

    // Session-persistent Sequence Hold: keeps the 4-lane pattern & groove mode running across preset changes.
    static constexpr const char* kGrooveLockProp = "grooveLock";
    bool isGrooveLocked() const noexcept { return grooveLocked_.load(std::memory_order_acquire); }
    void setGrooveLocked(bool locked) {
        grooveLocked_.store(locked, std::memory_order_release);
        state.state.setProperty(kGrooveLockProp, locked, nullptr);
    }

    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        ModCurves curves = defaultModCurves();
        GroovePattern groove = makeUkgGroovePattern();
        ModRoutes routes = defaultRoutes();
        MacroNames macroNames = defaultMacroNames();
        hba::host::DepthAutomation::Held depths;
        std::string presetName;

        bool operator==(const HistorySnapshot&) const = default;
    };

    juce::AudioProcessorValueTreeState state;
    hba::host::MpeSwitch mpe{state.state};
    hba::host::RenderQuality renderQuality{state.state, static_cast<int>(kQualityFactors.size())};
    hba::host::CpuLoad cpuLoad;

  private:
    hba::host::ParameterSnapshotter<Params, decltype(kParams)> values_;
    Engine engine_;

  public:
    CurveStore curves;
    GrooveStore groove;
    RouteStore modulation;
    Bouncer bouncer;
    std::atomic<bool> grooveLocked_{false};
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

    static constexpr std::uint32_t kNoCmd = 0xffffffffu;
    static constexpr std::uint32_t packHitCmd(int lane, float vel, float openOvr) noexcept {
        const auto l = static_cast<std::uint32_t>(std::clamp(lane, 0, kGrooveLanes - 1));
        const auto v = static_cast<std::uint32_t>(std::clamp(static_cast<int>(vel * 127.0f), 1, 127));
        const auto o = (openOvr < 0.0f)
                           ? 255u
                           : static_cast<std::uint32_t>(std::clamp(static_cast<int>(openOvr * 200.0f), 0, 200));
        return (l << 16) | (o << 8) | v;
    }
    static constexpr std::uint32_t packTouchCmd(bool active, float strikePos, float clutchOpen) noexcept {
        const auto s = static_cast<std::uint32_t>(std::clamp(static_cast<int>(strikePos * 200.0f), 0, 200));
        const auto c = static_cast<std::uint32_t>(std::clamp(static_cast<int>(clutchOpen * 200.0f), 0, 200));
        return (active ? 0x10000u : 0u) | (c << 8) | s;
    }

    std::atomic<double> sampleRate_{48000.0};
    int blockSize_ = 512;
    hba::host::StandaloneClock clock_{132.0};
    std::atomic<double> lastBpm_{132.0};
    std::atomic<std::uint32_t> hitCmd_{kNoCmd};
    std::atomic<float> chickVel_{0.0f};
    // What the editor holds, and what of it the engine was last told: forgotten with the engine's notes, so that a
    // touch still held starts again.
    std::atomic<std::uint32_t> touchCmd_{kNoCmd};
    std::uint32_t touchPlayed_ = kNoCmd;
    std::array<float, 2048> monoScratchR_{};

    hba::host::MidiExpressionParser midiParser_{2.0f};
    Expression expression_{};
    bool lastMpe_ = false;
    ModRoutes audioRoutes_ = defaultRoutes();
    ModCurves audioCurves_ = defaultModCurves();
    GroovePattern audioGroove_ = makeUkgGroovePattern();
    float lastBendSt_ = 2.0f;

    // Reserve CC4 (Hi-Hat Foot Controller), Mod Wheel, Sustain and Slide from MIDI learn collisions.
    hba::host::MidiLearn learn_{
        *this, {hba::core::kFootPedalCc, hba::core::kModWheelCc, hba::core::kSustainCc, hba::core::kSlideCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace ss
