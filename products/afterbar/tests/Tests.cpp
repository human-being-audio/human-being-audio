// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The plug-in as a host meets it: its buses, its pass-through and the session it saves and recalls.

#include "Helpers.h"
#include <hba/host/bypass_meter_probe.h>
#include <hba/host/effect_bus_probe.h>
#include "Account.h"
#include <bit>

using namespace afterbar;
using namespace afterbar::test;

TEST_CASE("The host can recall an entirely different session just before Generate or while the print dialog is open",
          "[print]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s(exampleSong());
    auto& ed = *s.window;
    auto state = saveSong(Song{});
    SECTION("Generate never uses a restored session that has not appeared on screen") {
        s.p.account->connect("offline", false).get();
        s.p.services.request = [](auto&, auto&, std::stop_token) -> std::string {
            throw std::runtime_error("unexpected provider");
        };
        s.p.setStateInformation(state.data(), int(state.size()));
        control(ed, "Generate").onClick();
        CHECK(ed.getDescription().contains("The project changed"));
        CHECK_FALSE(test::byId(ed, "Activity")->isVisible());
        CHECK(s.p.book.get() == Song{});
    }
    SECTION("The modal closes on restore") {
        control(control<juce::Component>(ed, "Instrument sound"), "Print sound").onClick();
        auto& dialog = control<juce::Component>(ed, "Panel");
        s.p.setStateInformation(state.data(), int(state.size()));
        untilUI([&] { return !dialog.isVisible(); });
        CHECK(s.p.capture.state() == State::idle);
        CHECK(control<juce::Component>(ed, "First phrase").isVisible());
    }
}

TEST_CASE("A host restore with conflicting MIDI channels keeps the takes and reports output off", "[recall-output]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    Song song;
    song.send = Send::all;
    for (int i : {1, 2}) {
        song.lanes[size_t(i)].add({song.grid, 1, {{0, 60 + i, 96, 90}}}, "Saved");
        song.lanes[size_t(i)].channel = 1;
    }
    auto state = saveSong(song);
    p.setStateInformation(state.data(), int(state.size()));
    CHECK_FALSE(p.stateError.load());
    auto loaded = p.book.get();
    CHECK(loaded.send == Send::off);
    REQUIRE(loaded.lanes[2].takes.size() == 1);
    CHECK(loaded.lanes[2].selected()->notes.front().pitch == 62);
    Window ed(p.createEditor());
    untilUI([&] { return ed->getDescription().contains("MIDI out"); });
}

TEST_CASE("Undo reports the recovered MIDI routing when the host saves during notification", "[history-output]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    Song conflict;
    conflict.send = Send::all;
    for (int i : {1, 2}) {
        conflict.lanes[size_t(i)].add({conflict.grid, 1, {{0, 60 + i, 96, 90}}}, "Saved");
        conflict.lanes[size_t(i)].channel = 1;
    }
    p.book.restore(conflict);
    p.book.push(exampleSong());
    Window editor(p.createEditor());
    struct Host final : juce::AudioProcessorListener {
        juce::MemoryBlock saved;
        void audioProcessorChanged(juce::AudioProcessor* processor, const ChangeDetails& details) override {
            if (details.nonParameterStateChanged)
                processor->getStateInformation(saved);
        }
        void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    } host;
    p.addListener(&host);
    control<juce::TextButton>(*editor, "Undo").onClick();
    p.removeListener(&host);
    REQUIRE(p.book.get().send == Send::off);
    REQUIRE(host.saved.getSize() > 0);
    const auto saved = readSong({static_cast<const std::uint8_t*>(host.saved.getData()), host.saved.getSize()});
    CHECK(saved.send == Send::off);
    CHECK(saved.lanes[2].takes.size() == 1);
}

TEST_CASE("The effect passes audio dry and reports no tail", "[host]") {
    afterbar::Processor processor;
    processor.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> samples(2, 128);
    samples.clear();
    samples.setSample(0, 127, 0.5f);
    juce::MidiBuffer events;
    processor.processBlock(samples, events);
    REQUIRE(samples.getSample(0, 127) == 0.5f);
    REQUIRE(processor.getTailLengthSeconds() == 0.0);
    samples.clear();
    processor.processBlock(samples, events);
    REQUIRE(samples.getMagnitude(0, 128) == 0.0f);
}

