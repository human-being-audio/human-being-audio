// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The composer: its modes, the arp, the brief and the requests it sends.

#include <hba/core/test/environment.h>
#include "Helpers.h"
#include "Shots.h"
#include "Paid.h"
#include <iostream>
#include <condition_variable>
#include <hba/core/wav.h>
#include "Roll.h"
#include "Account.h"
#include "Composer.h"

using namespace afterbar;
using namespace afterbar::test;

// What a button that sends a request asks for, without its price.
static juce::String asks(juce::Component& ed, const char* id = "Generate") {
    return control(ed, id).getButtonText().upToFirstOccurrenceOf(juce::String::fromUTF8(" \xc2\xb7 "), false, false);
}

TEST_CASE("Live editor composes a four-bar bridge and exports it to the DAW", "[.editor-live]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto key = afterbar::test::paidKey();
    REQUIRE(key);
    Processor p;
    p.prepareToPlay(48000, 256);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto click = [&](const char* id) {
        auto* button = dynamic_cast<juce::TextButton*>(test::byId(*editor, id));
        REQUIRE(button);
        REQUIRE(button->isEnabled());
        button->onClick();
    };
    auto* sheet = test::byId(*test::byId(*editor, "Panel"), "Account");
    auto* secret = dynamic_cast<juce::TextEditor*>(test::byId(*sheet, "API key"));
    REQUIRE(secret);
    REQUIRE(secret->getPasswordCharacter() != 0);
    click("Load example");
    auto demo = p.book.get();
    REQUIRE(demo.lane().a);
    REQUIRE(demo.lane().b);
    REQUIRE(demo.lane().selected());
    click("OpenAI");
    secret->setText(*key, false);
    dynamic_cast<juce::Button*>(test::byId(*sheet, "Keep key"))->setToggleState(false, juce::dontSendNotification);
    dynamic_cast<juce::Button*>(test::byId(*sheet, "Connect"))->onClick();
    click("Bridge");
    click("Generate");
    while (!test::byId(*editor, "OpenAI")->isEnabled())
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    secret->clear();
    REQUIRE(p.book.get().lane().takes.size() == demo.lane().takes.size() + 1);
    REQUIRE(p.book.get().lane().selected());
    REQUIRE(p.book.get().lane().selected()->bars == 4);
    CHECK(p.book.get().lane().selected()->grid == Grid{174, 4, 4});
    juce::MemoryBlock bytes;
    p.getStateInformation(bytes);
    auto restored = *readSong({static_cast<const std::uint8_t*>(bytes.getData()), bytes.getSize()}).lane().selected();
    CHECK(restored.notes == p.book.get().lane().selected()->notes);
    CHECK(restored.bars == 4);
    auto dir = juce::File::getCurrentWorkingDirectory().getChildFile("Afterbar example-" + juce::Uuid().toString());
    REQUIRE(dir.createDirectory().wasOk());
    REQUIRE(dir.getChildFile("Bridge.afterbar").replaceWithData(bytes.getData(), bytes.getSize()));
    auto whole = bandMidi(p.book.get(), true);
    REQUIRE(dir.getChildFile("Arrangement.mid").replaceWithData(whole.data(), whole.size()));
    REQUIRE(splitMidi(whole, {}).size() == 4);
    Preview preview;
    preview.start(timeline(p.book.get(), Listen::song), 48000);
    std::vector<float> audio(size_t(int(std::round(48000. * 60 * 7 * 4 / 174))));
    preview.mix(audio.data(), nullptr, int(audio.size()), 48000);
    REQUIRE(hba::core::writeWavFloat(dir.getChildFile("Bridge.wav").getFullPathName().toStdString(), audio, 1, 48000));
    for (const auto& source : {p.book.get().lane().a, p.book.get().lane().selected(), p.book.get().lane().b}) {
        auto file = dir.getChildFile(source == p.book.get().lane().a   ? "A.mid"
                                     : source == p.book.get().lane().b ? "B.mid"
                                                                       : "Bridge.mid");
        auto data = midiFile(*source);
        REQUIRE(file.replaceWithData(data.data(), data.size()));
        std::cout << file.getFileName() << " " << source->notes.size() << " notes, " << source->bars << " bars"
                  << std::endl;
    }
    juce::MemoryOutputStream png;
    REQUIRE(juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), png));
    REQUIRE(dir.getChildFile("live-snapshot.png").replaceWithData(png.getData(), png.getDataSize()));
}

TEST_CASE("Changing modes keeps typed output length separate from transcription length") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    Song s;
    s.lane().a = std::make_shared<Clip>(Clip{{120, 4, 4}, 1, {}, std::vector<float>(96000, 0.5f), 48000});
    p.book.restore(s);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* bars = dynamic_cast<juce::TextEditor*>(test::byId(*editor, "Output bars"));
    REQUIRE(bars);
    bars->setText("8", false);
    dynamic_cast<juce::TextButton*>(test::byId(*editor, "Transcribe"))->onClick();
    CHECK(bars->getText() == "1");
    dynamic_cast<juce::TextButton*>(test::byId(*editor, "Continue"))->onClick();
    CHECK(bars->getText() == "8");
}

TEST_CASE("The Arp row creates free takes from the chosen chord clip, supports undo and exports the mix") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.prepareToPlay(48000, 256);
    p.book.restore(exampleSong());
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto click = [&](const char* name) {
        auto* b = dynamic_cast<juce::Button*>(test::byId(*editor, name));
        REQUIRE(b);
        REQUIRE(b->isEnabled());
        b->onClick();
    };
    click("Add part");
    auto* source = dynamic_cast<juce::ComboBox*>(test::byId(*editor, "Arpeggiate"));
    REQUIRE(source);
    source->setSelectedItemIndex(3, juce::sendNotificationSync);
    auto* name = dynamic_cast<juce::TextEditor*>(test::byId(*editor, "Part name"));
    REQUIRE(name);
    name->setText("Arp", false);
    name->onReturnKey();
    CHECK(p.book.get().focus == 4);
    CHECK(p.book.get().lane().name == "Arp");
    click("Bounce");
    CHECK(p.book.get().lane().a);
    click("Up");
    click("Undo");
    CHECK(p.book.get().lane().takes.size() == 1);
    click("Redo");
    CHECK(p.book.get().lane().takes.size() == 2);
    click("Mix");
    click("Play");
    CHECK(splitMidi(bandMidi(p.book.get()), {}).size() == 5);
    auto img = editor->createComponentSnapshot(editor->getLocalBounds());
    juce::MemoryOutputStream png;
    REQUIRE(juce::PNGImageFormat().writeImageToStream(img, png));
    REQUIRE(juce::File::getCurrentWorkingDirectory().getChildFile("arp.png").replaceWithData(png.getData(),
                                                                                             png.getDataSize()));
}

