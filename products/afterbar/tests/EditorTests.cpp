// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The editor as a whole: the first screen, the arrangement and the controls at every size.

#include "Helpers.h"
#include "Shots.h"
#include <functional>
#include <iostream>
#include <map>
#include "Roll.h"

using namespace afterbar;
using namespace afterbar::test;

namespace {
auto shown(juce::Component& root) {
    return std::count_if(root.getChildren().begin(), root.getChildren().end(),
                         [](auto* c) { return c->isVisible() && c->getComponentID().isNotEmpty(); });
}
} // namespace

TEST_CASE("Editor presents source, landing and result, and exposes the active MIDI take") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor processor;
    processor.prepareToPlay(48000, 256);
    processor.book.push(exampleSong());
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
    REQUIRE(editor);
    auto snapshot = editor->createComponentSnapshot(editor->getLocalBounds());
    juce::MemoryOutputStream png;
    REQUIRE(juce::PNGImageFormat().writeImageToStream(snapshot, png));
    REQUIRE(juce::File::getCurrentWorkingDirectory()
                .getChildFile("afterbar-snapshot.png")
                .replaceWithData(png.getData(), png.getDataSize()));
    for (const auto* id : {"1 A", "4 B", "2 Take 1", "Export", "Band MIDI", "OpenAI", "Generate", "Piano roll", "Save",
                           "Redo", "Review"})
        CHECK(test::byId(*editor, id) != nullptr);
}

TEST_CASE("At laptop scale all editor controls fit and file drops follow the scaled source cell") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* first = test::byId(*editor, "First phrase");
    REQUIRE(first);
    dynamic_cast<juce::Button*>(test::byId(*first, "Skip to editor"))->onClick();
    editor->setSize(954, 656);
    auto* cell = test::byId(*editor, "4 B");
    REQUIRE(cell);
    for (auto* c : test::controls(*editor))
        CHECK(editor->getLocalBounds().expanded(1).contains(test::drawn(*editor, *c)));
    auto point = cell->getBoundsInParent().getCentre();
    juce::TemporaryFile file(".mid");
    auto bytes = midiFile(*exampleSong().lane().a);
    REQUIRE(file.getFile().replaceWithData(bytes.data(), bytes.size()));
    dynamic_cast<juce::FileDragAndDropTarget*>(editor.get())
        ->filesDropped({file.getFile().getFullPathName()}, point.x, point.y);
    CHECK(p.book.get().lanes[3].b != nullptr);
    juce::MemoryOutputStream png;
    REQUIRE(juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), png));
    REQUIRE(juce::File::getCurrentWorkingDirectory()
                .getChildFile("small.png")
                .replaceWithData(png.getData(), png.getDataSize()));
}

TEST_CASE("Editor guides an empty bass, rejects MIDI transcription locally and tracks the playing section") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.prepareToPlay(48000, 256);
    auto s = exampleSong();
    s.lanes[1] = Song{}.lanes[1];
    p.book.restore(s);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto button = [&](const char* id) {
        auto* b = dynamic_cast<juce::TextButton*>(test::byId(*editor, id));
        REQUIRE(b);
        return b;
    };
    auto click = [&](const char* id) {
        auto* b = button(id);
        REQUIRE(b->isEnabled());
        b->onClick();
    };
    click("2 Take 1");
    CHECK(p.book.get().mode == Mode::part);
    CHECK(button("Generate")->isEnabled());
    click("Load example");
    click("2 Take 1");
    click("Transcribe");
    CHECK_FALSE(button("Generate")->isEnabled());
    click("Continue");
    CHECK(button("Generate")->isEnabled());
    click("Bridge");
    click("Song");
    click("Play");
    auto* roll = dynamic_cast<Roll*>(test::byId(*editor, "Piano roll"));
    REQUIRE(roll);
    std::vector<float> pcm(160000);
    p.preview.mix(pcm.data(), nullptr, int(pcm.size()), 48000);
    auto until = juce::Time::getMillisecondCounterHiRes() / 1000. + 1.;
    while (roll->playhead < 0 && juce::Time::getMillisecondCounterHiRes() / 1000. < until)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    REQUIRE(roll->playhead == p.preview.position);
    CHECK(button("Play")->getButtonText() == "Stop");
    auto snap = [&](const char* file) {
        auto img = editor->createComponentSnapshot(editor->getLocalBounds());
        juce::MemoryOutputStream png;
        REQUIRE(juce::PNGImageFormat().writeImageToStream(img, png));
        REQUIRE(juce::File::getCurrentWorkingDirectory().getChildFile(file).replaceWithData(png.getData(),
                                                                                            png.getDataSize()));
    };
    snap("playing.png");
    editor->setSize(954, 656);
    snap("laptop.png");
    click("Rewind");
    p.preview.mix(pcm.data(), nullptr, 1, 48000);
    CHECK(p.preview.position == 0);
}

