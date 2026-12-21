// SPDX-License-Identifier: GPL-3.0-or-later
// How much of a sweep a test plays: all of it, or a sample under RealtimeSanitizer and where a run asks for the
// quick depth; no plug-in ships it.
#pragma once

#include <hba/core/test/environment.h>

#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_adapters.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <cstddef>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace hba::core::test {

// A sweep over one path's settings (tempos, notes, seeds) is sampled in two places and whole everywhere else:
//  - under RealtimeSanitizer (`hba_realtime_suite` defines HBA_RTSAN), which reports a blocking call by the code a
//    test reaches, not by how many settings reach it, and runs that code several times slower;
//  - where HBA_TEST_DEPTH is `quick` on a pull request. The queue and main run at full depth.
// What chooses the code that runs (a procedure, a filter model, a buffer size) is not a sweep: leave it a GENERATE
// or a loop, so every path is played at either depth.
enum class Depth { full, quick };

namespace detail {
inline Depth depthFrom(const std::optional<std::string>& value, const std::optional<std::string>& event = {}) {
    if (!value || value->empty() || *value == "full")
        return Depth::full;
    if (*value == "quick") {
        if (event && *event != "pull_request")
            throw std::invalid_argument("Remove HBA_TEST_DEPTH=quick: " + *event + " requires full sweeps");
        return Depth::quick;
    }
    throw std::invalid_argument("HBA_TEST_DEPTH is \"" + *value + "\": set it to quick or full, or leave it unset");
}

template <typename T> std::vector<T> sweep(std::initializer_list<T> values, bool sampled) {
    return sampled ? std::vector<T>(values.begin(), values.begin() + 1) : std::vector<T>(values);
}
constexpr int sweepStep(int sampledStep, bool sampled) { return sampled ? sampledStep : 1; }
inline std::vector<std::size_t> sweepSlice(std::size_t count, std::size_t slice, std::size_t slices,
                                           std::size_t sampledStep, bool sampled) {
    if (slice >= slices || sampledStep == 0)
        throw std::invalid_argument("sweepSlice needs a valid slice and positive step");
    const std::size_t step = sampled ? sampledStep : 1;
    std::vector<std::size_t> indices;
    for (std::size_t i = 0; i < count; ++i)
        if (i % step == 0 && (i / step) % slices == slice)
            indices.push_back(i);
    return indices;
}

constexpr int sweepLimit(int sampledLimit, bool sampled) {
    return sampled ? sampledLimit : std::numeric_limits<int>::max();
}
inline bool announceSampled(const char* why) {
    std::printf("[sweeps] sampled: %s\n", why);
    return true;
}
} // namespace detail

inline Depth depth() {
    static const Depth asked = detail::depthFrom(environment("HBA_TEST_DEPTH"), environment("GITHUB_EVENT_NAME"));
    return asked;
}

// Whether this process samples its sweeps. The first test to ask prints why, so a log says what it did not play.
inline bool sweepsSampled() {
#if defined(HBA_RTSAN)
    static const bool sampled = detail::announceSampled("the RealtimeSanitizer build plays a sample of each sweep; "
                                                        "every other build plays them all");
#else
    static const bool sampled =
        depth() == Depth::quick &&
        detail::announceSampled("HBA_TEST_DEPTH=quick plays a sample of each sweep; unset it to play them all");
#endif
    return sampled;
}

// The values a sweep plays: all of them, or the first where sweeps are sampled.
template <typename T> std::vector<T> sweep(std::initializer_list<T> values) {
    return detail::sweep(values, sweepsSampled());
}

// A generator's sweep, such as a table of materials: every value, or the first where sweeps are sampled.
template <typename T> Catch::Generators::GeneratorWrapper<T> sweep(Catch::Generators::GeneratorWrapper<T>&& values) {
    return Catch::Generators::take(sweepsSampled() ? 1 : std::numeric_limits<std::size_t>::max(), std::move(values));
}

// A counted sweep's step: 1, or `sampled` where sweeps are sampled.
inline int sweepStep(int sampled) { return detail::sweepStep(sampled, sweepsSampled()); }

// Partition the global sample so changing the number of workers cannot change which sounds play.
inline std::vector<std::size_t> sweepSlice(std::size_t count, std::size_t slice, std::size_t slices,
                                           std::size_t sampledStep) {
    return detail::sweepSlice(count, slice, slices, sampledStep, sweepsSampled());
}

// How many of the cases a sweep finds it plays: all of them, or `sampled` where sweeps are sampled.
inline int sweepLimit(int sampled) { return detail::sweepLimit(sampled, sweepsSampled()); }

} // namespace hba::core::test

// A GENERATE over one path's settings: every value, or the first where sweeps are sampled.
#define HBA_SWEEP(...) GENERATE(from_range(::hba::core::test::sweep({__VA_ARGS__})))
