// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// How a take is captured from what the host or the app's own device sends in, its audio, MIDI and clock.

#include "Helpers.h"
#include "Shots.h"
#include <catch2/generators/catch_generators.hpp>
#include <hba/core/wav.h>
#include "Roll.h"
#include "Account.h"
#include "Score.h"

using namespace afterbar;
using namespace afterbar::test;

TEST_CASE("A MIDI take starts at the next downbeat inside a block, preserves offsets and ends at one bar") {
    Capture recorder;
    recorder.arm(1, false, 48000);
    Clock clock{true, 120., 11.99, 8., 4, 4};
    recorder.begin(clock, 512, 48000);
    recorder.midi(239, 0x90, 52, 100);
    recorder.midi(240, 0x90, 60, 106);
    recorder.midi(490, 0x90, 64, 73);
    recorder.end();
    for (int i = 512; i < 96240; i += 512) {
        clock.ppq = 11.99 + i / 24000.;
        clock.downbeat = 12.;
        recorder.begin(clock, 512, 48000);
        if (i == 24064)
            recorder.midi(176, 0x80, 60, 0);
        if (i == 95744)
            recorder.midi(496, 0x90, 72, 90);
        recorder.end();
    }
    REQUIRE(recorder.state() == State::ready);
    auto take = recorder.take();
    REQUIRE(take.notes.size() == 2);
    CHECK(take.notes[0] == Note{0, 60, 960, 106});
    CHECK(take.notes[1] == Note{10, 64, 3830, 73});
}

TEST_CASE("Audio captures both channels from the downbeat for exactly 6/8 at 120 BPM") {
    Capture recorder;
    recorder.arm(1, true, 48000);
    const float left[4]{0, 0, 0.5f, 1}, right[4]{0, 0, 1, 0};
    REQUIRE(recorder.begin({true, 120, 3. - 2. / 24000, 0, 6, 8}, 4, 48000));
    recorder.audio(left, right);
    recorder.end();
    std::vector<float> tail(72002, 0.25f);
    REQUIRE(recorder.begin({true, 120, 3. + 2. / 24000, 3, 6, 8}, 72002, 48000));
    recorder.audio(tail.data(), tail.data());
    recorder.end();
    auto take = recorder.take();
    REQUIRE(take.audio.size() == 72000);
    CHECK(take.audio.front() == 0.5f);
    REQUIRE(take.right.size() == 72000);
    CHECK(take.right.front() == 1.f);
    CHECK(take.audio.back() == 0.25f);
    CHECK(take.grid.ticks() == 2880);
}

TEST_CASE("A seek or missing bar anchor cannot splice together a plausible take") {
    Capture recorder;
    recorder.arm(1, false, 44100);
    REQUIRE(recorder.begin({true, 174, 0, 0, 4, 4}, 127, 44100));
    recorder.end();
    CHECK_FALSE(recorder.begin({true, 174, 8, 8, 4, 4}, 127, 44100));
    CHECK(recorder.state() == State::interrupted);
    REQUIRE(recorder.reset());
    recorder.arm(1, false, 44100);
    CHECK_FALSE(recorder.begin({true, 174, 0, NAN, 4, 4}, 127, 44100));
    CHECK(recorder.state() == State::missingClock);
}

TEST_CASE("Host pass-through and MIDI capture share a clock, and all clips recall without the key") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor processor;
    Transport playhead;
    playhead.info.setBpm(120.);
    playhead.info.setIsPlaying(true);
    playhead.info.setPpqPositionOfLastBarStart(8.);
    playhead.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
    processor.setPlayHead(&playhead);
    processor.prepareToPlay(48000, 256);
    processor.capture.arm(1, false, 48000);
    juce::AudioBuffer<float> audio(2, 256);
    audio.clear();
    audio.setSample(0, 0, 0.75f);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 67, juce::uint8(92)), 250);
    for (int i = 0; i < 96000; i += 256) {
        playhead.info.setPpqPosition(8. + i / 24000.);
        processor.processBlock(audio, midi);
        REQUIRE(midi.isEmpty());
    }
    auto clip = processor.capture.take();
    CHECK(clip.notes == std::vector<Note>{{10, 67, 3830, 92}});
    CHECK(audio.getSample(0, 0) == 0.75f);
    Song session;
    session.lane().a = std::make_shared<Clip>(clip);
    session.lane().add(clip, "Recorded");
    processor.book.push(session);
    processor.account->connect("private-test-value", false).get();
    juce::MemoryBlock saved;
    processor.getStateInformation(saved);
    Processor reopened;
    reopened.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(std::string_view(static_cast<const char*>(saved.getData()), saved.getSize()).find("private-test-value") ==
          std::string_view::npos);
    REQUIRE(reopened.book.get().lane().a);
    REQUIRE(reopened.book.get().lane().selected());
    CHECK(reopened.book.get().lane().selected()->notes == clip.notes);
    CHECK(reopened.capture.state() == State::idle);
    processor.setPlayHead(nullptr);
}

TEST_CASE("A recording reopens when the host rounds the tempo it shows", "[recall]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const double played = GENERATE(173.99, 174., 174.01, 174.3);
    CAPTURE(played);
    constexpr int rate = 48000, bars = 8;
    const auto expected = size_t(std::round(bars * 240. * rate / 174.));
    Processor processor;
    Transport playhead;
    playhead.info.setBpm(174.);
    playhead.info.setIsPlaying(true);
    playhead.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
    processor.setPlayHead(&playhead);
    processor.prepareToPlay(rate, 512);
    processor.capture.arm(bars, true, rate);
    juce::AudioBuffer<float> audio(2, 512);
    juce::MidiBuffer midi;
    for (int i = 0; processor.capture.state() != State::ready && i < 2 * int(expected); i += 512) {
        const double ppq = i * played / (60. * rate);
        playhead.info.setPpqPosition(ppq);
        playhead.info.setPpqPositionOfLastBarStart(4. * std::floor(ppq / 4.));
        for (int s = 0; s < 512; ++s) {
            audio.setSample(0, s, .5f * std::sin(.01f * float(i + s)));
            audio.setSample(1, s, .25f);
        }
        processor.processBlock(audio, midi);
    }
    REQUIRE(processor.capture.state() == State::ready);
    Song song;
    song.lane().a = std::make_shared<Clip>(processor.capture.take());
    song.grid = song.lane().a->grid;
    const auto take = song.lane().a;
    CHECK(take->audio.size() == expected);
    CHECK(take->right.size() == expected);
    CHECK(take->right[expected / 2] == .25f);
    processor.book.push(song);
    juce::MemoryBlock saved;
    processor.getStateInformation(saved);
    Processor reopened;
    reopened.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    REQUIRE(reopened.book.get().lane().a);
    CHECK(reopened.book.get().lane().a->audio == take->audio);
    CHECK(reopened.book.get().lane().a->right == take->right);
    processor.setPlayHead(nullptr);
}

