// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Find.h"
#include "Shots.h"
#include "Compose.h"
#include "Processor.h"
#include "Studio.h"
#include <catch2/catch_test_macros.hpp>
#include <juce_gui_basics/juce_gui_basics.h>

using namespace afterbar;

namespace {
struct Playhead : juce::AudioPlayHead {
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    PositionInfo info;
};
using Window = std::unique_ptr<juce::AudioProcessorEditor>;

template <typename T = juce::Button> T& control(juce::Component& root, const char* id) {
    INFO(id);
    auto* c = dynamic_cast<T*>(test::byId(root, id));
    REQUIRE(c);
    REQUIRE(c->isVisible());
    REQUIRE(c->isEnabled());
    return *c;
}
template <class Ready> void untilUI(Ready ready) {
    auto end = juce::Time::getMillisecondCounterHiRes() / 1000. + 1.;
    while (!ready() && juce::Time::getMillisecondCounterHiRes() / 1000. < end)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    REQUIRE(ready());
}

// Two bars on GM: a groove of kick, snare, side stick and hats, then one of every other hit a drum kit sends.
Clip groove() {
    Clip c{{120, 4, 4}, 2};
    c.drums = true;
    for (int step = 0; step < 16; ++step) {
        const int tick = step * 240;
        if (step % 8 == 0 || step == 11)
            c.notes.push_back({tick, 36, 120, 112});
        if (step % 8 == 4)
            c.notes.push_back({tick, 38, 120, 104});
        if (step == 7 || step == 15)
            c.notes.push_back({tick, 37, 60, 48});
        c.notes.push_back({tick, step == 14 ? 46 : 42, 60, step % 2 ? 62 : 90});
    }
    int tick = 3840;
    for (int pitch : {35, 39, 40, 41, 43, 44, 45, 47, 48, 49, 50, 51, 53, 57, 59}) {
        c.notes.push_back({tick, pitch, 120, 96});
        tick += 240;
    }
    return c;
}
// A GM file of the groove with GM System On before its first note, as a GM sequencer writes one.
Bytes withSystemOn(const Clip& c) {
    const auto plain = midiFile(c, 10);
    juce::MemoryInputStream in(plain.data(), plain.size(), false);
    juce::MidiFile file;
    REQUIRE(file.readFrom(in));
    juce::MidiMessageSequence track(*file.getTrack(0));
    const juce::uint8 on[] = {0x7e, 0x7f, 0x09, 0x01};
    track.addEvent(juce::MidiMessage::createSysExMessage(on, 4), 0);
    track.sort();
    juce::MidiFile out;
    out.setTicksPerQuarterNote(file.getTimeFormat());
    out.addTrack(track);
    juce::MemoryOutputStream bytes;
    REQUIRE(out.writeTo(bytes));
    auto* first = static_cast<const std::uint8_t*>(bytes.getData());
    return Bytes(first, first + bytes.getDataSize());
}
// The hits a map plays on a key of their own, so each comes back as itself. A wrong entry in a kit's table would leave
// its hit out here without a failure, so the Addictive Drums 2 case below names the hits its fixture must hold.
Clip known(Clip c, const drums::Map& map) {
    std::erase_if(c.notes, [&](Note n) {
        const int key = map.output(n.pitch);
        return key < 0 || map.input(key) != n.pitch;
    });
    return c;
}
Lane drumPart(const drums::Map& map) {
    Lane lane{"Drums", 10, Voice::drums};
    lane.kit = map;
    return lane;
}
Song songWith(const drums::Map& map) {
    Song s;
    s.focus = 0;
    s.lanes[0].kit = map;
    return s;
}
void drop(juce::AudioProcessorEditor& editor, const Bytes& bytes) {
    juce::TemporaryFile file(".mid");
    REQUIRE(file.getFile().replaceWithData(bytes.data(), bytes.size()));
    dynamic_cast<juce::FileDragAndDropTarget&>(editor).filesDropped({file.getFile().getFullPathName()}, 0, 0);
}
const drums::Map addictive{drums::Kit::addictiveDrums};
} // namespace

