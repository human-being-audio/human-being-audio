// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Shots.h"
#include "Account.h"
#include "InstrumentSound.h"
#include "Roll.h"
#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

using namespace afterbar;

namespace {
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
struct Transport : juce::AudioPlayHead {
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    PositionInfo info;
};
struct Session {
    Transport head;
    Processor p;
    Window window;
    explicit Session(Song song = {}) {
        head.info.setBpm(120.);
        head.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
        head.info.setIsPlaying(false);
        p.setPlayHead(&head);
        p.prepareToPlay(48000, 480);
        p.book.restore(std::move(song));
        window.reset(p.createEditor());
        window->setSize(1192, 820);
        window->setVisible(true);
    }
    // The focused part's voice, in the panel its name opens.
    VoiceMenu& voice() {
        if (!test::byId(*window, "Voice"))
            control(*window, (juce::String(p.book.get().focus + 1) + " lane").toRawUTF8()).onClick();
        return control<VoiceMenu>(*window, "Voice");
    }
    juce::Component& sheet() { return *test::byId(*window, "Panel"); }
    void record() {
        auto& guide = control<juce::Component>(*window, "First phrase");
        control(guide, "Record audio").onClick();
        control<juce::ComboBox>(guide, "Length").setSelectedId(1, juce::sendNotificationSync);
        control(guide, "Arm phrase").onClick();
        juce::AudioBuffer<float> buffer{2, 480};
        head.info.setIsPlaying(true);
        for (int i = 0; i < 200; ++i) {
            head.info.setPpqPosition(i / 50.);
            head.info.setPpqPositionOfLastBarStart(i / 200 * 4.);
            for (int j = 0; j < 480; ++j) {
                const double t = (i * 480 + j) / 48000.;
                const auto a = float((.7 * std::exp(-5. * std::fmod(t, .25)) + .07) * std::sin(t * 1382.3));
                buffer.setSample(0, j, a);
                buffer.setSample(1, j, a * .7f);
            }
            juce::MidiBuffer events;
            p.processBlock(buffer, events);
        }
        untilUI([&] { return p.capture.state() == State::idle; });
    }
};
constexpr auto ad2 = drums::Kit::addictiveDrums;
Clip groove() {
    Clip c{{120, 4, 4},
           1,
           {{0, 36, 120, 110},
            {0, 42, 100, 80},
            {480, 42, 100, 70},
            {960, 38, 120, 105},
            {960, 42, 100, 80},
            {1440, 46, 200, 75},
            {1920, 36, 120, 108},
            {2400, 37, 90, 60},
            {2880, 38, 120, 104},
            {3360, 49, 300, 95}}};
    c.drums = true;
    return c;
}
Song drumSong() {
    Song s;
    s.focus = 0;
    s.lane().a = std::make_shared<Clip>(groove());
    return s;
}
using Hits = std::vector<std::pair<int, int>>;
Hits hits(const std::vector<Note>& notes) {
    Hits out;
    for (auto n : notes)
        out.emplace_back(n.tick, n.pitch);
    std::sort(out.begin(), out.end());
    return out;
}
Hits sent(const Clip& clip, drums::Kit kit) {
    Hits out;
    for (auto n : clip.notes)
        out.emplace_back(n.tick, drums::destination(kit, n.pitch));
    std::sort(out.begin(), out.end());
    return out;
}
// Whether a mouse drag on the button reaches what it exports, which this keeps from starting a drag of the desktop's.
bool dragsOut(juce::Component& root, const juce::String& id) {
    auto& button = dynamic_cast<ExportButton&>(*test::byId(root, id));
    int count = 0;
    auto write = std::exchange(button.drag, [&] { ++count; });
    const auto from = button.getLocalBounds().getCentre().toFloat();
    auto event = [&](juce::Point<float> at) {
        using Mouse = juce::MouseInputSource;
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
                                juce::ModifierKeys::leftButtonModifier, Mouse::defaultPressure,
                                Mouse::defaultOrientation, Mouse::defaultRotation, Mouse::defaultTiltX,
                                Mouse::defaultTiltY, &button, &button, now, from, now, 1, at != from);
    };
    button.mouseDown(event(from));
    button.mouseDrag(event(from.translated(20, 12)));
    button.mouseUp(event(from.translated(20, 12)));
    button.drag = std::move(write);
    return count == 1;
}
void dropDrumPhrase(juce::Component& editor) {
    static juce::TemporaryFile midi(".mid");
    Clip c{{120, 4, 4}, 1, {{0, 36, 120, 100}, {960, 38, 120, 100}, {1920, 36, 120, 100}, {2880, 38, 120, 100}}};
    auto bytes = midiFile(c, 10);
    REQUIRE(midi.getFile().replaceWithData(bytes.data(), bytes.size()));
    dynamic_cast<juce::FileDragAndDropTarget&>(editor).filesDropped({midi.getFile().getFullPathName()}, 0, 0);
}
} // namespace

