// SPDX-License-Identifier: AGPL-3.0-or-later

#include <hba/core/test/environment.h>
#include <condition_variable>
#include <thread>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include "Capture.h"
#include "Score.h"
#include <nlohmann/json.hpp>
#include "Provider.h"
#include <iostream>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Processor.h"
#include "Account.h"
#include <hba/host/effect_bus_probe.h>
#include <juce_events/juce_events.h>
#include "Roll.h"
#include <hba/core/wav.h>
#include "Compose.h"

using namespace afterbar;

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

using Json = nlohmann::json;

namespace afterbar {
Json output(const Json&);
Clip parseScore(const Json&, Grid, const Plan&, std::string*, bool);
Json partials(const Clip&);
Json drumHits(const Clip&);
} // namespace afterbar

static Clip decode(const std::string& response, Grid grid, const Plan& plan) {
    return parseScore(output(Json::parse(response, nullptr, false)), grid, plan, nullptr, false);
}

struct Ask {
    Mode mode;
    int bars;
    bool drums;
    std::string direction;
    operator Plan() const { return {mode, bars, drums}; }
};

static std::string request(const Clip& a, const Clip& b, const Ask& plan) {
    Song s;
    s.mode = plan.mode;
    s.focus = plan.drums ? 0 : 1;
    s.bars = plan.bars;
    s.brief = plan.direction;
    if (a.bars)
        s.lanes[size_t(a.drums ? 0 : s.focus)].a = std::make_shared<Clip>(a);
    if (b.bars)
        s.lane().b = std::make_shared<Clip>(b);
    return proposal(s, false).body;
}

TEST_CASE("The bridge request labels the music on both sides and demands exactly the gap") {
    const Clip a{{174, 4, 4}, 2, {{0, 36, 48, 99}, {3852, 42, 12, 65}}};
    const Clip b{{174, 4, 4}, 1, {{12, 38, 18, 110}}};
    const Ask plan{Mode::bridge, 4, true, "Half-time break"};
    const auto req = Json::parse(request(a, b, plan));
    CHECK(req.at("model") == "gpt-6.3-astra");
    CHECK(req.at("store") == false);
    auto content = req.at("input").at(0).at("content");
    auto text = content.dump();
    CHECK(text.find("Half-time break") != std::string::npos);
    CHECK(text.find(" A, ") < text.find(" B, "));
    CHECK(text.find("[[0,36,48,99],[12,42,12,65]]") != std::string::npos);
    CHECK(text.find("[[12,38,18,110]]") != std::string::npos);
    CHECK(text.find("384") != std::string::npos);
    const auto& format = req.at("text").at("format");
    CHECK(format.at("strict") == true);
    CHECK(format.at("schema").at("properties").at("parts").at("items").at("properties").at("bars").at("minItems") == 4);
    CHECK(format.at("schema").at("properties").at("parts").at("items").at("properties").at("bars").at("maxItems") == 4);
    CHECK_THROWS(request(a, {}, plan));
}

TEST_CASE("Real audio goes in a user content part, with a WAV header and no disk reference") {
    Clip a{{120, 4, 4}, 1, {}, std::vector<float>(96000, 0.25f), 48000};
    const auto req = Json::parse(request(a, {}, {Mode::transcribe, 1, false, {}}));
    const auto& msg = req.at("input").at(0);
    CHECK(msg.at("role") == "user");
    const auto& part = msg.at("content").at(1);
    CHECK(part.at("type") == "input_audio");
    CHECK(part.at("audio_url").get<std::string>().starts_with("data:audio/wav;base64,UklGR"));
    CHECK_FALSE(part.contains("file_id"));
}

static std::string reply(std::string text) {
    Json value = Json::parse(
        R"({"status":"completed","output":[{"type":"reasoning"},{"type":"message","content":[{"type":"output_text"}]}]})");
    value["output"][1]["content"][0]["text"] = text;
    return value.dump();
}

TEST_CASE("Responses decoding keeps rests and ties across bar lines and rejects unplayable replies") {
    const Plan plan{Mode::part, 2, true};
    const Grid grid{174, 3, 4};
    auto read = [&](std::string text) { return decode(reply(text), grid, plan); };
    auto clip = read(R"({"bars":[[2856,36,48,118],[24,36,24,96]]})");
    REQUIRE(clip.notes.size() == 2);
    CHECK(clip.notes[1] == Note{2904, 36, 24, 96});
    CHECK(clip.drums);
    CHECK(read(R"({"bars":[[],[0,42,8,90]]})").notes[0].tick == 2880);
    for (auto bad : {"invalid", R"({"bars":[[]]})", R"({"bars":[[],[]]})", R"({"bars":[[0,36,12],[]]})",
                     R"({"bars":[[2880,36,12,60],[]]})", R"({"bars":[[0,128,12,60],[]]})",
                     R"({"bars":[[0,60,12,0],[]]})", R"({"bars":[[0.1,60,12,78],[]]})",
                     R"({"bars":[[0,36,48,98,24,36,12,104],[]]})", R"({"bars":[[],[2879,36,2,90]]})"})
        CHECK_THROWS(read(bad));
    CHECK_THROWS(decode(R"({"status":"incomplete","output":[]})", grid, plan));
    CHECK_THROWS(
        decode(R"({"status":"completed","output":[{"type":"message","content":[{"type":"refusal"}]}]})", grid, plan));
}

TEST_CASE("Split mix evidence names each sustained pitch with its place and side", "[partials]") {
    Clip mix{{120, 4, 4}, 1, {}, std::vector<float>(96000), 48000};
    mix.right.resize(96000);
    for (int i = 0; i < 96000; ++i) {
        const bool second = i >= 48000;
        const float tone = float(.4 * std::sin(6.283185307179586 * i * (second ? 329.6276 : 220.) / 48000.));
        (second ? mix.right : mix.audio)[size_t(i)] = tone;
    }
    // Each span is a start tick, an end tick, a pitch and a side from -10 (left) to 10 (right).
    // The measuring window is 240 ticks long here, so the change of note can read that much early or late.
    const auto spans = partials(mix);
    REQUIRE(spans.size() == 2);
    CHECK(spans[0][0] == 0);
    CHECK(std::abs(spans[0][1].get<int>() - 1920) <= 240);
    CHECK(spans[0][2] == 57);
    CHECK(spans[0][3] == -10);
    CHECK(std::abs(spans[1][0].get<int>() - 1920) <= 240);
    CHECK(spans[1][1] == 3840);
    CHECK(spans[1][2] == 64);
    CHECK(spans[1][3] == 10);
}

// A held note, a second note that starts at tick 2880 with no drum beside it, and four 40 ms noise bursts: at
// ticks 480 and 2400, half as loud at 1440, and a fifth as loud at 2550, as an echo of the one before it.
static Clip heldNoteWithBursts() {
    Clip mix{{120, 4, 4}, 1, {}, std::vector<float>(96000), 48000};
    mix.right.resize(96000);
    for (int i = 0; i < 96000; ++i) {
        const float held = float(.3 * std::sin(6.283185307179586 * i * 220. / 48000.));
        const float late = i < 72000 ? 0.f : float(.3 * std::sin(6.283185307179586 * (i - 72000) * 110. / 48000.));
        mix.audio[size_t(i)] = held + late;
        mix.right[size_t(i)] = held - late;
    }
    unsigned seed = 59;
    auto burst = [&](int tick, float level) {
        const int start = tick * 25;
        for (int j = 0; j < 1920; ++j) {
            seed = seed * 1664525u + 1013904223u;
            const float noise = float(double(seed >> 8) / 8388608. - 1.) * level * float(std::exp(-j / 480.));
            mix.audio[size_t(start + j)] += noise;
            mix.right[size_t(start + j)] += noise;
        }
    };
    burst(480, .4f);
    burst(1440, .2f);
    burst(2400, .4f);
    burst(2550, .08f);
    return mix;
}