TEST_CASE("A pending request shows activity, allows audition and cancels without replacing a clip", "[activity]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s(exampleSong());
    auto& ed = *s.window;
    REQUIRE(test::byId(ed, "Activity"));
    s.p.account->connect("offline-test", false).get();
    s.p.services.request = [](auto&, auto&, std::stop_token stop) -> std::string {
        std::condition_variable_any gate;
        std::mutex mutex;
        std::unique_lock lock(mutex);
        gate.wait(lock, stop, [] { return false; });
        throw std::runtime_error("Stopped");
    };
    auto before = s.p.book.get();
    control(ed, "Generate").onClick();
    auto& activity = control<juce::Component>(ed, "Activity");
    untilUI([&] { return activity.getDescription().contains("OpenAI"); });
    CHECK_FALSE(activity.getBounds().intersects(control(ed, "Generate").getBounds()));
    CHECK_FALSE(test::byId(ed, "Undo")->isEnabled());
    // The key sheet and the Sound map in the request sheet run on the one worker the request holds.
    for (const auto* id : {"OpenAI", "Request contents"})
        CHECK_FALSE(test::byId(ed, id)->isEnabled());
    auto& roll = *dynamic_cast<Roll*>(test::byId(ed, "Piano roll"));
    roll.selected = 0;
    CHECK_FALSE(roll.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    CHECK(s.p.book.get() == before);
    control(ed, "Clip").onClick();
    control(ed, "Play").onClick();
    picture(ed, "pending");
    REQUIRE(ed.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    untilUI([&] { return !activity.isVisible(); });
    CHECK(s.p.book.get() == before);
    CHECK(ed.getDescription().contains("Cancelled"));
}

TEST_CASE("Only an actual second call shows review and a failed review preserves the score", "[activity][review]") {
    juce::ScopedJuceInitialiser_GUI gui;
    std::atomic<int> calls{};
    Session s(exampleSong());
    s.p.account->connect("offline", false).get();
    s.p.services.request = [&](auto&, auto&, std::stop_token stop) -> std::string {
        if (++calls == 1)
            return R"({"status":"completed","usage":{"input_tokens":23,"input_tokens_details":{"cached_tokens":0,"cache_write_tokens":0},"output_tokens":11},"output":[{"type":"message","content":[{"type":"output_text","text":"{\"parts\":[]}"}]}]})";
        std::condition_variable_any gate;
        std::mutex mutex;
        std::unique_lock lock(mutex);
        gate.wait(lock, stop, [] { return false; });
        throw std::runtime_error("Stopped");
    };
    auto& ed = *s.window;
    auto before = s.p.book.get();
    control(ed, "Review").setToggleState(true, juce::sendNotificationSync);
    control(ed, "Generate").onClick();
    auto& activity = control<juce::Component>(ed, "Activity");
    untilUI([&] { return activity.getDescription().contains("second call"); });
    CHECK(calls == 2);
    picture(ed, "pending-review");
    control(ed, "Generate").onClick();
    untilUI([&] { return !activity.isVisible(); });
    CHECK(s.p.book.get() == before);
}

TEST_CASE("Read the gaps in the requested bar, then add musical direction to the brief without making a call",
          "[space][print]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.mode = Mode::part;
    song.brief = "Warm fingerstyle bass.";
    auto& lane = song.lanes[2];
    lane.name = "Keys";
    auto audio = std::make_shared<Clip>(Clip{song.grid, 2, {}, std::vector<float>(32000, 0.f), 8000});
    Clip notes{song.grid, 2};
    for (int i = 0; i < 8; i++) {
        notes.notes.push_back({i * 960, 60, 210, 88});
        for (int j = 0; j < (i == 0 || i == 2 || i == 5 || i == 6 ? 3800 : 1600); j++)
            audio->audio[size_t(i * 4000 + j)] = float(.45 * std::exp(-.00036 * (j % 2000)));
    }
    lane.a = std::make_shared<Clip>(notes);
    lane.setSound(audio, SoundUse::full);
    Session session(song);
    auto& ed = *session.window;
    control(ed, "Request contents").onClick();
    auto& dialog = control<juce::Component>(ed, "Panel");
    auto& map = control<juce::Component>(dialog, "Sound map");
    untilUI([&] { return map.getDescription().contains("Bar 1"); });
    CHECK(map.getDescription().contains("4 of 16"));
    CHECK(map.getDescription().contains("1440"));
    picture(ed, "where-to-play");
    control(map, "Next bar").onClick();
    CHECK(map.getDescription().contains("Bar 2"));
    ed.setSize(834, 574);
    picture(ed, "where-to-play-small");
    control(map, "Add to brief").onClick();
    CHECK_FALSE(dialog.isVisible());
    auto edited = session.p.book.get();
    CHECK(edited.brief.starts_with(song.brief));
    CHECK(edited.brief.find("Keys") != std::string::npos);
    CHECK(edited.brief.find("Track 3") != std::string::npos);
    CHECK(edited.lane().takes.empty());
    CHECK_FALSE(test::byId(ed, "Activity")->isVisible());
    control(ed, "Undo").onClick();
    CHECK(session.p.book.get() == song);

    song.bars = 1;
    auto& other = song.lanes[3];
    other.name = "Keys";
    other.a = std::make_shared<Clip>(notes);
    other.setSound(audio, SoundUse::last);
    Session duo(song);
    control(*duo.window, "Request contents").onClick();
    auto& chooser = control<juce::Component>(control<juce::Component>(*duo.window, "Panel"), "Sound map");
    auto& combo = control<juce::ComboBox>(chooser, "Map source");
    CHECK(combo.getItemText(0).contains("Track 3"));
    CHECK(combo.getItemText(1).contains("Track 4"));
    untilUI([&] { return chooser.getDescription().contains("Bar 1"); });
    CHECK(control(chooser, "Add to brief").isVisible());
    control(chooser, "Next bar").onClick();
    CHECK_FALSE(test::byId(chooser, "Add to brief")->isVisible());
    combo.setSelectedId(2, juce::sendNotificationSync);
    untilUI([&] { return chooser.getDescription().contains("Bar 2"); });
    CHECK_FALSE(test::byId(chooser, "Add to brief")->isVisible());
}

