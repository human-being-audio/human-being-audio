// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/host_transport.h>
#include <hba/host/render_midi_block.h>

#include <algorithm>

namespace cr {

namespace {
// The AAX automation list has no section headings to distinguish these two releases.
constexpr auto kAaxParams = [] {
    auto specs = kParams;
    specs[static_cast<std::size_t>(ParamId::limRelease)].name = "Limiter Release";
    specs[static_cast<std::size_t>(ParamId::ottRelease)].name = "Multiband Release";
    return specs;
}();
} // namespace

PluginProcessor::PluginProcessor()
    : StudioProcessor(BusesProperties()
                          .withInput("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state(*this, nullptr, "PeakMantle",
            hba::host::makeParameterLayout(wrapperType == wrapperType_AAX ? kAaxParams : kParams)),
      curves(state, defaultModCurves(), juce::Identifier("PeakMantleModCurves"), true), modulation(state),
      presets(state, curves, modulation), values_(state, kParams) {
    syncReportedLatency();
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        startTimerHz(30);
}

PluginProcessor::~PluginProcessor() { stopTimer(); }

double PluginProcessor::getTailLengthSeconds() const { return engine_.tailSeconds(currentParams(), routes()); }

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    learn_.resetWheel();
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
    engine_.prepare(sampleRate_, blockSize_);
    engine_.setModCurves(curves.all());
    engine_.setRoutes(modulation.routes());
    const int lat = Engine::latencySamplesFor(values_.snapshot());
    audioLatency_ = lat;
    desiredLatency_.store(lat, std::memory_order_release);
    dryDelay_.prepare(law::kPrecisionLatencySamples, sampleRate_);
    dryDelay_.setDelay(lat);
    setLatencySamples(lat);
    analysis.setLatency(lat);
}

void PluginProcessor::timerCallback() { syncReportedLatency(); }

void PluginProcessor::syncReportedLatency() {
    const int lat = desiredLatency_.load(std::memory_order_acquire);
    if (lat != getLatencySamples()) {
        setLatencySamples(lat);
        analysis.setLatency(lat);
    }
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return hba::host::isEffectLayoutSupported(layouts);
}

Transport PluginProcessor::readTransport() const {
    Transport transport;
    hba::host::readHostTransport(getPlayHead(), transport);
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
    learn_.resetWheel();
    engine_.reset();
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    learn_.process(midi);
    const int lat = Engine::latencySamplesFor(values_.snapshot());
    if (lat != audioLatency_) {
        audioLatency_ = lat;
        dryDelay_.setDelay(lat);
        desiredLatency_.store(lat, std::memory_order_release);
    }
    const int channels = hba::host::MonoInputWidener::widenMain(*this, buffer);
    dryDelay_.playBypassed(buffer.getArrayOfWritePointers(), channels, buffer.getNumSamples());
    for (const auto event : midi)
        if (event.numBytes <= 3)
            handleMidi(event.getMessage());
    midi.clear();
    if (channels < 1)
        return;
    TelemetrySnapshot rest{};
    rest.sampleRate = static_cast<float>(sampleRate_);
    rest.bpm = engine_.telemetry().bpm;
    rest.latencySamples = audioLatency_;
    analysis.pushBypassed(buffer.getReadPointer(0), buffer.getReadPointer(channels - 1), buffer.getNumSamples(), rest);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);

    const int numSamples = buffer.getNumSamples();
    const int totalChannels = buffer.getNumChannels();
    if (numSamples <= 0 || totalChannels < 1)
        return;

    Params params = values_.snapshot();
    // The clipper switches its oversampling block by block at the same latency for every step, so it follows a host
    // that marks a block offline without preparing again.
    params[ParamId::oversample] =
        static_cast<float>(renderQuality.played(params.choice(ParamId::oversample), isNonRealtime()));
    const int lat = Engine::latencySamplesFor(params);
    if (lat != audioLatency_) {
        audioLatency_ = lat;
        dryDelay_.setDelay(lat);
        desiredLatency_.store(lat, std::memory_order_release);
    }

    const hba::host::MonoInputWidener input(*this, buffer);
    const int mainCh = input.channels();
    if (input.advance(dryDelay_))
        engine_.clearAudio();
    juce::AudioBuffer<float> mainBus(buffer.getArrayOfWritePointers(), mainCh, numSamples);
    const bool isMono = mainCh == 1;

    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (modulation.pull(audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    engine_.setModWheel(wheel.patch());

    const Transport blockStart = readTransport();
    const double quartersPerSample = blockStart.bpm / 60.0 / sampleRate_;
    const int maxChunk =
        static_cast<int>(std::min(monoScratchR_.size(), std::min(inScratchL_.size(), inScratchR_.size())));
    if (maxChunk <= 0) {
        buffer.clear();
        midi.clear();
        return;
    }

    float grDb = 0.0f, inL = 0.0f, inR = 0.0f, outL = 0.0f, outR = 0.0f;
    hba::host::renderMidiBlock(
        mainBus, midi, monoScratchR_, maxChunk,
        [&](int offset, int count, float* left, float* right) {
            const auto [scL, scR] = input.widen(offset, count, left, right, monoScratchR_);
            std::copy_n(left, count, inScratchL_.data());
            std::copy_n(right, count, inScratchR_.data());
            Transport transport = blockStart;
            transport.ppq += quartersPerSample * offset;
            engine_.process(params, transport, left, right, count, scL, scR);
            dryDelay_.blend(offset, count, left, right);
            const TelemetrySnapshot& sliceMeters = engine_.telemetry();
            grDb = std::max(grDb, sliceMeters.gainReductionDb);
            inL = std::max(inL, sliceMeters.inPeakL);
            inR = std::max(inR, sliceMeters.inPeakR);
            outL = std::max(outL, sliceMeters.outPeakL);
            outR = std::max(outR, sliceMeters.outPeakR);
            if (isMono) {
                for (int i = 0; i < count; ++i)
                    left[i] = right[i] = 0.5f * (left[i] + right[i]);
            }
            analysis.push(inScratchL_.data(), inScratchR_.data(), left, right, count);
        },
        [&](const juce::MidiMessage& message) {
            if (!wheel.consume(message))
                handleMidi(message);
        });
    midi.clear();
    TelemetrySnapshot snapshot = engine_.telemetry();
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
    auto session = readSession(data, size);
    if (!session.isValid())
        return;
    state.replaceState(session);
    learn_.restore(session);
    curves.reloadFromState();
    modulation.reloadFromState();
    const int lat = Engine::latencySamplesFor(values_.snapshot());
    desiredLatency_.store(lat, std::memory_order_release);
    syncReportedLatency();
    history = {};
}

} // namespace cr

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new cr::PluginProcessor(); }
