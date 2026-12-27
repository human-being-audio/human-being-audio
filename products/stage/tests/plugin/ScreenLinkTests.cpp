// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The link to the Stage Screen, against a Screen that is only a listening socket on this computer: what arrives, and
// what happens when it is not there, closes, or comes back.
#include "BlockSender.h"
#include "PluginProcessor.h"
#include "ScreenLink.h"
#include "fake_screen.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <chrono>
#include <clocale>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {
using st::test::Json, st::test::Port, st::test::Screen, st::test::waitFor;

st::Event blockAt(double ppq) {
    st::Event block;
    block.ppq = ppq;
    block.micros = 1000;
    block.playing = true;
    block.knobs = {0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f};
    return block;
}
st::Event noteAt(st::Event::Type type, int note, double ppq) {
    auto event = blockAt(ppq);
    event.type = type;
    event.note = static_cast<std::uint8_t>(note);
    event.channel = 1;
    event.velocity = 0.5f;
    return event;
}

// A host's language, as some hosts set it for the whole process.
struct CommaLocale {
    std::string before = std::setlocale(LC_NUMERIC, nullptr);
    bool set = false;
    CommaLocale() {
        for (const char* name : {"de_DE.UTF-8", "de_DE.utf8", "de_DE", "fr_FR.UTF-8", "German_Germany.1252"})
            if (std::setlocale(LC_NUMERIC, name) != nullptr && *std::localeconv()->decimal_point == ',') {
                set = true;
                return;
            }
    }
    ~CommaLocale() { std::setlocale(LC_NUMERIC, before.c_str()); }
};
} // namespace

TEST_CASE("Every line starts with the token and says who plays what, where", "[link]") {
    const Screen screen;
    screen.announce();
    const auto wire = std::make_unique<st::Wire>();
    st::ScreenLink link(*wire, screen.file.getFile());
    link.setRole(2);
    st::Heard heard;
    heard.frame = 1;
    heard.low = 0.25f;
    heard.pitch = 57.5f;
    heard.spectrum[63] = 1.0f;
    wire->heard.push(heard);
    wire->events.push(noteAt(st::Event::Type::noteOn, 60, 4.25));
    wire->events.push(blockAt(4.0));
    REQUIRE(waitFor([&] { return !screen.lines->lines().empty(); }));
    CHECK(link.connected());
    CHECK(screen.lines->bytes().starts_with("{\"token\":\"secret\",\"id\":\""));
    const auto line = screen.lines->lines().front();
    CHECK(line["id"].get<std::string>().size() == 32);
    CHECK(line["role"] == 2);
    CHECK(line["ppq"].get<double>() == Catch::Approx(4.0));
    CHECK(line["playing"] == true);
    CHECK(line["sig"] == Json::array({4, 4}));
    CHECK(line["knobs"].size() == 8);
    CHECK(line["knobs"][7].get<double>() == Catch::Approx(0.8));
    CHECK_FALSE(line.contains("frame")); // no sound came with the block
    CHECK(line["notes"] == Json::array({Json::array({1, 60, 1, 0.5, 4.25, 1000})}));
    CHECK(line["held"] == Json::array({Json::array({60, 1, 4.25})}));
    CHECK(line["hear"]["low"].get<double>() == Catch::Approx(0.25));
    CHECK(line["hear"]["pitch"].get<double>() == Catch::Approx(57.5));
    CHECK(line["hear"]["bands"].size() == 8);
    CHECK(line["hear"]["spectrum"].size() == 64);
    CHECK(line["hear"]["spectrum"][63] == 1.0);
}

TEST_CASE("Nothing pitched is null, and a line without a new analysis frame has none", "[link]") {
    const Screen screen;
    screen.announce();
    const auto wire = std::make_unique<st::Wire>();
    const st::ScreenLink link(*wire, screen.file.getFile());
    wire->heard.push(st::Heard{});
    wire->events.push(blockAt(0.0));
    REQUIRE(waitFor([&] { return screen.lines->lines().size() == 1; }));
    wire->events.push(blockAt(1.0));
    REQUIRE(waitFor([&] { return screen.lines->lines().size() == 2; }));
    CHECK(screen.lines->lines()[0]["hear"]["pitch"].is_null());
    CHECK_FALSE(screen.lines->lines()[1].contains("hear"));
}

