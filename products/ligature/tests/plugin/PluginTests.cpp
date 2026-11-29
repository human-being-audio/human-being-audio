// SPDX-License-Identifier: AGPL-3.0-or-later
#include "LinkProcessor.h"
#include "PluginProcessor.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>

#include <juce_events/juce_events.h>

#include <cmath>
#include <map>
#include <memory>
#include <set>

using namespace lg;

namespace {

struct Init {
    juce::ScopedJuceInitialiser_GUI gui;
    Init() { LinkHub::instance().resetForTests(); }
};

struct PlayHead final : juce::AudioPlayHead {
    double ppq = 0.0;
    double bpm = 120.0;
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setBpm(bpm);
        info.setPpqPosition(ppq);
        info.setIsPlaying(playing);
        return info;
    }
};

struct Host {
    std::unique_ptr<PluginProcessor> processor = std::make_unique<PluginProcessor>();
    PlayHead head;
    juce::AudioBuffer<float> audio{2, 512};
    juce::MidiBuffer midi;
    std::vector<std::pair<int, int>> ons; // channel, pitch

    Host() {
        processor->setPlayHead(&head);
        processor->setRateAndBufferSizeDetails(48000.0, 512);
        processor->prepareToPlay(48000.0, 512);
    }

    void block(const juce::MidiBuffer& in = {}) {
        midi = in;
        processor->processBlock(audio, midi);
        for (const auto m : midi) {
            const auto msg = m.getMessage();
            if (msg.isNoteOn())
                ons.push_back({msg.getChannel(), msg.getNoteNumber()});
        }
        if (head.playing)
            head.ppq += 512.0 * head.bpm / 60.0 / 48000.0;
    }
};

} // namespace

TEST_CASE("The plugin plays every part on its own channel while the host plays", "[plugin]") {
    Init init;
    Host host;
    for (int i = 0; i < 200; ++i)
        host.block();
    std::set<int> channels;
    for (const auto& [ch, pitch] : host.ons)
        channels.insert(ch);
    CHECK(channels == std::set<int>{1, 2, 3, 4});
    CHECK(host.processor->telemetry().hostPlaying);
}

TEST_CASE("The song survives a save and reload", "[plugin]") {
    Init init;
    Host a;
    a.processor->document().cycleStutter(ItemRef::section(1), 9);
    a.processor->document().setStyle(Role::arp, 0);
    a.processor->songChanged();
    juce::MemoryBlock state;
    a.processor->getStateInformation(state);

    Host b;
    b.processor->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    CHECK(b.processor->document().song() == a.processor->document().song());

    b.processor->setStateInformation("nonsense", 8); // unreadable bytes load the default song
    CHECK(b.processor->document().song().sections.size() >= 2);
}

TEST_CASE("MIDI notes C-1 to B-1 launch sections and bridges", "[plugin]") {
    Init init;
    Host host;
    for (int i = 0; i < 4; ++i)
        host.block();
    juce::MidiBuffer in;
    in.addEvent(juce::MidiMessage::noteOn(1, 1, 1.0f), 0); // C#-1: launch B
    host.block(in);
    host.block();
    const auto t = host.processor->telemetry();
    CHECK(t.performance.planActive);
    CHECK(t.performance.planTarget == 1);
}

TEST_CASE("Bypass ends every note", "[plugin]") {
    Init init;
    Host host;
    for (int i = 0; i < 20; ++i)
        host.block();
    juce::MidiBuffer midi;
    host.processor->processBlockBypassed(host.audio, midi);
    host.processor->processBlockBypassed(host.audio, midi);
    int ons = 0;
    for (const auto m : midi)
        ons += m.getMessage().isNoteOn() ? 1 : 0;
    CHECK(ons == 0);
}

TEST_CASE("Factory presets load", "[plugin]") {
    Init init;
    Host host;
    const auto& all = host.processor->presets.all();
    REQUIRE(!all.empty());
    host.processor->loadPreset(static_cast<int>(all.size()) - 1);
    CHECK(host.processor->document().song().name == all.back().name);
    CHECK(host.processor->presetName() == all.back().name);
    CHECK(host.processor->document().canUndo());
}

