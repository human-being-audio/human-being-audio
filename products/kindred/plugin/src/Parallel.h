// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include <kd/model.h>
#include <algorithm>
#include <atomic>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

namespace kd {
template <typename F> void parallel(std::size_t count, unsigned limit, const Cancel& cancel, F fn) {
    std::atomic<std::size_t> cursor{};
    std::atomic<bool> failed{};
    std::mutex lock;
    std::exception_ptr failure;
    auto run = [&] {
        try {
            while (!failed && (!cancel || !cancel())) {
                const auto i = cursor.fetch_add(1);
                if (i >= count)
                    return;
                fn(i);
            }
        } catch (...) {
            std::lock_guard guard(lock);
            if (!failure)
                failure = std::current_exception();
            failed = true;
        }
    };
    {
        std::vector<std::jthread> group;
        for (std::size_t i = 1; i < std::min<std::size_t>(count, limit); ++i)
            group.emplace_back(run);
        run();
    }
    if (failure)
        std::rethrow_exception(failure);
}
} // namespace kd
