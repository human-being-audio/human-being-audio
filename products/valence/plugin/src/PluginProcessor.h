// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Parameters.h"
#include "Presets.h"
#include "StudioHistory.h"
#include "Telemetry.h"
#include "vl/engine.h"

#include <hba/host/midi_expression.h>
#include <hba/host/state_mailbox.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace vl {

class PluginProcessor final : public juce::AudioProcessor,
                              private juce::AudioProcessorValueTreeState::Listener,
                              private juce::AsyncUpdater {
  public:
    PluginProcessor();
    ~PluginProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destination) override;
    void setStateInformation(const void* data, int size) override;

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

    // Read-only view of the engine for the editor (stage taps are lock-free).
    const Engine& engine() const noexcept { return engine_; }

  private:
    // The host's text for each parameter (a synced LFO's rate as its note value); made before the state
    // whose parameters use it.
    std::shared_ptr<HostText> hostText_ = std::make_shared<HostText>();

  public:
    juce::AudioProcessorValueTreeState state;

  private:
    ParameterValues values_;
    Engine engine_;
    double sampleRate_ = 48000.0;
    hba::host::StateMailbox<ModMatrix> matrixMailbox_{defaultModMatrix()};
    ModMatrix matrixState_ = defaultModMatrix();

  public:
    CurveStore curves;
    Presets presets;
    TelemetryChannel telemetry;
    hba::studio::History<HistorySnapshot> history;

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

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace vl