TEST_CASE("Vary auditions the same four bars, lets me pick an ending and saves exactly one local take", "[vary]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.bars = 6;
    auto clip = Clip{song.grid, 4};
    for (int b = 0; b < 4; ++b)
        clip.notes.push_back({3840 * b + 11 + b, 38 + b, 314 + b, 89 - b});
    song.lane().a = std::make_shared<Clip>(clip);
    auto other = Clip{song.grid, 8, {{0, 72, 330, 92}}};
    song.lanes[2].a = std::make_shared<Clip>(other);
    Session s(song);
    auto& ed = *s.window;
    s.p.account->connect("sk-valid-session-testing-value-1111111111111111", false).get();
    std::atomic<int> requests = 0;
    s.p.services.request = [&](auto&, auto&, std::stop_token) {
        ++requests;
        return R"({"status":"completed","usage":{"input_tokens":580,"input_tokens_details":{"cached_tokens":0,"cache_write_tokens":0},"output_tokens":96},"output":[{"type":"message","content":[{"type":"output_text","text":"{\"parts\":[{\"pitches\":[38,39,45,43],\"idea\":\"Back to the root.\"},{\"pitches\":[38,43,45,48],\"idea\":\"Reach higher.\"},{\"pitches\":[50,43,38,33],\"idea\":\"Drop down.\"}]}"}]}]})";
    };
    control<juce::ComboBox>(ed, "Request part").setSelectedId(2, juce::sendNotificationSync);
    control(ed, "Vary").onClick();
    REQUIRE(s.p.book.get().mode == Mode::vary);
    CHECK_FALSE(test::byId(ed, "Request part")->isVisible());
    CHECK(control(ed, "Generate").getButtonText().contains("3"));
    control(ed, "Generate").onClick();
    untilUI([&] { return s.p.book.get().lane().takes.size() == 3; });
    auto generated = s.p.book.get();
    CHECK(generated.lane().pick == 2);
    CHECK(generated.bars == 6);
    CHECK(control(ed, "Mix").getToggleState());
    CHECK(requests == 1);
    control(ed, "Undo").onClick();
    CHECK(s.p.book.get().lane().takes.empty());
    control(ed, "Redo").onClick();
    CHECK(s.p.book.get() == generated);
    control(ed, "Pick bars").onClick();
    auto& sheet = control<juce::Component>(ed, "Panel");
    auto& picker = control<juce::Component>(sheet, "Bar picker");
    control(picker, "Play loop").onClick();
    s.play(0, 40, false, false);
    auto tick = s.p.preview.position.load();
    CHECK(tick > 0);
    control(picker, "Slot 0 bar 1").onClick();
    control(picker, "Slot 3 bar 2").onClick();
    control(picker, "Slot 4 bar 4").onClick();
    s.play(40, 41, false, false);
    CHECK(s.p.preview.position > tick);
    CHECK(s.p.book.get() == generated);
    s.play(41, 805, false, false);
    CHECK(s.p.preview.position < 500);
    CHECK(control(picker, "Slot 4 bar 4").isToggleable());
    CHECK(control(picker, "Solo").isToggleable());
    CHECK(picker.getDescription().contains("Bar 4"));
    CHECK(control(picker, "Slot 4 bar 4").getToggleState());
    CHECK_FALSE(control(picker, "Slot 2 bar 4").getToggleState());
    REQUIRE(ed.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    s.play(805, 806, false, false);
    CHECK(s.p.preview.position == -1);
    CHECK_FALSE(s.p.preview.looping);
    CHECK(s.p.book.get() == generated);
    control(ed, "Pick bars").onClick();
    control(picker, "Slot 3 bar 2").onClick();
    control(picker, "Slot 4 bar 4").onClick();
    control(sheet, "Apply").onClick();
    auto saved = s.p.book.get();
    CHECK(saved.lane().takes.size() == 4);
    CHECK(saved.lane().selected()->notes[1].pitch == 43);
    CHECK(saved.lane().selected()->notes.back().pitch == 33);
    CHECK(samePerformance(*saved.lane().selected(), clip));
    CHECK(requests == 1);
    CHECK(readMidi(laneMidi(saved.lane(), *saved.lane().selected()), song.grid).notes ==
          saved.lane().selected()->notes);
    control(ed, "Undo").onClick();
    CHECK(s.p.book.get() == generated);
    control(ed, "Redo").onClick();
    CHECK(s.p.book.get() == saved);
    control(ed, "Continue").onClick();
    CHECK(control<juce::TextEditor>(ed, "Output bars").getText() == "6");
    auto paged = generated;
    auto& lane = paged.lane();
    for (int i = 0; i < 3; i++)
        lane.takes.push_back(Take{lane.takes[size_t(i)].clip, "Later " + std::to_string(i)});
    lane.pick = 5;
    Session reopened(paged);
    CHECK(control(*reopened.window, "Mix").getToggleState());
    CHECK(control(*reopened.window, "2 Take 4").getButtonText().contains("Later 2"));
}

TEST_CASE("Open the phrase study, audition a combination and export a new take with its band", "[.phrase-examples]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto dir = juce::File::getCurrentWorkingDirectory();
    for (int i = 0; i < 8; ++i) {
        juce::MemoryBlock bytes;
        REQUIRE(dir.getChildFile("final/" + juce::String(i) + "/result.afterbar").loadFileAsData(bytes));
        auto song = readSong({static_cast<const uint8_t*>(bytes.getData()), bytes.getSize()});
        Session s(song);
        auto& ed = *s.window;
        if (i == 0)
            picture(ed, "vary-home");
        auto& roll = control<Roll>(ed, "Piano roll");
        control(ed, "Pick bars").onClick();
        auto& dialog = control<juce::Component>(ed, "Panel");
        auto& picker = control<juce::Component>(dialog, "Bar picker");
        control(picker, "Slot 0 bar 1").onClick();
        if (song.lane().a->bars > 2) {
            control(picker, "Slot 3 bar 3").onClick();
            control(picker, "Slot 4 bar 4").onClick();
        } else
            control(picker, "Slot 4 bar 2").onClick();
        control(picker, "Play loop").onClick();
        s.play(0, 127, false, false);
        REQUIRE(s.p.preview.position > 0);
        untilUI([&] { return s.p.preview.ready() && picker.getDescription().contains("Bar 1") && roll.playhead > 0; });
        picture(ed, "picker-" + std::to_string(i));
        ed.setSize(834, 574);
        if (i == 0)
            picture(ed, "picker-small");
        control(dialog, "Apply").onClick();
        auto edited = s.p.book.get();
        REQUIRE(edited.lane().takes.size() == 4);
        CHECK(samePerformance(*edited.lane().selected(), *edited.lane().a));
        auto save = [&](juce::String name, const Bytes& data) {
            REQUIRE(
                dir.getChildFile("final/" + juce::String(i) + "/" + name).replaceWithData(data.data(), data.size()));
        };
        save("picked.afterbar", saveSong(edited));
        save("picked.mid", laneMidi(edited.lane(), *edited.lane().selected()));
        save("band.mid", bandMidi(edited, false));
        const auto expected = outputNotes(*edited.lane().selected(), edited.lane().outputMap());
        CHECK(readMidi(laneMidi(edited.lane(), *edited.lane().selected()), song.grid).notes == expected);
        if (i == 0)
            picture(ed, "vary-saved");
    }
}