TEST_CASE("A follower takes the leader's song and plays one part on channel 1", "[plugin]") {
    Init init;
    Host leader;
    Host follower;
    follower.processor->setOutputRole(static_cast<int>(Role::bass));
    leader.processor->document().setSectionKey(0, {2, Mode::minor});
    leader.processor->songChanged();
    leader.processor->serviceMessageThread();
    follower.processor->serviceMessageThread();
    CHECK(follower.processor->document().song().sections[0].key == Key{2, Mode::minor});
    for (int i = 0; i < 100; ++i) {
        leader.block();
        follower.block();
    }
    std::set<int> channels;
    for (const auto& [ch, pitch] : follower.ons)
        channels.insert(ch);
    CHECK(channels == std::set<int>{1});
    std::vector<int> leaderBass, followerBass;
    for (const auto& [ch, pitch] : leader.ons)
        if (ch == 2)
            leaderBass.push_back(pitch);
    for (const auto& [ch, pitch] : follower.ons)
        followerBass.push_back(pitch);
    CHECK(!followerBass.empty());
    CHECK(leaderBass == followerBass);
}

TEST_CASE("Changing Scene while the host is stopped does not start playback", "[plugin]") {
    Init init;
    Host host;
    host.head.playing = false;
    host.block();
    host.processor->setParamValue(ParamId::scene, 2.0f); // B
    for (int i = 0; i < 20; ++i)
        host.block();
    CHECK_FALSE(host.processor->telemetry().previewPlaying);
    CHECK(host.ons.empty());
}

TEST_CASE("A key chord ends on release even after One-key chords is switched off", "[plugin]") {
    Init init;
    Host host;
    host.head.playing = false;
    host.block();
    std::map<std::pair<int, int>, int> open;
    const auto count = [&] {
        for (const auto m : host.midi) {
            const auto msg = m.getMessage();
            if (msg.isNoteOn())
                ++open[{msg.getChannel(), msg.getNoteNumber()}];
            else if (msg.isNoteOff())
                --open[{msg.getChannel(), msg.getNoteNumber()}];
        }
    };
    juce::MidiBuffer press;
    press.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
    host.block(press);
    count();
    REQUIRE(!open.empty());
    host.processor->setParamValue(ParamId::keyChords, 0.0f);
    juce::MidiBuffer release;
    release.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
    host.block(release);
    count();
    for (const auto& [note, n] : open)
        CHECK(n == 0);
}

TEST_CASE("Mono output is the average of the two sides", "[plugin]") {
    Init init;
    Host stereo, mono;
    mono.audio.setSize(1, 512);
    double worst = 0.0, loudest = 0.0;
    for (int i = 0; i < 60; ++i) {
        stereo.block();
        mono.block();
        for (int n = 0; n < 512; ++n) {
            const double avg = 0.5 * (stereo.audio.getSample(0, n) + stereo.audio.getSample(1, n));
            worst = std::max(worst, std::abs(avg - mono.audio.getSample(0, n)));
            loudest = std::max(loudest, std::abs(avg));
        }
    }
    CHECK(loudest > 0.01);
    CHECK(worst < 1e-4);
}

TEST_CASE("A looped performance is captured pass after pass, never on top of itself", "[plugin]") {
    Init init;
    Host host;
    while (host.head.ppq < 8.0)
        host.block();
    host.head.ppq = 0.0; // the loop brace sends the host back
    while (host.head.ppq < 8.0)
        host.block();
    host.processor->serviceMessageThread();
    const auto notes = host.processor->capturedPerformance();
    REQUIRE(!notes.empty());
    double last = 0.0;
    for (const auto& n : notes) {
        CHECK(n.endBeats >= n.startBeats);
        last = std::max(last, n.startBeats);
    }
    CHECK(last > 9.0); // the second pass follows the first
}

TEST_CASE("A note that passed through bypass is ended when Ligature comes back", "[plugin]") {
    Init init;
    Host host;
    host.head.playing = false;
    juce::MidiBuffer in;
    in.addEvent(juce::MidiMessage::noteOn(1, 40, 1.0f), 0); // outside the launch and key-chord ranges
    host.processor->processBlockBypassed(host.audio, in);
    bool passed = false;
    for (const auto m : in)
        passed = passed || (m.getMessage().isNoteOn() && m.getMessage().getNoteNumber() == 40);
    REQUIRE(passed);
    host.block();
    bool ended = false;
    for (const auto m : host.midi)
        ended = ended || (m.getMessage().isNoteOff() && m.getMessage().getNoteNumber() == 40);
    CHECK(ended);
}