TEST_CASE("One voice menu lists every kit, and choosing one is one undo step", "[kit][kit-menu]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto song = exampleSong();
    song.focus = 1;
    Session s(song);
    auto& ed = *s.window;
    auto& voice = s.voice();
    auto lists = [](juce::ComboBox& box) {
        CHECK(box.getNumItems() == 2 + drums::count);
        CHECK(box.getItemText(box.indexOfItemId(1)) == "Polyphonic");
        CHECK(box.getItemText(box.indexOfItemId(2)) == "Mono");
        for (int i = 0; i < drums::count; ++i)
            CHECK(box.getItemText(box.indexOfItemId(firstKitItem + i)) == juce::String(drums::layouts[i].title.data()));
    };
    lists(voice);
    REQUIRE(s.p.book.get().lane().voice == Voice::mono);
    voice.setSelectedId(voiceItem(Voice::drums, ad2), juce::sendNotificationSync);
    auto chosen = s.p.book.get().lane();
    CHECK(chosen.voice == Voice::drums);
    CHECK(chosen.kit == drums::Map{ad2});
    CHECK(voice.getText() == "Addictive Drums 2");
    CHECK(control(ed, "Kit").getButtonText() == "plays Addictive Drums 2");
    CHECK(s.p.lastKit.get() == ad2);
    CHECK(s.p.book.get().lanes[0].kit == drums::Map{});
    control(ed, "Undo").onClick();
    CHECK(s.p.book.get().lane().voice == Voice::mono);
    CHECK(s.p.book.get().lane().kit == drums::Map{});
    CHECK(s.p.book.get() == song);
    CHECK_FALSE(test::byId(ed, "Kit")->isVisible());
    control(ed, "Redo").onClick();
    CHECK(s.p.book.get().lane() == chosen);

    auto& role = s.voice();
    lists(role);
    CHECK(role.getSelectedId() == voiceItem(Voice::drums, ad2));
    CHECK(test::byId(ed, "Destination kit") == nullptr);
}

TEST_CASE("A drum part on Addictive Drums 2 sends its keys on MIDI out, clip drag and export", "[kit][drum-map]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s(drumSong());
    auto& ed = *s.window;
    s.voice().setSelectedId(voiceItem(Voice::drums, ad2), juce::sendNotificationSync);
    auto song = s.p.book.get();
    CHECK(song.lane().a->notes == groove().notes);
    CHECK(hits(readMidi(laneMidi(song.lane(), *song.lane().a), {}).notes) == sent(groove(), ad2));
    CHECK(hits(readMidi(bandMidi(song), {}).notes) == sent(groove(), ad2));

    control<juce::ComboBox>(ed, "MIDI out").setSelectedId(2, juce::sendNotificationSync);
    REQUIRE(s.p.book.get().send == Send::focus);
    Hits out;
    const double step = 256. / 24000.;
    for (int block = 0; block * step < 4.; ++block) {
        const int count = s.p.output.render({true, 120., block * step, 0, 4, 4}, 48000, 256);
        for (int i = 0; i < count; ++i)
            if (auto m = s.p.output.messages[size_t(i)]; m.velocity > 0)
                out.emplace_back(int(std::lround((block * step + m.sample / 24000.) * 960)), m.pitch);
    }
    std::sort(out.begin(), out.end());
    CHECK(out == sent(groove(), ad2));
    CHECK(s.p.book.get().lane().a->notes == groove().notes);

    CHECK(control(ed, "Export").getTooltip().contains("with Addictive Drums 2 keys"));
    CHECK(dynamic_cast<juce::TextButton&>(*test::byId(ed, "Band MIDI"))
              .getTooltip()
              .contains("Drums on Addictive Drums 2 keys"));
}

