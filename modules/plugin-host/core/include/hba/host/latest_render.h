// SPDX-License-Identifier: GPL-3.0-or-later
// A thread that renders the newest request and keeps the newest result: a request replaces one not yet started, so
// a drag that asks every frame renders what it ends on (and what it passes while a render runs), not every frame. A
// render that throws or returns nothing keeps the last result; nothing escapes the thread, where it would end the
// host. Not for the audio thread.
#pragma once

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace hba::host {

template <class Request, class Result> class LatestRender {
  public:
    using Render = std::function<std::shared_ptr<const Result>(const Request&)>;

    // restAtLeast: after each render, wait as long as it took and at least this long before the next, so renders
    // asked for every frame (a drag, a host automating) leave the machine to the host's audio. Zero: no wait.
    explicit LatestRender(Render render, std::chrono::milliseconds restAtLeast = std::chrono::milliseconds{0})
        : render_(std::move(render)), rest_(restAtLeast), thread_([this] { loop(); }) {}

    ~LatestRender() {
        {
            const std::lock_guard<std::mutex> lock(lock_);
            stop_ = true;
        }
        wake_.notify_one();
        thread_.join(); // at most one render to finish
    }

    LatestRender(const LatestRender&) = delete;
    LatestRender& operator=(const LatestRender&) = delete;

    void request(Request next) {
        {
            const std::lock_guard<std::mutex> lock(lock_);
            pending_ = std::move(next);
            failed_ = false;
        }
        wake_.notify_one();
    }

    // The newest result, or null before the first.
    std::shared_ptr<const Result> latest() const {
        const std::lock_guard<std::mutex> lock(lock_);
        return latest_;
    }

    // Only an exception from the newest request counts. A render may deliberately return nothing.
    bool failed() const {
        const std::lock_guard<std::mutex> lock(lock_);
        return failed_;
    }

  private:
    void loop() {
        for (;;) {
            Request job;
            {
                std::unique_lock<std::mutex> lock(lock_);
                wake_.wait(lock, [this] { return stop_ || pending_.has_value(); });
                if (stop_)
                    return;
                job = std::move(*pending_);
                pending_.reset();
            }
            const auto started = std::chrono::steady_clock::now();
            std::shared_ptr<const Result> rendered;
            bool threw = false;
            try {
                rendered = render_(job);
            } catch (...) {
                threw = true;
            }
            const auto took = std::chrono::steady_clock::now() - started;
            std::unique_lock<std::mutex> lock(lock_);
            failed_ = threw && !pending_;
            if (rendered)
                latest_ = std::move(rendered);
            if (rest_.count() > 0)
                wake_.wait_for(lock, std::max<std::chrono::steady_clock::duration>(took, rest_),
                               [this] { return stop_; });
        }
    }

    Render render_;
    std::chrono::milliseconds rest_;
    mutable std::mutex lock_;
    std::condition_variable wake_;
    std::optional<Request> pending_;
    std::shared_ptr<const Result> latest_;
    bool failed_ = false;
    bool stop_ = false;
    std::thread thread_; // last: started once everything it reads exists
};

} // namespace hba::host