TEST_CASE("A take carries the key its reply named, and a reply that names none still stands", "[key]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.bars = 1;
    song.lane().a = std::make_shared<Clip>(Clip{song.grid, 1, {{0, 41, 480, 98}}});
    std::vector<std::string> bodies;
    std::string key = R"("key":" F minor\n",)";
    Session s(song);
    s.p.account->connect("offline", false).get();
    s.p.services.request = [&](auto&, auto& body, std::stop_token) {
        bodies.push_back(body);
        return reply("{" + key + R"("parts":[{"track":2,"title":"Answer","idea":"Carry","bars":[[4,53,480,96]]}]})");
    };
    auto written = [&](const char* id) {
        const size_t count = s.p.book.get().lane().takes.size();
        control(*s.window, id).onClick();
        untilUI([&] { return !test::byId(*s.window, "Activity")->isVisible(); });
        REQUIRE(s.p.book.get().lane().takes.size() == count + 1);
        return s.p.book.get().lane().takes.back().key;
    };
    CHECK(written("Generate") == "F minor");
    CHECK(control(*s.window, "2 Take 1").getTooltip().contains("/   F minor"));
    const auto schema = Json::parse(bodies.at(0))["text"]["format"]["schema"];
    CHECK(schema["required"] == Json{"key", "parts"});
    CHECK(schema["properties"]["key"]["type"] == "string");
    CHECK(Json::parse(bodies.at(0))["instructions"].get<std::string>().find("key names the key or mode") !=
          std::string::npos);
    control(*s.window, "2 A").onClick();
    key.clear();
    CHECK(written("Generate").empty());
    CHECK_FALSE(control(*s.window, "2 Take 2").getTooltip().contains("minor"));
    control(*s.window, "2 A").onClick();
    key = "\"key\":\"" + std::string(takeKeyBytes + 1, 'k') + "\",";
    CHECK(written("Generate").empty());
    const auto saved = readSong(saveSong(s.p.book.get()));
    CHECK(saved.lane().takes[0].key == "F minor");
    CHECK(saved.lane().takes[1].key.empty());
}

TEST_CASE("A request names the keys heard in the takes it carries, and no others", "[key]") {
    auto song = exampleSong();
    song.mode = Mode::continuation;
    song.focus = 1;
    const auto task = [](const Song& s) {
        const auto request = Json::parse(proposal(s, false).body);
        return request["input"][0]["content"].back()["text"].get<std::string>();
    };
    const auto has = [](const std::string& text, const char* part) { return text.find(part) != std::string::npos; };
    const auto plain = proposal(song, false).body;
    CHECK_FALSE(has(task(song), "heard so far"));
    for (auto& lane : song.lanes)
        for (auto& take : lane.takes)
            take.key = "C minor";
    CHECK(has(task(song), " Key heard so far: C minor. A hint, not a rule: the brief comes first, a new key or a "
                          "chromatic or atonal passage included. Brief from the musician. "));
    REQUIRE(song.lanes[2].pick >= 2);
    song.lanes[2].takes[size_t(song.lanes[2].pick - 2)].key = "Eb major";
    CHECK(has(task(song), " Keys heard so far: Track 1 C minor, Track 2 C minor, Track 3 Eb major, Track 4 C minor. "
                          "A hint, not a rule"));
    song.lanes[2].included = false;
    CHECK_FALSE(has(task(song), "Eb major"));
    for (auto& lane : song.lanes)
        for (auto& take : lane.takes)
            take.key.clear();
    song.lanes[2].included = true;
    CHECK(proposal(song, false).body == plain);
}

TEST_CASE("Continue writes after the selected clip and Another writes the same step again", "[continue-source]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.bars = 1;
    song.lane().a = std::make_shared<Clip>(Clip{song.grid, 1, {{0, 41, 480, 98}}});
    std::vector<std::string> bodies;
    Session s(song);
    s.p.account->connect("offline", false).get();
    s.p.services.request = [&](auto&, auto& body, std::stop_token) {
        bodies.push_back(body);
        return reply(R"({"parts":[{"track":2,"title":"Answer","idea":"Carry","bars":[[4,53,480,96]]}]})");
    };
    auto ask = [&](const char* id, const char* caption, int from) {
        auto& action = control(*s.window, id);
        REQUIRE(action.getButtonText().startsWith(caption));
        size_t count = s.p.book.get().lane().takes.size();
        action.onClick();
        untilUI([&] { return !test::byId(*s.window, "Activity")->isVisible(); });
        REQUIRE(s.p.book.get().lane().takes.size() == count + 1);
        CHECK(s.p.book.get().lane().predecessor() == from);
    };
    ask("Generate", "Continue from A", 0);
    ask("Regenerate", "Another after A", 0);
    REQUIRE(bodies.size() == 2);
    CHECK(bodies[0] == bodies[1]);
    s.open();
    control<juce::TextEditor>(*s.window, "Brief").setText("Leave a gap");
    untilUI([&] { return s.p.book.get().brief == "Leave a gap"; });
    ask("Regenerate", "Another after A", 0);
    CHECK(bodies.back().find("Leave a gap") != std::string::npos);
    CHECK(bodies.back().find("0,41,480,98") != std::string::npos);
    CHECK(bodies.back().find("4,53,480,96") == std::string::npos);
    ask("Generate", "Continue from Take 03", 4);
    auto& roll = control<Roll>(*s.window, "Piano roll");
    REQUIRE(roll.sections().size() == 3);
    CHECK(roll.sections().front().slot == 0);
    CHECK(roll.sections()[1].slot == 4);
    CHECK(roll.sections().back().slot == 5);
    CHECK(roll.getDescription() == "A   /   Lead-in, Take 03   /   Lead-in, Take 04   /   Edit");
    CHECK(bodies.back().find("4,53,480,96") != std::string::npos);
    CHECK(bodies.back().find("0,41,480,98") == std::string::npos);
    ask("Regenerate", "Another after Take 03", 4);
    CHECK(bodies.back() == bodies[bodies.size() - 2]);
    CHECK(roll.getDescription().contains("A   /   Lead-in"));
    CHECK(roll.sections().front().slot == 0);
    CHECK(roll.sections().back().slot == 6);
}

