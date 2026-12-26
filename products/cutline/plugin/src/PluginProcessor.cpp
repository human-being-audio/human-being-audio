// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"
#include "cl/groove_json.h"

#include <hba/host/host_transport.h>

#include <algorithm>

namespace cl {

namespace {

// The table's own 0..1, text and typed values, as the editor has them, under the names the table gives them.
juce::AudioProcessorValueTreeState::ParameterLayout parameterLayout() {
    return hba::host::makeParameterLayout(
        kParams,
        [](const ParamSpec& spec) {
            return juce::NormalisableRange<float>(
                spec.min, spec.max, [spec](float, float, float norm) { return fromNormalised(spec, norm); },
                [spec](float, float, float real) { return toNormalised(spec, real); });
        },
        [](const ParamSpec& spec, float real) { return formatValue(spec, real); },
        [](const ParamSpec& spec, std::string_view text) { return parseValue(spec, text); });
}

} // namespace

PluginProcessor::BusesProperties PluginProcessor::makeOutputBuses() {
    auto buses = BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true);
    for (int lane = 0; lane < kit::kVoiceCount; ++lane)
        buses = buses.withOutput(toJuce(kit::kOutputNames[static_cast<std::size_t>(lane + 1)]),
                                 juce::AudioChannelSet::stereo(), true);
    return buses;
}

PluginProcessor::PluginProcessor()
    : StudioProcessor(makeOutputBuses()), state(*this, nullptr, "Cutline", parameterLayout()),
      curves(state, defaultMotionCurves()), patterns(state), matrix(state), presets(state, curves, patterns, matrix),
      values_(state, kParams) {}

void PluginProcessor::strikeLane(int lane, int velocity) noexcept {
    if (lane >= 0 && lane < kDrumLaneCount)
        strikes_[static_cast<std::size_t>(lane)].store(std::clamp(velocity, 1, 127), std::memory_order_release);
}

Params PluginProcessor::currentParams() const { return values_.snapshot(); }

// The MIDI ends with its note-offs; only the kit rings on.
double PluginProcessor::getTailLengthSeconds() const {
    const Params params = currentParams();
    return params.on(ParamId::audition) ? Engine::auditionTailSeconds(params, playedRoutes()) : 0.0;
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    learn_.resetWheel();
    sampleRate_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
    cpuLoad.prepare(sampleRate_);
    bypassMidi_.ensureSize(4096);
    releaseMidi_.ensureSize(4096);
    engine_.prepare(sampleRate_, samplesPerBlock);
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    for (const auto& in : layouts.inputBuses)
        if (!in.isDisabled())
            return false;
    if (layouts.outputBuses.size() != kit::kOutputCount)
        return false;
    const auto& out = layouts.getMainOutputChannelSet();
    if (out == juce::AudioChannelSet::stereo()) {
        for (int b = 1; b < kit::kOutputCount; ++b) {
            const auto& aux = layouts.outputBuses.getReference(b);
            if (aux != juce::AudioChannelSet::stereo() && !aux.isDisabled())
                return false;
        }
        return true;
    }
    if (out == juce::AudioChannelSet::mono() || out.isDisabled()) {
        for (int b = 1; b < kit::kOutputCount; ++b)
            if (!layouts.outputBuses.getReference(b).isDisabled())
                return false;
        return true;
    }
    return false;
}

// The app has no transport to stop, so it stays stopped: a clock of its own would start the grid as it opens.
Transport PluginProcessor::readTransport(int numSamples) {
    Transport transport;
    hba::host::readHostTransport(getPlayHead(), transport, sampleRate_, numSamples);
    return transport;
}

