// SPDX-License-Identifier: AGPL-3.0-or-later
#include "LinkProcessor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"
#include "lg/renamed.h"
#include <hba/host/editor_scale.h>

#include <algorithm>
#include <catch2/catch_test_macros.hpp>

#include <juce_events/juce_events.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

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

TEST_CASE("A host state load cannot be undone into the previous session", "[plugin]") {
    Init init;
    Host a;
    a.processor->document().setStyle(Role::arp, 0);
    a.processor->songChanged();
    juce::MemoryBlock state;
    a.processor->getStateInformation(state);

    Host b;
    auto& doc = b.processor->document();
    doc.setBpm(140.0);
    doc.setStyle(Role::bass, 1);
    doc.undo(); // leaves both an undo and a redo step
    REQUIRE(doc.canUndo());
    REQUIRE(doc.canRedo());
    b.processor->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    CHECK(doc.song() == a.processor->document().song());
    CHECK(!doc.canUndo());
    CHECK(!doc.canRedo());

    doc.setBpm(150.0);
    REQUIRE(doc.canUndo());
    b.processor->setStateInformation("nonsense", 8); // the default-song fallback is a fresh session too
    CHECK(!doc.canUndo());
    CHECK(!doc.canRedo());
}

TEST_CASE("A session restored off the message thread loads on the next timer tick", "[plugin]") {
    Init init;
    Host a;
    a.processor->document().setBpm(137.0);
    a.processor->document().setStyle(Role::arp, 0);
    a.processor->songChanged();
    juce::MemoryBlock state;
    a.processor->getStateInformation(state);

    Host b;
    const auto before = b.processor->document().song();
    REQUIRE(!(before == a.processor->document().song()));
    std::thread([&] { b.processor->setStateInformation(state.getData(), static_cast<int>(state.getSize())); }).join();
    CHECK(b.processor->document().song() == before); // the document and engine are left to the message thread

    b.processor->serviceMessageThread();
    CHECK(b.processor->document().song() == a.processor->document().song());
    CHECK(!b.processor->document().canUndo());

    std::thread([&] { b.processor->setStateInformation("nonsense", 8); }).join();
    b.processor->serviceMessageThread();
    CHECK(b.processor->document().song().bpm != 137.0); // unreadable bytes still load the default song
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

TEST_CASE("A follower refuses a program the host picks, editor open or closed, and the program stays",
          "[plugin][programs]") {
    Init init;
    Host leader;
    Host follower;
    auto& processor = *follower.processor;
    processor.setOutputRole(static_cast<int>(Role::bass));
    leader.processor->serviceMessageThread();
    processor.serviceMessageThread();
    const auto song = processor.presetName();
    const int before = processor.getCurrentProgram();
    const int pick = before == 3 ? 4 : 3;
    REQUIRE(processor.getNumPrograms() > pick);

    processor.setCurrentProgram(pick);
    CHECK(processor.presetName() == song);
    CHECK(processor.getCurrentProgram() == before);
    {
        PluginModel model(processor);
        const hba::host::ProgramRoute route(processor.programs, [&model](int index) { model.loadPreset(index); });
        processor.setCurrentProgram(pick);
        CHECK(processor.presetName() == song);
        CHECK(processor.getCurrentProgram() == before);
    }

    leader.processor->setCurrentProgram(pick);
    CHECK(leader.processor->getCurrentProgram() == pick);
    CHECK(leader.processor->presetName() == hba::product::programs[static_cast<std::size_t>(pick)]);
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

TEST_CASE("The built-in sound rings out inside the reported host tail", "[plugin][tail]") {
    Init init;
    {
        Host host;
        host.processor->setParamValue(ParamId::audition, 0.0f);
        INFO("With Sound off Ligature writes no audio, so getTailLengthSeconds() must return 0");
        CHECK(host.processor->getTailLengthSeconds() == 0.0);
    }
    for (const int source : {0, 1}) {
        Host host;
        host.processor->setParamValue(ParamId::voices, static_cast<float>(source));
        host.processor->setParamValue(ParamId::level, 1.0f);
        host.processor->setParamValue(ParamId::beat, 1.0f);
        const double reported = host.processor->getTailLengthSeconds();
        REQUIRE(reported > 0.0);
        REQUIRE(reported < 60.0);

        // Every part and the click play the default song at full level; the stop ends their notes at its first
        // sample.
        float played = 0.0f;
        for (int i = 0; i < 400; ++i) {
            host.block();
            played = std::max(played, host.audio.getMagnitude(0, host.audio.getNumSamples()));
        }
        REQUIRE(played > 0.01f);
        host.head.playing = false;
        const float audible = std::pow(10.0f, -90.0f / 20.0f);
        const int length = host.audio.getNumSamples();
        const int total = static_cast<int>(std::ceil((reported + 2.0) * 48000.0));
        int lastAudible = -1;
        for (int start = 0; start < total; start += length) {
            host.block();
            for (int ch = 0; ch < host.audio.getNumChannels(); ++ch)
                for (int n = 0; n < length; ++n)
                    if (std::abs(host.audio.getSample(ch, n)) > audible)
                        lastAudible = std::max(lastAudible, start + n);
        }
        const double measured = static_cast<double>(lastAudible + 1) / 48000.0;
        INFO((source == 0 ? "Keys" : "Studio")
             << " voices, every part and the click at full level, transport stopped: above -90 dB for " << measured
             << " s after the stop, but the reported tail is " << reported << " s; make "
             << (source == 0 ? "SketchSynth::tailSeconds()" : "StudioVoices::tailSeconds()")
             << " cover the longest voice");
        CHECK(measured <= reported);
    }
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

TEST_CASE("Ligature Link restores the release's recall fixture", "[plugin][link][recall]") {
    // factory/release/fixtures/ligature-link.vststate: a VST3 host's state, as factory/release/verify_recall.py
    // loads it into the installed plug-in. Every parameter in it is off its default.
    Init init;
    juce::MemoryBlock file;
    REQUIRE(juce::File(LG_LINK_RECALL_FIXTURE).loadFileAsData(file));
    const auto text =
        juce::String::fromUTF8(static_cast<const char*>(file.getData()) + 8, static_cast<int>(file.getSize()) - 8);
    const auto encoded =
        text.fromFirstOccurrenceOf("<IComponent>", false, false).upToFirstOccurrenceOf("</IComponent>", false, false);
    juce::MemoryBlock component;
    REQUIRE(component.fromBase64Encoding(encoded));
    auto link = std::make_unique<LinkProcessor>();
    link->setStateInformation(component.getData(), static_cast<int>(component.getSize()));
    CHECK(link->role() == static_cast<int>(Role::melody));
    CHECK(link->linkGroup() == 2);
    CHECK(link->midiOutChannel() == 10);
    CHECK(link->audition());
    CHECK(std::abs(link->state.getParameter("level")->getValue() - 0.37f) < 1e-6f);
}

// Everything below reads values another process wrote: any process of this user's can write the link segment.

TEST_CASE("A performance off the link segment is taken only when every field is in range", "[plugin][link]") {
    Init init;
    Performance p;
    p.item = ItemRef::bridge(1);
    p.anchor = 16.0;
    p.fit = 2;
    p.target = 0;
    p.hold = true;
    p.holdPass = 3;
    p.planActive = true;
    p.planBridge = 0;
    p.planTarget = 1;
    p.planStart = 24.0;
    p.planFit = 2;
    p.started = true;
    p.previewing = true;
    p.previewBeat = 3.5;
    p.generation = 9;
    const auto good = link::toWire(p, 1);
    Performance out;
    REQUIRE(link::fromWire(good, out));
    CHECK(out.item == p.item);
    CHECK(out.anchor == p.anchor);
    CHECK(out.fit == p.fit);
    CHECK(out.target == p.target);
    CHECK(out.hold == p.hold);
    CHECK(out.holdPass == p.holdPass);
    CHECK(out.planActive == p.planActive);
    CHECK(out.planBridge == p.planBridge);
    CHECK(out.planTarget == p.planTarget);
    CHECK(out.planStart == p.planStart);
    CHECK(out.planFit == p.planFit);
    CHECK(out.started == p.started);
    CHECK(out.previewing == p.previewing);
    CHECK(out.previewBeat == p.previewBeat);

    using Wire = link::WirePerformance;
    const std::vector<std::pair<const char*, void (*)(Wire&)>> broken{
        {"an unknown item kind", +[](Wire& w) { w.itemKind = 2; }},
        {"a negative item", +[](Wire& w) { w.itemIndex = -1; }},
        {"a section past kMaxSections",
         +[](Wire& w) {
             w.itemKind = static_cast<std::uint8_t>(ItemRef::Kind::section);
             w.itemIndex = kMaxSections;
         }},
        {"a bridge past kMaxBridges", +[](Wire& w) { w.itemIndex = kMaxBridges; }},
        {"a landing below -1", +[](Wire& w) { w.target = -2; }},
        {"a landing past kMaxSections", +[](Wire& w) { w.target = kMaxSections; }},
        {"a planned bridge past kMaxBridges", +[](Wire& w) { w.planBridge = kMaxBridges; }},
        {"a planned bridge far below -1", +[](Wire& w) { w.planBridge = std::numeric_limits<std::int32_t>::min(); }},
        {"a planned landing past kMaxSections", +[](Wire& w) { w.planTarget = 1000; }},
        {"a negative fit", +[](Wire& w) { w.fit = -1; }},
        {"a fit past kMaxBridgeBars", +[](Wire& w) { w.fit = kMaxBridgeBars + 1; }},
        {"a planned fit past kMaxBridgeBars", +[](Wire& w) { w.planFit = kMaxBridgeBars + 1; }},
        {"a hold pass past kMaxHoldPass", +[](Wire& w) { w.holdPass = kMaxHoldPass + 1; }},
        {"a negative hold pass", +[](Wire& w) { w.holdPass = -1; }},
        {"a hold flag of 2", +[](Wire& w) { w.hold = 2; }},
        {"a plan flag of 255", +[](Wire& w) { w.planActive = 255; }},
        {"a started flag of 7", +[](Wire& w) { w.started = 7; }},
        {"a preview flag of 9", +[](Wire& w) { w.previewing = 9; }},
        {"a NaN anchor", +[](Wire& w) { w.anchor = std::numeric_limits<double>::quiet_NaN(); }},
        {"an infinite plan start", +[](Wire& w) { w.planStart = std::numeric_limits<double>::infinity(); }},
        {"a NaN preview clock", +[](Wire& w) { w.previewBeat = std::numeric_limits<double>::quiet_NaN(); }},
    };
    for (const auto& [what, breakIt] : broken) {
        INFO(what);
        Wire w = good;
        breakIt(w);
        Performance kept = out;
        CHECK_FALSE(link::fromWire(w, kept));
        CHECK(kept.item == out.item); // left as it was
        CHECK(kept.planBridge == out.planBridge);
    }

    // Through the hub: a follower pulls nothing when what the leader wrote is out of range.
    auto& hub = LinkHub::instance();
    const auto leader = LinkHub::makeInstanceId();
    REQUIRE(hub.claimLeader(0, leader));
    hub.publishPerformance(0, leader, p);
    Performance pulled;
    CHECK(hub.pullPerformance(0, pulled));
    CHECK(pulled.item == p.item);
    Performance outOfRange = p;
    outOfRange.item = ItemRef::bridge(99);
    hub.publishPerformance(0, leader, outOfRange);
    CHECK_FALSE(hub.pullPerformance(0, pulled));
    hub.releaseLeader(0, leader);
}

TEST_CASE("A satellite's remote command is used only with the values a satellite sends and for this song",
          "[plugin][link]") {
    const Song song = defaultSong(); // two sections, two bridges
    using A = RemoteAction;
    const auto bass = static_cast<std::uint8_t>(Role::bass);
    const auto rewrite = static_cast<std::int16_t>(Mutation::rewrite);
    const std::vector<RemoteCommand> sent{
        {A::stepStyle, bass, 1, 0.0f},    {A::stepStyle, bass, -1, 0.0f}, {A::stepRegister, bass, 1, 0.0f},
        {A::mutate, bass, rewrite, 0.0f}, {A::globalMutate, 0, 0, 0.0f},  {A::toggleLock, bass, 0, 0.0f},
        {A::toggleMute, bass, 0, 0.0f},   {A::toggleSolo, bass, 0, 0.0f}, {A::launchSection, 0, 1, 0.0f},
        {A::fireBridge, 0, 1, 0.0f},
    };
    for (const auto& c : sent)
        CHECK(link::validRemote(c, song));

    const std::vector<std::pair<const char*, RemoteCommand>> never{
        {"no action", {A::none, bass, 0, 0.0f}},
        {"an action outside the enum", {static_cast<A>(200), bass, 0, 0.0f}},
        {"a role past the four parts", {A::toggleLock, static_cast<std::uint8_t>(kRoleCount), 0, 0.0f}},
        {"role 255", {A::toggleLock, 255, 0, 0.0f}},
        {"a step of 0", {A::stepStyle, bass, 0, 0.0f}},
        {"a step of 2", {A::stepRegister, bass, 2, 0.0f}},
        {"a step of -32768", {A::stepStyle, bass, std::numeric_limits<std::int16_t>::min(), 0.0f}},
        {"a negative mutation", {A::mutate, bass, -1, 0.0f}},
        {"a mutation past rewrite", {A::globalMutate, bass, static_cast<std::int16_t>(rewrite + 1), 0.0f}},
        {"a toggle with an argument", {A::toggleMute, bass, 1, 0.0f}},
        {"a section the song does not have", {A::launchSection, 0, 2, 0.0f}},
        {"a negative section", {A::launchSection, 0, -1, 0.0f}},
        {"a bridge the song does not have", {A::fireBridge, 0, 2, 0.0f}},
        {"bridge 32767", {A::fireBridge, 0, std::numeric_limits<std::int16_t>::max(), 0.0f}},
        {"a NaN float", {A::toggleSolo, bass, 0, std::numeric_limits<float>::quiet_NaN()}},
    };
    for (const auto& [what, c] : never) {
        INFO(what);
        CHECK_FALSE(link::validRemote(c, song));
    }

    // Through a real leader and satellite: what no satellite sends is dropped; what one sends still lands.
    Init init;
    Host leader;
    leader.processor->serviceMessageThread(); // leads group 0
    REQUIRE(LinkHub::instance().hasLeader(0));
    auto sat = std::make_unique<LinkProcessor>();
    const auto before = serialiseSong(leader.processor->document().song());
    for (const auto& [what, c] : never)
        sat->sendRemote(c);
    leader.processor->serviceMessageThread();
    CHECK(serialiseSong(leader.processor->document().song()) == before);
    const bool muted = leader.processor->document().song().part(Role::bass).mute;
    sat->sendRemote({A::toggleMute, bass, 0, 0.0f});
    leader.processor->serviceMessageThread();
    CHECK(leader.processor->document().song().part(Role::bass).mute == !muted);
}

TEST_CASE("A shared song is taken only in the exact form a leader publishes", "[plugin][link]") {
    Init init;
    Host host;

    // Every factory song, and a song edited every which way, crosses the link unchanged.
    std::vector<Song> songs = host.processor->presets.all();
    Document edited(defaultSong());
    edited.addSection();
    edited.addSection();
    edited.mutate(Role::bass, Mutation::rewrite, ItemRef::section(0));
    edited.globalMutate(ItemRef::section(1), Mutation::twist, true);
    edited.setBridgeBars(0, 8);
    edited.setRoute(1, RouteId::slam);
    edited.cycleBridgeChoreo(0, Role::arp, 1);
    edited.setBridgeDropBreath(0, true);
    edited.mutateBridgeChords(1);
    edited.setParam(ParamId::swing, 0.6f, true);
    edited.setMoodEnergy(0.8f, 0.2f, true);
    edited.pinBar(ItemRef::section(0), Role::melody, 1);
    edited.setSectionName(0, "Caf\xC3\xA9");
    songs.push_back(edited.song());
    REQUIRE(songs.size() > 1);
    for (const auto& song : songs) {
        INFO(song.name);
        const auto json = serialiseSong(song);
        const auto decoded = link::decodeSong(json);
        REQUIRE(decoded.has_value());
        CHECK(serialiseSong(*decoded) == json);
    }

    // Anything a leader could not have sent is refused, without throwing.
    const auto canonical = serialiseSong(defaultSong());
    REQUIRE(link::decodeSong(canonical).has_value());
    const auto edit = [&](auto&& change) {
        auto j = nlohmann::json::parse(canonical);
        change(j);
        return j.dump(2);
    };
    const auto clampedBars = edit([](auto& j) { j["sections"][0]["bars"] = 400; });
    const auto tooManySections = edit([](auto& j) {
        for (int i = 0; i < 6; ++i)
            j["sections"].push_back(j["sections"][0]);
    });
    const std::vector<std::pair<const char*, std::string>> refused{
        {"nothing", ""},
        {"cut short", canonical.substr(0, canonical.size() / 2)},
        {"not an object", "[]"},
        {"null", "null"},
        {"a trailing space", canonical + " "},
        {"a trailing NUL", canonical + std::string(1, '\0')},
        {"too long to publish", std::string(70000, ' ')},
        {"nested deep", std::string(30000, '[') + std::string(30000, ']')},
        {"a length normalise would clamp", clampedBars},
        {"more sections than a song has", tooManySections},
        {"a field of the wrong type", edit([](auto& j) { j["bpm"] = "fast"; })},
        {"a field a leader does not write", edit([](auto& j) { j["extra"] = 1; })},
    };
    for (const auto& [what, json] : refused) {
        INFO(what);
        CHECK_FALSE(link::decodeSong(json).has_value());
    }

    // The leader's song name is shown as printable UTF-8 only.
    CHECK(link::cleanSongName("Neon Pivot") == "Neon Pivot");
    CHECK(link::cleanSongName("Caf\xC3\xA9 \xE2\x80\x94 Night") == "Caf\xC3\xA9 \xE2\x80\x94 Night");
    CHECK(link::cleanSongName(std::string_view("A\0B", 3)) == "A");
    CHECK(link::cleanSongName("\001Tab\tBad\377\177") == "TabBad");
    CHECK(link::cleanSongName("\xC0\xAF").empty());         // an overlong '/'
    CHECK(link::cleanSongName("\xED\xA0\x80").empty());     // a UTF-16 surrogate
    CHECK(link::cleanSongName("\xF4\x90\x80\x80").empty()); // past U+10FFFF
    CHECK(link::cleanSongName("ok\xE2\x82") == "ok");       // cut short

    // Through the hub: a satellite keeps its song when the leader's is refused, and takes the next good one.
    auto& hub = LinkHub::instance();
    hub.resetForTests();
    auto sat = std::make_unique<LinkProcessor>();
    const auto mine = serialiseSong(sat->document().song());
    const auto leader = LinkHub::makeInstanceId();
    REQUIRE(hub.claimLeader(0, leader));
    hub.publishSong(0, leader, clampedBars, "\001Evil\377Song\177");
    CHECK(hub.groupStatus(0).songName == "EvilSong");
    sat->serviceMessageThread();
    CHECK(serialiseSong(sat->document().song()) == mine);
    const auto& all = host.processor->presets.all();
    const auto other =
        std::find_if(all.begin(), all.end(), [&](const Song& s) { return s.name != sat->document().song().name; });
    REQUIRE(other != all.end());
    hub.publishSong(0, leader, serialiseSong(*other), other->name);
    sat->serviceMessageThread();
    CHECK(sat->document().song().name == other->name);
    hub.releaseLeader(0, leader);
}

#if !defined(_WIN32)
TEST_CASE("The link segment is per user and used only when no one else can open it", "[plugin][link]") {
    CHECK(link::segmentName(501) == "/hba_lg_link_v3_501");
    CHECK(link::segmentName(std::numeric_limits<std::uint32_t>::max()).size() <= 31u); // Darwin's limit
    CHECK(link::segmentTrusted(501, 0600, 501));
    CHECK(link::segmentTrusted(501, S_IFREG | 0600, 501));
    CHECK(link::segmentTrusted(501, 0700, 501));
    CHECK_FALSE(link::segmentTrusted(502, 0600, 501)); // another user's
    CHECK_FALSE(link::segmentTrusted(0, 0600, 501));   // root's
    CHECK_FALSE(link::segmentTrusted(501, 0640, 501)); // the group can read it
    CHECK_FALSE(link::segmentTrusted(501, 0602, 501)); // anyone can write it
    CHECK_FALSE(link::segmentTrusted(501, 0666, 501)); // anyone can read and write it

    const std::string name = "/hba_lgt_" + std::to_string(getpid());
    constexpr std::size_t kSize = std::size_t{1} << 16;
    shm_unlink(name.c_str());

    // A new segment is made owner-only, by this user, at the size asked for, and opens again as it is.
    const int fd = link::openSegment(name.c_str(), kSize);
    REQUIRE(fd >= 0);
    struct stat st{};
    REQUIRE(fstat(fd, &st) == 0);
    CHECK((st.st_mode & 0777) == 0600);
    CHECK(st.st_uid == geteuid());
    CHECK(static_cast<std::size_t>(st.st_size) >= kSize);
    close(fd);
    const int again = link::openSegment(name.c_str(), kSize);
    CHECK(again >= 0);
    if (again >= 0)
        close(again);
    shm_unlink(name.c_str());

    // One that others can open is refused, even this user's own.
    const mode_t mask = umask(0);
    const int open = shm_open(name.c_str(), O_CREAT | O_RDWR, 0666);
    umask(mask);
    REQUIRE(open >= 0);
    close(open);
    CHECK(link::openSegment(name.c_str(), kSize) == -1);
    shm_unlink(name.c_str());
}
#endif

TEST_CASE("The macros are the first eight host parameters, and at most 64 are automatable", "[plugin][kit]") {
    Init init;
    Host host;
    const auto& params = host.processor->getParameters();
    REQUIRE(params.size() == static_cast<int>(kHostParamCount));
    int automatable = 0;
    for (int i = 0; i < params.size(); ++i) {
        auto* p = dynamic_cast<juce::AudioProcessorParameterWithID*>(params[i]);
        REQUIRE(p != nullptr);
        CHECK(p->getParameterID() == juce::String(std::string(spec(static_cast<ParamId>(i)).key)));
        automatable += params[i]->isAutomatable() ? 1 : 0;
    }
    for (int k = 0; k < kMacroCount; ++k) {
        CHECK(params[k]->getName(64) == juce::String("Macro " + std::to_string(k + 1)));
        CHECK(params[k]->isAutomatable());
    }
    CHECK(automatable <= 64);
}

TEST_CASE("A host reads and types Ligature's values the way the editor shows them", "[plugin][kit]") {
    Init init;
    Host host;
    auto* macro = host.processor->state.getParameter("macro1");
    auto* land = host.processor->state.getParameter("land");
    REQUIRE(macro != nullptr);
    REQUIRE(land != nullptr);
    CHECK(macro->getText(macro->convertTo0to1(0.35f), 32) == "35%");
    CHECK(std::abs(macro->convertFrom0to1(macro->getValueForText("70%")) - 0.7f) < 1.0e-4f);
    CHECK(land->getText(land->convertTo0to1(1.0f), 32) == "2 bars");
    CHECK(std::lround(land->convertFrom0to1(land->getValueForText("Phrase"))) == 2);
    // Every host parameter's text reads back as the value it shows.
    for (auto* base : host.processor->getParameters()) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(base);
        REQUIRE(p != nullptr);
        for (const float norm : {0.0f, 0.1f, 0.5f, 0.9f, 1.0f}) {
            const auto text = p->getText(norm, 64);
            INFO(p->getParameterID() << " at " << norm << " reads " << text);
            CHECK(p->getText(p->getValueForText(text), 64) == text);
        }
    }
}

TEST_CASE("A macro's route moves what the plugin sends, live, without writing the song again", "[plugin][kit]") {
    Init init;
    Host host;
    auto& doc = host.processor->document();
    const auto patterns = doc.patternRevision();
    // Macro 1 silences the chords at full travel: their velocity's whole range down.
    doc.beginModEdit();
    doc.setModRoute(0, {ModSource::macro1, ParamId::chordsVelocity, -1.0f, {}});
    doc.endModEdit();
    host.processor->songChanged();
    CHECK(doc.patternRevision() == patterns); // a route is how the notes play, not what is written
    const int chordsChannel = doc.song().channelFor(Role::chords);
    const auto chordsOn = [&host, chordsChannel] {
        return std::count_if(host.ons.begin(), host.ons.end(),
                             [chordsChannel](const auto& on) { return on.first == chordsChannel; });
    };
    for (int i = 0; i < 200; ++i)
        host.block();
    CHECK(chordsOn() > 0);
    host.ons.clear();
    host.processor->setParamValue(macroParam(0), 1.0f);
    for (int i = 0; i < 200; ++i)
        host.block();
    CHECK(chordsOn() == 0);
    CHECK(!host.ons.empty()); // the other parts play on
}

TEST_CASE("The editor's size survives a save and reload of the session", "[plugin][state]") {
    const Init init;
    juce::MemoryBlock saved;
    {
        const auto edited = std::make_unique<lg::PluginProcessor>();
        hba::host::setSessionEditorScale(hba::host::sessionTree(*edited), 1.25);
        edited->getStateInformation(saved);
    }
    const auto reloaded = std::make_unique<lg::PluginProcessor>();
    REQUIRE_FALSE(hba::host::sessionEditorScale(hba::host::sessionTree(*reloaded)).has_value());
    reloaded->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(hba::host::sessionEditorScale(hba::host::sessionTree(*reloaded)) == 1.25);
}

TEST_CASE("Ligature Link's editor size survives a save and reload of the session", "[plugin][state]") {
    const Init init;
    juce::MemoryBlock saved;
    {
        const auto edited = std::make_unique<lg::LinkProcessor>();
        hba::host::setSessionEditorScale(hba::host::sessionTree(*edited), 1.25);
        edited->getStateInformation(saved);
    }
    const auto reloaded = std::make_unique<lg::LinkProcessor>();
    REQUIRE_FALSE(hba::host::sessionEditorScale(hba::host::sessionTree(*reloaded)).has_value());
    reloaded->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(hba::host::sessionEditorScale(hba::host::sessionTree(*reloaded)) == 1.25);
}

TEST_CASE("A session or a favourite naming a factory preset by its old name finds it by its new one", "[plugin]") {
    Init init;
    const auto keyOf = [](const Song& s) { return s.category + "/" + s.name; };
    Host host;
    const auto& shipped = host.processor->presets.all();
    for (const auto& renamed : kRenamedFavourites) {
        INFO(renamed.was);
        CHECK(std::ranges::any_of(shipped, [&](const Song& s) { return keyOf(s) == renamed.is; }));
        CHECK(std::ranges::none_of(shipped, [&](const Song& s) { return keyOf(s) == renamed.was; }));
    }
    for (const auto& renamed : kRenamedPresets) {
        INFO(renamed.was);
        juce::MemoryBlock saved;
        {
            Host saving;
            saving.processor->document().setName(std::string(renamed.was));
            saving.processor->songChanged();
            saving.processor->state.state.setProperty(
                PluginProcessor::kPresetNameProp,
                juce::String::fromUTF8(renamed.was.data(), static_cast<int>(renamed.was.size())), nullptr);
            saving.processor->getStateInformation(saved);
        }
        Host restored;
        restored.processor->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        CHECK(restored.processor->presetName() == renamed.is);
        CHECK(restored.processor->document().song().name == renamed.is);
        const int index = restored.processor->presets.indexOf(std::string(renamed.is));
        REQUIRE(index >= 0);
        const auto& preset = shipped[static_cast<std::size_t>(index)];
        const std::string was = preset.category + "/" + std::string(renamed.was);
        CHECK(std::ranges::any_of(kRenamedFavourites,
                                  [&](const auto& r) { return r.was == was && r.is == keyOf(preset); }));
    }
}

TEST_CASE("Ligature Link's About shows its version at Link's own sizes", "[plugin][about]") {
    const Init init;
    const auto link = std::make_unique<lg::LinkProcessor>();
    link->prepareToPlay(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(link->createEditorAndMakeActive());
    REQUIRE(editor != nullptr);
    auto* sheet = editor->findChildWithID("aboutSheet");
    REQUIRE(sheet != nullptr);
    sheet->setVisible(true);
    const auto drawnIn = [](const juce::Image& shot, juce::Rectangle<int> area) {
        area = area.getIntersection(shot.getBounds());
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                if (shot.getPixelAt(x, y).getBrightness() > 0.45f)
                    return true;
        return false;
    };
    // 70 % and 100 % of Link's 580 x 192: at 70 % the links leave the masthead no room, so the version has its line.
    for (const auto& [width, height] : {std::pair{406, 134}, std::pair{580, 192}}) {
        INFO("About " << width << " x " << height);
        sheet->setBounds(0, 0, width, height);
        const juce::Image shot = sheet->createComponentSnapshot(sheet->getLocalBounds(), true, 1.0f);
        CHECK(drawnIn(shot, {23, 66, width - 46, 18}) == (width == 406));
        // Set HBA_ABOUT_PNG to a path to look at the page; Link's are written beside it, by width.
        if (const auto path = juce::SystemStats::getEnvironmentVariable("HBA_ABOUT_PNG", {}); path.isNotEmpty()) {
            const juce::File file(path);
            juce::FileOutputStream out{
                file.getSiblingFile(file.getFileNameWithoutExtension() + "-link-" + juce::String(width) + ".png")};
            out.setPosition(0);
            out.truncate();
            juce::PNGImageFormat().writeImageToStream(
                sheet->createComponentSnapshot(sheet->getLocalBounds(), true, 2.0f), out);
        }
    }
}

TEST_CASE("Ligature Link evaluates Leader macro modulation and releases notes on channel change and bypass",
          "[plugin][link]") {
    Init init;
    LinkHub::instance().resetForTests();

    Host leader;
    // Route Macro 1 -> Chords octave so macro modulation shifts pitches cleanly.
    leader.processor->document().setModRoute(0, {ModSource::macro1, ParamId::chordsOctave, 1.0f, {}});
    leader.processor->serviceMessageThread();
    leader.processor->songChanged();

    auto sat = std::make_unique<LinkProcessor>();
    sat->setRole(static_cast<int>(Role::chords));
    sat->setMidiOutChannel(5);
    sat->serviceMessageThread();
    PlayHead satHead;
    sat->setPlayHead(&satHead);
    sat->setRateAndBufferSizeDetails(48000.0, 512);
    sat->prepareToPlay(48000.0, 512);

    const auto collectFirstPitch = [&](float macro1Val) {
        leader.processor->setParamValue(ParamId::macro1, macro1Val);
        leader.head.playing = true;
        leader.head.ppq = 0.0;
        satHead.playing = true;
        satHead.ppq = 0.0;
        const double bps = leader.head.bpm / 60.0 / 48000.0;
        juce::AudioBuffer<float> satBuf{2, 512};
        for (int blk = 0; blk < 200; ++blk) {
            leader.block();
            satBuf.clear();
            juce::MidiBuffer satMidi;
            sat->processBlock(satBuf, satMidi);
            satHead.ppq += 512.0 * bps;
            for (const auto meta : satMidi) {
                const auto msg = meta.getMessage();
                if (msg.isNoteOn())
                    return std::pair{msg.getChannel(), msg.getNoteNumber()};
            }
        }
        return std::pair{0, -1};
    };

    const auto [ch0, pitch0] = collectFirstPitch(0.0f);
    REQUIRE(pitch0 >= 0);
    CHECK(ch0 == 5);

    // Bypass while notes are sounding must emit note-offs on channel 5 (not channel 1) and publish stopped telemetry.
    juce::AudioBuffer<float> satBuf{2, 512};
    juce::MidiBuffer bypassMidi;
    sat->processBlockBypassed(satBuf, bypassMidi);
    int offOnCh5 = 0;
    for (const auto meta : bypassMidi) {
        const auto msg = meta.getMessage();
        if (msg.isNoteOff()) {
            CHECK(msg.getChannel() == 5);
            ++offOnCh5;
        }
    }
    CHECK(offOnCh5 > 0);
    CHECK_FALSE(sat->telemetry().playing);

    const auto [ch1, pitch1] = collectFirstPitch(1.0f);
    REQUIRE(pitch1 >= 0);
    CHECK(ch1 == 5);
    CHECK(pitch1 > pitch0);

    // Changing MIDI channel mid-play must send note-offs on the old channel (5) before new notes on channel 9.
    sat->setMidiOutChannel(9);
    satBuf.clear();
    juce::MidiBuffer switchMidi;
    sat->processBlock(satBuf, switchMidi);
    int releasedOldCh = 0;
    for (const auto meta : switchMidi) {
        const auto msg = meta.getMessage();
        if (msg.isNoteOff() && msg.getChannel() == 5)
            ++releasedOldCh;
    }
    CHECK(releasedOldCh > 0);
}

TEST_CASE("Sidechain kicks update song.kickMask without pushing undo when KickMode is active", "[plugin][sidechain]") {
    Init init;
    Host host;
    host.processor->document().setKickMode(KickMode::lock);
    host.processor->songChanged();
    const bool couldUndoBefore = host.processor->document().canUndo();

    auto layout = host.processor->getBusesLayout();
    REQUIRE(!layout.inputBuses.isEmpty());
    layout.inputBuses.getReference(0) = juce::AudioChannelSet::stereo();
    REQUIRE(host.processor->setBusesLayout(layout));
    host.processor->prepareToPlay(48000.0, 512);

    // Pump synthetic off-beat kicks on step 2 (beat 0.5) and step 10 (beat 2.5) of each bar.
    juce::AudioBuffer<float> io{2, 512};
    host.head.playing = true;
    host.head.ppq = 0.0;
    const double bps = host.head.bpm / 60.0 / 48000.0;
    for (int blk = 0; blk < 200; ++blk) {
        io.clear();
        for (int s = 0; s < 512; ++s) {
            const double beat = host.head.ppq + static_cast<double>(s) * bps;
            const double inBar = std::fmod(beat, 4.0);
            float kick = 0.0f;
            for (const double hitAt : {0.5, 2.5}) {
                const double d = inBar - hitAt;
                if (d >= 0.0 && d < 0.08)
                    kick += static_cast<float>(std::sin(2.0 * 3.14159265 * 60.0 * d / 2.0) * std::exp(-d * 32.0));
            }
            io.setSample(0, s, kick);
            io.setSample(1, s, kick);
        }
        juce::MidiBuffer empty;
        host.processor->processBlock(io, empty);
        host.head.ppq += 512.0 * bps;
    }
    REQUIRE(host.processor->sidechainActive());
    const std::uint16_t detected = host.processor->detectedKickMask();
    REQUIRE(detected != 0u);
    REQUIRE(detected != 0x1111u);

    host.processor->serviceMessageThread();
    CHECK(host.processor->document().song().kickMask == detected);
    CHECK(host.processor->document().canUndo() == couldUndoBefore);
}
