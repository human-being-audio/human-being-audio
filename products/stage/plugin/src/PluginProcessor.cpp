// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <algorithm>
#include <mutex>

namespace st {

namespace {
const juce::Identifier kRole{"trackRole"};

// How many instances in this process play each role. A new one takes the lowest layer that none plays, so the second
// track Stage goes on is layer 2 without a click.
std::mutex rolesLock;
std::array<int, kLastLayerRole + 1> rolesPlayed{};

int claimLayer() {
    const std::scoped_lock lock(rolesLock);
    int layer = 1;
    while (layer < kLastLayerRole && rolesPlayed[static_cast<std::size_t>(layer)] > 0)
        ++layer;
    ++rolesPlayed[static_cast<std::size_t>(layer)];
    return layer;
}
} // namespace

PluginProcessor::PluginProcessor(const juce::File& hub)
    : StudioProcessor(BusesProperties()
                          .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)
                          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "Stage", hba::host::makeParameterLayout(kParams)),
      curves(state, defaultModCurves(), juce::Identifier("StageModCurves"), true), modulation(state),
      presets(state, curves, modulation), values_(state, kParams), link_(*wire_, hub), firstLayer_(claimLayer()),
      role_(firstLayer_) {
    setRole(firstLayer_);
}

PluginProcessor::~PluginProcessor() {
    const std::scoped_lock lock(rolesLock);
    --rolesPlayed[static_cast<std::size_t>(role_.load())];
}

void PluginProcessor::setRole(int role) {
    const int played = std::clamp(role, kDrumsRole, kLastLayerRole);
    {
        const std::scoped_lock lock(rolesLock);
        --rolesPlayed[static_cast<std::size_t>(role_.exchange(played))];
        ++rolesPlayed[static_cast<std::size_t>(played)];
    }
    link_.setRole(played);
    state.state.setProperty(kRole, played, nullptr);
}

void PluginProcessor::prepareToPlay(double sampleRate, int) {
    learn_.resetWheel();
    sampleRate_ = sampleRate > 8000.0 && std::isfinite(sampleRate) ? sampleRate : 48000.0;
    standalone_.reset();
    cpuLoad.prepare(sampleRate_);
    link_.setSampleRate(sampleRate_);
    sender_.allNotesOff();
    engine_.prepare(sampleRate_);
    engine_.setModCurves(curves.all());
    engine_.setRoutes(midiLearn().depths.prepared(modulation, audioRoutes_));
}

void PluginProcessor::reset() {
    learn_.resetWheel();
    sender_.allNotesOff();
    engine_.reset();
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto in = layouts.getMainInputChannelSet();
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() &&
           (in.isDisabled() || in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    struct Sink {
        Engine& engine;
        void onNoteOn(int note, float velocity) noexcept { engine.noteOn(note, velocity); }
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

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    const juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);
    const int numSamples = buffer.getNumSamples();

    Params params = values_.snapshot();
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (midiLearn().depths.pull(modulation, audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    engine_.setModWheel(wheel.patch());

    Transport transport;
    const auto* playHead = getPlayHead();
    if (!hba::host::readClockTransport(playHead, transport) && wrapperType == wrapperType_Standalone)
        standalone_.advance(transport, sampleRate_, numSamples);

    const auto* sidechain = getBus(true, 0);
    const int inputs = sidechain != nullptr && sidechain->isEnabled() ? getChannelCountOfBus(true, 0) : 0;
    const float* left = inputs > 0 && buffer.getNumChannels() > 0 ? buffer.getReadPointer(0) : nullptr;
    const float* right = left == nullptr ? nullptr : buffer.getReadPointer(inputs > 1 ? 1 : 0);

    sender_.begin(playHead, sampleRate_, bypassed() ? nullptr : left, right, numSamples);
    sender_.setTransport(transport.bpm, transport.ppq, transport.playing);

    // The engine plays up to each message, so a note moves its controls from its own sample on.
    const double quartersPerSample = transport.bpm / 60.0 / sampleRate_;
    int at = 0;
    const auto playTo = [&](int end) {
        if (end <= at)
            return;
        Transport from = transport;
        from.ppq += quartersPerSample * at;
        engine_.process(params, from, left == nullptr ? nullptr : left + at, right == nullptr ? nullptr : right + at,
                        end - at);
        at = end;
    };
    for (const auto event : midi) {
        if (event.numBytes > 3)
            continue; // a SysEx, which would allocate and says nothing here
        const auto message = event.getMessage();
        const int offset = std::clamp(event.samplePosition, 0, std::max(0, numSamples - 1));
        playTo(offset);
        sender_.note(message, offset);
        if (!wheel.consume(message))
            handleMidi(message);
    }
    playTo(numSamples);
    midi.clear();
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        buffer.clear(ch, 0, numSamples);
    if (numSamples <= 0)
        return;
    // Bypassed, Stage lets go of its layer: the Screen stops hearing from it.
    if (!bypassed())
        sender_.send(engine_.telemetry());
    telemetry.publish(bypassed() ? TelemetrySnapshot{} : engine_.telemetry());
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    writeSession(state.copyState(), destination);
}

bool PluginProcessor::restoreSession(const void* data, int size) {
    // A session starts from the defaults: whatever it does not carry (a parameter, the routes, the macros' names,
    // a curve) reads as its default, not as this instance last held it.
    auto session = readSession(data, size);
    if (!session.isValid())
        return false;
    const int role = session.getProperty(kRole, firstLayer_);
    state.replaceState(session);
    setRole(role);
    learn_.restore(session);
    curves.reloadFromState();
    modulation.reloadFromState();
    history = {}; // undo and A/B belong to the session that was replaced
    return true;
}

} // namespace st