// Ingests live incoming MIDI notes with a sample-accurate PPQ timestamp, for Pad MIDI and the MIDI Slicer.
void PluginProcessor::ingestMidi(const juce::MidiBuffer& midi, const Transport& transport) {
    const double beatsPerSample = std::clamp(transport.bpm, 20.0, 400.0) / 60.0 / sampleRate_;
    const auto loop = transport.loop.from(transport.ppq);
    for (const auto metadata : midi) {
        if (metadata.numBytes > 3)
            continue;
        const auto msg = metadata.getMessage();
        const double evPpq =
            std::max(0.0, loop.place(transport.ppq + static_cast<double>(metadata.samplePosition) * beatsPerSample));
        if (msg.isNoteOn())
            engine_.inputNoteOn(msg.getNoteNumber(), msg.getVelocity(), evPpq, metadata.samplePosition);
        else if (msg.isNoteOff())
            engine_.inputNoteOff(msg.getNoteNumber(), evPpq, metadata.samplePosition);
        else if (msg.isSustainPedalOn())
            engine_.inputSustain(true);
        else if (msg.isSustainPedalOff())
            engine_.inputSustain(false);
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            engine_.inputAllNotesOff();
        else if (msg.isPitchWheel())
            engine_.inputPitchBend(msg.getPitchWheelValue());
    }
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);

    const int numSamples = buffer.getNumSamples();
    const Transport transport = readTransport(numSamples);
    ingestMidi(midi, transport);
    // A note or sustain pedal that passed through while bypassed ends at the instrument, not in Cutline.
    releaseMidi_.clear();
    if (sustainPassed_.any() || std::any_of(passedThrough_.begin(), passedThrough_.end(),
                                            [](const std::bitset<128>& notes) { return notes.any(); })) {
        for (const auto metadata : midi) {
            if (metadata.numBytes != 3)
                continue;
            const auto msg = metadata.getMessage();
            const int ch = msg.getChannel();
            if (ch < 1 || ch > 16)
                continue;
            const auto channel = static_cast<std::size_t>(ch - 1);
            if (msg.isNoteOff()) {
                auto& held = passedThrough_[channel];
                const auto note = static_cast<std::size_t>(msg.getNoteNumber());
                if (!held.test(note))
                    continue;
                held.reset(note);
            } else if (msg.isSustainPedalOff()) {
                if (!sustainPassed_.test(channel))
                    continue;
                sustainPassed_.reset(channel);
            } else {
                continue;
            }
            releaseMidi_.addEvent(metadata.data, metadata.numBytes, metadata.samplePosition);
        }
    }
    midi.clear();
    midi.addEvents(releaseMidi_, 0, -1, 0);
    if (numSamples <= 0)
        return;

    Params params = values_.snapshot();
    if (curves.pull(audioCurves_))
        engine_.setMotionCurves(audioCurves_);
    if (midiLearn().depths.pull(matrix, audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    const auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::modWheel,
                                    hba::host::MidiLearn::WheelTiming::block);
    engine_.inputModWheel(juce::roundToInt(127.0f * wheel.patch()));
    for (int lane = 0; lane < kDrumLaneCount; ++lane)
        if (const int velocity = strikes_[static_cast<std::size_t>(lane)].exchange(0, std::memory_order_acq_rel);
            velocity > 0)
            engine_.strikeLane(lane, velocity);
    engine_.pullGroove([this](GrooveState& destination) noexcept { return patterns.pull(destination); });

    const int numChannels = buffer.getNumChannels();
    const bool pureMidiHost = (numChannels < 1) || (wrapperType == wrapperType_AudioUnit);
    const int mainOffset = getChannelIndexInProcessBlockBuffer(false, 0, 0);
    const int mainChannels = getChannelCountOfBus(false, 0);
    const bool hasMain = !pureMidiHost && mainChannels >= 1 && mainOffset + mainChannels <= numChannels;
    auto mainBus = hasMain ? getBusBuffer(buffer, false, 0) : juce::AudioBuffer<float>();
    float* left = !hasMain ? nullptr : mainBus.getWritePointer(0);
    float* right = !hasMain || mainBus.getNumChannels() < 2 ? nullptr : mainBus.getWritePointer(1);

    if (pureMidiHost || left == nullptr) {
        buffer.clear();
        engine_.process(params, transport, outEvents_, nullptr, nullptr, numSamples);
    } else {
        AuxOutputs aux{};
        for (int lane = 0; lane < kDrumLaneCount; ++lane) {
            const int busIdx = lane + 1;
            const auto* bus = getBus(false, busIdx);
            if (bus == nullptr || !bus->isEnabled())
                continue;
            const int chOffset = getChannelIndexInProcessBlockBuffer(false, busIdx, 0);
            const int busChannels = getChannelCountOfBus(false, busIdx);
            if (busChannels >= 2 && chOffset + busChannels <= numChannels)
                aux[static_cast<std::size_t>(lane)] = {buffer.getWritePointer(chOffset),
                                                       buffer.getWritePointer(chOffset + 1)};
        }
        engine_.process(params, transport, outEvents_, left, right, numSamples, aux);
    }

    for (int i = 0; i < outEvents_.count; ++i) {
        const auto& ev = outEvents_.events[static_cast<std::size_t>(i)];
        if (ev.size > 0 && ev.size <= 3)
            midi.addEvent(ev.data, ev.size, juce::jlimit(0, numSamples - 1, ev.sampleOffset));
    }

    // The meter reads the audition kit's main output, the last thing before the host: sample peaks.
    float peakL = 0.0f, peakR = 0.0f;
    if (left != nullptr)
        peakL = mainBus.getMagnitude(0, 0, numSamples);
    peakR = right != nullptr ? mainBus.getMagnitude(1, 0, numSamples) : peakL;
    telemetry.publish(engine_, transport.bpm,
                      params.choice(ParamId::engineMode) == static_cast<int>(EngineMode::slicer), peakL, peakR);
}