TEST_CASE("Continuation alternatives show the original recording independently of the selected MIDI",
          "[continue-source]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.bars = 1;
    Clip audio{song.grid, 1};
    audio.sampleRate = 24000;
    audio.audio.resize(48000, .1f);
    song.lane().b = std::make_shared<Clip>(std::move(audio));
    song.lane().add({song.grid, 1, {{0, 55, 240, 127}}}, "Reply", {}, 0, 1);
    Session s(song);
    auto& ed = *s.window;
    CHECK(asks(ed) == "Continue from Take 01");
    CHECK(control(ed, "2 B").getDescription().contains("leads to Take 01"));
    CHECK(control(ed, "2 Take 1").getDescription() == "after B");
    CHECK(control(ed, "Regenerate").getButtonText().startsWith("Another after B"));
    auto text = control(ed, "Request contents").getDescription();
    CHECK(text.contains("Continue from Take 01"));
    CHECK(text.contains("Source audio"));
    CHECK(text.contains("Another after B"));
    CHECK(text.contains("No audio"));
    control(ed, "Request contents").onClick();
    const auto shown = control<juce::TextEditor>(control<juce::Component>(ed, "Panel"), "Request text").getText();
    CHECK(shown.startsWith("The two actions send different audio."));
    CHECK(shown.contains("Another after B"));
}

TEST_CASE("Continue sends the take's print, and an extra reference never doubles its own source", "[continue-source]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.bars = 1;
    auto& l = song.lane();
    l.b = std::make_shared<Clip>(Clip{song.grid, 1, {}, std::vector<float>(48000, .12f), 24000});
    l.add({song.grid, 1, {{0, 55, 240, 127}}}, "Reply", {}, 0, 1);
    l.setSound(std::make_shared<Clip>(Clip{song.grid, 1, {}, std::vector<float>(48000, .24f), 24000}), SoundUse::full);
    std::string sent;
    Session s(song);
    auto& ed = *s.window;
    s.p.account->connect("offline", false).get();
    s.p.services.request = [&](auto&, auto& body, std::stop_token) {
        sent = body;
        return reply(R"({"parts":[{"track":2,"title":"Answer","idea":"Carry","bars":[[4,53,480,96]]}]})");
    };
    CHECK(control<juce::Component>(ed, "Instrument sound").getDescription().contains("Sending full print"));
    control(ed, "Context 2 B audio").onClick();
    REQUIRE(asks(ed) == "Continue from Take 01");
    auto& action = control(ed, "Regenerate");
    auto original = song;
    original.lane().pick = 1;
    CHECK(action.getButtonText().contains("$" + juce::String(forecast(original, false, false), 4)));
    SECTION("Continue sends the take's print plus the explicitly selected original reference") {
        control(ed, "Generate").onClick();
        untilUI([&] { return !test::byId(ed, "Activity")->isVisible(); });
        CHECK((sent == proposal(song, false, l.b).body));
    }
    SECTION("Another sends the original loop once") {
        action.onClick();
        untilUI([&] { return !test::byId(ed, "Activity")->isVisible(); });
        CHECK((sent == proposal(original, false).body));
    }
}

TEST_CASE("A line can start at a standalone phrase or run through a bridge", "[continue-source]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    auto& l = song.lane();
    l.a = std::make_shared<Clip>(Clip{song.grid, 1, {{0, 41, 480, 98}}});
    bool bridge = false;
    SECTION("Generated part") { l.add(*l.a, "Bass", {}, 0, standalone); }
    SECTION("Bridge") {
        bridge = true;
        l.b = std::make_shared<Clip>(Clip{song.grid, 1, {{0, 43, 480, 98}}});
        l.add(*l.a, "Bridge", {}, 0, 0, true);
    }
    l.add(*l.a, "Answer", {}, 0, 2);
    l.add(*l.a, "Extension", {}, 0, 3);
    Session s(song);
    auto& ed = *s.window;
    CHECK(asks(ed) == "Continue from Take 03");
    CHECK(control(ed, "Regenerate").getButtonText().startsWith("Another after "));
    CHECK(test::byId(ed, "Regenerate")->getTitle().startsWith("Another after Take 02"));
    CHECK(control(ed, "2 Take 1").getDescription().contains("leads to Take 03"));
    CHECK(control(ed, "2 A").getDescription().contains("leads to Take 03") == bridge);
    CHECK(control(ed, "2 Take 1").getDescription().startsWith(bridge ? "to B" : "leads to"));
    CHECK(s.p.book.get().lane().predecessor() == 3);
    control(ed, "Previous take").onClick();
    CHECK(asks(ed) == "Continue from Take 02");
    CHECK(control(ed, "Regenerate").getButtonText().startsWith("Another after Take 01"));
    control(ed, "Previous take").onClick();
    CHECK(asks(ed) == "Continue from Take 01");
    CHECK_FALSE(test::byId(ed, "Regenerate")->isVisible());
    control(ed, "2 A").onClick();
    CHECK(asks(ed) == "Continue from A");
    CHECK_FALSE(test::byId(ed, "Regenerate")->isVisible());
    CHECK_FALSE(control(ed, "2 Take 1").getDescription().contains("leads to"));
}

TEST_CASE("Unavailable continuations never offer a second paid action", "[continue-source]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    auto& l = song.lane();
    l.a = std::make_shared<Clip>(Clip{song.grid, 1, {{0, 41, 480, 98}}});
    l.add(*l.a, "Reply", {}, 0, 0);
    while (l.takes.size() < takeLimit)
        l.add(*l.a, "Reply", {}, 0, 0);
    Session s(song);
    CHECK_FALSE(test::byId(*s.window, "Generate")->isEnabled());
    CHECK_FALSE(test::byId(*s.window, "Regenerate")->isEnabled());
}

