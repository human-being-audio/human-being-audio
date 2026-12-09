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
      state(*this, nullptr, "TractForm", makeParameterLayout()), curves(state, defaultModCurves()), matrix(state),
      presets(state, curves, matrix), values_(state) {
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
    subTap_.assign(tapSize, 0.0f);
    growlTap_.assign(tapSize, 0.0f);
    analysis.setSampleRate(sampleRate_);
    cpuLoad.prepare(sampleRate_);
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    const auto quality =
        static_cast<std::size_t>(renderQuality.played(values_.snapshot().choice(ParamId::quality), isNonRealtime()));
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

// MPE through MIDI 1.0: bend, pressure and slide (CC74) arrive per channel, one note per channel. The
// engine is mono, so the sounding note's channel supplies them: each channel's latest values are kept,
// the sounding note's channel (and channel 1, MPE's master channel and plain MIDI's usual one) plays,
// and a note that starts sounding brings its channel's values with it. Plain MIDI on one channel is
// unaffected.
void PluginProcessor::applyChannelExpression(int channel) noexcept {
    if (channel < 1 || channel > 16)
        return;
    const auto& e = channelExpression_[static_cast<std::size_t>(channel)];
    engine_.pitchBend(e.bend);
    engine_.setPressure(e.pressure);
    engine_.setSlide(e.slide);
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    struct Sink {
        PluginProcessor& p;
        int channel;
        // Whether per-note expression from this channel reaches the engine.
        bool plays() const noexcept {
            const int active = p.engine_.activeNote();
            const int owner = active >= 0 ? p.noteChannel_[static_cast<std::size_t>(active)] : 0;
            return owner == 0 || channel == owner || channel == 1;
        }
        ChannelExpression& expression() noexcept {
            return p.channelExpression_[static_cast<std::size_t>(std::clamp(channel, 0, 16))];
        }
        void onNoteOn(int note, float velocity) noexcept {
            const int before = p.engine_.activeNote();
            p.noteChannel_[static_cast<std::size_t>(note)] = channel;
            p.engine_.noteOn(note, velocity);
            p.lastNote_.store(note, std::memory_order_relaxed);
            if (p.engine_.activeNote() != before)
                p.applyChannelExpression(channel);
        }
        void onNoteOff(int note) noexcept {
            const int before = p.engine_.activeNote();
            p.engine_.noteOff(note);
            const int now = p.engine_.activeNote();
            if (now >= 0 && now != before)
                p.applyChannelExpression(p.noteChannel_[static_cast<std::size_t>(now)]);
        }
        void onPitchBend(float semitones) noexcept {
            expression().bend = semitones;
            if (plays())
                p.engine_.pitchBend(semitones);
        }
        void onPitchBendRange(float semitones) noexcept { p.engine_.setPitchBendRange(semitones); }
        void onModWheel(float norm01) noexcept { p.engine_.setModWheel(norm01); }
        void onSustain(bool down) noexcept { p.engine_.sustain(down); }
        void onTimbre(float norm01) noexcept {
            expression().slide = norm01;
            if (plays())
                p.engine_.setSlide(norm01);
        }
        void onChannelPressure(float norm01) noexcept {
            expression().pressure = norm01;
            if (plays())
                p.engine_.setPressure(norm01);
        }
        void onPolyAftertouch(int note, float norm01) noexcept {
            const int active = p.engine_.activeNote();
            if (active < 0 || note == active)
                p.engine_.setPressure(norm01);
        }
        void onResetControllers() noexcept {
            p.engine_.sustain(false);
            p.engine_.setModWheel(0.0f);
            expression() = {};
            if (plays())
                p.applyChannelExpression(channel);
        }
        void onAllNotesOff() noexcept { p.engine_.allNotesOff(); }
    };
    midiParser_.process(message, Sink{*this, message.getChannel()});
}

// A learned controller moves its parameter while bypassed too; the rest is JUCE's own bypass.
void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    learn_.process(midi);
    juce::AudioProcessor::processBlockBypassed(buffer, midi);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);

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
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (matrix.pull(audioRoutes_))
        engine_.setRoutes(audioRoutes_);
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
                taps.sub = subTap_.data();
                taps.growl = growlTap_.data();
            }
            engine_.process(params, transport, left, right, count, taps);
            if (tapCap > 0)
                analysis.push(masterTap_.data(), subTap_.data(), growlTap_.data(), left, right, count);
        },
        [&](const juce::MidiMessage& message) { handleMidi(message); });
    midi.clear();

    Analysis::Status status;
    status.gate = engine_.gateOpen();
    status.hz = engine_.currentHz();
    status.note = status.gate ? noteForHz(status.hz) : -1;
    status.gainReductionDb = engine_.gainReductionDb();
    status.growlClipDb = engine_.growlClipMeanDb();
    status.squashMakeupDb = engine_.squashMakeupDb();
    status.bpm = blockStart.bpm;
    status.oversampling = engine_.oversamplingFactor();
    status.ppq = engine_.modPpq();
    status.notePpq = engine_.notePpq();
    status.freeSec = engine_.freeSeconds();
    status.noteSec = engine_.noteSeconds();
    status.modulation = engine_.modulation();
    status.live = true;
    analysis.setStatus(status);
}