// Bypassed: every note Cutline has sounding gets its note-off first, at the block's first sample, so a slicer or drum
// note never hangs; then the incoming MIDI passes through. The input still reaches the engine, so a chord
// released while bypassed is not held when Cutline comes back.
void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);
    buffer.clear();
    const int numSamples = buffer.getNumSamples();
    ingestMidi(midi, readTransport(std::max(0, numSamples)));
    // A pad struck while bypassed is not played when Cutline comes back.
    for (auto& strike : strikes_)
        strike.store(0, std::memory_order_relaxed);
    engine_.releaseAll(outEvents_);
    telemetry.markStopped();
    // The input, set aside so the note-offs go first. A note-off passes only for a note whose note-on passed through
    // while bypassed: Cutline consumed the others, so the instrument never had them. SysEx is left out, as it is when
    // Cutline plays: a message longer than its reserve would grow it here, on the audio thread.
    bypassMidi_.clear();
    for (const auto metadata : midi) {
        if (metadata.numBytes > 3)
            continue;
        if (metadata.numBytes == 3) {
            const auto msg = metadata.getMessage();
            const int ch = msg.getChannel();
            if (ch >= 1 && ch <= 16) {
                const auto channel = static_cast<std::size_t>(ch - 1);
                auto& held = passedThrough_[channel];
                if (msg.isNoteOn()) {
                    held.set(static_cast<std::size_t>(msg.getNoteNumber()));
                } else if (msg.isNoteOff()) {
                    const auto note = static_cast<std::size_t>(msg.getNoteNumber());
                    if (!held.test(note))
                        continue;
                    held.reset(note);
                } else if (msg.isSustainPedalOn()) {
                    sustainPassed_.set(channel);
                } else if (msg.isSustainPedalOff()) {
                    sustainPassed_.reset(channel);
                }
            }
        }
        bypassMidi_.addEvent(metadata.data, metadata.numBytes, metadata.samplePosition);
    }
    midi.clear();
    for (int i = 0; i < outEvents_.count; ++i) {
        const auto& ev = outEvents_.events[static_cast<std::size_t>(i)];
        if (ev.size > 0 && ev.size <= 3)
            midi.addEvent(ev.data, ev.size, 0);
    }
    midi.addEvents(bypassMidi_, 0, -1, 0);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

namespace {
const juce::Identifier kFormatProp{"format"};
const juce::Identifier kKitProp{"kit"}; // stamped from 4.0, the first version whose kit plays the notes played in
} // namespace

// Saving does not change the plugin: hosts call this often. The format and the bank are stamped on a COPY of the
// state, so saving neither edits the live state nor republishes the bank to the audio thread. It is not a full
// guarantee for a call off the message thread: copyState() takes the value tree's lock, but the stores' setProperty
// calls on the message thread do not, so a save that races an edit can read the tree mid-change.
void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    auto copy = state.copyState();
    copy.setProperty(kFormatProp, kGrooveFormat, nullptr);
    copy.setProperty(kKitProp, 1, nullptr);
    copy.setProperty(kGrooveBankProp, hba::host::toJuce(serialiseGrooveBank(patterns.bank())), nullptr);
    writeSession(std::move(copy), destination);
}

bool PluginProcessor::restoreSession(const void* data, int size) {
    auto session = readSession(data, size);
    if (!session.isValid())
        return false;
    if (!session.hasProperty(kFormatProp) && session.hasProperty("patternBank")) {
        history = {};
        learn_.restore(juce::ValueTree{});
        loadDefaultState();
        return true;
    }
    if (static_cast<int>(session[kFormatProp]) < kGrooveFormat)
        return false;
    const auto bank = parseGrooveBank(session[kGrooveBankProp].toString().toStdString());
    if (!bank)
        return false;

    history = {};
    learn_.restore(session);
    // Before 4.0 notes played in never sounded the kit: a session saved then keeps Keys off. A later session
    // that leaves Keys out opens it at its default, as it does every parameter.
    const auto keys = hba::host::toJuce(spec(ParamId::keysMode).key);
    if (!session.hasProperty(kKitProp) && !session.getChildWithProperty("id", keys).isValid()) {
        juce::ValueTree param("PARAM");
        param.setProperty("id", keys, nullptr);
        param.setProperty("value", static_cast<int>(KeysMode::off), nullptr);
        session.appendChild(param, nullptr);
    }
    state.replaceState(session);
    presets.reloadFromState();
    curves.reloadFromState();
    matrix.reloadFromState();
    patterns.setLive(*bank);
    return true;
}

void PluginProcessor::loadDefaultState() {
    for (const auto& spec : kParams) {
        if (auto* parameter = state.getParameter(hba::host::toJuce(spec.key)))
            parameter->setValueNotifyingHost(parameter->getDefaultValue());
    }
    curves.setAll(defaultMotionCurves());
    matrix.setRoutes({});
    matrix.setMacroNames({});
    patterns.clear();
    presets.clearCurrentName();
}

} // namespace cl

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new cl::PluginProcessor(); }