TEST_CASE("A file in a kit's keys imported onto a part with that kit is stored as GM and goes back out as it came",
          "[kit-in]") {
    for (int i = 0; i < drums::count; ++i) {
        const drums::Map map{drums::Kit(i)};
        INFO(drums::names[size_t(i)]);
        const auto gm = known(groove(), map);
        auto lane = drumPart(map);
        const auto file = laneMidi(lane, gm);
        auto parts = splitMidi(file, {});
        REQUIRE(parts.size() == 1);
        lane.a = parts.front().clip;
        const auto note = lane.readThroughKit(0).said;
        CHECK(lane.a->notes == gm.notes);
        CHECK(laneMidi(lane, *lane.a) == file);
        CHECK(note == (map == drums::Map{} ? "" : "Read as " + std::string(drums::names[size_t(i)]) + " keys."));
    }
}

TEST_CASE("An Addictive Drums 2 groove dropped on its part reads as GM, and on a GM part stays as it came",
          "[kit-in]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto gm = known(groove(), addictive);
    auto file = laneMidi(drumPart(addictive), gm);
    const auto played = splitMidi(file, {}).front().clip->notes;
    REQUIRE(played != gm.notes);
    for (int hit : {36, 37, 38, 39, 42, 46, 49, 51})
        REQUIRE(std::ranges::any_of(gm.notes, [&](Note n) { return n.pitch == hit; }));
    bool kit = true;
    SECTION("Addictive Drums 2 part") {}
    SECTION("Live Rack / GM part") { kit = false; }
    Processor p;
    p.prepareToPlay(48000, 256);
    auto start = songWith(kit ? addictive : drums::Map{});
    start.lanes[1].a = std::make_shared<Clip>(Clip{{120, 4, 4}, 1, {{0, 36, 205, 82}}});
    p.book.restore(start);
    Window editor(p.createEditor());
    drop(*editor, file);
    auto song = p.book.get();
    REQUIRE(song.lanes[0].a);
    CHECK(song.lanes[0].a->drums);
    if (!kit) {
        CHECK(song.lanes[0].a->notes == played);
        CHECK_FALSE(editor->getDescription().contains("Read as"));
        return;
    }
    CHECK(song.lanes[0].a->notes == gm.notes);
    CHECK(laneMidi(song.lanes[0], *song.lanes[0].a) == file);
    CHECK(editor->getDescription().endsWith("Read as Addictive Drums 2 keys."));
    song.lanes[0].kit = drums::Map{drums::Kit::bfd3};
    p.book.push(song);
    CHECK(p.book.get().lanes[0].a->notes == gm.notes);
    p.book.undo();
    p.book.undo();
    CHECK(p.book.get() == start);
}

TEST_CASE("A part a drum file turns into drums takes the kit chosen last and is read through it", "[kit-in]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto gm = known(groove(), addictive);
    const auto file = laneMidi(drumPart(addictive), gm);
    Processor p;
    p.prepareToPlay(48000, 256);
    p.lastKit.set(addictive.kit);
    Song start;
    start.focus = 1;
    start.lanes[0].a = std::make_shared<Clip>(Clip{{120, 4, 4}, 1, {{0, 36, 205, 82}}});
    REQUIRE(start.lanes[1].voice != Voice::drums);
    p.book.restore(start);
    Window editor(p.createEditor());
    drop(*editor, file);
    const auto song = p.book.get();
    REQUIRE(song.lanes[1].a);
    CHECK(song.lanes[1].voice == Voice::drums);
    CHECK(song.lanes[1].kit == addictive);
    CHECK(song.lanes[1].a->notes == gm.notes);
    CHECK(song.lanes[0].kit == drums::Map{});
    CHECK(editor->getDescription().endsWith("Read as Addictive Drums 2 keys."));
}

