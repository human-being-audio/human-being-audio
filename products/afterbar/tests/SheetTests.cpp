// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The sheets over the editor: the account, the kit and routing help, and a part's own settings.

#include "Helpers.h"
#include <thread>
#include "Account.h"

using namespace afterbar;
using namespace afterbar::test;

TEST_CASE("Account sheet is masked, dismissible, explicit and absent from session state", "[panel]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.prepareToPlay(48000, 256);
    p.book.restore(exampleSong());
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* dialog = test::byId(*editor, "Panel");
    REQUIRE(dialog);
    auto click = [&](juce::Component* parent, const char* id) {
        auto* b = dynamic_cast<juce::Button*>(test::byId(*parent, id));
        REQUIRE(b);
        REQUIRE(b->isEnabled());
        b->onClick();
    };
    for (int i = 0; i < 100 && p.account->status().state == Account::State::unknown; ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    click(editor.get(), "Generate");
    REQUIRE(dialog->isVisible());
    auto* sheet = test::byId(*dialog, "Account");
    REQUIRE(sheet);
    auto* key = dynamic_cast<juce::TextEditor*>(test::byId(*sheet, "API key"));
    REQUIRE(key);
    REQUIRE(key->getPasswordCharacter());
    auto img = editor->createComponentSnapshot(editor->getLocalBounds());
    juce::MemoryOutputStream png;
    REQUIRE(juce::PNGImageFormat().writeImageToStream(img, png));
    REQUIRE(juce::File::getCurrentWorkingDirectory()
                .getChildFile("account.png")
                .replaceWithData(png.getData(), png.getDataSize()));
    CHECK_FALSE(test::byId(*dialog, "Apply")->isVisible());
    auto* keep = dynamic_cast<juce::Button*>(test::byId(*sheet, "Keep key"));
    REQUIRE(keep);
    CHECK(keep->getToggleState());
    key->setText("sk-fake-session-value", false);
    click(sheet, "Cancel");
    CHECK_FALSE(p.account->status().connected());
    click(editor.get(), "OpenAI");
    CHECK(key->getText().isEmpty());
    key->setText("sk-fake-session-value", false);
    keep->setToggleState(false, juce::dontSendNotification);
    click(sheet, "Connect");
    CHECK_FALSE(dialog->isVisible());
    CHECK(p.account->status().state == Account::State::ready);
    CHECK(p.account->key() == "sk-fake-session-value");
    juce::MemoryBlock state;
    p.getStateInformation(state);
    CHECK(std::string_view((const char*)state.getData(), state.getSize()).find("sk-fake-session-value") ==
          std::string_view::npos);
}

TEST_CASE("Drum assignment sheet previews kit notes and applies as one undoable change", "[drum-map][kit-ui]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song s;
    s.focus = 0;
    Clip hits{{120, 4, 4},
              1,
              {{0, 36, 159, 110}, {0, 42, 50, 90}, {240, 38, 106, 102}, {505, 46, 206, 66}, {960, 49, 180, 91}}};
    hits.drums = true;
    s.lane().a = std::make_shared<Clip>(hits);
    Session session(s);
    auto& ed = *session.window;
    auto& dialog = *test::byId(ed, "Panel");
    control(ed, "1 lane").onClick();
    auto& voice = control<VoiceMenu>(ed, "Voice");
    voice.setSelectedId(voiceItem(Voice::drums, drums::Kit::bfd3), juce::sendNotificationSync);
    const auto bfd = session.p.book.get();
    REQUIRE(bfd.lane().kit == drums::Map{drums::Kit::bfd3});
    voice.customKeys();
    auto& kit = control<juce::Component>(dialog, "Drum assignments");
    auto& kick = control<juce::TextEditor>(kit, "Output 1");
    CHECK(kick.getText() == "24");
    CHECK(session.p.book.get() == bfd);
    picture(ed, "kit-bfd");
    control(kit, "Raise 1").onClick();
    CHECK(kick.getText() == "25");
    control(kit, "Reset 1").onClick();
    CHECK(kick.getText() == "24");
    kick.setText("0", true);
    untilUI([&] { return !test::byId(kit, "Lower 1")->isEnabled(); });
    kick.setText("45", true);
    untilUI([&] { return test::byId(kit, "Lower 1")->isEnabled(); });
    CHECK_FALSE(ed.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    control(dialog, "Cancel").onClick();
    CHECK(session.p.book.get() == bfd);
    voice.customKeys();
    kick.setText("128", true);
    untilUI([&] { return !test::byId(dialog, "Apply")->isEnabled(); });
    kick.setText("30", true);
    untilUI([&] { return kit.getDescription() == "Kick and Closed hat meet on key 30, where one plays at a time."; });
    CHECK(test::byId(dialog, "Apply")->isEnabled());
    picture(ed, "kit-collision");
    kick.setText("25", true);
    untilUI([&] { return kit.getDescription().isEmpty(); });
    ed.setSize(834, 574);
    picture(ed, "kit-small");
    control(dialog, "Apply").onClick();
    CHECK(session.p.book.get().lane().kit.output(36) == 25);
    CHECK(session.p.book.get().lane().a->notes == hits.notes);
    control(ed, "Undo").onClick();
    CHECK(session.p.book.get() == bfd);
    control(ed, "Redo").onClick();
    CHECK(session.p.book.get().lane().kit.output(36) == 25);
    ed.setSize(1192, 820);
    picture(ed, "kit-applied");
    control(ed, "2 A").onClick();
    CHECK_FALSE(test::byId(ed, "Kit")->isVisible());
}

TEST_CASE("Routing help is available before and after onboarding and keeps the score untouched", "[routing-ui]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s;
    auto& ed = *s.window;
    auto& start = control<juce::Component>(ed, "First phrase");
    control(start, "Routing").onClick();
    auto& dialog = *test::byId(ed, "Panel");
    auto& daw = control<juce::ComboBox>(dialog, "DAW");
    CHECK(daw.getSelectedId() == 1);
    for (int i = 1; i <= 4; ++i) {
        daw.setSelectedId(i, juce::sendNotificationSync);
        picture(ed, "routing-" + juce::String(i));
    }
    daw.setSelectedId(2, juce::sendNotificationSync);
    control(dialog, "Apply").onClick();
    picture(ed, "routing-welcome");
    control(start, "Skip to editor").onClick();
    control(ed, "Routing").onClick();
    CHECK(daw.getText() == "REAPER");
    CHECK(ed.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK_FALSE(dialog.isVisible());
    CHECK_FALSE(s.p.book.canUndo());
    CHECK(s.p.book.get() == Song{});
}

TEST_CASE("Changing to a hit without a key keeps MIDI out on and Check keys names what it plays as",
          "[drum-map][kit-ui]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song s;
    s.focus = 0;
    auto& lane = s.lane();
    lane.kit = drums::Map{drums::Kit::chromatic};
    lane.a = std::make_shared<Clip>(Clip{{120, 4, 4}, 1, {{0, 36, 190, 112}}});
    lane.add(Clip{{120, 4, 4}, 1, {{0, 81, 110, 92}}}, "Triangle");
    lane.pick = 0;
    Session session(s);
    auto& ed = *session.window;
    control<juce::ComboBox>(ed, "MIDI out").setSelectedId(2, juce::sendNotificationSync);
    REQUIRE(session.p.book.get().send == Send::focus);
    control(ed, "1 Take 1").onClick();
    CHECK(session.p.book.get().send == Send::focus);
    picture(ed, "kit-unmapped");
    CHECK(control(ed, "Check keys").getTooltip() ==
          "Open triangle plays as Closed hat. Open Custom keys to change it.");
    control(ed, "Check keys").onClick();
    auto& dialog = *test::byId(ed, "Panel");
    auto& kit = control<juce::Component>(dialog, "Drum assignments");
    CHECK(kit.getDescription() == "Open triangle plays as Closed hat.");
    picture(ed, "kit-borrowed");
    control<juce::TextEditor>(kit, "Output 2").setText("72", true);
    untilUI([&] { return kit.getDescription().isEmpty(); });
    control(dialog, "Apply").onClick();
    auto saved = session.p.book.get();
    CHECK(readMidi(laneMidi(saved.lane(), *saved.lane().selected()), {}).notes.front().pitch == 72);
    CHECK_FALSE(test::byId(ed, "Check keys")->isVisible());
}

TEST_CASE("The role follows all edited drum sources, including nonstandard MIDI channels", "[drum-map][kit-ui]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song s;
    s.focus = 1;
    auto clip = Clip{{120, 4, 4}, 1, {{0, 42, 220, 96}}};
    s.lane().a = std::make_shared<Clip>(clip);
    s.lane().b = s.lane().a;
    s.lane().add(clip, "Hat");
    Session session(s);
    auto& ed = *session.window;
    control(ed, "2 lane").onClick();
    auto& role = control<VoiceMenu>(ed, "Voice");
    role.setSelectedId(3, juce::sendNotificationSync);
    const auto changed = session.p.book.get();
    for (int i = 0; i < 3; ++i) {
        REQUIRE(changed.lane().at(i)->drums);
        CHECK(changed.lane().at(i)->notes == clip.notes);
    }
    CHECK(changed.lane().channel == 1);
    auto& map = control(ed, "Kit");
    role.customKeys();
    auto& dialog = *test::byId(ed, "Panel");
    auto& kit = control<juce::Component>(dialog, "Drum assignments");
    control<juce::TextEditor>(kit, "Output 1").setText("127", true);
    control(dialog, "Apply").onClick();
    CHECK(session.p.book.get().lane().kit.output(42) == 127);
    role.setSelectedId(1, juce::sendNotificationSync);
    CHECK_FALSE(map.isVisible());
    CHECK_FALSE(session.p.book.get().lane().a->drums);
    CHECK(session.p.book.get().lane().outputMap().output(42) == 42);
}

TEST_CASE("Additional drum keys stay editable across pages and valid when the editor reopens", "[drum-map][kit-ui]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song s;
    s.focus = 0;
    Clip phrase{{120, 4, 4}, 1};
    phrase.drums = true;
    for (int key = 35; key <= 51; ++key)
        phrase.notes.push_back({(key - 35) * 120, key, 80, 100});
    s.lane().a = std::make_shared<Clip>(phrase);
    Session session(s);
    auto& ed = *session.window;
    auto& dialog = *test::byId(ed, "Panel");
    control(ed, "1 lane").onClick();
    auto& voice = control<VoiceMenu>(ed, "Voice");
    voice.setSelectedId(voiceItem(Voice::drums, drums::Kit::bfd3), juce::sendNotificationSync);
    voice.customKeys();
    auto& kit = control<juce::Component>(dialog, "Drum assignments");
    for (int i = 0; i < 2; ++i)
        control(kit, "Next notes").onClick();
    auto& ride = control<juce::TextEditor>(kit, "Output 1");
    CHECK(ride.getText() == "60");
    CHECK_FALSE(test::byId(kit, "Output 2")->isVisible());
    ride.setText("65", true);
    control(kit, "Previous notes").onClick();
    control(dialog, "Apply").onClick();
    CHECK(session.p.book.get().lane().kit.output(51) == 65);
    session.open();
    CHECK(control(*session.window, "Kit").getButtonText().contains("BFD3"));
}

TEST_CASE("Return saves through the system vault and a failed write never switches sessions", "[vault]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s(exampleSong());
    auto& ed = *s.window;
    s.p.account->connect("old-key", false).get();
    s.p.account->setVault([](Credential, auto&) -> std::string { throw std::runtime_error("Store locked"); });
    control(ed, "OpenAI").onClick();
    auto& dialog = control<juce::Component>(ed, "Panel");
    auto& sheet = control<juce::Component>(dialog, "Account");
    control(sheet, "Replace key").onClick();
    auto& key = control<juce::TextEditor>(sheet, "API key");
    key.setText("new-key", false);
    CHECK(key.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    untilUI([&] { return sheet.getDescription().contains("Store locked"); });
    CHECK(dialog.isVisible());
    CHECK(s.p.account->key() == "old-key");
    s.p.account->setVault([](Credential op, const std::string& key) {
        if (juce::MessageManager::getInstance()->isThisTheMessageThread() || op != Credential::save)
            throw std::runtime_error("Use secure storage off the UI thread");
        return key;
    });
    control(sheet, "Connect").onClick();
    untilUI([&] { return !dialog.isVisible(); });
    CHECK(s.p.account->key() == "new-key");
    CHECK(key.getText().isEmpty());
}

TEST_CASE("The wizard lets the musician audition during analysis and confirm one instrument without paying twice",
          "[activity][solo]") {
    juce::ScopedJuceInitialiser_GUI gui;
    std::atomic<int> calls{};
    std::atomic<bool> release{};
    Session s;
    s.p.account->connect("offline", false).get();
    s.p.services.request = [&](auto&, auto&, std::stop_token stop) -> std::string {
        ++calls;
        while (!release && !stop.stop_requested())
            std::this_thread::yield();
        return R"({"status":"completed","usage":{"input_tokens":10,"input_tokens_details":{"cached_tokens":0,"cache_write_tokens":0},"output_tokens":15},"output":[{"type":"message","content":[{"type":"output_text","text":"{\"parts\":[{\"name\":\"Bass\",\"voice\":\"mono\",\"character\":\"Plucked, with slides.\"}]}"}]}]})";
    };
    auto& ed = *s.window;
    auto& guide = control<juce::Component>(ed, "First phrase");
    control(guide, "Record audio").onClick();
    control<juce::ComboBox>(guide, "Length").setSelectedId(1, juce::sendNotificationSync);
    control(guide, "Arm phrase").onClick();
    s.play(0, 200, true, false);
    untilUI([&] { return s.p.capture.state() == State::idle; });
    auto original = s.p.book.get().lane().a;
    control(guide, "Identify parts").onClick();
    auto& dialog = control<juce::Component>(ed, "Panel");
    control(dialog, "Apply").onClick();
    auto& activity = control<juce::Component>(ed, "Activity");
    untilUI([&] { return activity.getDescription().contains("OpenAI"); });
    CHECK(activity.getDescription().contains("Identifying"));
    control(guide, "Play phrase").onClick();
    CHECK(activity.isVisible());
    picture(ed, "pending-phrase");
    release = true;
    untilUI([&] { return dialog.isVisible(); });
    CHECK_FALSE(activity.isVisible());
    picture(ed, "solo-review");
    REQUIRE(control(dialog, "Apply").getButtonText() == "Use this part");
    SECTION("A recalled project wins over an open review") {
        auto restored = exampleSong();
        s.p.book.restore(restored);
        control(dialog, "Apply").onClick();
        CHECK(s.p.book.get() == restored);
        return;
    }
    SECTION("Accept the suggestion") {}
    control(dialog, "Apply").onClick();
    CHECK_FALSE(guide.isVisible());
    CHECK(s.p.book.get().lane().a == original);
    CHECK(s.p.book.get().mode == Mode::transcribe);
    CHECK(control(ed, "Generate").getButtonText() == "Transcribe Bass");
    CHECK(calls == 1);
    picture(ed, "solo-ready");
}

