// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Processor.h"
#include <catch2/catch_test_macros.hpp>
#include <memory>

TEST_CASE("PROCESSOR_STATE and PIN_RECALL survive host storage without embedding local audio") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor source;
    kd::Session saved;
    saved.location = "/Music/user/Library";
    saved.pin = "Drums/One shot.wav";
    saved.nearby = true;
    SECTION("Original mode") { saved.match = kd::Match::attack; }
    SECTION("Variety") { saved.match = kd::Match::variety; }
    SECTION("Instrument") { saved.match = kd::Match::instrument; }
    saved.zoom = 3.25f;
    saved.x = .37f;
    saved.y = -.22f;
    saved.query = "snare";
    source.setSession(saved);
    juce::MemoryBlock block;
    source.getStateInformation(block);
    REQUIRE(block.getSize() < 4096);
    kd::Processor recalled;
    recalled.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    CHECK(recalled.session() == saved);
    const char bad[] = "other format";
    recalled.setStateInformation(bad, sizeof(bad));
    CHECK(recalled.session() == saved);
    CHECK_FALSE(recalled.error().isEmpty());
}

#include "Browser.h"
#include "Editor.h"
#include <hba/host/message_thread.h>
#include <hba/core/wav.h>

namespace {
struct Folder {
    juce::File root = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(juce::Uuid().toString());
    juce::File dir = root.getChildFile("library");
    Folder() {
        REQUIRE(dir.createDirectory().wasOk());
        for (int i = 0; i < 12; ++i) {
            std::vector<float> audio(7200);
            for (std::size_t j = 0; j < audio.size(); ++j)
                audio[j] = .35f * static_cast<float>(std::sin(static_cast<double>(j) * .02 * (1 + i)));
            auto f = dir.getChildFile("Clip " + juce::String(i) + ".wav");
            REQUIRE(hba::core::writeWavFloat(f.getFullPathName().toStdString(), audio, 1, 48000));
        }
    }
    ~Folder() { root.deleteRecursively(); }
};
juce::Component* named(juce::Component& c, const juce::String& id) {
    if (c.getComponentID() == id)
        return &c;
    for (auto* child : c.getChildren())
        if (auto* hit = named(*child, id))
            return hit;
    return nullptr;
}
} // namespace
TEST_CASE("Kindred editor can pin and compare by keyboard while a new library is pending") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    kd::Processor player(fixture.root.getChildFile("cache"));
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    player.prepareToPlay(48000, 256);
    auto& browser = player.browser();
    browser.open(fixture.dir);
    std::unique_ptr<juce::AudioProcessorEditor> editor(player.createEditorAndMakeActive());
    REQUIRE(
        hba::host::runMessageThreadUntil([&] { return !browser.scanning() && player.engine.bankGeneration() != 0; }));
    REQUIRE(browser.count() == 12);
    REQUIRE(named(*editor, "zoomOut") != nullptr);
    REQUIRE_FALSE(named(*editor, "zoomOut")->isEnabled());
    REQUIRE(editor->keyPressed(juce::KeyPress('=')));
    REQUIRE(hba::host::runMessageThreadUntil([&] { return named(*editor, "zoomOut")->isEnabled(); }));
    for (auto id : {"folder", "search", "volume", "help", "map", "nearby", "reference", "overall", "attack", "body",
                    "tail", "listen1", "pin1", "listen8", "pin8", "fit", "zoomIn", "zoomOut"}) {
        CAPTURE(id);
        const auto* c = named(*editor, id);
        REQUIRE(c != nullptr);
        CHECK(c->getTitle().isNotEmpty());
        CHECK(c->getWantsKeyboardFocus());
    }
    const auto pin = browser.selected(), first = browser.group()[1];
    REQUIRE(editor->keyPressed(juce::KeyPress('1')));
    juce::AudioBuffer<float> out(2, 256);
    juce::MidiBuffer midi;
    player.processBlock(out, midi);
    CHECK(out.getMagnitude(0, 256) > 0.f);
    CHECK(browser.playing() == first);
    CHECK(browser.selected() == pin);
    REQUIRE(editor->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    player.processBlock(out, midi);
    CHECK(browser.playing() == pin);
    browser.open(fixture.dir);
    browser.cancel();
    browser.pin(first);
    browser.focus(kd::Match::tail);
    browser.filter("Clip 11");
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !browser.ranking(); }));
    CHECK(browser.selected() == first);
    CHECK(browser.count() == 1);
    browser.history(-1);
    CHECK(browser.selected() == pin);
    CHECK(browser.session().match == kd::Match::tail);
}

TEST_CASE("A MIDI audition starts at the event's frame and clears the incoming notes") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor p;
    p.prepareToPlay(48000, 256);
    std::array<float, 256> signal;
    signal.fill(.5f);
    std::array<kd::Audition, 2> sounds;
    sounds[1] = {signal, {}, 48000, 1};
    auto token = p.engine.requestBank();
    REQUIRE(p.engine.publishBank(token, sounds));
    juce::AudioBuffer<float> out(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 37, 1.f), 73);
    p.processBlock(out, midi);
    CHECK(midi.isEmpty());
    CHECK(out.getMagnitude(0, 73) == 0.f);
    CHECK(out.getMagnitude(73, 160) > .1f);
    CHECK(p.engine.playback().slot == 1);
}

TEST_CASE("Every host audition value including Mute survives text round trips") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor player;
    const juce::RangedAudioParameter& level = player.level;
    for (int tenth = -600; tenth <= 0; ++tenth) {
        const float db = static_cast<float>(tenth) * .1f;
        const auto text = level.getText(level.convertTo0to1(db), 100);
        CAPTURE(text);
        CHECK(std::abs(level.convertFrom0to1(level.getValueForText(text)) - db) < .001f);
    }
}

TEST_CASE("A session from another machine waits for the musician to choose the sample folder") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    const auto cache = fixture.root.getChildFile("cache");
    kd::Session session;
    session.location = fixture.dir.getFullPathName();
    session.pin = "Clip 8.wav";
    session.match = kd::Match::body;
    {
        kd::Processor player(cache);
        player.setSession(session);
        auto& browser = player.browser();
        REQUIRE(hba::host::runMessageThreadUntil([&] { return !browser.scanning(); }));
        CHECK_FALSE(browser.library());
        CHECK_FALSE(cache.exists());
        CHECK(browser.notice().containsIgnoreCase("choose"));
        browser.open(fixture.dir);
        REQUIRE(hba::host::runMessageThreadUntil([&] { return browser.library() && !browser.ranking(); }));
        CHECK(browser.session().pin == session.pin);
        CHECK(browser.session().match == session.match);
    }
    kd::Processor recalled(cache);
    recalled.setSession(session);
    auto& browser = recalled.browser();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !browser.scanning(); }));
    REQUIRE(browser.library());
    CHECK(browser.library()->hits == 12);
    CHECK(browser.session().pin == session.pin);
}

TEST_CASE("Fast search commits the current result once and keeps the pin for no matches", "[browser-ui]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor player(fixture.root.getChildFile("cache"));
    player.prepareToPlay(48000, 128);
    auto& browser = player.browser();
    browser.open(fixture.dir);
    std::unique_ptr<juce::AudioProcessorEditor> editor(player.createEditorAndMakeActive());
    REQUIRE(hba::host::runMessageThreadUntil([&] { return browser.library() && !browser.ranking(); }));
    auto* field = dynamic_cast<juce::TextEditor*>(named(*editor, "search"));
    REQUIRE(field);
    for (const auto& input : {"Clip 11", "Clip 6", "Impossible"}) {
        field->setText(input, false);
        field->onTextChange();
        REQUIRE(browser.ranking());
        field->onReturnKey();
        REQUIRE(hba::host::runMessageThreadUntil([&] { return !browser.ranking(); }));
        if (browser.count() == 0)
            CHECK(browser.session().pin == "Clip 6.wav");
        else
            CHECK(browser.session().pin == juce::String(input) + ".wav");
    }
    browser.history(-1);
    CHECK(browser.session().pin == "Clip 11.wav");
}

