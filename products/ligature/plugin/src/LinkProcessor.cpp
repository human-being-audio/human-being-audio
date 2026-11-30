// SPDX-License-Identifier: AGPL-3.0-or-later
#include "LinkProcessor.h"

#include "LinkEditor.h"

#include <algorithm>
#include <cmath>

namespace lg {

namespace {
constexpr const char* kRoleId = "role";
constexpr const char* kGroupId = "linkGroup";
constexpr const char* kChannelId = "midiChannel";
constexpr const char* kAuditionId = "audition";
constexpr const char* kLevelId = "level";
const juce::Identifier kFormatProp{"format"};
const juce::Identifier kSongProp{"song"};
constexpr int kLinkStateFormat = 1;
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout LinkProcessor::makeLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{kRoleId, 1}, "Part",
                                                            juce::StringArray{"Chords", "Bass", "Melody", "Arp"}, 0));
    layout.add(
        std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{kGroupId, 1}, "Link Group",
                                                     juce::StringArray{"Group A", "Group B", "Group C", "Group D"}, 0));
    layout.add(std::make_unique<juce::AudioParameterInt>(juce::ParameterID{kChannelId, 1}, "MIDI Channel", 1, 16, 1));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{kAuditionId, 1}, "Keys Monitor", false));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{kLevelId, 1}, "Level",
                                                           juce::NormalisableRange<float>{0.0f, 1.0f}, 0.8f));
    return layout;
}

LinkProcessor::LinkProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "LigatureLink", makeLayout()), instanceId_(LinkHub::makeInstanceId()) {
    roleParam_ = state.getRawParameterValue(kRoleId);
    groupParam_ = state.getRawParameterValue(kGroupId);
    channelParam_ = state.getRawParameterValue(kChannelId);
    auditionParam_ = state.getRawParameterValue(kAuditionId);
    levelParam_ = state.getRawParameterValue(kLevelId);

    // Smart Auto-Assign: claim the next unused part (Chords -> Bass -> Melody -> Arp) in Group A on fresh load.
    const int autoRole = LinkHub::instance().claimNextFreeRole(0, instanceId_);
    setParam(kRoleId, static_cast<float>(autoRole));

    document_.load(defaultSong(), false);
    publishSong();
    serviceMessageThread();
    startTimerHz(20);
}

LinkProcessor::~LinkProcessor() {
    stopTimer();
    LinkHub::instance().releaseSatelliteAllGroups(instanceId_);
}

void LinkProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sampleRate_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
    engine_.prepare(sampleRate_, samplesPerBlock);
}

bool LinkProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono() || out.isDisabled();
}

void LinkProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    Transport transport;
    transport.bpm = document_.song().bpm;
    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition()) {
            transport.bpm = position->getBpm().orFallback(transport.bpm);
            transport.ppq = position->getPpqPosition().orFallback(0.0);
            transport.playing = position->getIsPlaying();
        }

    const int group =
        std::clamp(static_cast<int>(std::lround(groupParam_->load(std::memory_order_relaxed))), 0, kLinkGroupCount - 1);
    const int outRole =
        std::clamp(static_cast<int>(std::lround(roleParam_->load(std::memory_order_relaxed))), 0, kRoleCount - 1);
    const int midiCh = std::clamp(static_cast<int>(std::lround(channelParam_->load(std::memory_order_relaxed))), 1, 16);
    const bool aud = auditionParam_->load(std::memory_order_relaxed) >= 0.5f;
    const float gain = levelParam_->load(std::memory_order_relaxed);

    Performance perf;
    if (LinkHub::instance().pullPerformance(group, perf))
        engine_.follow(perf);

    midi.clear();

    EngineParams ep;
    ep.landBars = 4;
    ep.audition = aud;
    ep.auditionGain = gain;
    ep.beat = false;
    ep.outputRole = outRole;
    ep.studioVoices = false;

    const int numChannels = buffer.getNumChannels();
    const bool pureMidiHost = numChannels < 1 || wrapperType == wrapperType_AudioUnit;
    if (pureMidiHost)
        buffer.clear();
    float* left = pureMidiHost ? nullptr : buffer.getWritePointer(0);
    float* right = pureMidiHost ? nullptr : (numChannels > 1 ? buffer.getWritePointer(1) : buffer.getWritePointer(0));
    engine_.process(ep, transport, out_, left, right, numSamples);
    if (left != nullptr && left == right)
        buffer.applyGain(0, 0, numSamples, 0.5f);

    const std::uint8_t chNibble = static_cast<std::uint8_t>((midiCh - 1) & 0x0F);
    for (int i = 0; i < out_.count; ++i) {
        auto ev = out_.events[static_cast<std::size_t>(i)];
        if (ev.size > 0 && ev.size <= 3) {
            const std::uint8_t status = ev.data[0] & 0xF0u;
            if (status >= 0x80u && status <= 0xE0u)
                ev.data[0] = static_cast<std::uint8_t>(status | chNibble);
            midi.addEvent(ev.data.data(), ev.size, std::clamp(ev.sampleOffset, 0, numSamples - 1));
        }
    }

    const auto tele = engine_.telemetry();
    telemetry_.publish(tele);
    lastBpm_.store(tele.bpm, std::memory_order_relaxed);
}

void LinkProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    buffer.clear();
    engine_.releaseAll(out_);
    for (int i = 0; i < out_.count; ++i) {
        const auto& ev = out_.events[static_cast<std::size_t>(i)];
        if (ev.size > 0 && ev.size <= 3)
            midi.addEvent(ev.data.data(), ev.size, 0);
    }
}

juce::AudioProcessorEditor* LinkProcessor::createEditor() { return new LinkPluginEditor(*this); }

void LinkProcessor::publishSong() {
    compileSong(document_.song(), engine_.songBuffer().write(), document_.revision());
    engine_.songBuffer().publish();
}

void LinkProcessor::setParam(const char* id, float val) {
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(val));
}

float LinkProcessor::getParam(const char* id, float fallback) const {
    if (auto* p = state.getParameter(id))
        return p->convertFrom0to1(p->getValue());
    return fallback;
}

int LinkProcessor::role() const {
    return std::clamp(static_cast<int>(std::lround(getParam(kRoleId, 0.0f))), 0, kRoleCount - 1);
}

void LinkProcessor::setRole(int r) {
    const int clamped = std::clamp(r, 0, kRoleCount - 1);
    setParam(kRoleId, static_cast<float>(clamped));
    LinkHub::instance().satelliteHeartbeat(linkGroup(), clamped, instanceId_);
}

int LinkProcessor::linkGroup() const {
    return std::clamp(static_cast<int>(std::lround(getParam(kGroupId, 0.0f))), 0, kLinkGroupCount - 1);
}

void LinkProcessor::setLinkGroup(int group) {
    const int next = std::clamp(group, 0, kLinkGroupCount - 1);
    const int prev = linkGroup();
    if (next == prev)
        return;
    auto& hub = LinkHub::instance();
    hub.releaseSatellite(prev, instanceId_);
    setParam(kGroupId, static_cast<float>(next));
    lastLinkGroup_ = next;
    seenSongGeneration_ = 0;
    hub.satelliteHeartbeat(next, role(), instanceId_);
    serviceMessageThread();
}

int LinkProcessor::midiOutChannel() const {
    return std::clamp(static_cast<int>(std::lround(getParam(kChannelId, 1.0f))), 1, 16);
}

void LinkProcessor::setMidiOutChannel(int ch) { setParam(kChannelId, static_cast<float>(std::clamp(ch, 1, 16))); }

bool LinkProcessor::audition() const { return getParam(kAuditionId, 0.0f) >= 0.5f; }

void LinkProcessor::setAudition(bool on) { setParam(kAuditionId, on ? 1.0f : 0.0f); }

bool LinkProcessor::leaderFound() const { return LinkHub::instance().hasLeader(linkGroup()); }

std::string LinkProcessor::leaderSongName() const { return LinkHub::instance().groupStatus(linkGroup()).songName; }

int LinkProcessor::linkedSatelliteCount() const {
    return LinkHub::instance().groupStatus(linkGroup()).activeSatellites;
}

void LinkProcessor::sendRemote(const RemoteCommand& cmd) { LinkHub::instance().pushRemote(linkGroup(), cmd); }

void LinkProcessor::serviceMessageThread() {
    auto& hub = LinkHub::instance();
    const int group = linkGroup();
    if (group != lastLinkGroup_) {
        hub.releaseSatellite(lastLinkGroup_, instanceId_);
        lastLinkGroup_ = group;
        seenSongGeneration_ = 0;
    }
    hub.satelliteHeartbeat(group, role(), instanceId_);
    if (const auto json = hub.songIfNewer(group, seenSongGeneration_)) {
        if (auto song = link::decodeSong(*json)) {
            document_.mirror(*song);
            publishSong();
            state.state.setProperty(kSongProp, juce::String::fromUTF8(json->c_str()), nullptr);
        }
    }
}

void LinkProcessor::getStateInformation(juce::MemoryBlock& destination) {
    juce::ValueTree copy = state.copyState();
    copy.setProperty(kFormatProp, kLinkStateFormat, nullptr);
    if (const auto xml = copy.createXml())
        copyXmlToBinary(*xml, destination);
}

void LinkProcessor::setStateInformation(const void* data, int size) {
    const auto xml = getXmlFromBinary(data, size);
    if (xml != nullptr && xml->hasTagName(state.state.getType()) &&
        xml->getIntAttribute(kFormatProp.toString(), 0) >= kLinkStateFormat) {
        state.replaceState(juce::ValueTree::fromXml(*xml));
        if (auto song = parseSong(state.state.getProperty(kSongProp).toString().toStdString())) {
            document_.mirror(*song);
            publishSong();
        }
    }
    seenSongGeneration_ = 0;
    lastLinkGroup_ = linkGroup();
    serviceMessageThread();
}

} // namespace lg
