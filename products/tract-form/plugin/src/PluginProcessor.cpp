#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <cmath>

namespace tf {

namespace {
const juce::String kQualityId { "quality" };

int noteForHz(float hz) {
    return hz > 0.0f ? static_cast<int>(std::lround(69.0 + 12.0 * std::log2(static_cast<double>(hz) / 440.0))) : -1;
}
}

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "TractForm", makeParameterLayout()), curves(state, defaultLaneCurves()),
      presets(state, curves), values_(state) {
    state.addParameterListener(kQualityId, this);
}

PluginProcessor::~PluginProcessor() {
    state.removeParameterListener(kQualityId, this);
    cancelPendingUpdate();
}

double PluginProcessor::getTailLengthSeconds() const {
    // The Tract Form gate reaches exactly zero at the selected release time.
    return currentParams()[ParamId::ampRelease] * 0.001 + pipelineTailSeconds_.load(std::memory_order_relaxed);
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    blockSize_ = std::max(1, samplesPerBlock);
    const auto tapSize = static_cast<std::size_t>(std::max(4096, blockSize_));
    masterTap_.assign(tapSize, 0.0f);
    growlTap_.assign(tapSize, 0.0f);
    analysis.setSampleRate(sampleRate_);
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    const auto quality = static_cast<std::size_t>(
        std::clamp(values_.snapshot().choice(ParamId::quality), 0, static_cast<int>(kQualityFactors.size()) - 1));
    engine_.prepare(sampleRate_, blockSize_, kQualityFactors[quality]);
    engine_.setPitchBendRange(midiParser_.pitchBendRangeSt());
    pipelineTailSeconds_.store((engine_.latencySamples() + 3.0) / sampleRate_, std::memory_order_relaxed);
    setLatencySamples(engine_.latencySamples());
}

// Quality changes the oversampling factor, which reallocates. It is not
// automatable, so this arrives from the interface or a restored session, and a
// session may be restored on any thread. The update is cancelled with the
// processor, so one still queued when the host unloads it never runs.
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
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