TEST_CASE("Dismissing an invalid recall warning leaves the actual session alone") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return b.library() && !b.ranking(); }));
    const auto previous = b.session();
    p.setStateInformation(nullptr, 0);
    REQUIRE(b.notice().isNotEmpty());
    b.clearNotice();
    CHECK(b.notice().isEmpty());
    CHECK(b.session() == previous);
}

TEST_CASE("A corrupted index stays intact until the player requests a rebuild") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    const auto cache = fixture.root.getChildFile("cache");
    kd::Processor p(cache);
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return b.library() && !b.ranking(); }));
    auto files = cache.findChildFiles(juce::File::findFiles, false, "*.index");
    REQUIRE(files.size() == 1);
    juce::MemoryBlock bytes;
    REQUIRE(files[0].loadFileAsData(bytes));
    REQUIRE(bytes.getSize() > 500);
    bytes[480] ^= 1;
    REQUIRE(files[0].replaceWithData(bytes.getData(), bytes.getSize()));
    auto old = b.snapshot();
    b.rescan();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning(); }));
    CHECK(b.library() == old.get());
    REQUIRE(b.canRebuild());
    juce::MemoryBlock again;
    REQUIRE(files[0].loadFileAsData(again));
    CHECK(bytes == again);
    b.rebuild();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning(); }));
    REQUIRE(b.library() != old.get());
    CHECK_FALSE(b.canRebuild());
    CHECK(b.library()->sounds.size() == 12);
    CHECK(b.library()->hits == 0);
    b.rescan();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning(); }));
    CHECK(b.library()->hits == 12);
}

#include "Stage.h"
#include "PadEdit.h"
TEST_CASE("A new pin reveals itself at the current zoom and dragging never changes the reference", "[browser-ui]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor player(fixture.root.getChildFile("cache"));
    auto& b = player.browser();
    b.open(fixture.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning() && !b.ranking(); }));
    kd::ui::Highlight hi;
    kd::ui::Stage map(b, hi);
    map.setSize(1110, 954);
    map.refresh();
    const auto next = b.group()[1];
    b.position(22, -.95f, .91f);
    map.refresh();
    CHECK_FALSE(map.getLocalBounds().toFloat().contains(map.project(next)));
    b.pin(next, false);
    map.refresh();
    CHECK(map.getLocalBounds().toFloat().contains(map.project(next)));
    CHECK(b.session().zoom == 22.f);
    b.view(true);
    map.refresh();
    CHECK(map.hit({560, 270}) == b.selected()); // radial waveform near its outer edge
    CHECK(map.hit({560, 135}) == b.group()[1]);
    b.history(-1);
    map.refresh();
    b.view(false);
    map.refresh();
    CHECK(map.getLocalBounds().toFloat().contains(map.project(b.selected())));
    map.fit();
    map.refresh();
    const auto pin = b.selected();
    auto point = [&](auto i) { return map.project(i); };
    const auto down = point(next);
    const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
    auto event = [&](juce::Point<float> pos) {
        return juce::MouseEvent(mouse, pos, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &map, &map, {}, down,
                                {}, 1, false);
    };
    map.mouseDown(event(down));
    map.mouseDrag(event(point(pin)));
    map.mouseUp(event(down));
    CHECK(b.selected() == pin);
    map.mouseDown(event(down));
    map.mouseUp(event(down));
    CHECK(b.selected() == next);
}

TEST_CASE("Zoom buttons track the selection and pointer zoom preserves its own anchor", "[browser-ui]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor player(fixture.root.getChildFile("cache"));
    auto& b = player.browser();
    b.open(fixture.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning() && !b.ranking(); }));
    kd::ui::Highlight hi;
    kd::ui::Stage map(b, hi);
    map.setSize(1110, 954);
    map.refresh();
    auto far = b.selected();
    auto centre = juce::Point<float>(kd::ui::centerX, kd::ui::centerY);
    for (kd::Id i = 0; i < b.count(); ++i)
        if (map.project(i).getDistanceFrom(centre) > map.project(far).getDistanceFrom(centre))
            far = i;
    b.pin(far, false);
    map.refresh();
    const auto start = map.project(far);
    REQUIRE(start.getDistanceFrom(centre) > 100.f);
    for (int i = 0; i < 10; ++i)
        map.zoom(1.4f);
    CHECK(map.project(far).getDistanceFrom(start) < .01f);
    map.fit();
    const auto other = (far + 1) % b.count();
    const auto target = map.project(other);
    map.zoom(3.2f, target);
    CHECK(map.project(other).getDistanceFrom(target) < .01f);
    map.zoom(.1f, target);
    CHECK(map.project(far).getDistanceFrom(start) < .01f);
}

TEST_CASE("Listening modes explain the sound they match and can change without moving the pin", "[browser-ui][lens]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    kd::Processor player(fixture.root.getChildFile("cache"));
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    player.prepareToPlay(48000, 256);
    auto& browser = player.browser();
    browser.open(fixture.dir);
    std::unique_ptr<juce::AudioProcessorEditor> editor(player.createEditorAndMakeActive());
    REQUIRE(hba::host::runMessageThreadUntil([&] { return browser.library() && !browser.ranking(); }));
    const auto pinned = browser.selected();
    for (auto id : {"map", "nearby", "overall", "attack", "body", "tail", "variety", "instrument"}) {
        CAPTURE(id);
        auto* button = dynamic_cast<juce::Button*>(named(*editor, id));
        REQUIRE(button != nullptr);
        CHECK(button->getWantsKeyboardFocus());
        CHECK(button->getDescription().isNotEmpty());
        CHECK(button->getDescription() != button->getTitle());
        CHECK(button->getTooltip() == button->getDescription());
    }
    for (auto match : {kd::Match::instrument, kd::Match::variety, kd::Match::attack, kd::Match::body, kd::Match::tail,
                       kd::Match::overall}) {
        REQUIRE(editor->keyPressed(juce::KeyPress('L')));
        CHECK(browser.session().match == match);
    }
    REQUIRE(editor->keyPressed(juce::KeyPress('L', juce::ModifierKeys::shiftModifier, 0)));
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !browser.ranking(); }));
    CHECK(browser.session().match == kd::Match::tail);
    CHECK(browser.selected() == pinned);
    CHECK(browser.group()[0] == pinned);
    REQUIRE_FALSE(editor->keyPressed(juce::KeyPress('L', juce::ModifierKeys::commandModifier, 0)));
    CHECK(browser.session().match == kd::Match::tail);
}

