// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Processor.h"
#include "Browser.h"
#include "Editor.h"
#include <algorithm>
#include <cmath>

namespace kd {
namespace {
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

constexpr std::array<std::pair<const char*, float Pad::*>, 8> fields{{{"level", &Pad::level},
                                                                      {"pan", &Pad::pan},
                                                                      {"tune", &Pad::tune},
                                                                      {"attack", &Pad::attack},
                                                                      {"hold", &Pad::hold},
                                                                      {"decay", &Pad::decay},
                                                                      {"sustain", &Pad::sustain},
                                                                      {"release", &Pad::release}}};
void saveKit(juce::XmlElement& xml, const KitState& k) {
    if (k == KitState{})
        return;
    auto& kit = *xml.createNewChildElement("Kit");
    kit.setAttribute("open", k.open);
    kit.setAttribute("editVersion", 2);
    kit.setAttribute("matchHits", k.mix.matchHits);
    kit.setAttribute("body", static_cast<double>(k.mix.bus[0]));
    kit.setAttribute("air", static_cast<double>(k.mix.bus[1]));
    for (std::size_t i = 0; i < kPads; ++i) {
        auto& node = *kit.createNewChildElement("Pad");
        const auto& p = k.mix.pads[i];
        node.setAttribute("sha256", k.hashes[i]);
        if (k.references[i].isNotEmpty())
            node.setAttribute("reference", k.references[i]);
        node.setAttribute("locked", k.locked[i]);
        node.setAttribute("mode", static_cast<int>(p.mode));
        node.setAttribute("bus", p.bus);
        node.setAttribute("independent", p.independent);
        node.setAttribute("fadeShot", p.fadeShot);
        node.setAttribute("duration", static_cast<double>(p.duration));
        node.setAttribute("start", p.region.start);
        node.setAttribute("end", p.region.end);
        node.setAttribute("loopIn", p.region.loopIn);
        node.setAttribute("loopOut", p.region.loopOut);
        node.setAttribute("smooth", static_cast<double>(p.region.smoothMs));
        node.setAttribute("custom", p.custom);
        node.setAttribute("sustainPoint", static_cast<int>(p.shape.sustain));
        for (std::size_t j = 0; j < p.shape.count; ++j) {
            auto& point = *node.createNewChildElement("Segment");
            const auto& seg = p.shape.points[j];
            point.setAttribute("ms", static_cast<double>(seg.ms));
            point.setAttribute("level", static_cast<double>(seg.level));
            point.setAttribute("bend", static_cast<double>(seg.bend));
        }
        for (const auto& [key, member] : fields)
            node.setAttribute(key, static_cast<double>(p.*member));
    }
}
bool loadKit(const juce::XmlElement& xml, KitState& k) {
    const auto* kit = xml.getChildByName("Kit");
    if (!kit)
        return true;
    if (kit->getNumChildElements() != static_cast<int>(kPads))
        return false;
    const bool legacy = !kit->hasAttribute("editVersion");
    if (!legacy && kit->getIntAttribute("editVersion") != 2)
        return false;
    k.open = kit->getBoolAttribute("open");
    // Sessions created before Preview 08 keep their original pad levels.
    k.mix.matchHits = kit->getBoolAttribute("matchHits", false);
    k.mix.bus[0] = static_cast<float>(kit->getDoubleAttribute("body", -1));
    k.mix.bus[1] = static_cast<float>(kit->getDoubleAttribute("air", -1));
    for (std::size_t i = 0; i < kPads; ++i) {
        const auto& node = *kit->getChildElement(static_cast<int>(i));
        if (!node.hasTagName("Pad") || !node.hasAttribute("sha256"))
            return false;
        auto& hash = k.hashes[i];
        hash = node.getStringAttribute("sha256");
        auto& ref = k.references[i];
        ref = node.getStringAttribute("reference");
        const auto key = [](const juce::String& text) {
            return text.length() == 64 && text.containsOnly("0123456789abcdef");
        };
        if ((hash.isNotEmpty() && !key(hash)) || (ref.isNotEmpty() && (hash.isEmpty() || !key(ref))))
            return false;
        k.locked[i] = node.getBoolAttribute("locked");
        auto& p = k.mix.pads[i];
        p.independent = p.fadeShot = false;
        if (!legacy) {
            p.independent = node.getBoolAttribute("independent");
            p.fadeShot = node.getBoolAttribute("fadeShot");
            p.duration = static_cast<float>(node.getDoubleAttribute("duration", -1));
            p.region = {node.getDoubleAttribute("start", -1), node.getDoubleAttribute("end", -1),
                        node.getDoubleAttribute("loopIn", -1), node.getDoubleAttribute("loopOut", -1),
                        static_cast<float>(node.getDoubleAttribute("smooth", -1))};
            p.custom = node.getBoolAttribute("custom");
            auto& shape = p.shape;
            shape.count = static_cast<std::size_t>(node.getNumChildElements());
            shape.sustain = static_cast<std::size_t>(node.getIntAttribute("sustainPoint"));
            if (shape.count > AmpShape::capacity)
                return false;
            for (std::size_t j = 0; j < shape.count; ++j) {
                const auto& point = *node.getChildElement(static_cast<int>(j));
                if (!point.hasTagName("Segment"))
                    return false;
                shape.points[j] = {static_cast<float>(point.getDoubleAttribute("ms", -1)),
                                   static_cast<float>(point.getDoubleAttribute("level", -1)),
                                   static_cast<float>(point.getDoubleAttribute("bend", -2))};
            }
            if ((shape.count || shape.sustain || p.custom) && !shape.valid())
                return false;
        }
        p.mode = static_cast<Mode>(node.getIntAttribute("mode", -1));
        p.bus = node.getIntAttribute("bus", -1);
        for (const auto& [key, member] : fields)
            p.*member = static_cast<float>(node.getDoubleAttribute(key, -100));
    }
    return validMix(k.mix);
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
      level(addLevel(*this)), folder(std::move(cache)) {}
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
    engine.begin(isNonRealtime());
    sampler.begin(isNonRealtime()                         ? EditPlayback::offline
                  : wrapperType == wrapperType_Standalone ? EditPlayback::standalone
                                                          : EditPlayback::hosted);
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
            const auto note = std::find(notes.begin(), notes.end(), key);
            if (note == notes.end())
                continue;
            play(std::clamp(event.samplePosition, offset, frames));
            const auto i = static_cast<std::size_t>(note - notes.begin());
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
        state = std::move(next);
    }
    if (changed)
        updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
}

void Processor::getStateInformation(juce::MemoryBlock& data) {
    const auto s = session();
    juce::XmlElement xml("Kindred");
    xml.setAttribute("format", 1);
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
    saveKit(xml, s.kit);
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
    if (!xml || !xml->hasTagName("Kindred") || xml->getIntAttribute("format") != 1)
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
    if (!loadKit(*xml, s.kit) || !valid(s) || !std::isfinite(db) || db < -60.f || db > 0.f)
        return fail();
    {
        std::lock_guard lock(stateLock);
        kitMidi.store(s.kitMidi);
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
juce::AudioProcessorEditor* Processor::createEditor() { return new Editor(*this); }
} // namespace kd

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new kd::Processor(); }
