// SPDX-License-Identifier: GPL-3.0-or-later
// How much of a sweep a test plays under RealtimeSanitizer; no plug-in ships it.
#pragma once

#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_adapters.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <cstddef>
#include <initializer_list>
#include <limits>
#include <utility>
#include <vector>

namespace hba::core::test {

// RealtimeSanitizer reports a blocking call by the code a test reaches, not by how many tempos, notes or seeds
// reach it, and it runs that code several times slower. So a sweep over one path's settings is sampled in the
// instrumented build (`hba_realtime_suite` defines HBA_RTSAN) and whole everywhere else, where its numbers are
// checked. What chooses the code that runs (a procedure, a filter model, a buffer size) is not a sweep: leave it a
// GENERATE or a loop, so every path stays instrumented.
#if defined(HBA_RTSAN)
inline constexpr bool kSweepsSampled = true;
#else
inline constexpr bool kSweepsSampled = false;
#endif

namespace detail {
template <typename T> std::vector<T> sweep(std::initializer_list<T> values, bool sampled) {
    return sampled ? std::vector<T>(values.begin(), values.begin() + 1) : std::vector<T>(values);
}
} // namespace detail

// The values a sweep plays: all of them, or the first where sweeps are sampled.
template <typename T> std::vector<T> sweep(std::initializer_list<T> values) {
    return detail::sweep(values, kSweepsSampled);
}

// A generator's sweep, such as a table of materials: every value, or the first where sweeps are sampled.
template <typename T> Catch::Generators::GeneratorWrapper<T> sweep(Catch::Generators::GeneratorWrapper<T>&& values) {
    return Catch::Generators::take(kSweepsSampled ? 1 : std::numeric_limits<std::size_t>::max(), std::move(values));
}

// A counted sweep's step: 1, or `sampled` where sweeps are sampled.
constexpr int sweepStep(int sampled) { return kSweepsSampled ? sampled : 1; }

// How many of the cases a sweep finds it plays: all of them, or `sampled` where sweeps are sampled.
constexpr int sweepLimit(int sampled) { return kSweepsSampled ? sampled : std::numeric_limits<int>::max(); }

} // namespace hba::core::test

// A GENERATE over one path's settings: every value, or the first where sweeps are sampled.
#define HBA_SWEEP(...) GENERATE(from_range(::hba::core::test::sweep({__VA_ARGS__})))