TEST_CASE("Split mix evidence lists each drum hit with its level, and no note attack", "[hits]") {
    // Each hit is a tick and its level in dB below the loudest.
    const auto list = drumHits(heldNoteWithBursts());
    INFO(list.dump());
    REQUIRE(list.size() == 4);
    const std::array ticks{480, 1440, 2400, 2550}, levels{0, -6, 0, -14};
    for (size_t i = 0; i < 4; ++i) {
        CHECK(std::abs(list[i][0].get<int>() - ticks[i]) <= 4);
        CHECK(std::abs(list[i][1].get<int>() - levels[i]) <= 1);
    }
    // Nothing above 4 kHz can be measured in a recording sampled below 12 kHz.
    const Clip narrow{{120, 4, 4}, 1, {}, std::vector<float>(16000, .1f), 8000};
    CHECK(drumHits(narrow).empty());
    // A loop cut while a note sounds starts at full level. That is no hit.
    Clip cut{{120, 4, 4}, 1, {}, std::vector<float>(96000), 48000};
    for (int i = 0; i < 96000; ++i)
        cut.audio[size_t(i)] = float(.5 * std::cos(6.283185307179586 * i * 220. / 48000.));
    CHECK(drumHits(cut).empty());
}

TEST_CASE("A Split mix request carries the drum hits beside the pitch lines, and no list when there are none") {
    const auto text = [](const Clip& mix) {
        return Json::parse(request(mix, {}, {Mode::extract, 1, false, {}}))["input"][0]["content"].dump();
    };
    const auto mix = heldNoteWithBursts();
    const auto with = text(mix);
    CHECK(with.find("Measured sustained spectral lines") != std::string::npos);
    CHECK(with.find("Measured sharp rises above 4 kHz [absolute tick, dB below the loudest]") != std::string::npos);
    CHECK(with.find(drumHits(mix).dump()) != std::string::npos);
    Clip tone = mix;
    for (int i = 0; i < 96000; ++i)
        tone.audio[size_t(i)] = tone.right[size_t(i)] = float(.3 * std::sin(6.283185307179586 * i * 220. / 48000.));
    const auto without = text(tone);
    CHECK(without.find("Measured sustained spectral lines") != std::string::npos);
    CHECK(without.find("Measured sharp rises") == std::string::npos);
}

TEST_CASE("An empty reply reads the same whatever the status") {
    for (long status : {200L, 401L, 403L, 429L, 500L}) {
        std::string expected;
        try {
            checkResponse(status, 0);
        } catch (const std::exception& e) {
            expected = e.what();
        }
        REQUIRE_FALSE(expected.empty());
        CHECK_THROWS_WITH(responseBody(status, "application/json", ""), expected);
    }
}

TEST_CASE("A cancelled request cannot leave this machine") {
    std::stop_source stop;
    stop.request_stop();
    CHECK_THROWS_WITH(post("test", "{}", stop.get_token()), "Cancelled.");
    CHECK_THROWS_WITH(post("", "{}", {}), "Enter an OpenAI API key.");
}

static Clip readPart(const std::string& response, Grid g, const Ask& plan) {
    auto body = Json::parse(response);
    for (auto& item : body["output"])
        if (item["type"] == "message") {
            auto part = Json::parse(item.at("content").at(0).at("text").get<std::string>()).at("parts").at(0);
            return decode(reply(Json{{"bars", part.at("bars")}}.dump()), g, plan);
        }
    throw std::runtime_error("No message returned");
}

TEST_CASE("Astra writes a drum continuation, a bridge, a new line and transcribes a known recording", "[.live]") {
    const auto key = hba::core::test::environment("OPENAI_API_KEY");
    REQUIRE(key);
    Clip a{
        {120, 4, 4}, 1, {{0, 36, 16, 110}, {48, 42, 8, 80}, {96, 38, 16, 110}, {192, 36, 16, 101}, {288, 38, 12, 114}}};
    a.drums = true;
    Clip b{{120, 4, 4}, 1, {{0, 48, 96, 100}, {96, 52, 96, 100}, {192, 55, 96, 100}, {288, 59, 96, 100}}};
    Clip c{{120, 4, 4}, 1, {{0, 57, 192, 100}, {192, 60, 192, 100}}};
    for (auto* part : {&a, &b, &c})
        for (auto& n : part->notes) {
            n.tick *= 10;
            n.length *= 10;
        }
    Clip wav{{120, 4, 4}, 1, {}, std::vector<float>(96000), 48000};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 18000; ++j)
            wav.audio[size_t(i * 24000 + j)] =
                float(0.45 * std::sin(6.283185307179586 * j * 440.0 / 48000.0) * std::exp(-j / 12000.));
    auto exercise = [&](const char* name, const Clip& from, const Clip& to, const Ask& plan) {
        auto response = post(*key, request(from, to, plan), {});
        auto json = Json::parse(response);
        std::cout << name << " " << json.at("model") << " tokens " << json["usage"]["input_tokens"] << "/"
                  << json["usage"]["output_tokens"] << std::endl;
        const auto clip = readPart(response, from.grid, plan);
        for (auto n : clip.notes)
            std::cout << n.tick << "/" << n.pitch << "/" << n.length << "/" << n.velocity << " ";
        std::cout << std::endl;
        CHECK(clip.bars == plan.bars);
        CHECK_FALSE(clip.notes.empty());
    };
    SECTION("continue") {
        exercise("continue", a, {},
                 {Mode::continuation, 2, true, "Keep the backbeat, break up the kicks and add a short fill."});
    }
    SECTION("bridge") {
        exercise("bridge", b, c, {Mode::bridge, 1, false, "Use a monophonic bass walk to approach the target."});
    }
    SECTION("part") { exercise("part", a, {}, {Mode::part, 1, false, "Syncopated bass in C minor over these drums."}); }
    SECTION("audio") {
        exercise("audio", wav, {},
                 {Mode::transcribe, 1, false, "Estimate the pitch and timing of the individual tones."});
    }
}

TEST_CASE("A DAW can reopen a two-bar 6/8 file including final rest, tempo and channel 10") {
    Clip source{{120, 6, 8}, 2, {{12, 38, 12, 90}, {288, 42, 24, 81}, {312, 42, 13, 110}}};
    source.drums = true;
    auto bytes = midiFile(source);
    juce::MemoryInputStream stream(bytes.data(), bytes.size(), false);
    juce::MidiFile file;
    REQUIRE(file.readFrom(stream));
    CHECK(file.getTimeFormat() == 960);
    CHECK(file.getLastTimestamp() == 5760);
    juce::MidiMessageSequence meter, tempo;
    file.findAllTimeSigEvents(meter);
    file.findAllTempoEvents(tempo);
    REQUIRE(meter.getNumEvents() == 1);
    REQUIRE(tempo.getNumEvents() == 1);
    int num = 0, den = 0;
    meter.getEventPointer(0)->message.getTimeSignatureInfo(num, den);
    CHECK(num == 6);
    CHECK(den == 8);
    CHECK(tempo.getEventPointer(0)->message.getTempoSecondsPerQuarterNote() == 0.5);
    auto restored = readMidi(bytes, Grid{174, 4, 4});
    CHECK(restored.grid == source.grid);
    CHECK(restored.notes == source.notes);
    CHECK(restored.drums);
    CHECK(restored.bars == 2);
}

TEST_CASE("The model sees measured attacks, not a guessed octave or a silent extra note") {
    Clip clip{{120, 4, 4}, 1, {}, std::vector<float>(96000), 48000};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 18000; ++j)
            clip.audio[size_t(i * 24000 + j)] =
                float(0.45 * std::sin(6.283185307179586 * j * 440. / 48000) * std::exp(-j / 12000.));
    const auto text = Json::parse(request(clip, {}, {Mode::transcribe, 1, false, {}}))["input"][0]["content"][0]["text"]
                          .get<std::string>();
    CHECK(text.find("[[0,69],[960,69],[1920,69],[2880,69]]") != std::string::npos);
}

struct Transport : juce::AudioPlayHead {
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    PositionInfo info;
};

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
        CHECK(editor->findChildWithID(id) != nullptr);
}

