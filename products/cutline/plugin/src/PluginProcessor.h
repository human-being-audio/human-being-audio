// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Matrix.h"
#include "MidiExporter.h"
#include "Parameters.h"
#include "PatternStore.h"
#include "Presets.h"
#include "StudioHistory.h"
#include "Telemetry.h"
#include "cl/engine.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <bitset>
#include <string>
#include <vector>

namespace cl {

class PluginProcessor final : public juce::AudioProcessor {
  public:
    PluginProcessor();
    ~PluginProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    // Sends a note-off for every note Cutline has sounding, then passes the incoming MIDI through.
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return wrapperType == wrapperType_AudioUnit; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destination) override;
    void setStateInformation(const void* data, int size) override;
    void loadDefaultState();

    // Everything the player edits and a preset carries: one Undo step restores it whole.
    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        MotionCurves curves = defaultMotionCurves();
        ModRoutes routes{};
        MacroNames macroNames{};
        GrooveBank bank{};
        std::string presetName;

        bool operator==(const HistorySnapshot&) const = default;
    };

    // A lane's drum struck from the editor: lock-free, picked up at the start of the next block (it sounds while the
    // transport is stopped too).
    void strikeLane(int lane, int velocity) noexcept;
    // The parameters as set (message thread).
    Params currentParams() const;
    double engineSampleRate() const noexcept { return sampleRate_; }

    juce::AudioProcessorValueTreeState state;
    CurveStore curves;
    PatternStore patterns;
    Matrix matrix;
    Presets presets;
    Telemetry telemetry;
    MidiExporter exporter;
    hba::studio::History<HistorySnapshot> history;

  private:
    Transport readTransport(int numSamples);
    void ingestMidi(const juce::MidiBuffer& midi, const Transport& transport);

    ParameterValues values_;
    Engine engine_;
    MotionCurves audioCurves_ = defaultMotionCurves();
    ModRoutes audioRoutes_{};
    std::array<std::atomic<int>, kDrumLaneCount> strikes_{};
    MidiEventBuffer outEvents_{};
    juce::MidiBuffer bypassMidi_; // note-offs then the pass-through input, while bypassed
    // Notes whose note-on passed through while bypassed, per channel: their note-offs must reach the instrument even
    // after bypass ends, and no other note-off passes through while bypassed.
    std::array<std::bitset<128>, 16> passedThrough_{};
    std::bitset<16> sustainPassed_{}; // channels whose sustain pedal went down while bypassed
    juce::MidiBuffer releaseMidi_;    // after bypass: the releases of what passed through while bypassed
    double sampleRate_ = 48000.0;
    double standalonePpq_ = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace cl