TEST_CASE("A part's name opens its settings beside it, and each one changes the part as one undo step",
          "[song-parts]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto song = exampleSong();
    Session s(song);
    auto& ed = *s.window;
    CHECK_FALSE(test::byId(ed, "Part name"));
    auto& title = control(ed, "2 lane");
    title.onClick();
    REQUIRE(s.p.book.get().focus == 1);
    auto& name = control<juce::TextEditor>(ed, "Part name");
    auto& settings = *name.getParentComponent();
    CHECK(settings.getTitle() == juce::String(song.lanes[1].name) + " settings");
    CHECK(drawn(ed, settings).getX() > drawn(ed, title).getRight() - 12);
    CHECK(ed.getLocalBounds().contains(drawn(ed, *settings.getParentComponent())));
    std::vector<Song> steps{s.p.book.get()};
    auto step = [&](auto&& edit) {
        edit();
        steps.push_back(s.p.book.get());
        CHECK(steps.back() != steps[steps.size() - 2]);
        return steps.back().lanes[1];
    };
    CHECK(step([&] {
              name.setText("Low end", false);
              name.onReturnKey();
          }).name == "Low end");
    CHECK_FALSE(test::byId(ed, "Part name"));
    title.onClick();
    name.setText("Oops", false);
    name.onEscapeKey();
    CHECK(s.p.book.get() == steps.back());
    title.onClick();
    auto& voice = control<VoiceMenu>(ed, "Voice");
    const auto other = song.lanes[1].voice == Voice::poly ? Voice::mono : Voice::poly;
    CHECK(step([&] { voice.setSelectedId(voiceItem(other, {}), juce::sendNotificationSync); }).voice == other);
    CHECK(step([&] { control<juce::ComboBox>(ed, "Channel").setSelectedId(9, juce::sendNotificationSync); }).channel ==
          9);
    CHECK(step([&] {
              control<juce::ComboBox>(ed, "Bend range").setSelectedId(12, juce::sendNotificationSync);
          }).bendRange == 12);
    auto& arp = control<juce::ComboBox>(ed, "Arpeggiate");
    CHECK(arp.getItemText(1) == juce::String("Follow ") + song.lanes[0].name);
    voice.setSelectedId(voiceItem(Voice::poly, {}), juce::sendNotificationSync);
    if (s.p.book.get() != steps.back())
        steps.push_back(s.p.book.get());
    auto follows = step([&] { arp.setSelectedId(2, juce::sendNotificationSync); });
    CHECK(follows.arpSource == 0);
    CHECK(follows.voice == Voice::mono);
    auto& remove = control(ed, "Remove part");
    remove.onClick();
    CHECK(remove.getButtonText() == "Confirm removal");
    CHECK(s.p.book.get() == steps.back());
    remove.onClick();
    steps.push_back(s.p.book.get());
    CHECK(steps.back().count() == song.count() - 1);
    CHECK_FALSE(test::byId(ed, "Part name"));
    for (size_t i = steps.size() - 1; i > 0; --i) {
        control(ed, "Undo").onClick();
        CHECK(s.p.book.get() == steps[i - 1]);
    }
    CHECK_FALSE(s.p.book.canUndo());
}

