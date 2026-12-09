// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginProcessor.h"

#include "PluginEditor.h"
#include "lg/palette.h"
#include "lg/renamed.h"

#include <hba/host/preset_bank.h>

#include <algorithm>
#include <cmath>

namespace lg {

namespace {
const juce::Identifier kFormatProp{"format"};
const juce::Identifier kSongProp{"song"};
constexpr int kStateFormat = 2;
constexpr const char* kDefaultPreset = "Neon Pivot";

// Incoming notes C-1..B-1 perform: C-1..D#-1 launch sections A-D, E-1..G-1 tap bridges 1-4, G#-1..B-1 hold them.
constexpr int kLaunchBase = 0, kFireBase = 4, kHoldBase = 8, kControlTop = 11;
constexpr int kKeyChordLow = 60, kKeyChordHigh = 83;
} // namespace

PluginProcessor::PluginProcessor()
    : AudioProcessor(busesProperties()), state(*this, nullptr, "Ligature", makeParameterLayout()), values_(state),
      instanceId_(LinkHub::makeInstanceId()) {
    bypassMidi_.ensureSize(4096);
    const int index = presets.indexOf(kDefaultPreset);
    document_.load(index >= 0 ? presets.all()[static_cast<std::size_t>(index)] : defaultSong(), false);
    state.state.setProperty(kPresetNameProp, toJuce(document_.song().name), nullptr);
    songChanged();
    startTimerHz(20);
}

// The built-in sound's output and, except in the Audio Unit, a sidechain input the kick listener reads. The Audio Unit
// is a MIDI FX (Logic's MIDI FX slot has no audio input), and a bus it cannot be given fails auval's channel check.
juce::AudioProcessor::BusesProperties PluginProcessor::busesProperties() {
    auto buses = BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true);
    if (juce::PluginHostType::getPluginLoadedAs() != wrapperType_AudioUnit)
        buses = buses.withInput("Sidechain", juce::AudioChannelSet::stereo(), false);
    return buses;
}

PluginProcessor::~PluginProcessor() {
    stopTimer();
    auto& hub = LinkHub::instance();
    hub.releaseLeaderAllGroups(instanceId_);
    hub.releaseSatelliteAllGroups(instanceId_);
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sampleRate_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
    cpuLoad.prepare(sampleRate_);
#if LG_HAS_STUDIO_VOICES
    engine_.setVoiceRenderer(nullptr);
    voices_.prepare(sampleRate_, samplesPerBlock);
    engine_.setVoiceRenderer(&voices_);
#endif
    engine_.prepare(sampleRate_, samplesPerBlock);
    lastScene_.store(values_.snapshot().choice(ParamId::scene), std::memory_order_relaxed);
}

// The MIDI ends with its note-offs; only the built-in sound rings on. Switching source silences the old one, and until
// prepareToPlay() installs the studio voices the Keys synth plays in their place.
double PluginProcessor::getTailLengthSeconds() const {
    const auto params = values_.snapshot();
    if (!params.on(ParamId::audition))
        return 0.0;
#if LG_HAS_STUDIO_VOICES
    if (params.choice(ParamId::voices) == 1)
        return std::max(voices_.tailSeconds(), Engine::sketchTailSeconds());
#endif
    return Engine::sketchTailSeconds();
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& in = layouts.getMainInputChannelSet();
    const bool inOk = in.isDisabled() || in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
    const auto& out = layouts.getMainOutputChannelSet();
    const bool outOk =
        out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono() || out.isDisabled();
    return inOk && outOk;
}