TEST_CASE("A file on another channel dropped on a drum part becomes a drum clip read through its kit", "[kit-in]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto gm = known(groove(), addictive);
    auto pitched = drumPart(addictive);
    pitched.channel = 1;
    const auto file = laneMidi(pitched, gm);
    REQUIRE_FALSE(splitMidi(file, {}).front().clip->drums);
    Processor p;
    p.prepareToPlay(48000, 256);
    p.book.restore(songWith(addictive));
    Window editor(p.createEditor());
    drop(*editor, file);
    const auto song = p.book.get();
    REQUIRE(song.lanes[0].a);
    CHECK(song.lanes[0].a->drums);
    CHECK(song.lanes[0].a->notes == gm.notes);
}

TEST_CASE("A band file reads its drum track through the drum part's kit and names the part", "[kit-in]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto gm = known(groove(), addictive);
    auto band = songWith(addictive);
    band.lanes[0].a = std::make_shared<Clip>(gm);
    band.lanes[1].a = std::make_shared<Clip>(Clip{{120, 4, 4}, 2, {{0, 36, 205, 82}}});
    Processor p;
    p.prepareToPlay(48000, 256);
    p.book.restore(songWith(addictive));
    Window editor(p.createEditor());
    drop(*editor, bandMidi(band));
    auto song = p.book.get();
    REQUIRE(song.lanes[0].a);
    CHECK(song.lanes[0].a->notes == gm.notes);
    CHECK(song.lanes[1].a->notes == band.lanes[1].a->notes);
    CHECK(editor->getDescription().endsWith("Drums read as Addictive Drums 2 keys."));
}

TEST_CASE("A phrase given a drum voice on the first screen is read through its part's kit", "[kit-in][welcome]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto gm = known(groove(), addictive);
    const auto file = laneMidi(drumPart(addictive), gm);
    const auto played = splitMidi(file, {}).front().clip->notes;
    Processor p;
    p.prepareToPlay(48000, 256);
    p.lastKit.set(addictive.kit);
    Window editor(p.createEditor());
    drop(*editor, file);
    auto& guide = control<juce::Component>(*editor, "First phrase");
    const auto review = p.book.get();
    REQUIRE(review.count() == 1);
    // Until the phrase is used the part is a GM one holding the file's own keys, so Undo and a saved session are true.
    CHECK(review.lane().kit == drums::Map{});
    CHECK(review.lane().a->notes == played);
    CHECK(control<juce::ComboBox>(guide, "Voicing").getText() == "Addictive Drums 2");
    control<juce::ComboBox>(guide, "Voicing")
        .setSelectedId(voiceItem(Voice::drums, addictive.kit), juce::sendNotificationSync);
    control(guide, "Use phrase").onClick();
    auto song = p.book.get();
    REQUIRE(song.lane().a);
    CHECK(song.lane().voice == Voice::drums);
    CHECK(song.lane().kit == addictive);
    CHECK(song.lane().a->notes == gm.notes);
    CHECK(editor->getDescription().endsWith("Read as Addictive Drums 2 keys."));
    p.book.undo();
    CHECK(p.book.get() == review);
}