void PluginProcessor::setRoutes(const ModRoutes& routes) {
    matrix.setRoutes(routes);
    resampler.invalidate();
}

PluginProcessor::Performance PluginProcessor::lastPerformance() const noexcept {
    return { lastNote_.load(std::memory_order_relaxed), lastBpm_.load(std::memory_order_relaxed) };
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    auto session = state.copyState();
    learn_.save(session);
    if (const auto xml = session.createXml())
        copyXmlToBinary(*xml, destination);
}

namespace {
// Tract Form 2.1.4 sessions carry `reach` (retired in 3.0) and lack `cutoff`, and saved VoiceModel in
// {Sine, Saw, Pulse, PD} order rather than 3.0's {Saw, Glottal, Tri, Pulse, Hyper, Sine, Soft PD, Formant}.
void migrateLegacy214Session(juce::ValueTree& session) {
    const auto findParamNode = [&](const char* id) { return session.getChildWithProperty("id", id); };
    if (!findParamNode("reach").isValid() || findParamNode("cutoff").isValid())
        return;

    static constexpr std::array<int, 4> kModel214To300{
        static_cast<int>(VoiceModel::sine),
        static_cast<int>(VoiceModel::saw),
        static_cast<int>(VoiceModel::pulse),
        static_cast<int>(VoiceModel::pd),
    };
    for (const char* key : {"aModel", "bModel"}) {
        if (auto node = findParamNode(key); node.isValid() && node.hasProperty("value")) {
            const int oldIdx = static_cast<int>(std::lround(static_cast<double>(node.getProperty("value"))));
            if (oldIdx >= 0 && oldIdx < static_cast<int>(kModel214To300.size()))
                node.setProperty("value", static_cast<float>(kModel214To300[static_cast<std::size_t>(oldIdx)]),
                                 nullptr);
        }
    }
    if (auto morph = findParamNode("morph");
        morph.isValid() && morph.hasProperty("value") && !findParamNode("morphX").isValid()) {
        juce::ValueTree morphX("PARAM");
        morphX.setProperty("id", "morphX", nullptr);
        morphX.setProperty("value", morph.getProperty("value"), nullptr);
        session.addChild(morphX, -1, nullptr);
    }
}
} // namespace

void PluginProcessor::setStateInformation(const void* data, int size) {
    if (const auto xml = getXmlFromBinary(data, size))
        if (xml->hasTagName(state.state.getType())) {
            auto session = juce::ValueTree::fromXml(*xml);
            migrateLegacy214Session(session);
            state.replaceState(session);
            learn_.restore(session);
            curves.reloadFromState();
            matrix.reloadFromState();
            resampler.invalidate();
            history = {}; // undo and A/B belong to the session that was replaced
        }
}

}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new tf::PluginProcessor(); }
