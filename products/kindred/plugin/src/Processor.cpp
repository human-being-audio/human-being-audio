// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Processor.h"
#include "Browser.h"
#include "PluginEditor.h"
#include <hba/host/host_transport.h>
#include <algorithm>
#include <cmath>
#include <utility>

namespace kd {
namespace {
constexpr double kLongestTail = 600;
const juce::Identifier kBrowse{"KindredBrowse"};

struct PadMidi {
    Sampler& sampler;
    int channel;

    static std::size_t pad(int key) noexcept {
        const auto it = std::find(kPadNotes.begin(), kPadNotes.end(), key);
        return static_cast<std::size_t>(it - kPadNotes.begin());
    }
    void onNoteOn(int key, float velocity) noexcept { sampler.noteOn(pad(key), velocity, channel); }
    void onNoteOff(int key, float lift) noexcept { sampler.noteOff(pad(key), channel, lift); }
    void onPitchBend(float semitones) noexcept { sampler.bend(channel, semitones); }
    void onPitchBendRange(float) noexcept {} // The parser applies RPN 0 to subsequent bends.
    void onModWheel(float) noexcept {}
    void onSustain(bool down) noexcept { sampler.sustain(channel, down); }
    void onTimbre(float amount) noexcept { sampler.slide(channel, 2 * amount - 1); }
    void onChannelPressure(float amount) noexcept { sampler.pressure(channel, amount); }
    void onPolyAftertouch(int key, float amount) noexcept { sampler.pressure(channel, pad(key), amount); }
    void onResetControllers() noexcept { sampler.resetControllers(channel); }
    void onAllNotesOff() noexcept { sampler.stopMidi(channel); }
};

bool valid(const Session& s) {
    return (s.mapId.isEmpty() ||
            (s.mapId.length() == 32 && s.mapId.containsOnly("0123456789abcdef") && s.location.isEmpty())) &&
           (s.location.isEmpty() || juce::File::isAbsolutePath(s.location)) && s.location.length() <= 8192 &&
           s.pin.length() <= 8192 && s.query.length() <= 256 && s.match >= Match::overall &&
           s.match <= Match::instrument && s.zoom >= 1 && s.zoom <= 64 && std::abs(s.x) <= 1 && std::abs(s.y) <= 1 &&
           (s.families & ~kAllFamilies) == 0 && s.families != 0 && s.sort >= Sort::map && s.sort <= Sort::length;
}
} // namespace

Processor::BusesProperties Processor::makeOutputBuses() {
    auto buses = BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true);
    for (int pad = 0; pad < kPadCount; ++pad)
        buses = buses.withOutput(hba::host::toJuce(kPadNames[static_cast<std::size_t>(pad)]),
                                 juce::AudioChannelSet::stereo(), true);
    return buses;
}

Processor::Processor(juce::File cache)
    : StudioProcessor(makeOutputBuses()),
      state(*this, nullptr, "Kindred", hba::host::makeParameterLayout(kParams)),
      curves(state, defaultModCurves(), juce::Identifier("KindredModCurves"), true), modulation(state), kit(state),
      presets(state, curves, modulation, kit), folder(std::move(cache)), values_(state, kParams) {}
Processor::~Processor() { stopUpdates(); }

bool Processor::isBusesLayoutSupported(const BusesLayout& buses) const {
    for (const auto& in : buses.inputBuses)
        if (!in.isDisabled())
            return false;
    if (buses.outputBuses.size() != kOutputCount ||
        buses.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    for (int b = 1; b < kOutputCount; ++b) {
        const auto& aux = buses.outputBuses.getReference(b);
        if (aux != juce::AudioChannelSet::stereo() && !aux.isDisabled())
            return false;
    }
    return true;
}

void Processor::prepareToPlay(double rate, int) {
    learn_.resetWheel();
    engine.prepare(rate);
    expression_.reset();
    sampler.prepare(rate);
    cpuLoad.prepare(rate);
    sampler.setRoutes(audioRoutes_);
    sampler.setModCurves(audioCurves_);
    ready.store(true);
    rebuild.store(true);
    triggerAsyncUpdate();
}
void Processor::releaseResources() {
    ready.store(false);
    // Keep the prepared banks for hosts which restart at the same rate.
    engine.suspend();
    sampler.suspend();
    expression_.reset();
}
void Processor::reset() {
    learn_.resetWheel();
    engine.stop();
    // A host resets between plays without preparing again, so the kit's bank stays and only what sounds stops.
    sampler.suspend();
    expression_.reset();
}

void Processor::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(audio.getNumSamples());
    learn_.process(midi, mpe.on());
    // A bypassed block drops its note-offs, so a pad held into the bypass would sound on after it: every voice goes
    // now, the kit and the armed beat stay.
    if (!std::exchange(bypassed_, true)) {
        sampler.suspend();
        expression_.reset();
    }
    juce::AudioProcessor::processBlockBypassed(audio, midi);
}

