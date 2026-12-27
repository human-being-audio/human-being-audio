// SPDX-License-Identifier: GPL-3.0-or-later
// Included ahead of every source of a RealtimeSanitizer build (the rtsan preset). Clang inlines no unmarked function
// into a nonblocking one there, so each std::max, std::abs or operator[] in a sample loop became a call. Marked
// always_inline they are inlined as in any other build, into a function that is watched as before: a blocking call
// they make is still made under it.
#pragma once

#if __has_feature(realtime_sanitizer)
#pragma clang attribute push(__attribute__((always_inline)), apply_to = function)
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <complex>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>
#pragma clang attribute pop
#endif
