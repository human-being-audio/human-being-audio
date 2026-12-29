// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tl/modulation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace tl {

inline constexpr std::size_t kTraceFirst = static_cast<std::size_t>(ModSource::tapeLevel);
inline constexpr std::size_t kTraceCount = 6;
static_assert(kTraceFirst + kTraceCount == static_cast<std::size_t>(ModSource::tapeWidth) + 1);
using TraceFrame = std::array<float, kTraceCount>;
constexpr bool isTrace(ModSource s) noexcept { return s >= ModSource::tapeLevel && s <= ModSource::tapeWidth; }

// Keep time in beats as the analysis head moves. A tempo change must not stretch
// the part of the gesture that has already been played.
struct TraceRoll {
    static constexpr int resolution = 64;
    static constexpr int size = resolution * 4;
    std::array<TraceFrame, size> frames{};
    int count = 0, latest = 0, phase = 0;
    std::uint64_t serial = 0;
    float delayBeats = 0.0f;

    bool voiced = false;
    float readPhase = 0.0f;

    void clear() noexcept HBA_NONBLOCKING {
        count = latest = phase = 0;
        voiced = false;
        delayBeats = readPhase = 0.0f;
        ++serial;
    }
    void push(const TraceFrame& frame, int bin) noexcept HBA_NONBLOCKING {
        if (bin != phase || !count) {
            latest = (latest + 1) % size;
            count = std::min(size, count + 1);
            phase = bin;
        }
        frames[static_cast<std::size_t>(latest)] = frame;
        ++serial;
    }
    float past(std::size_t lane, int age) const noexcept {
        if (age < 0 || age >= count || lane >= kTraceCount)
            return 0.0f;
        return frames[static_cast<std::size_t>((latest + size - age) % size)][lane];
    }
    float at(std::size_t lane, int length, int x) const noexcept { return past(lane, (phase + length - x) % length); }
};

// Keep the most audible bends and short peaks first, including those near the wrap.
// This runs only on a print gesture on the editor thread.
inline hba::dsp::Curve traceCurve(const TraceRoll& roll, std::size_t lane, int beats) {
    hba::dsp::Curve c;
    if (lane >= kTraceCount || (beats != 1 && beats != 2 && beats != 4))
        return c;
    const int n = beats * TraceRoll::resolution;
    if (roll.count < n)
        return c;
    std::array<bool, TraceRoll::size> picked{};
    picked[0] = picked[static_cast<std::size_t>(n - 1)] = true;
    const auto value = [&](int i) { return roll.at(lane, n, i); };
    for (int points = 2; points < hba::dsp::kMaxCurvePoints; ++points) {
        int left = 0, best = -1;
        float error = 0.008f;
        for (int right = 1; right < n; ++right) {
            if (!picked[static_cast<std::size_t>(right)])
                continue;
            const float a = value(left);
            const float slope = (value(right) - a) / static_cast<float>(right - left);
            for (int j = left + 1; j < right; ++j) {
                const float deviation = std::abs(value(j) - a - slope * static_cast<float>(j - left));
                if (deviation > error) {
                    best = j;
                    error = deviation;
                }
            }
            left = right;
        }
        if (best < 0)
            break;
        picked[static_cast<std::size_t>(best)] = true;
    }
    for (int i = 0; i < n; ++i)
        if (picked[static_cast<std::size_t>(i)])
            c.points[static_cast<std::size_t>(c.count++)] = {static_cast<float>(i) / static_cast<float>(n), value(i)};
    return c;
}
} // namespace tl