TEST_CASE("A recording with samples that are not numbers keeps them as silence and reopens", "[recall]") {
    Capture recorder;
    recorder.arm(1, true, 48000);
    std::vector<float> left(96000, .5f), right(96000, -.25f);
    left[100] = std::numeric_limits<float>::quiet_NaN();
    left[200] = std::numeric_limits<float>::infinity();
    right[300] = -std::numeric_limits<float>::infinity();
    REQUIRE(recorder.begin({true, 120, 0, 0, 4, 4}, 96000, 48000));
    recorder.audio(left.data(), right.data());
    recorder.end();
    CHECK(recorder.inputPeak() == .5f);
    Song song;
    song.lane().a = std::make_shared<Clip>(recorder.take());
    song.grid = song.lane().a->grid;
    left[100] = left[200] = right[300] = 0.f;
    CHECK(song.lane().a->audio == left);
    CHECK(song.lane().a->right == right);
    const auto reopened = readSong(saveSong(song));
    CHECK(reopened.lane().a->audio == left);
    CHECK(reopened.lane().a->right == right);
}

TEST_CASE("A slow 128-bar MIDI capture stays armed when its end is beyond a 32-bit sample counter") {
    Capture c;
    c.arm(128, false, 192000);
    REQUIRE(c.begin({true, 20, 0, 0, 32, 2}, 128, 192000));
    c.end();
    CHECK(c.state() == State::recording);
}

TEST_CASE("The two-minute context survives odd block lengths at drum and bass tempo") {
    for (int rate : {44100, 48000, 96000}) {
        Capture c;
        c.arm(87, false, rate);
        const int frames = 120 * rate;
        const double step = 174. / (60 * rate);
        for (int i = 0; i < frames; i += 511) {
            double ppq = i * step;
            if (!c.begin({true, 174, ppq, 4. * std::floor(ppq / 4), 4, 4}, 511, rate))
                FAIL("Continuous PPQ was interrupted.");
            if (!i)
                c.midi(0, 0x90, 36, 117);
            if (i + 511 >= frames)
                c.midi(frames - i - 1, 0x90, 38, 90);
            c.end();
        }
        auto clip = c.take();
        CHECK(clip.notes.size() == 2);
        CHECK(clip.notes[0].length == 334080);
        CHECK(clip.notes[1].tick == 334079);
        CHECK(clip.notes[1].length == 1);
    }
}

TEST_CASE("A captured 1 ms flam survives the transport, model context, SMF and import") {
    Capture c;
    c.arm(1, false, 48000);
    REQUIRE(c.begin({true, 120, 0, 0, 4, 4}, 96000, 48000));
    c.midi(0, 0x99, 38, 49);
    c.midi(25, 0x89, 38, 0);
    c.midi(50, 0x99, 38, 116);
    c.end();
    auto clip = c.take();
    REQUIRE(clip.notes.size() == 2);
    CHECK(clip.notes[0].length == 1);
    CHECK(clip.notes[1].tick == 2);
    CHECK(clip.ticks() == 3840);
    auto bytes = midiFile(clip);
    CHECK(readMidi(bytes, {}).notes == clip.notes);
    CHECK(request(clip, {}, {Mode::continuation, 1, true, {}}).find("0,38,1,49,2,38,3838,116") != std::string::npos);
}

TEST_CASE("Arming in the editor delivers the host recording to the selected cell and releases the controls",
          "[handoff]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Transport head;
    Processor p;
    head.info.setBpm(120.);
    head.info.setIsPlaying(false);
    head.info.setPpqPositionOfLastBarStart(8.);
    head.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
    head.info.setPpqPosition(8.);
    p.setPlayHead(&head);
    p.prepareToPlay(48000, 256);
    auto s = exampleSong();
    s.focus = 3;
    int slot = 0, input = 2;
    bool silent = false;
    SECTION("Audio to A") {}
    SECTION("Audio to B") { slot = 1; }
    SECTION("Silent audio preserves the previous take") { silent = true; }
    SECTION("MIDI to B") {
        slot = 1;
        input = 1;
    }
    SECTION("Multichannel MIDI to A") { input = 3; }
    (slot ? s.lane().b : s.lane().a).reset();
    s.lane().pick = slot;
    p.book.restore(s);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto& cell = control<juce::TextButton>(*editor, slot ? "4 B" : "4 A");
    auto* roll = dynamic_cast<Roll*>(test::byId(*editor, "Piano roll"));
    REQUIRE(roll);
    cell.onClick();
    control(*editor, input == 2 ? "Record audio" : "Record MIDI").onClick();
    if (input == 3)
        control<juce::ComboBox>(*editor, "Input").setSelectedId(2, juce::sendNotificationSync);
    control<juce::ComboBox>(*editor, "Length").setSelectedId(1, juce::sendNotificationSync);
    control(*editor, "Arm").onClick();
    CHECK_FALSE(test::byId(*editor, "Arm"));
    juce::AudioBuffer<float> audio(2, 256);
    audio.clear();
    juce::MidiBuffer midi;
    p.processBlock(audio, midi);
    CHECK(p.capture.state() == State::waiting);
    CHECK(cell.getButtonText() == "Armed");
    CHECK(cell.isEnabled());
    CHECK_FALSE(test::byId(*editor, "Mix")->isEnabled());
    head.info.setIsPlaying(true);
    if (!silent)
        audio.setSample(0, 50, .5f);
    if (input != 2)
        midi.addEvent(juce::MidiMessage::noteOn(3, 64, juce::uint8(100)), 100);
    if (input == 3)
        midi.addEvent(juce::MidiMessage::noteOn(10, 36, juce::uint8(88)), 125);
    for (int i = 0; i < 96000; i += 256) {
        head.info.setPpqPosition(8. + i / 24000.);
        p.processBlock(audio, midi);
    }
    REQUIRE(p.capture.state() == State::ready);
    auto end = juce::Time::getMillisecondCounterHiRes() / 1000. + 1.0;
    while (p.capture.state() == State::ready && juce::Time::getMillisecondCounterHiRes() / 1000. < end)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    REQUIRE(p.capture.state() == State::idle);
    CHECK(test::byId(*editor, "Mix")->isEnabled());
    auto captured = p.book.get();
    if (silent) {
        CHECK(cell.getButtonText() == "+  Source");
        CHECK(captured == s);
        CHECK_FALSE(p.book.canUndo());
        return;
    }
    CHECK(cell.getButtonText() == (input == 2 ? "Stereo" : "MIDI"));
    CHECK(captured.focus == 3);
    CHECK(captured.lane().pick == s.lane().pick);
    CHECK(captured.lane().at(1 - s.lane().pick) == s.lane().at(1 - s.lane().pick));
    CHECK(captured.grid == Grid{120, 4, 4});
    auto clip = captured.lane().selected();
    REQUIRE(clip);
    CHECK(roll->clip == clip);
    CHECK(clip->bars == 1);
    if (input == 2) {
        REQUIRE(clip->audio.size() == 96000);
        CHECK(clip->audio[50] == .5f);
    } else {
        CHECK(clip->notes == std::vector<Note>{{4, 64, 3836, 100}});
        if (input == 3) {
            REQUIRE(captured.lanes[0].a);
            CHECK(captured.lanes[0].a->notes == std::vector<Note>{{5, 36, 3835, 88}});
            CHECK(captured.lanes[1] == s.lanes[1]);
        }
    }
    p.book.undo();
    CHECK(p.book.get() == s);
    p.setPlayHead(nullptr);
}