// MIDI input. `perform` is false while bypassed: held notes are still tracked for the played-chord name, but nothing
// reaches the engine. A follower takes no launches or new key chords (its leader decides), yet it always lets go.
void PluginProcessor::handleInput(const juce::MidiBuffer& midi, int numSamples, bool perform, bool leading) {
    const auto params = values_.snapshot();
    const bool keyChords = params.on(ParamId::keyChords);
    const bool act = perform && leading;
    bool chordChanged = false;
    for (const auto metadata : midi) {
        if (metadata.numBytes > 3)
            continue;
        const auto msg = metadata.getMessage();
        const int offset = std::clamp(metadata.samplePosition, 0, std::max(0, numSamples - 1));
        if (msg.isNoteOn()) {
            const int note = msg.getNoteNumber();
            if (note <= kControlTop) {
                if (!act)
                    continue;
                if (note < kFireBase)
                    engine_.command({CommandKind::launch, static_cast<std::int16_t>(note - kLaunchBase)});
                else if (note < kHoldBase)
                    engine_.command({CommandKind::fire, static_cast<std::int16_t>(note - kFireBase)});
                else
                    engine_.command({CommandKind::hold, static_cast<std::int16_t>(note - kHoldBase)});
            } else if (keyChords && note >= kKeyChordLow && note <= kKeyChordHigh &&
                       !recordingRiff_.load(std::memory_order_relaxed)) {
                if (act)
                    engine_.inputNote(note, msg.getVelocity(), true, offset);
            } else {
                heldInput_.set(static_cast<std::size_t>(note));
                chordChanged = true;
                if (recordingRiff_.load(std::memory_order_relaxed) && perform) {
                    const auto scope = riffFifo_.write(1);
                    if (scope.blockSize1 > 0) {
                        const auto t = engine_.telemetry();
                        riffRing_[static_cast<std::size_t>(scope.startIndex1)] = {
                            t.stepInItem, static_cast<std::uint8_t>(note), true};
                    }
                }
            }
        } else if (msg.isNoteOff()) {
            const int note = msg.getNoteNumber();
            if (note >= kHoldBase && note <= kControlTop) {
                if (act)
                    engine_.command({CommandKind::release, 0});
            } else {
                // Whatever One-key chords or the instance's role is now, a key chord it started must stop.
                if (perform && note >= kKeyChordLow && note <= kKeyChordHigh)
                    engine_.inputNote(note, 0, false, offset);
                heldInput_.reset(static_cast<std::size_t>(note));
                if (recordingRiff_.load(std::memory_order_relaxed) && perform) {
                    const auto scope = riffFifo_.write(1);
                    if (scope.blockSize1 > 0) {
                        const auto t = engine_.telemetry();
                        riffRing_[static_cast<std::size_t>(scope.startIndex1)] = {
                            t.stepInItem, static_cast<std::uint8_t>(note), false};
                    }
                }
            }
        } else if (msg.isAllNotesOff() || msg.isAllSoundOff()) {
            if (perform)
                for (int n = kKeyChordLow; n <= kKeyChordHigh; ++n)
                    engine_.inputNote(n, 0, false, offset);
            heldInput_.reset();
        }
    }
    if (chordChanged && heldInput_.count() >= 3) {
        std::uint32_t mask = 0;
        int lowest = -1;
        for (int n = 0; n < 128; ++n)
            if (heldInput_.test(static_cast<std::size_t>(n))) {
                mask |= 1u << (n % 12);
                if (lowest < 0)
                    lowest = n;
            }
        const auto seq = ((heldChord_.load(std::memory_order_relaxed) >> 24u) + 1u) & 0xFFu;
        heldChord_.store(mask | (static_cast<std::uint32_t>(lowest % 12) << 12u) |
                             (static_cast<std::uint32_t>(heldInput_.count()) << 16u) | (seq << 24u),
                         std::memory_order_relaxed);
    }
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    const auto params = values_.snapshot();
    Transport transport;
    if (const auto* playHead = getPlayHead())
        if (const auto position = playHead->getPosition()) {
            transport.bpm = position->getBpm().orFallback(transport.bpm);
            transport.ppq = position->getPpqPosition().orFallback(0.0);
            transport.playing = position->getIsPlaying();
        }

    // A follower takes its performance from the leader only: its own launches would fight the leader's.
    const int role = params.choice(ParamId::role) - 1;
    const int group = std::clamp(params.choice(ParamId::linkGroup), 0, kLinkGroupCount - 1);
    const bool leading = role < 0;
    {
        const auto scope = commandFifo_.read(commandFifo_.getNumReady());
        scope.forEach([this, leading](int i) {
            if (leading)
                engine_.command(commands_[static_cast<std::size_t>(i)]);
        });
    }
    // Scene launches only while something plays: a host chasing automation on locate, or a session restore, must
    // not start the preview by itself.
    const int scene = params.choice(ParamId::scene);
    if (scene != lastScene_.load(std::memory_order_relaxed)) {
        const bool running = transport.playing || engine_.telemetry().previewPlaying;
        if (scene > 0 && leading && running)
            engine_.command({CommandKind::launch, static_cast<std::int16_t>(scene - 1)});
        lastScene_.store(scene, std::memory_order_relaxed);
    }
    if (!leading) {
        Performance p;
        if (LinkHub::instance().pullPerformance(group, p))
            engine_.follow(p);
    }
    handleInput(midi, numSamples, true, leading);
    midi.clear();
    // Back from bypass: notes that passed through to the instrument while bypassed are still on there, and their
    // note-offs will now be consumed here, so end them now.
    for (std::size_t ch = 0; ch < passedThrough_.size(); ++ch) {
        if (passedThrough_[ch].none())
            continue;
        for (int note = 0; note < 128; ++note)
            if (passedThrough_[ch].test(static_cast<std::size_t>(note)))
                midi.addEvent(juce::MidiMessage::noteOff(static_cast<int>(ch) + 1, note), 0);
        passedThrough_[ch].reset();
    }

    EngineParams ep;
    ep.landBars = landBars(params.choice(ParamId::land));
    ep.audition = params.on(ParamId::audition);
    ep.auditionGain = params[ParamId::level];
    ep.beat = params.on(ParamId::beat);
    ep.outputRole = role;
    ep.studioVoices = params.choice(ParamId::voices) == 1;
    for (int k = 0; k < kMacroCount; ++k)
        ep.macros[static_cast<std::size_t>(k)] = params[macroParam(k)];

    const bool hasOutBus = getBusCount(false) > 0 && getBus(false, 0) != nullptr && getBus(false, 0)->isEnabled();
    const int outCh = hasOutBus ? std::min(getChannelCountOfBus(false, 0), buffer.getNumChannels()) : 0;
    const bool pureMidiHost = outCh < 1 || wrapperType == wrapperType_AudioUnit;
    // Optional Sidechain Kick-Groove onset listener: inspect input bus before writing synth output.
    if (getBusCount(true) > 0 && getBus(true, 0) != nullptr && getBus(true, 0)->isEnabled() &&
        getChannelCountOfBus(true, 0) <= buffer.getNumChannels()) {
        const auto sc = getBusBuffer(buffer, true, 0);
        const double beatStart = transport.playing ? transport.ppq : engine_.telemetry().beat;
        const double bpmNow = transport.playing ? transport.bpm : lastBpm_.load(std::memory_order_relaxed);
        const double bps = std::clamp(bpmNow, 40.0, 220.0) / 60.0 / std::max(1000.0, sampleRate_);
        analyzeSidechain(sc, beatStart, bps);
    } else {
        sidechainActive_.store(false, std::memory_order_relaxed);
    }
    if (pureMidiHost)
        buffer.clear();
    float* left = pureMidiHost ? nullptr : buffer.getWritePointer(0);
    float* right = pureMidiHost ? nullptr : buffer.getWritePointer(outCh > 1 ? 1 : 0);
    engine_.process(ep, transport, out_, left, right, numSamples);
    if (left != nullptr && left == right) // mono: both sides were added into the one channel, so halve it to (L+R)/2
        buffer.applyGain(0, 0, numSamples, 0.5f);
    for (int i = 0; i < out_.count; ++i) {
        const auto& ev = out_.events[static_cast<std::size_t>(i)];
        if (ev.size > 0 && ev.size <= 3)
            midi.addEvent(ev.data.data(), ev.size, std::clamp(ev.sampleOffset, 0, numSamples - 1));
    }

    if (leading)
        LinkHub::instance().publishPerformance(group, instanceId_, engine_.performance());
    const auto tele = engine_.telemetry();
    telemetry_.publish(tele);
    lastBpm_.store(tele.bpm, std::memory_order_relaxed);

    // Capture what was played, for the "Last performance" drag.
    const auto push = [this](const CaptureEvent& e) {
        const auto scope = captureFifo_.write(1);
        if (scope.blockSize1 > 0)
            captured_[static_cast<std::size_t>(scope.startIndex1)] = e;
    };
    // Stamped on the performance's own clock, which runs on through loop braces and jumps: a second pass of a loop
    // lands after the first instead of on top of it, and no note can end before it starts.
    const double beatsPerSample = tele.bpm / 60.0 / sampleRate_;
    if (tele.playing && !wasPlaying_) {
        captureBeat_ = tele.beat;
        push({captureBeat_, 0, 0, 0, true});
    }
    wasPlaying_ = tele.playing;
    for (int i = 0; i < out_.count; ++i) {
        const auto& ev = out_.events[static_cast<std::size_t>(i)];
        push({captureBeat_ + ev.sampleOffset * beatsPerSample, ev.data[0], ev.data[1], ev.data[2], false});
    }
    if (tele.playing)
        captureBeat_ += numSamples * beatsPerSample;
}

