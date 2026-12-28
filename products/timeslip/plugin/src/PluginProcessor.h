// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "Presets.h"
#include "RouteStore.h"
#include "SlotStore.h"
#include "tl/engine.h"
#include "tl/params.h"
#include "tl/ui/model.h"

#include <hba/core/history.h>
#include <hba/host/cpu_load.h>
#include <hba/host/dry_delay.h>
#include <hba/host/effect_buses.h>
#include <hba/host/host_programs.h>
#include <hba/host/midi_expression.h>
#include <hba/host/midi_learn.h>
#include <hba/host/parameters.h>
#include <hba/host/realtime_updater.h>
#include <hba/host/render_quality.h>
#include <hba/host/stereo_analysis_channel.h>
#include <hba/host/studio_processor.h>
#include <hba/host/tail_memo.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace tl {

using hba::host::toJuce;
using Analysis =
    hba::host::StereoAnalysisChannel<ui::Visuals, hba::host::SpectrumOf::input, hba::host::MeterSource::telemetry>;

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
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    double getTailLengthSeconds() const override;

    void getStateInformation(juce::MemoryBlock& destination) override;
    bool restoreSession(const void* data, int size) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }

    Params currentParams() const noexcept { return values_.snapshot(); }
    ModRoutes routes() const { return modulation.routes(); }
    void setRoutes(const ModRoutes& routes) { modulation.setRoutes(routes); }
    MacroNames macroNames() const { return modulation.macroNames(); }
    void setMacroNames(const MacroNames& names) { modulation.setMacroNames(names); }
    int preparedQualityFactor() const noexcept { return engine_.qualityFactor(); }

    // Lock-free SPSC ring of stage pad press/release events from UI thread to audio thread.
    void postStagePad(int slot, bool down) noexcept {
        const std::uint16_t packed =
            static_cast<std::uint16_t>((std::clamp(slot, 0, kSlotCount - 1) & 0xFF) | (down ? 0x100 : 0));
        const std::uint32_t w = padWrite_.load(std::memory_order_relaxed);
        const std::uint32_t r = padRead_.load(std::memory_order_acquire);
        if ((w - r) < kPadRingSize) {
            padRing_[w & (kPadRingSize - 1u)] = packed;
            padWrite_.store(w + 1u, std::memory_order_release);
        }
    }

    struct HistorySnapshot {
        std::array<float, kParamCount> params{};
        ModCurves curves = defaultModCurves();
        ModRoutes routes = defaultRoutes();
        MacroNames macroNames = defaultMacroNames();
        SlotBank slots = defaultSlotBank();
        hba::host::DepthAutomation::Held depths;
        std::string presetName;

        bool operator==(const HistorySnapshot&) const = default;
    };

    juce::AudioProcessorValueTreeState state;
    hba::host::RenderQuality renderQuality{state.state, static_cast<int>(kQualityFactors.size())};
    hba::host::CpuLoad cpuLoad;
    CurveStore curves;
    RouteStore modulation;
    SlotStore slots;
    Presets presets;
    hba::host::HostPrograms programs{*this, presets};
    Analysis analysis;
    hba::core::History<HistorySnapshot> history;

  private:
    struct TailKey {
        std::uint64_t prepared = 0;
        std::uint64_t routes = 0;
        hba::host::DepthAutomation::Held depths;
        std::array<std::uint64_t, Engine::kTailParams.size()> params{};
        bool operator==(const TailKey&) const = default;
    };

    void parameterChanged(const juce::String& id, float value) override;
    void handleAsyncUpdate() override;
    void prepareEngine();
    Transport readTransport(int numSamples) const;
    void handleMidi(const juce::MidiMessage& message) noexcept;
    void consumeMidi(juce::MidiBuffer& midi) noexcept;

    hba::host::ParameterSnapshotter<Params, decltype(kParams)> values_;
    Engine engine_;
    std::atomic<bool> recallPending_{false};
    std::atomic<std::uint64_t> prepared_{0};
    mutable hba::host::TailMemo<TailKey> tail_;
    hba::host::StereoDryDelay dryDelay_;
    hba::host::MidiExpressionParser midiParser_{2.0f};
    double sampleRate_ = 48000.0;
    int blockSize_ = 512;
    std::vector<float> monoScratchR_;
    std::vector<float> inScratchL_, inScratchR_;
    ModCurves audioCurves_ = defaultModCurves();
    ModRoutes audioRoutes_ = defaultRoutes();
    SlotBank audioSlots_ = defaultSlotBank();
    static constexpr std::uint32_t kPadRingSize = 16u;
    std::array<std::uint16_t, kPadRingSize> padRing_{};
    std::atomic<std::uint32_t> padWrite_{0};
    std::atomic<std::uint32_t> padRead_{0};
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSlideCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};

} // namespace tl
