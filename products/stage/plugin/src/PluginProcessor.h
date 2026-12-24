// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Stage on a track: an instrument that makes no sound. Its notes choose scenes, its optional sidechain is what the ear
// hears, and the matrix plays the scene's eight controls; all of it goes to the Stage Screen.
#pragma once

#include "BlockSender.h"
#include "Presets.h"
#include "RouteStore.h"
#include "ScreenLink.h"
#include "st/engine.h"
#include "st/params.h"
#include "st/ui/model.h"

#include <hba/core/history.h>
#include <hba/host/cpu_load.h>
#include <hba/host/host_programs.h>
#include <hba/host/host_transport.h>
#include <hba/host/midi_expression.h>
#include <hba/host/midi_learn.h>
#include <hba/host/parameters.h>
#include <hba/host/studio_processor.h>
#include <hba/host/telemetry_channel.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace st {

using hba::host::toJuce;

class PluginProcessor final : public hba::host::StudioProcessor<PluginProcessor>, private juce::VST3ClientExtensions {
  public:
    explicit PluginProcessor(const juce::File& hub = ScreenLink::hubFile());
    ~PluginProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    double getTailLengthSeconds() const override { return 0.0; }
    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return this; }

    void getStateInformation(juce::MemoryBlock& destination) override;
    bool restoreSession(const void* data, int size) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }

    Params currentParams() const noexcept { return values_.snapshot(); }

    // What this track plays (kDrumsRole, or a layer 1 to 4). The session keeps it; presets and undo leave it alone.
    int role() const noexcept { return role_.load(); }
    void setRole(int role);
    bool screenConnected() const noexcept { return link_.connected(); }
    std::uint64_t dropped() const noexcept { return wire_->events.dropped(); }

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
        hba::host::DepthAutomation::Held depths;
        std::string presetName;

        bool operator==(const HistorySnapshot&) const = default;
    };

    juce::AudioProcessorValueTreeState state;
    hba::host::CpuLoad cpuLoad;
    CurveStore curves;
    RouteStore modulation;
    Presets presets;
    hba::host::HostPrograms programs{*this, presets};
    hba::host::TelemetryChannel<TelemetrySnapshot> telemetry;
    hba::core::History<HistorySnapshot> history;

  private:
    // A sidechain, so a host offers it as one: JUCE would call an instrument's first input its main input.
    bool getPluginHasMainInput() const override { return false; }
    void handleMidi(const juce::MidiMessage& message) noexcept;

    hba::host::ParameterSnapshotter<Params, decltype(kParams)> values_;
    Engine engine_;
    hba::host::MidiExpressionParser midiParser_{1.0f}; // the wheel's whole travel is -1..1
    hba::host::StandaloneClock standalone_{120.0};
    double sampleRate_ = 48000.0;
    ModCurves audioCurves_ = defaultModCurves();
    ModRoutes audioRoutes_ = defaultRoutes();

    std::unique_ptr<Wire> wire_ = std::make_unique<Wire>();
    BlockSender sender_{*wire_};
    ScreenLink link_;
    const int firstLayer_; // the layer it opened on, for a session that names none
    std::atomic<int> role_;

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSlideCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace st