TEST_CASE("Pitch wheels follow incoming channels on a single or multi-track recording", "[wheel-in]") {
    for (bool multi : {false, true}) {
        Capture capture;
        std::array<int, maxLanes> channels{};
        if (multi) {
            channels[0] = 7;
            channels[1] = 1;
        }
        capture.arm(1, false, 48000, channels);
        REQUIRE(capture.begin({true, 120, 0, 0, 4, 4}, 96000, 48000));
        capture.midi(0, 0x96, 42, 100);
        capture.midi(50, 0xe6, 5, 95);
        if (multi) {
            capture.midi(75, 0x90, 60, 64);
            capture.midi(100, 0xe0, 24, 51);
        }
        capture.midi(400, 0xe6, 0, 64);
        capture.end();
        if (multi) {
            auto band = capture.takeBand();
            CHECK(band[0].bends == std::vector<Bend>{{2, 12165}, {16, 8192}});
            REQUIRE_FALSE(band[1].bends.empty());
            CHECK(band[1].bends.front() == Bend{4, 6552});
        } else
            CHECK(capture.take().bends == std::vector<Bend>{{2, 12165}, {16, 8192}});
    }
}

TEST_CASE("The armed destination pulses, streams only the recorded part and cancels without changing the song",
          "[welcome][stream]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto song = exampleSong();
    song.focus = 2;
    song.lane().pick = 1;
    song.lane().b.reset();
    Session s(song);
    auto& ed = *s.window;
    bool audio = true;
    SECTION("stereo") {}
    SECTION("MIDI") { audio = false; }
    auto& arm = control(ed, "3 B");
    arm.onClick();
    control(ed, audio ? "Record audio" : "Record MIDI").onClick();
    control<juce::ComboBox>(ed, "Length").setSelectedId(1, juce::sendNotificationSync);
    control(ed, "Arm").onClick();
    REQUIRE(arm.getButtonText() == "Armed");
    picture(ed, "armed");
    // The cell's pulse, drawn over it by the editor beside its state.
    auto shade = [&] {
        const auto at = test::drawn(ed, arm).getTopLeft() + juce::Point<int>{23, 10};
        return ed.createComponentSnapshot({at.x, at.y, 1, 1}).getPixelAt(0, 0).getRed();
    };
    auto amber = shade();
    untilUI([&] { return std::abs(int(shade()) - amber) > 26; });
    s.play(0, 113, audio, !audio);
    untilUI([&] { return arm.getButtonText() == "REC"; });
    auto red = shade();
    untilUI([&] { return std::abs(int(shade()) - red) > 15; });
    picture(ed, audio ? "audio-stream" : "midi-stream");
    auto image = ed.createComponentSnapshot(ed.getLocalBounds());
    auto rect = test::byId(ed, "3 B")->getBoundsInParent().reduced(7, 3).withTrimmedTop(17);
    auto pixels = [&](int lo, int hi) {
        int count = 0;
        for (int x = lo; x < hi; ++x)
            for (int y = rect.getY(); y < rect.getBottom(); ++y) {
                auto c = image.getPixelAt(rect.getX() + x, y);
                count += c.getRed() > 155 && c.getRed() > c.getGreen() + 35;
            }
        return count;
    };
    CHECK(pixels(0, 70) > 25);
    CHECK(pixels(95, 132) == 0);
    CHECK(s.p.book.get() == song);
    arm.onClick();
    untilUI([&] { return arm.getButtonText() == "+  Landing"; });
    CHECK(s.p.book.get() == song);
    CHECK_FALSE(s.p.book.canUndo());
}