// Bypassed: what Ligature was playing ends, the incoming MIDI passes through untouched (as JUCE's default bypass and
// Cutline do), and held notes are still tracked so the played-chord name is right when it comes back.
void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    learn_.process(midi);
    buffer.clear();
    handleInput(midi, std::max(1, buffer.getNumSamples()), false, true);
    engine_.releaseAll(out_);
    // The input, set aside so the note-offs go first. A note-off passes only for a note whose note-on passed through
    // while bypassed: Ligature consumed the others, so the instrument never had them.
    bypassMidi_.clear();
    for (const auto metadata : midi) {
        if (metadata.numBytes == 3) {
            const auto msg = metadata.getMessage();
            const int ch = msg.getChannel();
            if (ch >= 1 && ch <= 16 && (msg.isNoteOn() || msg.isNoteOff())) {
                auto& held = passedThrough_[static_cast<std::size_t>(ch - 1)];
                const auto note = static_cast<std::size_t>(msg.getNoteNumber());
                if (msg.isNoteOn()) {
                    held.set(note);
                } else {
                    if (!held.test(note))
                        continue;
                    held.reset(note);
                }
            }
        }
        bypassMidi_.addEvent(metadata.data, metadata.numBytes, metadata.samplePosition);
    }
    midi.clear();
    for (int i = 0; i < out_.count; ++i) {
        const auto& ev = out_.events[static_cast<std::size_t>(i)];
        if (ev.size > 0 && ev.size <= 3)
            midi.addEvent(ev.data.data(), ev.size, 0);
        const auto scope = captureFifo_.write(1);
        if (scope.blockSize1 > 0)
            captured_[static_cast<std::size_t>(scope.startIndex1)] = {captureBeat_, ev.data[0], ev.data[1], ev.data[2],
                                                                      false};
    }
    midi.addEvents(bypassMidi_, 0, -1, 0);
    wasPlaying_ = false;
    EngineTelemetry stopped = engine_.telemetry();
    stopped.playing = false;
    stopped.peak = 0.0f;
    for (auto& s : stopped.sounding)
        s = {0, 0};
    telemetry_.publish(stopped);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