TEST_CASE("Live editor composes a four-bar bridge and exports it to the DAW", "[.editor-live]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto key = hba::core::test::environment("OPENAI_API_KEY");
    REQUIRE(key);
    Processor p;
    p.prepareToPlay(48000, 256);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto click = [&](const char* id) {
        auto* button = dynamic_cast<juce::TextButton*>(editor->findChildWithID(id));
        REQUIRE(button);
        REQUIRE(button->isEnabled());
        button->onClick();
    };
    auto* sheet = editor->findChildWithID("Panel")->findChildWithID("Account");
    auto* secret = dynamic_cast<juce::TextEditor*>(sheet->findChildWithID("API key"));
    REQUIRE(secret);
    REQUIRE(secret->getPasswordCharacter() != 0);
    click("Load example");
    auto demo = p.book.get();
    REQUIRE(demo.lane().a);
    REQUIRE(demo.lane().b);
    REQUIRE(demo.lane().selected());
    click("OpenAI");
    secret->setText(*key, false);
    dynamic_cast<juce::Button*>(sheet->findChildWithID("Keep key"))->setToggleState(false, juce::dontSendNotification);
    dynamic_cast<juce::Button*>(sheet->findChildWithID("Connect"))->onClick();
    click("Bridge");
    click("Generate");
    while (!editor->findChildWithID("OpenAI")->isEnabled())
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

TEST_CASE("An octave correction is one undo step and never mutates the input") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    Song s;
    s.lane().add({{120, 4, 4}, 1, {{0, 81, 72, 100}}}, "Octave");
    s.lane().a = s.lane().selected();
    p.book.restore(s);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* roll = dynamic_cast<Roll*>(editor->findChildWithID("Piano roll"));
    REQUIRE(roll);
    roll->selected = 0;
    CHECK(roll->keyPressed(juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier, 0)));
    CHECK(p.book.get().lane().selected()->notes.front().pitch == 69);
    CHECK(p.book.get().lane().a->notes.front().pitch == 81);
    auto* undo = dynamic_cast<juce::TextButton*>(editor->findChildWithID("Undo"));
    REQUIRE(undo);
    REQUIRE(undo->isEnabled());
    undo->onClick();
    CHECK(p.book.get().lane().selected()->notes.front().pitch == 81);
}

TEST_CASE("Changing modes keeps typed output length separate from transcription length") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    Song s;
    s.lane().a = std::make_shared<Clip>(Clip{{120, 4, 4}, 1, {}, std::vector<float>(96000, 0.5f), 48000});
    p.book.restore(s);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* bars = dynamic_cast<juce::TextEditor*>(editor->findChildWithID("Output bars"));
    REQUIRE(bars);
    bars->setText("8", false);
    dynamic_cast<juce::TextButton*>(editor->findChildWithID("Transcribe"))->onClick();
    CHECK(bars->getText() == "1");
    dynamic_cast<juce::TextButton*>(editor->findChildWithID("Continue"))->onClick();
    CHECK(bars->getText() == "8");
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
    auto* join = dynamic_cast<juce::TextButton*>(editor->findChildWithID("Join"));
    REQUIRE(join);
    REQUIRE(join->isEnabled());
    join->onClick();
    auto data = midiFile(*p.book.get().lane().selected());
    auto full = readMidi(data, {});
    REQUIRE(full.bars == 7);
    CHECK(full.notes ==
          std::vector<Note>{{0, 36, 48, 110}, {7704, 43, 12, 86}, {9168, 40, 48, 102}, {23040, 41, 72, 105}});
    dynamic_cast<juce::TextButton*>(editor->findChildWithID("Undo"))->onClick();
    CHECK(p.book.get().lane().selected()->bars == 4);
}

TEST_CASE("Astra continues two minutes of MIDI and reads a changing pitch from audio", "[.measure]") {
    const auto key = hba::core::test::environment("OPENAI_API_KEY");
    REQUIRE(key);
    SECTION("long MIDI") {
        Clip clip{{174, 4, 4}, 87};
        clip.drums = true;
        for (int i = 0; i < 87; ++i) {
            const int t = i * 3840;
            for (auto n : std::array<Note, 6>{{{0, 36, 14, 110},
                                               {48, 42, 8, 80},
                                               {96, 38, 12, 114},
                                               {168, 42, 12, 79},
                                               {216, 36, 14, 102},
                                               {288, 38, 12, 106}}}) {
                n.tick = n.tick * 10 + t;
                n.length *= 10;
                clip.notes.push_back(n);
            }
            if (i % 4 == 3)
                clip.notes.push_back({t + 3600, 38, 120, 58});
        }
        const Ask plan{Mode::continuation, 4, true, "Keep the DnB groove. End with a one-beat fill."};
        const auto response = post(*key, request(clip, {}, plan), {});
        const auto score = readPart(response, clip.grid, plan);
        std::cout << clip.notes.size() << " in, " << score.notes.size() << " out. "
                  << Json::parse(response)["usage"].dump() << std::endl;
        CHECK(score.bars == 4);
        CHECK(score.drums);
        CHECK(readMidi(midiFile(score), {}).notes == score.notes);
    }
    SECTION("changing pitches") {
        Clip clip{{120, 4, 4}, 1, {}, std::vector<float>(88200), 44100};
        const std::array<int, 4> pitches{57, 60, 64, 69};
        for (int i = 0; i < 4; ++i) {
            double hz = 440. * std::exp2((pitches[size_t(i)] - 69) / 12.);
            for (int j = 0; j < 16538; ++j)
                clip.audio[size_t(i * 22050 + j)] =
                    float(0.45 * std::sin(6.283185307179586 * j * hz / 44100.) * std::exp(-j / 12000.));
        }
        const Ask plan{Mode::transcribe, 1, false, "Transcribe the isolated notes."};
        auto score = readPart(post(*key, request(clip, {}, plan), {}), clip.grid, plan);
        for (auto n : score.notes)
            std::cout << n.tick << "/" << n.pitch << "/" << n.length << "/" << n.velocity << " ";
        std::cout << std::endl;
        REQUIRE(score.notes.size() == 4);
        for (int i = 0; i < 4; ++i) {
            CHECK(score.notes[size_t(i)].pitch == pitches[size_t(i)]);
            CHECK(score.notes[size_t(i)].tick == i * 960);
        }
    }
}

TEST_CASE("Attack positions and periodicity follow the signal inside a partially silent analysis window") {
    for (int rate : {44100, 48000}) {
        Clip clip{{120, 4, 4}, 1, {}, std::vector<float>(size_t(rate * 2)), double(rate)};
        const std::array<int, 4> pitches{57, 60, 64, 69};
        for (int i = 0; i < 4; ++i) {
            double hz = 440. * std::exp2((pitches[size_t(i)] - 69) / 12.);
            for (int j = 0; j < rate * 3 / 8; ++j)
                clip.audio[size_t(i * rate / 2 + j)] =
                    float(0.45 * std::sin(6.283185307179586 * j * hz / rate) * std::exp(-j / 12000.));
        }
        auto msg = Json::parse(request(clip, {}, {Mode::transcribe, 1, false, {}}))["input"][0]["content"][0]["text"]
                       .get<std::string>();
        CHECK(msg.find("[[0,57],[960,60],[1920,64],[2880,69]]") != std::string::npos);
    }
}

TEST_CASE("A drum result must stay on the GM percussion map") {
    const auto phrase = reply(R"({"bars":[[0,32,12,80]]})");
    CHECK_THROWS(decode(phrase, {}, {Mode::part, 1, true}));
    CHECK(decode(phrase, {}, {Mode::part, 1, false}).notes.front().pitch == 32);
}