TEST_CASE("A recording onto a drum part reads through its kit, and a key the kit does not name is kept and named once",
          "[kit-in][handoff]") {
    juce::ScopedJuceInitialiser_GUI gui;
    bool kit = true;
    SECTION("Addictive Drums 2 part") {}
    SECTION("Live Rack / GM part") { kit = false; }
    Playhead head;
    head.info.setBpm(120.);
    head.info.setIsPlaying(false);
    head.info.setPpqPositionOfLastBarStart(8.);
    head.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
    head.info.setPpqPosition(8.);
    Processor p;
    p.setPlayHead(&head);
    p.prepareToPlay(48000, 256);
    auto s = songWith(kit ? addictive : drums::Map{});
    s.lanes[1].a = std::make_shared<Clip>(Clip{{120, 4, 4}, 1, {{0, 36, 205, 82}}});
    p.book.restore(s);
    Window editor(p.createEditor());
    control(*editor, "1 A").onClick();
    control(*editor, "Record MIDI").onClick();
    control<juce::ComboBox>(*editor, "Length").setSelectedId(1, juce::sendNotificationSync);
    control(*editor, "Arm").onClick();
    juce::AudioBuffer<float> audio(2, 256);
    audio.clear();
    juce::MidiBuffer midi;
    p.processBlock(audio, midi);
    REQUIRE(p.capture.state() == State::waiting);
    head.info.setIsPlaying(true);
    // Kick, Closed 1 Tip, Open Hit, Closed 2 Tip, Open B, Rimshot and two Flexi 2 Hit A, each held one block.
    const int played[] = {36, 49, 38, 51, 55, 37, 96, 96};
    for (int i = 0, block = 0; i < 96000; i += 256, ++block) {
        head.info.setPpqPosition(8. + i / 24000.);
        midi.clear();
        if (block % 40 == 0 && block / 40 < int(std::size(played)))
            midi.addEvent(juce::MidiMessage::noteOn(10, played[block / 40], juce::uint8(100)), 10);
        if (block % 40 == 1 && block / 40 < int(std::size(played)))
            midi.addEvent(juce::MidiMessage::noteOff(10, played[block / 40]), 10);
        p.processBlock(audio, midi);
    }
    REQUIRE(p.capture.state() == State::ready);
    untilUI([&] { return p.capture.state() == State::idle; });
    auto clip = p.book.get().lanes[0].a;
    REQUIRE(clip);
    std::vector<int> pitches;
    for (auto n : clip->notes)
        pitches.push_back(n.pitch);
    if (kit) {
        CHECK(pitches == std::vector<int>{36, 42, 38, 42, 46, 39, 96, 96});
        CHECK(editor->getDescription().endsWith(
            "Read as Addictive Drums 2 keys. Key 96 is not in this kit's map and reads as GM."));
    } else {
        CHECK(pitches == std::vector<int>(std::begin(played), std::end(played)));
        CHECK_FALSE(editor->getDescription().contains("Read as"));
    }
    p.setPlayHead(nullptr);
}

TEST_CASE("The request for the model names the GM hits of a groove that came in on kit keys", "[kit-in]") {
    const auto gm = known(groove(), addictive);
    auto lane = drumPart(addictive);
    lane.a = splitMidi(laneMidi(lane, gm), {}).front().clip;
    auto request = [](const Lane& drums) {
        Song s;
        s.focus = 0;
        s.bars = 2;
        s.lanes[0] = drums;
        return proposal(s, false).body;
    };
    const auto raw = request(lane);
    lane.readThroughKit(0);
    auto written = lane;
    written.a = std::make_shared<Clip>(gm);
    CHECK(request(lane) == request(written));
    CHECK(request(lane) != raw);
    CHECK(request(lane).find("[[0,36,120,112,0,42,60,90,") != std::string::npos);
    CHECK(raw.find("[[0,36,120,112,0,49,60,90,") != std::string::npos);
}

TEST_CASE("Kit keys that read as one hit share its notes, so the project still opens and exports", "[kit-in]") {
    auto lane = drumPart(addictive);
    Clip played{{120, 4, 4}, 1, {{0, 49, 480, 90}, {0, 51, 240, 100}, {240, 50, 480, 70}, {360, 52, 120, 60}}};
    played.drums = true;
    lane.a = std::make_shared<Clip>(played);
    CHECK(lane.readThroughKit(0).said == "Read as Addictive Drums 2 keys.");
    CHECK(lane.a->notes == std::vector<Note>{{0, 42, 240, 100}, {240, 42, 120, 70}, {360, 42, 120, 60}});
    Song s;
    s.lanes[0] = lane;
    const auto saved = saveSong(s);
    CHECK(readSong(saved).lanes[0].a->notes == lane.a->notes);
    CHECK(saveSong(readSong(saved)) == saved);
    CHECK_NOTHROW(laneMidi(lane, *lane.a));
}