TEST_CASE("A part name typed and not confirmed is the part's when the window closes", "[song-parts]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s(exampleSong());
    control(*s.window, "2 lane").onClick();
    const auto opened = s.p.book.get();
    control<juce::TextEditor>(*s.window, "Part name").setText("Low end", false);
    CHECK(s.p.book.get() == opened);
    s.window.reset();
    CHECK(s.p.book.get().lanes[1].name == "Low end");
    s.p.book.undo();
    CHECK(s.p.book.get() == opened);
}

TEST_CASE("A part with no music takes the channel a new part of its voice takes", "[song-parts]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto song = exampleSong();
    song.lanes[0].channel = 9;
    Session s(song);
    auto& ed = *s.window;
    control(ed, "Add part").onClick();
    auto channel = [&] { return s.p.book.get().lane().channel; };
    REQUIRE(channel() == 4);
    auto& voice = control<VoiceMenu>(ed, "Voice");
    const int kit = voiceItem(Voice::drums, drums::Kit::addictiveDrums), poly = voiceItem(Voice::poly, {});
    voice.setSelectedId(kit, juce::sendNotificationSync);
    CHECK(channel() == 10);
    CHECK(control<juce::ComboBox>(ed, "Channel").getSelectedId() == 10);
    voice.setSelectedId(poly, juce::sendNotificationSync);
    CHECK(channel() == 4);
    // A channel the player chose stays, and so does the channel of a part that has clips.
    control<juce::ComboBox>(ed, "Channel").setSelectedId(7, juce::sendNotificationSync);
    voice.setSelectedId(kit, juce::sendNotificationSync);
    CHECK(channel() == 7);
    control(ed, "2 lane").onClick();
    REQUIRE(s.p.book.get().focus == 1);
    control<VoiceMenu>(ed, "Voice").setSelectedId(kit, juce::sendNotificationSync);
    CHECK(s.p.book.get().lane().voice == Voice::drums);
    CHECK(channel() == song.lanes[1].channel);
}