TEST_CASE("Selecting a WAV loads whole bars only, and a rejected import leaves A intact") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* first = editor->findChildWithID("First phrase");
    REQUIRE(first);
    dynamic_cast<juce::Button*>(first->findChildWithID("Skip to editor"))->onClick();
    auto* drop = dynamic_cast<juce::FileDragAndDropTarget*>(editor.get());
    REQUIRE(drop);
    juce::TemporaryFile tmp(".wav");
    auto path = tmp.getFile().getFullPathName();
    auto wav = waveUrl({{120, 4, 4}, 1, {}, std::vector<float>(96000, 0.25f), 48000});
    juce::MemoryOutputStream bytes;
    REQUIRE(juce::Base64::convertFromBase64(bytes, wav.substr(wav.find(',') + 1)));
    REQUIRE(tmp.getFile().replaceWithData(bytes.getData(), bytes.getDataSize()));
    drop->filesDropped({path}, 0, 0);
    REQUIRE(p.book.get().lane().a);
    auto original = p.book.get().lane().a;
    CHECK(p.book.get().lane().a->bars == 1);
    CHECK(p.book.get().lane().a->audio.size() == 96000);
    dynamic_cast<juce::TextEditor*>(editor->findChildWithID("Tempo"))->setText("174", false);
    drop->filesDropped({path}, 0, 0);
    CHECK(p.book.get().lane().a == original);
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

TEST_CASE("Finding the edited note matches pitch, onset, duration and velocity") {
    const Clip clip{{120, 4, 4}, 1, {{0, 48, 111, 110}, {0, 60, 111, 110}, {115, 60, 111, 110}}};
    const auto begin = clip.notes.begin(), end = clip.notes.end();
    CHECK(clip.findNote({0, 60, 111, 110}) == begin + 1);
    CHECK(clip.findNote({115, 60, 111, 110}) == begin + 2);
    CHECK(clip.findNote({115, 60, 111, 109}) == end);
    CHECK(clip.findNote({115, 60, 110, 110}) == end);
}

