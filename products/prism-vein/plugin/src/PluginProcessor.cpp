// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/host_transport.h>
#include <hba/host/peak_meter.h>
#include <hba/host/legacy_lanes.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <utility>

namespace pv {

namespace {
const juce::String kQualityId{"quality"};
const juce::String kLatencyId{"latencyMode"};
const juce::Identifier kModCurvesId{"PrismVeinModCurves"};

// Prism Vein 1.0 played one engine where this plays four, so a session it saved carries over only what still means
// what it meant: the controls that kept their name and units, those renamed, and Tilt and Carrier Tilt, whose
// exponents over frequency were exact slopes (20 log10 2 dB/oct each). Decay (a spectral frame's feedback, not a
// ring time), Focus Q, Fan, Morph, Source and Vel Color have no equivalent and open at the defaults.
constexpr double kDbPerOctave = 6.020599913279624;
constexpr std::array<const char*, 22> kVersion1Kept{
    "color",   "shift",     "grit",       "gritType", "shimmer", "shieldSens",  "freeze",     "detune",
    "glideMs", "subLockHz", "subLevelDb", "subMono",  "tame",    "tameFocusHz", "tameSelect", "airDb",
    "inputDb", "outputDb",  "ceilingDb",  "limitOn",  "quality", "latencyMode"};
constexpr std::array<std::pair<const char*, const char*>, 7> kVersion1Renamed{{
    {"harmonics", "partials"},
    {"transientShield", "shield"},
    {"octaveShift", "octave"},
    {"tuningMode", "tuning"},
    {"midiHold", "hold"},
    {"pitchSource", "chordSource"},
    {"demoAudition", "demo"},
}};
// Chord Lattice, Carrier Morph (a carrier shaped by the input's spectrum), Harmonic Comb, Glass Freeze.
constexpr std::array<EngineMode, 4> kVersion1Engines{EngineMode::lattice, EngineMode::vocoder, EngineMode::comb,
                                                     EngineMode::freeze};

// What 1.0's lane Targets moved at full depth: Color, Tame and Grit half their travel, Shift 12 semitones, Tilt 0.76
// of its exponent. Decay, Fan and Morph have no equivalent here.
constexpr std::array<hba::host::LegacyLaneTarget<Matrix>, 8> version1LaneTargets() {
    const auto move = [](ParamId id, double span) { return hba::host::legacyLaneMove<Matrix>(id, span); };
    using P = ParamId;
    return {{{move(P::color, 0.5)},
             {},
             {move(P::tame, 0.5)},
             {move(P::shift, 12.0)},
             {move(P::grit, 0.5)},
             {move(P::tilt, 0.76 * kDbPerOctave)},
             {},
             {}}};
}

struct Version1Session {
    juce::ValueTree session;
    std::optional<ModRoutes> routes;
    Chords chords = defaultChords();
};

Version1Session fromVersion1(const juce::ValueTree& old, const juce::Identifier& type) {
    Version1Session out{.session = juce::ValueTree(type), .routes = std::nullopt};
    auto& session = out.session;
    const auto value = [&](const char* id) -> std::optional<double> {
        const auto node = old.getChildWithProperty("id", id);
        if (!node.isValid() || !node.hasProperty("value"))
            return std::nullopt;
        return static_cast<double>(node.getProperty("value"));
    };
    const auto set = [&](const char* id, double v) {
        juce::ValueTree node("PARAM");
        node.setProperty("id", id, nullptr);
        node.setProperty("value", v, nullptr);
        session.appendChild(node, nullptr);
    };
    for (const char* id : kVersion1Kept)
        if (const auto v = value(id))
            set(id, *v);
    for (const auto& [was, is] : kVersion1Renamed)
        if (const auto v = value(was))
            set(is, *v);
    if (const auto engine = value("engineMode"))
        set("engine", static_cast<double>(kVersion1Engines[static_cast<std::size_t>(
                          std::clamp(std::lround(*engine), 0L, static_cast<long>(kVersion1Engines.size()) - 1))]));
    if (const auto tilt = value("tilt"))
        set("tilt", kDbPerOctave * (-0.58 + 0.76 * *tilt));
    if (const auto tilt = value("carrierTilt"))
        set("carrierTilt", kDbPerOctave * 0.55 * *tilt);

    // The lanes, and the Motion amount 1.0 scaled their sends by (its default, 50%, where the session has none).
    for (const auto& node : old)
        if (node.getProperty("id").toString().startsWith("lane"))
            session.appendChild(node.createCopy(), nullptr);
    out.routes = hba::host::migrateLegacyLanes<Matrix>(session, defaultRoutes(), version1LaneTargets(), kModCount,
                                                       false, value("motion").value_or(0.5));
    if (const auto curves = old.getChildWithName("PrismVeinCurves"); curves.isValid()) {
        juce::ValueTree moved(kModCurvesId);
        moved.copyPropertiesFrom(curves, nullptr);
        session.appendChild(moved, nullptr);
    }

    // Its one chord, voiced from C as 1.0 voiced it (its lowest pitch class at the root), as Chord 1.
    if (const int mask = static_cast<int>(old.getProperty("PrismVeinChordMask", 0)) & 0x0FFF; mask != 0) {
        int root = 0;
        while ((mask & (1 << root)) == 0)
            ++root;
        out.chords[0] = sanitised({static_cast<std::uint8_t>(root), static_cast<std::uint16_t>(mask)});
    }
    return out;
}
} // namespace

PluginProcessor::PluginProcessor()
    : StudioProcessor(BusesProperties()
                          .withInput("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state(*this, nullptr, "PrismVein", hba::host::makeParameterLayout(kParamSpecs)),
      curves(state, defaultModCurves(), kModCurvesId, true), chords(state), modulation(state),
      presets(state, curves, chords, modulation), values_(state, kParamSpecs) {
    state.state.setProperty(kStateVersionId, kStateVersion, nullptr);
    state.addParameterListener(kQualityId, this);
    state.addParameterListener(kLatencyId, this);
}

PluginProcessor::~PluginProcessor() {
    state.removeParameterListener(kQualityId, this);
    state.removeParameterListener(kLatencyId, this);
    stopUpdates();
}

double PluginProcessor::getTailLengthSeconds() const {
    return engine_.tailSeconds(currentParams(), routes(), mpe.on());
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    learn_.resetWheel();
    sampleRate_ = sampleRate > 8000.0 ? sampleRate : 48000.0;
    blockSize_ = std::max(1, samplesPerBlock);
    standalonePpq_ = 0.0;
    midiParser_.reset(2.0f);
    midiParser_.setMpe(mpe.on());
    cpuLoad.prepare(sampleRate_);
    prepareEngine();
}

void PluginProcessor::reset() {
    learn_.resetWheel();
    engine_.reset();
}

void PluginProcessor::prepareEngine() {
    const Params params = values_.snapshot();
    engine_.setParams(params);
    const auto quality =
        static_cast<std::size_t>(renderQuality.played(params.choice(ParamId::quality), isNonRealtime()));
    engine_.prepare(sampleRate_, blockSize_, kQualityFactors[quality]);
    audioCurves_ = curves.all();
    audioRoutes_ = modulation.routes();
    audioChords_ = chords.get();
    engine_.setCurves(audioCurves_);
    engine_.setRoutes(audioRoutes_);
    engine_.setChords(audioChords_);
    dryDelay_.prepare(engine_.latencySamples(), sampleRate_);
    setLatencySamples(engine_.latencySamples());
}

void PluginProcessor::schedulePrepare() {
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

void PluginProcessor::parameterChanged(const juce::String& id, float) {
    if (id == kQualityId || id == kLatencyId)
        schedulePrepare();
}

void PluginProcessor::handleAsyncUpdate() {
    if (pendingPrepare_.exchange(false, std::memory_order_acq_rel)) {
        suspendProcessing(true);
        prepareEngine();
        suspendProcessing(false);
    }
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return hba::host::isEffectLayoutSupported(layouts);
}

Transport PluginProcessor::readTransport(int numSamples) {
    Transport transport;
    if (hba::host::readHostTransport(getPlayHead(), transport))
        return transport;
    if (wrapperType == wrapperType_Standalone) {
        transport.bpm = 172.0;
        transport.ppq = standalonePpq_;
        transport.playing = true;
        standalonePpq_ += (transport.bpm / 60.0 / sampleRate_) * static_cast<double>(numSamples);
    }
    return transport;
}

void PluginProcessor::syncMpe() noexcept {
    if (const bool on = mpe.on(); on != midiParser_.mpe()) {
        engine_.allNotesOff();
        engine_.resetControllers();
        midiParser_.reset(2.0f);
        midiParser_.setMpe(on);
    }
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    struct Sink {
        Engine& engine;
        int member;
        void onNoteOn(int note, float vel) noexcept {
            if (member)
                engine.members().noteOn(member, note, vel);
            else
                engine.noteOn(note, vel);
        }
        void onNoteOff(int note, float lift) noexcept {
            if (member)
                engine.members().noteOff(member, note, lift);
            else
                engine.noteOff(note);
        }
        void onPitchBend(float semitones) noexcept {
            if (member)
                engine.members().bend(member, semitones);
            else
                engine.setPitchBend(semitones);
        }
        void onPitchBendRange(float) noexcept {}
        void onModWheel(float norm01) noexcept {
            if (!member)
                engine.setModWheel(norm01);
        }
        void onSustain(bool down) noexcept {
            if (member)
                engine.members().sustain(member, down);
            else
                engine.setSustainPedal(down);
        }
        void onTimbre(float value) noexcept {
            if (member)
                engine.members().slide(member, 2.0f * value - 1.0f);
        }
        void onChannelPressure(float value) noexcept { onPolyAftertouch(-1, value); }
        void onPolyAftertouch(int note, float value) noexcept {
            if (member)
                engine.members().pressure(member, value, note);
            else
                engine.setPressure(value);
        }
        void onResetControllers() noexcept {
            if (member)
                engine.members().reset(member);
            else
                engine.resetControllers();
        }
        void onAllNotesOff() noexcept {
            if (member)
                engine.members().panic(member);
            else
                engine.allNotesOff();
        }
    };
    const int channel = message.getChannel();
    midiParser_.process(message, Sink{engine_, midiParser_.isMemberChannel(channel) ? channel : 0});
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    syncMpe();
    learn_.process(midi, mpe.on());
    const int channels = hba::host::MonoInputWidener::widenMain(*this, buffer);
    dryDelay_.playBypassed(buffer.getArrayOfWritePointers(), channels, buffer.getNumSamples());
    for (const auto event : midi)
        if (event.numBytes <= 3)
            handleMidi(event.getMessage());
    midi.clear();
    if (channels < 1)
        return;
    const auto passing =
        hba::host::samplePeaks(buffer.getReadPointer(0), buffer.getReadPointer(channels - 1), buffer.getNumSamples());
    // The engine's last report with nothing playing through it: the meters show what passes, nothing is reduced,
    // matched or tamed, and the chord shows as the controls set it.
    TelemetrySnapshot rest = engine_.telemetry();
    rest.inPeakL = rest.peakL = passing.left;
    rest.inPeakR = rest.peakR = passing.right;
    rest.gainReductionDb = 0.0f;
    rest.matchDb = 0.0f;
    rest.crest = 0.0f;
    rest.shieldMask = 0.0f;
    rest.tameDb.fill(0.0f);
    rest.voiceCount = 0;
    rest.progressing = false;
    rest.sidechainHeard = false;
    rest.sounding = false;
    telemetry.publish(rest);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    syncMpe();
    learn_.process(midi, mpe.on());
    const int numSamples = buffer.getNumSamples();
    const int totalChannels = buffer.getNumChannels();
    if (numSamples <= 0 || totalChannels < 1) {
        midi.clear();
        return;
    }
    const hba::host::MonoInputWidener input(*this, buffer);
    const int mainCh = input.channels();
    if (input.advance(dryDelay_))
        engine_.clearAudio();

    const bool isMono = mainCh == 1;

    Params params = values_.snapshot();
    if (curves.pull(audioCurves_))
        engine_.setCurves(audioCurves_);
    if (midiLearn().depths.pull(modulation, audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    engine_.setModWheel(wheel.patch());
    engine_.setParams(params);
    if (chords.pull(audioChords_))
        engine_.setChords(audioChords_);

    const Transport transportStart = readTransport(numSamples);
    const double clampedBpm = std::clamp(transportStart.bpm, 20.0, 999.0);
    const double beatsPerSample = (clampedBpm / 60.0) / sampleRate_;

    // The meters gather across the engine's slices (MIDI events split the block).
    float inPeakL = 0.0f, inPeakR = 0.0f, peakL = 0.0f, peakR = 0.0f, gr = 0.0f;
    bool sounding = false;
    const auto render = [&](int from, int to) {
        int pos = from;
        while (pos < to) {
            const int chunk = std::min(kMaxRenderFrames, to - pos);
            float* left = buffer.getWritePointer(0) + pos;
            float* right = isMono ? monoScratchR_.data() : (buffer.getWritePointer(1) + pos);
            const auto [scL, scR] = input.widen(pos, chunk, left, right, monoScratchR_);
            Transport seg = transportStart;
            if (seg.playing)
                seg.ppq += static_cast<double>(pos) * beatsPerSample;
            engine_.setTransport(seg);
            engine_.process(left, right, scL, scR, left, right, chunk);
            dryDelay_.blend(pos, chunk, left, right);
            if (isMono)
                for (int i = 0; i < chunk; ++i)
                    left[i] = 0.5f * (left[i] + right[i]);
            const auto& t = engine_.telemetry();
            inPeakL = std::max(inPeakL, t.inPeakL);
            inPeakR = std::max(inPeakR, t.inPeakR);
            peakL = std::max(peakL, t.peakL);
            peakR = std::max(peakR, t.peakR);
            gr = std::max(gr, t.gainReductionDb);
            sounding = sounding || t.sounding;
            pos += chunk;
        }
    };

    int cursor = 0;
    for (const auto metadata : midi) {
        if (metadata.numBytes > 3)
            continue;
        const int eventSample = std::clamp(metadata.samplePosition, cursor, numSamples);
        render(cursor, eventSample);
        cursor = eventSample;
        const auto message = metadata.getMessage();
        const float previous = params[macroParam(0)];
        if (!wheel.consume(message))
            handleMidi(message);
        if (previous != params[macroParam(0)])
            engine_.setParams(params);
    }
    render(cursor, numSamples);

    const int outCh = getChannelCountOfBus(false, 0);
    for (int ch = mainCh; ch < std::min(outCh, totalChannels); ++ch)
        buffer.clear(ch, 0, numSamples);
    midi.clear();

    TelemetrySnapshot published = engine_.telemetry();
    published.inPeakL = inPeakL;
    published.inPeakR = inPeakR;
    published.peakL = peakL;
    published.peakR = peakR;
    published.gainReductionDb = gr;
    published.sounding = sounding;
    telemetry.publish(published);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    writeSession(state.copyState(), destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    // A session starts from the defaults: whatever it does not carry (a parameter, the routes, the macros' names, a
    // curve, the chords) reads as a new instance has it, not as this instance last held it. A session from Prism Vein
    // 1.0 (no version) carries what fromVersion1 finds an equivalent for.
    auto session = readSession(data, size);
    if (!session.isValid())
        return;
    std::optional<Version1Session> version1;
    if (static_cast<int>(session.getProperty(kStateVersionId, 0)) < kStateVersion) {
        version1 = fromVersion1(session, state.state.getType());
        session = version1->session;
    }
    session.setProperty(kStateVersionId, kStateVersion, nullptr);
    state.replaceState(session);
    learn_.restore(session);
    curves.reloadFromState();
    chords.reloadFromState();
    modulation.reloadFromState();
    if (version1) {
        chords.set(version1->chords);
        if (version1->routes)
            modulation.setRoutes(*version1->routes);
    }
    presets.reloadFromState();
    history = {}; // undo and A/B belong to the session that was replaced
    schedulePrepare();
}

} // namespace pv

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new pv::PluginProcessor(); }