// The written notes only when they changed (compiling copies every pattern); how they play every time.
void PluginProcessor::publishSong() {
    if (document_.patternRevision() != publishedPatterns_) {
        compileSong(document_, engine_.songBuffer().write());
        engine_.songBuffer().publish();
        publishedPatterns_ = document_.patternRevision();
    }
    auto& play = engine_.playBuffer().write();
    play.play = document_.song().play;
    play.revision = document_.revision();
    engine_.playBuffer().publish();
}

void PluginProcessor::songChanged() {
    publishSong();
    const auto json = serialiseSong(document_.song());
    state.state.setProperty(kSongProp, juce::String::fromUTF8(json.c_str()), nullptr);
    // Only an instance that already leads shares its song. Claiming happens on the timer, never here: a new instance
    // must not take the lead (and push the default song to followers) before the host restores its state.
    const int group = linkGroup();
    if (outputRole() < 0 && LinkHub::instance().isLeader(group, instanceId_))
        LinkHub::instance().publishSong(group, instanceId_, json, document_.song().name, document_.revision());
}

void PluginProcessor::loadPreset(int index) {
    const auto& all = presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return;
    document_.load(all[static_cast<std::size_t>(index)], true);
    state.state.setProperty(kPresetNameProp, toJuce(all[static_cast<std::size_t>(index)].name), nullptr);
    // A preset's macros start where it sets them (at rest, in every factory preset), each a whole host gesture.
    for (int k = 0; k < kMacroCount; ++k)
        if (auto* p = hostParameter(macroParam(k))) {
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(document_.song().macros[static_cast<std::size_t>(k)]));
            p->endChangeGesture();
        }
    songChanged();
}

std::string PluginProcessor::presetName() const {
    return hba::host::presetNameNow(presets.all(),
                                    state.state.getProperty(kPresetNameProp, kDefaultPreset).toString().toStdString(),
                                    kRenamedPresets);
}

