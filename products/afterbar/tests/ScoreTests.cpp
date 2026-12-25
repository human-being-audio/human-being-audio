// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The notes, wheels and drum keys of a score, as they are edited, auditioned and sent as MIDI.

#include "Helpers.h"
#include "Roll.h"

using namespace afterbar;
using namespace afterbar::test;

TEST_CASE("Audition leaves a leading beat of rest silent, then sounds and stops at note-off") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.prepareToPlay(48000, 48000);
    p.preview.start({{120, 4, 4}, 1, {{960, 69, 480, 96}}}, 48000);
    juce::AudioBuffer<float> audio(2, 48000);
    audio.clear();
    juce::MidiBuffer midi;
    p.processBlock(audio, midi);
    CHECK(audio.getMagnitude(0, 0, 24000) == 0.f);
    CHECK(audio.getMagnitude(1, 24000, 12000) > 0.03f);
    CHECK(audio.getMagnitude(0, 36000, 12000) == 0.f);
    CHECK(midi.isEmpty());
    p.preview.stop();
    audio.clear();
    p.processBlock(audio, midi);
    CHECK(p.preview.position.load() == -1);
}

TEST_CASE("An octave correction is one undo step and never mutates the input") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    Song s;
    s.lane().add({{120, 4, 4}, 1, {{0, 81, 72, 100}}}, "Octave");
    s.lane().a = s.lane().selected();
    p.book.restore(s);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* roll = dynamic_cast<Roll*>(test::byId(*editor, "Piano roll"));
    REQUIRE(roll);
    roll->selected = 0;
    CHECK(roll->keyPressed(juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier, 0)));
    CHECK(p.book.get().lane().selected()->notes.front().pitch == 69);
    CHECK(p.book.get().lane().a->notes.front().pitch == 81);
    auto* undo = dynamic_cast<juce::TextButton*>(test::byId(*editor, "Undo"));
    REQUIRE(undo);
    REQUIRE(undo->isEnabled());
    undo->onClick();
    CHECK(p.book.get().lane().selected()->notes.front().pitch == 81);
}

TEST_CASE("Finding the edited note matches pitch, onset, duration and velocity") {
    const Clip clip{{120, 4, 4}, 1, {{0, 48, 111, 110}, {0, 60, 111, 110}, {115, 60, 111, 110}}};
    const auto begin = clip.notes.begin(), end = clip.notes.end();
    CHECK(clip.findNote({0, 60, 111, 110}) == begin + 1);
    CHECK(clip.findNote({115, 60, 111, 110}) == begin + 2);
    CHECK(clip.findNote({115, 60, 111, 109}) == end);
    CHECK(clip.findNote({115, 60, 110, 110}) == end);
}

TEST_CASE("VST MIDI output follows Live PPQ, channel selection, loop wrap and stopping", "[midi-out]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    REQUIRE(p.producesMidi());
    Transport head;
    head.info.setBpm(120.);
    head.info.setIsPlaying(true);
    p.setPlayHead(&head);
    p.prepareToPlay(48000, 256);
    Song s;
    s.lane().channel = 7;
    s.lane().add({s.grid, 1, {{3, 50, 4, 84}, {3820, 52, 20, 98}}}, "Bass");
    s.lanes[0].add({s.grid, 1, {{0, 38, 160, 95}}}, "Hit");
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer buffer;
    using Event = std::array<int, 4>;
    auto block = [&](double ppq) {
        head.info.setPpqPosition(ppq);
        buffer.clear();
        p.processBlock(audio, buffer);
        std::vector<Event> events;
        for (auto event : buffer) {
            auto m = event.getMessage();
            events.push_back(
                {event.samplePosition, m.getChannel(), m.getNoteNumber(), m.isNoteOn() ? m.getVelocity() : 0});
        }
        return events;
    };
    CHECK(block(0).empty());
    p.output.publish(s, Send::focus);
    CHECK(block(0) == std::vector<Event>{{75, 7, 50, 84}, {175, 7, 50, 0}});
    CHECK(block(4. - 100. / 24000.) == std::vector<Event>{{0, 7, 52, 98}, {100, 7, 52, 0}, {175, 7, 50, 84}});
    p.output.publish(s, Send::all);
    CHECK(block(0) == std::vector<Event>{{0, 7, 50, 0}, {0, 10, 38, 95}, {75, 7, 50, 84}, {175, 7, 50, 0}});
    head.info.setIsPlaying(false);
    CHECK(block(0) == std::vector<Event>{{0, 10, 38, 0}});
    CHECK(block(0).empty());
    p.setPlayHead(nullptr);
}

