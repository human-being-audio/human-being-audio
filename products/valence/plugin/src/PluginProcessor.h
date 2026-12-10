// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Parameters.h"
#include "Presets.h"
#include "Telemetry.h"
#include "vl/engine.h"

#include <hba/core/history.h>
#include <hba/host/cpu_load.h>
#include <hba/host/midi_learn.h>
#include <hba/host/host_programs.h>
#include <hba/host/midi_expression.h>
#include <hba/host/mpe.h>
#include <hba/host/render_quality.h>
#include <hba/host/state_mailbox.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace vl {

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
    double getTailLengthSeconds() const override { return engine_.tailSeconds(currentParams(), modMatrix()); }

    int getNumPrograms() override { return programs.count(); }
    int getCurrentProgram() override { return programs.current(); }
    void setCurrentProgram(int index) override { programs.select(index); }
    const juce::String getProgramName(int index) override { return programs.name(index); }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destination) override;
    void setStateInformation(const void* data, int size) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }

    Params currentParams() const noexcept { return values_.snapshot(); }

    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        LfoCurves curves = defaultLfoCurves();
        ModMatrix modMatrix = defaultModMatrix();
        std::string presetName;
        MacroNames macroNames{};

        bool operator==(const HistorySnapshot&) const = default;
    };

    // The macros' names live in the session (message thread only), saved with it and with presets.
    MacroNames macroNames() const;
    void setMacroNames(const MacroNames& names);

    // A reference: a slot carries its response curve, so a copy per read would be kilobytes every frame.
    const ModMatrix& modMatrix() const noexcept { return matrixState_; }
    void setModMatrix(const ModMatrix& matrix);
    void setModSlot(int index, const ModSlot& slot);

    bool importUserWavFile(const juce::File& file);
    std::string userWavName() const { return userWavName_; }
    const std::vector<float>& userWavPcm() const noexcept { return userWavPcm_; }

    // Read-only view of the engine for the editor (stage taps are lock-free).
    const Engine& engine() const noexcept { return engine_; }

    juce::AudioProcessorValueTreeState state;
    // After `state`, whose tree keeps it.
    hba::host::RenderQuality renderQuality{state.state, static_cast<int>(kQualityFactors.size())};
    hba::host::MpeSwitch mpe{state.state};
    hba::host::CpuLoad cpuLoad;

  private:
    ParameterValues values_;
    Engine engine_;
    double sampleRate_ = 48000.0;
    hba::host::StateMailbox<ModMatrix> matrixMailbox_{defaultModMatrix()};
    ModMatrix matrixState_ = defaultModMatrix();

  public:
    CurveStore curves;
    Presets presets;
    hba::host::HostPrograms programs{*this, presets};
    TelemetryChannel telemetry;
    hba::core::History<HistorySnapshot> history;

  private:
    void parameterChanged(const juce::String& id, float value) override;
    void handleAsyncUpdate() override;
    void prepareEngine();
    void syncMatrixToState();
    void reloadMatrixFromState();
    void syncUserWavToState();
    void reloadUserWavFromState();
    Transport readTransport(int numSamples);
    void handleMidi(const juce::MidiMessage& message) noexcept;

    hba::host::MidiExpressionParser midiParser_{2.0f};
    ModMatrix audioMatrix_ = defaultModMatrix();
    LfoCurves audioCurves_ = defaultLfoCurves();
    std::vector<float> userWavPcm_{};
    std::string userWavName_{};
    int blockSize_ = 512;
    double standalonePpq_ = 0.0;
    std::array<float, 1024> monoScratchR_{};
    std::atomic<bool> pendingPrepare_{false};
    int lastBendChoice_ = 0;
    bool lastMpe_ = false;

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSustainCc, hba::core::kSlideCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace vl