TEST_CASE("Keys a kit does not name read as GM, are named once and go out as the kit plays those hits", "[kit-in]") {
    auto lane = drumPart(addictive);
    Clip played{{120, 4, 4}, 1, {{0, 36, 60, 100}, {240, 47, 60, 90}, {480, 96, 60, 80}, {720, 47, 60, 70}}};
    played.drums = true;
    lane.a = std::make_shared<Clip>(played);
    CHECK(lane.readThroughKit(0, true).said ==
          "Drums read as Addictive Drums 2 keys. Keys 47 and 96 are not in this kit's map and read as GM.");
    CHECK(lane.a->notes == played.notes);
    CHECK(lane.kit.output(47) == 69);
    CHECK(lane.kit.output(96) < 0);
}

TEST_CASE("A part's own assignments are reversed on the way in", "[kit-in]") {
    auto map = addictive;
    map.custom[42] = 51;
    map.custom[81] = 75;
    auto lane = drumPart(map);
    auto gm = known(groove(), map);
    gm.notes.push_back({7600, 81, 60, 70});
    const auto file = laneMidi(lane, gm);
    lane.a = splitMidi(file, {}).front().clip;
    CHECK(lane.readThroughKit(0).said == "Read as Addictive Drums 2 keys with your assignments.");
    CHECK(lane.a->notes == gm.notes);
    CHECK(laneMidi(lane, *lane.a) == file);
}

TEST_CASE("Only a drum part with a kit reads what enters it", "[kit-in]") {
    Clip played{{120, 4, 4}, 1, {{0, 49, 60, 100}}};
    for (auto voice : {Voice::poly, Voice::mono}) {
        Lane lane{"Keys", 1, voice};
        lane.kit = addictive;
        lane.a = std::make_shared<Clip>(played);
        const auto before = lane.a;
        CHECK(lane.readThroughKit(0).said.empty());
        CHECK(lane.a == before);
    }
    auto lane = drumPart({});
    lane.b = std::make_shared<Clip>(played);
    const auto before = lane.b;
    CHECK(lane.readThroughKit(1).said.empty());
    CHECK(lane.b == before);
}

TEST_CASE("A GM file dropped on an Addictive Drums 2 part reads through the kit, and one click reads it as GM",
          "[kit-in]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Clip gm{{120, 4, 4}, 1};
    gm.drums = true;
    for (int step = 0; step < 8; ++step) {
        gm.notes.push_back({step * 480, step % 4 == 2 ? 38 : 36, 120, 110});
        gm.notes.push_back({step * 480, step == 7 ? 46 : 42, 60, 80});
    }
    std::ranges::sort(gm.notes, [](Note x, Note y) { return std::pair(x.tick, x.pitch) < std::pair(y.tick, y.pitch); });
    Processor p;
    p.prepareToPlay(48000, 256);
    const auto start = songWith(addictive);
    p.book.restore(start);
    Window editor(p.createEditor());
    drop(*editor, midiFile(gm, 10));
    const auto kit = p.book.get();
    REQUIRE(kit.lanes[0].a);
    // Addictive Drums 2 plays a side stick on 42 and a crash on 46.
    CHECK(kit.lanes[0].a->notes != gm.notes);
    CHECK(editor->getDescription().endsWith("Read as Addictive Drums 2 keys."));
    auto& other = control(*editor, "Status action");
    CHECK(other.getButtonText() == "Read as GM instead");
    other.onClick();
    const auto read = p.book.get();
    CHECK(read.lanes[0].a->notes == gm.notes);
    CHECK(read.lanes[0].kit == addictive);
    CHECK(editor->getDescription() == "Read as GM.");
    CHECK(control(*editor, "Status action").getButtonText() == "Read as Addictive Drums 2 instead");
    p.book.undo();
    CHECK(p.book.get() == kit);
    p.book.undo();
    CHECK(p.book.get() == start);
}