TEST_CASE("A take written with hits the kit has no key for drags out, saves and plays on MIDI out", "[kit][drag]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto song = drumSong();
    song.mode = Mode::part;
    song.bars = 1;
    song.lane().kit = drums::Map{ad2};
    Session s(song);
    auto& ed = *s.window;
    s.p.account->connect("offline", false).get();
    s.p.services.request = [](auto&, auto&, std::stop_token) -> std::string {
        return R"({"status":"completed","usage":{"input_tokens":20,"output_tokens":44},"output":[{"type":"message","content":[{"type":"output_text","text":"{\"parts\":[{\"track\":1,\"title\":\"Shaken\",\"idea\":\"Carry\",\"bars\":[[0,36,120,110,0,54,60,80,480,70,60,70,960,38,120,105,1440,55,240,90]]}]}"}]}]})";
    };
    control<juce::ComboBox>(ed, "MIDI out").setSelectedId(2, juce::sendNotificationSync);
    control(ed, "Generate").onClick();
    untilUI([&] { return !s.p.book.get().lane().takes.empty(); });
    untilUI([&] { return !s.p.running; });
    const auto made = s.p.book.get();
    const auto& take = *made.lane().takes.front().clip;
    REQUIRE(hits(take.notes) == Hits{{0, 36}, {0, 54}, {480, 70}, {960, 38}, {1440, 55}});
    CHECK(made.send == Send::focus);
    const auto file = hits(readMidi(laneMidi(made.lane(), take), {}).notes);
    CHECK(file == Hits{{0, 36}, {0, 49}, {480, 49}, {960, 38}, {1440, 77}});
    CHECK(dragsOut(ed, "1 Take 1"));
    CHECK(control(ed, "Export").isEnabled());
    CHECK(control(ed, "Check keys").getTooltip().contains("Tambourine plays as Closed hat"));
}

TEST_CASE("Every clip drags out and saves while a request runs, and choosing another waits", "[kit][drag]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto song = exampleSong();
    song.focus = 1;
    Session s(song);
    auto& ed = *s.window;
    s.p.account->connect("offline", false).get();
    s.p.services.request = [](auto&, auto&, std::stop_token stop) -> std::string {
        while (!stop.stop_requested())
            juce::Thread::sleep(2);
        throw std::runtime_error("Stopped");
    };
    std::vector<juce::String> clips;
    for (int i = 0; i < song.count(); ++i)
        for (int slot = 0; slot < std::min(6, 2 + int(song.lanes[size_t(i)].takes.size())); ++slot)
            if (song.lanes[size_t(i)].at(slot))
                clips.push_back(juce::String(i + 1) + (slot == 0   ? " A"
                                                       : slot == 1 ? " B"
                                                                   : " Take " + juce::String(slot - 1)));
    REQUIRE(clips.size() > 6);
    auto allDrag = [&] {
        for (const auto& id : clips) {
            INFO(id);
            CHECK(dragsOut(ed, id));
        }
        for (const auto* id : {"Export", "Band MIDI"}) {
            INFO(id);
            CHECK(dragsOut(ed, id));
        }
    };
    allDrag();
    control(ed, "Generate").onClick();
    untilUI([&] { return bool(s.p.running); });
    untilUI([&] { return !test::byId(ed, "Undo")->isEnabled(); });
    const auto before = s.p.book.get();
    allDrag();
    control(ed, "1 A").onClick();
    CHECK(s.p.book.get() == before);
    CHECK(s.p.running);
    CHECK(ed.getDescription().contains("request"));
    CHECK_FALSE(test::byId(ed, "Clear")->isEnabled());
    REQUIRE(ed.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    untilUI([&] { return !s.p.running; });
    allDrag();
}

TEST_CASE("A selected hit names the key it is sent on", "[kit][roll]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto song = drumSong();
    song.lane().kit = drums::Map{drums::Kit::bfd3};
    Roll roll;
    juce::String said;
    roll.describe = [&](juce::String text) { said = text; };
    roll.display(song, Listen::clip);
    roll.selected = 3;
    roll.inspect();
    CHECK(said.startsWith("Snare, sent on 26    /"));
    song.lane().kit.custom[38] = -1;
    song.lane().kit.kit = drums::Kit::liveRack;
    song.lane().setVoice(Voice::poly);
    roll.display(song, Listen::clip);
    roll.selected = 3;
    roll.inspect();
    CHECK(said.startsWith("D2    /"));
}

TEST_CASE("New drum parts take the kit chosen last and existing parts keep theirs", "[kit][kit-memory]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto example = exampleSong();
    example.focus = 0;
    Session s(example);
    auto& ed = *s.window;
    s.voice().setSelectedId(voiceItem(Voice::drums, ad2), juce::sendNotificationSync);
    REQUIRE(s.p.lastKit.get() == ad2);

    control(ed, "Add part").onClick();
    auto& name = control<juce::TextEditor>(ed, "Part name");
    name.setText("Perc", false);
    name.onReturnKey();
    s.voice().setSelectedId(voiceItem(Voice::drums, drums::Kit::bfd3), juce::sendNotificationSync);
    auto song = s.p.book.get();
    CHECK(song.lane().name == "Perc");
    CHECK(song.lane().voice == Voice::drums);
    CHECK(song.lane().kit == drums::Map{drums::Kit::bfd3});
    CHECK(song.lanes[0].kit == drums::Map{ad2});
    CHECK(s.p.lastKit.get() == drums::Kit::bfd3);

    control(ed, "New").onClick();
    CHECK(s.p.book.get().lanes[0].kit == drums::Map{drums::Kit::bfd3});
    auto& guide = control<juce::Component>(ed, "First phrase");
    dropDrumPhrase(ed);
    auto& voicing = control<juce::ComboBox>(guide, "Voicing");
    CHECK(voicing.getText() == "BFD3");
    CHECK(s.p.book.get().lane().kit == drums::Map{});
    voicing.setSelectedId(voiceItem(Voice::drums, ad2), juce::sendNotificationSync);
    control(guide, "Use phrase").onClick();
    CHECK_FALSE(guide.isVisible());
    CHECK(s.p.book.get().lane().voice == Voice::drums);
    CHECK(s.p.book.get().lane().kit == drums::Map{ad2});
    CHECK(s.p.lastKit.get() == ad2);
}

TEST_CASE("The parts Identify parts proposes take the kit chosen last", "[kit][kit-memory]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s;
    s.p.lastKit.set(drums::Kit::ssd5);
    s.p.account->connect("offline", false).get();
    s.p.services.request = [](auto&, auto&, std::stop_token) -> std::string {
        return R"({"status":"completed","usage":{"input_tokens":10,"input_tokens_details":{"cached_tokens":0,"cache_write_tokens":0},"output_tokens":15},"output":[{"type":"message","content":[{"type":"output_text","text":"{\"parts\":[{\"name\":\"Kit\",\"voice\":\"drums\",\"character\":\"Tight break.\"},{\"name\":\"Bass\",\"voice\":\"mono\",\"character\":\"Round sub.\"}]}"}]}]})";
    };
    s.record();
    control(control<juce::Component>(*s.window, "First phrase"), "Identify parts").onClick();
    control(s.sheet(), "Apply").onClick();
    untilUI([&] { return s.sheet().isVisible(); });
    control(s.sheet(), "Apply").onClick();
    auto song = s.p.book.get();
    REQUIRE(song.count() == 3);
    CHECK(song.lanes[1].voice == Voice::drums);
    CHECK(song.lanes[1].kit == drums::Map{drums::Kit::ssd5});
    CHECK(song.lanes[2].kit == drums::Map{});
}

