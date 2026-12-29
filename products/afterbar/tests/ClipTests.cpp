// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The selected clip: its takes, its roll, its sound and how it plays.

#include "Helpers.h"
#include "InstrumentSound.h"
#include "Shots.h"
// The editor's sources build without the tests' conversion warnings.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wimplicit-int-float-conversion"
#pragma clang diagnostic ignored "-Wsign-conversion"
#include "Arrangement.h"
#pragma clang diagnostic pop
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
    click("Mix");
    click("Play");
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
    auto& info = control(ed, "Request contents");
    CHECK(info.getButtonText().contains("2.0 s"));
    info.onClick();
    auto& sheet = control<juce::Component>(ed, "Panel");
    CHECK(sheet.getDescription().contains("Drums"));
    CHECK(sheet.getDescription().contains("Last bar"));
    picture(ed, "print-audit");
    control(sheet, "Apply").onClick();
    control(ed, "1 Mute").onClick();
    CHECK(info.getButtonText().contains("2.0 s"));
    control(ed, "1 Mute").onClick();
    control(ed, "1 A").onClick();
    send(1, .35f);
    CHECK(s.p.book.get().lane().a->use == SoundUse::local);
    CHECK_FALSE(test::byId(strip, "Last bar")->isEnabled());
    control(strip, "Full print").onClick();
    CHECK(proposal(s.p.book.get(), false).body.find("position unspecified") != std::string::npos);
}

