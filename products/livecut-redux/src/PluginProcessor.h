// SPDX-License-Identifier: GPL-3.0-or-later
// Livecut Redux's processor: the host's parameters (lc/params.h), the modulation matrix and drawn curves handed to
// the audio thread, the Cutter clocked at the position it renders (Studio renders half a second late), the
// modulation runtime answering it block by block, Play's gate, the spectral engine, Hold, capture, the output, and
// the editor's telemetry (lc/telemetry.h) at the sample the host plays.
#pragma once

#include "AuditionPlayer.h"
#include "CaptureService.h"
#include "DisplayState.h"
#include "OutputMixer.h"
#include "Parameters.h"
#include "Presets.h"
#include "RouteStore.h"
#include "StreamResources.h"
#include "engine/Cutter.h"
#include "engine/EngineTelemetry.h"
#include "engine/ModulationRuntime.h"
#include "engine/PadGate.h"
#include "engine/WetHold.h"

#include <StudioHistory.h>
#include <hba/host/cpu_load.h>
#include <hba/host/midi_learn.h>
#include <hba/host/host_programs.h>
#include <hba/host/telemetry_channel.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <lc/modulation.h>
#include <lc/modulators.h>
#include <lc/params.h>
#include <lc/telemetry.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

class LivecutAudioProcessor;

namespace livecut {
using TelemetryChannel = hba::host::TelemetryChannel<lc::Telemetry>;

// Defined with the editor, so the processor compiles without the interface's headers.
juce::AudioProcessorEditor* createEditor(LivecutAudioProcessor& processor);

// Everything the user can change that a preset carries, but the performer's hand (Cut and Latch): one undo step
// restores it all.
struct HistorySnapshot {
    std::array<float, lc::kParamCount> params{};
    lc::ModCurves curves = lc::defaultModCurves();
    lc::ModRoutes routes = lc::defaultRoutes();
    lc::MacroNames macroNames = lc::defaultMacroNames();
    std::string presetName;
    LIVECUT_EXACT_EQUALITY(HistorySnapshot)
};
} // namespace livecut