hba::host::HostPrograms::Bank PluginProcessor::programBank() {
    hba::host::HostPrograms::Bank bank;
    bank.names = [this] {
        std::vector<std::string> names;
        for (const auto& song : presets.all())
            names.push_back(song.name);
        return names;
    };
    // As the editor's own load (PluginModel::loadPreset): a follower plays its leader's song.
    bank.load = [this](int index) {
        if (outputRole() < 0)
            loadPreset(index);
    };
    bank.currentName = [this] { return presetName(); };
    bank.setCurrentName = [this](const std::string& name) {
        state.state.setProperty(kPresetNameProp, toJuce(name), nullptr);
    };
    bank.rescan = [this] { presets.rescan(); };
    bank.userFolder = Presets::userDirectory();
    bank.reads = hba::host::HostPrograms::readerOf<Presets>();
    return bank;
}

void PluginProcessor::pushCommand(const Command& c) {
    const auto scope = commandFifo_.write(1);
    if (scope.blockSize1 > 0)
        commands_[static_cast<std::size_t>(scope.startIndex1)] = c;
}

float PluginProcessor::paramValue(ParamId id) const {
    if (isHostParam(id))
        if (auto* p = state.getParameter(toJuce(spec(id).key)))
            return p->convertFrom0to1(p->getValue());
    return spec(id).def;
}

void PluginProcessor::setParamValue(ParamId id, float value) {
    if (isHostParam(id))
        if (auto* p = state.getParameter(toJuce(spec(id).key)))
            p->setValueNotifyingHost(p->convertTo0to1(value));
}

juce::RangedAudioParameter* PluginProcessor::hostParameter(ParamId id) const {
    return isHostParam(id) ? state.getParameter(toJuce(spec(id).key)) : nullptr;
}

int PluginProcessor::outputRole() const { return static_cast<int>(paramValue(ParamId::role) + 0.5f) - 1; }

void PluginProcessor::setOutputRole(int role) {
    setParamValue(ParamId::role, static_cast<float>(std::clamp(role, -1, kRoleCount - 1) + 1));
    const int group = linkGroup();
    if (role >= 0) {
        LinkHub::instance().releaseLeader(group, instanceId_);
        followerSongGeneration_ = 0; // take the leader's song at the next tick
    } else {
        LinkHub::instance().releaseSatellite(group, instanceId_);
        songChanged();
    }
}

int PluginProcessor::linkGroup() const {
    return std::clamp(static_cast<int>(paramValue(ParamId::linkGroup) + 0.5f), 0, kLinkGroupCount - 1);
}

void PluginProcessor::setLinkGroup(int group) {
    const int next = std::clamp(group, 0, kLinkGroupCount - 1);
    const int prev = linkGroup();
    if (next == prev)
        return;
    auto& hub = LinkHub::instance();
    hub.releaseLeader(prev, instanceId_);
    hub.releaseSatellite(prev, instanceId_);
    setParamValue(ParamId::linkGroup, static_cast<float>(next));
    lastLinkGroup_ = next;
    followerSongGeneration_ = 0;
    if (outputRole() < 0 && hub.claimLeader(next, instanceId_))
        hub.publishSong(next, instanceId_, serialiseSong(document_.song()), document_.song().name,
                        document_.revision());
}

bool PluginProcessor::leaderFound() const { return outputRole() < 0 || LinkHub::instance().hasLeader(linkGroup()); }

int PluginProcessor::linkedSatelliteCount() const {
    return LinkHub::instance().groupStatus(linkGroup()).activeSatellites;
}

std::optional<Chord> PluginProcessor::playedChord() const {
    const auto packed = heldChord_.load(std::memory_order_relaxed);
    if (((packed >> 16u) & 0xFFu) < 3u)
        return std::nullopt;
    return identifyChord(static_cast<std::uint16_t>(packed & 0xFFFu), static_cast<int>((packed >> 12u) & 0xFu));
}