TEST_CASE("The host tail covers the last audible frame of a maximum-length audition", "[tail]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    constexpr int rate = 48000;
    constexpr int frames = static_cast<int>(kd::kPreviewSeconds * rate);
    constexpr int block = 333, offset = 127;
    constexpr float floor = 0.00003162278f; // -90 dBFS
    std::vector<float> clip(static_cast<std::size_t>(frames), .4f);
    const std::array<kd::Audition, 1> items{{{clip, {}, rate, 1.f}}};
    kd::Processor p;
    p.prepareToPlay(rate, block);
    REQUIRE(p.engine.publishBank(p.engine.requestBank(), items));
    juce::AudioBuffer<float> audio(2, block);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, 1.f), offset);
    int last = -1;
    for (int base = 0; base < frames + offset + rate; base += block) {
        p.processBlock(audio, midi);
        for (int i = 0; i < block; ++i)
            if (std::max(std::abs(audio.getSample(0, i)), std::abs(audio.getSample(1, i))) > floor)
                last = base + i;
    }
    CHECK(last >= offset + frames - rate / 100);
    CHECK(last + 1 - offset <= p.getTailLengthSeconds() * rate);
    CHECK_FALSE(p.engine.playback().playing);
}

TEST_CASE("Opening the editor during host recall keeps the incoming library, pin and query") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor source, player(fixture.root.getChildFile("cache"));
    kd::Session next;
    next.location = fixture.dir.getFullPathName();
    next.pin = "Clip 4.wav";
    next.query = "Clip 4";
    source.setSession(next);
    juce::MemoryBlock encoded;
    source.getStateInformation(encoded);
    auto& browser = player.browser();
    player.setStateInformation(encoded.getData(), static_cast<int>(encoded.getSize()));
    std::unique_ptr<juce::AudioProcessorEditor> editor(player.createEditorAndMakeActive());
    CHECK(player.session().location == next.location);
    CHECK(player.session().pin == next.pin);
    CHECK(player.session().query == next.query);
    REQUIRE(browser.scanning());
    browser.options(true, true);
    browser.resize(1200, 800);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !browser.scanning(); }));
    CHECK(browser.session().highContrast);
    CHECK(browser.session().reduceMotion);
    CHECK(browser.session().width == 1200);
    CHECK(browser.session().height == 800);
    CHECK(browser.session().pin == next.pin);
}

TEST_CASE("Help permits keyboard traversal and hosted maps leave transport and notes to the DAW") {
    const juce::ScopedJuceInitialiser_GUI gui;
    using AP = juce::AudioProcessor;
    AP::setTypeOfNextNewPlugin(AP::wrapperType_VST3);
    kd::Processor player;
    AP::setTypeOfNextNewPlugin(AP::wrapperType_Undefined);
    std::unique_ptr<juce::AudioProcessorEditor> editor(player.createEditorAndMakeActive());
    for (int key : {int('M'), int('L'), int('0'), int('1'), int('8'), juce::KeyPress::spaceKey})
        CHECK_FALSE(editor->keyPressed(juce::KeyPress(key)));
    REQUIRE(editor->keyPressed(juce::KeyPress('/', juce::ModifierKeys::shiftModifier, '?')));
    REQUIRE(named(*editor, "guide")->isVisible());
    CHECK_FALSE(editor->keyPressed(juce::KeyPress(juce::KeyPress::tabKey)));
    CHECK_FALSE(editor->keyPressed(juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0)));
    CHECK(editor->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK_FALSE(named(*editor, "guide")->isVisible());
}

TEST_CASE("Volume automation frames nudges and closes an interrupted drag") {
    const juce::ScopedJuceInitialiser_GUI gui;
    struct Changes : juce::AudioProcessorParameter::Listener {
        juce::String events;
        void parameterValueChanged(int, float) override { events += "value"; }
        void parameterGestureChanged(int, bool start) override { events += start ? "[" : "]"; }
    } changes;
    kd::Processor player;
    std::unique_ptr<juce::AudioProcessorEditor> editor(player.createEditorAndMakeActive());
    auto* volume = dynamic_cast<juce::Slider*>(named(*editor, "volume"));
    REQUIRE(volume);
    player.level.addListener(&changes);
    CHECK(volume->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    CHECK(changes.events == "[value]");
    changes.events.clear();
    auto& desktop = juce::Desktop::getInstance();
    const auto now = juce::Time::getCurrentTime();
    const juce::Point<float> point(30, 12);
    volume->mouseDown({desktop.getMainMouseSource(), point, juce::ModifierKeys::leftButtonModifier, 1, 0, 0, 0, 0,
                       volume, volume, now, point, now, 1, false});
    CHECK(changes.events.startsWithChar('['));
    editor.reset();
    player.level.removeListener(&changes);
    CHECK(changes.events.endsWithChar(']'));
}

TEST_CASE("A pinned sound plays on its GM pad at the exact MIDI offset and returns with the saved kit") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    const auto cache = fixture.root.getChildFile("cache");
    kd::Processor p(cache);
    p.prepareToPlay(48000, 256);
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning() && !b.ranking(); }));
    b.showKit();
    b.assignPin(0);
    b.lockPad(0);
    const auto initial = b.padSound(0);
    b.roll();
    CHECK(b.padSound(0) == initial);
    auto mix = b.session().kit.mix;
    mix.pads[0].hold = 81;
    mix.pads[0].mode = kd::Mode::loop;
    mix.pads[0].release = 2;
    mix.pads[0].pan = -1;
    mix.pads[0].tune = -7;
    b.mix(mix);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.kitBusy(); }));
    const auto check = [](kd::Processor& host) {
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> block(2, 256);
        midi.addEvent(juce::MidiMessage::noteOn(1, 36, .75f), 100);
        host.processBlock(block, midi);
        CHECK(block.getMagnitude(0, 0, 100) == 0);
        CHECK(block.getMagnitude(0, 100, 156) > .01f);
        CHECK(block.getMagnitude(1, 0, 256) == 0);
        midi.addEvent(juce::MidiMessage::noteOff(1, 36), 64);
        host.processBlock(block, midi);
        CHECK(block.getMagnitude(0, 0, 64) > .01f);
        CHECK(block.getMagnitude(0, 161, 95) == 0);
    };
    check(p);
    juce::MemoryBlock raw;
    p.getStateInformation(raw);
    kd::Processor clone(cache);
    clone.prepareToPlay(48000, 256);
    clone.setStateInformation(raw.getData(), static_cast<int>(raw.getSize()));
    auto& copy = clone.browser();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !copy.scanning() && !copy.kitBusy(); }));
    CHECK(copy.session().kit == b.session().kit);
    check(clone);
    copy.view(false);
    CHECK_FALSE(copy.session().kit.open);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !copy.ranking() && clone.engine.bankGeneration() != 0; }));
    check(clone);
    copy.showKit();
    std::unique_ptr<juce::AudioProcessorEditor> editor(clone.createEditorAndMakeActive());
    auto* pad = dynamic_cast<juce::Button*>(named(*editor, "pad1"));
    REQUIRE(pad);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> audio(2, 256);
    pad->setState(juce::Button::buttonDown);
    clone.processBlock(audio, midi);
    CHECK(audio.getMagnitude(0, 0, 256) > .01f);
    pad->setState(juce::Button::buttonNormal);
    clone.processBlock(audio, midi);
    CHECK(audio.getMagnitude(0, 161, 95) == 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, .9f), 0);
    clone.processBlock(audio, midi);
    editor.reset();
    clone.processBlock(audio, midi);
    CHECK(audio.getMagnitude(0, 161, 95) > .01f);
}

