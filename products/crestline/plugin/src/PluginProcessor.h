// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Analysis.h"
#include "Parameters.h"
#include "Presets.h"
#include "RouteStore.h"
#include "cr/engine.h"

#include <hba/core/history.h>
#include <hba/host/cpu_load.h>
#include <hba/host/effect_buses.h>
#include <hba/host/host_programs.h>
#include <hba/host/midi_expression.h>
#include <hba/host/midi_learn.h>
#include <hba/host/render_quality.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <string>
#include <vector>

namespace cr {

class PluginProcessor final : public juce::AudioProcessor, public hba::host::MidiLearnHost, private juce::Timer {
  public:
    PluginProcessor();
    ~PluginProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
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

    Params currentParams() const noexcept { return values_.snapshot(); }

    ModRoutes routes() const { return modulation.routes(); }
    void setRoutes(const ModRoutes& routes) { modulation.setRoutes(routes); }
    MacroNames macroNames() const { return modulation.macroNames(); }
    void setMacroNames(const MacroNames& names) { modulation.setMacroNames(names); }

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
    hba::host::RenderQuality renderQuality{state.state, static_cast<int>(choices::oversample.size())};
    hba::host::CpuLoad cpuLoad;
    CurveStore curves;
    RouteStore modulation;
    Presets presets;
    hba::host::HostPrograms programs{*this, presets};
    Analysis analysis;
    hba::core::History<HistorySnapshot> history;

  private:
    struct BypassDelay {
        static constexpr int kMax = law::kPrecisionLatencySamples;
        static constexpr int kCap = 512;
        std::array<float, kCap> buf{};
        int write = 0;
        int delay = kMax;

        void clear() noexcept {
            buf.fill(0.0f);
            write = 0;
        }
        void setDelay(int samples) noexcept { delay = std::clamp(samples, 0, kMax); }
        float process(float x) noexcept {
            buf[static_cast<std::size_t>(write)] = x;
            const int read = (write - delay + kCap) & (kCap - 1);
            write = (write + 1) & (kCap - 1);
            return buf[static_cast<std::size_t>(read)];
        }
    };

    void timerCallback() override;
    void prepareEngine();
    void syncReportedLatency();
    void advanceDryDelay(juce::AudioBuffer<float>& buffer, int channels, bool bypassed);
    Transport readTransport() const;
    void handleMidi(const juce::MidiMessage& message) noexcept;

    ParameterValues values_;
    Engine engine_;
    std::array<BypassDelay, 2> dryDelay_;
    hba::host::MonoInputWidener widener_;
    hba::host::MidiExpressionParser midiParser_{2.0f};
    double sampleRate_ = 48000.0;
    int blockSize_ = 512;
    int audioLatency_ = law::kPrecisionLatencySamples;
    std::atomic<int> desiredLatency_{law::kPrecisionLatencySamples};
    std::vector<float> monoScratchR_;
    std::vector<float> inScratchL_, inScratchR_;
    ModCurves audioCurves_ = defaultModCurves();
    ModRoutes audioRoutes_ = defaultRoutes();

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSlideCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace cr
