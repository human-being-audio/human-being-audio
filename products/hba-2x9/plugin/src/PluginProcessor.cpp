// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/audio_file_loader.h>
#include <hba/host/host_transport.h>
#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>

namespace vl {

namespace {
const juce::String kQualityId{"quality"};
const juce::Identifier kMatrixProp{"HBA2X9Matrix"};
// The routes' response maps, as JSON beside the routes (vl::serialiseMatrixMaps); absent while every
// map is straight, so sessions without maps are saved exactly as before.
const juce::Identifier kMatrixMapsProp{"HBA2X9MatrixMaps"};
const juce::Identifier kUserWavProp{"HBA2X9UserWav"};
const juce::Identifier kUserWavNameProp{"HBA2X9UserWavName"};
// True where the stored samples are a wavetable's cycles; absent for a recording, and from every session saved before
// wavetable files were read as such.
const juce::Identifier kUserWavCyclesProp{"HBA2X9UserWavCycles"};
constexpr std::size_t kMaxStoredWavSamples = kMaxUserWavSamples; // int16: ~44 KB of base64 in the state
constexpr std::size_t kMinStoredWavSamples = 16;
constexpr double kMaxImportSampleRate = 384000.0;
constexpr double kMaxImportSeconds = 8.0; // of a recording; a wavetable's length is not a time
constexpr auto kMaxImportFrames = static_cast<std::int64_t>(kMaxImportSeconds * kMaxImportSampleRate);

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

// The start of a WAV file's `clm ` chunk, which marks a wavetable and names its cycle; empty where it has none.
std::string readClmChunk(const juce::File& file) {
    constexpr int kMaxChunks = 256;
    constexpr int kMaxText = 32;
    juce::FileInputStream in(file);
    char id[4]{};
    const auto nextIs = [&](std::string_view wanted) {
        return in.read(id, 4) == 4 && std::string_view(id, 4) == wanted;
    };
    if (!in.openedOk() || !nextIs("RIFF") || !in.setPosition(8) || !nextIs("WAVE"))
        return {};
    for (int chunk = 0; chunk < kMaxChunks && !in.isExhausted(); ++chunk) {
        const bool found = nextIs("clm ");
        const auto size = static_cast<juce::int64>(static_cast<std::uint32_t>(in.readInt()));
        if (found) {
            char text[kMaxText]{};
            const int read = in.read(text, static_cast<int>(std::min<juce::int64>(size, kMaxText)));
            return {text, static_cast<std::size_t>(std::max(0, read))};
        }
        if (!in.setPosition(in.getPosition() + size + size % 2)) // chunks are padded to an even length
            break;
    }
    return {};
}
} // namespace

PluginProcessor::PluginProcessor()
    : StudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "HBA2X9", hba::host::makeParameterLayout(kParams)), values_(state, kParams),
      curves(state, defaultLfoCurves(), "HBA2X9Curves", false),
      presets(state, curves, [this] { return modMatrix(); }, [this](const ModMatrix& m) { setModMatrix(m); }) {
    state.addParameterListener(kQualityId, this);
}

PluginProcessor::~PluginProcessor() {
    state.removeParameterListener(kQualityId, this);
    stopUpdates();
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    learn_.resetWheel();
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

void PluginProcessor::reset() {
    learn_.resetWheel();
    midiParser_.reset();
    lastBendChoice_ = -1;
    engine_.reset();
    engine_.setMemberBendRange(midiParser_.memberBendRangeSt());
    engine_.pitchBend(0.0f);
    engine_.setModWheel(0.0f);
    engine_.setTimbre(0.5f);
    engine_.setAftertouch(0.0f);
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    if (!layouts.getMainInputChannelSet().isDisabled())
        return false;
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

Transport PluginProcessor::readTransport(int numSamples) {
    Transport transport;
    if (hba::host::readHostTransport(getPlayHead(), transport))
        return transport;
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
        void onNoteOff(int note, float velocity) noexcept { engine.noteOff(note, member, velocity); }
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

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi, mpe.on());

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0 || numChannels < 1) {
        buffer.clear();
        midi.clear();
        return;
    }

    Params params = values_.snapshot();
    engine_.setPlayMode(static_cast<PlayMode>(params.choice(ParamId::playMode)));
    if (curves.pull(audioCurves_))
        engine_.setCustomLfoCurves(audioCurves_);
    if (midiLearn().depths.pull(matrixMailbox_, audioMatrix_))
        engine_.setModMatrix(audioMatrix_);
    auto wheel = learn_.wheel(params[ParamId::macro1], audioMatrix_, ModSource::modWheel);
    engine_.setModWheel(wheel.patch());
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
    engine_.setTuning(tuning.syncForBlock(static_cast<double>(params[ParamId::refPitch]), lastMpe_, midi));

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
        [&](const juce::MidiMessage& message) {
            if (!wheel.consume(message))
                handleMidi(message);
        });

    midi.clear();
    auto report = engine_.telemetry();
    if (bypassed()) { // the voices as they play on, the meter as it is heard
        report.peakDbLeft = report.peakDbRight = TelemetrySnapshot{}.peakDbLeft;
        report.gainReductionDb = 0.0f;
    }
    telemetry.publish(report);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    writeSession(state.copyState(), destination);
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

