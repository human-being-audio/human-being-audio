// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace lc {
// The cut heard at the output, carried alongside its audio through spectral delay.
// Age is the index of the last sample heard. Zero frames means no active slice.
struct SliceCursor {
    std::uint64_t serial = 0;
    int age = 0, frames = 0, gateFrames = 0;
    bool shaped = false;
    std::uint8_t gesture = 0;
    int attackFrames = 0, releaseFrames = 0;
    bool performance = false;
    int repeat = 0;
    std::uint8_t curve = 0;
    bool operator==(const SliceCursor&) const = default;
};

} // namespace lc