TEST_CASE("Write all visible and offscreen parts together and offer one multitrack drag", "[arrange]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.prepareToPlay(48000, 256);
    auto song = exampleSong();
    for (int n = 5; n <= 10; ++n)
        song.addPart("Player " + std::to_string(n), Voice::mono);
    song.focus = 0;
    p.book.restore(song);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto button = [&](const char* id) {
        INFO(id);
        auto* b = dynamic_cast<juce::Button*>(test::byId(*editor, id));
        REQUIRE(b);
        REQUIRE(b->isEnabled());
        REQUIRE(b->isVisible());
        return b;
    };
    const auto dot = juce::String::fromUTF8(" \xc2\xb7 ");
    auto& part = dynamic_cast<juce::ComboBox&>(*test::byId(*editor, "Request part"));
    button("New part")->onClick();
    part.setSelectedId(2, juce::sendNotificationSync);
    CHECK(part.getText() == "all 10 parts");
    CHECK(button("Generate")->getButtonText().startsWith("Write 10 parts" + dot));
    button("Next parts")->onClick();
    CHECK(p.book.get().focus == 5);
    CHECK(button("Generate")->getButtonText().startsWith("Write 10 parts" + dot));
    CHECK(button("Band MIDI")->getButtonText() == "Drag all MIDI");
    part.setSelectedId(1, juce::sendNotificationSync);
    CHECK(button("Generate")->getButtonText().startsWith("Write Player 6" + dot));
}

TEST_CASE("An empty instance opens at the source chooser and the musician can skip straight to a new score",
          "[welcome]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.prepareToPlay(48000, 256);
    Window ed(p.createEditor());
    ed->setVisible(true);
    ed->setSize(1192, 820);
    std::cout << "Visible controls on open " << shown(*ed) << ", arm "
              << test::byId(*ed, "First phrase")->getChildren().size() << " first-screen parts" << std::endl;
    auto& guide = control<juce::Component>(*ed, "First phrase");
    CHECK_FALSE(test::byId(*ed, "Generate")->isVisible());
    for (auto size : {juce::Point<int>{1192, 820}, juce::Point<int>{834, 574}}) {
        ed->setSize(size.x, size.y);
        picture(*ed, size.x == 834 ? "welcome-small" : "welcome");
        auto& audio = control(guide, "Record audio");
        auto& midi = control(guide, "Record MIDI");
        auto& file = control(guide, "Import file");
        auto rect = [&](juce::Component& c) { return ed->getLocalArea(&c, c.getLocalBounds()); };
        std::cout << size.x << " chooser controls " << shown(guide) << ", options " << rect(audio).toString() << " / "
                  << rect(midi).toString() << " / " << rect(file).toString() << " primary "
                  << rect(control(guide, "Arm phrase")).toString() << std::endl;
        CHECK(audio.getToggleState());
        CHECK(rect(audio).getHeight() >= 40);
        CHECK(std::abs(rect(audio).getWidth() - rect(file).getWidth()) <= 1);
        CHECK(rect(midi).getY() == rect(file).getY());
        CHECK_FALSE(rect(audio).intersects(rect(midi)));
        CHECK(ed->getComponentAt(rect(audio).getCentre()) == &audio);
        for (auto* c : guide.getChildren())
            if (c->isVisible())
                CHECK(ed->getLocalBounds().expanded(1).contains(rect(*c)));
    }
    control(guide, "Skip to editor").onClick();
    CHECK_FALSE(guide.isVisible());
    CHECK(control(*ed, "New").isVisible());
    CHECK(p.book.get() == Song{});
    CHECK_FALSE(p.book.canUndo());
    ed.reset();
    ed.reset(p.createEditor());
    CHECK_FALSE(test::byId(*ed, "First phrase")->isVisible());
    control(*ed, "New").onClick();
    auto& start = control<juce::Component>(*ed, "First phrase");
    control(start, "Try example").onClick();
    REQUIRE(p.book.get().lane().selected());
    CHECK_FALSE(start.isVisible());
    ed.reset();
    ed.reset(p.createEditor());
    CHECK_FALSE(test::byId(*ed, "First phrase")->isVisible());
}