TEST_CASE("Custom per-part MIDI channels route Lead output to CH 1-16 while Follower stays on CH 1", "[plugin]") {
    Init init;
    Host leader;
    Host follower;
    follower.processor->setOutputRole(static_cast<int>(Role::bass));
    leader.processor->document().setMidiChannel(Role::bass, 11);
    leader.processor->document().setMidiChannel(Role::melody, 7);
    leader.processor->songChanged();
    leader.processor->serviceMessageThread();
    follower.processor->serviceMessageThread();
    for (int i = 0; i < 120; ++i) {
        leader.block();
        follower.block();
    }
    std::set<int> leaderCh;
    for (const auto& [ch, pitch] : leader.ons)
        leaderCh.insert(ch);
    CHECK(leaderCh.count(11) == 1);
    CHECK(leaderCh.count(7) == 1);
    CHECK(leaderCh.count(2) == 0);
    CHECK(leaderCh.count(3) == 0);
    std::set<int> followerCh;
    for (const auto& [ch, pitch] : follower.ons)
        followerCh.insert(ch);
    CHECK(followerCh == std::set<int>{1});
}

TEST_CASE("Wave 1: 40 factory presets include 16 Essentials ranked at the top of the menu", "[plugin]") {
    Init init;
    Host host;
    const auto& all = host.processor->presets.all();
    REQUIRE(all.size() >= 40);
    CHECK(all.front().category == "Essentials");
    int essentialsCount = 0;
    for (const auto& p : all)
        if (p.category == "Essentials")
            ++essentialsCount;
    CHECK(essentialsCount >= 16);
}

TEST_CASE("Wave 3: Sidechain kick detector tracks 4-on-floor kicks and Live Riff Capture harmonizes", "[plugin]") {
    Init init;
    Host host;

    // 1. Live MIDI Riff Capture -> Lock Melody & Reharmonize.
    host.processor->toggleRiffCapture(0);
    CHECK(host.processor->riffRecording());
    const std::array<int, 4> notes{65, 68, 70, 72};
    for (int i = 0; i < 4; ++i) {
        juce::MidiBuffer onBuf;
        onBuf.addEvent(juce::MidiMessage::noteOn(1, notes[static_cast<std::size_t>(i)], 0.9f), 0);
        host.block(onBuf);
        for (int k = 0; k < 20; ++k)
            host.block();
        juce::MidiBuffer offBuf;
        offBuf.addEvent(juce::MidiMessage::noteOff(1, notes[static_cast<std::size_t>(i)]), 0);
        host.block(offBuf);
        host.processor->serviceMessageThread();
    }
    CHECK(host.processor->capturedRiffNoteCount() >= 4);
    host.processor->toggleRiffCapture(0);
    CHECK_FALSE(host.processor->riffRecording());
    CHECK(host.processor->document().song().part(Role::melody).locked);
    CHECK(host.processor->document().pinCount(ItemRef::section(0), Role::melody) >= 4);

    // 2. Sidechain bus: enable stereo Sidechain bus and pump a synthetic 4-on-floor low-end kick impulse.
    auto layout = host.processor->getBusesLayout();
    if (!layout.inputBuses.isEmpty()) {
        layout.inputBuses.getReference(0) = juce::AudioChannelSet::stereo();
        REQUIRE(host.processor->setBusesLayout(layout));
        host.processor->prepareToPlay(48000.0, 512);
        juce::AudioBuffer<float> io{2, 512};
        host.head.ppq = 0.0;
        const double beatsPerSample = host.head.bpm / 60.0 / 48000.0;
        for (int blk = 0; blk < 200; ++blk) {
            io.clear();
            for (int s = 0; s < 512; ++s) {
                const double beat = host.head.ppq + static_cast<double>(s) * beatsPerSample;
                const double frac = beat - std::floor(beat);
                // 60 Hz damped kick transient on every beat (0, 1, 2, 3)
                const float kick =
                    frac < 0.08
                        ? static_cast<float>(std::sin(2.0 * 3.14159265 * 60.0 * frac / 2.0) * std::exp(-frac * 32.0))
                        : 0.0f;
                io.setSample(0, s, kick);
                io.setSample(1, s, kick);
            }
            juce::MidiBuffer empty;
            host.processor->processBlock(io, empty);
            host.head.ppq += 512.0 * beatsPerSample;
        }
        CHECK(host.processor->sidechainActive());
        CHECK(host.processor->detectedKickMask() != 0u);
    }
}