TEST_CASE("Standalone Kit history goes both ways, groups a drag, branches and survives reopening the editor") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    using AP = juce::AudioProcessor;
    AP::setTypeOfNextNewPlugin(AP::wrapperType_Standalone);
    kd::Processor p(fixture.root.getChildFile("cache"));
    AP::setTypeOfNextNewPlugin(AP::wrapperType_Undefined);
    p.prepareToPlay(48000, 128);
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning() && !b.ranking(); }));
    b.showKit();
    b.assignPin(0);
    const auto base = b.session().kit;
    b.lockPad(0);
    const auto locked = b.session().kit;
    CHECK_FALSE(b.canAssignPin(2));
    b.assignPin(2);
    CHECK(b.session().kit == locked);
    b.undoKit();
    REQUIRE(b.canAssignPin(2));
    b.assignPin(2);
    CHECK(b.padSound(2) == b.selected());
    CHECK(b.padSound(0) != b.selected());
    b.undoKit();
    CHECK(b.session().kit == base);
    b.lockPad(0);
    auto m = locked.mix;
    m.pads[0].region.loopIn = .25;
    b.mix(m);
    m.pads[0].region.loopOut = .75;
    b.mix(m, true);
    const auto trimmed = b.session().kit;
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditorAndMakeActive());
    auto key = [&](bool redo) {
        const juce::ModifierKeys mods(juce::ModifierKeys::commandModifier |
                                      (redo ? juce::ModifierKeys::shiftModifier : 0));
        return editor->keyPressed(juce::KeyPress('Z', mods, 0));
    };
    REQUIRE(key(false));
    CHECK(b.session().kit == locked);
    REQUIRE(key(false));
    CHECK(b.session().kit == base);
    p.editorBeingDeleted(editor.get());
    editor.reset();
    editor.reset(p.createEditorAndMakeActive());
    REQUIRE(editor);
    REQUIRE(key(true));
    CHECK(b.session().kit == locked);
    auto* redo = dynamic_cast<juce::Button*>(named(*editor, "redoKit"));
    REQUIRE(redo);
    REQUIRE(redo->isEnabled());
    auto* pan = dynamic_cast<juce::Slider*>(named(*editor, "kitPan"));
    REQUIRE(pan);
    pan->onDragStart();
    pan->setValue(32, juce::sendNotificationSync);
    const auto moving = b.session().kit;
    key(false);
    REQUIRE(b.session().kit == moving);
    pan->setValue(0, juce::sendNotificationSync);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !redo->isEnabled(); }));
    pan->onDragEnd();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return redo->isEnabled(); }));
    CHECK(b.session().kit == locked);
    redo->onClick();
    CHECK(b.session().kit == trimmed);
    REQUIRE(key(false));
    b.lockPad(2);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !redo->isEnabled(); }));
    auto branched = b.session().kit;
    key(true);
    CHECK(b.session().kit == branched);
    for (int i = 0; i < 70; ++i)
        b.lockPad(3);
    for (int i = 0; i < 70; ++i)
        b.undoKit();
    b.undoKit();
    CHECK(b.session().kit == locked);
    b.rescan();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning(); }));
    CHECK_FALSE(b.canUndoKit());
    key(true);
    CHECK(b.session().kit == locked);
}

TEST_CASE("Kit edits preserve missing locked references and undo the complete gesture") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    kd::Session original;
    original.location = fixture.dir.getFullPathName();
    original.kit.open = true;
    original.kit.locked[1] = true;
    original.kit.hashes[1] = juce::String::repeatedString("a", 64);
    p.setSession(original);
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning() && !b.ranking(); }));
    REQUIRE(b.library());
    b.assignPin(0);
    CHECK(b.session().kit.hashes[1] == original.kit.hashes[1]);
    b.lockPad(0);
    b.undoKit();
    CHECK_FALSE(b.session().kit.locked[0]);
    CHECK(b.padSound(0) != kd::none);
    b.undoKit();
    CHECK(b.session().kit == original.kit);
}

TEST_CASE("A kit pad can open its neighbours and use a different pin with MIDI still on the kit") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 256);
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning() && !b.ranking(); }));
    b.showKit();
    b.assignPin(0);
    const auto kick = b.padSound(0);
    b.pin(1, false);
    std::unique_ptr<juce::AudioProcessorEditor> e(p.createEditorAndMakeActive());
    auto press = [&](const char* name) {
        auto* action = dynamic_cast<juce::Button*>(named(*e, name));
        REQUIRE(action);
        REQUIRE(action->isEnabled());
        action->onClick();
    };
    press("padNearby");
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.ranking(); }));
    CHECK_FALSE(b.session().kit.open);
    CHECK(b.session().nearby);
    CHECK(b.session().kitMidi);
    CHECK(b.selected() == kick);
    auto replacement = b.group()[1];
    REQUIRE(replacement != kd::none);
    b.pin(replacement, false);
    press("kit");
    REQUIRE(hba::host::runMessageThreadUntil(
        [&] { return named(*e, "kitPage")->isVisible() && named(*e, "usePin")->isEnabled(); }));
    press("usePin");
    CHECK(b.padSound(0) == replacement);
    press("midiTarget");
    CHECK_FALSE(b.session().kitMidi);
    CHECK(b.session().kit.open);
}

TEST_CASE("Sampler edits survive the host, preserve legacy varispeed and reject a damaged region") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor source;
    auto state = source.session();
    auto& p = state.kit.mix.pads[0];
    REQUIRE(p.independent);
    p.duration = 1.4f;
    p.region = {.125, .875, .25, .625, 3};
    p.shape = p.curve();
    p.custom = true;
    p.shape.points[1].bend = -.4f;
    source.setSession(state);
    juce::MemoryBlock bytes;
    source.getStateInformation(bytes);
    kd::Processor dest;
    dest.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    CHECK(dest.session() == state);
    auto xml = juce::AudioProcessor::getXmlFromBinary(bytes.getData(), static_cast<int>(bytes.getSize()));
    REQUIRE(xml);
    auto* kit = xml->getChildByName("Kit");
    REQUIRE(kit);
    kit->getChildElement(0)->setAttribute("loopOut", .1);
    juce::AudioProcessor::copyXmlToBinary(*xml, bytes);
    dest.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    CHECK(dest.error().isNotEmpty());
    CHECK(dest.session() == state);
    kit->removeAttribute("editVersion");
    for (int i = 0; i < kit->getNumChildElements(); ++i)
        kit->getChildElement(i)->deleteAllChildElements();
    juce::AudioProcessor::copyXmlToBinary(*xml, bytes);
    dest.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    CHECK(dest.error().isEmpty());
    CHECK_FALSE(dest.session().kit.mix.pads[0].independent);
}