TEST_CASE("A paid request survives editor closure and a reopened window sees it once", "[durable]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.bars = 1;
    song.lane().a = std::make_shared<Clip>(Clip{song.grid, 1, {{0, 41, 60, 98}}});
    std::atomic<int> calls = 0;
    std::promise<void> resume;
    auto ready = resume.get_future().share();
    Session s(song);
    s.p.account->connect("offline", false).get();
    s.p.services.request = [&](auto&, auto&, std::stop_token stop) {
        ++calls;
        ready.wait();
        if (stop.stop_requested())
            throw std::runtime_error("Cancelled");
        return R"({"status":"completed","usage":{"input_tokens":20,"output_tokens":44},"output":[{"type":"message","content":[{"type":"output_text","text":"{\"parts\":[{\"track\":2,\"title\":\"Paid\",\"idea\":\"Carry\",\"bars\":[[4,40,480,96]]}]}"}]}]})";
    };
    control(*s.window, "Generate").onClick();
    s.window.reset();
    bool reopen = false;
    SECTION("Close then reopen while the provider is still working") {
        s.open();
        reopen = true;
    }
    SECTION("Keep the editor closed through host save") {}
    SECTION("Recall keeps both projects available and never overwrites the host") {
        auto restored = song;
        restored.brief = "Host recall";
        auto bytes = saveSong(restored);
        s.p.setStateInformation(bytes.data(), int(bytes.size()));
        resume.set_value();
        s.open();
        untilUI([&] { return !test::byId(*s.window, "Activity")->isVisible(); });
        CHECK(s.p.book.get().brief == "Host recall");
        REQUIRE(control(*s.window, "Regenerate").getButtonText() == "Recover take");
        control(*s.window, "Regenerate").onClick();
        REQUIRE(s.p.book.get().lane().takes.size() == 1);
        CHECK(s.p.book.get().lane().takes.front().name == "Paid");
        control(*s.window, "Undo").onClick();
        CHECK(s.p.book.get().brief == "Host recall");
        CHECK(calls == 1);
        return;
    }
    SECTION("A recall after the take landed with no editor open keeps the paid take") {
        resume.set_value();
        untilUI([&] { return !s.p.book.get().lane().takes.empty(); });
        auto restored = song;
        restored.brief = "Host recall";
        auto bytes = saveSong(restored);
        s.p.setStateInformation(bytes.data(), int(bytes.size()));
        s.open();
        untilUI([&] { return !test::byId(*s.window, "Activity")->isVisible(); });
        CHECK(s.p.book.get().brief == "Host recall");
        REQUIRE(control(*s.window, "Regenerate").getButtonText() == "Recover take");
        control(*s.window, "Regenerate").onClick();
        REQUIRE(s.p.book.get().lane().takes.size() == 1);
        CHECK(s.p.book.get().lane().takes.front().name == "Paid");
        control(*s.window, "Undo").onClick();
        CHECK(s.p.book.get().brief == "Host recall");
        CHECK(calls == 1);
        return;
    }
    resume.set_value();
    if (reopen)
        CHECK(test::byId(*s.window, "Activity")->isVisible());
    untilUI([&] { return !s.p.book.get().lane().takes.empty(); });
    juce::MemoryBlock state;
    s.p.getStateInformation(state);
    auto saved = readSong({static_cast<const uint8_t*>(state.getData()), state.getSize()});
    REQUIRE(saved.lane().takes.size() == 1);
    CHECK(saved.lane().takes.front().name == "Paid");
    CHECK(saved.receipt.find("Out 44") != std::string::npos);
    s.open();
    untilUI([&] { return !test::byId(*s.window, "Activity")->isVisible(); });
    CHECK(s.p.book.get().lane().takes.size() == 1);
    CHECK(calls == 1);
    control(*s.window, "Undo").onClick();
    CHECK(s.p.book.get().lane().takes.empty());
}

TEST_CASE("Every paid take a recall overtakes can be recovered, the first one first", "[durable]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.bars = 1;
    song.lane().a = std::make_shared<Clip>(Clip{song.grid, 1, {{0, 41, 60, 98}}});
    std::atomic<int> calls = 0, answered = 0;
    Session s(song);
    s.p.account->connect("offline", false).get();
    s.p.services.request = [&](auto&, auto&, std::stop_token stop) -> std::string {
        const int call = ++calls;
        while (answered < call && !stop.stop_requested())
            juce::Thread::sleep(1);
        return R"({"status":"completed","usage":{"input_tokens":20,"output_tokens":44},"output":[{"type":"message","content":[{"type":"output_text","text":"{\"parts\":[{\"track\":2,\"title\":\"Paid )" +
               std::to_string(call) + R"(\",\"idea\":\"Carry\",\"bars\":[[4,40,480,96]]}]}"}]}]})";
    };
    for (int take = 1; take <= 2; ++take) {
        control(*s.window, "Generate").onClick();
        untilUI([&] { return calls == take; });
        auto recalled = song;
        recalled.brief = "Recall " + std::to_string(take);
        const auto bytes = saveSong(recalled);
        s.p.setStateInformation(bytes.data(), int(bytes.size()));
        answered = take;
        untilUI([&] { return !s.p.running && !s.p.completed; });
    }
    for (const char* name : {"Paid 1", "Paid 2"}) {
        INFO(name);
        untilUI([&] { return control(*s.window, "Regenerate").getButtonText() == "Recover take"; });
        control(*s.window, "Regenerate").onClick();
        REQUIRE(s.p.book.get().lane().takes.size() == 1);
        CHECK(s.p.book.get().lane().takes.front().name == name);
    }
    CHECK(control(*s.window, "Regenerate").getButtonText() != "Recover take");
    CHECK(calls == 2);
}

namespace {
const auto dot = juce::String::fromUTF8(" \xc2\xb7 ");
// One bar of a recording on Bass's A and nothing else.
Song audioOnly() {
    Song s;
    s.lane().a = std::make_shared<Clip>(Clip{{120, 4, 4}, 1, {}, std::vector<float>(96000, 0.5f), 48000});
    return s;
}
juce::Button& mode(juce::Component& ed, Mode m) { return control(ed, Composer::mode(int(m)).toRawUTF8()); }
} // namespace

TEST_CASE("Each mode says before it is chosen whether it can run, and the request says itself", "[compose-sentence]") {
    juce::ScopedJuceInitialiser_GUI gui;
    struct Expect {
        Mode mode;
        juce::String need, sentence;
    };
    auto check = [](const Song& song, std::initializer_list<Expect> expected) {
        Session s(song);
        s.p.skipWelcome = true;
        s.open();
        auto& ed = *s.window;
        auto& generate = *dynamic_cast<juce::Button*>(test::byId(ed, "Generate"));
        auto& sentence = *test::byId(ed, "Request part")->getParentComponent();
        for (const auto& e : expected) {
            INFO(Composer::mode(int(e.mode)));
            auto& choice = mode(ed, e.mode);
            CHECK(choice.getDescription() == e.need);
            if (e.need.isNotEmpty())
                CHECK(choice.getTooltip() == e.need);
            choice.onClick();
            REQUIRE(s.p.book.get().mode == e.mode);
            CHECK(generate.getDescription() == e.sentence);
            CHECK(sentence.getTitle() == e.sentence);
            CHECK(generate.isEnabled() == e.need.isEmpty());
            if (e.need.isNotEmpty())
                CHECK(generate.getButtonText() == e.need);
            else
                CHECK(generate.getButtonText().contains(dot + "$"));
            for (auto* word : sentence.getChildren())
                if (word->isVisible())
                    CHECK(word->getRight() <= sentence.getWidth());
        }
    };
    SECTION("The example") {
        check(exampleSong(), {{Mode::continuation, "", "Continue Bass from Take 02 for 4 bars"},
                              {Mode::bridge, "", "Bridge Bass from A to B in 4 bars"},
                              {Mode::part, "", "Write Bass for 4 bars"},
                              {Mode::transcribe, "Needs audio in A or B", "Transcribe Bass to MIDI"},
                              {Mode::replace, "", "Replace Bass Take 02 with 4 new bars"},
                              {Mode::extract, "Needs a mix in A or B", "Split a mix into 4 parts"},
                              {Mode::vary, "", "Write 3 takes of Bass Take 02"}});
    }
    SECTION("An empty project") {
        check(Song{}, {{Mode::continuation, "Needs a clip on Bass", "Continue Bass from no clip for 4 bars"},
                       {Mode::bridge, "Needs a clip on Bass", "Bridge Bass from A to B in 4 bars"},
                       {Mode::part, "Needs a brief or a phrase", "Write Bass for 4 bars"},
                       {Mode::transcribe, "Needs audio in A or B", "Transcribe Bass to MIDI"},
                       {Mode::replace, "Needs a clip on Bass", "Replace Bass no clip with 4 new bars"},
                       {Mode::extract, "Needs a mix in A or B", "Split a mix into 4 parts"},
                       {Mode::vary, "Needs MIDI selected", "Write 3 takes of Bass no clip"}});
    }
    SECTION("A part with only a recording") {
        check(audioOnly(), {{Mode::continuation, "", "Continue Bass from A for 4 bars"},
                            {Mode::bridge, "Needs a landing in B", "Bridge Bass from A to B in 4 bars"},
                            {Mode::part, "", "Write Bass for 4 bars"},
                            {Mode::transcribe, "", "Transcribe Bass A to MIDI"},
                            {Mode::replace, "", "Replace Bass A with 4 new bars"},
                            {Mode::extract, "", "Split Bass" + dot + "A into 4 parts"},
                            {Mode::vary, "Needs MIDI selected", "Write 3 takes of Bass A"}});
    }
}