TEST_CASE("A composition reopens with its notes, brief and audition level", "[PROCESSOR_STATE]") {
    afterbar::Processor original;
    REQUIRE(original.getParameters().size() == 1);
    auto* level = original.getParameters()[0];
    REQUIRE(level->getName(64) == "Audition level");
    level->setValueNotifyingHost(0.5f);
    auto song = afterbar::exampleSong();
    song.brief = "Play the roots";
    original.book.restore(song);
    juce::MemoryBlock saved;
    original.getStateInformation(saved);
    afterbar::Processor reopened;
    reopened.setStateInformation(saved.getData(), int(saved.getSize()));
    REQUIRE(afterbar::saveSong(reopened.book.get()) == afterbar::saveSong(song));
    REQUIRE(reopened.getParameters()[0]->getValue() == 0.5f);
}

TEST_CASE("Audition level changes preview gain without attenuating the stereo input", "[host]") {
    Processor p;
    REQUIRE(p.getParameters().size() == 1);
    p.prepareToPlay(48000, 512);
    auto audition = [&](float level) {
        p.getParameters()[0]->setValueNotifyingHost(level);
        p.preview.start(Clip{{120, 4, 4}, 1, {{0, 69, 3600, 96}}}, 48000);
        juce::AudioBuffer<float> audio(2, 512);
        juce::MidiBuffer midi;
        for (int i = 0; i < 512; ++i) {
            audio.setSample(0, i, 0.25f);
            audio.setSample(1, i, -0.125f);
        }
        p.processBlock(audio, midi);
        return audio;
    };
    const auto full = audition(1.f), half = audition(0.5f), silentPreview = audition(0.f);
    REQUIRE(full.getMagnitude(0, 0, 512) > .26f);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 512; ++i) {
            const float dry = ch == 0 ? .25f : -.125f;
            CHECK(silentPreview.getSample(ch, i) == dry);
            CHECK(std::abs(2 * half.getSample(ch, i) - full.getSample(ch, i) - dry) < 1.e-6f);
        }
}

TEST_CASE("Playing back a recording's near-silence does no denormal arithmetic", "[host]") {
    Processor p;
    p.prepareToPlay(48000, 512);
    Clip clip{{120, 4, 4}, 1, {}};
    clip.sampleRate = 48000;
    clip.audio.assign(96000, 1.e-40f);
    p.preview.start(clip, 48000);
    juce::AudioBuffer<float> audio(2, 512);
    audio.clear();
    juce::MidiBuffer midi;
    p.processBlock(audio, midi);
    REQUIRE(p.preview.position.load() > 0);
    // Denormal arithmetic would leave denormals here, at about twenty times the cost on x86.
    for (int ch : {0, 1})
        for (int i = 0; i < audio.getNumSamples(); ++i)
            REQUIRE(std::bit_cast<std::uint32_t>(audio.getSample(ch, i)) == 0u);
}

TEST_CASE("A mono track reaches both sides of a stereo output", "[host]") {
    afterbar::Processor processor;
    const auto take = hba::host::playMonoToStereo(processor);
    REQUIRE(take.auListsIt);
    REQUIRE(take.accepted);
    REQUIRE(take.outputChannels == 2);
    REQUIRE(take.finite);
    REQUIRE(take.rmsLeft > 0.25);
    REQUIRE(take.rmsRight == take.rmsLeft);
}

TEST_CASE("Bypass preserves each dry sample on both outputs of a mono track", "[host]") {
    afterbar::Processor processor;
    auto layout = processor.getBusesLayout();
    layout.inputBuses.set(0, juce::AudioChannelSet::mono());
    layout.outputBuses.set(0, juce::AudioChannelSet::stereo());
    REQUIRE(processor.setBusesLayout(layout));
    processor.prepareToPlay(48000, 64);
    juce::AudioBuffer<float> audio(2, 64);
    audio.clear();
    audio.setSample(0, 17, -0.5f);
    audio.setSample(1, 23, 0.25f);
    juce::MidiBuffer midi;
    processor.processBlockBypassed(audio, midi);
    for (int i = 0; i < audio.getNumSamples(); ++i)
        for (int ch : {0, 1})
            REQUIRE(audio.getSample(ch, i) == (i == 17 ? -0.5f : 0.0f));
    processor.releaseResources();
}