TEST_CASE("Kit edits use the expanded waveform, retain the other pads and undo a segment drag together") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 128);
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning() && !b.ranking(); }));
    b.showKit();
    b.assignPin(0);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.kitBusy(); }));
    std::unique_ptr<juce::AudioProcessorEditor> e(p.createEditorAndMakeActive());
    auto press = [&](const char* name) {
        CAPTURE(name);
        auto* action = dynamic_cast<juce::Button*>(named(*e, name));
        REQUIRE(action);
        REQUIRE(action->isEnabled());
        action->onClick();
    };
    auto slider = [&](const char* name, double value) {
        CAPTURE(name);
        auto* c = dynamic_cast<juce::Slider*>(named(*e, name));
        REQUIRE(c);
        REQUIRE(c->isEnabled());
        c->setValue(value, juce::sendNotificationSync);
    };
    press("sample");
    CHECK(named(*e, "pad6")->isVisible());
    auto* graph = dynamic_cast<kd::ui::PadEdit*>(named(*e, "padEditor"));
    REQUIRE(graph);
    const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
    auto drag = [&](float x, float y, float viaX, float destX, float destY, bool fine = false, bool listen = false) {
        auto event = [&](float px, float py) {
            const juce::ModifierKeys mods(juce::ModifierKeys::leftButtonModifier |
                                          (fine ? juce::ModifierKeys::shiftModifier : 0));
            return juce::MouseEvent(mouse, {px, py}, mods, 0, 0, 0, 0, 0, graph, graph, {}, {x, y}, {}, 1, false);
        };
        graph->mouseDown(event(x, y));
        graph->mouseDrag(event(viaX, y));
        graph->mouseDrag(event(destX, destY));
        if (listen) {
            juce::AudioBuffer<float> block(2, 128);
            juce::MidiBuffer midi;
            p.processBlock(block, midi);
            CHECK(block.getMagnitude(0, 128) > .001f);
        }
        graph->mouseUp(event(destX, destY));
    };
    SECTION("Grab the loop on the waveform and navigator, retaining length, trim, audition and fine drag") {
        slider("Start", 15);
        slider("End", 135);
        slider("Loop in", 30);
        slider("Loop out", 60);
        graph->setListening(true);
        const auto before = b.session().kit;
        auto loop = [&] {
            auto region = b.session().kit.mix.pads[0].region;
            CHECK(region.start == before.mix.pads[0].region.start);
            CHECK(region.end == before.mix.pads[0].region.end);
            auto frames = kd::Bounds::from(region, 7200, 48);
            CHECK(frames.loopOut - frames.loopIn == 1440);
            return frames.loopIn;
        };
        auto cursor = [&](float x, float y) {
            graph->mouseMove(
                juce::MouseEvent(mouse, {x, y}, {}, 0, 0, 0, 0, 0, graph, graph, {}, {x, y}, {}, 1, false));
            return graph->getMouseCursor();
        };
        CHECK(cursor(319.6f, 202) == juce::MouseCursor::DraggingHandCursor);
        CHECK(cursor(231.4f, 300) == juce::MouseCursor::LeftRightResizeCursor);
        CHECK(cursor(700, 452) == juce::MouseCursor::NormalCursor);
        drag(319.6f, 202, 340, 407.8f, 250, false, true);
        CHECK(loop() == 2160);
        b.undoKit();
        REQUIRE(b.session().kit == before);
        auto* in = dynamic_cast<juce::Slider*>(named(*e, "Loop in"));
        REQUIRE(in);
        REQUIRE(hba::host::runMessageThreadUntil([&] { return graph->ready() && in->getValue() == 30; }));
        drag(319.6f, 202, 370, 319.6f, 202);
        CHECK(b.canRedoKit());
        CHECK(b.session().kit == before);
        drag(319.6f, 452, 344, 407.8f, 452, true);
        CHECK(loop() == 1512);
        drag(310, 283, 500, 990, 283);
        CHECK(loop() == 5040);
        drag(740, 363, 470, -10, 363);
        CHECK(loop() == 720);
        drag(149, 378, 160, 193, 378);
        CHECK(b.session().kit.mix.pads[0].region.loopOut == .3);
        CHECK(b.session().kit.mix.pads[0].region.loopIn > .14);
        slider("End", 150);
        slider("Loop out", 150);
        slider("Loop in", 149);
        CHECK(cursor(953, 380) == juce::MouseCursor::LeftRightResizeCursor);
        CHECK(cursor(934, 260) == juce::MouseCursor::DraggingHandCursor);
        CHECK(cursor(910, 345) == juce::MouseCursor::DraggingHandCursor);
        drag(910, 345, 750, 469, 345);
        const auto shortLoop = kd::Bounds::from(b.session().kit.mix.pads[0].region, 7200, 48);
        CHECK(shortLoop.loopOut - shortLoop.loopIn == 48);
        CHECK(shortLoop.loopOut == 3600);
        return;
    }
    slider("Duration", 146);
    REQUIRE(b.kitBusy());
    CHECK(named(*e, "Duration")->isVisible());
    slider("Duration", 100);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.kitBusy() && graph->ready(); }));
    drag(65, 123, 40, 153.2f, 123);
    CHECK(std::abs(b.session().kit.mix.pads[0].region.start - .1) < .0001);
    press("undoKit");
    REQUIRE(hba::host::runMessageThreadUntil(
        [&] { return b.session().kit.mix.pads[0].region.start == 0 && graph->ready(); }));
    drag(65, 123, 85, 153.2f, 123, true);
    CHECK(std::abs(b.session().kit.mix.pads[0].region.start - .01) < .0001);
    slider("Start", 20);
    CHECK(std::abs(b.session().kit.mix.pads[0].region.start - 20. / 150) < .00001);
    press("envelope");
    press("multi");
    REQUIRE(hba::host::runMessageThreadUntil([&] { return named(*e, "addPoint")->isEnabled(); }));
    auto before = b.session().kit.mix.pads[0];
    CHECK(before.custom);
    press("addPoint");
    CHECK(b.session().kit.mix.pads[0].shape.count == before.shape.count + 1);
    press("undoKit");
    CHECK(b.session().kit.mix.pads[0] == before);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return graph->ready(); }));
    // The release occupies the last 60 ms of the 130 ms visible hit.
    const auto mid = 55.f + 882.f * 100 / 130;
    drag(mid, 249.5f, mid, mid, 210);
    CHECK(b.session().kit.mix.pads[0].shape.points[4].bend > .3f);
    press("undoKit");
    CHECK(b.session().kit.mix.pads[0] == before);
}

TEST_CASE("Hear edits auditions a real drag, never a selection, and yields to cancel and close") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    using AP = juce::AudioProcessor;
    AP::setTypeOfNextNewPlugin(AP::wrapperType_Standalone);
    kd::Processor p(fixture.root.getChildFile("cache"));
    AP::setTypeOfNextNewPlugin(AP::wrapperType_Undefined);
    p.prepareToPlay(48000, 128);
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning() && !b.ranking(); }));
    b.showKit();
    b.assignPin(0);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.kitBusy(); }));
    std::unique_ptr<juce::AudioProcessorEditor> e(p.createEditorAndMakeActive());
    auto button = [&](const char* id) {
        auto* v = dynamic_cast<juce::Button*>(named(*e, id));
        REQUIRE(v);
        return v;
    };
    auto* graph = dynamic_cast<kd::ui::PadEdit*>(named(*e, "padEditor"));
    REQUIRE(graph);
    auto event = [&](float x, float y) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), {x, y},
                                juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, graph, graph, {}, {55, 110}, {},
                                1, false);
    };
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    auto peak = [&] {
        p.processBlock(audio, midi);
        return audio.getMagnitude(0, 128);
    };
    button("envelope")->onClick();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return graph->ready(); }));
    auto* monitor = button("hearEdits");
    REQUIRE(monitor->getToggleState());
    graph->mouseDown(event(55, 110));
    CHECK(peak() == 0);
    auto* inspector = dynamic_cast<juce::Slider*>(named(*e, "kitAttack"));
    REQUIRE(inspector);
    const auto tintedWave = [&] {
        auto img = graph->createComponentSnapshot({100, 135, 400, 230});
        int count = 0;
        for (int y = 0; y < img.getHeight(); y += 4)
            for (int x = 0; x < img.getWidth(); x += 4) {
                auto colour = img.getPixelAt(x, y);
                if (colour.getRed() > colour.getBlue() + 24)
                    ++count;
            }
        return count;
    };
    REQUIRE(tintedWave() > 100);
    graph->mouseDrag(event(75, 110));
    CHECK(inspector->getValue() > 0);
    CHECK(std::abs(inspector->getValue() - b.session().kit.mix.pads[0].attack) < .051);
    CHECK(tintedWave() > 100);
    CHECK(peak() > .001f);
    graph->mouseDrag(event(96, 110));
    CHECK(peak() > .001f);
    CHECK(p.sampler.position(0) == 256.f / 7200);
    graph->mouseUp(event(96, 110));
    REQUIRE(monitor->getClickingTogglesState());
    monitor->setToggleState(false, juce::sendNotificationSync);
    CHECK_FALSE(monitor->getToggleState());
    peak();
    CHECK(peak() == 0);
    graph->mouseDown(event(96, 110));
    graph->mouseDrag(event(152, 110));
    graph->mouseUp(event(152, 110));
    CHECK(peak() == 0);
    monitor->triggerClick();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return monitor->getToggleState(); }));
    button("sample")->onClick();
    auto* duration = dynamic_cast<juce::Slider*>(named(*e, "Duration"));
    REQUIRE(duration);
    duration->setValue(150, juce::sendNotificationSync);
    REQUIRE(b.kitBusy());
    graph->mouseDown(event(65, 123));
    graph->mouseDrag(event(93, 123));
    CHECK(peak() == 0);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.kitBusy() && graph->ready(); }));
    graph->mouseDrag(event(109, 123));
    CHECK(peak() > .0001f);
    graph->mouseUp(event(109, 123));
    monitor->setToggleState(false, juce::sendNotificationSync);
    peak();
    CHECK(peak() == 0);
    monitor->setToggleState(true, juce::sendNotificationSync);
    graph->mouseDown(event(118, 378));
    graph->mouseDrag(event(173, 378));
    CHECK(peak() > .0001f);
    e.reset();
    peak();
    for (int i = 0; i < 135; ++i)
        REQUIRE(peak() == 0);
}