void Processor::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(audio.getNumSamples());
    juce::ScopedNoDenormals denormals;
    bypassed_ = false;
    learn_.process(midi, mpe.on());
    const int frames = audio.getNumSamples();
    if (!prepared()) {
        audio.clear();
        midi.clear();
        return;
    }
    const int totalChannels = audio.getNumChannels();
    const int mainOffset = getChannelIndexInProcessBlockBuffer(false, 0, 0);
    const int mainChannels = getChannelCountOfBus(false, 0);
    if (mainChannels < 2 || mainOffset + mainChannels > totalChannels) {
        audio.clear();
        midi.clear();
        return;
    }
    auto mainBus = getBusBuffer(audio, false, 0);
    std::array<float*, kPads> auxL{};
    std::array<float*, kPads> auxR{};
    for (int pad = 0; pad < kPads; ++pad) {
        const int busIdx = pad + 1;
        const auto* bus = getBus(false, busIdx);
        if (bus == nullptr || !bus->isEnabled())
            continue;
        const int chOffset = getChannelIndexInProcessBlockBuffer(false, busIdx, 0);
        const int busChannels = getChannelCountOfBus(false, busIdx);
        if (busChannels < 2 || chOffset + busChannels > totalChannels)
            continue;
        if (frames > 0) {
            audio.clear(chOffset, 0, frames);
            audio.clear(chOffset + 1, 0, frames);
        }
        auxL[static_cast<std::size_t>(pad)] = audio.getWritePointer(chOffset);
        auxR[static_cast<std::size_t>(pad)] = audio.getWritePointer(chOffset + 1);
    }
    Params params = values_.snapshot();
    if (curves.pull(audioCurves_))
        sampler.setModCurves(audioCurves_);
    if (midiLearn().depths.pull(modulation, audioRoutes_))
        sampler.setRoutes(audioRoutes_);
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    sampler.setWheel(wheel.patch(), params[macroParam(0)]);
    struct {
        double bpm = 0, ppq = 0;
        bool playing = false, hasPpq = false;
    } transport;
    // A host that gives no position cannot lead the beat, which then plays on its own clock.
    const bool present = hba::host::readHostTransport(getPlayHead(), transport) && transport.hasPpq;
    engine.begin(isNonRealtime());
    sampler.setDeadline(!isNonRealtime());
    sampler.begin(params, isNonRealtime(), {transport.bpm, transport.ppq, transport.playing, present});
    // Offline the host waits, so a bounce plays Additive from its first hit, as the pad plays live once analysed.
    if (isNonRealtime())
        sampler.makeModels();
    else if (sampler.analysisAsked())
        triggerAsyncUpdate();
    // An audition plays at the output level as set; the kit plays it as its routes move it.
    const auto gain = static_cast<float>(outputGain(params));
    int offset = 0;
    auto play = [&](int to) {
        if (to > offset) {
            AuxOutputs aux{};
            for (int pad = 0; pad < kPads; ++pad) {
                const auto idx = static_cast<std::size_t>(pad);
                if (auxL[idx] != nullptr && auxR[idx] != nullptr)
                    aux[idx] = {auxL[idx] + offset, auxR[idx] + offset};
            }
            engine.process(mainBus.getWritePointer(0, offset), mainBus.getWritePointer(1, offset), to - offset, gain);
            sampler.addTo(mainBus.getWritePointer(0, offset), mainBus.getWritePointer(1, offset), to - offset, 1, aux);
            offset = to;
        }
    };
    const bool expressive = mpe.on();
    if (expressive != expression_.mpe()) {
        sampler.stopMidi();
        expression_.reset();
        expression_.setMpe(expressive);
    }
    for (const auto event : midi) {
        // Only short channel messages. A host may send a long SysEx while playing.
        if (event.numBytes < 2 || event.numBytes > 3)
            continue;
        const int code = event.data[0] & 0xf0;
        if (code == 0xf0 || code == 0xc0 || event.numBytes != (code == 0xd0 ? 2 : 3))
            continue;
        if (code == 0xb0 && (event.data[1] == 1 || event.data[1] == 121)) {
            play(std::clamp(event.samplePosition, offset, frames));
            const auto message = event.getMessage();
            wheel.consume(message);
            sampler.setWheel(wheel.patch(), params[macroParam(0)]);
            if (message.isControllerOfType(1))
                continue;
        }
        if (!expressive && code != 0x90 && code != 0x80) {
            if (code == 0xb0 && (event.data[1] == 120 || event.data[1] == 123)) {
                play(std::clamp(event.samplePosition, offset, frames));
                engine.stop();
                sampler.panic();
            }
            continue;
        }
        play(std::clamp(event.samplePosition, offset, frames));
        const auto message = event.getMessage();
        expression_.process(message, PadMidi{sampler, expressive ? message.getChannel() : 0});
    }
    play(frames);
    midi.clear();
    telemetry.publish(sampler.report());
    const auto peaks = hba::host::samplePeaks(mainBus.getReadPointer(0), mainBus.getReadPointer(1), frames);
    meterLeft.publishPeak(peaks.left);
    meterRight.publishPeak(peaks.right);
}

