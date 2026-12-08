// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/render_midi_block.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vl {

namespace {
const juce::String kQualityId{"quality"};
const juce::Identifier kMatrixProp{"ValenceMatrix"};
// The routes' response maps, as JSON beside the routes (vl::serialiseMatrixMaps); absent while every
// map is straight, so sessions without maps are saved exactly as before.
const juce::Identifier kMatrixMapsProp{"ValenceMatrixMaps"};
const juce::Identifier kUserWavProp{"ValenceUserWav"};
const juce::Identifier kUserWavNameProp{"ValenceUserWavName"};
constexpr std::size_t kMaxStoredWavSamples = 16384; // 32 frames x 512 samples (int16: ~44 KB of base64 in the state)
constexpr std::size_t kMinStoredWavSamples = 16;
constexpr double kMinImportSampleRate = 8000.0;
constexpr double kMaxImportSampleRate = 384000.0;
constexpr unsigned int kMaxImportChannels = 8;
constexpr double kMaxImportSeconds = 8.0;

// Every reader field comes from the file header, so validate before sizing anything from it. Returns the
// number of frames to import (at most 8 s at 384 kHz, ~3.1M, well inside int), or 0 to reject the file.
int importFrameCount(const juce::AudioFormatReader& reader) noexcept {
    const double rate = reader.sampleRate;
    if (!std::isfinite(rate) || rate < kMinImportSampleRate || rate > kMaxImportSampleRate)
        return 0;
    if (reader.numChannels < 1u || reader.numChannels > kMaxImportChannels)
        return 0;
    const auto maxFrames = static_cast<juce::int64>(rate * kMaxImportSeconds);
    const juce::int64 frames = std::min(reader.lengthInSamples, maxFrames);
    if (frames < static_cast<juce::int64>(kMinStoredWavSamples))
        return 0;
    return static_cast<int>(frames);
}

// juce::MemoryBlock::fromBase64Encoding allocates whatever byte count precedes the '.', so a forged session
// could demand gigabytes (or SIZE_MAX from "-1."). Only decode prefixes a real saved user WAV can produce.
bool decodeStoredWav(const juce::String& encoded, juce::MemoryBlock& out) {
    constexpr int kMinBytes = static_cast<int>(kMinStoredWavSamples * sizeof(std::int16_t));
    constexpr int kMaxBytes = static_cast<int>(kMaxStoredWavSamples * sizeof(std::int16_t));
    const int dot = encoded.indexOfChar('.');
    if (dot < 1 || dot > 5)
        return false;
    const auto prefix = encoded.substring(0, dot);
    if (!prefix.containsOnly("0123456789"))
        return false;
    const int declaredBytes = prefix.getIntValue();
    if (declaredBytes < kMinBytes || declaredBytes > kMaxBytes)
        return false;
    return out.fromBase64Encoding(encoded);
}
} // namespace

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "Valence", makeParameterLayout()), values_(state),
      curves(state, defaultLfoCurves(), "ValenceCurves", false),
      presets(state, curves, [this] { return modMatrix(); }, [this](const ModMatrix& m) { setModMatrix(m); }) {
    state.addParameterListener(kQualityId, this);
}

PluginProcessor::~PluginProcessor() {
    state.removeParameterListener(kQualityId, this);
    cancelPendingUpdate();
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sampleRate_ = sampleRate > 8000.0 ? sampleRate : 48000.0;
    blockSize_ = std::max(1, samplesPerBlock);
    standalonePpq_ = 0.0;
    cpuLoad.prepare(sampleRate_);
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    const auto qualityIdx =
        static_cast<std::size_t>(renderQuality.played(values_.snapshot().choice(ParamId::quality), isNonRealtime()));
    engine_.prepare(sampleRate_, blockSize_, kQualityFactors[qualityIdx]);
    engine_.setPitchBendRange(midiParser_.pitchBendRangeSt());
    engine_.setMemberBendRange(midiParser_.memberBendRangeSt());
    setLatencySamples(engine_.latencySamples());
}

void PluginProcessor::parameterChanged(const juce::String& id, float) {
    if (id == kQualityId) {
        pendingPrepare_.store(true, std::memory_order_release);
        if (auto* mm = juce::MessageManager::getInstanceWithoutCreating()) {
            if (mm->isThisTheMessageThread())
                handleAsyncUpdate();
            else
                triggerAsyncUpdate();
        } else {
            handleAsyncUpdate();
        }
    }
}