TEST_CASE("A line is the same JSON in a host whose language writes a decimal comma", "[link]") {
    const Screen screen;
    screen.announce();
    const auto wire = std::make_unique<st::Wire>();
    const st::ScreenLink link(*wire, screen.file.getFile());
    const std::vector<float> sound(64, 0.25f);
    {
        const CommaLocale host;
        if (!host.set)
            SKIP("no locale with a decimal comma is installed");
        wire->samples.push(sound.data(), sound.data(), 64);
        wire->events.push(blockAt(4.25));
        REQUIRE(waitFor([&] {
            return screen.lines->bytes().ends_with('\n') && screen.sound->bytes().find('\n') != std::string::npos;
        }));
    }
    CHECK(screen.lines->bytes().find("\"ppq\":4.25000,") != std::string::npos);
    CHECK(screen.sound->bytes().find("\"rate\":48000.0}}") != std::string::npos);
    CHECK(Json::accept(screen.lines->bytes()));
}

TEST_CASE("A number that is not one leaves the line valid", "[link]") {
    const Screen screen;
    screen.announce();
    const auto wire = std::make_unique<st::Wire>();
    const st::ScreenLink link(*wire, screen.file.getFile());
    auto block = blockAt(std::numeric_limits<double>::quiet_NaN());
    block.bpm = std::numeric_limits<double>::infinity();
    block.knobs[0] = -std::numeric_limits<float>::infinity();
    wire->events.push(block);
    REQUIRE(waitFor([&] { return screen.lines->bytes().ends_with('\n'); }));
    CHECK(Json::accept(screen.lines->bytes()));
}

TEST_CASE("A Screen that opens mid-note is told what is held", "[link]") {
    const Screen screen;
    const auto wire = std::make_unique<st::Wire>();
    const st::ScreenLink link(*wire, screen.file.getFile()); // the file is still empty: no Screen
    wire->events.push(blockAt(0.0));
    wire->events.push(noteAt(st::Event::Type::noteOn, 62, 0.5));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK_FALSE(link.connected());
    screen.announce();
    REQUIRE(waitFor([&] {
        wire->events.push(blockAt(2.0));
        return !screen.lines->lines().empty();
    }));
    CHECK(screen.lines->lines().front()["held"] == Json::array({Json::array({62, 1, 0.5})}));
}

TEST_CASE("Notes sent while no block goes out arrive with the next block", "[link][bypass]") {
    const Screen screen;
    screen.announce();
    const auto wire = std::make_unique<st::Wire>();
    const st::ScreenLink link(*wire, screen.file.getFile());
    wire->events.push(blockAt(0.0));
    wire->events.push(noteAt(st::Event::Type::noteOn, 60, 0.0));
    REQUIRE(waitFor([&] { return screen.lines->lines().size() == 1; }));
    wire->events.push(noteAt(st::Event::Type::noteOff, 60, 1.0));
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    CHECK(screen.lines->lines().size() == 1);
    wire->events.push(blockAt(2.0));
    REQUIRE(waitFor([&] { return screen.lines->lines().size() == 2; }));
    const auto line = screen.lines->lines()[1];
    CHECK(line["notes"][0][0] == 0);
    CHECK(line["notes"][0][1] == 60);
    CHECK(line["held"].empty());
}

TEST_CASE("All notes off lets go of every held note", "[link]") {
    const Screen screen;
    screen.announce();
    const auto wire = std::make_unique<st::Wire>();
    const st::ScreenLink link(*wire, screen.file.getFile());
    wire->events.push(noteAt(st::Event::Type::noteOn, 60, 0.0));
    wire->events.push(noteAt(st::Event::Type::noteOn, 64, 0.0));
    wire->events.push(noteAt(st::Event::Type::allNotesOff, 0, 3.0));
    wire->events.push(blockAt(3.0));
    REQUIRE(waitFor([&] { return !screen.lines->lines().empty(); }));
    const auto line = screen.lines->lines().front();
    CHECK(line["held"].empty());
    REQUIRE(line["notes"].size() == 4);
    CHECK(line["notes"][2] == Json::array({0, 60, 1, 0.5, 3.0, 1000}));
    CHECK(line["notes"][3] == Json::array({0, 64, 1, 0.5, 3.0, 1000}));
}