TEST_CASE("Pad shortcuts open their own envelope without playing, rewriting the kit or taking an undo step") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 128);
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning() && !b.ranking(); }));
    b.showKit();
    b.assignPin(1);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.kitBusy(); }));
    std::unique_ptr<juce::AudioProcessorEditor> e(p.createEditorAndMakeActive());
    auto button = [&](const char* id) {
        auto* control = dynamic_cast<juce::Button*>(named(*e, id));
        REQUIRE(control);
        return control;
    };
    e->setVisible(true); // getComponentAt ignores a hidden root.
    const auto before = b.session().kit;
    for (int w : {983, 1536}) {
        e->setSize(w, w * 2 / 3);
        auto* edit = button("editPad2");
        REQUIRE(edit->isVisible());
        auto* snare = button("pad2");
        CHECK(snare->getTooltip().contains("MIDI 38"));
        CHECK(snare->getTooltip().contains("Ridges"));
        auto pt = e->getLocalPoint(edit, edit->getLocalBounds().getCentre());
        CHECK(e->getComponentAt(pt) == edit);
        edit->onClick();
        CHECK(button("envelope")->getToggleState());
        CHECK(button("swapSelected")->isVisible());
        CHECK_FALSE(button("hearEdits")->getToggleState());
        CHECK(button("usePin")->getTitle().contains("Snare"));
        CHECK_FALSE(edit->isVisible());
        CHECK(snare->getTooltip().contains("MIDI 38"));
        CHECK_FALSE(snare->getTooltip().contains("Ridges"));
        CHECK(b.session().kit == before);
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        p.processBlock(audio, midi);
        CHECK(audio.getMagnitude(0, 128) == 0);
        button("pads")->onClick();
    }
    auto* pan = dynamic_cast<juce::Slider*>(named(*e, "kitPan"));
    REQUIRE(pan);
    REQUIRE(pan->getWantsKeyboardFocus());
    CHECK(pan->getValueFromText("-45") == -45);
    CHECK(pan->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    REQUIRE(hba::host::runMessageThreadUntil([&] { return b.session().kit.mix.pads[1].pan > 0; }));
    b.undoKit();
    CHECK(b.session().kit == before);
}