void PluginProcessor::handleAsyncUpdate() {
    if (pendingPrepare_.exchange(false, std::memory_order_acq_rel)) {
        suspendProcessing(true);
        prepareEngine();
        suspendProcessing(false);
    }
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    if (!layouts.getMainInputChannelSet().isDisabled())
        return false;
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

Transport PluginProcessor::readTransport(int numSamples) {
    Transport transport;
    if (const auto* playHead = getPlayHead()) {
        if (const auto position = playHead->getPosition()) {
            transport.bpm = position->getBpm().orFallback(transport.bpm);
            transport.ppq = position->getPpqPosition().orFallback(0.0);
            transport.playing = position->getIsPlaying();
            return transport;
        }
    }
    if (wrapperType == wrapperType_Standalone) {
        transport.bpm = 128.0;
        transport.ppq = standalonePpq_;
        transport.playing = true;
        standalonePpq_ += (transport.bpm / 60.0 / sampleRate_) * static_cast<double>(numSamples);
    }
    return transport;
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    // A note on an MPE member channel, and that channel's bend, pressure, slide, pedal and All Notes Off, are its
    // voice's own. The rest, and every channel while MPE is off, reach every voice, as they always have.
    struct Sink {
        Engine& engine;
        int member; // the MPE member channel this message came on, or 0
        void onNoteOn(int note, float velocity) noexcept { engine.noteOn(note, velocity, member); }
        void onNoteOff(int note) noexcept { engine.noteOff(note, member); }
        void onPitchBend(float semitones) noexcept {
            if (member > 0)
                engine.setChannelBend(member, semitones);
            else
                engine.pitchBend(semitones);
        }
        void onPitchBendRange(float semitones) noexcept {
            if (member > 0)
                engine.setMemberBendRange(semitones);
            else
                engine.setPitchBendRange(semitones);
        }
        void onModWheel(float norm01) noexcept { engine.setModWheel(norm01); }
        void onSustain(bool down) noexcept {
            if (member > 0)
                engine.setChannelSustain(member, down);
            else
                engine.sustain(down);
        }
        void onTimbre(float norm01) noexcept {
            if (member > 0)
                engine.setChannelSlide(member, norm01);
            else
                engine.setTimbre(norm01);
        }
        void onChannelPressure(float norm01) noexcept {
            if (member > 0)
                engine.setChannelPressure(member, norm01);
            else
                engine.setAftertouch(norm01);
        }
        void onPolyAftertouch(int note, float norm01) noexcept {
            if (member > 0)
                engine.setNotePressure(member, note, norm01);
            else
                engine.setAftertouch(norm01);
        }
        void onResetControllers() noexcept {
            if (member > 0) {
                engine.setChannelBend(member, 0.0f);
                engine.setChannelPressure(member, 0.0f);
                engine.setChannelSlide(member, 0.5f);
                engine.setChannelSustain(member, false);
                return;
            }
            engine.sustain(false);
            engine.setModWheel(0.0f);
            engine.setTimbre(0.5f);
            engine.setAftertouch(0.0f);
            engine.pitchBend(0.0f);
        }
        void onAllNotesOff() noexcept {
            if (member > 0)
                engine.releaseChannel(member);
            else
                engine.allNotesOff();
        }
    };
    const int channel = message.getChannel();
    midiParser_.process(message, Sink{engine_, midiParser_.isMemberChannel(channel) ? channel : 0});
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
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0 || numChannels < 1) {
        buffer.clear();
        midi.clear();
        return;
    }

    const Params params = values_.snapshot();
    engine_.setPlayMode(static_cast<PlayMode>(params.choice(ParamId::playMode)));
    if (curves.pull(audioCurves_))
        engine_.setCustomLfoCurves(audioCurves_);
    if (matrixMailbox_.pull(audioMatrix_))
        engine_.setModMatrix(audioMatrix_);
    const int bendChoice =
        std::clamp(params.choice(ParamId::bendRange), 0, static_cast<int>(kBendSemitones.size()) - 1);
    if (bendChoice != lastBendChoice_) {
        lastBendChoice_ = bendChoice;
        const float st = static_cast<float>(kBendSemitones[static_cast<std::size_t>(bendChoice)]);
        midiParser_.setPitchBendRange(st);
        engine_.setPitchBendRange(st);
    }
    // Turning MPE on or off changes which channel a note-off has to come on, so the held notes are let go first.
    if (const bool mpeOn = mpe.on(); mpeOn != lastMpe_) {
        lastMpe_ = mpeOn;
        midiParser_.setMpe(mpeOn);
        engine_.allNotesOff();
        engine_.resetChannels();
    }

    const Transport transportStart = readTransport(numSamples);
    const double beatsPerSample = (transportStart.bpm / 60.0) / sampleRate_;

    hba::host::renderMidiBlock(
        buffer, midi, monoScratchR_, numSamples,
        [&](int offset, int count, float* left, float* right) {
            Transport seg = transportStart;
            if (seg.playing)
                seg.ppq += static_cast<double>(offset) * beatsPerSample;
            engine_.process(params, seg, left, right, count);
        },
        [&](const juce::MidiMessage& message) { handleMidi(message); });

    midi.clear();
    telemetry.publish(engine_.telemetry());
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    auto session = state.copyState();
    learn_.save(session);
    if (const auto xml = session.createXml())
        copyXmlToBinary(*xml, destination);
}

