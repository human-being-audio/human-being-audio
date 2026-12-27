// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/host_transport.h>
#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <limits>

namespace sk {

namespace {
const juce::String kQualityId{"quality"};

void cleanInput(float* data, int count) noexcept {
    for (int i = 0; i < count; ++i)
        if (!std::isfinite(data[i]))
            data[i] = 0.0f;
}
} // namespace

void PluginProcessor::TransformWorker::prepare(int maxFftSize) {
    transformer_.prepare(maxFftSize);
    const auto n = static_cast<std::size_t>(maxFftSize);
    job_.inL.assign(n, 0.0f);
    job_.inR.assign(n, 0.0f);
    job_.outL.assign(n, 0.0f);
    job_.outR.assign(n, 0.0f);
}

void PluginProcessor::TransformWorker::run() {
    while (!threadShouldExit()) {
        if (owner_.engine_.fetchTransformJob(job_)) {
            executeTransformJob(transformer_, job_);
            if (!threadShouldExit())
                owner_.engine_.publishTransformResult(job_);
        } else {
            wait(4);
        }
    }
}

PluginProcessor::PluginProcessor()
    : StudioProcessor(BusesProperties()
                          .withInput("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state(*this, nullptr, "Skewline", hba::host::makeParameterLayout(kParams)),
      curves(state, defaultModCurves(), juce::Identifier("SkewlineModCurves"), true), modulation(state),
      presets(state, curves, modulation), values_(state, kParams) {
    state.addParameterListener(kQualityId, this);
}

PluginProcessor::~PluginProcessor() {
    stopUpdates();
    state.removeParameterListener(kQualityId, this);
    worker_.stopThread(-1);
}

double PluginProcessor::getTailLengthSeconds() const {
    return currentParams().on(ParamId::freeze) ? std::numeric_limits<double>::infinity()
                                               : finiteTail_.load(std::memory_order_relaxed);
}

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
    learn_.resetWheel();
    worker_.stopThread(-1);
    const auto qIdx =
        static_cast<std::size_t>(renderQuality.played(values_.snapshot().choice(ParamId::quality), isNonRealtime()));
    const int maxFft = kMaxFftByQuality[std::min(qIdx, kMaxFftByQuality.size() - 1)];
    engine_.prepare(sampleRate_, blockSize_, maxFft);
    finiteTail_.store(engine_.tailSeconds(), std::memory_order_relaxed);
    engine_.setWorkerMode(!isNonRealtime());
    engine_.setModCurves(curves.all());
    engine_.setRoutes(midiLearn().depths.prepared(modulation, audioRoutes_));
    dryDelay_.prepare(engine_.latencySamples(), sampleRate_);
    setLatencySamples(engine_.latencySamples());
    analysis.setLatency(engine_.latencySamples());
    worker_.prepare(maxFft);
    worker_.startThread(juce::Thread::Priority::normal);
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

Transport PluginProcessor::readTransport(int numSamples) const {
    Transport transport;
    hba::host::readClockTransport(getPlayHead(), transport, sampleRate_, numSamples);
    return transport;
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    struct Sink {
        Engine& engine;
        int channel;
        void onNoteOn(int note, float) noexcept { engine.noteOn(note, channel); }
        void onNoteOff(int note) noexcept { engine.noteOff(note, channel); }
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
    midiParser_.process(message, Sink{engine_, message.getChannel()});
}

void PluginProcessor::reset() {
    learn_.resetWheel();
    engine_.reset();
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
    const int channels = hba::host::MonoInputWidener::widenMain(*this, buffer);
    for (int ch = 0; ch < channels; ++ch)
        cleanInput(buffer.getWritePointer(ch), buffer.getNumSamples());
    dryDelay_.playBypassed(buffer.getArrayOfWritePointers(), channels, buffer.getNumSamples());
    TelemetrySnapshot rest{};
    rest.sampleRate = static_cast<float>(sampleRate_);
    rest.maxFftSize = engine_.maxFftSize();
    analysis.pushBypassed(buffer.getReadPointer(0), buffer.getReadPointer(channels - 1), buffer.getNumSamples(), rest);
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
    const hba::host::MonoInputWidener input(*this, buffer);
    const int mainCh = input.channels();
    juce::AudioBuffer<float> mainBus(buffer.getArrayOfWritePointers(), mainCh, numSamples);
    const bool isMono = mainCh == 1;
    for (int ch = 0; ch < mainCh; ++ch)
        cleanInput(buffer.getWritePointer(ch), numSamples);
    engine_.setWorkerMode(!isNonRealtime());
    const bool recalled = recallPending_.exchange(false, std::memory_order_acquire);
    if (input.advance(dryDelay_) || recalled)
        engine_.clearAudio();

    Params params = values_.snapshot();
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (midiLearn().depths.pull(modulation, audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    engine_.setModWheel(wheel.patch());

    const Transport blockStart = readTransport(numSamples);
    const double quartersPerSample = blockStart.bpm / 60.0 / sampleRate_;
    const int maxChunk = static_cast<int>(std::min({monoScratchR_.size(), inScratchL_.size(), inScratchR_.size()}));
    if (maxChunk <= 0) {
        buffer.clear();
        midi.clear();
        return;
    }

    float grDb = 0.0f, inL = 0.0f, inR = 0.0f, outL = 0.0f, outR = 0.0f;
    hba::host::renderMidiBlock(
        mainBus, midi, monoScratchR_, maxChunk,
        [&](int offset, int count, float* left, float* right) {
            const auto [scLeft, scRight] = input.widen(offset, count, left, right, monoScratchR_);
            cleanInput(left, count);
            cleanInput(right, count);
            std::copy_n(left, count, inScratchL_.data());
            std::copy_n(right, count, inScratchR_.data());
            Transport transport = blockStart;
            transport.ppq += quartersPerSample * offset;
            engine_.process(params, transport, left, right, count, scLeft, scRight);
            dryDelay_.blend(offset, count, left, right);
            const TelemetrySnapshot& sliceMeters = engine_.telemetry();
            grDb = std::max(grDb, sliceMeters.gainReductionDb);
            inL = std::max(inL, sliceMeters.inPeakL);
            inR = std::max(inR, sliceMeters.inPeakR);
            for (int i = 0; i < count; ++i) {
                outL = std::max(outL, std::abs(left[i]));
                outR = std::max(outR, std::abs(right[i]));
            }
            if (isMono)
                for (int i = 0; i < count; ++i)
                    left[i] = right[i] = 0.5f * (left[i] + right[i]);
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

bool PluginProcessor::restoreSession(const void* data, int size) {
    auto session = readSession(data, size);
    if (!session.isValid())
        return false;
    state.replaceState(session);
    learn_.restore(session);
    curves.reloadFromState();
    modulation.reloadFromState();
    recallPending_.store(true, std::memory_order_release);
    return true;
}

} // namespace sk

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new sk::PluginProcessor(); }