void PluginProcessor::drainCapture() {
    const auto scope = captureFifo_.read(captureFifo_.getNumReady());
    const int role = outputRole();
    scope.forEach([&](int i) {
        const auto& e = captured_[static_cast<std::size_t>(i)];
        if (e.reset) {
            capture_.clear();
            captureOpen_.clear();
            return;
        }
        const int channel = e.status & 0x0F;
        const bool on = (e.status & 0xF0) == 0x90 && e.velocity > 0;
        const bool off = (e.status & 0xF0) == 0x80 || ((e.status & 0xF0) == 0x90 && e.velocity == 0);
        const auto key = std::make_pair(channel, static_cast<int>(e.pitch));
        if (on) {
            captureOpen_[key] = {e.beat, e.velocity};
        } else if (off) {
            const auto it = captureOpen_.find(key);
            if (it == captureOpen_.end())
                return;
            if (capture_.size() < 20000) {
                Role r =
                    role >= 0 ? static_cast<Role>(role) : static_cast<Role>(std::clamp(channel, 0, kRoleCount - 1));
                if (role < 0) {
                    for (int k = 0; k < kRoleCount; ++k)
                        if (document_.song().channelFor(static_cast<Role>(k)) - 1 == channel) {
                            r = static_cast<Role>(k);
                            break;
                        }
                }
                capture_.push_back({it->second.first, e.beat, e.pitch, it->second.second, r});
            }
            captureOpen_.erase(it);
        }
    });
}

void PluginProcessor::analyzeSidechain(const juce::AudioBuffer<float>& sc, double beatStart,
                                       double beatsPerSample) noexcept {
    const int n = sc.getNumSamples();
    const int chs = sc.getNumChannels();
    if (n <= 0 || chs <= 0)
        return;
    const float* l = sc.getReadPointer(0);
    const float* r = chs > 1 ? sc.getReadPointer(1) : l;
    const float lpAlpha =
        std::clamp(static_cast<float>(2.0 * 3.14159265 * 135.0 / std::max(8000.0, sampleRate_)), 0.002f, 0.2f);
    float blockPeak = 0.0f;
    for (int i = 0; i < n; ++i) {
        const float mono = 0.5f * (l[i] + r[i]);
        blockPeak = std::max(blockPeak, std::abs(mono));
        scLp_ += lpAlpha * (mono - scLp_);
        const float mag = std::abs(scLp_);
        scEnvFast_ += (mag > scEnvFast_ ? 0.08f : 0.0025f) * (mag - scEnvFast_);
        scEnvSlow_ += 0.00025f * (mag - scEnvSlow_);
        if (scCooldown_ > 0) {
            --scCooldown_;
        } else if (scEnvFast_ > scEnvSlow_ * 1.85f && scEnvFast_ > 0.045f) {
            const double beat = beatStart + static_cast<double>(i) * beatsPerSample;
            const double stepPos = std::fmod(beat * 4.0, 16.0);
            const int step16 = (static_cast<int>(std::lround(stepPos < 0.0 ? stepPos + 16.0 : stepPos)) % 16 + 16) % 16;
            scStepHeat_[static_cast<std::size_t>(step16)] = 1.0f;
            scCooldown_ = static_cast<int>(sampleRate_ * 0.085); // 85 ms retrigger guard
        }
    }
    if (blockPeak > 0.003f)
        scQuietBlocks_ = 0;
    else if (scQuietBlocks_ < 200)
        ++scQuietBlocks_;
    sidechainActive_.store(scQuietBlocks_ < 120, std::memory_order_relaxed);

    // Gentle decay so live drum changes update cleanly within ~2 bars.
    std::uint16_t mask = 0u;
    for (int s = 0; s < 16; ++s) {
        auto& h = scStepHeat_[static_cast<std::size_t>(s)];
        h *= 0.992f;
        if (h > 0.22f)
            mask = static_cast<std::uint16_t>(mask | (1u << static_cast<unsigned>(s)));
    }
    if (mask != 0u)
        sidechainKickMask_.store(mask, std::memory_order_relaxed);
}

void PluginProcessor::drainRiffCapture() {
    const auto scope = riffFifo_.read(riffFifo_.getNumReady());
    if (scope.blockSize1 + scope.blockSize2 == 0)
        return;
    const int sec =
        std::clamp(riffTargetSection_, 0, std::max(0, static_cast<int>(document_.song().sections.size()) - 1));
    const float maxSteps =
        static_cast<float>(document_.song().sections[static_cast<std::size_t>(sec)].bars * kStepsPerBar);
    scope.forEach([&](int i) {
        const auto& e = riffRing_[static_cast<std::size_t>(i)];
        const float qStep = std::clamp(std::round(e.step * 2.0f) * 0.5f, 0.0f, std::max(0.0f, maxSteps - 0.5f));
        if (e.on) {
            riffOpen_[e.pitch] = qStep;
        } else {
            const auto it = riffOpen_.find(e.pitch);
            const float start = it != riffOpen_.end() ? it->second : qStep;
            float dur = qStep >= start ? std::max(0.5f, qStep - start) : 1.0f;
            dur = std::min(dur, std::max(0.5f, maxSteps - start));
            if (riffNotes_.size() < 64)
                riffNotes_.push_back({ItemRef::section(sec), Role::melody, start, dur, static_cast<int>(e.pitch)});
            if (it != riffOpen_.end())
                riffOpen_.erase(it);
        }
    });
}

