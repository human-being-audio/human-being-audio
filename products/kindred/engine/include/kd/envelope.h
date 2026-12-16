// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <hba/dsp/nonblocking.h>
#include <array>
#include <algorithm>
#include <cmath>
namespace kd {
struct Segment {
    float ms = 0, level = 0, bend = 0;
    bool operator==(const Segment&) const = default;
};
struct AmpShape {
    static constexpr std::size_t capacity = 12;
    std::array<Segment, capacity> points{};
    std::size_t count = 0, sustain = 0; // number of segments before key-up
    bool operator==(const AmpShape&) const = default;
    bool split(std::size_t i, float part);
    bool valid() const {
        if (count < 2 || count > capacity || sustain == 0 || sustain >= count || points[count - 1].level != 0)
            return false;
        for (std::size_t i = 0; i < count; ++i) {
            auto p = points[i];
            if (!(p.ms >= 0 && p.ms <= 10000 && p.level >= 0 && p.level <= 1 && std::abs(p.bend) <= 1))
                return false;
        }
        return true;
    }
};
inline float contour(float t, float bend) noexcept HBA_NONBLOCKING {
    const float k = bend * .85f;
    return t * (1 - k) / (1 + k - 2 * k * t);
}
// Restrict the rational contour to each subinterval, preserving the original curve.
inline bool AmpShape::split(std::size_t i, float part) {
    if (i >= count || count >= capacity || !(part > 0 && part < 1))
        return false;
    for (auto j = count; j > i; --j)
        points[j] = points[j - 1];
    auto& v = points[i];
    const auto from = i ? points[i - 1].level : 0.f;
    const float level = std::lerp(from, v.level, contour(part, v.bend));
    const float k = v.bend * .85f;
    points[i + 1].ms -= v.ms * part;
    points[i + 1].bend = v.bend * (1 - part) / (1 - k * part);
    v = {v.ms * part, level, v.bend * part / (1 + k * (1 - part))};
    if (i < sustain)
        ++sustain;
    ++count;
    return true;
}
inline std::size_t segmentFrames(const Segment& s, double ms) noexcept HBA_NONBLOCKING {
    return static_cast<std::size_t>(s.ms * ms + .5);
}
// The graph and the audio engine sample the same curves. Release is allowed at any frame.
class AmpPlayer {
    AmpShape shape{};
    double rate{};
    std::size_t index{}, elapsed{}, frames{};
    float value{}, from{};
    bool released{}, through{};
    void enter(std::size_t next) noexcept HBA_NONBLOCKING {
        index = next;
        elapsed = 0;
        from = value;
        frames = index < shape.count ? segmentFrames(shape.points[index], rate) : 0;
    }

  public:
    void start(const AmpShape& s, double ms, bool playThrough) noexcept HBA_NONBLOCKING {
        shape = s;
        rate = ms;
        value = 0;
        through = playThrough;
        released = false;
        enter(0);
    }
    void off() noexcept HBA_NONBLOCKING {
        if (released || through || done())
            return;
        released = true;
        enter(shape.sustain);
    }
    float gain() const noexcept HBA_NONBLOCKING { return value; }
    void resumeRelease(float atKeyUp) noexcept HBA_NONBLOCKING {
        value = atKeyUp;
        off();
    }
    // Seek by whole stages. Even a long held note costs at most one evaluation per segment.
    void skip(std::size_t count) noexcept HBA_NONBLOCKING {
        while (count && !done()) {
            if (index == shape.sustain && !through && !released)
                return;
            const auto steps = frames ? std::min(count, frames - elapsed) : 1;
            elapsed += steps - 1;
            next();
            count -= steps;
        }
    }
    bool done() const noexcept HBA_NONBLOCKING { return index >= shape.count; }
    float next() noexcept HBA_NONBLOCKING {
        while (!done()) {
            if (index == shape.sustain && !through && !released)
                return value;
            const auto& p = shape.points[index];
            if (++elapsed < frames) {
                const float t = static_cast<float>(elapsed) / static_cast<float>(frames);
                value = std::lerp(from, p.level, contour(t, p.bend));
                return value;
            }
            const bool timed = frames != 0;
            value = p.level;
            enter(index + 1);
            if (timed)
                return value;
        }
        return 0;
    }
};
} // namespace kd
