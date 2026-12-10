#pragma once

#include "Analysis.h"
#include "Matrix.h"
#include "Parameters.h"
#include "Presets.h"
#include "Resampler.h"
#include "tf/engine.h"

#include <hba/core/history.h>
#include <hba/host/cpu_load.h>
#include <hba/host/midi_learn.h>
#include <hba/host/host_programs.h>
#include <hba/host/midi_expression.h>
#include <hba/host/render_quality.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <optional>
#include <string>
#include <vector>

namespace tf {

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
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return programs.count(); }
    int getCurrentProgram() override { return programs.current(); }
    void setCurrentProgram(int index) override { programs.select(index); }
    const juce::String getProgramName(int index) override { return programs.name(index); }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destination) override;
    void setStateInformation(const void* data, int size) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }

    // What the last block was played with, for Resample.
    struct Performance {
        int note = 29;
        double bpm = 174.0;
    };
    Performance lastPerformance() const noexcept;
    Params currentParams() const noexcept { return values_.snapshot(); }
    int engineOversamplingFactor() const noexcept { return engine_.oversamplingFactor(); }
    // Message thread: holds F1 while `down`. The audio thread picks the change up at its next block.
    void setAudition(bool down) noexcept { auditionWanted_.store(down, std::memory_order_relaxed); }

    // Message thread. The matrix and the macros' names (session state, not host parameters; the editor's
    // PluginModel makes each change one undo step).
    ModRoutes routes() const { return matrix.routes(); }
    void setRoutes(const ModRoutes& routes);
    MacroNames macroNames() const { return matrix.macroNames(); }
    void setMacroNames(const MacroNames& names) { matrix.setMacroNames(names); }
    // Message thread: what the modulation did in the last block (each modulator's value and phase, each
    // source and route, every parameter as played); nothing before the engine has run.
    std::optional<ModulationState> modulation() const {
        const auto status = analysis.status();
        return status.live ? std::optional<ModulationState>(status.modulation) : std::nullopt;
    }

    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        ModCurves curves = defaultModCurves();
        ModRoutes routes = defaultRoutes();
        MacroNames macroNames = defaultMacroNames();
        std::string presetName;

        bool operator==(const HistorySnapshot&) const = default;
    };

    juce::AudioProcessorValueTreeState state;
    // After `state`, whose tree keeps it.
    hba::host::RenderQuality renderQuality{state.state, static_cast<int>(kQualityFactors.size())};
    hba::host::CpuLoad cpuLoad;
    CurveStore curves;
    Matrix matrix;
    Presets presets;
    hba::host::HostPrograms programs{*this, presets, [this] { resampler.invalidate(); }};
    Analysis analysis;
    Resampler resampler;
    // Owned here rather than by the editor, so undo and A/B survive closing and reopening it.
    hba::core::History<HistorySnapshot> history;

  private:
    void parameterChanged(const juce::String& id, float value) override;
    void handleAsyncUpdate() override;
    void prepareEngine();
    Transport readTransport() const;
    void handleMidi(const juce::MidiMessage& message) noexcept;

    ParameterValues values_;
    std::atomic<double> pipelineTailSeconds_{0.0};
    Engine engine_;
    hba::host::MidiExpressionParser midiParser_{2.0f};
    double sampleRate_ = 48000.0;
    int blockSize_ = 512;
    std::vector<float> masterTap_, subTap_, growlTap_;
    ModCurves audioCurves_ = defaultModCurves();
    ModRoutes audioRoutes_ = defaultRoutes();
    // MPE: the channel each note arrived on, and each channel's latest bend, pressure and slide. The
    // sounding note's channel is the one whose expression plays.
    struct ChannelExpression {
        float bend = 0.0f; // semitones
        float pressure = 0.0f;
        float slide = 0.5f;
    };
    std::array<int, 128> noteChannel_{};
    std::array<ChannelExpression, 17> channelExpression_{};
    void applyChannelExpression(int channel) noexcept;

    std::atomic<int> lastNote_ { 29 };
    std::atomic<double> lastBpm_ { 174.0 };
    std::atomic<bool> auditionWanted_{false};
    bool auditionPlaying_ = false;
    int lastBendChoice_ = 0;

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSustainCc, hba::core::kSlideCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};
}