TEST_CASE("Opening the settings of the part that is playing leaves its preview playing", "[song-parts]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s(exampleSong());
    auto& ed = *s.window;
    const int focus = s.p.book.get().focus;
    control(ed, "Play").onClick();
    s.play(0, 2, false, false);
    REQUIRE(s.p.preview.ready());
    const int tick = s.p.preview.position;
    REQUIRE(tick >= 0);
    control(ed, (std::to_string(focus + 1) + " lane").c_str()).onClick();
    CHECK(test::byId(ed, "Part name"));
    // A preview started again is not ready until the audio thread has taken it.
    CHECK(s.p.preview.ready());
    CHECK(s.p.preview.position == tick);
}

TEST_CASE("A malformed key never replaces the saved key, and Escape from the field dismisses the modal", "[vault]") {
    juce::ScopedJuceInitialiser_GUI gui;
    std::atomic<int> attempts{};
    Session s(exampleSong());
    s.p.account->setVault([&](Credential, const std::string& key) {
        ++attempts;
        return key;
    });
    auto& ed = *s.window;
    control(ed, "OpenAI").onClick();
    auto& dialog = control<juce::Component>(ed, "Panel");
    auto& sheet = control<juce::Component>(dialog, "Account");
    auto& key = control<juce::TextEditor>(sheet, "API key");
    key.setText("sk-bad!", false);
    control(sheet, "Connect").onClick();
    untilUI([&] { return key.isEnabled(); });
    CHECK(attempts == 0);
    CHECK(sheet.getDescription().contains("Enter an OpenAI API key"));
    CHECK(key.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    untilUI([&] { return !dialog.isVisible(); });
    untilUI([&] { return s.p.account->status().state == Account::State::none; });
}

TEST_CASE("A desktop editor routes typed keys, Return and Escape to Connect", "[.desktop-keyboard]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s;
    auto& editor = *s.window;
    editor.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    editor.toFront(true);
    auto* peer = editor.getPeer();
    REQUIRE(peer);
    control(control<juce::Component>(editor, "First phrase"), "Connect").onClick();
    auto& dialog = control<juce::Component>(editor, "Panel");
    auto& sheet = control<juce::Component>(dialog, "Account");
    auto& field = control<juce::TextEditor>(sheet, "API key");
    untilUI([&] { return field.hasKeyboardFocus(false); });
    s.p.account->setVault([](Credential, const auto&) -> std::string { throw std::runtime_error("Unexpected write"); });
    REQUIRE(peer->handleKeyPress(juce::KeyPress('!', {}, '!')));
    REQUIRE(field.getText() == "!");
    REQUIRE(peer->handleKeyPress(juce::KeyPress(juce::KeyPress::returnKey)));
    untilUI([&] { return sheet.getDescription().contains("Enter an OpenAI API key"); });
    REQUIRE(peer->handleKeyPress(juce::KeyPress(juce::KeyPress::escapeKey)));
    untilUI([&] { return !dialog.isVisible(); });
    CHECK(field.getText().isEmpty());
    editor.removeFromDesktop();
}

TEST_CASE("A part's settings leave the keyboard where it was until Tab steps in, and a new part's name takes it",
          "[.desktop-keyboard]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto song = exampleSong();
    Session s(song);
    auto& ed = *s.window;
    ed.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    ed.toFront(true);
    auto* peer = ed.getPeer();
    REQUIRE(peer);
    auto& title = control(ed, "2 lane");
    title.grabKeyboardFocus();
    untilUI([&] { return title.hasKeyboardFocus(false); });
    title.onClick();
    auto* name = dynamic_cast<juce::TextEditor*>(test::byId(ed, "Part name"));
    REQUIRE(name);
    CHECK(title.hasKeyboardFocus(false));
    const auto opened = s.p.book.get();
    // A key the box does not use is not typed into the name.
    peer->handleKeyPress(juce::KeyPress('x', {}, 'x'));
    CHECK(name->getText() == juce::String(song.lanes[1].name));
    CHECK(s.p.book.get() == opened);
    peer->handleKeyPress(juce::KeyPress(juce::KeyPress::tabKey));
    untilUI([&] { return name->hasKeyboardFocus(false); });
    peer->handleKeyPress(juce::KeyPress('x', {}, 'x'));
    CHECK(name->getText() == "x");
    peer->handleKeyPress(juce::KeyPress(juce::KeyPress::escapeKey));
    untilUI([&] { return test::byId(ed, "Part name") == nullptr; });
    untilUI([&] { return title.hasKeyboardFocus(false); });
    CHECK(s.p.book.get() == opened);
    control(ed, "Add part").onClick();
    untilUI([&] {
        auto* added = test::byId(ed, "Part name");
        return added && added->hasKeyboardFocus(false);
    });
    ed.removeFromDesktop();
}