class LivecutAudioProcessor final : public juce::AudioProcessor,
                                    public hba::host::MidiLearnHost,
                                    private livecut::engine::Cutter::Observer,
                                    private juce::AudioProcessorValueTreeState::Listener,
                                    private juce::Timer {
    // First: everything below reads it.
    juce::AudioProcessorValueTreeState parameters;

  public:
    // Optional worker test seam is borrowed until processor destruction; factory passes nullptr.
    explicit LivecutAudioProcessor(livecut::spectral::TestHooks* hooks = nullptr);
    ~LivecutAudioProcessor() override;
    enum class ModeState { unprepared, active, pendingObservation, pendingPlaying, pendingHostChange, error };
    // Mode and Spectral change the stream and its latency: a change waits for the host to stop, then applies.
    void applyRequestedMode();
    livecut::ProcessingMode activeMode() const { return publishedMode.load(std::memory_order_acquire); }
    ModeState modeState() const { return publishedModeState.load(std::memory_order_acquire); }
    int reportedLatencySamples() const { return publishedLatency.load(std::memory_order_acquire); }
    juce::String transformStatusText() const;
    bool activeSpectral() const { return publishedSpectral.load(std::memory_order_acquire); }
    int spectralAddedLatencySamples() const { return display.spectralDelay.load(std::memory_order_acquire); }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return programs.count(); }
    int getCurrentProgram() override { return programs.current(); }
    void setCurrentProgram(int index) override { programs.select(index); }
    const juce::String getProgramName(int index) override { return programs.name(index); }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;
    hba::host::MidiLearn& midiLearn() override { return learn_; }

    juce::AudioProcessorValueTreeState& getParameterState() { return parameters; }
    const livecut::engine::Cutter& getCutter() const {
        jassert(stream != nullptr);
        return stream->cutter;
    }
    const livecut::DisplayState& getDisplayState() const { return display; }
    livecut::CaptureService& getCaptureService() { return capture; }
    livecut::AuditionPlayer& getAuditionPlayer() { return audition; }
    const livecut::AuditionPlayer& getAuditionPlayer() const { return audition; }
    livecut::Presets& getPresets() { return presets; }
    const livecut::Presets& getPresets() const { return presets; }
    lc::Params currentParams() const noexcept { return reader.read(); }

    // The modulation matrix and the macros' names (the session's; a preset load replaces them).
    lc::ModRoutes routes() const { return modulation.routes(); }
    void setRoutes(const lc::ModRoutes& routes) { modulation.setRoutes(routes); }
    lc::MacroNames macroNames() const { return modulation.macroNames(); }
    void setMacroNames(const lc::MacroNames& names) { modulation.setMacroNames(names); }

    // The editor's Cut button (Play: Held): held while pressed, like a MIDI note.
    void setCutHeld(bool held) noexcept { editorCutHeld.store(held, std::memory_order_relaxed); }

    livecut::TelemetryChannel telemetry;
    livecut::CurveStore curves;
    livecut::RouteStore modulation;
    livecut::Presets presets;
    hba::host::HostPrograms programs{*this, parameters.state, programBank(), hba::product::programs};
    hba::studio::History<livecut::HistorySnapshot> history;
    hba::host::CpuLoad cpuLoad;

    juce::String holdStatusText() const;

  private:
    hba::host::HostPrograms::Bank programBank();
    void timerCallback() override;
    void parameterChanged(const juce::String& id, float value) override;
    void tryApplyMode();
    void reconcileLatency();
    void observeTransport();
    void observeTransport(const juce::Optional<juce::AudioPlayHead::PositionInfo>&);
    void handleMidiInput(const juce::MidiBuffer& midi);
    void process(juce::AudioBuffer<float>&, bool bypass);
    void beginRenderBlock(const livecut::RenderContext& context, std::int64_t renderFrame, bool newEpoch);
    void applyRenderSettings(const livecut::engine::Settings& settings);
    void publishDisplay();
    void publishTransformDisplay();
    // `now`: whatever the throttle says (a fault).
    void publishTelemetry(const juce::AudioBuffer<float>& output, bool now);
    void discontinuity(int) noexcept HBA_NONBLOCKING override;
    void barStarted(int, std::int64_t) noexcept HBA_NONBLOCKING override;
    void phraseCompleted(int) noexcept HBA_NONBLOCKING override;
    void phraseStarted(int, bool) noexcept HBA_NONBLOCKING override;
    void collectOrDispatch(livecut::spectral::Event);
    void dispatchEvent(const livecut::spectral::Event&);
    void renderSpectralOutput(const livecut::spectral::Result&, float&, float&);
    void publishSpectralConfiguration();
    livecut::spectral::DisplaySnapshot sourceDisplay() const;
    void publishSourceDisplay(const livecut::spectral::DisplaySnapshot&);
    void failStream();
    void enterReplacementLock();
    bool enterCurrentOperation(std::uint64_t);
    void publishStopHandle();
    void processOutput(int, float dryLeft, float dryRight, float& left, float& right) noexcept HBA_NONBLOCKING override;
    void resetPlayState(lc::Play play, double sampleRate);

    livecut::ParameterReader reader;
    livecut::spectral::TestHooks* spectralTestHooks = nullptr;
    std::unique_ptr<livecut::StreamResources> stream;
    livecut::DisplayState display;
    livecut::OutputMixer mixer;
    livecut::CaptureService capture;
    livecut::AuditionPlayer audition;
    livecut::engine::WetHold wetHold;
    livecut::engine::PadGate gate; // Play: Held
    livecut::engine::ModulationRuntime runtime;
    livecut::engine::PhraseWaves waves;
    lc::ModRoutes audioRoutes = lc::defaultRoutes();
    lc::ModCurves audioCurves = lc::defaultModCurves();
    livecut::engine::Settings renderSettings;
    lc::Play renderPlay = lc::Play::always;
    float gateGain = 1.0f;
    // Always's first cut after an idle Held gate fades in over the input: 0 until the cutter starts, then up to 1
    // over 5 ms. 1 when not entering.
    float alwaysEntryGain = 1.0f, alwaysEntryStep = 1.0f;
    double processingSampleRate = 48000.0, processingBeatsPerSample = 0.0, processingBeatsPerBar = 4.0;
    double processingBpm = 120.0;
    double processingBeat = 0.0; // the host's place, in quarter notes, at the end of the last sample rendered
    double standalonePpq = 0.0;  // internal transport fallback for Standalone builds without a host playhead
    // The sample heard (rendered, before the spectral engine's delay): its place in its phrase, before swing, and
    // the phrase it belongs to.
    double renderedPosition = 0.0;
    std::uint32_t renderedPhrase = 0;
    std::atomic<bool> resetHoldRequested{false};
    std::uint64_t transportEpochCounter = 1;
    bool processingRunning = false;
    bool barCaptureWasRunning = false;
    livecut::spectral::Packet* collectingPacket = nullptr;
    bool collectingAfter = false, haveDelayedDisplay = false;
    livecut::spectral::DisplaySnapshot delayedDisplay, chunkDisplay;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> spectralMix{1.0f};
    // Lifecycle-only mutex-protected stop handle; audio never acquires this lock.
    mutable std::mutex stopHandleMutex;
    std::shared_ptr<const livecut::spectral::StopHandle> activeStopPublication;
    // The performer's MIDI: the notes held (any holds Cut), the mod wheel, pressure and slide.
    std::array<std::uint64_t, 2> midiNotes{};
    bool midiPressed = false; // a note began in this buffer
    float midiWheel = 0.0f, midiPressure = 0.0f, midiSlide = 0.0f;
    std::atomic<bool> editorCutHeld{false};
    // The meters over the last block.
    float inputPeakL = 0.0f, inputPeakR = 0.0f;
    // The telemetry being built, the phrase heard before the current one (the spectral engine plays a phrase's end
    // after the Cutter has started the next), and its number.
    lc::Telemetry published{};
    lc::PhraseReport previousPhrase{}, completedPhrase{};
    std::uint32_t publishedPhrase = 0, previousPhraseNumber = 0, completedPhraseNumber = 0;
    static constexpr int kPublishFrames = 128;
    int framesSincePublish = 0;
    std::atomic<bool> publishedSpectral{false};
    std::atomic<livecut::ProcessingMode> publishedMode{livecut::ProcessingMode::live};
    std::atomic<ModeState> publishedModeState{ModeState::unprepared};
    enum class AudioObservation { unknown, stopped, playing };
    std::atomic<AudioObservation> observedTransport{AudioObservation::unknown};
    std::atomic<bool> applyPending{false};
    std::atomic<int> publishedLatency{0};
    std::atomic<std::uint64_t> configurationGeneration{0}; // mutated under callback guard
    std::uint64_t publishedGeneration = 0;                 // callback-guard protected
    int declaredLatency = 0; // callback-guard protected; retained during normal host deactivation
    std::atomic<bool> latencyUpdateInProgress{false};
    bool preparationFailed = false;

    // After `state`, whose parameters it moves.
    hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc, hba::core::kSlideCc}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LivecutAudioProcessor)
};
