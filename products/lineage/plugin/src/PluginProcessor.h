// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Analysis.h"
#include "Matrix.h"
#include "Parameters.h"
#include "Presets.h"
#include "PrintStore.h"
#include "Resampler.h"
#include "ln/engine.h"

#include <hba/core/history.h>
#include <hba/host/cpu_load.h>
#include <hba/host/midi_learn.h>
#include <hba/host/host_programs.h>
#include <hba/host/midi_expression.h>
#include <hba/host/render_quality.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <cmath>
#include <string>

namespace ln {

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
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return engine_.tailSeconds(currentParams(), routes()); }

    int getNumPrograms() override { return programs.count(); }
    int getCurrentProgram() override { return programs.current(); }
    void setCurrentProgram(int index) override { programs.select(index); }
    const juce::String getProgramName(int index) override { return programs.name(index); }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destination) override;
    void setStateInformation(const void* data, int size) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }

    struct Performance {
        int note = 29;
        double bpm = 172.0;
    };
    Performance lastPerformance() const noexcept;
    double currentSampleRate() const noexcept { return sampleRate_.load(std::memory_order_relaxed); }
    Params currentParams() const noexcept { return values_.snapshot(); }

    ModRoutes routes() const { return matrix.routes(); }
    void setRoutes(const ModRoutes& routes);
    MacroNames macroNames() const { return matrix.macroNames(); }
    void setMacroNames(const MacroNames& names) { matrix.setMacroNames(names); }

    void setAudition(bool down) noexcept { auditionWanted_.store(down, std::memory_order_relaxed); }

    void triggerPrint(bool stackGeneration);
    void triggerPrintSync(bool stackGeneration);

    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        ModCurves curves = defaultModCurves();
        ModRoutes routes = defaultRoutes();
        MacroNames macroNames = defaultMacroNames();
        std::string presetName;
        PrintStore::Snapshot print;

        bool operator==(const HistorySnapshot&) const = default;
    };

    // Declaration order guarantees engine_ outlives printStore (worker joins before engine_ destructs).
    juce::AudioProcessorValueTreeState state;
    // After `state`, whose tree keeps it.
    hba::host::RenderQuality renderQuality{state.state, static_cast<int>(kQualityFactors.size())};
    hba::host::CpuLoad cpuLoad;

  private:
    ParameterValues values_;
    Engine engine_;
    std::atomic<double> sampleRate_{48000.0};
    std::atomic<int> lastNote_{29};
    std::atomic<double> lastBpm_{172.0};
    std::atomic<bool> auditionWanted_{false};
    bool auditionPlaying_ = false;
    int auditionNote_ = 29;

  public:
    CurveStore curves;
    Matrix matrix;
    PrintStore printStore;
    Presets presets;
    hba::host::HostPrograms programs{*this, presets};
    Resampler resampler;
    Analysis analysis;
    hba::core::History<HistorySnapshot> history;

  private:
    void parameterChanged(const juce::String& id, float value) override;
    void handleAsyncUpdate() override;
    void schedulePrepare();
    void prepareEngine();
    Transport readTransport(int numSamples);
    void handleMidi(const juce::MidiMessage& message) noexcept;

    hba::host::MidiExpressionParser midiParser_{2.0f};
    int blockSize_ = 512;
    double standalonePpq_ = 0.0;

    ModCurves audioCurves_ = defaultModCurves();
    ModRoutes audioRoutes_ = defaultRoutes();
    std::array<float, 1024> monoScratchR_{};

    std::atomic<bool> pendingPrepare_{false};
    std::atomic<bool> restoringState_{false};
    std::atomic<bool> resetMidiParser_{false};
    int lastBendChoice_ = 0;

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSustainCc, hba::core::kSlideCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace ln
