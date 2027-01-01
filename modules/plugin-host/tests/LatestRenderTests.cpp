// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/host/latest_render.h>

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <new>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {

using namespace std::chrono_literals;

// Waits (up to a few seconds) until `done` holds.
template <class Done> bool eventually(Done done) {
    const auto until = std::chrono::steady_clock::now() + 5s;
    while (!done()) {
        if (std::chrono::steady_clock::now() > until)
            return false;
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

// A render the test holds until it lets go, recording what it was asked for.
struct Gate {
    std::mutex lock;
    std::condition_variable changed;
    bool open = false;
    int arrived = 0;
    std::vector<int> rendered;

    std::shared_ptr<const int> render(int request) {
        std::unique_lock<std::mutex> held(lock);
        ++arrived;
        changed.wait(held, [this] { return open; });
        rendered.push_back(request);
        return std::make_shared<const int>(request);
    }
    void release() {
        {
            const std::lock_guard<std::mutex> held(lock);
            open = true;
        }
        changed.notify_all();
    }
    int waiting() {
        const std::lock_guard<std::mutex> held(lock);
        return arrived;
    }
    std::vector<int> seen() {
        const std::lock_guard<std::mutex> held(lock);
        return rendered;
    }
};

} // namespace

TEST_CASE("LatestRender renders the newest request: those replaced before they start are never rendered") {
    Gate gate;
    hba::host::LatestRender<int, int> worker([&gate](const int& r) { return gate.render(r); });
    CHECK(worker.latest() == nullptr);
    worker.request(1);
    REQUIRE(eventually([&gate] { return gate.waiting() == 1; })); // the worker took 1 and waits at the gate
    worker.request(2);
    worker.request(3);
    worker.request(4); // replaces 2 and 3, which never started
    gate.release();
    REQUIRE(eventually([&] {
        const auto latest = worker.latest();
        return latest != nullptr && *latest == 4;
    }));
    CHECK(gate.seen() == std::vector<int>{1, 4});
}

TEST_CASE("LatestRender keeps the last result when a render throws or returns nothing") {
    std::atomic<int> calls{0};
    hba::host::LatestRender<int, int> worker([&calls](const int& r) -> std::shared_ptr<const int> {
        ++calls;
        if (r < 0)
            throw std::runtime_error("no picture");
        if (r == 0)
            return nullptr;
        return std::make_shared<const int>(r);
    });
    worker.request(7);
    REQUIRE(eventually([&] { return worker.latest() != nullptr; }));
    worker.request(-1);
    REQUIRE(eventually([&] { return calls.load() == 2; }));
    worker.request(0);
    REQUIRE(eventually([&] { return calls.load() == 3; }));
    std::this_thread::sleep_for(5ms);
    REQUIRE(worker.latest() != nullptr);
    CHECK(*worker.latest() == 7);
}

TEST_CASE("LatestRender reports an exception only for the newest request, until retried") {
    Gate obsolete, retry;
    hba::host::LatestRender<int, int> worker([&](const int& r) -> std::shared_ptr<const int> {
        if (r == 1)
            return std::make_shared<const int>(r);
        if (r == 2)
            obsolete.render(r);
        if (r == 3)
            return retry.render(r);
        throw std::bad_alloc{};
    });
    worker.request(1);
    REQUIRE(eventually([&] { return worker.latest() != nullptr; }));
    worker.request(2);
    CHECK(eventually([&] { return obsolete.waiting() == 1; }));
    worker.request(3);
    obsolete.release();
    CHECK(eventually([&] { return retry.waiting() == 1; }));
    CHECK_FALSE(worker.failed());
    retry.release();
    REQUIRE(eventually([&] { return *worker.latest() == 3; }));
    worker.request(4);
    REQUIRE(eventually([&] { return worker.failed(); }));
    CHECK(*worker.latest() == 3);
    worker.request(1);
    CHECK_FALSE(worker.failed());
    REQUIRE(eventually([&] { return *worker.latest() == 1; }));
}

TEST_CASE("LatestRender rests between renders when asked to, and stops while it rests") {
    std::mutex lock;
    std::vector<std::chrono::steady_clock::time_point> starts;
    {
        hba::host::LatestRender<int, int> worker(
            [&](const int& r) {
                const std::lock_guard<std::mutex> held(lock);
                starts.push_back(std::chrono::steady_clock::now());
                return std::make_shared<const int>(r);
            },
            40ms);
        worker.request(1);
        REQUIRE(eventually([&] { return worker.latest() != nullptr; }));
        worker.request(2);
        REQUIRE(eventually([&] {
            const auto latest = worker.latest();
            return latest != nullptr && *latest == 2;
        }));
        worker.request(3); // most likely still resting after 2 when it is destroyed
    }
    const std::lock_guard<std::mutex> held(lock);
    REQUIRE(starts.size() >= 2);
    CHECK(starts[1] - starts[0] >= 40ms);
}