// A test finds a control by its ID, so two controls with one ID leave the second out of reach.
TEST_CASE("Every control in the editor has an ID no other control has", "[editor]") {
    Session s(exampleSong());
    std::map<juce::String, int> count;
    std::function<void(juce::Component&)> walk = [&](juce::Component& root) {
        for (auto* child : root.getChildren())
            if (child->getComponentID().isEmpty())
                walk(*child);
            else
                ++count[child->getComponentID()];
    };
    walk(*s.window);
    CHECK(count.size() > 60);
    for (const auto& [id, n] : count) {
        INFO(id);
        CHECK(n == 1);
    }
}

TEST_CASE("The top bar's tempo and meter are the song's, each typed edit one undo step", "[song-parts]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto song = exampleSong();
    Session s(song);
    auto& ed = *s.window;
    auto& tempo = control<juce::TextEditor>(ed, "Tempo");
    auto& meter = control<juce::TextEditor>(ed, "Meter");
    for (auto* field : {&tempo, &meter})
        CHECK(drawn(ed, *field).getBottom() < drawn(ed, control(ed, "1 lane")).getY());
    tempo.setText("95");
    untilUI([&] { return s.p.book.get().grid.bpm == 95; });
    tempo.setText("95.5");
    untilUI([&] { return s.p.book.get().grid.bpm == 95.5; });
    meter.setText("7/8");
    untilUI([&] { return s.p.book.get().grid.numerator == 7; });
    auto& undo = control(ed, "Undo");
    undo.onClick();
    CHECK(s.p.book.get().grid == Grid{95.5, 4, 4});
    CHECK(meter.getText() == "4/4");
    undo.onClick();
    CHECK(s.p.book.get() == song);
    CHECK(tempo.getText() == "174");
    CHECK_FALSE(s.p.book.canUndo());
}

TEST_CASE("+ Part adds a named part under the last one and opens its settings", "[song-parts]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto song = exampleSong();
    Session s(song);
    auto& ed = *s.window;
    auto& add = control(ed, "Add part");
    CHECK(drawn(ed, add).getY() >= drawn(ed, control(ed, "4 lane")).getBottom());
    CHECK(drawn(ed, add).getX() == drawn(ed, control(ed, "4 lane")).getX());
    add.onClick();
    auto added = s.p.book.get();
    REQUIRE(added.count() == 5);
    CHECK(added.focus == 4);
    CHECK(added.lane().name == "Part 5");
    auto& name = control<juce::TextEditor>(ed, "Part name");
    CHECK(name.getText() == "Part 5");
    CHECK(drawn(ed, name).getX() > drawn(ed, control(ed, "5 lane")).getRight() - 12);
    name.setText("Perc", false);
    name.onReturnKey();
    CHECK(s.p.book.get().lane().name == "Perc");
    CHECK_FALSE(test::byId(ed, "Part name"));
    CHECK(drawn(ed, control(ed, "Add part")).getY() >= drawn(ed, control(ed, "5 lane")).getBottom());
    s.p.book.undo();
    CHECK(s.p.book.get() == added);
    s.p.book.undo();
    CHECK(s.p.book.get() == song);
}

TEST_CASE("Try example is offered on an empty project and in Help, and Undo returns to the empty one", "[song-parts]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s;
    auto& ed = *s.window;
    control(control<juce::Component>(ed, "First phrase"), "Skip to editor").onClick();
    const auto empty = s.p.book.get();
    control(ed, "Load example").onClick();
    CHECK(s.p.book.get().count() == 4);
    CHECK_FALSE(test::byId(ed, "Load example")->isVisible());
    control(ed, "Undo").onClick();
    CHECK(s.p.book.get() == empty);
    control(ed, "Routing").onClick();
    auto& help = control<juce::Component>(ed, "Panel");
    control(help, "Try example").onClick();
    CHECK_FALSE(help.isVisible());
    CHECK(s.p.book.get().count() == 4);
    control(ed, "Undo").onClick();
    CHECK(s.p.book.get() == empty);
}

TEST_CASE("Screenshots: the song in the top bar, a part's panel and an empty cell's ways in", "[.shots]") {
    test::Shots s("song-parts");
    for (auto size : {juce::Point<int>{}, juce::Point<int>{834, 574}}) {
        if (size.x)
            s.editor->setSize(size.x, size.y);
        const juce::String at = size.x ? " small" : "";
        s.click("Skip to editor", s.find("First phrase"));
        s.shot("empty project" + at);
        s.click("2 lane");
        s.shot("part panel" + at);
        s.click("3 A");
        s.shot("ways in" + at);
        s.click("Record MIDI");
        s.shot("ways in midi" + at);
        s.click("Load example");
        s.click("4 lane");
        s.shot("example part panel" + at);
        s.click("Routing");
        s.shot("help" + at);
        s.click("Apply", s.find("Panel"));
        s.click("New");
    }
}