TEST_CASE("What the request's words say is what the provider receives, in every mode", "[compose-sentence]") {
    juce::ScopedJuceInitialiser_GUI gui;
    // The project as the words say it: the mode chosen, the part word, the clip word and the number.
    auto send = [](const Song& song, Mode chosen, bool everyPart) {
        INFO(Composer::mode(int(chosen)) << (everyPart ? ", all parts" : ""));
        Session s(song);
        auto& ed = *s.window;
        s.p.account->connect("offline", false).get();
        std::vector<std::string> bodies;
        s.p.services.request = [&](auto&, auto& body, std::stop_token) {
            bodies.push_back(body);
            return reply(R"({"parts":[]})");
        };
        mode(ed, chosen).onClick();
        auto& part = *dynamic_cast<juce::ComboBox*>(test::byId(ed, "Request part"));
        auto& clip = *dynamic_cast<juce::ComboBox*>(test::byId(ed, "Request clip"));
        auto& bars = *dynamic_cast<juce::TextEditor*>(test::byId(ed, "Output bars"));
        if (everyPart) {
            REQUIRE(part.isVisible());
            part.setSelectedId(2, juce::sendNotificationSync);
        }
        auto& generate = control(ed, "Generate");
        const auto sentence = generate.getDescription();
        auto heard = s.p.book.get();
        heard.mode = chosen;
        bool band = false;
        if (part.isVisible()) {
            band = part.getSelectedId() == 2;
            CHECK(sentence.contains(" " + part.getText() + " "));
        }
        if (clip.isVisible()) {
            heard.lane().pick = clip.getSelectedId() - 1;
            CHECK(sentence.contains(" " + clip.getText()));
        }
        if (bars.isVisible()) {
            heard.bars = bars.getText().getIntValue();
            CHECK(sentence.contains(" " + bars.getText() + " "));
        }
        generate.onClick();
        untilUI([&] { return !bodies.empty() && !test::byId(ed, "Activity")->isVisible(); });
        REQUIRE(bodies.size() == 1);
        CHECK(bodies.front() == proposal(heard, band).body);
        if (bars.isVisible())
            CHECK(bodies.front().find("Write exactly " + bars.getText().toStdString() + " bars") != std::string::npos);
        return sentence;
    };
    const auto example = exampleSong();
    for (auto chosen : {Mode::continuation, Mode::bridge, Mode::part, Mode::replace, Mode::vary})
        send(example, chosen, false);
    for (auto chosen : {Mode::continuation, Mode::bridge, Mode::part, Mode::replace})
        CHECK(send(example, chosen, true).contains("all 4 parts"));
    CHECK(send(audioOnly(), Mode::transcribe, false) == "Transcribe Bass A to MIDI");
    CHECK(send(audioOnly(), Mode::extract, false) == "Split Bass" + dot + "A into 4 parts");
}

TEST_CASE("Both send buttons carry their own request's price, with the retry's when it is ticked",
          "[compose-sentence]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.bars = 1;
    auto& l = song.lane();
    l.a = std::make_shared<Clip>(Clip{song.grid, 1, {{0, 41, 480, 98}}});
    l.add(*l.a, "Answer", {}, 0, 0);
    l.pick = 2;
    auto before = song;
    before.lane().pick = 0;
    Session s(song);
    auto& ed = *s.window;
    auto& review = control(ed, "Review");
    CHECK(review.getTitle() == "Retry once if no take is usable");
    CHECK_FALSE(review.getToggleState());
    for (bool twice : {false, true}) {
        INFO("Retry " << twice);
        review.setToggleState(twice, juce::sendNotificationSync);
        CHECK(control(ed, "Generate").getButtonText() ==
              "Continue from Take 01" + dot + dollars(forecast(song, false, twice)));
        CHECK(control(ed, "Regenerate").getButtonText() ==
              "Another after A" + dot + dollars(forecast(before, false, twice)));
    }
    CHECK(forecast(song, false, true) > forecast(song, false, false));
    control<juce::ComboBox>(ed, "Request part").setSelectedId(2, juce::sendNotificationSync);
    CHECK(control(ed, "Generate").getButtonText() == "Continue 1 part" + dot + dollars(forecast(song, true, true)));
}

TEST_CASE("The retry tick decides whether a request with no usable take is sent again", "[compose-sentence]") {
    juce::ScopedJuceInitialiser_GUI gui;
    for (bool twice : {false, true}) {
        INFO("Retry " << twice);
        std::atomic<int> calls{};
        Session s(exampleSong());
        auto& ed = *s.window;
        s.p.account->connect("offline", false).get();
        s.p.services.request = [&](auto&, auto&, std::stop_token) {
            ++calls;
            return reply(R"({"parts":[]})");
        };
        const auto before = s.p.book.get();
        if (twice)
            control(ed, "Review").triggerClick();
        untilUI([&] { return control(ed, "Review").getToggleState() == twice; });
        control(ed, "Generate").onClick();
        untilUI([&] { return calls > 0 && !test::byId(ed, "Activity")->isVisible(); });
        CHECK(calls == (twice ? 2 : 1));
        CHECK(s.p.book.get() == before);
    }
}