TEST_CASE("The Mix follows aligned instrument prints and switches back to MIDI in place", "[space][print]") {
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
    control(ed, "Mix").onClick();
    control(ed, "Play").onClick();
    s.play(0, 3, false, false);
    auto left = [&] { return s.buffer.getSample(0, 211); };
    auto right = [&] { return s.buffer.getSample(1, 211); };
    CHECK(left() > .12f);
    CHECK(left() == -right());
    auto& strip = control<juce::Component>(ed, "Instrument sound");
    auto& prints = control(strip, "Use prints");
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
    control(ed, "Play").onClick();
    s.play(0, 1, false, false);
    picture(ed, "play-prints");
    control(ed, "3 A").onClick();
    control(ed, "Clip").onClick();
    control(ed, "Play").onClick();
    s.play(0, 1, false, false);
    CHECK(left() == right());
    CHECK_FALSE(prints.isVisible());
    CHECK(noteCount(1) == "1 note");
    CHECK(noteCount(3) == "3 notes");
    keys.add(Clip{song.grid, 2, {{0, 64, 110, 94}}}, "Next");
    song.focus = 2;
    Session continuation(song);
    for (auto* scope : {"Chain", "Song"}) {
        control(*continuation.window, scope).onClick();
        if (continuation.p.preview.position < 0)
            control(*continuation.window, "Play").onClick();
        continuation.play(0, 1, false, false);
        CHECK(continuation.buffer.getSample(0, 211) > .12f);
        CHECK(continuation.buffer.getSample(1, 211) < -.12f);
    }
    keys.pick = 0;

    auto snippet = std::make_shared<Clip>(Clip{song.grid, 1, {}, std::vector<float>(16000, .25f), 8000});
    keys.setSound(snippet, SoundUse::full);
    Session shortPrint(song);
    control(*shortPrint.window, "Mix").onClick();
    CHECK_FALSE(test::byId(*test::byId(*shortPrint.window, "Instrument sound"), "Use prints")->isVisible());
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

TEST_CASE("MIDI out that stops at a clip it cannot send leaves every undo and redo step", "[browse]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.lane().add({song.grid, 1, {{0, 44, 200, 96}}}, "A");
    Session s(song);
    auto& ed = *s.window;
    auto& roll = control<Roll>(ed, "Piano roll");
    const auto pitch = [&] { return s.p.book.get().lanes[1].takes.front().clip->notes.front().pitch; };
    for (const int wanted : {45, 46}) {
        roll.selected = 0;
        REQUIRE(roll.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
        REQUIRE(pitch() == wanted);
    }
    control<juce::ComboBox>(ed, "MIDI out").setSelectedId(2, juce::sendNotificationSync);
    REQUIRE(s.p.book.get().send != Send::off);
    control(ed, "1 B").onClick(); // the empty B
    CHECK(ed.getDescription().contains("MIDI out stopped."));
    CHECK(s.p.book.get().send == Send::off);
    CHECK(s.p.book.get().lane().pick == 1);

    int steps = 0;
    while (s.p.book.canUndo() && steps < 10) {
        control(ed, "Undo").onClick();
        ++steps;
    }
    CHECK(steps == 3); // MIDI out, and the two notes
    CHECK(pitch() == 44);
    CHECK(s.p.book.get().send == Send::off);
    while (s.p.book.canRedo() && steps < 20) {
        control(ed, "Redo").onClick();
        ++steps;
    }
    CHECK(steps == 6);
    CHECK(pitch() == 46);
}

TEST_CASE("A preview stops and starts on screen while the host bypasses the plug-in", "[scope]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.lane().a = std::make_shared<Clip>(Clip{song.grid, 2, {{0, 41, 1920, 98}}});
    Session s(song);
    auto& ed = *s.window;
    auto& play = control(ed, "Play");
    auto& roll = control<Roll>(ed, "Piano roll");
    juce::MidiBuffer midi;
    float loudest = 0;
    const auto blocks = [&](bool bypassed) {
        loudest = 0;
        for (int i = 0; i < 20; ++i) {
            s.buffer.clear();
            if (bypassed)
                s.p.processBlockBypassed(s.buffer, midi);
            else
                s.p.processBlock(s.buffer, midi);
            loudest = std::max(loudest, s.buffer.getMagnitude(0, s.buffer.getNumSamples()));
        }
        REQUIRE(s.p.preview.ready());
        untilUI([&] { return roll.playhead == s.p.preview.position; });
    };
    play.onClick();
    blocks(false);
    REQUIRE(loudest > 0.f);
    REQUIRE(play.getButtonText() == "Stop");
    const int reached = s.p.preview.position;

    blocks(true); // the preview waits where it is
    CHECK(loudest == 0.f);
    CHECK(s.p.preview.position == reached);
    CHECK(play.getButtonText() == "Stop");
    play.onClick();
    blocks(true);
    CHECK(s.p.preview.position == -1);
    CHECK(ed.getDescription() == "Preview stopped.");
    CHECK(play.getButtonText() == "Play");
    blocks(false);
    CHECK(loudest == 0.f); // nothing comes back with the sound

    blocks(true);
    play.onClick();
    blocks(true);
    CHECK(s.p.preview.position == 0);
    CHECK(play.getButtonText() == "Stop");
    blocks(false);
    CHECK(loudest > 0.f);
}

namespace {
// The example with the bass on its second take, which follows A and lands on B, and a keys print on the chords.
Song bassChain() {
    auto song = exampleSong();
    song.focus = 1;
    song.lane().pick = 3;
    return song;
}
// The audio a preview of this timeline plays from its first tick.
std::vector<float> heard(Preview& preview, const Timeline* path = nullptr) {
    if (path)
        preview.start(*path, 48000);
    std::vector<float> left(9600), right(9600);
    preview.mix(left.data(), right.data(), int(left.size()), 48000);
    left.insert(left.end(), right.begin(), right.end());
    return left;
}
const juce::PopupMenu::Item* item(const juce::PopupMenu& menu, const juce::String& text) {
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().text == text)
            return &it.getItem();
    return nullptr;
}
} // namespace

TEST_CASE("Play plays what its scope names, each scope the timeline it played before", "[scope]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto song = bassChain();
    int i = 0;
    for (auto* scope : {"Clip", "Chain", "Mix", "Song"}) {
        INFO(scope);
        // A fresh session for each, as the guide drums' noise runs on from one preview to the next.
        Session s(song);
        auto& ed = *s.window;
        const auto path = timeline(song, Listen(i++));
        control(ed, scope).onClick();
        CHECK(control(ed, scope).getToggleState());
        CHECK(s.p.preview.position < 0);
        REQUIRE(control<Roll>(ed, "Piano roll").sections().size() == path.size());
        control(ed, "Play").onClick();
        Preview reference;
        CHECK(heard(s.p.preview) == heard(reference, &path));
        CHECK(s.p.preview.position >= 0);
        control(ed, "Play").onClick();
        s.p.preview.mix(nullptr, nullptr, 0, 48000);
        CHECK(s.p.preview.position < 0);
        CHECK(s.p.book.get() == song);
    }
}

TEST_CASE("Changing the scope while Play plays carries on from the same tick", "[scope]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s(bassChain());
    auto& ed = *s.window;
    control(ed, "Mix").onClick();
    control(ed, "Play").onClick();
    std::vector<float> audio(48000);
    s.p.preview.mix(audio.data(), nullptr, int(audio.size()), 48000);
    const int tick = s.p.preview.position;
    REQUIRE(tick > 0);
    control(ed, "Chain").onClick();
    CHECK(control(ed, "Chain").getToggleState());
    CHECK_FALSE(control(ed, "Mix").getToggleState());
    s.p.preview.mix(audio.data(), nullptr, 1, 48000);
    CHECK(s.p.preview.position >= tick);
    CHECK(s.p.preview.position < tick + 10);
    untilUI([&] { return control(ed, "Play").getButtonText() == "Stop"; });
    // A scope chosen after Stop, even before the audio thread has heard the stop, starts nothing.
    control(ed, "Play").onClick();
    control(ed, "Song").onClick();
    s.p.preview.mix(audio.data(), nullptr, 1, 48000);
    CHECK(s.p.preview.position < 0);
}

TEST_CASE("A filled cell's menu and the clip's line run the same commands, one undo step each", "[clip-commands]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto song = bassChain();
    Session s(song);
    auto& ed = *s.window;
    auto& cell = control<Cell>(ed, "2 Take 2");
    REQUIRE(cell.menu);
    auto menu = cell.menu();
    CHECK(menu.getNumItems() == 4);
    for (auto [id, text] :
         {std::pair{"Use as A", "Use as A"}, {"Join", "Join"}, {"Clear", "Clear"}, {"Export", "Save MIDI\u2026"}}) {
        INFO(id);
        auto* entry = item(menu, juce::String::fromUTF8(text));
        REQUIRE(entry);
        CHECK(entry->isEnabled == test::byId(ed, id)->isEnabled());
        if (juce::String(id) == "Export")
            continue;
        control(ed, id).onClick();
        const auto byLine = s.p.book.get();
        CHECK(byLine != song);
        control(ed, "Undo").onClick();
        REQUIRE(s.p.book.get() == song);
        auto fresh = cell.menu();
        item(fresh, text)->action();
        // A join writes a new clip, so the two are compared as the project they save.
        CHECK(saveSong(s.p.book.get()) == saveSong(byLine));
        control(ed, "Undo").onClick();
        REQUIRE(s.p.book.get() == song);
    }
    // A source or landing is replaced by recording or importing over it, which its menu alone offers.
    auto& source = control<Cell>(ed, "2 A");
    auto over = source.menu();
    CHECK(over.getNumItems() == 5);
    CHECK_FALSE(test::byId(ed, "Record audio"));
    item(over, juce::String::fromUTF8("Record or import over it\u2026"))->action();
    auto* ways = test::byId(ed, "Record audio");
    REQUIRE(ways);
    CHECK(s.p.book.get().lanes[1].a == song.lanes[1].a);
    // The ways in stay while their cell is selected and holds what it held.
    control(ed, "Mix").onClick();
    REQUIRE(test::byId(ed, "Record audio") == ways);
    control(ed, "Clip").onClick();
    auto* box = ways->findParentComponentOfClass<juce::CallOutBox>();
    REQUIRE(box);
    CHECK(box->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK_FALSE(test::byId(ed, "Record audio"));
    control(ed, "2 Take 2").onClick();
    REQUIRE(s.p.book.get() == song);
    // A right-click selects the cell it is on, so its commands act on that clip.
    auto& other = control<Cell>(ed, "3 Take 4");
    item(other.menu(), "Clear")->action();
    const auto cleared = s.p.book.get();
    CHECK(cleared.focus == 2);
    CHECK(cleared.lanes[2].takes.size() == song.lanes[2].takes.size() - 1);
    control(ed, "Undo").onClick();
    auto selected = song;
    selected.focus = 2;
    selected.lanes[2].pick = 5;
    CHECK(s.p.book.get() == selected);
}

TEST_CASE("The name field renames a take and never the part", "[clip-commands]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto song = bassChain();
    song.lane().pick = 0;
    Session s(song);
    auto& ed = *s.window;
    auto& name = control<juce::TextEditor>(ed, "Name");
    CHECK(name.isReadOnly());
    CHECK(name.getText() == "Source");
    auto type = [&](const char* text) {
        name.setText(text, true);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    };
    type("Renamed");
    CHECK(s.p.book.get().lane().name == "Bass");
    control(ed, "2 B").onClick();
    CHECK(name.getText() == "Landing");
    control(ed, "2 Take 2").onClick();
    CHECK_FALSE(name.isReadOnly());
    CHECK(name.getText() == "Counterpulse");
    type("Undertone");
    const auto renamed = s.p.book.get();
    CHECK(renamed.lane().takes[1].name == "Undertone");
    CHECK(renamed.lane().name == "Bass");
    CHECK(control(ed, "2 Take 2").getButtonText() == "Undertone");
    control(ed, "Undo").onClick();
    CHECK(s.p.book.get().lane().takes[1].name == "Counterpulse");
}

TEST_CASE("The sound strip says what the clip has in one line, and lights while a WAV is dragged over it",
          "[clip-commands][print]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto song = bassChain();
    Session s(song);
    auto& ed = *s.window;
    auto& strip = control<InstrumentSound>(ed, "Instrument sound");
    CHECK(strip.state() == "No sound");
    CHECK_FALSE(test::byId(strip, "Use prints")->isVisible());
    juce::TemporaryFile wav(".wav");
    REQUIRE(hba::core::writeWavFloat(wav.getFile().getFullPathName().toStdString(),
                                     std::vector<float>(size_t(4 * 4 * 60 * 48000 / 174), .2f), 1, 48000));
    auto& target = dynamic_cast<juce::FileDragAndDropTarget&>(ed);
    const auto at = strip.getBoundsInParent().getCentre();
    target.fileDragMove({wav.getFile().getFullPathName()}, at.x, at.y);
    CHECK(strip.dropping);
    CHECK(strip.state() == "Drop to pair");
    target.fileDragExit({wav.getFile().getFullPathName()});
    CHECK_FALSE(strip.dropping);
    target.filesDropped({wav.getFile().getFullPathName()}, at.x, at.y);
    REQUIRE(s.p.book.get().lane().selected()->sound);
    CHECK(strip.state() == "Local only");
    control(strip, "Full print").onClick();
    CHECK(strip.state() == juce::String::fromUTF8("Print \u00b7 full"));
    control(strip, "Last bar").onClick();
    CHECK(strip.state() == juce::String::fromUTF8("Print \u00b7 last bar"));
    // An audio clip has nothing to pair, so the strip shows only while the preview has prints to switch.
    control(ed, "1 A").onClick();
    auto audio = s.p.book.get();
    audio.lanes[0].a = std::make_shared<Clip>(Clip{audio.grid, 1, {}, std::vector<float>(16552, .1f), 48000});
    s.p.book.restore(audio);
    untilUI([&] { return !strip.isVisible(); });
    control(ed, "Mix").onClick();
    CHECK(strip.isVisible());
    CHECK(strip.state().isEmpty());
    CHECK_FALSE(strip.pairs());
    CHECK(control(strip, "Use prints").isVisible());
    CHECK_FALSE(test::byId(strip, "Print sound")->isVisible());
}

TEST_CASE("The keyboard reaches Play, its scope and the clip's line in the order they read", "[clip-commands]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s(bassChain());
    auto& ed = *s.window;
    const auto order = ed.createKeyboardFocusTraverser()->getAllComponents(&ed);
    auto at = [&](const char* id) {
        INFO(id);
        auto found = std::find(order.begin(), order.end(), test::byId(ed, id));
        REQUIRE(found != order.end());
        return found - order.begin();
    };
    for (auto ids : {std::vector<const char*>{"New", "Open", "Save", "Band MIDI"},
                     {"Play", "Clip", "Chain", "Mix", "Song", "Rewind", "Loop", "Previous take", "Name", "Next take",
                      "Use as A", "Join", "Clear", "Export", "Piano roll"}})
        for (size_t i = 1; i < ids.size(); ++i)
            CHECK(at(ids[i - 1]) + 1 == at(ids[i]));
}

TEST_CASE("Screenshots: the clip's line, Play's scope and the sound strip", "[.shots]") {
    test::Shots s("clip");
    s.click("Skip to editor", s.find("First phrase"));
    auto song = bassChain();
    auto& keys = song.lanes[2];
    keys.pick = 4;
    keys.setSound(
        std::make_shared<Clip>(Clip{song.grid, 4, {}, std::vector<float>(4 * 4 * 60 * 48000 / 174, .3f), 48000}),
        SoundUse::last);
    auto& kit = song.lanes[0];
    kit.b = std::make_shared<Clip>(Clip{song.grid, 1, {}, std::vector<float>(16552, .2f), 48000});
    s.processor.book.restore(song);
    s.editor.reset(s.processor.createEditor());
    auto both = [&](const juce::String& name) {
        s.shot(name);
        s.editor->setSize(834, 574);
        s.shot(name + " small");
        s.editor->setSize(1192, 820);
    };
    both("midi clip");
    s.click("Play");
    std::vector<float> audio(96000);
    s.processor.preview.mix(audio.data(), nullptr, int(audio.size()), 48000);
    both("playing the chain");
    s.click("Play");
    s.processor.preview.mix(nullptr, nullptr, 0, 48000);
    s.click("3 Take 3");
    both("printed clip");
    s.click("Mix");
    both("printed clip in the mix");
    s.click("1 B");
    both("audio clip in the mix");
    s.click("Clip");
    both("audio clip");
    s.click("2 Take 2");
    auto& sound = *s.find("Instrument sound", s.find("Piano roll")->getParentComponent());
    const auto at = sound.getBoundsInParent().getCentre();
    dynamic_cast<juce::FileDragAndDropTarget&>(*s.editor).fileDragMove({"/tmp/bass.wav"}, at.x, at.y);
    both("a wav over the strip");
}

TEST_CASE("Play plays the Mix when the chosen scope has nothing in it", "[clip-commands]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto song = bassChain();
    song.focus = 1;
    song.lanes[1].b.reset();
    song.lanes[1].pick = 1;
    Session s(song);
    auto& ed = *s.window;
    REQUIRE_FALSE(s.p.book.get().lane().selected());
    auto& clip = dynamic_cast<juce::Button&>(*test::byId(ed, "Clip"));
    CHECK_FALSE(clip.isEnabled());
    CHECK_FALSE(clip.getToggleState());
    CHECK(control(ed, "Mix").getToggleState());
    REQUIRE(control(ed, "Play").isEnabled());
    // The scope the player chose comes back with a clip to play.
    control<Cell>(ed, "2 A").onClick();
    CHECK(control(ed, "Clip").getToggleState());
    CHECK_FALSE(control(ed, "Mix").getToggleState());
    s.p.book.select(1, 1);
    untilUI([&] { return control(ed, "Mix").getToggleState(); });
    control(ed, "Play").onClick();
    CHECK(ed.getDescription() == "Playing the Mix.");
}