TEST_CASE("Wheel messages survive MIDI interchange, host output and transport stop", "[wheel]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    Transport head;
    head.info.setIsPlaying(true);
    head.info.setBpm(120.);
    head.info.setPpqPosition(0.);
    p.setPlayHead(&head);
    p.prepareToPlay(48000, 512);
    Song s;
    Clip c{s.grid, 1, {{0, 69, 400, 98}}};
    c.bends = {{6, 12288}, {400, 8192}};
    s.lane().a = std::make_shared<Clip>(c);
    REQUIRE(readMidi(bandMidi(s), {}).bends == c.bends);
    p.output.publish(s, Send::focus);
    juce::AudioBuffer<float> audio(2, 512);
    audio.clear();
    juce::MidiBuffer midi;
    p.processBlock(audio, midi);
    auto wheels = [&] {
        std::vector<std::pair<int, int>> result;
        for (auto e : midi)
            if (e.getMessage().isPitchWheel())
                result.emplace_back(e.samplePosition, e.getMessage().getPitchWheelValue());
        return result;
    };
    CHECK(wheels() == std::vector<std::pair<int, int>>{{150, 12288}});
    head.info.setIsPlaying(false);
    p.processBlock(audio, midi);
    CHECK(wheels() == std::vector<std::pair<int, int>>{{0, 8192}});
    p.setPlayHead(nullptr);
}

TEST_CASE("Guide playback follows pitch movement without changing note duration", "[wheel]") {
    Clip c{{120, 4, 4}, 1, {{0, 69, 3600, 96}}};
    c.bends = {{960, 16383}, {3000, 8192}};
    Preview preview;
    preview.start(c, 48000);
    std::vector<float> data(96000);
    preview.mix(data.data(), nullptr, int(data.size()), 48000);
    int crossings = 0;
    for (int i = 24001; i < 72000; ++i)
        if (data[size_t(i - 1)] <= 0 && data[size_t(i)] > 0)
            ++crossings;
    CHECK(crossings >= 492);
    CHECK(crossings <= 496);
    CHECK(data[90001] == 0);
}

TEST_CASE("Each host MIDI event belongs to exactly one block even at half-sample boundaries",
          "[midi-out][host-boundary]") {
    Song s;
    s.grid = {160, 4, 4};
    s.lane().add({s.grid, 4, {{9293, 77, 480, 105}}}, "Upper chord");
    for (int rate : {96000, 44100, 48000}) {
        for (int block : {127, 512}) {
            CAPTURE(rate, block);
            MidiOut out;
            out.publish(s, Send::focus);
            std::vector<std::pair<int, int>> events;
            for (int base = 0; base < 6 * rate; base += block) {
                auto n = out.render({true, 160, 16. * base / (6 * rate), 0, 4, 4}, rate, block);
                for (int i = 0; i < n; ++i)
                    events.emplace_back(base + out.messages[size_t(i)].sample, out.messages[size_t(i)].velocity);
            }
            REQUIRE(events.size() == 2);
            CHECK(events[0].second == 105);
            CHECK(events[1].second == 0);
            CHECK(std::abs(events[0].first - 9293. * rate / 2560) <= .5);
            CHECK(std::abs(events[1].first - 9773. * rate / 2560) <= .5);
        }
    }
}