void PluginProcessor::toggleRiffCapture(int section) {
    if (!recordingRiff_.load(std::memory_order_relaxed)) {
        riffTargetSection_ = section;
        riffNotes_.clear();
        riffOpen_.clear();
        riffFifo_.reset();
        recordingRiff_.store(true, std::memory_order_relaxed);
        return;
    }
    recordingRiff_.store(false, std::memory_order_relaxed);
    drainRiffCapture();
    // Close any still-held notes with a clean 2-step duration.
    const int sec =
        std::clamp(riffTargetSection_, 0, std::max(0, static_cast<int>(document_.song().sections.size()) - 1));
    for (const auto& [pitch, start] : riffOpen_)
        riffNotes_.push_back({ItemRef::section(sec), Role::melody, start, 2.0f, pitch});
    riffOpen_.clear();
    if (!riffNotes_.empty()) {
        document_.importMelodyRiffAndHarmonize(sec, riffNotes_);
        songChanged();
    } else {
        // If user already sketched/pinned Melody notes, lock Melody and reharmonize around them!
        if (document_.pinCount(ItemRef::section(sec), Role::melody) > 0) {
            if (!document_.song().part(Role::melody).locked)
                document_.togglePartLock(Role::melody);
            document_.mutateHarmony(sec, Mutation::twist);
            songChanged();
        }
    }
}

void PluginProcessor::drainRemoteCommands() {
    const int group = linkGroup();
    const auto cmds = LinkHub::instance().drainRemote(group, instanceId_);
    if (cmds.empty())
        return;
    bool edited = false;
    const ItemRef activeItem = telemetry_.read().performance.item;
    for (const auto& c : cmds) {
        // From another process: a command no satellite sends, or one naming a section or bridge this song does not
        // have (each is checked against the song as the commands before it left it), is dropped.
        if (!link::validRemote(c, document_.song()))
            continue;
        const Role r = static_cast<Role>(c.role);
        switch (c.action) {
        case RemoteAction::stepStyle:
            document_.stepStyle(r, c.arg);
            edited = true;
            break;
        case RemoteAction::mutate: {
            const auto m = static_cast<Mutation>(c.arg);
            document_.mutate(r, m, activeItem);
            edited = true;
            break;
        }
        case RemoteAction::toggleLock:
            document_.togglePartLock(r);
            edited = true;
            break;
        case RemoteAction::toggleMute:
            document_.toggleMute(r);
            edited = true;
            break;
        case RemoteAction::toggleSolo:
            document_.toggleSolo(r);
            edited = true;
            break;
        case RemoteAction::stepRegister: {
            const int cur = document_.song().part(r).reg;
            const int next = std::clamp(cur + c.arg, -1, 1);
            if (next != cur) {
                document_.setRegister(r, next);
                edited = true;
            }
            break;
        }
        case RemoteAction::launchSection:
            pushCommand({CommandKind::launch, c.arg});
            break;
        case RemoteAction::fireBridge:
            pushCommand({CommandKind::fire, c.arg});
            break;
        case RemoteAction::globalMutate: {
            const auto m = static_cast<Mutation>(c.arg);
            document_.globalMutate(activeItem, m, false);
            edited = true;
            break;
        }
        case RemoteAction::none:
        default:
            break;
        }
    }
    if (edited)
        songChanged();
}

void PluginProcessor::timerCallback() { serviceMessageThread(); }