TEST_CASE("A new project on a remembered kit still opens on the first screen", "[kit][kit-memory][welcome]") {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::TemporaryFile settings(".settings");
    REQUIRE(KitMemory(settings.getFile()).set(ad2));
    Processor p(settings.getFile());
    CHECK(p.book.get() == newSong(ad2));
    CHECK(untouched(p.book.get()));
    CHECK_FALSE(untouched(exampleSong()));
    Window ed(p.createEditor());
    ed->setSize(1192, 820);
    auto& guide = control<juce::Component>(*ed, "First phrase");
    control(guide, "Skip to editor").onClick();
    CHECK_FALSE(guide.isVisible());
    control(*ed, "New").onClick();
    CHECK(guide.isVisible());
    p.setStateInformation(nullptr, 0);
    CHECK(p.book.get().lanes[0].kit.kit == ad2);
    const auto saved = saveSong(p.book.get());
    CHECK(readSong(saved) == p.book.get());
}

TEST_CASE("Custom keys opens the key table, its overrides survive a kit change and Check keys shows a missing key",
          "[kit][kit-ui]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s(drumSong());
    auto& ed = *s.window;
    auto& voice = s.voice();
    voice.setSelectedId(voiceItem(Voice::drums, ad2), juce::sendNotificationSync);
    REQUIRE(voice.customKeys);
    voice.customKeys();
    auto& keys = control<juce::Component>(s.sheet(), "Drum assignments");
    CHECK(control(s.sheet(), "Apply").getButtonText() == "Apply keys");
    auto& kick = control<juce::TextEditor>(keys, "Output 1");
    CHECK(kick.getText() == "36");
    kick.setText("35", true);
    untilUI([&] { return test::byId(s.sheet(), "Apply")->isEnabled(); });
    control(s.sheet(), "Apply").onClick();
    CHECK_FALSE(s.sheet().isVisible());
    CHECK(s.p.book.get().lane().kit.output(36) == 35);
    CHECK(control(ed, "Kit").getButtonText() == "plays Addictive Drums 2, 1 custom");
    voice.setSelectedId(voiceItem(Voice::drums, drums::Kit::bfd3), juce::sendNotificationSync);
    CHECK(s.p.book.get().lane().kit.kit == drums::Kit::bfd3);
    CHECK(s.p.book.get().lane().kit.output(36) == 35);
    CHECK(s.p.book.get().lane().kit.output(38) == drums::destination(drums::Kit::bfd3, 38));
    CHECK_FALSE(test::byId(ed, "Check keys")->isVisible());

    auto unmapped = drumSong();
    unmapped.lane().kit = drums::Map{drums::Kit::chromatic};
    unmapped.lane().add(Clip{{120, 4, 4}, 1, {{0, 81, 110, 92}}}, "Triangle");
    unmapped.lane().pick = 0;
    Session t(unmapped);
    CHECK_FALSE(test::byId(*t.window, "Check keys")->isVisible());
    control(*t.window, "1 Take 1").onClick();
    auto& check = control(*t.window, "Check keys");
    CHECK(check.getX() > control(*t.window, "Kit").getRight());
    check.onClick();
    CHECK(control<juce::Component>(t.sheet(), "Drum assignments").isVisible());
}