TEST_CASE("Fine timing and length edits persist across the editor, including undo and redo") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.book.restore(exampleSong());
    auto selected = [&] { return p.book.get().lane().selected()->notes.front(); };
    auto n = selected();
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
        auto* roll = dynamic_cast<Roll*>(editor->findChildWithID("Piano roll"));
        REQUIRE(roll);
        roll->selected = 0;
        REQUIRE(roll->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
        CHECK(selected().tick == n.tick + 1);
        REQUIRE(roll->keyPressed(juce::KeyPress(juce::KeyPress::leftKey, juce::ModifierKeys::altModifier, 0)));
        CHECK(selected().length == n.length - 1);
    }
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto click = [&](const char* name) {
        auto* b = dynamic_cast<juce::TextButton*>(editor->findChildWithID(name));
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

TEST_CASE("Four WAVs enter the grid atomically, and a band file can be dropped back into the editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* drop = dynamic_cast<juce::FileDragAndDropTarget*>(editor.get());
    REQUIRE(drop);
    juce::StringArray paths;
    juce::TemporaryFile files[4]{juce::TemporaryFile(".wav"), juce::TemporaryFile(".wav"), juce::TemporaryFile(".wav"),
                                 juce::TemporaryFile(".wav")};
    for (int i = 0; i < 4; ++i) {
        auto& file = files[i].getFile();
        auto wav = waveUrl({{120, 4, 4}, 1, {}, std::vector<float>(48000, (i + 1) * .1f), 24000});
        juce::MemoryOutputStream bytes;
        REQUIRE(juce::Base64::convertFromBase64(bytes, wav.substr(wav.find(',') + 1)));
        REQUIRE(file.replaceWithData(bytes.getData(), bytes.getDataSize()));
        paths.add(file.getFullPathName());
    }
    drop->filesDropped(paths, 0, 0);
    auto song = p.book.get();
    for (int i = 0; i < 4; ++i) {
        REQUIRE(song.lanes[size_t(i)].a);
        CHECK(std::abs(song.lanes[size_t(i)].a->audio.front() - .1f * float(i + 1)) < .0001f);
    }
    paths.set(2, "missing.wav");
    drop->filesDropped(paths, 0, 0);
    CHECK(p.book.get() == song);
    juce::TemporaryFile mid(".mid");
    auto band = exampleSong();
    auto midi = bandMidi(band);
    REQUIRE(mid.getFile().replaceWithData(midi.data(), midi.size()));
    drop->filesDropped({mid.getFile().getFullPathName()}, 0, 0);
    for (int i = 0; i < 4; ++i)
        CHECK(p.book.get().lanes[size_t(i)].a->notes == band.lanes[size_t(i)].selected()->notes);
    p.book.undo();
    CHECK(p.book.get() == song);
}

TEST_CASE("At laptop scale all editor controls fit and file drops follow the scaled source cell") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* first = editor->findChildWithID("First phrase");
    REQUIRE(first);
    dynamic_cast<juce::Button*>(first->findChildWithID("Skip to editor"))->onClick();
    editor->setSize(954, 656);
    auto* cell = editor->findChildWithID("4 B");
    REQUIRE(cell);
    for (auto* c : editor->getChildren())
        CHECK(editor->getLocalBounds().expanded(1).contains(c->getBoundsInParent()));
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
    s.lane().pick = 0;
    int input = 2;
    bool silent = false;
    SECTION("Audio to A") {}
    SECTION("Audio to B") { s.lane().pick = 1; }
    SECTION("Silent audio preserves the previous take") { silent = true; }
    SECTION("MIDI to B") {
        s.lane().pick = 1;
        input = 1;
    }
    SECTION("Multichannel MIDI to A") { input = 3; }
    p.book.restore(s);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* source = dynamic_cast<juce::ComboBox*>(editor->findChildWithID("Input"));
    auto* length = dynamic_cast<juce::TextEditor*>(editor->findChildWithID("Capture bars"));
    auto* arm = dynamic_cast<juce::TextButton*>(editor->findChildWithID("Arm"));
    auto* roll = dynamic_cast<Roll*>(editor->findChildWithID("Piano roll"));
    REQUIRE(source);
    REQUIRE(length);
    REQUIRE(arm);
    REQUIRE(roll);
    source->setSelectedId(input, juce::dontSendNotification);
    length->setText("1", false);
    arm->onClick();
    juce::AudioBuffer<float> audio(2, 256);
    audio.clear();
    juce::MidiBuffer midi;
    p.processBlock(audio, midi);
    CHECK(p.capture.state() == State::waiting);
    CHECK(arm->getButtonText() == "Armed");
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
    CHECK(arm->getButtonText() == "Arm");
    CHECK(source->isEnabled());
    auto captured = p.book.get();
    if (silent) {
        CHECK(captured == s);
        CHECK_FALSE(p.book.canUndo());
        return;
    }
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

TEST_CASE("Editor guides an empty bass, rejects MIDI transcription locally and tracks the playing section") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.prepareToPlay(48000, 256);
    auto s = exampleSong();
    s.lanes[1] = Song{}.lanes[1];
    p.book.restore(s);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto button = [&](const char* id) {
        auto* b = dynamic_cast<juce::TextButton*>(editor->findChildWithID(id));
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
    click("Play song");
    auto* roll = dynamic_cast<Roll*>(editor->findChildWithID("Piano roll"));
    REQUIRE(roll);
    std::vector<float> pcm(160000);
    p.preview.mix(pcm.data(), nullptr, int(pcm.size()), 48000);
    auto until = juce::Time::getMillisecondCounterHiRes() / 1000. + 1.;
    while (roll->playhead < 0 && juce::Time::getMillisecondCounterHiRes() / 1000. < until)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    REQUIRE(roll->playhead == p.preview.position);
    CHECK(button("Play song")->getButtonText().contains("Stop"));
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

TEST_CASE("The Arp row creates free takes from the chosen chord clip, supports undo and exports the mix") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.prepareToPlay(48000, 256);
    p.book.restore(exampleSong());
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto click = [&](const char* name) {
        auto* b = dynamic_cast<juce::Button*>(editor->findChildWithID(name));
        REQUIRE(b);
        REQUIRE(b->isEnabled());
        b->onClick();
    };
    click("Add part");
    auto* dialog = editor->findChildWithID("Panel");
    REQUIRE((dialog && dialog->isVisible()));
    auto* source = dynamic_cast<juce::ComboBox*>(dialog->findChildWithID("Arpeggiate"));
    REQUIRE(source);
    source->setSelectedItemIndex(3, juce::sendNotificationSync);
    dynamic_cast<juce::TextEditor*>(dialog->findChildWithID("Part name"))->setText("Arp", false);
    dynamic_cast<juce::Button*>(dialog->findChildWithID("Apply"))->onClick();
    CHECK(p.book.get().focus == 4);
    click("Bounce");
    CHECK(p.book.get().lane().a);
    click("Up");
    click("Undo");
    CHECK(p.book.get().lane().takes.size() == 1);
    click("Redo");
    CHECK(p.book.get().lane().takes.size() == 2);
    click("Play mix");
    CHECK(splitMidi(bandMidi(p.book.get()), {}).size() == 5);
    auto img = editor->createComponentSnapshot(editor->getLocalBounds());
    juce::MemoryOutputStream png;
    REQUIRE(juce::PNGImageFormat().writeImageToStream(img, png));
    REQUIRE(juce::File::getCurrentWorkingDirectory().getChildFile("arp.png").replaceWithData(png.getData(),
                                                                                             png.getDataSize()));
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

TEST_CASE("Account sheet is masked, dismissible, explicit and absent from session state", "[panel]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.prepareToPlay(48000, 256);
    p.book.restore(exampleSong());
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* dialog = editor->findChildWithID("Panel");
    REQUIRE(dialog);
    auto click = [&](juce::Component* parent, const char* id) {
        auto* b = dynamic_cast<juce::Button*>(parent->findChildWithID(id));
        REQUIRE(b);
        REQUIRE(b->isEnabled());
        b->onClick();
    };
    for (int i = 0; i < 100 && p.account->status().state == Account::State::unknown; ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    click(editor.get(), "Generate");
    REQUIRE(dialog->isVisible());
    auto* sheet = dialog->findChildWithID("Account");
    REQUIRE(sheet);
    auto* key = dynamic_cast<juce::TextEditor*>(sheet->findChildWithID("API key"));
    REQUIRE(key);
    REQUIRE(key->getPasswordCharacter());
    auto img = editor->createComponentSnapshot(editor->getLocalBounds());
    juce::MemoryOutputStream png;
    REQUIRE(juce::PNGImageFormat().writeImageToStream(img, png));
    REQUIRE(juce::File::getCurrentWorkingDirectory()
                .getChildFile("account.png")
                .replaceWithData(png.getData(), png.getDataSize()));
    CHECK_FALSE(dialog->findChildWithID("Apply")->isVisible());
    auto* keep = dynamic_cast<juce::Button*>(sheet->findChildWithID("Keep key"));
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
        auto* b = dynamic_cast<juce::Button*>(ed->findChildWithID(name));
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
    auto* send = dynamic_cast<juce::ComboBox*>(ed->findChildWithID("MIDI out"));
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
        auto* b = dynamic_cast<juce::Button*>(editor->findChildWithID(id));
        REQUIRE(b);
        REQUIRE(b->isEnabled());
        REQUIRE(b->isVisible());
        return b;
    };
    button("New part")->onClick();
    button("All parts")->onClick();
    CHECK(button("All parts")->getToggleState());
    CHECK(button("Generate")->getButtonText() == "Write 10 parts");
    button("Next parts")->onClick();
    CHECK(p.book.get().focus == 5);
    CHECK(button("Generate")->getButtonText() == "Write 10 parts");
    CHECK(button("Band MIDI")->getButtonText() == "Drag all MIDI");
    button("Focus")->onClick();
    CHECK(button("Generate")->getButtonText() == "Write Player 6");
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
    auto* menu = dynamic_cast<juce::ComboBox*>(editor->findChildWithID("Bend range"));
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
    dynamic_cast<juce::Button*>(editor->findChildWithID("Undo"))->onClick();
    CHECK(menu->getSelectedId() == 2);
}

namespace {
using Window = std::unique_ptr<juce::AudioProcessorEditor>;
void picture(juce::Component& window, juce::String name) {
    auto img = window.createComponentSnapshot(window.getLocalBounds());
    juce::MemoryOutputStream png;
    REQUIRE(juce::PNGImageFormat().writeImageToStream(img, png));
    REQUIRE(juce::File::getCurrentWorkingDirectory()
                .getChildFile(name + ".png")
                .replaceWithData(png.getData(), png.getDataSize()));
}
template <typename T = juce::Button> T& control(juce::Component& root, const char* id) {
    INFO(id);
    auto* c = dynamic_cast<T*>(root.findChildWithID(id));
    REQUIRE(c);
    REQUIRE(c->isVisible());
    REQUIRE(c->isEnabled());
    return *c;
}
auto shown(juce::Component& root) {
    return std::count_if(root.getChildren().begin(), root.getChildren().end(),
                         [](auto* c) { return c->isVisible() && c->getComponentID().isNotEmpty(); });
}
} // namespace

TEST_CASE("An empty instance opens at the source chooser and the musician can skip straight to a new score",
          "[welcome]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.prepareToPlay(48000, 256);
    Window ed(p.createEditor());
    ed->setVisible(true);
    ed->setSize(1192, 820);
    std::cout << "Visible controls on open " << shown(*ed) << ", arm "
              << ed->findChildWithID("Arm")->getBoundsInParent().toString() << std::endl;
    auto& guide = control<juce::Component>(*ed, "First phrase");
    CHECK_FALSE(ed->findChildWithID("Generate")->isVisible());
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
    CHECK_FALSE(ed->findChildWithID("First phrase")->isVisible());
    control(*ed, "New").onClick();
    auto& start = control<juce::Component>(*ed, "First phrase");
    control(start, "Try example").onClick();
    REQUIRE(p.book.get().lane().selected());
    CHECK_FALSE(start.isVisible());
    ed.reset();
    ed.reset(p.createEditor());
    CHECK_FALSE(ed->findChildWithID("First phrase")->isVisible());
}

namespace {
template <class Ready> void untilUI(Ready ready) {
    auto end = juce::Time::getMillisecondCounterHiRes() / 1000. + 1.;
    while (!ready() && juce::Time::getMillisecondCounterHiRes() / 1000. < end)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    REQUIRE(ready());
}
struct Session {
    Transport head;
    Processor p;
    juce::AudioBuffer<float> buffer{2, 480};
    Window window;
    Session(Song song = {}) {
        head.info.setBpm(120.);
        head.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
        head.info.setPpqPositionOfLastBarStart(0.);
        head.info.setPpqPosition(0.);
        head.info.setIsPlaying(false);
        p.setPlayHead(&head);
        p.prepareToPlay(48000, 480);
        p.book.restore(song);
        open();
    }
    void open() {
        window.reset();
        window.reset(p.createEditor());
        window->setSize(1192, 820);
        window->setVisible(true);
    }
    void play(int begin, int end, bool audio, bool midi, bool silence = false) {
        head.info.setIsPlaying(true);
        for (int i = begin; i < end; ++i) {
            head.info.setPpqPosition(i / 50.);
            head.info.setPpqPositionOfLastBarStart(i / 200 * 4.);
            juce::MidiBuffer events;
            buffer.clear();
            if (audio && !silence)
                for (int j = 0; j < 480; ++j) {
                    double t = (i * 480 + j) / 48000.;
                    double a = .70 * std::exp(-5. * std::fmod(t, .25)) + .07;
                    buffer.setSample(0, j, float(a * std::sin(t * 1382.3)));
                    buffer.setSample(1, j, float(a * .72 * std::cos(t * 1727.9)));
                }
            if (midi && !silence) {
                if (i % 25 == 0) {
                    events.addEvent(
                        juce::MidiMessage::noteOn(2, 57 + (i / 25 * 7) % 12, juce::uint8(58 + i / 25 % 3 * 22)), 100);
                    events.addEvent(juce::MidiMessage::pitchWheel(2, 8800), 200);
                }
                if (i % 25 == 18)
                    events.addEvent(juce::MidiMessage::noteOff(2, 57 + (i / 25 * 7) % 12), 0);
            }
            p.processBlock(buffer, events);
        }
    }
};
} // namespace

TEST_CASE("The armed destination pulses, streams only the recorded part and cancels without changing the song",
          "[welcome][stream]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto song = exampleSong();
    song.focus = 2;
    song.lane().pick = 1;
    Session s(song);
    auto& ed = *s.window;
    bool audio = true;
    SECTION("stereo") {}
    SECTION("MIDI") { audio = false; }
    control<juce::ComboBox>(ed, "Input").setSelectedId(audio ? 2 : 1, juce::dontSendNotification);
    control<juce::TextEditor>(ed, "Capture bars").setText("1", false);
    auto& arm = control(ed, "Arm");
    arm.onClick();
    REQUIRE(arm.getButtonText() == "Armed");
    picture(ed, "armed");
    auto shade = [&] { return arm.createComponentSnapshot(arm.getLocalBounds()).getPixelAt(10, 7).getRed(); };
    auto amber = shade();
    untilUI([&] { return std::abs(int(shade()) - amber) > 26; });
    s.play(0, 113, audio, !audio);
    untilUI([&] { return arm.getButtonText() == "REC"; });
    auto red = shade();
    untilUI([&] { return std::abs(int(shade()) - red) > 15; });
    picture(ed, audio ? "audio-stream" : "midi-stream");
    auto image = ed.createComponentSnapshot(ed.getLocalBounds());
    auto rect = ed.findChildWithID("3 B")->getBoundsInParent().reduced(7, 3).withTrimmedTop(17);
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
    untilUI([&] { return arm.getButtonText() == "Arm"; });
    CHECK(s.p.book.get() == song);
    CHECK_FALSE(s.p.book.canUndo());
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

TEST_CASE("A file on the welcome page ignores grid coordinates and a bad second import cannot replace the phrase",
          "[welcome][import]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s;
    auto& ed = *s.window;
    auto& guide = control<juce::Component>(ed, "First phrase");
    control(guide, "Import file").onClick();
    auto& bpm = control<juce::TextEditor>(guide, "File tempo");
    bpm.setText("150", false);
    picture(ed, "welcome-import");
    auto& drop = dynamic_cast<juce::FileDragAndDropTarget&>(ed);
    juce::TemporaryFile tmp(".wav");
    auto file = tmp.getFile().getFullPathName();
    REQUIRE(hba::core::writeWavFloat(file.toStdString(), std::vector<float>(38400, .36f), 1, 24000));
    drop.filesDropped({file}, 412, 138);
    auto song = s.p.book.get();
    REQUIRE(song.count() == 1);
    CHECK(song.grid.bpm == 150.);
    REQUIRE(song.lane().a);
    CHECK(guide.isVisible());
    drop.filesDropped({"missing.wav"}, 412, 138);
    CHECK(s.p.book.get() == song);
    control(guide, "Start over").onClick();
    REQUIRE(s.p.book.get() == Song{});
    juce::TemporaryFile mid(".mid");
    Clip c{{120, 4, 4}, 1, {{0, 57, 775, 100}, {11, 64, 500, 65}, {45, 69, 300, 94}}};
    auto bytes = midiFile(c, 7);
    REQUIRE(mid.getFile().replaceWithData(bytes.data(), bytes.size()));
    drop.filesDropped({mid.getFile().getFullPathName()}, 866, 145);
    auto chord = s.p.book.get();
    REQUIRE(chord.count() == 1);
    CHECK(chord.lane().channel == 7);
    CHECK(chord.lane().voice == Voice::poly);
    CHECK(chord.lane().a->notes == c.notes);
    CHECK(guide.isVisible());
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
    CHECK(dynamic_cast<juce::Button*>(again.findChildWithID("Record MIDI"))->getToggleState());
    CHECK(dynamic_cast<juce::ComboBox*>(again.findChildWithID("Length"))->getSelectedId() == 1);
    CHECK(dynamic_cast<juce::ComboBox*>(again.findChildWithID("Source bend"))->getSelectedId() == 12);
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
    auto song = s.p.book.get();
    control(ed, "Arm").onClick();
    CHECK(ed.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK(s.p.capture.state() == State::idle);
    CHECK(s.p.book.get() == song);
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
TEST_CASE("Unassigned hits and overlapping mapped notes cannot produce a corrupt file or stuck note", "[drum-map]") {
    Song s;
    s.focus = 0;
    auto& lane = s.lane();
    lane.a = std::make_shared<Clip>(Clip{{120, 4, 4}, 1, {{0, 36, 900, 98}, {100, 81, 52, 66}}});
    lane.kit = drums::Map{drums::Kit::chromatic};
    MidiOut out;
    for (int to : {-1, 36}) {
        lane.kit.custom[81] = static_cast<std::int8_t>(to);
        CHECK_THROWS(laneMidi(lane, *lane.a));
        CHECK_THROWS(bandMidi(s));
        CHECK_THROWS(out.publish(s, Send::all));
    }
    lane.kit.custom[81] = 127;
    CHECK(readMidi(laneMidi(lane, *lane.a), {}).notes.back().pitch == 127);
    CHECK_NOTHROW(out.publish(s, Send::focus));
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
    auto& dialog = *ed.findChildWithID("Panel");
    control(ed, "Kit map").onClick();
    auto& kit = control<juce::Component>(dialog, "Drum assignments");
    auto& preset = control<juce::ComboBox>(kit, "Destination kit");
    preset.setSelectedId(1 + int(drums::Kit::bfd3), juce::sendNotificationSync);
    auto& kick = control<juce::TextEditor>(kit, "Output 1");
    CHECK(kick.getText() == "24");
    CHECK(session.p.book.get() == s);
    picture(ed, "kit-bfd");
    control(kit, "Raise 1").onClick();
    CHECK(kick.getText() == "25");
    control(kit, "Reset 1").onClick();
    CHECK(kick.getText() == "24");
    kick.setText("0", true);
    untilUI([&] { return !kit.findChildWithID("Lower 1")->isEnabled(); });
    kick.setText("45", true);
    untilUI([&] { return kit.findChildWithID("Lower 1")->isEnabled(); });
    CHECK_FALSE(ed.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    control(dialog, "Cancel").onClick();
    CHECK(session.p.book.get() == s);
    control(ed, "Kit map").onClick();
    preset.setSelectedId(1 + int(drums::Kit::bfd3), juce::sendNotificationSync);
    kick.setText("128", true);
    untilUI([&] { return !dialog.findChildWithID("Apply")->isEnabled(); });
    kick.setText("30", true);
    untilUI([&] { return kit.getDescription().contains("Overlapping"); });
    picture(ed, "kit-collision");
    kick.setText("25", true);
    untilUI([&] { return dialog.findChildWithID("Apply")->isEnabled(); });
    ed.setSize(834, 574);
    picture(ed, "kit-small");
    control(dialog, "Apply").onClick();
    CHECK(session.p.book.get().lane().kit.output(36) == 25);
    CHECK(session.p.book.get().lane().a->notes == hits.notes);
    control(ed, "Undo").onClick();
    CHECK(session.p.book.get() == s);
    control(ed, "Redo").onClick();
    CHECK(session.p.book.get().lane().kit.output(36) == 25);
    ed.setSize(1192, 820);
    picture(ed, "kit-applied");
    control(ed, "2 A").onClick();
    CHECK_FALSE(ed.findChildWithID("Kit map")->isVisible());
}

TEST_CASE("Routing help is available before and after onboarding and keeps the score untouched", "[routing-ui]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s;
    auto& ed = *s.window;
    auto& start = control<juce::Component>(ed, "First phrase");
    control(start, "Routing").onClick();
    auto& dialog = *ed.findChildWithID("Panel");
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

TEST_CASE("Changing to an unmapped hit shows the part and reason MIDI stopped", "[drum-map][kit-ui]") {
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
    CHECK(session.p.book.get().send == Send::off);
    CHECK(ed.getDescription().contains("Drums"));
    CHECK(ed.getDescription().contains("81"));
    CHECK(control(ed, "Kit map").getButtonText().contains("Check"));
    picture(ed, "kit-unmapped");
    control(ed, "Kit map").onClick();
    auto& dialog = *ed.findChildWithID("Panel");
    auto& kit = control<juce::Component>(dialog, "Drum assignments");
    CHECK_FALSE(dialog.findChildWithID("Apply")->isEnabled());
    control<juce::TextEditor>(kit, "Output 2").setText("72", true);
    untilUI([&] { return dialog.findChildWithID("Apply")->isEnabled(); });
    control(dialog, "Apply").onClick();
    auto saved = session.p.book.get();
    CHECK(readMidi(laneMidi(saved.lane(), *saved.lane().selected()), {}).notes.front().pitch == 72);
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
    auto& role = control<juce::ComboBox>(ed, "Voice");
    role.setSelectedId(3, juce::sendNotificationSync);
    const auto changed = session.p.book.get();
    for (int i = 0; i < 3; ++i) {
        REQUIRE(changed.lane().at(i)->drums);
        CHECK(changed.lane().at(i)->notes == clip.notes);
    }
    CHECK(changed.lane().channel == 1);
    auto& map = control(ed, "Kit map");
    map.onClick();
    auto& dialog = *ed.findChildWithID("Panel");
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
    auto& dialog = *ed.findChildWithID("Panel");
    control(ed, "Kit map").onClick();
    auto& kit = control<juce::Component>(dialog, "Drum assignments");
    auto& preset = control<juce::ComboBox>(kit, "Destination kit");
    preset.setSelectedId(1 + int(drums::Kit::bfd3), juce::sendNotificationSync);
    for (int i = 0; i < 2; ++i)
        control(kit, "Next notes").onClick();
    auto& ride = control<juce::TextEditor>(kit, "Output 1");
    CHECK(ride.getText() == "60");
    CHECK_FALSE(kit.findChildWithID("Output 2")->isVisible());
    ride.setText("65", true);
    control(kit, "Previous notes").onClick();
    control(dialog, "Apply").onClick();
    CHECK(session.p.book.get().lane().kit.output(51) == 65);
    session.open();
    CHECK(control(*session.window, "Kit map").getButtonText().contains("BFD3"));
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

TEST_CASE("A pending request shows activity, allows audition and cancels without replacing a clip", "[activity]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s(exampleSong());
    auto& ed = *s.window;
    REQUIRE(ed.findChildWithID("Activity"));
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
    CHECK_FALSE(ed.findChildWithID("Undo")->isEnabled());
    // The key sheet and the Sound map in the audio list run on the one worker the request holds.
    for (const auto* id : {"OpenAI", "Request audio"})
        CHECK_FALSE(ed.findChildWithID(id)->isEnabled());
    auto& roll = *dynamic_cast<Roll*>(ed.findChildWithID("Piano roll"));
    roll.selected = 0;
    CHECK_FALSE(roll.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    CHECK(s.p.book.get() == before);
    control(ed, "Play clip").onClick();
    picture(ed, "pending");
    REQUIRE(ed.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    untilUI([&] { return !activity.isVisible(); });
    CHECK(s.p.book.get() == before);
    CHECK(ed.getDescription().contains("Cancelled"));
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
    auto& arm = control(ed, "Arm");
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
    CHECK_FALSE(strip.findChildWithID("Last bar")->isEnabled());
    control(strip, "Full print").onClick();
    CHECK(proposal(s.p.book.get(), false).body.find("position unspecified") != std::string::npos);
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
    CHECK_FALSE(host.window->findChildWithID("Click"));
    CHECK_FALSE(host.window->findChildWithID("Count-in"));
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
    auto* tempo = dynamic_cast<juce::TextEditor*>(reopened.findChildWithID("File tempo"));
    auto* meter = dynamic_cast<juce::TextEditor*>(reopened.findChildWithID("File meter"));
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
        control(ed, "Arm").onClick();
        CHECK(s.p.capture.state() == State::idle);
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
    }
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

TEST_CASE("The host can recall an entirely different session just before Generate or while the print dialog is open",
          "[print]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Session s(exampleSong());
    auto& ed = *s.window;
    auto state = saveSong(Song{});
    SECTION("Generate never uses a restored session that has not appeared on screen") {
        s.p.account->connect("offline", false).get();
        s.p.services.request = [](auto&, auto&, std::stop_token) -> std::string {
            throw std::runtime_error("unexpected provider");
        };
        s.p.setStateInformation(state.data(), int(state.size()));
        control(ed, "Generate").onClick();
        CHECK(ed.getDescription().contains("Project changed"));
        CHECK_FALSE(ed.findChildWithID("Activity")->isVisible());
        CHECK(s.p.book.get() == Song{});
    }
    SECTION("The modal closes on restore") {
        control(control<juce::Component>(ed, "Instrument sound"), "Print sound").onClick();
        auto& dialog = control<juce::Component>(ed, "Panel");
        s.p.setStateInformation(state.data(), int(state.size()));
        untilUI([&] { return !dialog.isVisible(); });
        CHECK(s.p.capture.state() == State::idle);
        CHECK(control<juce::Component>(ed, "First phrase").isVisible());
    }
}

TEST_CASE("A project counts a reused print for every stored copy before it exceeds the file reader limit", "[print]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    auto& lane = song.lane();
    lane.a = std::make_shared<Clip>(Clip{song.grid, 64, {{0, 60, 320, 111}}});
    lane.setSound(std::make_shared<Clip>(Clip{song.grid, 64, {}, std::vector<float>(128 * 48000, .1f), 48000}),
                  SoundUse::full);
    for (int i = 0; i < 27; ++i)
        lane.add(*lane.a, "Repeat");
    lane.a.reset();
    Session session(song);
    auto& ed = *session.window;
    control(ed, "Use as A").onClick();
    CHECK(ed.getDescription().contains("project size"));
    CHECK(session.p.book.get() == song);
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
    control(ed, "Request audio").onClick();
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
    CHECK_FALSE(ed.findChildWithID("Activity")->isVisible());
    control(ed, "Undo").onClick();
    CHECK(session.p.book.get() == song);

    song.bars = 1;
    auto& other = song.lanes[3];
    other.name = "Keys";
    other.a = std::make_shared<Clip>(notes);
    other.setSound(audio, SoundUse::last);
    Session duo(song);
    control(*duo.window, "Request audio").onClick();
    auto& chooser = control<juce::Component>(control<juce::Component>(*duo.window, "Panel"), "Sound map");
    auto& combo = control<juce::ComboBox>(chooser, "Map source");
    CHECK(combo.getItemText(0).contains("Track 3"));
    CHECK(combo.getItemText(1).contains("Track 4"));
    untilUI([&] { return chooser.getDescription().contains("Bar 1"); });
    CHECK(control(chooser, "Add to brief").isVisible());
    control(chooser, "Next bar").onClick();
    CHECK_FALSE(chooser.findChildWithID("Add to brief")->isVisible());
    combo.setSelectedId(2, juce::sendNotificationSync);
    untilUI([&] { return chooser.getDescription().contains("Bar 2"); });
    CHECK_FALSE(chooser.findChildWithID("Add to brief")->isVisible());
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
    CHECK_FALSE(shortPrint.window->findChildWithID("Use prints")->isVisible());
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
    control(ed, "All parts").onClick();
    control(ed, "Vary").onClick();
    REQUIRE(s.p.book.get().mode == Mode::vary);
    CHECK_FALSE(ed.findChildWithID("All parts")->isVisible());
    CHECK(control(ed, "Generate").getButtonText().contains("3"));
    control(ed, "Generate").onClick();
    untilUI([&] { return s.p.book.get().lane().takes.size() == 3; });
    auto generated = s.p.book.get();
    CHECK(generated.lane().pick == 2);
    CHECK(generated.bars == 6);
    CHECK(control(ed, "Play mix").getToggleState());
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
    CHECK(control(*reopened.window, "Play mix").getToggleState());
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
        std::vector<Note> expected;
        outputNotes(*edited.lane().selected(), edited.lane().outputMap(), [&](Note n) { expected.push_back(n); });
        CHECK(readMidi(laneMidi(edited.lane(), *edited.lane().selected()), song.grid).notes == expected);
        if (i == 0)
            picture(ed, "vary-saved");
    }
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
        untilUI([&] { return !s.window->findChildWithID("Activity")->isVisible(); });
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
    CHECK(control(ed, "Generate").getButtonText() == "Continue from Take 01");
    CHECK(control(ed, "2 B").getDescription().contains("leads to Take 01"));
    CHECK(control(ed, "2 Take 1").getDescription() == "after B");
    CHECK(control(ed, "Regenerate").getButtonText().startsWith("Another after B"));
    auto text = control(ed, "Request audio").getDescription();
    CHECK(text.contains("Continue from Take 01"));
    CHECK(text.contains("Source audio"));
    CHECK(text.contains("Another after B"));
    CHECK(text.contains("No audio"));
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
    control<juce::ComboBox>(ed, "Audio reference").setSelectedId(song.focus * 2 + 3, juce::sendNotificationSync);
    REQUIRE(control(ed, "Generate").getButtonText() == "Continue from Take 01");
    auto& action = control(ed, "Regenerate");
    auto original = song;
    original.lane().pick = 1;
    CHECK(action.getButtonText().contains("$" + juce::String(forecast(original, false, false), 4)));
    SECTION("Continue sends the take's print plus the explicitly selected original reference") {
        control(ed, "Generate").onClick();
        untilUI([&] { return !ed.findChildWithID("Activity")->isVisible(); });
        CHECK((sent == proposal(song, false, l.b).body));
    }
    SECTION("Another sends the original loop once") {
        action.onClick();
        untilUI([&] { return !ed.findChildWithID("Activity")->isVisible(); });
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
    CHECK(control(ed, "Generate").getButtonText() == "Continue from Take 03");
    CHECK(control(ed, "Regenerate").getButtonText().startsWith("Another after "));
    CHECK(ed.findChildWithID("Regenerate")->getTitle().startsWith("Another after Take 02"));
    CHECK(control(ed, "2 Take 1").getDescription().contains("leads to Take 03"));
    CHECK(control(ed, "2 A").getDescription().contains("leads to Take 03") == bridge);
    CHECK(control(ed, "2 Take 1").getDescription().startsWith(bridge ? "to B" : "leads to"));
    CHECK(s.p.book.get().lane().predecessor() == 3);
    control(ed, "Previous take").onClick();
    CHECK(control(ed, "Generate").getButtonText() == "Continue from Take 02");
    CHECK(control(ed, "Regenerate").getButtonText().startsWith("Another after Take 01"));
    control(ed, "Previous take").onClick();
    CHECK(control(ed, "Generate").getButtonText() == "Continue from Take 01");
    CHECK_FALSE(ed.findChildWithID("Regenerate")->isVisible());
    control(ed, "2 A").onClick();
    CHECK(control(ed, "Generate").getButtonText() == "Continue from A");
    CHECK_FALSE(ed.findChildWithID("Regenerate")->isVisible());
    CHECK_FALSE(control(ed, "2 Take 1").getDescription().contains("leads to"));
}

TEST_CASE("Unavailable continuations never offer a second paid action", "[continue-source]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    auto& l = song.lane();
    l.a = std::make_shared<Clip>(Clip{song.grid, 1, {{0, 41, 480, 98}}});
    l.add(*l.a, "Reply", {}, 0, 0);
    SECTION("Muted") { l.mute = true; }
    SECTION("No free take slot") {
        while (l.takes.size() < takeLimit)
            l.add(*l.a, "Reply", {}, 0, 0);
    }
    Session s(song);
    CHECK_FALSE(s.window->findChildWithID("Generate")->isEnabled());
    CHECK_FALSE(s.window->findChildWithID("Regenerate")->isEnabled());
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
        untilUI([&] { return !s.window->findChildWithID("Activity")->isVisible(); });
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
        CHECK(s.window->findChildWithID("Activity")->isVisible());
    untilUI([&] { return !s.p.book.get().lane().takes.empty(); });
    juce::MemoryBlock state;
    s.p.getStateInformation(state);
    auto saved = readSong({static_cast<const uint8_t*>(state.getData()), state.getSize()});
    REQUIRE(saved.lane().takes.size() == 1);
    CHECK(saved.lane().takes.front().name == "Paid");
    CHECK(saved.receipt.find("Out 44") != std::string::npos);
    s.open();
    untilUI([&] { return !s.window->findChildWithID("Activity")->isVisible(); });
    CHECK(s.p.book.get().lane().takes.size() == 1);
    CHECK(calls == 1);
    control(*s.window, "Undo").onClick();
    CHECK(s.p.book.get().lane().takes.empty());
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

TEST_CASE("A host restore with conflicting MIDI channels keeps the takes and reports output off", "[recall-output]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    Song song;
    song.send = Send::all;
    for (int i : {1, 2}) {
        song.lanes[size_t(i)].add({song.grid, 1, {{0, 60 + i, 96, 90}}}, "Saved");
        song.lanes[size_t(i)].channel = 1;
    }
    auto state = saveSong(song);
    p.setStateInformation(state.data(), int(state.size()));
    CHECK_FALSE(p.stateError.load());
    auto loaded = p.book.get();
    CHECK(loaded.send == Send::off);
    REQUIRE(loaded.lanes[2].takes.size() == 1);
    CHECK(loaded.lanes[2].selected()->notes.front().pitch == 62);
    Window ed(p.createEditor());
    untilUI([&] { return ed->getDescription().contains("MIDI out"); });
}

TEST_CASE("The effect passes audio dry and reports no tail", "[host]") {
    afterbar::Processor processor;
    processor.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> samples(2, 128);
    samples.clear();
    samples.setSample(0, 127, 0.5f);
    juce::MidiBuffer events;
    processor.processBlock(samples, events);
    REQUIRE(samples.getSample(0, 127) == 0.5f);
    REQUIRE(processor.getTailLengthSeconds() == 0.0);
    samples.clear();
    processor.processBlock(samples, events);
    REQUIRE(samples.getMagnitude(0, 128) == 0.0f);
}

TEST_CASE("A composition reopens with its notes, brief and audition level", "[PROCESSOR_STATE]") {
    afterbar::Processor original;
    REQUIRE(original.getParameters().size() == 1);
    auto* level = original.getParameters()[0];
    REQUIRE(level->getName(64) == "Audition level");
    level->setValueNotifyingHost(0.5f);
    auto song = afterbar::exampleSong();
    song.brief = "Play the roots";
    original.book.restore(song);
    juce::MemoryBlock saved;
    original.getStateInformation(saved);
    afterbar::Processor reopened;
    reopened.setStateInformation(saved.getData(), int(saved.getSize()));
    REQUIRE(afterbar::saveSong(reopened.book.get()) == afterbar::saveSong(song));
    REQUIRE(reopened.getParameters()[0]->getValue() == 0.5f);
}

TEST_CASE("Audition level changes preview gain without attenuating the stereo input", "[host]") {
    Processor p;
    REQUIRE(p.getParameters().size() == 1);
    p.prepareToPlay(48000, 512);
    auto audition = [&](float level) {
        p.getParameters()[0]->setValueNotifyingHost(level);
        p.preview.start(Clip{{120, 4, 4}, 1, {{0, 69, 3600, 96}}}, 48000);
        juce::AudioBuffer<float> audio(2, 512);
        juce::MidiBuffer midi;
        for (int i = 0; i < 512; ++i) {
            audio.setSample(0, i, 0.25f);
            audio.setSample(1, i, -0.125f);
        }
        p.processBlock(audio, midi);
        return audio;
    };
    const auto full = audition(1.f), half = audition(0.5f), silentPreview = audition(0.f);
    REQUIRE(full.getMagnitude(0, 0, 512) > .26f);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 512; ++i) {
            const float dry = ch == 0 ? .25f : -.125f;
            CHECK(silentPreview.getSample(ch, i) == dry);
            CHECK(std::abs(2 * half.getSample(ch, i) - full.getSample(ch, i) - dry) < 1.e-6f);
        }
}

TEST_CASE("A mono track reaches both sides of a stereo output", "[host]") {
    afterbar::Processor processor;
    const auto take = hba::host::playMonoToStereo(processor);
    REQUIRE(take.auListsIt);
    REQUIRE(take.accepted);
    REQUIRE(take.outputChannels == 2);
    REQUIRE(take.finite);
    REQUIRE(take.rmsLeft > 0.25);
    REQUIRE(take.rmsRight == take.rmsLeft);
}