Transport PluginProcessor::readTransport() const {
    Transport transport;
    if (const auto* playHead = getPlayHead()) {
        if (const auto position = playHead->getPosition()) {
            transport.bpm = position->getBpm().orFallback(transport.bpm);
            transport.ppq = position->getPpqPosition().orFallback(0.0);
            transport.playing = position->getIsPlaying();
        }
    }
    return transport;
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    struct Sink {
        Engine& engine;
        std::atomic<int>& lastNote;
        void onNoteOn(int note, float velocity) noexcept {
            engine.noteOn(note, velocity);
            lastNote.store(note, std::memory_order_relaxed);
        }
        void onNoteOff(int note) noexcept { engine.noteOff(note); }
        void onPitchBend(float semitones) noexcept { engine.pitchBend(semitones); }
        void onPitchBendRange(float semitones) noexcept { engine.setPitchBendRange(semitones); }
        void onModWheel(float norm01) noexcept { engine.setModWheel(norm01); }
        void onSustain(bool down) noexcept { engine.sustain(down); }
        void onTimbre(float norm01) noexcept { engine.setTimbre(norm01); }
        void onChannelPressure(float norm01) noexcept { engine.setAftertouch(norm01); }
        void onPolyAftertouch(int note, float norm01) noexcept {
            const int active = engine.activeNote();
            if (active < 0 || note == active)
                engine.setAftertouch(norm01);
        }
        void onResetControllers() noexcept {
            engine.sustain(false);
            engine.setModWheel(0.0f);
            engine.setTimbre(0.5f);
            engine.setAftertouch(0.0f);
            engine.pitchBend(0.0f);
        }
        void onAllNotesOff() noexcept { engine.allNotesOff(); }
    };
    midiParser_.process(message, Sink{engine_, lastNote_});
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || numSamples <= 0) {
        buffer.clear();
        return;
    }

    const Params params = values_.snapshot();
    const int bendChoice =
        std::clamp(params.choice(ParamId::bendRange), 0, static_cast<int>(kBendSemitones.size()) - 1);
    if (bendChoice != lastBendChoice_) {
        lastBendChoice_ = bendChoice;
        const float st = static_cast<float>(kBendSemitones[static_cast<std::size_t>(bendChoice)]);
        midiParser_.setPitchBendRange(st);
        engine_.setPitchBendRange(st);
    }
    if (curves.pull(audioCurves_)) engine_.setLaneCurves(audioCurves_);
    const bool wantAudition = auditionWanted_.load(std::memory_order_relaxed);
    if (wantAudition != auditionPlaying_) {
        auditionPlaying_ = wantAudition;
        if (auditionPlaying_) {
            engine_.noteOn(29, 0.95f); // F1
            lastNote_.store(29, std::memory_order_relaxed);
        } else {
            engine_.noteOff(29);
        }
    }
    const Transport blockStart = readTransport();
    lastBpm_.store(blockStart.bpm, std::memory_order_relaxed);
    const double safeSr = sampleRate_ > 0.0 ? sampleRate_ : 48000.0;
    const double quartersPerSample = blockStart.bpm / 60.0 / safeSr;
    const int tapCap = static_cast<int>(masterTap_.size());

    // Render up to each MIDI event, then apply it, so notes land on their sample. Spans are at most
    // the preallocated taps long, so oversized host blocks never drop audio or MIDI; messages longer
    // than three bytes (SysEx, which would allocate when copied) are skipped unread.
    hba::host::renderMidiBlock(
        buffer, midi, {}, tapCap > 0 ? tapCap : numSamples,
        [&](int offset, int count, float* left, float* right) {
            Transport transport = blockStart;
            transport.ppq += quartersPerSample * offset;
            Taps taps{};
            if (tapCap > 0) {
                taps.master = masterTap_.data();
                taps.growl = growlTap_.data();
            }
            engine_.process(params, transport, left, right, count, taps);
            if (tapCap > 0)
                analysis.push(masterTap_.data(), growlTap_.data(), left, right, count);
        },
        [&](const juce::MidiMessage& message) { handleMidi(message); });
    midi.clear();

    Analysis::Status status;
    status.gate = engine_.gateOpen();
    status.hz = engine_.currentHz();
    status.note = status.gate ? noteForHz(status.hz) : -1;
    status.gainReductionDb = engine_.gainReductionDb();
    status.ppq = engine_.lanePpq();
    status.notePpq = engine_.notePpq();
    status.freeSec = engine_.freeSeconds();
    status.noteSec = engine_.noteSeconds();
    status.lanePhase = engine_.lanePhases();
    status.laneValue = engine_.laneValues();
    status.effective = engine_.effectiveState();
    analysis.setStatus(status);
}

PluginProcessor::Performance PluginProcessor::lastPerformance() const noexcept {
    return { lastNote_.load(std::memory_order_relaxed), lastBpm_.load(std::memory_order_relaxed) };
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    if (const auto xml = state.copyState().createXml()) copyXmlToBinary(*xml, destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    if (const auto xml = getXmlFromBinary(data, size))
        if (xml->hasTagName(state.state.getType())) {
            // Sessions saved before 2.0 hold one "oscShape"; both voices' Shape take it.
            if (auto* old = xml->getChildByAttribute("id", "oscShape")) {
                for (const char* id : {"aShape", "bShape"})
                    if (xml->getChildByAttribute("id", id) == nullptr) {
                        auto* shape = xml->createNewChildElement(old->getTagName());
                        shape->setAttribute("id", id);
                        shape->setAttribute("value", old->getStringAttribute("value"));
                    }
                xml->removeChildElement(old, true);
            }
            state.replaceState(juce::ValueTree::fromXml(*xml));
            curves.reloadFromState();
            resampler.invalidate();
            history = {}; // undo and A/B belong to the session that was replaced
        }
}

}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new tf::PluginProcessor(); }