TEST_CASE("A kit keeps playing across maps, trades only the chosen pad, undoes and recalls both sources",
          "[kit-maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    const auto cache = f.root.getChildFile("cache");
    const auto other = f.root.getChildFile("Alternate");
    REQUIRE(other.createDirectory().wasOk());
    std::vector<float> wave(4800);
    for (std::size_t i = 0; i < wave.size(); ++i)
        wave[i] = .5f * static_cast<float>(std::sin(static_cast<double>(i) * .11));
    REQUIRE(hba::core::writeWavFloat(other.getChildFile("Clip 0.wav").getFullPathName().toStdString(), wave, 1, 48000));
    kd::Processor p(cache);
    p.prepareToPlay(48000, 64);
    auto& b = p.browser();
    auto ready = [](kd::Browser& browser) {
        REQUIRE(hba::host::runMessageThreadUntil(
            [&] { return !browser.scanning() && !browser.ranking() && !browser.kitBusy(); }));
        REQUIRE(browser.library());
    };
    b.createMap("Original", {f.dir});
    ready(b);
    const auto first = b.session().mapId;
    REQUIRE(first.isNotEmpty());
    b.showKit();
    b.assignPin(0);
    b.lockPad(0);
    auto mix = b.session().kit.mix;
    mix.pads[0].pan = -.5f;
    b.mix(mix);
    ready(b);
    auto kick = b.renderedPad(0).source;
    REQUIRE(kick);
    p.sampler.beat(true);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> block(2, 64);
    p.processBlock(block, midi);
    REQUIRE(block.getMagnitude(0, 64) > .001f);
    b.createMap("Alternate", {other});
    // This edit occurs during the pending scan and must reach the eventual kit.
    b.lockPad(2);
    const auto before = b.session().kit;
    ready(b);
    REQUIRE(b.library()->sounds.size() == 1);
    CHECK(first != b.session().mapId);
    CHECK(b.session().kitMidi);
    CHECK(b.session().kit == before);
    CHECK(b.canUndoKit());
    CHECK(p.sampler.running());
    REQUIRE(b.renderedPad(0).source == kick);
    p.processBlock(block, midi);
    CHECK(block.getMagnitude(0, 64) > .001f);
    p.sampler.beat(false);
    REQUIRE(b.padSource(0));
    CHECK(b.padSource(0)->path.getParentDirectory() == f.dir);
    CHECK(b.padSound(0) == kd::none);
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditorAndMakeActive());
        auto* nearby = named(*editor, "padNearby");
        REQUIRE(nearby);
        CHECK_FALSE(nearby->isEnabled());
    }
    CHECK_FALSE(b.canAssignPin(0));
    REQUIRE(b.canAssignPin(1));
    b.assignPin(1);
    ready(b);
    const auto mixed = b.session().kit;
    CHECK(mixed.hashes[0] == before.hashes[0]);
    CHECK(mixed.hashes[1] != before.hashes[1]);
    CHECK(b.renderedPad(0).source == kick);
    REQUIRE(b.renderedPad(1).source);
    b.undoKit();
    ready(b);
    CHECK(b.session().kit == before);
    b.redoKit();
    ready(b);
    CHECK(b.session().kit == mixed);
    juce::MemoryBlock bytes;
    p.getStateInformation(bytes);
    kd::Processor clone(cache);
    clone.prepareToPlay(48000, 64);
    clone.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    auto& copy = clone.browser();
    ready(copy);
    CHECK(copy.session().kit == mixed);
    REQUIRE(copy.renderedPad(0).source);
    REQUIRE(copy.renderedPad(1).source);
    CHECK(copy.renderedPad(0).frames == b.renderedPad(0).frames);
    CHECK(copy.renderedPad(1).frames == b.renderedPad(1).frames);
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, .9f), 0);
    clone.processBlock(block, midi);
    CHECK(block.getMagnitude(0, 64) > .001f);

    b.openMap(first);
    ready(b);
    CHECK(b.padSound(0) != kd::none);
    CHECK(b.padSound(1) == kd::none);
    b.undoKit();
    ready(b);
    CHECK(b.session().kit == before);
    b.redoKit();
    ready(b);
    CHECK(b.session().kit == mixed);
    // Re-pitch a decoded, now foreign hit while its original folder is offline.
    REQUIRE(f.dir.moveFileTo(f.root.getChildFile("disconnected")));
    mix = copy.session().kit.mix;
    mix.pads[0].tune = -3;
    copy.mix(mix);
    ready(copy);
    REQUIRE(copy.renderedPad(0).source);
    kd::Processor offline(cache);
    offline.prepareToPlay(48000, 64);
    offline.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    auto& partial = offline.browser();
    ready(partial);
    CHECK(partial.notice().isNotEmpty());
    CHECK_FALSE(partial.renderedPad(0).source);
    CHECK(partial.renderedPad(1).source);
    CHECK(partial.session().kit == mixed);
    REQUIRE(f.root.getChildFile("disconnected").moveFileTo(f.dir));
    partial.rescan();
    ready(partial);
    CHECK(partial.renderedPad(0).source);
    CHECK(partial.renderedPad(1).source);
    SECTION("Removing a map does not remove a saved session's independent kit") {
        b.maps().remove(copy.session().mapId);
        kd::Processor missing(cache);
        missing.prepareToPlay(48000, 64);
        missing.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
        auto& kit = missing.browser();
        REQUIRE(hba::host::runMessageThreadUntil([&] { return !kit.scanning() && !kit.kitBusy(); }));
        CHECK(kit.notice().isNotEmpty());
        CHECK_FALSE(kit.library());
        CHECK(kit.renderedPad(0).source);
        CHECK(kit.renderedPad(1).source);
        CHECK(kit.session().kit == mixed);
        kit.openMap(first);
        ready(kit);
        CHECK(kit.session().kit == mixed);
        return;
    }
    SECTION("Damaged receipt") {
        const auto receipt = b.maps().baseDirectory().getChildFile("pads").getChildFile(mixed.references[0]);
        REQUIRE(receipt.replaceWithText("damaged"));
        kd::Processor damaged(cache);
        damaged.prepareToPlay(48000, 64);
        damaged.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
        auto& safe = damaged.browser();
        ready(safe);
        CHECK(safe.notice().isNotEmpty());
        CHECK_FALSE(safe.padSource(0));
        CHECK_FALSE(safe.renderedPad(0).source);
        CHECK(safe.renderedPad(1).source);
        const auto xml = juce::AudioProcessor::getXmlFromBinary(bytes.getData(), static_cast<int>(bytes.getSize()));
        REQUIRE(xml);
        xml->getChildByName("Kit")->getChildElement(0)->setAttribute("reference", f.dir.getFullPathName());
        juce::AudioProcessor::copyXmlToBinary(*xml, bytes);
        damaged.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
        CHECK(damaged.error().isNotEmpty());
        CHECK(damaged.session().kit == mixed);
        safe.openMap(first);
        ready(safe);
        REQUIRE(safe.padSource(0));
        CHECK(safe.renderedPad(0).source);
        CHECK(safe.renderedPad(1).source);
        CHECK(safe.session().kit == mixed);
    }
}

TEST_CASE("New kit fills empty unlocked pads from the new map only on request", "[kit-maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    const auto other = f.root.getChildFile("Drums");
    REQUIRE(other.createDirectory().wasOk());
    std::vector<float> kick(24000);
    for (std::size_t i = 0; i < kick.size(); ++i) {
        const auto t = static_cast<double>(i) / 48000.;
        kick[i] = static_cast<float>(.75 * std::sin(300 * t + 20 * (1 - std::exp(-80 * t))) * std::exp(-10 * t));
    }
    REQUIRE(hba::core::writeWavFloat(other.getChildFile("Hit.wav").getFullPathName().toStdString(), kick, 1, 48000));
    kd::Processor p(f.root.getChildFile("cache"));
    auto& b = p.browser();
    const auto ready = [&] { return !b.scanning() && !b.ranking() && !b.kitBusy(); };
    b.createMap("Pitched", {f.dir});
    REQUIRE(hba::host::runMessageThreadUntil(ready));
    b.lockPad(0);
    b.showKit();
    REQUIRE_FALSE(b.padSource(0));
    b.createMap("Drums", {other});
    REQUIRE(hba::host::runMessageThreadUntil(ready));
    REQUIRE(b.sound(0));
    REQUIRE(b.sound(0)->label() == 0);
    CHECK_FALSE(b.padSource(0));
    CHECK_FALSE(b.canRoll());
    b.lockPad(0);
    CHECK_FALSE(b.canRoll(0));
    REQUIRE(b.canRoll());
    const auto before = b.session().kit;
    b.roll();
    CHECK(b.padSound(0) == 0);
    b.undoKit();
    CHECK(b.session().kit == before);
    b.redoKit();
    CHECK(b.padSound(0) == 0);
}

TEST_CASE("A settled map hover survives a share disconnect with no ghost playback", "[browser-ui][cache]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    kd::Processor player(f.root.getChildFile("cache"));
    player.prepareToPlay(48000, 64);
    auto& b = player.browser();
    b.open(f.dir);
    REQUIRE(hba::host::runMessageThreadUntil(
        [&] { return b.library() && !b.ranking() && player.engine.bankGeneration() != 0; }));
    std::vector<kd::Id> outside;
    for (kd::Id i = 0; i < b.count(); ++i)
        if (std::find(b.group().begin(), b.group().end(), i) == b.group().end())
            outside.push_back(i);
    REQUIRE(outside.size() >= 2);
    kd::ui::Highlight hi;
    kd::ui::Stage map(b, hi);
    map.refresh();
    const auto pin = b.selected();
    map.hover(outside[0]);
    map.hover(kd::none);
    hba::host::runMessageThread(.085);
    CHECK(b.cacheStats().predicted == 0);
    map.hover(outside[1]);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return b.cacheStats().predicted == 1; }));
    CHECK(b.cacheStats().pendingBytes > 0);
    CHECK(b.cacheStats().pendingBytes <= 8 * 1024 * 1024);
    CHECK(b.cacheStats().totalBytes <= 64 * 1024 * 1024);
    CHECK(b.selected() == pin);
    CHECK_FALSE(b.canStep(-1));
    juce::AudioBuffer<float> audio(2, 64);
    juce::MidiBuffer midi;
    player.processBlock(audio, midi);
    CHECK(audio.getMagnitude(0, 64) == 0.f);
    REQUIRE(f.dir.moveFileTo(f.root.getChildFile("offline")));
    b.listen(outside[1], true);
    REQUIRE(hba::host::runMessageThreadUntil([&] {
        player.processBlock(audio, midi);
        return audio.getMagnitude(0, 64) > 0.f && b.playing() == outside[1];
    }));
    CHECK(b.cacheStats().promoted == 1);
    CHECK(b.cacheStats().pendingBytes == 0);
    CHECK(b.notice().isEmpty());
    b.stop();
    map.hover(outside[0]);
    hba::host::runMessageThread(.1);
    CHECK(b.notice().isEmpty());
    CHECK(b.cacheStats().predicted == 1);
}

