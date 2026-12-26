// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "Matrix.h"
#include "MidiExporter.h"
#include "cl/params.h"
#include "PatternStore.h"
#include "Presets.h"
#include "Telemetry.h"
#include "cl/engine.h"

#include <hba/core/history.h>
#include <hba/host/cpu_load.h>
#include <hba/host/host_programs.h>
#include <hba/host/midi_learn.h>
#include <hba/host/parameters.h>
#include <hba/host/studio_processor.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <bitset>
#include <string>
#include <vector>

namespace cl {

using hba::host::toJuce;

class PluginProcessor final : public hba::host::StudioProcessor<PluginProcessor> {
  public:
    PluginProcessor();
    ~PluginProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void reset() override {
        learn_.resetWheel();
        engine_.silence();
    }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    // Sends a note-off for every note Cutline has sounding, then passes the incoming MIDI through.
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;

    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return wrapperType == wrapperType_AudioUnit; }
    double getTailLengthSeconds() const override;

    void getStateInformation(juce::MemoryBlock& destination) override;
    bool restoreSession(const void* data, int size) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }
    void loadDefaultState();

    // Everything the player edits and a preset carries: one Undo step restores it whole.
    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        MotionCurves curves = defaultMotionCurves();
        ModRoutes routes{};
        MacroNames macroNames{};
        GrooveBank bank{};
        hba::host::DepthAutomation::Held depths;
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
    hba::host::HostPrograms programs{*this, presets};
    Telemetry telemetry;
    MidiExporter exporter;
    hba::core::History<HistorySnapshot> history;
    hba::host::CpuLoad cpuLoad;

  private:
    static BusesProperties makeOutputBuses();
    Transport readTransport(int numSamples);
    void ingestMidi(const juce::MidiBuffer& midi, const Transport& transport);

    hba::host::ParameterSnapshotter<Params, decltype(kParams)> values_;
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

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSustainCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace cl