TEST_CASE("An empty cell offers the first screen's three ways in, and what each brings in fills that cell",
          "[welcome][ways-in]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s;
    auto& ed = *s.window;
    auto& start = control<juce::Component>(ed, "First phrase");
    auto armed = [&] {
        Capture::Trace t;
        s.p.capture.trace(t);
        return std::tuple{t.bars, t.audio, s.p.capture.multichannel()};
    };
    auto escape = [&] {
        REQUIRE(s.p.capture.state() == State::waiting);
        CHECK(ed.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
        untilUI([&] { return s.p.capture.state() == State::idle; });
    };
    std::vector<decltype(armed())> first, cell;
    for (auto* way : {"Record audio", "Record MIDI"}) {
        control(start, way).onClick();
        control<juce::ComboBox>(start, "Length").setSelectedId(2, juce::sendNotificationSync);
        control(start, "Arm phrase").onClick();
        first.push_back(armed());
        escape();
    }
    control(start, "Import file").onClick();
    CHECK(control(start, "Arm phrase").getButtonText() == "Choose file");
    control(start, "Skip to editor").onClick();
    const auto empty = s.p.book.get();
    auto& target = control<juce::TextButton>(ed, "2 B");
    CHECK(target.getButtonText() == "+  Landing");
    for (auto* way : {"Record audio", "Record MIDI"}) {
        target.onClick();
        auto& choice = control(ed, way);
        auto& ways = *choice.getParentComponent();
        CHECK(ways.getTitle() == "Ways in");
        CHECK(drawn(ed, ways).getY() > drawn(ed, target).getBottom());
        choice.onClick();
        CHECK(test::byId(ed, "Input")->isVisible() == (juce::String(way) == "Record MIDI"));
        control<juce::ComboBox>(ed, "Length").setSelectedId(2, juce::sendNotificationSync);
        auto& arm = control(ed, "Arm");
        CHECK(arm.getButtonText() == "Arm 2 bars");
        arm.onClick();
        CHECK_FALSE(test::byId(ed, "Arm"));
        CHECK(s.p.captureLane == 1);
        CHECK(s.p.captureSlot == 1);
        CHECK(target.getButtonText() == "Armed");
        cell.push_back(armed());
        target.onClick();
        untilUI([&] { return s.p.capture.state() == State::idle; });
    }
    CHECK(cell == first);
    auto picked = empty;
    picked.focus = 1;
    picked.lanes[1].pick = 1;
    CHECK(s.p.book.get() == picked);
    target.onClick();
    control(ed, "Import file").onClick();
    CHECK(control(ed, "Arm").getButtonText() == "Choose file");
    // A file dragged in while the choices are open closes them, as no drop reaches the editor under a modal box, and
    // lands on the cell they were for.
    Clip phrase{empty.grid, 1, {{0, 64, 400, 90}, {1920, 67, 400, 80}}};
    juce::TemporaryFile file(".mid");
    const auto bytes = midiFile(phrase, 2, 2);
    REQUIRE(file.getFile().replaceWithData(bytes.data(), bytes.size()));
    auto& drag = dynamic_cast<juce::FileDragAndDropTarget&>(ed);
    const juce::StringArray dragged{file.getFile().getFullPathName()};
    drag.fileDragEnter(dragged, 4, 4);
    CHECK_FALSE(test::byId(ed, "Arm"));
    CHECK(s.p.book.get() == picked);
    drag.filesDropped(dragged, 4, 4);
    auto filled = s.p.book.get();
    CHECK(filled.focus == 1);
    REQUIRE(filled.lanes[1].b);
    CHECK(filled.lanes[1].b->notes.size() == 2);
    CHECK_FALSE(filled.lanes[1].a);
    CHECK_FALSE(filled.lanes[0].b);
    s.p.book.undo();
    CHECK(s.p.book.get() == picked);
}

TEST_CASE("Screenshots: an empty cell's ways in, armed and recording", "[.shots]") {
    Shots s("cell-recording");
    Transport head;
    head.info.setBpm(120.);
    head.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
    head.info.setIsPlaying(false);
    s.processor.setPlayHead(&head);
    auto song = exampleSong();
    song.lanes[1].a.reset();
    auto open = [&] {
        s.processor.book.restore(song);
        s.editor.reset(s.processor.createEditor());
    };
    open();
    auto play = [&](int begin, int end) {
        juce::AudioBuffer<float> audio(2, 256);
        head.info.setIsPlaying(true);
        for (int i = begin; i < end; ++i) {
            const double ppq = 8. + i * 256 / 24000.;
            head.info.setPpqPosition(ppq);
            head.info.setPpqPositionOfLastBarStart(std::floor(ppq / 4) * 4);
            juce::MidiBuffer midi;
            if (i % 24 == 0)
                midi.addEvent(juce::MidiMessage::noteOn(1, 40 + i / 24 % 12, juce::uint8(96)), 0);
            if (i % 24 == 12)
                midi.addEvent(juce::MidiMessage::noteOff(1, 40 + i / 24 % 12), 0);
            audio.clear();
            s.processor.processBlock(audio, midi);
        }
    };
    for (auto size : {juce::Point<int>{}, juce::Point<int>{834, 574}}) {
        if (size.x)
            s.editor->setSize(size.x, size.y);
        const juce::String at = size.x ? " small" : "";
        s.click("2 A");
        s.shot("ways in" + at);
        s.click("Record MIDI");
        dynamic_cast<juce::ComboBox&>(*s.find("Length")).setSelectedId(2, juce::sendNotificationSync);
        s.click("Arm");
        play(0, 1);
        s.shot("armed cell" + at);
        play(1, 150);
        s.shot("recording cell" + at);
        s.click("2 A");
        head.info.setIsPlaying(false);
        play(150, 151);
        s.settle(200);
        open();
    }
    s.processor.setPlayHead(nullptr);
}

TEST_CASE("Screenshots: the app's empty cell keeps the click and count-in with recording", "[.shots]") {
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    Shots s("app-cell");
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    for (auto size : {juce::Point<int>{}, juce::Point<int>{834, 574}}) {
        if (size.x)
            s.editor->setSize(size.x, size.y);
        const juce::String at = size.x ? " small" : "";
        s.click("Skip to editor", s.find("First phrase"));
        s.click("1 B");
        s.click("Record MIDI");
        s.shot("ways in" + at);
        s.click("New");
    }
}

TEST_CASE("Record and review a first phrase before committing to a part or sending anything", "[welcome][phrase]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s;
    auto& ed = *s.window;
    auto& guide = control<juce::Component>(ed, "First phrase");
    bool audio = true;
    SECTION("audio enters the discovery and transcription workflow") {}
    SECTION("MIDI enters composition with velocity, wheel data and the measured voicing") { audio = false; }
    control(guide, audio ? "Record audio" : "Record MIDI").onClick();
    control<juce::ComboBox>(guide, "Length").setSelectedId(1, juce::sendNotificationSync);
    if (!audio)
        control<juce::ComboBox>(guide, "Source bend").setSelectedId(12, juce::sendNotificationSync);
    auto& arm = control(guide, "Arm phrase");
    REQUIRE(arm.onClick);
    arm.onClick();
    REQUIRE(s.p.capture.state() == State::waiting);
    picture(ed, "welcome-armed");
    s.play(0, 110, audio, !audio);
    untilUI([&] { return arm.getButtonText().startsWith("REC"); });
    picture(ed, audio ? "welcome-recording" : "welcome-notes");
    s.play(110, 200, audio, !audio);
    untilUI([&] { return s.p.capture.state() == State::idle; });
    REQUIRE_FALSE(s.p.account->status().connected());
    REQUIRE(guide.isVisible());
    auto song = s.p.book.get();
    REQUIRE(song.count() == 1);
    REQUIRE(song.lane().a);
    REQUIRE(song.lane().a->bars == 1);
    auto& play = control(guide, "Play phrase");
    play.onClick();
    s.play(200, 225, false, false);
    REQUIRE(s.p.preview.position.load() > 0);
    play.onClick();
    picture(ed, audio ? "welcome-stereo" : "welcome-midi");
    if (audio) {
        CHECK(song.lane().a->right.size() == 96000);
        control(guide, "Identify parts").onClick();
        auto& dialog = control<juce::Component>(ed, "Panel");
        control(control<juce::Component>(dialog, "Account"), "Cancel").onClick();
        CHECK(s.p.book.get() == song);
    } else {
        CHECK(song.lane().voice == Voice::mono);
        CHECK(song.lane().a->notes.size() == 8);
        CHECK(song.lane().a->notes[0].velocity == 58);
        CHECK(song.lane().a->bendRange == 12);
        CHECK(song.lane().a->bends.size() == 8);
    }
    control<juce::TextEditor>(guide, "Part name").setText("Electric piano", false);
    control(guide, "Use phrase").onClick();
    CHECK_FALSE(guide.isVisible());
    auto result = s.p.book.get();
    REQUIRE(result.lane().a == song.lane().a);
    CHECK(result.mode == (audio ? Mode::transcribe : Mode::continuation));
    CHECK(result.lane().name == "Electric piano");
    CHECK(proposal(result, false).body.find("Electric piano") != std::string::npos);
    CHECK(control(ed, "Generate").getButtonText().startsWith(audio ? "Transcribe" : "Continue"));
}

TEST_CASE("The chooser proves audio and MIDI are reaching this instance before arming; silence keeps the project empty",
          "[welcome][meter]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s;
    auto& ed = *s.window;
    auto& guide = control<juce::Component>(ed, "First phrase");
    // Reading a peak consumes it. Drive one editor frame at a time so a second refresh cannot erase the first.
    auto& refresh = dynamic_cast<juce::Timer&>(ed);
    untilUI([&] {
        const auto account = s.p.account->status();
        return account.state == Account::State::none && !account.busy;
    });
    refresh.timerCallback();
    s.play(0, 5, true, false);
    refresh.timerCallback();
    REQUIRE(guide.getDescription().contains("dBFS"));
    picture(ed, "welcome-signal");
    s.play(5, 10, false, false);
    refresh.timerCallback();
    CHECK(guide.getDescription() == "Waiting for audio");
    CHECK(s.p.capture.state() == State::idle);
    control(guide, "Record MIDI").onClick();
    s.play(25, 26, false, true);
    refresh.timerCallback();
    REQUIRE(guide.getDescription().contains("Velocity 80"));
    picture(ed, "welcome-midi-in");
    CHECK(s.p.book.get() == Song{});
    control(guide, "Record audio").onClick();
    control<juce::ComboBox>(guide, "Length").setSelectedId(1, juce::sendNotificationSync);
    control(guide, "Arm phrase").onClick();
    s.play(200, 250, false, false);
    untilUI([&] { return guide.getDescription().contains("No audio yet"); });
    picture(ed, "welcome-no-input");
    s.play(250, 400, false, false);
    untilUI([&] { return s.p.capture.state() == State::idle; });
    CHECK(guide.getDescription().contains("No audio reached"));
    CHECK(guide.isVisible());
    CHECK_FALSE(s.p.book.canUndo());
    picture(ed, "welcome-silent");
}

TEST_CASE("An in-progress capture survives editor dismissal and cancelling stays cancelled across reopen",
          "[welcome][reopen]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s;
    auto& guide = control<juce::Component>(*s.window, "First phrase");
    control(guide, "Record MIDI").onClick();
    control<juce::ComboBox>(guide, "Length").setSelectedId(1, juce::sendNotificationSync);
    control<juce::ComboBox>(guide, "Source bend").setSelectedId(12, juce::sendNotificationSync);
    control(guide, "Arm phrase").onClick();
    s.play(0, 55, false, true);
    s.open();
    auto& again = control<juce::Component>(*s.window, "First phrase");
    CHECK(dynamic_cast<juce::Button*>(test::byId(again, "Record MIDI"))->getToggleState());
    CHECK(dynamic_cast<juce::ComboBox*>(test::byId(again, "Length"))->getSelectedId() == 1);
    CHECK(dynamic_cast<juce::ComboBox*>(test::byId(again, "Source bend"))->getSelectedId() == 12);
    control(again, "Arm phrase").onClick();
    s.open();
    s.play(55, 200, false, true);
    untilUI([&] { return s.p.capture.state() == State::idle; });
    CHECK(s.p.book.get() == Song{});
    CHECK_FALSE(s.p.book.canUndo());
}

TEST_CASE("Cancelling from a waiting state resets the recording signal and tooltip", "[welcome][reopen]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s;
    auto& guide = control<juce::Component>(*s.window, "First phrase");
    auto& arm = control(guide, "Arm phrase");
    auto colour = arm.findColour(juce::TextButton::buttonColourId);
    arm.onClick();
    CHECK(arm.findColour(juce::TextButton::buttonColourId) != colour);
    auto shade = [&] { return arm.createComponentSnapshot(arm.getLocalBounds()).getPixelAt(12, 12).getRed(); };
    auto amber = shade();
    untilUI([&] { return std::abs(int(shade()) - amber) > 26; });
    s.play(50, 51, false, false);
    untilUI([&] { return guide.getDescription().contains("Starts in 3 beats"); });
    picture(*s.window, "welcome-countdown");
    arm.onClick();
    untilUI([&] { return s.p.capture.state() == State::idle; });
    CHECK(arm.findColour(juce::TextButton::buttonColourId) == colour);
    CHECK_FALSE(arm.getTooltip().contains("Cancel"));
}

TEST_CASE("Recall from the host cannot redirect a recording or publish a stale phrase", "[welcome][recall]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s;
    auto& guide = control<juce::Component>(*s.window, "First phrase");
    control<juce::ComboBox>(guide, "Length").setSelectedId(1, juce::sendNotificationSync);
    control(guide, "Arm phrase").onClick();
    s.play(0, 40, true, false);
    auto state = saveSong(exampleSong());
    s.p.setStateInformation(state.data(), int(state.size()));
    s.play(40, 200, true, false);
    untilUI([&] { return s.p.capture.state() == State::idle; });
    const bool unchanged = saveSong(s.p.book.get()) == state;
    CHECK(unchanged);
    CHECK_FALSE(guide.isVisible());
    CHECK_FALSE(s.p.book.canUndo());
}

TEST_CASE("A musician can correct channel ten percussion detection before preview and export", "[welcome][voice]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s;
    bool kit = true;
    SECTION("Assign drums") {}
    SECTION("Melodic instrument on channel ten") { kit = false; }
    auto& ed = *s.window;
    juce::TemporaryFile midi(".mid");
    Clip c{{120, 4, 4}, 1, {{12, 40, 64, 87}}};
    auto bytes = midiFile(c, kit ? 1 : 10);
    REQUIRE(midi.getFile().replaceWithData(bytes.data(), bytes.size()));
    dynamic_cast<juce::FileDragAndDropTarget&>(ed).filesDropped({midi.getFile().getFullPathName()}, 0, 0);
    auto& guide = control<juce::Component>(ed, "First phrase");
    control<juce::ComboBox>(guide, "Voicing").setSelectedId(kit ? 3 : 2, juce::sendNotificationSync);
    control(guide, "Use phrase").onClick();
    auto song = s.p.book.get();
    CHECK(song.lane().a->drums == kit);
    CHECK((song.lane().channel == 10) == kit);
    CHECK(readMidi(bandMidi(song), {}).drums == kit);
    c.drums = kit;
    CHECK_NOTHROW(joined({song.lane().a.get(), &c}));
}

TEST_CASE("Escape cancels a take in the arranger and the host keeps Space during review", "[welcome][keys]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s;
    auto& ed = *s.window;
    auto& guide = control<juce::Component>(ed, "First phrase");
    auto space = juce::KeyPress(juce::KeyPress::spaceKey);
    CHECK_FALSE(ed.keyPressed(space));
    control<juce::ComboBox>(guide, "Length").setSelectedId(1, juce::sendNotificationSync);
    control(guide, "Arm phrase").onClick();
    s.play(0, 200, true, false);
    untilUI([&] { return s.p.capture.state() == State::idle; });
    CHECK_FALSE(ed.keyPressed(space));
    control(guide, "Play phrase").onClick();
    s.play(200, 204, false, false);
    CHECK(s.p.preview.position.load() > 0);
    control(guide, "Use phrase").onClick();
    control(ed, "1 B").onClick();
    auto song = s.p.book.get();
    control(ed, "Arm").onClick();
    REQUIRE(s.p.capture.state() == State::waiting);
    CHECK(ed.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK(s.p.capture.state() == State::idle);
    CHECK(s.p.book.get() == song);
}

TEST_CASE("Standalone click follows the count into the take without printing to input or MIDI", "[click]") {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    Session s;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    s.p.setPlayHead(nullptr);
    auto& ed = *s.window;
    auto& start = control<juce::Component>(ed, "First phrase");
    control(start, "Record audio").onClick();
    auto& click = control<juce::ComboBox>(start, "Click");
    auto& count = control<juce::ComboBox>(start, "Count-in");
    CHECK(click.getText() == "Click off");
    CHECK(count.getText() == "Count 1 bar");
    int bars = 2;
    bool countOnly = false;
    SECTION("Two bars then record") {}
    SECTION("Count only") {
        countOnly = true;
        bars = 1;
    }
    SECTION("Start now") { bars = 0; }
    count.setSelectedId(bars + 1, juce::sendNotificationSync);
    click.setSelectedId(countOnly ? 2 : 4, juce::sendNotificationSync);
    control<juce::ComboBox>(start, "Length").setSelectedId(1, juce::sendNotificationSync);
    control<juce::TextEditor>(start, "File meter").setText("5/8", false);
    control<juce::TextEditor>(start, "File tempo").setText("137.3", false);
    if (bars == 2)
        picture(ed, "click-setup");
    control(start, "Arm phrase").onClick();
    CHECK_FALSE(count.isEnabled());
    CHECK(click.isEnabled());
    const double beat = 48000. * 30. / 137.3;
    const int first = int(std::round(beat * 5 * bars)), last = int(std::round(beat * 5 * (bars + 1)));
    std::vector<float> out;
    bool quietMidi = true, stereo = true;
    juce::MidiBuffer midi;
    while (int(out.size()) < last + 8192) {
        int n = out.size() % 1151 ? 1024 : 127;
        juce::AudioBuffer<float> buf(2, n);
        std::fill_n(buf.getWritePointer(0), n, .25f);
        std::fill_n(buf.getWritePointer(1), n, -.125f);
        s.p.processBlock(buf, midi);
        quietMidi &= midi.isEmpty();
        stereo &= std::equal(buf.getReadPointer(0), buf.getReadPointer(0) + n, buf.getReadPointer(1));
        if (bars == 2 && double(out.size()) < 3 * beat && double(out.size() + size_t(n)) >= 3 * beat) {
            untilUI([&] { return start.getDescription().contains("7 beats"); });
            picture(ed, "click-count");
        }
        out.insert(out.end(), buf.getReadPointer(0), buf.getReadPointer(0) + n);
    }
    CHECK(quietMidi);
    CHECK(stereo);
    int heard = countOnly ? bars * 5 : (bars + 1) * 5;
    for (int i = 0; i < heard; ++i) {
        int pos = int(std::round(i * beat));
        INFO(i);
        CHECK(out[size_t(pos + 1)] != 0);
        CHECK(std::equal(out.begin() + pos, out.begin() + pos + 1800, out.begin() + int(std::round((i % 5) * beat))));
        if (i % 5)
            CHECK(out[size_t(pos + 1)] != out[1]);
        CHECK(std::all_of(out.begin() + pos + 1800, out.begin() + int(std::round((i + 1) * beat)),
                          [](float x) { return x == 0; }));
    }
    CHECK(std::all_of(out.begin() + (countOnly ? first : last), out.end(), [](float x) { return x == 0; }));
    if (bars == 2)
        REQUIRE(hba::core::writeWavFloat("click-5-8.wav", out, 1, 48000));
    REQUIRE(s.p.capture.state() == State::ready);
    untilUI([&] { return s.p.capture.state() == State::idle; });
    auto clip = s.p.book.get().lane().a;
    REQUIRE(clip);
    CHECK(clip->audio == std::vector<float>(size_t(last - first), .25f));
    CHECK(clip->right == std::vector<float>(size_t(last - first), -.125f));
    control(start, "Use phrase").onClick();
    control(ed, "1 B").onClick();
    CHECK(control<juce::ComboBox>(ed, "Click").getSelectedId() == (countOnly ? 2 : 4));
    CHECK(control<juce::ComboBox>(ed, "Count-in").getSelectedId() == bars + 1);
    if (bars == 2)
        picture(ed, "click-editor");
}

TEST_CASE("Only the app remembers metronome preferences, independently of music and host state", "[click]") {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    Session s;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    auto& ed = *s.window;
    auto& start = control<juce::Component>(ed, "First phrase");
    control(start, "Record MIDI").onClick();
    auto& click = control<juce::ComboBox>(start, "Click");
    auto& lead = control<juce::ComboBox>(start, "Count-in");
    auto& tempo = control<juce::TextEditor>(start, "File tempo");
    auto tabs = juce::KeyboardFocusTraverser{}.getAllComponents(tempo.findKeyboardFocusContainer());
    CHECK(std::find(tabs.begin(), tabs.end(), &lead) != tabs.end());
    CHECK(std::find(tabs.begin(), tabs.end(), &click) != tabs.end());
    click.setSelectedId(2, juce::sendNotificationSync);
    CHECK_FALSE(lead.isItemEnabled(1));
    click.setSelectedId(3, juce::sendNotificationSync);
    lead.setSelectedId(3, juce::sendNotificationSync);
    CHECK(s.p.book.get() == Song{});
    juce::MemoryBlock saved;
    s.p.getStateInformation(saved);
    click.setSelectedId(1, juce::sendNotificationSync);
    lead.setSelectedId(1, juce::sendNotificationSync);
    CHECK_FALSE(click.isItemEnabled(2));
    s.p.setStateInformation(saved.getData(), int(saved.getSize()));
    untilUI([&] { return lead.getSelectedId() == 3 && click.getSelectedId() == 3; });
    s.open();
    control(control<juce::Component>(*s.window, "First phrase"), "Record MIDI").onClick();
    CHECK(control<juce::ComboBox>(control<juce::Component>(*s.window, "First phrase"), "Click").getSelectedId() == 3);
    CHECK(control<juce::ComboBox>(control<juce::Component>(*s.window, "First phrase"), "Count-in").getSelectedId() ==
          3);
    Session host;
    host.p.setStateInformation(saved.getData(), int(saved.getSize()));
    CHECK_FALSE(test::byId(*host.window, "Click"));
    CHECK_FALSE(test::byId(*host.window, "Count-in"));
    host.p.click.settings = {ClickSettings::on, 2};
    host.p.capture.arm(1, false, 48000);
    host.play(0, 1, false, true);
    CHECK(host.buffer.getMagnitude(0, 480) == 0);
    juce::MemoryBlock hostState;
    host.p.getStateInformation(hostState);
    auto project = saveSong(Song{});
    CHECK(hostState == juce::MemoryBlock(project.data(), project.size()));
}

TEST_CASE("A standalone metronome follows preview seek and loop, stops cleanly and never doubles MIDI out", "[click]") {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    Processor p;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    p.prepareToPlay(48000, 512);
    juce::MidiBuffer midi;
    auto render = [&](int n) {
        juce::AudioBuffer<float> buf(1, n);
        buf.clear();
        midi.clear();
        p.processBlock(buf, midi);
        return std::vector<float>(buf.getReadPointer(0), buf.getReadPointer(0) + n);
    };
    Clip empty{{120, 3, 8}, 1};
    p.click.settings = {ClickSettings::on, 1};
    p.preview.looping = true;
    p.preview.start(empty, 48000);
    auto first = render(36000);
    REQUIRE(first[1] != 0);
    CHECK(first[12001] != first[1]);
    CHECK(first[12001] == first[24001]);
    CHECK(render(36000) == first);
    p.preview.start(Timeline{{std::make_shared<Clip>(empty), 0, 0, 0}}, 48000, 959);
    auto seek = render(50);
    CHECK(seek[26] == first[12001]);
    CHECK(std::all_of(seek.begin(), seek.begin() + 25, [](float x) { return x == 0; }));
    p.preview.stop();
    CHECK(render(256) == std::vector<float>(256));
    p.click.settings = {ClickSettings::soft, 1};
    p.preview.start(empty, 48000);
    auto soft = render(36000);
    CHECK(soft[1] == .4f * first[1]);
    p.click.settings = {ClickSettings::count, 1};
    CHECK(render(36000) == std::vector<float>(36000));
    Song song;
    song.grid = empty.grid;
    empty.notes = {{0, 48, 240, 100}, {480, 49, 240, 100}, {960, 50, 240, 100}};
    song.lane().a = std::make_shared<Clip>(empty);
    song.send = Send::focus;
    p.syncOutput(song);
    p.click.settings = {ClickSettings::on, 1};
    CHECK(render(36000) == first);
    p.preview.stop();
    CHECK(render(36000) == first);
    CHECK(midi.getNumEvents() == 6);
    int note = 0;
    for (auto event : midi)
        if (event.getMessage().isNoteOn())
            CHECK(event.samplePosition == 12000 * note++);
    CHECK(note == 3);
    song.send = Send::off;
    p.syncOutput(song);
    CHECK(render(256) == std::vector<float>(256));
    p.capture.arm(1, false, 48000, {}, Grid{120, 4, 4});
    CHECK(render(100)[1] == first[1]);
    REQUIRE(p.capture.reset());
    CHECK(render(512) == std::vector<float>(512));
}

TEST_CASE("Metronome leaves headroom on a full standalone preview", "[click]") {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    Processor p;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    p.prepareToPlay(48000, 256);
    Clip stem{{120, 4, 4}, 1, {}, std::vector<float>(96000, 1.f), 48000};
    stem.right.assign(96000, -1.f);
    Timeline full(maxLanes, {std::make_shared<Clip>(stem), 0, 0, 0});
    p.preview.start(full, 48000);
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    buf.clear();
    p.processBlock(buf, midi);
    CHECK(std::abs(buf.getSample(0, 67) - 8.8f / 9.8f) < 1e-5f);
    p.click.settings = {ClickSettings::on, 1};
    p.preview.start(full, 48000);
    p.processBlock(buf, midi);
    CHECK(buf.getMagnitude(0, 256) <= 1.f);
    CHECK(buf.getSample(0, 67) != buf.getSample(0, 0));
}

TEST_CASE("Reopening during count-in shows the armed clock and explains a device rate change", "[click]") {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    Session s;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    auto& start = control<juce::Component>(*s.window, "First phrase");
    control(start, "Record MIDI").onClick();
    control<juce::TextEditor>(start, "File tempo").setText("137.3", false);
    control<juce::TextEditor>(start, "File meter").setText("5/8", false);
    control(start, "Arm phrase").onClick();
    s.play(0, 2, false, true);
    s.open();
    auto& reopened = control<juce::Component>(*s.window, "First phrase");
    auto* tempo = dynamic_cast<juce::TextEditor*>(test::byId(reopened, "File tempo"));
    auto* meter = dynamic_cast<juce::TextEditor*>(test::byId(reopened, "File meter"));
    REQUIRE(tempo);
    REQUIRE(meter);
    CHECK(tempo->getText() == "137.3");
    CHECK(meter->getText() == "5/8");
    s.p.prepareToPlay(44100, 480);
    s.play(2, 3, false, true);
    untilUI([&] { return s.p.capture.state() == State::idle; });
    CHECK(s.window->getDescription().contains("device rate"));
}

TEST_CASE("Standalone MIDI and click share rounded beat frames across loops at half-sample boundaries", "[click]") {
    Song song;
    song.grid = {128, 4, 4};
    song.lane().a = std::make_shared<Clip>(
        Clip{song.grid, 1, {{0, 60, 120, 100}, {960, 62, 120, 100}, {1920, 64, 120, 100}, {2880, 65, 120, 100}}});
    for (int rate : {44100, 48000, 96000}) {
        ClickTrack click;
        click.prepare(rate);
        click.settings = {ClickSettings::on, 1};
        for (int frames : {127, 512, 1024}) {
            MidiOut output;
            output.publish(song, Send::focus, true);
            int beat = 0;
            double spacing = rate * 60. / 128;
            std::vector<float> samples;
            std::array<float, 1024> buffer;
            for (int start = 0; start < 32 * spacing; start += frames) {
                BeatWindow window;
                int n = output.render({}, rate, frames, &window);
                buffer.fill(0);
                click.process(window, buffer.data(), nullptr, frames);
                samples.insert(samples.end(), buffer.begin(), buffer.begin() + frames);
                for (int i = 0; i < n; ++i) {
                    if (output.messages[size_t(i)].velocity == 0)
                        continue;
                    CAPTURE(rate, frames, beat);
                    REQUIRE(start + output.messages[size_t(i)].sample == int(std::round(beat * spacing)));
                    ++beat;
                }
            }
            REQUIRE(beat >= 32);
            for (int i = 0; i < 32; ++i) {
                const auto sample = size_t(std::round(i * spacing));
                CHECK(samples[sample] == 0);
                CHECK(samples[sample + 1] != 0);
            }
        }
    }
}

TEST_CASE("A standalone recording publishes an immutable grid while its waveform is read", "[click]") {
    Capture capture;
    Capture::Trace trace;
    Grid grid{137.3, 5, 8};
    capture.arm(2, true, 48000, {}, grid, 0);
    std::atomic<bool> completed{false};
    std::jthread callback([&] {
        float samples[16]{};
        while (capture.begin({}, 16, 48000)) {
            capture.audio(samples, samples);
            capture.end();
        }
        completed = true;
    });
    bool consistent = true;
    do {
        capture.trace(trace);
        consistent &= trace.grid == grid;
    } while (!completed);
    callback.join();
    REQUIRE(capture.state() == State::ready);
    CHECK(consistent);
    CHECK(capture.take().audio.size() == size_t(std::round(10 * 48000. * 30. / 137.3)));
}

TEST_CASE("Standalone counts one bar at the chosen meter and captures without monitoring the microphone",
          "[standalone]") {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    Session s;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    s.p.setPlayHead(nullptr);
    auto& ed = *s.window;
    auto& start = control<juce::Component>(ed, "First phrase");
    bool audio = true;
    SECTION("Audio") {}
    SECTION("MIDI") { audio = false; }
    control(start, audio ? "Record audio" : "Record MIDI").onClick();
    auto& length = control<juce::ComboBox>(start, "Length");
    length.setSelectedId(1, juce::sendNotificationSync);
    auto& meter = control<juce::TextEditor>(start, "File meter");
    meter.setText("3/4", false);
    auto& tempo = control<juce::TextEditor>(start, "File tempo");
    tempo.setText("150", false);
    CHECK_FALSE(length.getBounds().intersects(tempo.getBounds()));
    CHECK_FALSE(tempo.getBounds().intersects(meter.getBounds()));
    picture(ed, audio ? "standalone-input" : "standalone-midi");
    control(start, "Arm phrase").onClick();
    s.play(0, 120, audio, !audio);
    CHECK(s.p.capture.state() == State::waiting);
    s.play(120, 240, audio, !audio);
    CHECK(s.buffer.getMagnitude(0, 480) == 0);
    untilUI([&] { return s.p.capture.state() == State::idle; });
    auto clip = s.p.book.get().lane().a;
    REQUIRE(clip);
    CHECK(clip->grid == Grid{150, 3, 4});
    if (audio)
        CHECK(clip->audio.size() == 57600);
    else {
        REQUIRE(!clip->notes.empty());
        CHECK(clip->notes.front().tick == 125);
        control(start, "Use phrase").onClick();
        auto& out = control<juce::ComboBox>(ed, "MIDI out");
        out.setSelectedId(2, juce::sendNotificationSync);
        juce::MidiBuffer midi;
        for (int i = 0; i < 6; ++i)
            s.p.processBlock(s.buffer, midi);
        REQUIRE(midi.getNumEvents() > 0);
        CHECK((*midi.begin()).samplePosition == 100);
        out.setSelectedId(1, juce::sendNotificationSync);
        s.p.processBlock(s.buffer, midi);
        REQUIRE(midi.getNumEvents() > 0);
        bool noteOff = false, centred = false;
        for (auto event : midi) {
            auto message = event.getMessage();
            CHECK(event.samplePosition == 0);
            noteOff |= message.isNoteOff();
            centred |= message.isPitchWheel() && message.getPitchWheelValue() == 8192;
        }
        CHECK(noteOff);
        CHECK(centred);
        out.setSelectedId(2, juce::sendNotificationSync);
        control<juce::TextEditor>(ed, "Tempo").setText("75");
        untilUI([&] { return s.p.book.get().grid.bpm == 75; });
        for (int i = 0; i < 11; ++i)
            s.p.processBlock(s.buffer, midi);
        REQUIRE(!midi.isEmpty());
        CHECK((*midi.begin()).samplePosition == 200);
        // A recording waits until MIDI out stops sending the parts it plays.
        out.setSelectedId(3, juce::sendNotificationSync);
        control(ed, "Add part").onClick();
        control(ed, "2 A").onClick();
        REQUIRE(s.p.book.get().send == Send::all);
        control(ed, "Arm").onClick();
        CHECK(s.p.capture.state() == State::idle);
        CHECK(ed.getDescription().contains("Switch MIDI out to Off"));
    }
}

TEST_CASE("Standalone keyboard reaches both metronome controls and cancels a count", "[.desktop-keyboard]") {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    Session s;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    auto& ed = *s.window;
    ed.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    ed.toFront(true);
    auto* peer = ed.getPeer();
    REQUIRE(peer);
    auto& start = control<juce::Component>(ed, "First phrase");
    control(start, "Record MIDI").onClick();
    auto& bend = control<juce::ComboBox>(start, "Source bend");
    auto& click = control<juce::ComboBox>(start, "Click");
    auto& lead = control<juce::ComboBox>(start, "Count-in");
    bend.grabKeyboardFocus();
    untilUI([&] { return bend.hasKeyboardFocus(true); });
    auto press = [&](int key) { peer->handleKeyPress(juce::KeyPress(key)); };
    press(juce::KeyPress::tabKey);
    untilUI([&] { return click.hasKeyboardFocus(true); });
    press(juce::KeyPress::downKey);
    untilUI([&] { return s.p.click.settings.load().mode == ClickSettings::count; });
    press(juce::KeyPress::tabKey);
    untilUI([&] { return lead.hasKeyboardFocus(true); });
    press(juce::KeyPress::downKey);
    untilUI([&] { return s.p.click.settings.load().bars == 2; });
    press(juce::KeyPress::tabKey);
    auto& arm = control(start, "Arm phrase");
    untilUI([&] { return arm.hasKeyboardFocus(true); });
    press(juce::KeyPress::returnKey);
    untilUI([&] { return s.p.capture.state() == State::waiting; });
    press(juce::KeyPress::escapeKey);
    untilUI([&] { return s.p.capture.state() == State::idle; });
    ed.removeFromDesktop();
}
