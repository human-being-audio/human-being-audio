// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "Analysis.h"
#include "Matrix.h"
#include "ln/params.h"
#include "Presets.h"
#include "PrintStore.h"
#include "Resampler.h"
#include "ln/engine.h"

#include <hba/core/history.h>
#include <hba/host/cpu_load.h>
#include <hba/host/host_programs.h>
#include <hba/host/host_transport.h>
#include <hba/host/midi_expression.h>
#include <hba/host/midi_learn.h>
#include <hba/host/mpe.h>
#include <hba/host/parameters.h>
#include <hba/host/realtime_updater.h>
#include <hba/host/render_quality.h>
#include <hba/host/studio_processor.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <cmath>
#include <string>

namespace ln {

class PluginProcessor final : public hba::host::StudioProcessor<PluginProcessor>,
                              private juce::AudioProcessorValueTreeState::Listener,
                              private hba::host::RealtimeAsyncUpdater {
  public:
    PluginProcessor();
    ~PluginProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    double getTailLengthSeconds() const override { return engine_.tailSeconds(currentParams(), playedRoutes()); }

    void getStateInformation(juce::MemoryBlock& destination) override;
    bool restoreSession(const void* data, int size) override;
    // An offline render plays the finished sound: it waits for the prints and ends a print's Solo.
    void setNonRealtime(bool offline) noexcept override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }
    // MidiLearn::exportWheel for a resample. On Solo the wheel plays the open print's routes, but a resample plays the
    // patch, so its own routes say where the wheel goes.
    float exportWheel(float& macro1) const;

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

    // Records the live sound at the note last played: a print of its own, or one more over those there are.
    void triggerPrint(bool stackGeneration);

    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        ModCurves curves = defaultModCurves();
        ModRoutes routes = defaultRoutes();
        MacroNames macroNames = defaultMacroNames();
        hba::host::DepthAutomation::Held depths;
        std::string presetName;
        PrintStore::Snapshot print;

        bool operator==(const HistorySnapshot&) const = default;
    };

    // Declaration order guarantees engine_ outlives printStore (worker joins before engine_ destructs).
    juce::AudioProcessorValueTreeState state;
    // After `state`, whose tree keeps it.
    hba::host::RenderQuality renderQuality{state.state, static_cast<int>(kQualityFactors.size())};
    hba::host::MpeSwitch mpe{state.state};
    hba::host::CpuLoad cpuLoad;

  private:
    // An open print played on its own, as the audio thread reads it.
    struct Solo {
        bool on = false;
        PrintKind kind = PrintKind::first;
        Params params = Params::defaults();
        ModRoutes routes{};
        ModCurves curves = defaultModCurves();
    };

    hba::host::ParameterSnapshotter<Params, decltype(kParams)> values_;
    Engine engine_;
    std::atomic<double> sampleRate_{48000.0};
    std::atomic<int> lastNote_{29};
    std::atomic<double> lastBpm_{172.0};
    std::atomic<bool> auditionWanted_{false};
    hba::host::StateMailbox<Solo> solo_;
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
    void play(const PrintStore::Playing& playing);
    void applyPatch() noexcept;
    void handleMidi(const juce::MidiMessage& message) noexcept;

    hba::host::MidiExpressionParser midiParser_{2.0f};
    int blockSize_ = 512;
    hba::host::StandaloneClock standaloneClock_{172.0};

    ModCurves audioCurves_ = defaultModCurves();
    ModRoutes audioRoutes_ = defaultRoutes();
    Solo audioSolo_;
    std::array<float, 1024> monoScratchR_{};

    std::atomic<bool> pendingPrepare_{false};
    std::atomic<bool> restoringState_{false};
    std::atomic<bool> resetMidiParser_{false};
    int lastBendChoice_ = 0;
    bool lastMpe_ = false;

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSustainCc, hba::core::kSlideCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace ln