TEST_CASE("Every word of the request is a control the keyboard reaches, and the line reads as one",
          "[compose-sentence]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s(exampleSong());
    auto& ed = *s.window;
    for (const char* gone : {"All parts", "Focus", "Request"})
        CHECK(test::byId(ed, gone) == nullptr);
    mode(ed, Mode::continuation).onClick();
    auto& part = control<juce::ComboBox>(ed, "Request part");
    auto& clip = control<Choice>(ed, "Request clip");
    auto& bars = control<juce::TextEditor>(ed, "Output bars");
    auto& sentence = *part.getParentComponent();
    CHECK(sentence.getTitle() == "Continue Bass from Take 02 for 4 bars");
    CHECK(sentence.isAccessible());
    const auto order = ed.createKeyboardFocusTraverser()->getAllComponents(&ed);
    for (const char* word : {"Request part", "Request clip", "Output bars", "Review"})
        CHECK(test::byId(ed, word)->getTitle().isNotEmpty());
    auto at = [&](const char* id) {
        INFO(id);
        auto* c = test::byId(ed, id);
        REQUIRE(c);
        auto found = std::find(order.begin(), order.end(), c);
        REQUIRE(found != order.end());
        return found - order.begin();
    };
    CHECK(at("Vary") < at("Request part"));
    CHECK(at("Request part") < at("Request clip"));
    CHECK(at("Request clip") < at("Output bars"));
    CHECK(at("Output bars") < at("Brief"));
    CHECK(at("Brief") < at("Generate"));
    CHECK(at("Review") > at("Generate"));

    // The clip word lists the part's clips, each with the tag its cell in the grid shows.
    const auto song = s.p.book.get();
    const auto& lane = song.lane();
    int clips = 0;
    for (int slot = 0; slot < 2 + int(lane.takes.size()); ++slot)
        clips += bool(lane.at(slot));
    REQUIRE(clip.getNumItems() == clips);
    for (int i = 0; i < clip.getNumItems(); ++i) {
        const int slot = clip.getItemId(i) - 1;
        CHECK(clip.getItemText(i) == slotName(slot));
        CHECK(clip.tag(slot + 1) == origin(lane, slot));
    }
    clip.setSelectedId(1, juce::sendNotificationSync);
    CHECK(s.p.book.get().lane().pick == 0);
    CHECK(sentence.getTitle() == "Continue Bass from A for 4 bars");
    part.setSelectedId(2, juce::sendNotificationSync);
    CHECK(sentence.getTitle().startsWith("Continue all 4 parts from "));
    CHECK_FALSE(clip.isVisible());
    part.setSelectedId(1, juce::sendNotificationSync);
    bars.setText("6");
    untilUI([&] { return s.p.book.get().bars == 6; });
    CHECK(sentence.getTitle() == "Continue Bass from A for 6 bars");
}

TEST_CASE("Split mix's parts word runs Identify parts", "[compose-sentence]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s(audioOnly());
    auto& ed = *s.window;
    mode(ed, Mode::extract).onClick();
    auto& split = control(ed, "Split into");
    CHECK(split.getButtonText() == "4 parts");
    // The editor asks the vault for a key as it opens, and the answer comes on another thread.
    untilUI([&] { return !s.p.account->status().canSend(); });
    split.onClick();
    auto& sheet = control<juce::Component>(ed, "Panel");
    auto& account = control<juce::Component>(sheet, "Account");
    control(account, "Cancel").onClick();
    REQUIRE_FALSE(sheet.isVisible());
    s.p.account->connect("offline", false).get();
    split.onClick();
    REQUIRE(sheet.isVisible());
    CHECK(control(sheet, "Apply").getButtonText() == "Analyse audio");
    control(sheet, "Cancel").onClick();
    REQUIRE_FALSE(sheet.isVisible());
}

TEST_CASE("A paid analysis waits for the next window until its review is answered", "[durable]") {
    juce::ScopedJuceInitialiser_GUI gui;
    std::atomic<int> calls = 0;
    Session s(audioOnly());
    s.p.account->connect("offline", false).get();
    s.p.services.request = [&](auto&, auto&, std::stop_token) -> std::string {
        ++calls;
        return R"({"status":"completed","usage":{"input_tokens":10,"output_tokens":15},"output":[{"type":"message","content":[{"type":"output_text","text":"{\"parts\":[{\"name\":\"Bass\",\"voice\":\"mono\",\"character\":\"Plucked.\"}]}"}]}]})";
    };
    mode(*s.window, Mode::extract).onClick();
    control(*s.window, "Split into").onClick();
    const auto dialog = [&]() -> juce::Component& { return *test::byId(*s.window, "Panel"); };
    control(dialog(), "Apply").onClick(); // Analyse audio
    untilUI([&] { return calls == 1 && !s.p.running && !s.p.completed && dialog().isVisible(); });
    const auto before = s.p.book.get();
    const auto asked = control(dialog(), "Apply").getButtonText();
    for (int window = 0; window < 2; ++window) {
        s.open();
        untilUI([&] { return dialog().isVisible(); });
        CHECK(control(dialog(), "Apply").getButtonText() == asked);
    }
    SECTION("Used, it is spent") {
        control(dialog(), "Apply").onClick();
        CHECK_FALSE(s.p.book.get() == before);
    }
    SECTION("Dismissed, it is gone") {
        control(dialog(), "Cancel").onClick();
        CHECK(s.p.book.get() == before);
    }
    s.open();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    CHECK_FALSE(dialog().isVisible());
    CHECK(calls == 1);
}

TEST_CASE("Screenshots: the request in every mode, at both sizes", "[.shots]") {
    test::Shots s("compose");
    auto both = [&](const juce::String& name) {
        s.editor->setSize(1192, 820);
        s.shot(name);
        s.editor->setSize(834, 574);
        s.shot(name + " small");
        s.editor->setSize(1192, 820);
    };
    auto every = [&](const juce::String& project) {
        for (int i = 0; i < 7; ++i) {
            s.click(Composer::mode(i));
            both(project + " " + Composer::mode(i));
        }
    };
    s.click("Skip to editor", s.find("First phrase"));
    every("empty");
    s.click("Load example");
    every("example");
    s.click("Continue");
    dynamic_cast<juce::ComboBox&>(*s.find("Request part")).setSelectedId(2, juce::sendNotificationSync);
    both("example all parts");
    dynamic_cast<juce::ComboBox&>(*s.find("Request part")).setSelectedId(1, juce::sendNotificationSync);
    s.click("Review");
    both("example retry ticked");
    s.click("Review");
    // A quiet mode with the keyboard on it says what it needs; that takes a window with focus.
    s.editor->setVisible(true);
    s.editor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
    juce::Process::makeForegroundProcess();
    s.editor->toFront(true);
    for (int i = 0; i < 10 && !s.find("Transcribe")->hasKeyboardFocus(false); ++i) {
        s.find("Transcribe")->grabKeyboardFocus();
        s.settle(100);
    }
    if (s.find("Transcribe")->hasKeyboardFocus(false))
        s.shot("example Transcribe focused");
    s.editor->removeFromDesktop();
    s.processor.book.restore(audioOnly());
    s.editor.reset(s.processor.createEditor());
    every("recording");
}