bool PluginProcessor::importUserWavFile(const juce::File& file, std::string* error) {
    auto loaded = hba::host::loadAudioFile(file, {.maxFrames = kMaxImportFrames, .mono = true});
    const auto name = file.getFileName().toStdString();
    if (loaded.ok() && loaded.audio.sampleRate > kMaxImportSampleRate)
        loaded.error = name + " has a sample rate above 384 kHz; HBA-2X9 loads files from 8 kHz to 384 kHz.";
    else if (loaded.ok() && loaded.audio.frames() < kMinStoredWavSamples)
        loaded.error = name + " is too short to load.";
    if (!loaded.ok()) {
        if (error != nullptr)
            *error = loaded.error;
        return false;
    }
    auto& mono = loaded.audio.channels[0];
    if (const std::size_t cycle = wavetableCycle(mono, readClmChunk(file)); cycle > 0) {
        userWav_ = userWavFromCycles(mono, cycle);
    } else {
        const auto heard = static_cast<std::size_t>(std::ceil(loaded.audio.sampleRate * kMaxImportSeconds));
        userWav_ = userWavFromRecording(std::span<const float>(mono).first(std::min(mono.size(), heard)));
    }

    userWavName_ = std::move(loaded.audio.name);
    engine_.loadUserWavetable(userWav_.samples.data(), userWav_.samples.size(), userWav_.cycles);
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
    if (userWav_.samples.empty()) {
        state.state.removeProperty(kUserWavProp, nullptr);
        state.state.removeProperty(kUserWavNameProp, nullptr);
        state.state.removeProperty(kUserWavCyclesProp, nullptr);
        return;
    }
    std::vector<std::int16_t> q16(userWav_.samples.size());
    for (std::size_t i = 0; i < userWav_.samples.size(); ++i) {
        const float c = std::clamp(userWav_.samples[i], -1.0f, 1.0f);
        q16[i] = static_cast<std::int16_t>(std::lround(c * 32767.0f));
    }
    juce::MemoryBlock mb(q16.data(), q16.size() * sizeof(std::int16_t));
    state.state.setProperty(kUserWavProp, mb.toBase64Encoding(), nullptr);
    state.state.setProperty(kUserWavNameProp, juce::String(userWavName_), nullptr);
    if (userWav_.cycles)
        state.state.setProperty(kUserWavCyclesProp, true, nullptr);
    else
        state.state.removeProperty(kUserWavCyclesProp, nullptr);
}

void PluginProcessor::reloadUserWavFromState() {
    userWav_ = {};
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
    userWav_.samples.resize(n);
    userWav_.cycles = static_cast<bool>(state.state.getProperty(kUserWavCyclesProp));
    const auto* src = static_cast<const std::int16_t*>(mb.getData());
    for (std::size_t i = 0; i < n; ++i)
        userWav_.samples[i] = static_cast<float>(src[i]) / 32767.0f;
    userWavName_ = state.state.hasProperty(kUserWavNameProp)
                       ? state.state.getProperty(kUserWavNameProp).toString().toStdString()
                       : "User WAV";
    engine_.loadUserWavetable(userWav_.samples.data(), userWav_.samples.size(), userWav_.cycles);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    auto session = readSession(data, size);
    if (!session.isValid())
        return;
    state.replaceState(session);
    learn_.restore(session);
    curves.reloadFromState();
    reloadMatrixFromState();
    reloadUserWavFromState();
    history = {};
}

MacroNames PluginProcessor::macroNames() const { return readMacroNames(state.state); }

void PluginProcessor::setMacroNames(const MacroNames& names) { writeMacroNames(state.state, names); }

} // namespace vl

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new vl::PluginProcessor(); }
