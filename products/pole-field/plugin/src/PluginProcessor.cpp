// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include "pf/legacy.h"

#include <hba/core/preset_json.h>
#include <hba/host/render_midi_block.h>
#include <hba/host/sidechain.h>

#include <algorithm>
#include <optional>

namespace pf {

namespace {
const juce::String kQualityId{"quality"};

// Pole Field 1.1 saved its lanes as parameters. 1.2.0, saving such a session again, kept them beside a parameter
// for each of its own (the macros among them), with or without a matrix: that session opens as 1.2.0 played it.
bool savedBy11(const juce::ValueTree& session) {
    return session.getChildWithProperty("id", "lane1On").isValid() &&
           !session.getChildWithProperty("id", "macro1").isValid();
}

// What a 1.1 session plays with, from its parameters and its drawn curves.
Preset convertedSession(const juce::ValueTree& old) {
    LegacyValues values;
    for (const auto& child : old) {
        if (child.hasType("PARAM"))
            values[child.getProperty("id").toString().toStdString()] =
                static_cast<float>(static_cast<double>(child.getProperty("value")));
    }
    auto curves = defaultModCurves();
    for (int n = 0; n < kModCount; ++n) {
        const juce::Identifier key(hba::core::curveKey(n));
        if (old.hasProperty(key))
            if (const auto curve = hba::core::parseCurveJson(old.getProperty(key).toString().toStdString()))
                curves[static_cast<std::size_t>(n)] = *curve;
    }
    return convertLegacySession(values, curves);
}
} // namespace

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state(*this, nullptr, "PoleField", makeParameterLayout()),
      curves(state, defaultModCurves(), juce::Identifier("PoleFieldModCurves"), true), imprint(state),
      modulation(state), presets(state, curves, imprint, modulation), values_(state) {
    state.addParameterListener(kQualityId, this);
}

PluginProcessor::~PluginProcessor() {
    state.removeParameterListener(kQualityId, this);
    cancelPendingUpdate();
}

double PluginProcessor::getTailLengthSeconds() const {
    return engine_.tailSeconds(values_.snapshot(), modulation.routes(), imprint.get());
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sampleRate_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
    blockSize_ = std::max(1, samplesPerBlock);
    const auto scratchSize = static_cast<std::size_t>(std::max(4096, blockSize_));
    monoScratchR_.assign(scratchSize, 0.0f);
    inScratchL_.assign(scratchSize, 0.0f);
    inScratchR_.assign(scratchSize, 0.0f);
    analysis.setSampleRate(sampleRate_);
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    const auto quality = static_cast<std::size_t>(values_.snapshot().choice(ParamId::quality));
    engine_.prepare(sampleRate_, blockSize_, kQualityFactors[quality]);
    engine_.setModCurves(curves.all());
    engine_.setRoutes(modulation.routes());
    engine_.setImprint(imprint.get());
    for (auto& delay : dryDelay_)
        delay.prepare(engine_.latencySamples());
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
    const auto& in = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;
    if (in != juce::AudioChannelSet::stereo() && in != juce::AudioChannelSet::mono())
        return false;
    if (layouts.inputBuses.size() > 1) {
        const auto& sc = layouts.getChannelSet(true, 1);
        if (!sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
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
    // The note is the Key source; the bend, wheel, slide and pressure are sources the matrix routes (every preset
    // carries the routes that make them do what they always did).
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
    for (auto& delay : dryDelay_)
        delay.clear();
}

void PluginProcessor::advanceDryDelay(juce::AudioBuffer<float>& buffer, bool bypassed) {
    const int channels = std::min(getMainBusNumInputChannels(), buffer.getNumChannels());
    for (int ch = 0; ch < std::min(channels, 2); ++ch) {
        auto& delay = dryDelay_[static_cast<std::size_t>(ch)];
        auto* data = buffer.getWritePointer(ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i) {
            const float dry = delay.process(data[i]);
            if (bypassed)
                data[i] = dry;
        }
    }
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    advanceDryDelay(buffer, true);
    for (const auto event : midi)
        if (event.numBytes <= 3)
            handleMidi(event.getMessage());
    midi.clear();
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int totalChannels = buffer.getNumChannels();
    if (numSamples <= 0 || totalChannels < 1)
        return;

    advanceDryDelay(buffer, false);
    // The main bus alone (a stereo sidechain must never be mistaken for the right channel of a mono track).
    const int mainCh = std::min({totalChannels, std::max(1, getChannelCountOfBus(true, 0)), 2});
    juce::AudioBuffer<float> mainBus(buffer.getArrayOfWritePointers(), mainCh, numSamples);
    const bool isMono = mainCh == 1;

    const float* scLeft = nullptr;
    const float* scRight = nullptr;
    const bool hasSidechain = hba::host::getSidechainPointers(*this, buffer, scLeft, scRight, 1);

    const Params params = values_.snapshot();
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (modulation.pull(audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    if (imprint.pull(audioImprint_))
        engine_.setImprint(audioImprint_);

    const Transport blockStart = readTransport();
    const double quartersPerSample = blockStart.bpm / 60.0 / sampleRate_;
    const int maxChunk = static_cast<int>(std::min({monoScratchR_.size(), inScratchL_.size(), inScratchR_.size()}));
    if (maxChunk <= 0) {
        buffer.clear();
        midi.clear();
        return;
    }

    // The engine meters each slice it is given; the block's meters are the loudest of its slices.
    float grDb = 0.0f, inL = 0.0f, inR = 0.0f, outL = 0.0f, outR = 0.0f;
    hba::host::renderMidiBlock(
        mainBus, midi, monoScratchR_, maxChunk,
        [&](int offset, int count, float* left, float* right) {
            if (isMono)
                std::copy_n(left, count, right);
            std::copy_n(left, count, inScratchL_.data());
            std::copy_n(right, count, inScratchR_.data());
            Transport transport = blockStart;
            transport.ppq += quartersPerSample * offset;
            engine_.process(params, transport, left, right, count, hasSidechain ? scLeft + offset : nullptr,
                            hasSidechain ? scRight + offset : nullptr);
            const TelemetrySnapshot& sliceMeters = engine_.telemetry();
            grDb = std::max(grDb, sliceMeters.gainReductionDb);
            inL = std::max(inL, sliceMeters.inPeakL);
            inR = std::max(inR, sliceMeters.inPeakR);
            outL = std::max(outL, sliceMeters.outPeakL);
            outR = std::max(outR, sliceMeters.outPeakR);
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
    snapshot.gainReductionDb = grDb;
    snapshot.inPeakL = inL;
    snapshot.inPeakR = inR;
    snapshot.outPeakL = outL;
    snapshot.outPeakR = outR;
    analysis.setTelemetry(snapshot);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    if (const auto xml = state.copyState().createXml())
        copyXmlToBinary(*xml, destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    const auto xml = getXmlFromBinary(data, size);
    if (xml == nullptr || !xml->hasTagName(state.state.getType()))
        return;
    // A session starts from the defaults: whatever it does not carry (a parameter, the routes, the macros' names,
    // a curve, an imprint) reads as its default, not as this instance last held it (nor as the preset a new instance
    // opens on).
    auto session = juce::ValueTree::fromXml(*xml);
    std::optional<Preset> converted;
    if (savedBy11(session)) {
        converted = convertedSession(session);
        juce::ValueTree now(session.getType());
        for (int i = 0; i < session.getNumProperties(); ++i) {
            const auto name = session.getPropertyName(i);
            if (hba::core::laneOfCurveKey(name.toString().toStdString(), kModCount) < 0)
                now.setProperty(name, session.getProperty(name), nullptr); // its name and imprint
        }
        for (const auto& s : kParams) {
            juce::ValueTree param("PARAM");
            param.setProperty("id", juce::String(std::string(s.key)), nullptr);
            param.setProperty("value", converted->params[s.id], nullptr);
            now.appendChild(param, nullptr);
        }
        session = now;
    }
    for (const auto& s : kParams) {
        const juce::String id(std::string(s.key));
        if (!session.getChildWithProperty("id", id).isValid()) {
            juce::ValueTree param("PARAM");
            param.setProperty("id", id, nullptr);
            param.setProperty("value", s.def, nullptr);
            session.appendChild(param, nullptr);
        }
    }
    state.replaceState(session);
    curves.reloadFromState();
    imprint.reloadFromState();
    modulation.reloadFromState();
    if (converted) {
        curves.setAll(converted->curves);
        modulation.setRoutes(converted->routes);
        modulation.setMacroNames(converted->macroNames);
    }
    history = {}; // undo and A/B belong to the session that was replaced
}

} // namespace pf

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new pf::PluginProcessor(); }
