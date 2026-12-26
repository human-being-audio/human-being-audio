// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Family.h"
#include "Library.h"
#include "Presets.h"
#include <hba/core/history.h>
#include <hba/host/cpu_load.h>
#include <hba/host/host_programs.h>
#include <hba/host/midi_learn.h>
#include <hba/host/midi_expression.h>
#include <hba/host/mpe.h>
#include <hba/host/parameters.h>
#include <hba/host/realtime_updater.h>
#include <hba/host/studio_processor.h>
#include <hba/host/peak_meter.h>
#include <hba/host/telemetry_channel.h>
#include <kd/sampler.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>

namespace kd {
class Browser;
// What the browser shows: the map, the pin, the search and its filters, and where the map is looking. The session
// keeps it beside the kit.
struct Session {
    juce::String location, mapId, pin, query;
    float zoom = 1, x = 0, y = 0;
    Match match = Match::overall;
    std::uint32_t families = kAllFamilies;
    bool starredOnly = false;
    Sort sort = Sort::map;
    bool operator==(const Session&) const = default;
};

class Processor final : public hba::host::StudioProcessor<Processor>, private hba::host::RealtimeAsyncUpdater {
  public:
    explicit Processor(juce::File cache = {});
    ~Processor() override;
    void prepareToPlay(double rate, int frames) override;
    void releaseResources() override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override;
    void processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override;
    bool isBusesLayoutSupported(const BusesLayout& buses) const override;
    double getTailLengthSeconds() const override;
    juce::AudioProcessorEditor* createEditor() override;
    void getStateInformation(juce::MemoryBlock& data) override;
    bool restoreSession(const void* data, int bytes) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }

    // The kit's values as the next block plays them.
    Params currentParams() const noexcept { return values_.snapshot(); }
    // Sets the parameters that differ, each as the host is told of an edit.
    void setParams(const Params& params);
    ModRoutes routes() const { return modulation.routes(); }
    void setRoutes(const ModRoutes& routes) { modulation.setRoutes(routes); }
    MacroNames macroNames() const { return modulation.macroNames(); }
    void setMacroNames(const MacroNames& names) { modulation.setMacroNames(names); }

    // Everything a kit carries: one undo step restores it all.
    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        ModCurves curves = defaultModCurves();
        ModRoutes routes = defaultRoutes();
        MacroNames macroNames = defaultMacroNames();
        hba::host::DepthAutomation::Held depths;
        std::string presetName;
        Kit kit;
        bool operator==(const HistorySnapshot&) const = default;
    };
    HistorySnapshot snapshot() const;
    // One undo step for an edit of the kit's document, taken before it.
    void rememberKit() { history.push(snapshot()); }

    Session session() const;
    void setSession(const Session& next);
    juce::String error() const { return failure; }
    void clearError() { failure.clear(); }
    Browser& browser();
    bool prepared() const { return ready.load(); }

    juce::AudioProcessorValueTreeState state;
    hba::host::MpeSwitch mpe{state.state};
    hba::host::CpuLoad cpuLoad;
    CurveStore curves;
    RouteStore modulation;
    KitStore kit;
    Presets presets;
    hba::host::HostPrograms programs{*this, presets};
    hba::core::History<HistorySnapshot> history;
    Engine engine;
    Sampler sampler;
    // What the kit last played, the matrix's sources and Motion included, for the editor.
    hba::host::TelemetryChannel<Report> telemetry;
    // The output's sample peaks since the editor last read them.
    hba::host::PeakSinceLastRead meterLeft, meterRight;

  private:
    static BusesProperties makeOutputBuses();
    void handleAsyncUpdate() override;
    juce::File folder;
    juce::String failure;
    // rebuild: the next async update loads the kit again, for a new rate.
    std::atomic<bool> ready{}, restore{}, rebuild{};
    hba::host::ParameterSnapshotter<Params, decltype(kParams)> values_;
    // Audio thread: the last block was bypassed.
    bool bypassed_ = false;
    ModRoutes audioRoutes_ = defaultRoutes();
    ModCurves audioCurves_ = defaultModCurves();
    std::unique_ptr<Browser> instance;
    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSustainCc, hba::core::kSlideCc}};
    hba::host::MidiExpressionParser expression_;
};
} // namespace kd