TEST_CASE("The other reading is offered only until the project next changes", "[kit-in]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.prepareToPlay(48000, 256);
    p.book.restore(songWith(addictive));
    Window editor(p.createEditor());
    Clip gm{{120, 4, 4}, 1, {{0, 36, 120, 100}, {480, 42, 60, 80}}};
    gm.drums = true;
    drop(*editor, midiFile(gm, 10));
    auto* action = test::byId(*editor, "Status action");
    REQUIRE(action);
    CHECK(action->isVisible());
    auto changed = p.book.get();
    changed.lanes[0].mute = true;
    p.book.push(changed);
    dynamic_cast<juce::Timer&>(*editor).timerCallback();
    CHECK_FALSE(action->isVisible());
}

TEST_CASE("A file that sends GM System On is read as GM on any kit, and says so", "[kit-in]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto gm = known(groove(), addictive);
    const auto file = withSystemOn(gm);
    const auto parts = splitMidi(file, {});
    REQUIRE(parts.size() == 1);
    CHECK(parts.front().generalMidi);
    CHECK_FALSE(splitMidi(midiFile(gm, 10), {}).front().generalMidi);
    for (auto map : {addictive, drums::Map{drums::Kit::bfd3}, drums::Map{drums::Kit::xlnXo}}) {
        INFO(drums::names[size_t(map.kit)]);
        Processor p;
        p.prepareToPlay(48000, 256);
        p.book.restore(songWith(map));
        Window editor(p.createEditor());
        drop(*editor, file);
        CHECK(p.book.get().lanes[0].a->notes == gm.notes);
        CHECK(editor->getDescription().endsWith("Read as GM: the file says General MIDI."));
        CHECK(control(*editor, "Status action").getButtonText() ==
              "Read as " + juce::String(std::string(drums::names[size_t(map.kit)])) + " instead");
    }
}

TEST_CASE("GM drums on a key the kit plays nothing on read as GM without asking", "[kit-in]") {
    auto lane = drumPart(addictive);
    // GM's low-mid tom, 47, is a key Addictive Drums 2 leaves blank.
    Clip played{{120, 4, 4}, 1, {{0, 36, 60, 100}, {240, 42, 60, 90}, {480, 47, 60, 80}, {720, 47, 60, 70}}};
    played.drums = true;
    const auto arrived = std::make_shared<Clip>(played);
    lane.a = arrived;
    const auto read = lane.readThroughKit(0);
    CHECK(read.asGm);
    CHECK(read.said == "Read as GM: Addictive Drums 2 plays nothing on key 47.");
    CHECK(lane.a == arrived);
    REQUIRE(read.other);
    CHECK(read.other->notes != played.notes);
    CHECK(read.otherSaid == "Read as Addictive Drums 2 keys. Key 47 is not in this kit's map and reads as GM.");
}

TEST_CASE("Screenshots: a drum file read the other way", "[.shots]") {
    test::Shots s("kit in");
    s.click("Skip to editor", s.find("First phrase"));
    s.processor.book.restore(songWith(addictive));
    s.settle();
    dynamic_cast<juce::Timer&>(*s.editor).timerCallback();
    Clip beat{{120, 4, 4}, 1};
    beat.drums = true;
    for (int step = 0; step < 8; ++step) {
        beat.notes.push_back({step * 480, step % 4 == 2 ? 38 : 36, 120, 110});
        beat.notes.push_back({step * 480, step == 7 ? 46 : 42, 60, 80});
    }
    drop(*s.editor, midiFile(beat, 10));
    s.shot("gm beat read through addictive drums 2");
    s.click("Status action");
    s.shot("gm beat read as gm");
    drop(*s.editor, midiFile(groove(), 10));
    s.shot("gm groove on a key the kit leaves blank");
    drop(*s.editor, withSystemOn(groove()));
    s.shot("gm system on");
}