TEST_CASE("The kit chosen last is kept in the file its owner names", "[kit][kit-memory]") {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::TemporaryFile settings(".settings");
    const auto file = settings.getFile();
    CHECK(KitMemory(file).get() == drums::Kit::liveRack);
    {
        juce::PropertiesFile::Options o;
        o.millisecondsBeforeSaving = -1;
        juce::PropertiesFile other(file, o);
        other.setValue("editorScale", 1.25);
        REQUIRE(other.saveIfNeeded());
    }
    KitMemory memory(file);
    REQUIRE(memory.set(ad2));
    CHECK(KitMemory(file).get() == ad2);
    juce::PropertiesFile::Options o;
    CHECK(juce::PropertiesFile(file, o).getDoubleValue("editorScale") == 1.25);
    CHECK(KitMemory().get() == drums::Kit::liveRack);
    for (auto damaged : {"not a settings file", "<PROPERTIES><VALUE name=\"drumKit\" val=\"42\"/></PROPERTIES>"}) {
        REQUIRE(file.replaceWithText(damaged));
        CHECK(KitMemory(file).get() == drums::Kit::liveRack);
    }

#if !JUCE_WINDOWS
    // Windows lets a file be made in a folder marked read-only, so only the other systems can refuse the write here.
    const auto folder = juce::File::createTempFile("kit-memory");
    REQUIRE(folder.createDirectory().wasOk());
    KitMemory locked(folder.getChildFile("Afterbar.settings"));
    REQUIRE(locked.set(drums::Kit::bfd3));
    REQUIRE(folder.setReadOnly(true));
    CHECK_FALSE(locked.set(ad2));
    CHECK(locked.get() == ad2);
    folder.setReadOnly(false);
    folder.deleteRecursively();
#endif
}

TEST_CASE("A processor made without a settings file keeps its kit to itself", "[kit][kit-memory]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor first;
    REQUIRE(first.lastKit.set(ad2));
    Processor second;
    CHECK(second.lastKit.get() == drums::Kit::liveRack);
    CHECK(second.book.get() == Song{});
}

TEST_CASE("Screenshots: a drum part's kit", "[.shots]") {
    test::Shots s("kit");
    s.click("Skip to editor", s.find("First phrase"));
    s.click("Load example");
    s.click("1 Take 1");
    s.shot("drums on live rack");
    s.click("1 lane");
    auto& voice = dynamic_cast<VoiceMenu&>(*s.find("Voice"));
    voice.setSelectedId(voiceItem(Voice::drums, ad2), juce::sendNotificationSync);
    s.shot("drums on addictive drums 2");
    voice.customKeys();
    s.shot("custom keys");
    s.click("Cancel", s.find("Panel"));
    s.click("1 lane");
    s.shot("part panel");
    s.click("New");
    dropDrumPhrase(*s.editor);
    s.shot("first screen drum phrase");
}
