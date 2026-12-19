// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// A file read at any speed without folding back, and the windowed read heads Classic's tape is made of.
#pragma once

#include "convert.h"
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/sample_reader.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <vector>

namespace kd::detail {

inline constexpr double kEndless = std::numeric_limits<double>::infinity();

// The raised-cosine fade, 0 at x = 0 to 1 at x = 1: rise(x) + rise(1 - x) = 1, so a fade in under a fade out of the
// same length keeps the level.
inline double rise(double x) noexcept HBA_NONBLOCKING {
    return .5 - .5 * std::cos(std::numbers::pi * std::clamp(x, 0.0, 1.0));
}

inline double blackmanHarris(double x) noexcept HBA_NONBLOCKING {
    const double w = std::numbers::pi * x;
    return .35875 + .48829 * std::cos(w) + .14128 * std::cos(2 * w) + .01168 * std::cos(3 * w);
}
inline double sinc(double x) noexcept HBA_NONBLOCKING {
    return x == 0 ? 1.0 : std::sin(std::numbers::pi * x) / (std::numbers::pi * x);
}

// The read's low-pass: a Blackman-Harris windowed sinc `2 Radius` taps wide, tabulated finely enough to interpolate.
// The window's main lobe spans 8 / Radius of the band, so centred that far below the Nyquist frequency the cutoff
// stops everything from it on. A read faster than the file widens the kernel by its speed, lowering it to match.
template <int Radius> struct Kernel {
    static constexpr int kRadius = Radius, kPerTap = 512;
    static constexpr double kCutoff = 1 - 4. / Radius;
    std::array<float, kRadius * kPerTap + 2> table{};
    Kernel() {
        for (std::size_t i = 0; i < table.size(); ++i) {
            const double x = static_cast<double>(i) / kPerTap;
            table[i] = x < kRadius ? static_cast<float>(kCutoff * sinc(kCutoff * x) * blackmanHarris(x / kRadius)) : 0;
        }
    }
    float at(double x) const noexcept HBA_NONBLOCKING {
        const double u = std::abs(x) * kPerTap;
        const auto i = static_cast<std::size_t>(u);
        if (i + 1 >= table.size())
            return 0;
        const auto t = static_cast<float>(u - static_cast<double>(i));
        return table[i] + t * (table[i + 1] - table[i]);
    }
};
// At 48 kHz the passband reaches 18 kHz; from 96 kHz up, half the taps still pass past 24 kHz.
inline const Kernel<32> kNarrow;
inline const Kernel<16> kWide;

// The file one octave lower: low-passed below the lower rate's Nyquist (128 taps) and every other frame kept, so its
// frame j is the source's frame 2j.
inline Planes halve(const Planes& in) {
    constexpr int radius = 64;
    static_assert(radius <= hba::dsp::SampleReader::kLevelReach,
                  "the shared engines read a level only where its filter took no frame past a bound: a level's "
                  "filter may reach no further than SampleReader::kLevelReach of the samples it halves");
    static const auto taps = [] {
        // Stopping all from the lower rate's Nyquist frequency on.
        constexpr double cutoff = .5 - 4. / (radius + 1);
        std::array<double, 2 * radius + 1> h{};
        double sum = 0;
        for (int t = -radius; t <= radius; ++t) {
            const auto x = static_cast<double>(t);
            sum += h[static_cast<std::size_t>(t + radius)] =
                cutoff * sinc(cutoff * x) * blackmanHarris(x / (radius + 1));
        }
        for (auto& v : h)
            v /= sum;
        return h;
    }();
    const auto n = std::ssize(in.left);
    Planes out;
    out.left.resize(static_cast<std::size_t>((n + 1) / 2));
    out.right.resize(out.left.size());
    for (std::ptrdiff_t j = 0; j < std::ssize(out.left); ++j) {
        double l = 0, r = 0;
        for (std::ptrdiff_t t = -radius; t <= radius; ++t) {
            const auto i = 2 * j + t;
            if (i < 0 || i >= n)
                continue;
            const double w = taps[static_cast<std::size_t>(t + radius)];
            l += w * in.left[static_cast<std::size_t>(i)];
            r += w * in.right[static_cast<std::size_t>(i)];
        }
        out.left[static_cast<std::size_t>(j)] = static_cast<float>(l);
        out.right[static_cast<std::size_t>(j)] = static_cast<float>(r);
    }
    return out;
}

// The octave a read `speed` times as fast takes, of the `octaves` below the file: the slowest at which it reads no
// faster than twice its own rate.
inline int octaveFor(std::size_t octaves, double speed) noexcept HBA_NONBLOCKING {
    return speed < 2 ? 0 : std::min(static_cast<int>(std::log2(speed)), static_cast<int>(octaves));
}

struct CarryCache;

// Where a loop carries the taps a read takes past its End: each takes the file's value `by` frames away (a loop's
// length toward its start), on the side `past` that End bounds, read through the shared reader's seam kernel in
// `seam` (SampleReader::sharedTable) and kept in `cache`.
struct Carry {
    enum Side : std::uint8_t { none, above, below };
    double by = 0;
    Side past = none;
    const hba::dsp::SampleReader::Table* seam = nullptr;
    CarryCache* cache = nullptr;
};

// The frames a loop carries a read's taps to past its End, nearest End first, made as reads first take them and kept
// while the file, its bounds and the loop stay as they are: a frame there costs the seam kernel's taps once, not once
// for every read that takes it.
struct CarryCache {
    static constexpr std::ptrdiff_t kFrames = 1024;
    const float* file = nullptr;
    std::ptrdiff_t lo = 0, hi = 0, made = 0;
    double by = 0;
    Carry::Side past = Carry::none;
    std::array<Frame, kFrames> frames{};
    void clear() noexcept HBA_NONBLOCKING {
        file = nullptr;
        made = 0;
    }
};

// Two planes' frames [lo, hi) at `y` between them, as the shared reader reads a tap its loop carries there: its seam
// kernel over the frames round `y`, its weights scaled to sum to one. On a whole frame, that frame.
inline Frame seamAt(const hba::dsp::SampleReader::Table& seam, const float* left, const float* right, std::ptrdiff_t lo,
                    std::ptrdiff_t hi, double y) noexcept HBA_NONBLOCKING {
    using Reader = hba::dsp::SampleReader;
    const double whole = std::floor(y);
    if (y == whole) {
        const auto i = static_cast<std::ptrdiff_t>(whole);
        return i >= lo && i < hi ? Frame{left[i], right[i]} : Frame{};
    }
    const auto first = std::max(lo, static_cast<std::ptrdiff_t>(std::ceil(y - Reader::kSeamHalfTaps))),
               last = std::min(hi - 1, static_cast<std::ptrdiff_t>(std::floor(y + Reader::kSeamHalfTaps)));
    double l = 0, r = 0, sum = 0;
    for (auto k = first; k <= last; ++k) {
        const double x = std::abs(static_cast<double>(k) - y) * Reader::kTableResolution;
        if (!(x < static_cast<double>(Reader::kSeamHalfTaps * Reader::kTableResolution)))
            continue;
        const auto at = static_cast<std::size_t>(x);
        const double w = static_cast<double>(seam.seamValue[at]) +
                         (x - static_cast<double>(at)) * static_cast<double>(seam.seamSlope[at]);
        sum += w;
        l += w * left[k];
        r += w * right[k];
    }
    return sum > 0 ? Frame{static_cast<float>(l / sum), static_cast<float>(r / sum)} : Frame{};
}

// What a loop carries the tap at frame `k` past a bound of [lo, hi) to.
inline Frame carried(const Carry& carry, const float* left, const float* right, std::ptrdiff_t lo, std::ptrdiff_t hi,
                     std::ptrdiff_t k) noexcept HBA_NONBLOCKING {
    double y = static_cast<double>(k) + carry.by;
    while (carry.past == Carry::above ? y >= static_cast<double>(hi) : y < static_cast<double>(lo))
        y += carry.by;
    return seamAt(*carry.seam, left, right, lo, hi, y);
}

// Two planes' frames [lo, hi) at `q`, read `widen` times as fast as their rate: a frame itself on a whole frame at
// their own rate, otherwise band-limited. Inside the frames the kernel's weights are scaled to sum to one, so a level
// passes exactly; outside them is silence, but where `carry` takes the taps past one bound round a loop.
template <int Radius>
Frame read(const Kernel<Radius>& kernel, const float* left, const float* right, std::ptrdiff_t lo, std::ptrdiff_t hi,
           double q, double widen, const Carry& carry = {}) noexcept HBA_NONBLOCKING {
    const double whole = std::floor(q);
    const auto i = static_cast<std::ptrdiff_t>(whole);
    widen = std::max(1.0, widen);
    if (q == whole && widen == 1)
        return i >= lo && i < hi ? Frame{left[i], right[i]} : Frame{};
    const double reach = Radius * widen;
    const auto low = static_cast<std::ptrdiff_t>(std::ceil(q - reach)),
               high = static_cast<std::ptrdiff_t>(std::floor(q + reach));
    const auto first = std::max(lo, low), last = std::min(hi - 1, high);
    double l = 0, r = 0, sum = 0;
    for (auto k = first; k <= last; ++k) {
        const double w = kernel.at((static_cast<double>(k) - q) / widen);
        sum += w;
        l += w * left[k];
        r += w * right[k];
    }
    const bool above = carry.seam && carry.past == Carry::above && carry.by <= -1 && high >= hi;
    const bool below = carry.seam && carry.past == Carry::below && carry.by >= 1 && low < lo;
    if (above || below) {
        CarryCache* cache = carry.cache;
        if (cache && (cache->file != left || cache->lo != lo || cache->hi != hi || cache->by != carry.by ||
                      cache->past != carry.past)) {
            cache->file = left;
            cache->lo = lo;
            cache->hi = hi;
            cache->by = carry.by;
            cache->past = carry.past;
            cache->made = 0;
        }
        const auto from = above ? std::max(hi, low) : low, to = above ? high : std::min(lo - 1, high);
        for (auto k = from; k <= to; ++k) {
            const auto j = above ? k - hi : lo - 1 - k;
            Frame x;
            if (cache && j < CarryCache::kFrames) {
                for (; cache->made <= j; ++cache->made)
                    cache->frames[static_cast<std::size_t>(cache->made)] =
                        carried(carry, left, right, lo, hi, above ? hi + cache->made : lo - 1 - cache->made);
                x = cache->frames[static_cast<std::size_t>(j)];
            } else {
                x = carried(carry, left, right, lo, hi, k);
            }
            const double w = kernel.at((static_cast<double>(k) - q) / widen);
            sum += w;
            l += w * x.left;
            r += w * x.right;
        }
    }
    const bool full = (first == low || below) && (last == high || above);
    const double norm = full && sum > 0 ? 1 / sum : 1 / widen;
    return {static_cast<float>(l * norm), static_cast<float>(r * norm)};
}

// The frames [lo, hi) of a file a read may take.
struct Bounds {
    std::ptrdiff_t lo = 0, hi = 0;
};

// A clip read at its frame `q`, `speed` times as fast as the file, from octave `octave` (0 the file itself, k its
// octaves[k - 1]), taking only the frames in `bounds`. An octave's samples are made from frames up to
// SampleReader::kLevelReach of its own samples away, so where a bound falls inside the file a read whose taps would
// take one made past it crosses down to the octave below over SampleReader::kLevelFade of that octave's samples, as the
// shared reader does; the file itself is cut exactly, or carried round a loop by `carry`. Nothing lies past the file's
// own ends.
template <int Radius>
Frame readClip(const Kernel<Radius>& kernel, const Planes& file, const std::vector<Planes>& octaves, int octave,
               Bounds bounds, double q, double speed, const Carry& carry = {}) noexcept HBA_NONBLOCKING {
    using Reader = hba::dsp::SampleReader;
    const auto n = std::ssize(file.left);
    const double room = std::min(bounds.lo > 0 ? q - static_cast<double>(bounds.lo) : kEndless,
                                 bounds.hi < n ? static_cast<double>(bounds.hi) - 1 - q : kEndless);
    const auto level = [&](int k) noexcept HBA_NONBLOCKING {
        const auto& planes = k ? octaves[static_cast<std::size_t>(k - 1)] : file;
        const std::ptrdiff_t below = (std::ptrdiff_t{1} << k) - 1;
        return read(kernel, planes.left.data(), planes.right.data(), (bounds.lo + below) >> k, (bounds.hi + below) >> k,
                    std::ldexp(q, -k), std::ldexp(speed, -k), k ? Carry{} : carry);
    };
    std::array<double, 8> weight{};
    int clear = std::clamp(octave, 0, static_cast<int>(std::min(octaves.size(), weight.size() - 1)));
    const int top = clear;
    for (; clear > 0; --clear) {
        const double taps = Radius * std::max(1.0, std::ldexp(speed, -clear));
        auto& w = weight[static_cast<std::size_t>(clear)];
        w = std::clamp((std::ldexp(room, -clear) - taps - Reader::kLevelReach) / Reader::kLevelFade, 0.0, 1.0);
        if (w >= 1)
            break;
    }
    Frame f = level(clear);
    for (int k = clear + 1; k <= top; ++k)
        if (const double w = weight[static_cast<std::size_t>(k)]; w > 0) {
            const Frame g = level(k);
            f.left += static_cast<float>(w) * (g.left - f.left);
            f.right += static_cast<float>(w) * (g.right - f.right);
        }
    return f;
}

// One read head of Classic's tape. Its window fades in over `in` and out over the last `out` of `len`
// frames; a cut fades it out from wherever it is.
struct Reader {
    bool active = false;
    int octave = 0;
    // A reader whose age is below zero waits that many frames before it starts.
    double pos = 0, age = 0, len = kEndless, in = 0, out = 0;
    double cutLeft = 0, cutLen = 0, cutFrom = 1;
    double gain() const noexcept HBA_NONBLOCKING {
        if (age < 0 || !(age < len))
            return 0;
        double g = 1;
        if (in > 0 && age < in)
            g *= rise(age / in);
        if (out > 0 && len - age < out)
            g *= rise((len - age) / out);
        if (cutLen > 0)
            g *= cutFrom * rise(cutLeft / cutLen);
        return g;
    }
    // Ends within `frames`, from the level it has now; never later than it would have.
    void cut(double frames) noexcept HBA_NONBLOCKING {
        if (!active)
            return;
        if (frames < 1) {
            active = false;
            return;
        }
        if ((cutLen > 0 && cutLeft <= frames) || len - age <= frames)
            return;
        cutFrom = cutLen > 0 ? cutFrom * rise(cutLeft / cutLen) : 1;
        cutLen = cutLeft = frames;
    }
    // One frame on, the head moving `by` frames of the file.
    void advance(double by) noexcept HBA_NONBLOCKING {
        if (age < 0) {
            age += 1;
            return;
        }
        pos += by;
        age += 1;
        if (cutLen > 0)
            cutLeft -= 1;
        if (!(age < len) || (cutLen > 0 && cutLeft <= 0))
            active = false;
    }
};

inline constexpr std::size_t kReaders = 8;

// The read heads a tape plays with, summed through their windows.
struct Readers {
    std::array<Reader, kReaders> all{};
    int lead = -1; // the tape now; the rest fade out

    // A free reader, else the quietest, reading from `at` in octave `octave`.
    int spawn(int octave, double at, double len, double in, double out, double delay = 0) noexcept HBA_NONBLOCKING {
        std::size_t slot = 0;
        double least = 2;
        for (std::size_t i = 0; i < kReaders; ++i) {
            if (!all[i].active) {
                slot = i;
                break;
            }
            if (const double g = all[i].gain(); g < least) {
                least = g;
                slot = i;
            }
        }
        auto& r = all[slot];
        r = Reader{};
        r.active = true;
        r.octave = octave;
        r.age = -delay;
        r.pos = at;
        r.len = std::max(1.0, len);
        r.in = std::clamp(in, 0.0, r.len);
        r.out = std::clamp(out, 0.0, r.len - r.in);
        return static_cast<int>(slot);
    }
    Reader* leader() noexcept HBA_NONBLOCKING {
        return lead >= 0 && all[static_cast<std::size_t>(lead)].active ? &all[static_cast<std::size_t>(lead)] : nullptr;
    }
    void cut(double frames) noexcept HBA_NONBLOCKING {
        for (auto& r : all)
            r.cut(frames);
    }
};

} // namespace kd::detail
