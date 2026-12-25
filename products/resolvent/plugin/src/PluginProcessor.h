// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "cn/params.h"
#include "Presets.h"
#include "RouteStore.h"
#include "cn/engine.h"
#include "cn/ui/model.h"

#include <hba/core/history.h>
#include <hba/dsp/control.h>
#include <hba/host/cpu_load.h>
#include <hba/host/dry_delay.h>
#include <hba/host/effect_buses.h>
#include <hba/host/host_programs.h>
#include <hba/host/midi_expression.h>
#include <hba/host/midi_learn.h>
#include <hba/host/mpe.h>
#include <hba/host/parameters.h>
#include <hba/host/stereo_analysis_channel.h>
#include <hba/host/studio_processor.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <string>
#include <vector>

namespace cn {

using Analysis = hba::host::StereoAnalysisChannel<ui::Visuals, hba::host::SpectrumOf::output>;

class PluginProcessor final : public hba::host::StudioProcessor<PluginProcessor> {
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
    // From the editor: the target was set by hand (Engine::letGoOfHeld), heard from the next block.
    void letGoOfHeld() noexcept { letGoOfHeld_.store(true, std::memory_order_relaxed); }
    void setMacroNames(const MacroNames& names) { modulation.setMacroNames(names); }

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
    hba::host::MpeSwitch mpe{state.state};
    CurveStore curves;
    RouteStore modulation;
    Presets presets;
    hba::host::HostPrograms programs{*this, presets};
    Analysis analysis;
    hba::core::History<HistorySnapshot> history;
    hba::host::CpuLoad cpuLoad;

  private:
    void prepareEngine();
    void syncMpe() noexcept;
    Transport readTransport() const;
    void handleMidi(const juce::MidiMessage& message) noexcept;

    hba::host::ParameterSnapshotter<Params, decltype(kParams)> values_;
    Engine engine_;
    hba::dsp::ExpressiveChord fingers_;
    hba::host::StereoDryDelay dryDelay_;
    std::atomic<bool> letGoOfHeld_{false};
    hba::host::MidiExpressionParser midiParser_{2.0f};
    double sampleRate_ = 48000.0;
    int blockSize_ = 512;
    std::vector<float> monoScratchR_;
    std::vector<float> inScratchL_, inScratchR_;
    ModCurves audioCurves_ = defaultModCurves();
    ModRoutes audioRoutes_ = defaultRoutes();

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSustainCc, hba::core::kSlideCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace cn