TEST_CASE("A change to the brief cannot retrigger a sustained note", "[midi-out]") {
    Processor p;
    Song s;
    s.send = Send::focus;
    s.lane().add({s.grid, 1, {{0, 50, 480, 84}}}, "Bass");
    p.syncOutput(s);
    Clock clock{true, 120, 0, 0, 4, 4};
    REQUIRE(p.output.render(clock, 48000, 120) == 1);
    s.brief = "Change articulation";
    p.syncOutput(s);
    clock.ppq = .005;
    REQUIRE(p.output.render(clock, 48000, 120) == 0);
}

TEST_CASE("End a free wheel before the following phrase and block scores too dense for a host block", "[midi-out]") {
    Song s;
    Clip a{s.grid, 1, {{0, 54, 960, 100}}};
    a.bends = {{480, 4112}};
    Clip next{s.grid, 1, {{0, 55, 960, 100}}};
    CHECK(joined({&a, &next}).bends == std::vector<Bend>{{480, 4112}, {3840, 8192}});
    s.lane().a = std::make_shared<Clip>(a);
    s.lane().add(next, "Second", {}, 0, 0);
    CHECK(readMidi(bandMidi(s, true), {}).bends == std::vector<Bend>{{480, 4112}, {3840, 8192}});
    Clip chord{s.grid, 1};
    for (int k = 0; k < 128; ++k)
        chord.notes.push_back({0, k, 128, 89});
    s.lane().add(chord, "Dense");
    MidiOut out;
    out.publish(s, Send::focus);
    auto count = out.render({true, 120, 0, 0, 4, 4}, 48000, 256);
    REQUIRE(count <= int(out.messages.size()));
    CHECK(out.overflow.load());
    int balance = 0;
    for (int i = 0; i < count; ++i)
        balance += out.messages[size_t(i)].velocity ? 1 : -1;
    CHECK(balance == 0);
    CHECK(out.render({true, 120, .01, 0, 4, 4}, 48000, 256) == 0);
}

TEST_CASE("A part's displayed instrument range rescales the same slide in VST and in both MIDI exports",
          "[bend-range]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.prepareToPlay(48000, 256);
    Song s;
    Clip c{s.grid, 1, {{0, 69, 400, 100}}};
    c.bends = {{2, 12288}, {5, 4096}, {8, 8192}};
    s.lane().a = std::make_shared<Clip>(c);
    s.send = Send::focus;
    p.syncOutput(s);
    p.book.restore(s);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    dynamic_cast<juce::Button&>(*test::byId(*editor, juce::String(s.focus + 1) + " lane")).onClick();
    auto* menu = dynamic_cast<juce::ComboBox*>(test::byId(*editor, "Bend range"));
    REQUIRE(menu);
    CHECK(menu->getText().contains(juce::String::fromUTF8("±2 st")));
    menu->setSelectedId(12, juce::sendNotificationSync);
    CHECK(menu->getText().contains(juce::String::fromUTF8("±12 st")));
    auto changed = readSong(saveSong(p.book.get()));
    REQUIRE(changed.lane().selected()->bends == c.bends);
    CHECK(readMidi(bandMidi(changed), {}).bends == std::vector<Bend>{{2, 8875}, {5, 7509}, {8, 8192}});
    CHECK(readMidi(midiFile(c, 7, changed.lane().bendRange), {}).bends ==
          std::vector<Bend>{{2, 8875}, {5, 7509}, {8, 8192}});
    Clip wide = c;
    wide.bendRange = 12;
    CHECK_THROWS(midiFile(wide, 1, 2));
    REQUIRE(p.output.render({true, 120, 0, 0, 4, 4}, 48000, 256) == 4);
    CHECK(p.output.messages[1].velocity == 8875);
    CHECK(p.output.messages[2].velocity == 7509);
    CHECK(p.output.messages[3].velocity == 8192);
    dynamic_cast<juce::Button*>(test::byId(*editor, "Undo"))->onClick();
    CHECK(menu->getSelectedId() == 2);
}