void PluginProcessor::setModMatrix(const ModMatrix& matrix) {
    matrixState_ = matrix;
    matrixMailbox_.set(matrixState_);
    syncMatrixToState();
}

void PluginProcessor::setModSlot(int index, const ModSlot& slot) {
    if (index < 0 || index >= kModSlotCount)
        return;
    matrixState_[static_cast<std::size_t>(index)] = slot;
    matrixMailbox_.set(matrixState_);
    syncMatrixToState();
}

void PluginProcessor::syncMatrixToState() {
    juce::String encoded;
    for (int i = 0; i < kModSlotCount; ++i) {
        if (i > 0)
            encoded << ";";
        const auto& s = matrixState_[static_cast<std::size_t>(i)];
        encoded << static_cast<int>(s.source) << "," << static_cast<int>(s.dest) << "," << juce::String(s.amount, 4);
    }
    state.state.setProperty(kMatrixProp, encoded, nullptr);
    const auto maps = serialiseMatrixMaps(matrixState_);
    if (maps.empty())
        state.state.removeProperty(kMatrixMapsProp, nullptr);
    else
        state.state.setProperty(kMatrixMapsProp, juce::String(maps), nullptr);
}

void PluginProcessor::reloadMatrixFromState() {
    ModMatrix loaded = defaultModMatrix();
    if (state.state.hasProperty(kMatrixProp)) {
        const auto rows = juce::StringArray::fromTokens(state.state.getProperty(kMatrixProp).toString(), ";", "");
        for (int i = 0; i < std::min(rows.size(), kModSlotCount); ++i) {
            const auto cols = juce::StringArray::fromTokens(rows[i], ",", "");
            if (cols.size() >= 3) {
                const int src = std::clamp(cols[0].getIntValue(), 0, static_cast<int>(ModSource::count) - 1);
                const int dst = std::clamp(cols[1].getIntValue(), 0, static_cast<int>(ModDest::count) - 1);
                const float amt = std::clamp(cols[2].getFloatValue(), -1.0f, 1.0f);
                loaded[static_cast<std::size_t>(i)] = {static_cast<ModSource>(src), static_cast<ModDest>(dst), amt};
            }
        }
    }
    // A session saved before maps has none: every route straight.
    parseMatrixMaps(state.state.getProperty(kMatrixMapsProp).toString().toStdString(), loaded);
    matrixState_ = loaded;
    matrixMailbox_.set(matrixState_);
}

