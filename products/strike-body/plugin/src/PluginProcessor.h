// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "Bouncer.h"
#include "Matrix.h"
#include "sb/params.h"
#include "Presets.h"
#include "Telemetry.h"
#include "sb/anatomy.h"
#include "sb/engine.h"

#include <hba/core/history.h>
#include <hba/host/cpu_load.h>
#include <hba/host/curve_store.h>
#include <hba/host/host_programs.h>
#include <hba/host/midi_learn.h>
#include <hba/host/parameters.h>
#include <hba/host/realtime_updater.h>
#include <hba/host/render_quality.h>
#include <hba/host/studio_processor.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace sb {

class PluginProcessor final : public hba::host::StudioProcessor<PluginProcessor>,
                              private juce::AudioProcessorValueTreeState::Listener,
                              private hba::host::RealtimeAsyncUpdater {
  public:
    PluginProcessor();
    ~PluginProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void reset() override {
        learn_.resetWheel();
        engine_.reset();
        telemetry.publish({}); // the engine's own report follows from the next hit on
    }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    double getTailLengthSeconds() const override { return Engine::tailSeconds(currentParams(), playedRoutes()); }
    // The "bypass" parameter is the host's bypass, so hosts show one switch, not two.
    juce::AudioProcessorParameter* getBypassParameter() const override { return state.getParameter("bypass"); }

    void getStateInformation(juce::MemoryBlock& destination) override;
    bool restoreSession(const void* data, int size) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }

    Params currentParams() const noexcept { return values_.snapshot(); }
    void triggerAudition(Articulation art, float velocity = kShownVelocity) noexcept;

    // Message thread. The matrix, the macros' names and the drawn curves: session state, not host parameters
    // (the editor's PluginModel makes each change one undo step).
    ModRoutes routes() const { return matrix.routes(); }
    void setRoutes(const ModRoutes& routes);
    MacroNames macroNames() const { return matrix.macroNames(); }
    void setMacroNames(const MacroNames& names) { matrix.setMacroNames(names); }
    ModCurves modCurves() const { return curves.all(); }
    void setModCurves(const ModCurves& next);

    // Everything the undo history and A/B keep: whatever a preset carries, and the preset's name.
    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        ModRoutes routes = defaultRoutes();
        MacroNames macroNames = defaultMacroNames();
        ModCurves curves = defaultModCurves();
        hba::host::DepthAutomation::Held depths;
        std::string presetName;

        bool operator==(const HistorySnapshot&) const = default;
    };

    juce::AudioProcessorValueTreeState state;
    // After `state`, whose tree keeps it.
    hba::host::RenderQuality renderQuality{state.state, static_cast<int>(kQualityFactors.size())};
    hba::host::CpuLoad cpuLoad;
    hba::host::CurveStore<kModCurveCount> curves;
    Matrix matrix;
    Presets presets;
    hba::host::HostPrograms programs{*this, state.state, programBank(), hba::product::programs};
    Bouncer bouncer;
    TelemetryChannel telemetry;
    hba::core::History<HistorySnapshot> history;

    // The rate the engine runs at (the host's), for the editor's pictures of its filters.
    double engineSampleRate() const { return sampleRate_.load(std::memory_order_relaxed); }

  private:
    hba::host::HostPrograms::Bank programBank() {
        auto bank = hba::host::HostPrograms::bankOf(presets);
        bank.load = [this](int index) {
            presets.load(index);
            bouncer.invalidate();
        };
        return bank;
    }
    static constexpr std::size_t kAuditionQueueSize = 16;
    static constexpr std::size_t kAuditionQueueMask = kAuditionQueueSize - 1;

    void parameterChanged(const juce::String& id, float value) override;
    void handleAsyncUpdate() override;
    void prepareEngine();
    void handleMidi(const juce::MidiMessage& message, const Params& params) noexcept;
    Transport readTransport() const;

    hba::host::ParameterSnapshotter<Params, decltype(kParams)> values_;
    Engine engine_;
    ModRoutes audioRoutes_ = defaultRoutes();
    ModCurves audioCurves_ = defaultModCurves();
    std::atomic<double> sampleRate_{48000.0};
    int blockSize_ = 512;

    std::array<float, 1024> monoScratchR_{};

    // Lock-free SPSC audition queue from UI thread to audio thread.
    std::array<std::uint32_t, kAuditionQueueSize> audQueue_{};
    std::atomic<std::uint32_t> audWrite_{0};
    std::atomic<std::uint32_t> audRead_{0};

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace sb
