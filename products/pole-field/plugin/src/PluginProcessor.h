// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "ImprintStore.h"
#include "pf/params.h"
#include "Presets.h"
#include "RouteStore.h"
#include "pf/engine.h"
#include "pf/ui/model.h"

#include <hba/core/history.h>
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
#include <hba/host/tail_memo.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace pf {

using Analysis = hba::host::StereoAnalysisChannel<ui::Visuals, hba::host::SpectrumOf::input>;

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

    // The modulation matrix and the macros' names (the session's; a preset load replaces them).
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
        ImprintData imprint{};
        std::array<std::string, kNumImprintSlots> imprintLabels{};
        hba::host::DepthAutomation::Held depths;
        std::string presetName;

        bool operator==(const HistorySnapshot&) const = default;
    };

    juce::AudioProcessorValueTreeState state;
    // After `state`, whose tree keeps it.
    hba::host::RenderQuality renderQuality{state.state, static_cast<int>(kQualityFactors.size())};
    hba::host::CpuLoad cpuLoad;
    CurveStore curves;
    ImprintStore imprint;
    RouteStore modulation;
    Presets presets;
    hba::host::HostPrograms programs{*this, presets};
    Analysis analysis;
    hba::core::History<HistorySnapshot> history;

  private:
    void parameterChanged(const juce::String& id, float value) override;
    void handleAsyncUpdate() override;
    void prepareEngine();
    Transport readTransport() const;
    void handleMidi(const juce::MidiMessage& message) noexcept;

    // What the tail is worked out from: how many times the engine has been prepared, the routes' and the imprint's
    // revisions, the depths the host holds, and Engine::kTailParams by their bits.
    struct TailKey {
        std::uint64_t prepared = 0, routes = 0, imprint = 0;
        hba::host::DepthAutomation::Held depths;
        std::array<std::uint64_t, Engine::kTailParams.size()> params{};
    };

    hba::host::ParameterSnapshotter<Params, decltype(kParams)> values_;
    Engine engine_;
    hba::host::StereoDryDelay dryDelay_;
    hba::host::MidiExpressionParser midiParser_{2.0f};
    double sampleRate_ = 48000.0;
    int blockSize_ = 512;
    std::vector<float> monoScratchR_;
    std::vector<float> inScratchL_, inScratchR_;
    ModCurves audioCurves_ = defaultModCurves();
    ModRoutes audioRoutes_ = defaultRoutes();
    ImprintData audioImprint_{};
    std::atomic<std::uint64_t> prepared_{0};
    mutable hba::host::TailMemo<TailKey> tail_;

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSlideCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace pf