bool PluginProcessor::importUserWavFile(const juce::File& file) {
    if (!file.existsAsFile())
        return false;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr)
        return false;

    // One validated int sizes the buffer, the read and the downmix, so none of them can disagree
    const int numFrames = importFrameCount(*reader);
    if (numFrames == 0)
        return false;
    const int numCh = static_cast<int>(reader->numChannels);
    juce::AudioBuffer<float> buf(numCh, numFrames);
    if (!reader->read(&buf, 0, numFrames, 0, true, numCh > 1))
        return false;

    std::vector<float> mono(static_cast<std::size_t>(numFrames), 0.0f);
    const float invCh = 1.0f / static_cast<float>(numCh);
    for (int ch = 0; ch < numCh; ++ch) {
        const float* src = buf.getReadPointer(ch);
        for (int i = 0; i < numFrames; ++i) {
            // Float files can carry NaN/Inf payloads; keep them out of the wavetable and the audio path
            const float s = std::isfinite(src[i]) ? src[i] : 0.0f;
            mono[static_cast<std::size_t>(i)] += s * invCh;
        }
    }

    // Down-sample evenly to at most 16,384 samples so DAW state stays compact
    userWavPcm_.clear();
    if (mono.size() <= kMaxStoredWavSamples) {
        userWavPcm_ = std::move(mono);
    } else {
        userWavPcm_.resize(kMaxStoredWavSamples);
        const double step = static_cast<double>(mono.size() - 1u) / static_cast<double>(kMaxStoredWavSamples - 1u);
        for (std::size_t i = 0; i < kMaxStoredWavSamples; ++i) {
            const double pos = static_cast<double>(i) * step;
            const auto i0 = static_cast<std::size_t>(pos);
            const std::size_t i1 = std::min(i0 + 1u, mono.size() - 1u);
            const float fr = static_cast<float>(pos - static_cast<double>(i0));
            userWavPcm_[i] = mono[i0] + fr * (mono[i1] - mono[i0]);
        }
    }

    userWavName_ = file.getFileNameWithoutExtension().toStdString();
    engine_.loadUserWavetable(userWavPcm_.data(), userWavPcm_.size());
    syncUserWavToState();

    // Auto-select Bank #16 ("User WAV") and Wavetable mode (if currently on non-WT mode) so user hears it immediately
    if (auto* waveParam = state.getParameter("osc1Wave")) {
        waveParam->beginChangeGesture();
        waveParam->setValueNotifyingHost(waveParam->convertTo0to1(16.0f));
        waveParam->endChangeGesture();
    }
    if (auto* modeParam = state.getParameter("osc1Mode")) {
        const int curMode = static_cast<int>(std::lround(modeParam->convertFrom0to1(modeParam->getValue())));
        if (curMode == static_cast<int>(OscMode::hyperSaw) || curMode == static_cast<int>(OscMode::classicVa) ||
            curMode == static_cast<int>(OscMode::hyperPulse)) {
            modeParam->beginChangeGesture();
            modeParam->setValueNotifyingHost(modeParam->convertTo0to1(static_cast<float>(OscMode::wavetable)));
            modeParam->endChangeGesture();
        }
    }
    return true;
}

void PluginProcessor::syncUserWavToState() {
    if (userWavPcm_.empty()) {
        state.state.removeProperty(kUserWavProp, nullptr);
        state.state.removeProperty(kUserWavNameProp, nullptr);
        return;
    }
    std::vector<std::int16_t> q16(userWavPcm_.size());
    for (std::size_t i = 0; i < userWavPcm_.size(); ++i) {
        const float c = std::clamp(userWavPcm_[i], -1.0f, 1.0f);
        q16[i] = static_cast<std::int16_t>(std::lround(c * 32767.0f));
    }
    juce::MemoryBlock mb(q16.data(), q16.size() * sizeof(std::int16_t));
    state.state.setProperty(kUserWavProp, mb.toBase64Encoding(), nullptr);
    state.state.setProperty(kUserWavNameProp, juce::String(userWavName_), nullptr);
}

void PluginProcessor::reloadUserWavFromState() {
    userWavPcm_.clear();
    userWavName_.clear();
    if (!state.state.hasProperty(kUserWavProp)) {
        engine_.clearUserWavetable();
        return;
    }
    juce::MemoryBlock mb;
    if (!decodeStoredWav(state.state.getProperty(kUserWavProp).toString(), mb)) {
        engine_.clearUserWavetable();
        return;
    }
    const std::size_t n = std::min(mb.getSize() / sizeof(std::int16_t), kMaxStoredWavSamples);
    userWavPcm_.resize(n);
    const auto* src = static_cast<const std::int16_t*>(mb.getData());
    for (std::size_t i = 0; i < n; ++i)
        userWavPcm_[i] = static_cast<float>(src[i]) / 32767.0f;
    userWavName_ = state.state.hasProperty(kUserWavNameProp)
                       ? state.state.getProperty(kUserWavNameProp).toString().toStdString()
                       : "User WAV";
    engine_.loadUserWavetable(userWavPcm_.data(), userWavPcm_.size());
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    const auto xml = getXmlFromBinary(data, size);
    if (xml == nullptr || !xml->hasTagName(state.state.getType()))
        return;
    auto session = juce::ValueTree::fromXml(*xml);
    state.replaceState(session);
    learn_.restore(session);
    curves.reloadFromState();
    reloadMatrixFromState();
    reloadUserWavFromState();
    presets.reloadFromState();
    history = {};
}

MacroNames PluginProcessor::macroNames() const { return readMacroNames(state.state); }

void PluginProcessor::setMacroNames(const MacroNames& names) { writeMacroNames(state.state, names); }

} // namespace vl

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new vl::PluginProcessor(); }