void PluginProcessor::serviceMessageThread() {
    applyPendingRestore(); // first, so nothing below publishes the song the session replaced
    drainCapture();
    if (recordingRiff_.load(std::memory_order_relaxed))
        drainRiffCapture();
    auto& hub = LinkHub::instance();
    const int group = linkGroup();
    if (group != lastLinkGroup_) {
        hub.releaseLeader(lastLinkGroup_, instanceId_);
        hub.releaseSatellite(lastLinkGroup_, instanceId_);
        lastLinkGroup_ = group;
        followerSongGeneration_ = 0;
    }
    const int role = outputRole();
    if (role >= 0) {
        hub.releaseLeader(group, instanceId_);
        hub.satelliteHeartbeat(group, role, instanceId_);
        if (const auto json = hub.songIfNewer(group, followerSongGeneration_))
            if (auto song = link::decodeSong(*json)) {
                document_.mirror(*song);
                publishSong();
                state.state.setProperty(kSongProp, juce::String::fromUTF8(json->c_str()), nullptr);
            }
    } else {
        if (sidechainActive() && document_.song().kickMode != KickMode::off) {
            const std::uint16_t mask = detectedKickMask();
            if (mask != 0u && mask != lastAppliedSidechainMask_) {
                lastAppliedSidechainMask_ = mask;
                if (mask != document_.song().kickMask) {
                    document_.setKickMask(mask, false);
                    songChanged();
                }
            }
        } else {
            lastAppliedSidechainMask_ = 0u;
        }
        hub.releaseSatellite(group, instanceId_);
        if (hub.isLeader(group, instanceId_)) {
            hub.leaderHeartbeat(group, instanceId_);
            drainRemoteCommands();
        } else if (hub.claimLeader(group, instanceId_)) {
            hub.publishSong(group, instanceId_, serialiseSong(document_.song()), document_.song().name,
                            document_.revision());
        }
    }
}

// Saving never changes the plugin: the song is already in the state tree; the format is stamped on a copy.
void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    juce::ValueTree copy = state.copyState();
    copy.setProperty(kFormatProp, kStateFormat, nullptr);
    learn_.save(copy);
    if (const auto xml = copy.createXml())
        copyXmlToBinary(*xml, destination);
}

// Ligature 2 state carries format="2" (or later). Anything else (a v1 session, or bytes that do not parse) loads
// the default song. A host may restore on any thread, but the document, the engine's song buffers (single producer)
// and the link hub belong to the message thread: off it, the song waits for the timer's next tick.
void PluginProcessor::setStateInformation(const void* data, int size) {
    const auto xml = getXmlFromBinary(data, size);
    std::optional<Song> song;
    const bool current = xml != nullptr && xml->hasTagName(state.state.getType()) &&
                         xml->getIntAttribute(kFormatProp.toString(), 0) >= kStateFormat;
    const auto session = current ? juce::ValueTree::fromXml(*xml) : juce::ValueTree();
    learn_.restore(session);
    if (current) {
        state.replaceState(session);
        song = parseSong(state.state.getProperty(kSongProp).toString().toStdString());
    }
    const auto* messages = juce::MessageManager::getInstanceWithoutCreating();
    if (messages == nullptr || messages->isThisTheMessageThread()) {
        applyRestore(std::move(song));
        return;
    }
    const juce::ScopedLock lock(restoreLock_);
    pendingRestore_ = PendingRestore{std::move(song)};
}

void PluginProcessor::applyPendingRestore() {
    std::optional<PendingRestore> pending;
    {
        const juce::ScopedLock lock(restoreLock_);
        pending.swap(pendingRestore_);
    }
    if (pending)
        applyRestore(std::move(pending->song));
}

void PluginProcessor::applyRestore(std::optional<Song> song) {
    if (song) {
        song->name = hba::host::presetNameNow(presets.all(), song->name, kRenamedPresets);
        document_.load(*song, false);
    } else {
        const int index = presets.indexOf(kDefaultPreset);
        document_.load(index >= 0 ? presets.all()[static_cast<std::size_t>(index)] : defaultSong(), false);
        state.state.setProperty(kPresetNameProp, toJuce(document_.song().name), nullptr);
    }
    lastScene_.store(values_.snapshot().choice(ParamId::scene), std::memory_order_relaxed);
    const int group = linkGroup();
    if (group != lastLinkGroup_) {
        LinkHub::instance().releaseLeader(lastLinkGroup_, instanceId_);
        LinkHub::instance().releaseSatellite(lastLinkGroup_, instanceId_);
        lastLinkGroup_ = group;
    }
    if (outputRole() >= 0) {
        LinkHub::instance().releaseLeader(group, instanceId_);
        followerSongGeneration_ = 0;
    }
    songChanged();
}

} // namespace lg

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new lg::PluginProcessor(); }
