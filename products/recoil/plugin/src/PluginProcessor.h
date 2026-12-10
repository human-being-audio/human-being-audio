// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Bouncer.h"
#include "Parameters.h"
#include "Presets.h"
#include "RouteStore.h"
#include "SampleStore.h"
#include "rc/engine.h"
#include "rc/ui/model.h"

#include <hba/core/history.h>
#include <hba/host/cpu_load.h>
#include <hba/host/effect_buses.h>
#include <hba/host/host_programs.h>
#include <hba/host/midi_expression.h>
#include <hba/host/midi_learn.h>
#include <hba/host/stereo_analysis_channel.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <string>
#include <vector>

namespace rc {

using Analysis =
    hba::host::StereoAnalysisChannel<ui::Visuals, hba::host::SpectrumOf::output, hba::host::MeterSource::none>;

class PluginProcessor final : public juce::AudioProcessor, public hba::host::MidiLearnHost {
  public:
    PluginProcessor();
    ~PluginProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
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

    Params currentParams() const noexcept { return values_.snapshot(); }

    ModRoutes routes() const { return modulation.routes(); }
    void setRoutes(const ModRoutes& routes) { modulation.setRoutes(routes); }
    MacroNames macroNames() const { return modulation.macroNames(); }
    void setMacroNames(const MacroNames& names) { modulation.setMacroNames(names); }
    double currentBpm() const noexcept { return lastBpm_.load(std::memory_order_relaxed); }

    void selectHitSlot(int slot) noexcept { engine_.selectHitSlot(slot); }
    void auditionHit() noexcept { engine_.auditionHit(); }
    bool copyActiveLiveSample(UserSample& out) const { return engine_.copyActiveLiveSample(out); }
    bool pinLiveCapture();

    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        ModCurves curves = defaultModCurves();
        ModRoutes routes = defaultRoutes();
        MacroNames macroNames = defaultMacroNames();
        std::string presetName;

        bool operator==(const HistorySnapshot&) const = default;
    };

    juce::AudioProcessorValueTreeState state;
    hba::host::CpuLoad cpuLoad;
    CurveStore curves;
    RouteStore modulation;
    Presets presets;
    hba::host::HostPrograms programs{*this, presets};
    Analysis analysis;
    SampleStore samples;
    Bouncer bouncer;
    hba::core::History<HistorySnapshot> history;

  private:
    void prepareEngine();
    Transport readTransport() const;
    void handleMidi(const juce::MidiMessage& message) noexcept;

    ParameterValues values_;
    Engine engine_;
    hba::host::MonoInputWidener widener_;
    hba::host::MidiExpressionParser midiParser_{12.0f};
    double sampleRate_ = 48000.0;
    std::atomic<double> lastBpm_{140.0};
    int blockSize_ = 512;
    juce::CriticalSection frozenLock_;
    UserSample pendingFrozenLive_{};
    std::vector<float> monoScratchR_;
    ModCurves audioCurves_ = defaultModCurves();
    ModRoutes audioRoutes_ = defaultRoutes();

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSlideCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace rc