// An audition plays to its end; a pad's sound, read at its pace, then releases. A head that does not move holds a
// one shot only while its key is down, so its tail is its release. A very slow head is held to ten minutes, as long
// as a print may be. Every route counts at the end of its travel that lengthens the tail most.
double Processor::getTailLengthSeconds() const {
    const auto [low, high] = Matrix::ends(currentParams(), playedRoutes());
    const bool expressive = mpe.on();
    double tail = kPreviewSeconds;
    for (int pad = 0; pad < kPadCount; ++pad) {
        // A Classic one shot can finish at the full downward bend after the finger leaves it.
        const double tune = expressive && padMode(low, pad) == PadMode::oneShot ? -48. : padTune(low, pad);
        const double step = readSpeed(padEngine(low, pad), tune, padSpeed(low, pad)).step;
        const double reading = step > 0 ? std::min(kPreviewSeconds / step, kLongestTail) : 0.0;
        tail = std::max(tail, reading + high[padParam(pad, PadField::release)] / 1000.0);
    }
    return tail + .01;
}

void Processor::setParams(const Params& params) {
    const auto now = currentParams();
    for (const auto& s : kParams) {
        if (params[s.id] == now[s.id])
            continue;
        if (auto* parameter = state.getParameter(hba::host::toJuce(s.key))) {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(parameter->convertTo0to1(params[s.id]));
            parameter->endChangeGesture();
        }
    }
}

Processor::HistorySnapshot Processor::snapshot() const {
    HistorySnapshot s;
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (const auto* parameter = state.getParameter(hba::host::toJuce(kParams[i].key)))
            s.params[i] = parameter->convertFrom0to1(parameter->getValue());
    s.curves = curves.all();
    s.routes = modulation.routes();
    s.macroNames = modulation.macroNames();
    s.depths = heldDepths();
    s.presetName = presets.currentName();
    s.kit = kit.get();
    return s;
}

