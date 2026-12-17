// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Processor.h"
#include "Browser.h"
#include "KitFile.h"
#include <hba/host/host_transport.h>
#include <algorithm>
#include <cmath>

namespace kd {
namespace {
constexpr double kLongestTail = 600;

juce::AudioParameterFloat& addLevel(juce::AudioProcessor& processor) {
    juce::NormalisableRange<float> range(-60.f, 0.f, .1f);
    range.setSkewForCentre(-18.f);
    auto* param = new juce::AudioParameterFloat(
        {"level", 1}, "Audition", range, -9.f,
        juce::AudioParameterFloatAttributes()
            .withLabel("dB")
            .withStringFromValueFunction(
                [](float value, int) { return value <= -60.f ? juce::String("Mute") : juce::String(value, 1); })
            .withValueFromStringFunction([](const juce::String& text) {
                return text.trim().equalsIgnoreCase("Mute") ? -60.f : text.getFloatValue();
            }));
    processor.addParameter(param);
    return *param;
}

bool valid(const Session& s) {
    return (s.mapId.isEmpty() ||
            (s.mapId.length() == 32 && s.mapId.containsOnly("0123456789abcdef") && s.location.isEmpty())) &&
           (s.location.isEmpty() || juce::File::isAbsolutePath(s.location)) && s.location.length() <= 8192 &&
           s.pin.length() <= 8192 && s.query.length() <= 256 && s.match >= Match::overall &&
           s.match <= Match::instrument && s.zoom >= 1 && s.zoom <= 64 && std::abs(s.x) <= 1 && std::abs(s.y) <= 1 &&
           s.width >= 0 && s.height >= 0 && s.width <= 4096 && s.height <= 4096;
}
} // namespace

Processor::Processor(juce::File cache)
    : AudioProcessor(BusesProperties().withOutput("Audition", juce::AudioChannelSet::stereo(), true)),
      level(addLevel(*this)), folder(std::move(cache)) {
    publish(Params{});
}
Processor::~Processor() { cancelPendingUpdate(); }

bool Processor::isBusesLayoutSupported(const BusesLayout& buses) const {
    return buses.getMainInputChannelSet().isDisabled() &&
           buses.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void Processor::prepareToPlay(double rate, int) {
    engine.prepare(rate);
    sampler.prepare(rate);
    ready.store(true);
    triggerAsyncUpdate();
}
void Processor::releaseResources() {
    ready.store(false);
    // Keep the prepared banks for hosts which restart at the same rate.
    engine.suspend();
    sampler.suspend();
}

void Processor::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals denormals;
    const int frames = audio.getNumSamples();
    if (audio.getNumChannels() < 2 || !prepared()) {
        audio.clear();
        midi.clear();
        return;
    }
    const auto gain = juce::Decibels::decibelsToGain(level.get(), -60.f);
    const bool kit = kitMidi.load();
    struct {
        double bpm = 0, ppq = 0;
        bool playing = false;
    } transport;
    (void)hba::host::readHostTransport(getPlayHead(), transport);
    engine.begin(isNonRealtime());
    Params params;
    for (std::size_t i = 0; i < params.values.size(); ++i)
        params.values[i] = values[i].load(std::memory_order_relaxed);
    sampler.begin(params, isNonRealtime(), {transport.bpm, transport.ppq, transport.playing});
    int offset = 0;
    auto play = [&](int to) {
        if (to > offset) {
            engine.process(audio.getWritePointer(0, offset), audio.getWritePointer(1, offset), to - offset, gain);
            sampler.addTo(audio.getWritePointer(0, offset), audio.getWritePointer(1, offset), to - offset, gain);
            offset = to;
        }
    };
    for (const auto event : midi) {
        if (event.numBytes != 3)
            continue;
        const int code = event.data[0] & 0xf0, key = event.data[1];
        if (kit && (code == 0x90 || code == 0x80)) {
            const auto note = std::find(kPadNotes.begin(), kPadNotes.end(), key);
            if (note == kPadNotes.end())
                continue;
            play(std::clamp(event.samplePosition, offset, frames));
            const auto i = static_cast<std::size_t>(note - kPadNotes.begin());
            if (code == 0x80 || event.data[2] == 0)
                sampler.noteOff(i);
            else
                sampler.noteOn(i, static_cast<float>(event.data[2]) / 127.f);
        } else if (code == 0x90 && key >= 36 && key < 36 + kBankSize && event.data[2] > 0) {
            play(std::clamp(event.samplePosition, offset, frames));
            (void)engine.triggerSlot(engine.bankGeneration(), key - 36, true);
        } else if (code == 0xb0 && (key == 120 || key == 123)) {
            play(std::clamp(event.samplePosition, offset, frames));
            engine.stop();
            sampler.panic();
        }
    }
    play(frames);
    midi.clear();
    telemetry.publish(sampler.report());
}

// An audition plays to its end; a pad's sound, read at its pace, then releases. A head that does not move holds a
// one shot only while its key is down, so its tail is its release. A very slow head is held to ten minutes, as long
// as a print may be.
double Processor::getTailLengthSeconds() const {
    const auto p = played();
    double tail = kPreviewSeconds;
    for (int pad = 0; pad < kPadCount; ++pad) {
        const double step = readSpeed(padEngine(p, pad), padTune(p, pad), padSpeed(p, pad)).step;
        const double reading = step > 0 ? std::min(kPreviewSeconds / step, kLongestTail) : 0.0;
        tail = std::max(tail, reading + p[padParam(pad, PadField::release)] / 1000.0);
    }
    return tail + .01;
}
void Processor::publish(const Params& params) {
    for (std::size_t i = 0; i < values.size(); ++i)
        values[i].store(params.values[i], std::memory_order_relaxed);
}
Params Processor::played() const {
    Params params;
    for (std::size_t i = 0; i < values.size(); ++i)
        params.values[i] = values[i].load(std::memory_order_relaxed);
    return params;
}

Session Processor::session() const {
    std::lock_guard lock(stateLock);
    return state;
}
juce::String Processor::error() const {
    std::lock_guard lock(stateLock);
    return failure;
}
void Processor::clearError() {
    std::lock_guard lock(stateLock);
    failure.clear();
}
void Processor::setSession(Session next) {
    bool changed = false;
    {
        std::lock_guard lock(stateLock);
        // A queued host recall owns the session until the message thread consumes it.
        if (restore.load())
            return;
        changed = state.kit != next.kit || state.kitMidi != next.kitMidi || state.mapId != next.mapId ||
                  state.pin != next.pin || state.query != next.query || state.match != next.match ||
                  state.location != next.location;
        changed = changed || state.families != next.families || state.starredOnly != next.starredOnly ||
                  state.sort != next.sort;
        kitMidi.store(next.kitMidi);
        publish(next.kit.params);
        state = std::move(next);
    }
    if (changed)
        updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
}

void Processor::getStateInformation(juce::MemoryBlock& data) {
    const auto s = session();
    juce::XmlElement xml("Kindred");
    xml.setAttribute("format", 2);
    xml.setAttribute("folder", s.location);
    xml.setAttribute("mapId", s.mapId);
    xml.setAttribute("pin", s.pin);
    xml.setAttribute("filter", s.query);
    xml.setAttribute("nearby", s.nearby);
    xml.setAttribute("focus", static_cast<int>(s.match));
    xml.setAttribute("zoom", static_cast<double>(s.zoom));
    xml.setAttribute("x", static_cast<double>(s.x));
    xml.setAttribute("y", static_cast<double>(s.y));
    xml.setAttribute("width", s.width);
    xml.setAttribute("height", s.height);
    xml.setAttribute("reduceMotion", s.reduceMotion);
    xml.setAttribute("highContrast", s.highContrast);
    xml.setAttribute("gain", static_cast<double>(level.get()));
    xml.setAttribute("kitMidi", s.kitMidi);
    xml.setAttribute("families", static_cast<int>(s.families));
    xml.setAttribute("starredOnly", s.starredOnly);
    xml.setAttribute("sort", static_cast<int>(s.sort));
    if (s.kit != KitState{})
        xml.setAttribute("kit", juce::String::fromUTF8(kit::write(s.kit, true).c_str()));
    copyXmlToBinary(xml, data);
}

void Processor::setStateInformation(const void* data, int bytes) {
    auto fail = [&] {
        std::lock_guard lock(stateLock);
        failure = "Could not read this Kindred session. The current map is unchanged.";
    };
    if (data == nullptr || bytes < 8 || bytes > 131072)
        return fail();
    const auto xml = getXmlFromBinary(data, bytes);
    if (!xml || !xml->hasTagName("Kindred") || xml->getIntAttribute("format") != 2)
        return fail();
    Session s;
    s.kitMidi = xml->getBoolAttribute("kitMidi");
    s.location = xml->getStringAttribute("folder");
    s.mapId = xml->getStringAttribute("mapId");
    s.pin = xml->getStringAttribute("pin");
    s.query = xml->getStringAttribute("filter");
    s.nearby = xml->getBoolAttribute("nearby");
    s.match = static_cast<Match>(xml->getIntAttribute("focus", -1));
    s.zoom = static_cast<float>(xml->getDoubleAttribute("zoom"));
    s.x = static_cast<float>(xml->getDoubleAttribute("x"));
    s.y = static_cast<float>(xml->getDoubleAttribute("y"));
    s.width = xml->getIntAttribute("width");
    s.height = xml->getIntAttribute("height");
    s.reduceMotion = xml->getBoolAttribute("reduceMotion");
    s.highContrast = xml->getBoolAttribute("highContrast");
    s.families = static_cast<std::uint32_t>(xml->getIntAttribute("families", static_cast<int>(kAllFamilies)));
    s.starredOnly = xml->getBoolAttribute("starredOnly");
    s.sort = static_cast<Sort>(xml->getIntAttribute("sort"));
    if ((s.families & ~kAllFamilies) != 0 || s.families == 0 || s.sort < Sort::map || s.sort > Sort::length)
        return fail();
    const auto db = static_cast<float>(xml->getDoubleAttribute("gain", 1));
    const bool kitRead = !xml->hasAttribute("kit") || kit::read(xml->getStringAttribute("kit").toStdString(), s.kit);
    if (!kitRead || !valid(s) || !std::isfinite(db) || db < -60.f || db > 0.f)
        return fail();
    {
        std::lock_guard lock(stateLock);
        kitMidi.store(s.kitMidi);
        publish(s.kit.params);
        state = std::move(s);
        restore.store(true);
        failure.clear();
    }
    level.setValueNotifyingHost(level.convertTo0to1(db));
    engine.clear();
    sampler.clear();
    triggerAsyncUpdate();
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
    if (!instance) {
        // A host may trigger the pin with no editor, including a freshly inserted instrument.
        if ((recalled && (session().location.isNotEmpty() || session().mapId.isNotEmpty())) ||
            (prepared() && Browser::starter().isDirectory()))
            (void)browser();
        return;
    }
    if (recalled)
        instance->restore();
    else if (prepared())
        instance->prepare();
}
// The studio kit's editor replaces the browser's own at integration.
juce::AudioProcessorEditor* Processor::createEditor() { return new juce::GenericAudioProcessorEditor(*this); }
} // namespace kd

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new kd::Processor(); }