TEST_CASE("Breakout Ligature Link satellites auto-assign roles, isolate groups, play CH 1, and remote-control Lead",
          "[plugin][link]") {
    Init init;
    LinkHub::instance().resetForTests();

    Host leaderA;
    leaderA.processor->serviceMessageThread();
    leaderA.processor->songChanged();

    // Dropping 4 fresh Ligature Link satellites auto-assigns Chords -> Bass -> Melody -> Arp in Group A!
    auto sat1 = std::make_unique<LinkProcessor>();
    auto sat2 = std::make_unique<LinkProcessor>();
    auto sat3 = std::make_unique<LinkProcessor>();
    auto sat4 = std::make_unique<LinkProcessor>();
    CHECK(sat1->role() == static_cast<int>(Role::chords));
    CHECK(sat2->role() == static_cast<int>(Role::bass));
    CHECK(sat3->role() == static_cast<int>(Role::melody));
    CHECK(sat4->role() == static_cast<int>(Role::arp));
    CHECK(sat2->leaderFound());
    CHECK(sat2->midiOutChannel() == 1);
    CHECK_FALSE(sat2->audition()); // silent MIDI router by default

    // Prepare Bass satellite (sat2) and play alongside Leader — verify CH 1 MIDI notes & sample-accurate sync.
    PlayHead satHead;
    sat2->setPlayHead(&satHead);
    sat2->setRateAndBufferSizeDetails(48000.0, 512);
    sat2->prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> satAudio{2, 512};
    std::set<int> satChannels;
    int satNotes = 0;
    for (int blk = 0; blk < 120; ++blk) {
        leaderA.block();
        satHead.ppq = leaderA.head.ppq;
        juce::MidiBuffer satMidi;
        sat2->processBlock(satAudio, satMidi);
        for (const auto m : satMidi) {
            if (m.getMessage().isNoteOn()) {
                satChannels.insert(m.getMessage().getChannel());
                ++satNotes;
            }
        }
    }
    CHECK(satNotes > 0);
    CHECK(satChannels == std::set<int>{1});

    // Bidirectional remote controls: satellite mutates Bass & toggles Lock -> Leader executes & republishes!
    const auto beforeSeedR = leaderA.processor->document().song().part(Role::bass).seedR;
    const auto beforeSeedP = leaderA.processor->document().song().part(Role::bass).seedP;
    const bool beforeLocked = leaderA.processor->document().song().part(Role::bass).locked;
    sat2->sendRemote({RemoteAction::mutate, static_cast<std::uint8_t>(Role::bass),
                      static_cast<std::int16_t>(Mutation::rewrite), 0.0f});
    sat2->sendRemote({RemoteAction::toggleLock, static_cast<std::uint8_t>(Role::bass), 0, 0.0f});
    leaderA.processor->serviceMessageThread();
    sat2->serviceMessageThread();
    CHECK((leaderA.processor->document().song().part(Role::bass).seedR != beforeSeedR ||
           leaderA.processor->document().song().part(Role::bass).seedP != beforeSeedP));
    CHECK(leaderA.processor->document().song().part(Role::bass).locked == !beforeLocked);
    CHECK(sat2->document().song().part(Role::bass).locked == !beforeLocked);

    // Link Group isolation: moving sat4 to Group B reports no leader until a Group B leader claims it.
    sat4->setLinkGroup(1);
    CHECK_FALSE(sat4->leaderFound());
    Host leaderB;
    leaderB.processor->setLinkGroup(1);
    leaderB.processor->serviceMessageThread();
    CHECK(sat4->leaderFound());

    // State save & reload preserves saved satellite role & link group without re-auto-assigning.
    sat4->setRole(static_cast<int>(Role::melody));
    sat4->setMidiOutChannel(6);
    juce::MemoryBlock saved;
    sat4->getStateInformation(saved);
    auto restored = std::make_unique<LinkProcessor>();
    restored->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(restored->linkGroup() == 1);
    CHECK(restored->role() == static_cast<int>(Role::melody));
    CHECK(restored->midiOutChannel() == 6);
}
