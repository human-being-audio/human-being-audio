// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "ChordStore.h"
#include "pv/params.h"
#include "Presets.h"
#include "RouteStore.h"
#include "Telemetry.h"
#include "pv/engine.h"

#include <hba/core/history.h>
#include <hba/dsp/control.h>
#include <hba/host/cpu_load.h>
#include <hba/host/dry_delay.h>
#include <hba/host/effect_buses.h>
#include <hba/host/host_programs.h>
#include <hba/host/host_transport.h>
#include <hba/host/midi_expression.h>
#include <hba/host/mpe.h>
#include <hba/host/midi_learn.h>
#include <hba/host/parameters.h>
#include <hba/host/realtime_updater.h>
#include <hba/host/render_quality.h>
#include <hba/host/studio_processor.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <string>
#include <vector>

namespace pv {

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

    // The longest ring the routes can reach (Freeze: for ever), plus the latency.
    double getTailLengthSeconds() const override;

    void getStateInformation(juce::MemoryBlock& destination) override;
    bool restoreSession(const void* data, int size) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }

    Params currentParams() const noexcept { return values_.snapshot(); }
    ModRoutes routes() const { return modulation.routes(); }
    void setRoutes(const ModRoutes& routes) { modulation.setRoutes(routes); }
    MacroNames macroNames() const { return modulation.macroNames(); }
    void setMacroNames(const MacroNames& names) { modulation.setMacroNames(names); }

    // Everything the user can change that a preset carries: one undo step restores it all.
    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        ModCurves curves = defaultModCurves();
        ModRoutes routes = defaultRoutes();
        MacroNames macroNames = defaultMacroNames();
        Chords chords = defaultChords();
        hba::host::DepthAutomation::Held depths;
        std::string presetName;

        bool operator==(const HistorySnapshot&) const = default;
    };

    // The session format: 2 since the studio kit (Prism Vein 1.0 wrote none).
    static constexpr int kStateVersion = 2;
    static inline const juce::Identifier kStateVersionId{"PrismVeinState"};

    juce::AudioProcessorValueTreeState state;
    hba::host::MpeSwitch mpe{state.state};
    // After `state`, whose tree keeps it.
    hba::host::RenderQuality renderQuality{state.state, static_cast<int>(kQualityFactors.size())};
    hba::host::CpuLoad cpuLoad;
    CurveStore curves;
    ChordStore chords;
    RouteStore modulation;
    Presets presets;
    hba::host::HostPrograms programs{*this, presets};
    TelemetryChannel telemetry;
    hba::core::History<HistorySnapshot> history;

  private:
    void parameterChanged(const juce::String& id, float value) override;
    void handleAsyncUpdate() override;
    void schedulePrepare();
    void prepareEngine();
    Transport readTransport(int numSamples);
    void syncMpe() noexcept;
    void handleMidi(const juce::MidiMessage& message) noexcept;

    hba::host::ParameterSnapshotter<Params, decltype(kParamSpecs)> values_;
    Engine engine_;
    hba::host::StereoDryDelay dryDelay_;
    hba::host::MidiExpressionParser midiParser_{2.0f};
    double sampleRate_ = 48000.0;
    int blockSize_ = 512;
    hba::host::StandaloneClock clock_{172.0};

    ModCurves audioCurves_ = defaultModCurves();
    ModRoutes audioRoutes_ = defaultRoutes();
    Chords audioChords_ = defaultChords();
    static constexpr int kMaxRenderFrames = 1024;
    std::array<float, kMaxRenderFrames> monoScratchR_{};

    std::atomic<bool> pendingPrepare_{false};

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSustainCc, hba::core::kSlideCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace pv
