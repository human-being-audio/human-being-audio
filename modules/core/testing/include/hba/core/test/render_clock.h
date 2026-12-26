// SPDX-License-Identifier: GPL-3.0-or-later
// What a render costs, measured so that other work on the machine does not count. No plug-in ships it.
#pragma once

#include <chrono>
#if !defined(_WIN32)
#include <ctime>
#endif

namespace hba::core::test {

// Seconds the calling thread has spent on a processor: for a render on this thread alone, since a render that starts
// threads of its own spends time this does not see. Windows counts a thread's time only in ticks of 15.6 ms, longer
// than many a timed block, so there it is the wall clock.
inline double threadSeconds() {
#if !defined(_WIN32)
    std::timespec spent{};
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &spent) == 0)
        return static_cast<double>(spent.tv_sec) + 1.0e-9 * static_cast<double>(spent.tv_nsec);
#endif
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The least wall time in milliseconds that `render` takes, for one that starts threads: run again, up to five times,
// while it is over `budgetMs`. A render that is too slow is so every time; one a busy machine held up is not.
template <class Render> double leastMs(double budgetMs, Render&& render) {
    double least = 0.0;
    for (int take = 0; take < 5; ++take) {
        const auto start = std::chrono::steady_clock::now();
        render();
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        least = take == 0 || ms < least ? ms : least;
        if (least < budgetMs)
            break;
    }
    return least;
}

} // namespace hba::core::test