TEST_CASE("A note let go while the ring is full is let go once there is room", "[link]") {
    const auto wire = std::make_unique<st::Wire>();
    st::BlockSender sender(*wire);
    const auto play = [&](const std::vector<juce::MidiMessage>& messages) {
        sender.begin(nullptr, 48000.0, nullptr, nullptr, 64);
        for (const auto& message : messages)
            sender.note(message, 0);
        sender.send({});
    };
    using Midi = juce::MidiMessage;
    play({Midi::noteOn(1, 60, 0.5f), Midi::noteOn(2, 60, 0.5f), Midi::noteOn(1, 64, 0.5f)});
    while (wire->events.push(blockAt(0.0))) {
    }
    Json held;
    SECTION("each on its own channel") {
        play({Midi::noteOff(1, 60), Midi::noteOff(1, 64)});
        held = Json::array({60});
    }
    SECTION("all at once") {
        play({Midi::allNotesOff(1)});
        held = Json::array();
    }
    const Screen screen;
    screen.announce();
    const st::ScreenLink link(*wire, screen.file.getFile()); // only now does anything empty the ring
    REQUIRE(waitFor([&] { return !screen.lines->lines().empty(); }));
    play({Midi::noteOn(1, 64, 0.5f)}); // played again: the end it is owed must not end this one
    held.push_back(64);
    REQUIRE(waitFor([&] { return screen.lines->lines().size() >= 2; }));
    const auto line = screen.lines->lines().back();
    Json notes = Json::array();
    for (const auto& note : line["held"])
        notes.push_back(note[0]);
    CHECK(notes == held);
}

TEST_CASE("The sound arrives whole behind one header", "[link][sound]") {
    const Screen screen;
    screen.announce();
    const auto wire = std::make_unique<st::Wire>();
    st::ScreenLink link(*wire, screen.file.getFile());
    link.setSampleRate(44100.0);
    std::vector<float> left(3000), right(3000);
    for (std::size_t i = 0; i < left.size(); ++i) {
        left[i] = static_cast<float>(i);
        right[i] = -static_cast<float>(i);
    }
    wire->samples.push(left.data(), right.data(), 3000);
    wire->events.push(blockAt(0.0));
    REQUIRE(waitFor([&] {
        const auto bytes = screen.sound->bytes();
        const auto end = bytes.find('\n');
        return end != std::string::npos && bytes.size() - end - 1 == 3000 * 2 * sizeof(float);
    }));
    const auto bytes = screen.sound->bytes();
    const auto end = bytes.find('\n');
    const auto header = Json::parse(bytes.substr(0, end));
    CHECK(header["token"] == "secret");
    CHECK(header["sound"] == Json({{"channels", 2}, {"frame", 0}, {"rate", 44100.0}}));
    std::vector<float> samples(6000);
    std::memcpy(samples.data(), bytes.data() + end + 1, samples.size() * sizeof(float));
    CHECK(samples[5998] == 2999.0f);
    CHECK(samples[5999] == -2999.0f);
}

namespace {
// Each stream the Screen was sent: its header, and how many frames came under it.
std::vector<std::pair<Json, std::size_t>> streamsIn(const std::string& bytes) {
    std::vector<std::pair<Json, std::size_t>> streams;
    constexpr std::string_view token = "{\"token\"";
    for (std::size_t at = bytes.find(token); at != std::string::npos;) {
        const auto end = bytes.find('\n', at);
        if (end == std::string::npos)
            break;
        const auto next = bytes.find(token, end);
        const auto last = next == std::string::npos ? bytes.size() : next;
        streams.emplace_back(Json::parse(bytes.substr(at, end - at))["sound"], (last - end - 1) / (2 * sizeof(float)));
        at = next;
    }
    return streams;
}
} // namespace