Session Processor::session() const {
    const auto tree = state.state.getChildWithName(kBrowse);
    Session s;
    if (!tree.isValid())
        return s;
    s.location = tree.getProperty("folder").toString();
    s.mapId = tree.getProperty("mapId").toString();
    s.pin = tree.getProperty("pin").toString();
    s.query = tree.getProperty("filter").toString();
    s.match = static_cast<Match>(static_cast<int>(tree.getProperty("focus", 0)));
    s.zoom = static_cast<float>(static_cast<double>(tree.getProperty("zoom", 1.0)));
    s.x = static_cast<float>(static_cast<double>(tree.getProperty("x", 0.0)));
    s.y = static_cast<float>(static_cast<double>(tree.getProperty("y", 0.0)));
    s.families =
        static_cast<std::uint32_t>(static_cast<int>(tree.getProperty("families", static_cast<int>(kAllFamilies))));
    s.starredOnly = tree.getProperty("starredOnly", false);
    s.sort = static_cast<Sort>(static_cast<int>(tree.getProperty("sort", 0)));
    return valid(s) ? s : Session{};
}

void Processor::setSession(const Session& next) {
    // A queued host recall owns the session until the message thread takes it.
    const auto was = session();
    if (restore.load() || next == was)
        return;
    auto tree = state.state.getOrCreateChildWithName(kBrowse, nullptr);
    tree.setProperty("folder", next.location, nullptr);
    tree.setProperty("mapId", next.mapId, nullptr);
    tree.setProperty("pin", next.pin, nullptr);
    tree.setProperty("filter", next.query, nullptr);
    tree.setProperty("focus", static_cast<int>(next.match), nullptr);
    tree.setProperty("zoom", static_cast<double>(next.zoom), nullptr);
    tree.setProperty("x", static_cast<double>(next.x), nullptr);
    tree.setProperty("y", static_cast<double>(next.y), nullptr);
    tree.setProperty("families", static_cast<int>(next.families), nullptr);
    tree.setProperty("starredOnly", next.starredOnly, nullptr);
    tree.setProperty("sort", static_cast<int>(next.sort), nullptr);
    // Where the map looks, the search, the filters, the order and the match are kept with the session but change no
    // sound, so only the pin and the map mark the host's project changed.
    if (next.pin != was.pin || next.location != was.location || next.mapId != was.mapId)
        updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
}

// Whether the beat is armed belongs to the session, not to the kit: presets and A/B leave it alone.
static const juce::Identifier kArmed{"armed"};

void Processor::getStateInformation(juce::MemoryBlock& data) {
    auto session = state.copyState();
    if (sampler.running())
        session.setProperty(kArmed, true, nullptr);
    writeSession(session, data);
}

bool Processor::restoreSession(const void* data, int bytes) {
    // A session starts from the defaults: whatever it does not carry reads as its default.
    auto session = readSession(data, bytes);
    if (!session.isValid() || !KitStore::read(session)) {
        failure = "Could not read this Kindred session. The current kit is unchanged.";
        return false;
    }
    const bool armed = session.getProperty(kArmed, false);
    session.removeProperty(kArmed, nullptr);
    state.replaceState(session);
    learn_.restore(session);
    curves.reloadFromState();
    modulation.reloadFromState();
    presets.reloadFromState();
    kit.reloadFromState();
    history = {}; // undo and A/B belong to the session that was replaced
    failure.clear();
    engine.clear();
    sampler.clear();
    sampler.arm(armed);
    restore.store(true);
    triggerAsyncUpdate();
    return true;
}

Browser& Processor::browser() {
    const bool recalled = restore.exchange(false);
    const bool first = !instance;
    if (first)
        instance = std::make_unique<Browser>(*this, folder);
    if (first || recalled)
        instance->restore();
    return *instance;
}
void Processor::handleAsyncUpdate() {
    const bool recalled = restore.exchange(false);
    const bool rebuilt = rebuild.exchange(false);
    if (!instance) {
        // A host may play the kit with no editor, a freshly inserted instrument included.
        const auto sounds = [this] {
            return std::ranges::any_of(kit.get().pads, [](const auto& pad) { return !pad.sha256.empty(); });
        };
        if ((recalled && (session().location.isNotEmpty() || session().mapId.isNotEmpty() || sounds())) ||
            (prepared() && Browser::starter().isDirectory()))
            (void)browser();
        return;
    }
    if (recalled)
        instance->restore();
    else if (rebuilt && prepared())
        instance->prepare();
    if (const auto asked = sampler.takeAnalysisAsks())
        instance->analyse(asked);
}
juce::AudioProcessorEditor* Processor::createEditor() { return new PluginEditor(*this); }
} // namespace kd

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new kd::Processor(); }