TEST_CASE("A drum destination is shared by MIDI out, single clip, band and full song and leaves source notes alone",
          "[drum-map]") {
    Song s;
    s.focus = 0;
    auto& lane = s.lane();
    Clip hits{{120, 4, 4}, 1, {{0, 36, 107, 98}, {215, 42, 52, 66}, {832, 49, 58, 105}}};
    hits.drums = true;
    lane.a = std::make_shared<Clip>(hits);
    lane.kit = drums::Map{drums::Kit::bfd3};
    auto expected = hits.notes;
    expected[0].pitch = 24;
    expected[1].pitch = 30;
    expected[2].pitch = 72;
    CHECK(readMidi(laneMidi(lane, *lane.a), {}).notes == expected);
    s.lanes[1].a = std::make_shared<Clip>(Clip{{120, 4, 4}, 1, {{0, 36, 205, 82}}});
    for (bool full : {false, true}) {
        auto parts = splitMidi(bandMidi(s, full), {});
        REQUIRE(parts.size() == 2);
        CHECK(parts[0].clip->notes == expected);
        CHECK(parts[0].channel == 10);
        CHECK(parts[1].clip->notes == s.lanes[1].a->notes);
    }
    MidiOut out;
    out.publish(s, Send::focus);
    REQUIRE(out.render({true, 120., 0, 0, 4, 4}, 48000, 256) == 1);
    CHECK(out.messages[0].pitch == 24);
    lane.kit.custom[36] = 0;
    out.publish(s, Send::focus);
    REQUIRE(out.render({true, 120., .01066666667, 0, 4, 4}, 48000, 256) == 2);
    CHECK(out.messages[0].velocity == 0);
    CHECK(out.messages[0].pitch == 24);
    CHECK(out.messages[1].pitch == 0);
    CHECK(out.messages[1].velocity == 98);
    CHECK(lane.a->notes == hits.notes);
    CHECK(timeline(s, Listen::clip).front().clip == lane.a);
    auto state = saveSong(s);
    auto restored = readSong(state);
    CHECK(restored.lane().kit == lane.kit);
    CHECK(saveSong(restored) == state);
    CHECK(readMidi(laneMidi(restored.lane(), *restored.lane().a), {}).notes[0].pitch == 0);
    auto j = nlohmann::json::from_cbor(state);
    for (auto bad : {-1, 10, 256}) {
        j["tracks"][0]["kit"] = bad;
        CHECK_THROWS(readSong(nlohmann::json::to_cbor(j)));
    }
    lane.voice = Voice::mono;
    CHECK(readMidi(laneMidi(lane, *lane.a), {}).notes == hits.notes);
}

TEST_CASE("Every GM hit leaves a drum part on every kit, on a key that kit plays", "[drum-map][drag]") {
    Song s;
    s.focus = 0;
    auto& lane = s.lane();
    Clip hits{{120, 4, 4}, 1};
    hits.drums = true;
    for (int gm = 35; gm <= 81; ++gm)
        hits.notes.push_back({(gm - 35) * 80, gm, 60, 90});
    lane.a = std::make_shared<Clip>(hits);
    for (int k = 0; k < drums::count; ++k) {
        INFO(drums::names[size_t(k)]);
        lane.kit = drums::Map{drums::Kit(k)};
        std::vector<Note> sent;
        REQUIRE_NOTHROW(sent = readMidi(laneMidi(lane, *lane.a), {}).notes);
        REQUIRE(sent.size() == hits.notes.size());
        for (size_t i = 0; i < sent.size(); ++i) {
            const auto hit = hits.notes[i];
            INFO("GM " << hit.pitch << " sent on " << sent[i].pitch);
            CHECK(sent[i].tick == hit.tick);
            CHECK(sent[i].length == hit.length);
            CHECK(sent[i].velocity == hit.velocity);
            if (const int own = lane.kit.output(hit.pitch); own >= 0)
                CHECK(sent[i].pitch == own);
            else
                CHECK(std::any_of(hits.notes.begin(), hits.notes.end(),
                                  [&](Note n) { return lane.kit.output(n.pitch) == sent[i].pitch; }));
        }
        CHECK(readMidi(bandMidi(s), {}).notes == sent);
        MidiOut out;
        CHECK_NOTHROW(out.publish(s, Send::all));
    }
}

