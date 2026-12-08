// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "MatrixStore.h"
#include "Parameters.h"
#include "Presets.h"
#include "Resampler.h"
#include "RouteStore.h"
#include "StudioHistory.h"
#include "Telemetry.h"
#include "tg/engine.h"

#include <hba/host/cpu_load.h>
#include <hba/host/midi_learn.h>
#include <hba/host/host_programs.h>
#include <hba/host/midi_expression.h>
#include <hba/host/render_quality.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <string>
#include <vector>

namespace tg {

class PluginProcessor final : public juce::AudioProcessor,
                              public hba::host::MidiLearnHost,
                              private juce::AudioProcessorValueTreeState::Listener,
                              private juce::AsyncUpdater {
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
    bool producesMidi() const override { return true; }
    double getTailLengthSeconds() const override;
    // The "bypass" parameter is the host's bypass, so hosts show one switch, not two.
    juce::AudioProcessorParameter* getBypassParameter() const override { return state.getParameter("bypass"); }

    int getNumPrograms() override { return programs.count(); }
    int getCurrentProgram() override { return programs.current(); }
    void setCurrentProgram(int index) override { programs.select(index); }
    const juce::String getProgramName(int index) override { return programs.name(index); }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destination) override;
    void setStateInformation(const void* data, int size) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }

    struct Performance {
        int note = 41;
        double bpm = 172.0;
    };
    Performance lastPerformance() const noexcept;
    Params currentParams() const noexcept { return values_.snapshot(); }

    // The modulation matrix and the macros' names (the session's; a preset load replaces them).
    ModRoutes routes() const { return modulation.routes(); }
    void setRoutes(const ModRoutes& routes) {
        modulation.setRoutes(routes);
        resampler.invalidate();
    }
    MacroNames macroNames() const { return modulation.macroNames(); }
    void setMacroNames(const MacroNames& names) { modulation.setMacroNames(names); }

    void setAudition(bool active) noexcept { auditionWanted_.store(active, std::memory_order_relaxed); }
    bool isAuditioning() const noexcept { return auditionWanted_.load(std::memory_order_relaxed); }
    void clearKeySwitch() noexcept { clearKeySwitchRequested_.store(true, std::memory_order_release); }

    // Everything the user can change that a preset carries: one undo step restores it all.
    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        ModCurves curves = defaultModCurves();
        ModRoutes routes = defaultRoutes();
        MacroNames macroNames = defaultMacroNames();
        SceneMatrix matrix = matrixForPack(0);
        std::string presetName;

        bool operator==(const HistorySnapshot&) const = default;
    };

    juce::AudioProcessorValueTreeState state;
    // After `state`, whose tree keeps it.
    hba::host::RenderQuality renderQuality{state.state, static_cast<int>(kQualityFactors.size())};
    hba::host::CpuLoad cpuLoad;
    CurveStore curves;
    MatrixStore matrix; // the chord scenes
    RouteStore modulation;
    Presets presets;
    hba::host::HostPrograms programs{*this, state.state, programBank(), hba::product::programs};
    Resampler resampler;
    TelemetryChannel telemetry;
    hba::studio::History<HistorySnapshot> history;

  private:
    // A program the host picks with the editor closed lets go of a held key switch, as a pick in the library does.
    hba::host::HostPrograms::Bank programBank() {
        auto bank = hba::host::HostPrograms::bankOf(presets);
        bank.load = [this](int index) {
            clearKeySwitch();
            presets.load(index);
            resampler.invalidate();
        };
        return bank;
    }
    void parameterChanged(const juce::String& id, float value) override;
    void handleAsyncUpdate() override;
    void prepareEngine();
    Transport readTransport(int numSamples);
    void handleMidi(const juce::MidiMessage& message, bool allowKeySwitch) noexcept;

    ParameterValues values_;
    std::atomic<double> pipelineTailSeconds_{0.0};
    Engine engine_;
    hba::host::MidiExpressionParser midiParser_{2.0f};
    double sampleRate_ = 48000.0;
    int blockSize_ = 512;
    double standalonePpq_ = 0.0;

    ModCurves audioCurves_ = defaultModCurves();
    ModRoutes audioRoutes_ = defaultRoutes();
    SceneMatrix audioMatrix_ = matrixForPack(0);
    OutMidiBuffer outMidi_{};
    TelemetrySnapshot published_{}; // the block's telemetry, its meter gathered across the engine's slices
    juce::MidiBuffer generatedMidi_{};
    static constexpr int kMaxRenderFrames = 1024;
    std::array<float, kMaxRenderFrames> monoScratchR_{};

    std::atomic<int> lastNote_{41};
    std::atomic<double> lastBpm_{172.0};
    std::atomic<bool> auditionWanted_{false};
    std::atomic<bool> clearKeySwitchRequested_{false};
    std::atomic<bool> pendingPrepare_{false};
    std::atomic<int> pendingPack_{-1};
    bool auditionPlaying_ = false;
    int auditionNote_ = 41;
    std::atomic<bool> restoringState_{false};

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this,
                                {hba::core::kModWheelCc, hba::core::kSustainCc, hba::core::kSlideCc},
                                {{"voicingPack", "each step loads a voicing pack"}}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace tg
