// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/host_transport.h>
#include <hba/host/render_midi_block.h>

#include <algorithm>

namespace xd {

namespace {
const juce::String kQualityId{"quality"};

// The dry delay and spectrum tap see the input before the engine's own non-finite guard.
void cleanInput(float* data, int count) noexcept {
    for (int i = 0; i < count; ++i)
        if (!std::isfinite(data[i]))
            data[i] = 0.0f;
}
} // namespace

PluginProcessor::PluginProcessor()
    : StudioProcessor(BusesProperties()
                          .withInput("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state(*this, nullptr, "Crossdrive", hba::host::makeParameterLayout(kParams)),
      curves(state, defaultModCurves(), juce::Identifier("CrossdriveModCurves"), true), modulation(state),
      presets(state, curves, modulation), values_(state, kParams) {
    state.addParameterListener(kQualityId, this);
}

PluginProcessor::~PluginProcessor() {
    state.removeParameterListener(kQualityId, this);
    cancelPendingUpdate();
}

double PluginProcessor::getTailLengthSeconds() const { return Engine::tailSeconds(); }

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sampleRate_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
    blockSize_ = std::max(1, samplesPerBlock);
    const auto scratchSize = static_cast<std::size_t>(std::max(4096, blockSize_));
    monoScratchR_.assign(scratchSize, 0.0f);
    inScratchL_.assign(scratchSize, 0.0f);
    inScratchR_.assign(scratchSize, 0.0f);
    analysis.setSampleRate(sampleRate_);
    cpuLoad.prepare(sampleRate_);
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    const auto quality =
        static_cast<std::size_t>(renderQuality.played(values_.snapshot().choice(ParamId::quality), isNonRealtime()));
    engine_.prepare(sampleRate_, blockSize_, kQualityFactors[quality]);
    engine_.setModCurves(curves.all());
    engine_.setRoutes(modulation.routes());
    dryDelay_.prepare(engine_.latencySamples());
    fadeSamples_ = std::max(1, static_cast<int>(std::lround(0.004 * sampleRate_)));
    resumeDry_.setSize(2, dryDelay_.delay() + fadeSamples_);
    resumeLeft_ = 0;
    setLatencySamples(engine_.latencySamples());
    analysis.setLatency(engine_.latencySamples());
}

void PluginProcessor::parameterChanged(const juce::String&, float) {
    if (const auto* mm = juce::MessageManager::getInstanceWithoutCreating();
        mm != nullptr && mm->isThisTheMessageThread())
        handleAsyncUpdate();
    else
        triggerAsyncUpdate();
}

void PluginProcessor::handleAsyncUpdate() {
    suspendProcessing(true);
    prepareEngine();
    suspendProcessing(false);
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return hba::host::isEffectLayoutSupported(layouts);
}

Transport PluginProcessor::readTransport() const {
    Transport transport;
    hba::host::readClockTransport(getPlayHead(), transport);
    return transport;
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    struct Sink {
        Engine& engine;
        void onNoteOn(int note, float) noexcept { engine.noteOn(note); }
        void onNoteOff(int note) noexcept { engine.noteOff(note); }
        void onPitchBend(float semitones) noexcept { engine.pitchBend(semitones); }
        void onPitchBendRange(float) noexcept {}
        void onModWheel(float norm01) noexcept { engine.setModWheel(norm01); }
        void onSustain(bool) noexcept {}
        void onTimbre(float norm01) noexcept { engine.setTimbre(norm01); }
        void onChannelPressure(float norm01) noexcept { engine.setAftertouch(norm01); }
        void onPolyAftertouch(int, float norm01) noexcept { engine.setAftertouch(norm01); }
        void onResetControllers() noexcept {
            engine.setModWheel(0.0f);
            engine.setTimbre(0.5f);
            engine.setAftertouch(0.0f);
            engine.pitchBend(0.0f);
        }
        void onAllNotesOff() noexcept { engine.allNotesOff(); }
    };
    midiParser_.process(message, Sink{engine_});
}

void PluginProcessor::reset() {
    engine_.reset();
    dryDelay_.reset();
    resumeLeft_ = 0;
    wasBypassed_ = false;
}

void PluginProcessor::consumeMidi(juce::MidiBuffer& midi) noexcept {
    for (const auto event : midi)
        if (event.numBytes <= 3)
            handleMidi(event.getMessage());
    midi.clear();
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    learn_.process(midi);
    consumeMidi(midi);
    if (buffer.getNumSamples() <= 0 || buffer.getNumChannels() < 1)
        return;
    wasBypassed_ = true;
    const int channels = hba::host::MonoInputWidener::widenMain(*this, buffer);
    for (int ch = 0; ch < channels; ++ch)
        cleanInput(buffer.getWritePointer(ch), buffer.getNumSamples());
    dryDelay_.playBypassed(buffer.getArrayOfWritePointers(), channels, buffer.getNumSamples());
    TelemetrySnapshot idle{};
    idle.sampleRate = static_cast<float>(sampleRate_);
    idle.oversampling = engine_.oversamplingFactor();
    analysis.setTelemetry(idle);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || buffer.getNumChannels() < 1) {
        consumeMidi(midi);
        return;
    }
    if (wasBypassed_) {
        engine_.clearAudio();
        resumeLeft_ = resumeDry_.getNumSamples();
        wasBypassed_ = false;
    }

    const hba::host::MonoInputWidener input(*this, buffer);
    const int mainCh = input.channels();
    juce::AudioBuffer<float> mainBus(buffer.getArrayOfWritePointers(), mainCh, numSamples);
    const bool isMono = mainCh == 1;

    const Params params = values_.snapshot();
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (modulation.pull(audioRoutes_))
        engine_.setRoutes(audioRoutes_);

    const Transport blockStart = readTransport();
    const double quartersPerSample = blockStart.bpm / 60.0 / sampleRate_;
    const int maxChunk = static_cast<int>(std::min({monoScratchR_.size(), inScratchL_.size(), inScratchR_.size()}));
    if (maxChunk <= 0) {
        buffer.clear();
        midi.clear();
        return;
    }

    // The engine meters each slice it is given; the block's meters are the loudest of its slices.
    decltype(TelemetrySnapshot::stemPeaks) peaks{};
    float grDb = 0.0f, inL = 0.0f, inR = 0.0f, outL = 0.0f, outR = 0.0f;
    hba::host::renderMidiBlock(
        mainBus, midi, monoScratchR_, maxChunk,
        [&](int offset, int count, float* left, float* right) {
            const auto [scLeft, scRight] = input.widen(offset, count, left, right, monoScratchR_);
            cleanInput(left, count);
            cleanInput(right, count);
            std::copy_n(left, count, inScratchL_.data());
            std::copy_n(right, count, inScratchR_.data());
            // Returning from bypass, play the delayed input until the limiter fills, then
            // fade over 4 ms. This includes hits still queued when the host changed its mind.
            const int returning = std::min(count, resumeLeft_);
            if (returning > 0) {
                resumeDry_.copyFrom(0, 0, left, returning);
                if (!isMono)
                    resumeDry_.copyFrom(1, 0, right, returning);
                dryDelay_.playBypassed(resumeDry_.getArrayOfWritePointers(), mainCh, returning);
            }
            float* remainder[]{left + returning, right + returning};
            dryDelay_.advance(remainder, mainCh, count - returning);
            Transport transport = blockStart;
            transport.ppq += quartersPerSample * offset;
            engine_.process(params, transport, left, right, count, scLeft, scRight);
            const TelemetrySnapshot& sliceMeters = engine_.telemetry();
            for (std::size_t i = 0; i < peaks.size(); ++i)
                peaks[i] = std::max(peaks[i], sliceMeters.stemPeaks[i]);
            grDb = std::max(grDb, sliceMeters.gainReductionDb);
            inL = std::max(inL, sliceMeters.inPeakL);
            inR = std::max(inR, sliceMeters.inPeakR);
            if (returning > 0) {
                const auto* dryLeft = resumeDry_.getReadPointer(0);
                const auto* dryRight = resumeDry_.getReadPointer(isMono ? 0 : 1);
                for (int i = 0; i < returning; ++i) {
                    const float dry =
                        std::min(1.0f, static_cast<float>(resumeLeft_--) / static_cast<float>(fadeSamples_));
                    left[i] = dry * dryLeft[i] + (1.0f - dry) * left[i];
                    right[i] = dry * dryRight[i] + (1.0f - dry) * right[i];
                }
                for (int i = 0; i < count; ++i) {
                    outL = std::max(outL, std::abs(left[i]));
                    outR = std::max(outR, std::abs(right[i]));
                }
            } else {
                outL = std::max(outL, sliceMeters.outPeakL);
                outR = std::max(outR, sliceMeters.outPeakR);
            }
            if (isMono) {
                // Fold to mono here so the analysis sees the mono output; renderMidiBlock's own
                // 0.5 * (L + R) fold of two equal channels then leaves it unchanged.
                for (int i = 0; i < count; ++i)
                    left[i] = right[i] = 0.5f * (left[i] + right[i]);
            }
            analysis.push(inScratchL_.data(), inScratchR_.data(), left, right, count);
        },
        [&](const juce::MidiMessage& message) { handleMidi(message); });
    midi.clear();
    TelemetrySnapshot snapshot = engine_.telemetry();
    snapshot.stemPeaks = peaks;
    snapshot.gainReductionDb = grDb;
    snapshot.inPeakL = inL;
    snapshot.inPeakR = inR;
    snapshot.outPeakL = outL;
    snapshot.outPeakR = outR;
    analysis.setTelemetry(snapshot);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    writeSession(state.copyState(), destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    // A session starts from the defaults: whatever it does not carry (a parameter, the routes, the macros' names,
    // a curve) reads as its default, not as this instance last held it (nor as the preset a new instance opens on).
    auto session = readSession(data, size);
    if (!session.isValid())
        return;
    state.replaceState(session);
    learn_.restore(session);
    curves.reloadFromState();
    modulation.reloadFromState();
    history = {}; // undo and A/B belong to the session that was replaced
}

} // namespace xd

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new xd::PluginProcessor(); }
