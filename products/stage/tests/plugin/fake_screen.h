// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// A Stage Screen that is only two listening sockets on this computer, for the tests of what the plug-ins send it.
#pragma once

#include <catch2/catch_test_macros.hpp>
#include <juce_core/juce_core.h>
#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace st::test {

using Json = nlohmann::json;

inline bool waitFor(const std::function<bool()>& done, int milliseconds = 4000) {
    for (int waited = 0; waited < milliseconds; waited += 5) {
        if (done())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return done();
}

// One connection's bytes, read on a thread of their own, or a Screen that takes the connection and never reads.
class Port {
  public:
    enum class Reads { everything, nothing };
    explicit Port(Reads reads = Reads::everything) {
        REQUIRE(listener_.createListener(0, "127.0.0.1"));
        thread_ = std::thread([this, reads] {
            while (!stopping_) {
                if (listener_.waitUntilReady(true, 20) != 1)
                    continue;
                const std::unique_ptr<juce::StreamingSocket> client(listener_.waitForNextConnection());
                char chunk[8192];
                while (client != nullptr && !stopping_) {
                    if (reads == Reads::nothing) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                        continue;
                    }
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

// Where no Screen writes, for a plug-in whose test is not about one. Without it the plug-in would connect to the Stage
// Screen open on this computer, take one of its layers and play into its take.
inline juce::File noScreen() {
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("no Stage Screen here.json");
}

struct Screen {
    juce::TemporaryFile file{".json"};
    std::unique_ptr<Port> lines = std::make_unique<Port>(), sound = std::make_unique<Port>();
    void announce() const {
        file.getFile().replaceWithText("{\"port\":" + juce::String(lines->number()) +
                                       ",\"soundPort\":" + juce::String(sound->number()) + ",\"token\":\"secret\"}");
    }
};

} // namespace st::test