TEST_CASE("Hits that meet on one key and keys no kit names still leave, without a stuck note", "[drum-map][drag]") {
    Song s;
    s.focus = 0;
    auto& lane = s.lane();
    lane.kit = drums::Map{drums::Kit::chromatic};
    auto sent = [&](std::vector<Note> notes) {
        lane.a = std::make_shared<Clip>(Clip{{120, 4, 4}, 1, std::move(notes)});
        auto file = readMidi(laneMidi(lane, *lane.a), {}).notes;
        CHECK(readMidi(bandMidi(s), {}).notes == file);
        MidiOut out;
        CHECK_NOTHROW(out.publish(s, Send::all));
        return file;
    };
    using Notes = std::vector<Note>;
    lane.kit.custom[81] = 36;
    CHECK(sent({{0, 36, 900, 98}, {100, 81, 52, 66}}) == Notes{{0, 36, 100, 98}, {100, 36, 52, 66}});
    CHECK(sent({{0, 36, 900, 60}, {0, 81, 52, 99}}) == Notes{{0, 36, 52, 99}});
    CHECK(sent({{0, 36, 900, 99}, {0, 81, 52, 60}}) == Notes{{0, 36, 900, 99}});
    lane.kit.custom[81] = 127;
    CHECK(sent({{0, 36, 900, 98}, {100, 81, 52, 66}}) == Notes{{0, 36, 900, 98}, {100, 127, 52, 66}});
    CHECK(sent({{0, 96, 50, 80}, {100, 24, 50, 80}}) == Notes{{0, 96, 50, 80}, {100, 24, 50, 80}});
}

TEST_CASE("Changing sound context does not retrigger held outgoing MIDI or reset pitch", "[print]") {
    for (bool device : {false, true}) {
        Song song;
        auto& lane = song.lane();
        auto midi = std::make_shared<Clip>(Clip{song.grid, 1, {{0, 60, 1400, 112}}});
        midi->bends = {{0, 10000}};
        lane.a = midi;
        MidiOut out;
        out.publish(song, Send::focus, device);
        auto render = [&](int tick) {
            return out.render({true, 120, tick / double(resolution), 0., 4, 4}, 48000, 24000);
        };
        CHECK(render(0) == 2);
        lane.setSound(std::make_shared<Clip>(Clip{song.grid, 1, {}, std::vector<float>(16000, .2f), 8000}),
                      SoundUse::full);
        out.publish(song, Send::focus, device);
        REQUIRE(render(960) == 1);
        CHECK(out.messages[0].pitch == 60);
        CHECK(out.messages[0].sample == 11000);
        CHECK(out.messages[0].velocity == 0);
    }
}

TEST_CASE("Last bar audition begins on the uploaded frame across device rates and rejects a silent slice", "[print]") {
    Song song;
    auto& lane = song.lane();
    Grid grid{137, 4, 4};
    lane.a = std::make_shared<Clip>(Clip{grid, 2, {{0, 60, 250, 98}}});
    const size_t frame = size_t(std::round(48000. * 240 / 137));
    auto sound =
        std::make_shared<Clip>(Clip{grid, 2, {}, std::vector<float>(size_t(std::round(48000. * 480 / 137))), 48000});
    sound->audio[0] = .5f;
    CHECK_THROWS(lane.setSound(sound, SoundUse::last));
    sound->audio[frame] = .8f;
    lane.setSound(sound, SoundUse::last);
    CHECK(lane.a->soundStart() == frame);
    Preview preview;
    preview.start(Timeline{{sound, 0, 0, 0}}, 44100, grid.ticks(), true);
    CHECK_FALSE(preview.ready());
    float sample = 0;
    CHECK(preview.mix(&sample, nullptr, 1, 44100));
    CHECK(preview.ready());
    CHECK(sample > .30f);
}