TEST_CASE("Bypass releases the note and the bend Afterbar is sending, and passes incoming MIDI on",
          "[host][midi-out]") {
    Processor p;
    Transport head;
    head.info.setBpm(120.);
    head.info.setPpqPosition(0.);
    head.info.setIsPlaying(true);
    p.setPlayHead(&head);
    p.prepareToPlay(48000, 256);
    Song s;
    Clip c{s.grid, 1, {{0, 57, 3000, 84}}};
    c.bends = {{0, 12288}, {3000, 8192}};
    s.lane().a = std::make_shared<Clip>(c);
    s.lane().channel = 3;
    p.output.publish(s, Send::focus);
    juce::AudioBuffer<float> audio(2, 256);
    audio.clear();
    using Events = std::vector<std::vector<int>>;
    // Channel and pitch wheel, or channel, key and velocity, after the sample each falls on.
    auto block = [&](int index, bool bypassed, juce::MidiBuffer midi = {}) {
        head.info.setPpqPosition(index * 256 / 24000.);
        bypassed ? p.processBlockBypassed(audio, midi) : p.processBlock(audio, midi);
        Events events;
        for (auto e : midi) {
            const auto m = e.getMessage();
            if (m.isPitchWheel())
                events.push_back({e.samplePosition, m.getChannel(), m.getPitchWheelValue()});
            else
                events.push_back(
                    {e.samplePosition, m.getChannel(), m.getNoteNumber(), m.isNoteOn() ? m.getVelocity() : 0});
        }
        return events;
    };
    const Events start{{0, 3, 12288}, {0, 3, 57, 84}};
    REQUIRE(block(0, false) == start);
    REQUIRE(block(1, false).empty());
    // The same key on the same channel, at the sample the releases take: they go first, or they would end it.
    juce::MidiBuffer played;
    played.addEvent(juce::MidiMessage::noteOn(3, 57, juce::uint8(90)), 0);
    CHECK(block(2, true, played) == Events{{0, 3, 8192}, {0, 3, 57, 0}, {0, 3, 57, 90}});
    CHECK(block(3, true).empty());
    CHECK(block(4, true, played) == Events{{0, 3, 57, 90}});
    // The clip is still at the same note when the bypass ends.
    auto resumed = block(5, false);
    std::ranges::sort(resumed);
    auto expected = start;
    std::ranges::sort(expected);
    CHECK(resumed == expected);
    p.setPlayHead(nullptr);
}

TEST_CASE("Bypass passes a dense MIDI block as it came and releases its notes in the next with room",
          "[host][midi-out]") {
    Processor p;
    Transport head;
    head.info.setBpm(120.);
    head.info.setPpqPosition(0.);
    head.info.setIsPlaying(true);
    p.setPlayHead(&head);
    p.prepareToPlay(48000, 256);
    Song s;
    s.lane().a = std::make_shared<Clip>(Clip{s.grid, 1, {{0, 57, 3000, 84}, {0, 64, 3000, 84}}});
    s.lane().channel = 3;
    p.output.publish(s, Send::focus);
    juce::AudioBuffer<float> audio(2, 256);
    audio.clear();
    juce::MidiBuffer started;
    p.processBlock(audio, started);
    REQUIRE(started.getNumEvents() == 2);

    // The two releases take 18 bytes: beside 226 controllers they no longer fit the 2048 the wrappers reserve.
    juce::MidiBuffer dense;
    for (int i = 0; i < 226; ++i)
        dense.addEvent(juce::MidiMessage::controllerEvent(1, 74, i % 128), i);
    auto passed = dense;
    p.processBlockBypassed(audio, passed);
    CHECK(passed.data == dense.data);

    const juce::uint8 sysex[]{0xf0, 0x7d, 1, 2, 3, 4, 0xf7};
    juce::MidiBuffer roomy;
    roomy.addEvent(sysex, int(sizeof(sysex)), 0);
    for (int i = 0; i < 224; ++i)
        roomy.addEvent(juce::MidiMessage::controllerEvent(1, 74, i % 128), i);
    const int incoming = roomy.data.size();
    p.processBlockBypassed(audio, roomy);
    CHECK(roomy.getNumEvents() == 2 + 1 + 224);
    CHECK(roomy.data.size() == incoming + 18);
    CHECK(roomy.data.size() <= 2048);
    auto event = roomy.begin();
    for (int key : {57, 64}) {
        CHECK((*event).getMessage().isNoteOff());
        CHECK((*event).getMessage().getNoteNumber() == key);
        ++event;
    }
    CHECK((*event).getMessage().isSysEx());
    p.setPlayHead(nullptr);
}

TEST_CASE("The print sheet follows the quieter input during host bypass", "[host]") {
    afterbar::Processor processor;
    processor.monitor.enabled = true;
    const auto take = hba::host::meterBypassed(processor, [&](float) {
        hba::host::MeterFrame frame;
        frame.inLeftDb = juce::Decibels::gainToDecibels(processor.monitor.left.takePeak());
        frame.inRightDb = juce::Decibels::gainToDecibels(processor.monitor.right.takePeak());
        return frame;
    });
    REQUIRE(*take.played.inLeftDb > take.passingDb);
    CHECK(std::abs(*take.bypassed.inLeftDb - take.passingDb) < 0.05f);
    CHECK(std::abs(*take.bypassed.inRightDb - take.passingDb) < 0.05f);
}
