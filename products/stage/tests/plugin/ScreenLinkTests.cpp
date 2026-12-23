// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The link to the Stage Screen, against a Screen that is only a listening socket on this computer: what arrives, and
// what happens when it is not there, closes, or comes back.
#include "PluginProcessor.h"
#include "ScreenLink.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <juce_core/juce_core.h>
#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {
using Json = nlohmann::json;

bool waitFor(const std::function<bool()>& done, int milliseconds = 4000) {
    for (int waited = 0; waited < milliseconds; waited += 5) {
        if (done())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return done();
}

// One connection's bytes, read on a thread of their own.
class Port {
  public:
    Port() {
        REQUIRE(listener_.createListener(0, "127.0.0.1"));
        thread_ = std::thread([this] {
            while (!stopping_) {
                if (listener_.waitUntilReady(true, 20) != 1)
                    continue;
                const std::unique_ptr<juce::StreamingSocket> client(listener_.waitForNextConnection());
                char chunk[8192];
                while (client != nullptr && !stopping_) {
                    if (client->waitUntilReady(true, 20) == 0)
                        continue;
                    const int got = client->read(chunk, sizeof chunk, false);
                    if (got <= 0)
                        break;
                    const std::scoped_lock lock(mutex_);
                    bytes_.append(chunk, static_cast<std::size_t>(got));
                }
            }
        });
    }
    ~Port() {
        stopping_ = true;
        thread_.join();
        listener_.close();
    }
    int number() const { return listener_.getBoundPort(); }
    std::string bytes() const {
        const std::scoped_lock lock(mutex_);
        return bytes_;
    }
    std::vector<Json> lines() const {
        std::vector<Json> parsed;
        const auto text = bytes();
        for (std::size_t at = 0, end; (end = text.find('\n', at)) != std::string::npos; at = end + 1)
            parsed.push_back(Json::parse(text.substr(at, end - at)));
        return parsed;
    }

  private:
    juce::StreamingSocket listener_;
    std::atomic<bool> stopping_{false};
    mutable std::mutex mutex_;
    std::string bytes_;
    std::thread thread_;
};

struct Screen {
    juce::TemporaryFile file{".json"};
    std::unique_ptr<Port> lines = std::make_unique<Port>(), sound = std::make_unique<Port>();
    void announce() const {
        file.getFile().replaceWithText("{\"port\":" + juce::String(lines->number()) +
                                       ",\"soundPort\":" + juce::String(sound->number()) + ",\"token\":\"secret\"}");
    }
};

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
