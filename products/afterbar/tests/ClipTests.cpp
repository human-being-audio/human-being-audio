// SPDX-License-Identifier: AGPL-3.0-or-later
// The selected clip: its takes, its roll, its sound and how it plays.

#include "Helpers.h"
#include <hba/core/wav.h>
#include "Roll.h"

using namespace afterbar;
using namespace afterbar::test;

TEST_CASE("Join auditions and exports the bridge with its exact lead-in and landing, as one undo step") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    Song s;
    s.lane().a = std::make_shared<Clip>(Clip{{174, 4, 4}, 2, {{0, 36, 48, 110}}});
    s.lane().b = std::make_shared<Clip>(Clip{{174, 4, 4}, 1, {{0, 41, 72, 105}}});
    s.mode = Mode::bridge;
    s.lane().add({{174, 4, 4}, 4, {{24, 43, 12, 86}, {1488, 40, 48, 102}}}, "Bridge");
    p.book.restore(s);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* join = dynamic_cast<juce::TextButton*>(test::byId(*editor, "Join"));
    REQUIRE(join);
    REQUIRE(join->isEnabled());
    join->onClick();
    auto data = midiFile(*p.book.get().lane().selected());
    auto full = readMidi(data, {});
    REQUIRE(full.bars == 7);
    CHECK(full.notes ==
          std::vector<Note>{{0, 36, 48, 110}, {7704, 43, 12, 86}, {9168, 40, 48, 102}, {23040, 41, 72, 105}});
    dynamic_cast<juce::TextButton*>(test::byId(*editor, "Undo"))->onClick();
    CHECK(p.book.get().lane().selected()->bars == 4);
}

TEST_CASE("Fine timing and length edits persist across the editor, including undo and redo") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.book.restore(exampleSong());
    auto selected = [&] { return p.book.get().lane().selected()->notes.front(); };
    auto n = selected();
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
        auto* roll = dynamic_cast<Roll*>(test::byId(*editor, "Piano roll"));
        REQUIRE(roll);
        roll->selected = 0;
        REQUIRE(roll->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
        CHECK(selected().tick == n.tick + 1);
        REQUIRE(roll->keyPressed(juce::KeyPress(juce::KeyPress::leftKey, juce::ModifierKeys::altModifier, 0)));
        CHECK(selected().length == n.length - 1);
    }
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto click = [&](const char* name) {
        auto* b = dynamic_cast<juce::TextButton*>(test::byId(*editor, name));
        REQUIRE(b);
        REQUIRE(b->isEnabled());
        b->onClick();
    };
    click("Undo");
    CHECK(selected().length == n.length);
    click("Redo");
    CHECK(selected().length == n.length - 1);
    click("1 Take 3");
    CHECK(p.book.get().lanes[1].selected()->notes.front().length == n.length - 1);
    CHECK(p.book.get().lanes[0].pick == 4);
}

TEST_CASE("Compare takes keeps playback position, and the independent output follows a selected part across reopen",
          "[compare]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.prepareToPlay(48000, 256);
    auto s = exampleSong();
    s.bars = 4;
    s.lane().channel = 6;
    p.book.restore(s);
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    auto click = [&](const char* name) {
        auto* b = dynamic_cast<juce::Button*>(test::byId(*ed, name));
        REQUIRE(b);
        REQUIRE(b->isEnabled());
        b->onClick();
    };
    click("Play mix");
    std::vector<float> audio(24000);
    p.preview.mix(audio.data(), nullptr, 24000, 48000);
    auto tick = p.preview.position.load();
    REQUIRE(tick > 0);
    click("Next take");
    REQUIRE(p.book.get().lane().pick == 4);
    p.preview.mix(audio.data(), nullptr, 128, 48000);
    CHECK(p.preview.position >= tick);
    click("Previous take");
    CHECK(p.book.get().lane().pick == 3);
    auto* send = dynamic_cast<juce::ComboBox*>(test::byId(*ed, "MIDI out"));
    REQUIRE(send);
    send->setSelectedId(2, juce::sendNotificationSync);
    juce::MemoryBlock bytes;
    p.getStateInformation(bytes);
    Processor reopened;
    Transport head;
    head.info.setBpm(174);
    head.info.setPpqPosition(0);
    head.info.setIsPlaying(true);
    reopened.prepareToPlay(48000, 256);
    reopened.setPlayHead(&head);
    reopened.setStateInformation(bytes.getData(), int(bytes.getSize()));
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> block(2, 48000);
    block.clear();
    reopened.processBlock(block, midi);
    CHECK(!midi.isEmpty());
    for (auto m : midi)
        CHECK(m.getMessage().getChannel() == 6);
    reopened.setPlayHead(nullptr);
}