TEST_CASE("A new sample rate starts a new stream, at the first frame played at it", "[link][sound]") {
    const Screen screen;
    const bool connected = GENERATE(true, false); // or the rate changes before there is a Screen
    if (connected)
        screen.announce();
    const auto wire = std::make_unique<st::Wire>();
    st::ScreenLink link(*wire, screen.file.getFile());
    const std::vector<float> sound(3000, 0.25f);
    const auto sent = [&] { return streamsIn(screen.sound->bytes()); };
    wire->samples.push(sound.data(), sound.data(), 3000);
    wire->events.push(blockAt(0.0));
    if (connected)
        REQUIRE(waitFor([&] { return !sent().empty(); }));
    link.setSampleRate(96000.0);
    wire->samples.push(sound.data(), sound.data(), 1000);
    if (!connected)
        screen.announce();
    REQUIRE(waitFor([&] {
        wire->events.push(blockAt(1.0));
        const auto streams = sent();
        return !streams.empty() && streams.back().first["rate"] == 96000.0 && streams.back().second == 1000;
    }));
    const auto streams = sent();
    CHECK(streams.size() == (connected ? 2 : 1));
    CHECK(streams.back().first["frame"] == 3000);
    if (connected) {
        CHECK(streams.front().first["rate"] == 48000.0);
        CHECK(streams.front().second == 3000);
    }
}

TEST_CASE("A host's reset, or a new start, lets go of the scene's note at the Screen too", "[link][plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const Screen screen;
    screen.announce();
    st::PluginProcessor processor(screen.file.getFile());
    processor.setRateAndBufferSizeDetails(48000.0, 256);
    processor.prepareToPlay(48000.0, 256);
    const auto play = [&](juce::MidiBuffer midi) {
        juce::AudioBuffer<float> audio(processor.getTotalNumOutputChannels(), 256);
        audio.clear();
        processor.processBlock(audio, midi);
    };
    juce::MidiBuffer key;
    key.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 0);
    play(key);
    REQUIRE(waitFor([&] { return !screen.lines->lines().empty(); }));
    REQUIRE(screen.lines->lines().back()["held"].size() == 1);
    if (GENERATE(true, false))
        processor.reset();
    else
        processor.prepareToPlay(96000.0, 256);
    const auto before = screen.lines->lines().size();
    play({});
    REQUIRE(waitFor([&] { return screen.lines->lines().size() > before; }));
    const auto line = screen.lines->lines().back();
    CHECK(line["held"].empty());
    REQUIRE(line["notes"].size() == 1);
    CHECK(line["notes"][0][0] == 0); // a note off, which the Screen's own list goes by
    CHECK(line["notes"][0][1] == 60);
}

TEST_CASE("The link survives its Screen closing, and finds the next one", "[link]") {
    Screen screen;
    screen.announce();
    const auto wire = std::make_unique<st::Wire>();
    const st::ScreenLink link(*wire, screen.file.getFile());
    wire->events.push(blockAt(0.0));
    REQUIRE(waitFor([&] { return link.connected(); }));
    screen.lines.reset(); // the Screen quits
    screen.sound.reset();
    REQUIRE(waitFor([&] {
        wire->events.push(blockAt(1.0));
        return !link.connected();
    }));
    screen.lines = std::make_unique<Port>();
    screen.sound = std::make_unique<Port>();
    screen.announce();
    CHECK(waitFor([&] {
        wire->events.push(blockAt(2.0));
        return link.connected() && !screen.lines->lines().empty();
    }));
}

TEST_CASE("A Screen that stops reading does not hold up the plug-in as it closes", "[link][sound]") {
    Screen screen;
    screen.sound = std::make_unique<Port>(Port::Reads::nothing);
    screen.announce();
    const auto wire = std::make_unique<st::Wire>();
    auto link = std::make_unique<st::ScreenLink>(*wire, screen.file.getFile());
    wire->events.push(blockAt(0.0));
    REQUIRE(waitFor([&] { return link->connected(); }));
    // Sound until the link takes no more of it: its write is waiting for a reader.
    const std::vector<float> block(4096, 0.25f);
    const auto full = [&] { return !wire->samples.push(block.data(), block.data(), static_cast<int>(block.size())); };
    REQUIRE(waitFor([&] {
        while (!full()) {
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        return full();
    }));
    const auto start = std::chrono::steady_clock::now();
    link.reset();
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(10));
}