TEST_CASE("Checking one-shots from the notice upgrades the same revision without a folder walk", "[maps][browser-ui]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    kd::Processor player(f.root.getChildFile("cache"));
    auto& b = player.browser();
    auto maps = b.maps();
    const auto map = maps.build({{}, "Earlier", {f.dir}}, {}, {});
    REQUIRE(map);
    REQUIRE(maps.baseDirectory().getChildFile("OneShots23").deleteRecursively());
    // A full inventory would find this file.
    REQUIRE(f.dir.getChildFile("broken.wav").replaceWithText("WAVE"));
    auto editor = std::unique_ptr<juce::AudioProcessorEditor>(player.createEditorAndMakeActive());
    auto* action = dynamic_cast<juce::Button*>(named(*editor, "notice"));
    REQUIRE(action);
    b.openMap(map->mapId);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return b.canCheckShots() && action->isVisible() && !b.ranking(); }));
    const auto pin = b.selected();
    action->onClick();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning() && !b.ranking() && !action->isVisible(); }));
    CHECK_FALSE(b.canCheckShots());
    CHECK(b.library()->mapRevision == map->mapRevision);
    CHECK(b.library()->failures == 0);
    CHECK(b.selected() == pin);
    CHECK(b.notice().isEmpty());
    CHECK(maps.open(map->mapId)->notice.isEmpty());
}

TEST_CASE("Level matching is a live undoable choice and older kits retain their preview gain") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 64);
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning() && !b.ranking(); }));
    b.showKit();
    b.assignPin(0);
    b.lockPad(0);
    auto mix = b.session().kit.mix;
    mix.pads[0].level = .61f;
    mix.pads[0].pan = -.23f;
    mix.bus[0] = .72f;
    b.mix(mix);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.kitBusy(); }));
    const auto prior = b.session().kit;
    const auto source = b.renderedPad(0).source;
    REQUIRE(source);
    REQUIRE(prior.mix.matchHits);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditorAndMakeActive());
    auto* plain = dynamic_cast<juce::Button*>(named(*editor, "as previewed"));
    auto* match = dynamic_cast<juce::Button*>(named(*editor, "match hits"));
    REQUIRE(plain);
    REQUIRE(match);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return match->isVisible() && match->getToggleState(); }));
    CHECK(match->getToggleState());
    plain->onClick();
    auto expected = prior;
    expected.mix.matchHits = false;
    CHECK(b.session().kit == expected);
    CHECK_FALSE(b.kitBusy());
    CHECK(b.renderedPad(0).source == source);
    b.undoKit();
    CHECK(b.session().kit == prior);
    b.redoKit();
    CHECK(b.session().kit == expected);
    juce::MemoryBlock block;
    p.getStateInformation(block);
    kd::Processor copy;
    copy.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    CHECK(copy.session().kit == expected);
    match->onClick();
    REQUIRE(b.session().kit == prior);
    p.getStateInformation(block);
    auto xml = juce::AudioProcessor::getXmlFromBinary(block.getData(), static_cast<int>(block.getSize()));
    REQUIRE(xml);
    auto* kit = xml->getChildByName("Kit");
    REQUIRE(kit);
    kit->removeAttribute("matchHits");
    juce::AudioProcessor::copyXmlToBinary(*xml, block);
    copy.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    CHECK(copy.error().isEmpty());
    CHECK(copy.session().kit == expected);
}

TEST_CASE("Host restarts keep both MIDI banks and offline bounces exclude audition commands") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor p;
    p.prepareToPlay(48000, 128);
    std::vector<float> wave(4800, .25f);
    std::array<kd::Audition, kd::kPads> sources{};
    sources[0] = {wave, {}, 48000, 1};
    REQUIRE(p.engine.publishBank(p.engine.requestBank(), std::span(sources).first(1)));
    kd::Mix mix;
    REQUIRE(p.sampler.publish(p.sampler.request(), sources, mix));
    p.sampler.controls(mix);
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    auto render = [&] {
        p.processBlock(audio, midi);
        return audio.getMagnitude(0, 128);
    };
    for (bool kit : {true, false}) {
        CAPTURE(kit);
        auto session = p.session();
        session.kitMidi = kit;
        p.setSession(session);
        p.setNonRealtime(false);
        p.sampler.beat(true);
        p.sampler.preview(0, true);
        REQUIRE(p.engine.triggerSlot(p.engine.bankGeneration(), 0));
        REQUIRE(render() > .01f);
        p.setNonRealtime(true);
        p.sampler.preview(0, true);
        REQUIRE(p.engine.triggerSlot(p.engine.bankGeneration(), 0));
        CHECK(render() == 0);
        CHECK_FALSE(p.sampler.running());
        REQUIRE(p.engine.publish(p.engine.request(), wave, {}, 48000, 1));
        CHECK(render() == 0);
        p.releaseResources();
        p.prepareToPlay(48000, 128);
        midi.addEvent(juce::MidiMessage::noteOn(1, 36, 1.f), 37);
        REQUIRE(render() > .01f);
        CHECK(audio.getMagnitude(0, 37) == 0);
        CHECK(render() > .01f);
        p.releaseResources();
        p.prepareToPlay(48000, 128);
    }
}

TEST_CASE("A refreshed map and an earlier saved kit follow a renamed hit by content") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    auto cache = f.root.getChildFile("cache");
    kd::Processor p(cache);
    p.prepareToPlay(48000, 128);
    auto& b = p.browser();
    auto ready = [](kd::Browser& browser) {
        REQUIRE(hba::host::runMessageThreadUntil(
            [&] { return browser.library() && !browser.scanning() && !browser.ranking() && !browser.kitBusy(); }));
    };
    b.createMap("Rename", {f.dir});
    ready(b);
    b.showKit();
    b.assignPin(0);
    ready(b);
    REQUIRE(b.padSource(0));
    const auto name = f.dir.getChildFile("Moved.wav");
    juce::MemoryBlock before;
    p.getStateInformation(before);
    REQUIRE(b.padSource(0)->path.moveFileTo(name));
    b.refreshMap(b.session().mapId);
    ready(b);
    REQUIRE(b.padSource(0));
    CHECK(b.padSource(0)->path == name);
    kd::Processor restored(cache);
    restored.prepareToPlay(48000, 128);
    restored.setStateInformation(before.getData(), static_cast<int>(before.getSize()));
    auto& copy = restored.browser();
    ready(copy);
    REQUIRE(copy.padSource(0));
    CHECK(copy.padSource(0)->path == name);
    CHECK(copy.renderedPad(0).source);
}

TEST_CASE("Nearby MIDI changes dirty the host session but resizing does not") {
    const juce::ScopedJuceInitialiser_GUI gui;
    struct Listener final : juce::AudioProcessorListener {
        int changes = 0;
        void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
            if (details.nonParameterStateChanged)
                ++changes;
        }
    } listener;
    kd::Processor p;
    p.addListener(&listener);
    auto s = p.session();
    s.width = 1200;
    p.setSession(s);
    CHECK(listener.changes == 0);
    s.pin = "new hit";
    p.setSession(s);
    s.query = "rim";
    p.setSession(s);
    s.match = kd::Match::attack;
    p.setSession(s);
    CHECK(listener.changes == 3);
    p.removeListener(&listener);
}