TEST_CASE("Print the real instrument onto a generated drum take without overwriting or sending MIDI", "[print]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.focus = 0;
    auto& lane = song.lane();
    lane.a = std::make_shared<Clip>(Clip{song.grid, 1, {{0, 36, 300, 113}}, {}, 0, true});
    lane.add(Clip{song.grid, 2, {{0, 36, 384, 110}, {3900, 42, 100, 82}}, {}, 0, true}, "Shuffle");
    const auto midi = laneMidi(lane, *lane.selected());
    Session s(song);
    auto& ed = *s.window;
    auto& sound = control<juce::Component>(ed, "Instrument sound");
    CHECK(control(ed, "1 A").getTooltip().contains("1 bar   /"));
    control(ed, "1 lane").onClick();
    CHECK(control<juce::ComboBox>(ed, "Bend range").getTooltip().contains("instrument pitch-bend range"));
    picture(ed, "print-empty");
    auto open = [&] {
        control(sound, "Print sound").onClick();
        auto& sheet = control<juce::Component>(ed, "Panel");
        REQUIRE(s.p.monitor.enabled);
        picture(ed, "print-guide");
        control(sheet, "Apply").onClick();
        CHECK_FALSE(s.p.monitor.enabled);
        REQUIRE(s.p.capture.state() == State::waiting);
    };
    open();
    CHECK(s.p.book.get() == song);
    s.play(0, 100, true, false);
    auto& arm = control(ed, "1 Take 1");
    untilUI([&] { return arm.getButtonText() == "REC"; });
    picture(ed, "print-stream");
    REQUIRE(ed.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK(s.p.book.get() == song);
    open();
    s.play(0, 400, true, false);
    untilUI([&] { return s.p.capture.state() == State::idle; });
    auto stored = s.p.book.get();
    CHECK(stored.lane().pick == 2);
    CHECK(stored.lane().a == lane.a);
    CHECK(laneMidi(stored.lane(), *stored.lane().selected()) == midi);
    auto clip = stored.lane().selected();
    REQUIRE(clip->sound);
    CHECK(clip->sound->audio.size() == 192000);
    CHECK(clip->sound->right.size() == 192000);
    CHECK(proposal(stored, false).seconds == 0.);
    control(sound, "Last bar").onClick();
    auto with = s.p.book.get();
    CHECK(proposal(with, false).seconds == 2.);
    picture(ed, "print-linked");
    control(sound, "Hear print").onClick();
    s.play(0, 3, false, false);
    CHECK(s.buffer.getMagnitude(0, 480) > 0);
    control(sound, "Hear print").onClick();
    control(sound, "Remove").onClick();
    CHECK_FALSE(s.p.book.get().lane().selected()->sound);
    control(ed, "Undo").onClick();
    CHECK(s.p.book.get() == with);
    control(ed, "Redo").onClick();
    CHECK_FALSE(s.p.book.get().lane().selected()->sound);
    control(ed, "Undo").onClick();
    control(ed, "1 A").onClick();
    CHECK(proposal(s.p.book.get(), false).seconds == 0.);
    control(ed, "1 Take 1").onClick();
    CHECK(proposal(s.p.book.get(), false).seconds == 2.);
    ed.setSize(834, 574);
    picture(ed, "print-small");
    auto& take = control(ed, "1 Take 1");
    CHECK(take.getTooltip().contains("Last bar"));
    auto at = take.getBoundsInParent().getCentre();
    control(ed, "1 A").onClick();
    juce::TemporaryFile wav(".wav");
    REQUIRE(hba::core::writeWavFloat(wav.getFile().getFullPathName().toStdString(), std::vector<float>(16000, .25f), 1,
                                     8000));
    dynamic_cast<juce::FileDragAndDropTarget&>(ed).filesDropped({wav.getFile().getFullPathName()}, at.x, at.y);
    auto updated = s.p.book.get().lane();
    CHECK(updated.a == lane.a);
    REQUIRE(updated.pick == 2);
    REQUIRE(updated.selected()->sound);
    CHECK(updated.selected()->sound->bars == 1);
    CHECK(updated.selected()->use == SoundUse::local);
    CHECK(laneMidi(updated, *updated.selected()) == midi);
}

TEST_CASE("A dropped bounce stays local, survives a bad replacement and appears by name for another part", "[print]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.focus = 0;
    song.mode = Mode::part;
    song.lane().a = std::make_shared<Clip>(Clip{song.grid, 2, {{0, 36, 320, 124}, {3842, 38, 180, 112}}, {}, 0, true});
    Session s(song);
    auto& ed = *s.window;
    ed.setSize(834, 574);
    auto& strip = control<juce::Component>(ed, "Instrument sound");
    auto drop = strip.getBoundsInParent().getCentre();
    auto* target = dynamic_cast<juce::FileDragAndDropTarget*>(&ed);
    REQUIRE(target);
    juce::TemporaryFile wav(".wav");
    auto send = [&](int bars, float sample) {
        REQUIRE(hba::core::writeWavFloat(wav.getFile().getFullPathName().toStdString(),
                                         std::vector<float>(size_t(bars) * 16000, sample), 1, 8000));
        target->filesDropped({wav.getFile().getFullPathName()}, drop.x, drop.y);
    };
    send(2, .35f);
    REQUIRE(s.p.book.get().lane().a->sound);
    auto prior = s.p.book.get();
    send(2, 0);
    CHECK(s.p.book.get() == prior);
    send(3, .15f);
    CHECK(s.p.book.get() == prior);
    control(strip, "Last bar").onClick();
    control(ed, "2 Take 1").onClick();
    auto& info = control(ed, "Request audio");
    CHECK(info.getButtonText().contains("2.0 s"));
    info.onClick();
    auto& sheet = control<juce::Component>(ed, "Panel");
    CHECK(sheet.getDescription().contains("Drums"));
    CHECK(sheet.getDescription().contains("Last bar"));
    picture(ed, "print-audit");
    control(sheet, "Apply").onClick();
    control(ed, "1 Mute").onClick();
    CHECK_FALSE(info.isVisible());
    control(ed, "1 Mute").onClick();
    control(ed, "1 A").onClick();
    send(1, .35f);
    CHECK(s.p.book.get().lane().a->use == SoundUse::local);
    CHECK_FALSE(test::byId(strip, "Last bar")->isEnabled());
    control(strip, "Full print").onClick();
    CHECK(proposal(s.p.book.get(), false).body.find("position unspecified") != std::string::npos);
}

TEST_CASE("Play mix follows aligned instrument prints and switches back to MIDI in place", "[space][print]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.mode = Mode::part;
    auto& keys = song.lanes[2];
    keys.name = "Keys";
    keys.a = std::make_shared<Clip>(Clip{song.grid, 2, {{0, 72, 3800, 100}}});
    auto wave = std::make_shared<Clip>(Clip{song.grid, 2, {}, std::vector<float>(32000, .26f), 8000});
    wave->right.assign(32000, -.26f);
    keys.setSound(wave, SoundUse::local);
    song.lane().takes.push_back({std::make_shared<Clip>(Clip{song.grid, 2, {{1920, 36, 420, 87}}}), "Answer"});
    song.lane().pick = 2;
    auto bytes = bandMidi(song, false);
    Session s(song);
    auto& ed = *s.window;
    control(ed, "Play mix").onClick();
    s.play(0, 3, false, false);
    auto left = [&] { return s.buffer.getSample(0, 211); };
    auto right = [&] { return s.buffer.getSample(1, 211); };
    CHECK(left() > .12f);
    CHECK(left() == -right());
    auto& prints = control(ed, "Use prints");
    CHECK(prints.getToggleState());
    CHECK(prints.getTooltip().contains("Keys"));
    auto position = s.p.preview.position.load();
    prints.onClick();
    s.play(0, 1, false, false);
    CHECK(s.p.preview.position > position);
    CHECK_FALSE(prints.getToggleState());
    CHECK(left() == right());
    CHECK(s.buffer.getMagnitude(0, 480) > .02f);
    prints.onClick();
    control(ed, "Rewind").onClick();
    s.play(0, 1, false, false);
    CHECK(left() > .12f);
    CHECK(left() == -right());
    CHECK(s.p.book.get() == song);
    CHECK(proposal(song, false).seconds == 0.);
    CHECK(bandMidi(s.p.book.get(), false) == bytes);
    control(ed, "Play mix").onClick();
    s.play(0, 1, false, false);
    picture(ed, "play-prints");
    control(ed, "3 A").onClick();
    control(ed, "Play clip").onClick();
    s.play(0, 1, false, false);
    CHECK(left() == right());
    CHECK_FALSE(prints.isVisible());
    CHECK(noteCount(1) == "1 note");
    CHECK(noteCount(3) == "3 notes");
    keys.add(Clip{song.grid, 2, {{0, 64, 110, 94}}}, "Next");
    song.focus = 2;
    Session continuation(song);
    for (auto* mode : {"Play context", "Play song"}) {
        control(*continuation.window, mode).onClick();
        continuation.play(0, 1, false, false);
        CHECK(continuation.buffer.getSample(0, 211) > .12f);
        CHECK(continuation.buffer.getSample(1, 211) < -.12f);
    }
    keys.pick = 0;

    auto snippet = std::make_shared<Clip>(Clip{song.grid, 1, {}, std::vector<float>(16000, .25f), 8000});
    keys.setSound(snippet, SoundUse::full);
    Session shortPrint(song);
    control(*shortPrint.window, "Play mix").onClick();
    CHECK_FALSE(test::byId(*shortPrint.window, "Use prints")->isVisible());
}

TEST_CASE("Comparing takes does not displace a musical edit or spend redo", "[browse]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.lane().add({song.grid, 1, {{0, 44, 200, 96}}}, "A");
    song.lane().add({song.grid, 1, {{0, 46, 240, 96}}}, "B");
    Session s(song);
    auto& ed = *s.window;
    auto& roll = control<Roll>(ed, "Piano roll");
    roll.selected = 0;
    REQUIRE(roll.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(s.p.book.get().lane().selected()->notes.front().pitch == 47);
    for (int i = 0; i < 36; ++i)
        control(ed, i % 2 ? "Next take" : "Previous take").onClick();
    control(ed, "Undo").onClick();
    CHECK(s.p.book.get() == song);
    control(ed, "Previous take").onClick();
    REQUIRE(s.p.book.get().lane().pick == 2);
    REQUIRE(control(ed, "Redo").isEnabled());
    control(ed, "Redo").onClick();
    CHECK(s.p.book.get().lane().selected()->notes.front().pitch == 47);
}
