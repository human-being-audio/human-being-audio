// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Provider.h"
#include "Compose.h"
#include <juce_core/juce_core.h>
#include <functional>
#include <future>

namespace afterbar {
enum class Stage { preparing, waiting, checking, reviewing, rechecking, cancelling };
struct Work {
    std::stop_source stop;
    std::atomic<Stage> stage{Stage::preparing};
    double started = juce::Time::getMillisecondCounterHiRes();
    juce::String title, error;
    Generation job;
    Song submitted, result;
    bool analyse = false;
    Invoice bill;
    juce::String receipt() const {
        if (bill.calls.empty())
            return {};
        if (!bill.metered)
            return "Cost unavailable. Check OpenAI usage.";
        long long in = 0, read = 0, written = 0, out = 0;
        for (auto& u : bill.calls) {
            in += u.input;
            read += u.read;
            written += u.written;
            out += u.output;
        }
        using juce::String;
        return "In " + String(in) + "   Read " + String(read) + "   Write " + String(written) + "   Out " +
               String(out) + "   ~$" + String(bill.total(), 4);
    }
};

struct Services {
    std::function<decltype(credential)> vault = credential;
    std::function<decltype(post)> request = post;

    template <typename Task> auto run(Task task) {
        if (!pool)
            pool = std::make_unique<juce::ThreadPool>(1);
        std::packaged_task<std::invoke_result_t<Task>()> job(std::move(task));
        auto result = job.get_future();
        pool->addJob([job = std::move(job)]() mutable { job(); });
        return result;
    }
    void finish() {
        if (pool)
            pool->removeAllJobs(false, -1);
        pool.reset();
    }

  private:
    std::unique_ptr<juce::ThreadPool> pool;
};
} // namespace afterbar
