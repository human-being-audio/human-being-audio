// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "kd/engine.h"
#include <hba/dsp/control.h>
#include <hba/dsp/hit_grid.h>
#include <hba/dsp/partial_model.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <mutex>
#include <numeric>
#include <vector>

namespace kd::detail {
constexpr int kMaximumRate = 768000;
inline bool validRate(double rate) { return rate >= 8000 && rate <= kMaximumRate; }

struct Frame {
    float left = 0, right = 0;
    bool silent() const noexcept HBA_NONBLOCKING { return left == 0 && right == 0; }
};

// A clip as two planes, as the sampler reads it and its engines take it (kd::SampleView).
struct Planes {
    std::vector<float> left, right;
    std::size_t size() const noexcept HBA_NONBLOCKING { return left.size(); }
};

// Additive's model of a clip, made once on a worker after the clip is published (kd::analysePartials). The audio
// thread plays it once `ready` holds it; `progress` is how far its analysis is, 0..1. A print's worker may ask for the
// model while the browser's makes it, so the one that makes it holds `making`.
struct PartialSlot {
    std::mutex making;
    std::unique_ptr<const hba::dsp::PartialModel> made;
    std::atomic<const hba::dsp::PartialModel*> ready{};
    std::atomic<float> progress{};
};

// Spectral's picture of a clip (kd::measureSpectrum), made once on a worker after the clip is published, as the
// partials are.
struct SpectrumSlot {
    std::mutex making;
    std::unique_ptr<const hba::dsp::hit::Cells> made;
    std::atomic<const hba::dsp::hit::Cells*> ready{};
};

struct PreparedClip {
    // The player's, frame by frame. The sampler moves it into `planes`.
    std::vector<Frame> audio;
    // The sampler's: the clip in two planes, and an octave lower at a time, each band-limited below its own Nyquist,
    // which a fast read takes.
    Planes planes;
    std::vector<Planes> octaves;
    std::uint64_t token = 0;
    float matchRatio = 1.f;
    // 1 for a mono file (both planes hold it): the shared engines read one side, and Additive's model has one.
    int channels = 2;
    // Shared as const: only the worker that analyses the clip writes them, once each.
    mutable PartialSlot partials;
    mutable SpectrumSlot spectrum;
};

// Windowed sinc at the narrower Nyquist. Common integer sample rates cycle through a small exact
// set of fractional delays. For other ratios interpolate adjacent phases from the same table.
class Resampler {
  public:
    void configure(double source, double target) {
        if (source == source_ && target == target_)
            return;
        const double ratio = std::min(1.0, target / source);
        // At 44.1 kHz the transition band runs from 20 kHz to Nyquist. A four-term
        // Blackman-Harris window needs about four bins on each side of the cutoff.
        const double cutoff = 0.954 * ratio;
        radius_ = 8 * static_cast<int>(std::ceil(11.0 / ratio));
        phases_ = static_cast<int>(std::ceil(1024.0 * ratio));
        exact_ = false;
        if (source == std::floor(source) && target == std::floor(target)) {
            const int period = static_cast<int>(target) / std::gcd(static_cast<int>(target), static_cast<int>(source));
            exact_ = period <= phases_;
            phases_ = std::min(phases_, period);
        }
        table_.resize(static_cast<std::size_t>((phases_ + 1) * 2 * radius_));
        for (int phase = 0; phase <= phases_; ++phase) {
            auto* weights = table_.data() + phase * 2 * radius_;
            double sum = 0;
            for (int j = 0; j < 2 * radius_; ++j) {
                const double x = j - radius_ + 1 - static_cast<double>(phase) / phases_;
                const double w = hba::dsp::kPi * x / radius_;
                const double window =
                    0.35875 + 0.48829 * std::cos(w) + 0.14128 * std::cos(2.0 * w) + 0.01168 * std::cos(3.0 * w);
                const double t = hba::dsp::kPi * cutoff * x;
                const double weight = window * (t == 0 ? 1.0 : std::sin(t) / t);
                sum += weight;
                weights[j] = static_cast<float>(weight);
            }
            for (int j = 0; j < 2 * radius_; ++j)
                weights[j] = static_cast<float>(weights[j] / sum);
        }
        source_ = source;
        target_ = target;
    }

    Frame at(std::span<const float> left, std::span<const float> right, double index) const {
        const auto centre = static_cast<std::ptrdiff_t>(index);
        const double phase = (index - static_cast<double>(centre)) * phases_;
        const auto start = centre - radius_ + 1;
        const auto from = std::max<std::ptrdiff_t>(0, -start);
        const auto to = std::min<std::ptrdiff_t>(2 * radius_, std::ssize(left) - start);
        const int lower = exact_ ? static_cast<int>(phase + 0.5) : std::min(static_cast<int>(phase), phases_ - 1);
        const auto* a = table_.data() + lower * 2 * radius_;
        const auto convolve = [&](const float* weights) {
            const auto offset = start + from;
            auto result = dot(left.data() + offset, right.data() + offset, weights + from, to - from);
            // Extend the two endpoints. Adding a step to zero here would ring into the hit.
            if (from > 0) {
                const auto sum = std::accumulate(weights, weights + from, 0.0f);
                result.left += left.front() * sum;
                result.right += right.front() * sum;
            }
            if (to < 2 * radius_) {
                const auto sum = std::accumulate(weights + to, weights + 2 * radius_, 0.0f);
                result.left += left.back() * sum;
                result.right += right.back() * sum;
            }
            return result;
        };
        const auto v = convolve(a);
        if (exact_)
            return v;
        const auto b = convolve(a + 2 * radius_);
        const float t = static_cast<float>(phase - lower);
        return {v.left + t * (b.left - v.left), v.right + t * (b.right - v.right)};
    }

    template <typename Valid>
    bool decode(PreparedClip& clip, Audition sound, double target, Valid valid, double pitch = 1) {
        auto [left, right, sourceRate, gain] = sound;
        if (left.empty() || (!right.empty() && right.size() != left.size()) || !validRate(sourceRate) ||
            !validRate(target) || !std::isfinite(gain) || gain < 0)
            return false;
        sourceRate *= pitch;
        const double frames = std::max(1.0, std::round(static_cast<double>(left.size()) * target / sourceRate));
        if (frames > std::numeric_limits<int>::max())
            return false;
        if (right.empty())
            right = left;
        if (sourceRate != target)
            configure(sourceRate, target);
        clip.audio.resize(static_cast<std::size_t>(frames));
        for (std::size_t i = 0; i < clip.audio.size(); ++i) {
            if ((i % 256) == 0 && !valid())
                return false;
            auto value = sourceRate == target ? Frame{left[i], right[i]}
                                              : at(left, right, static_cast<double>(i) * sourceRate / target);
            value.left *= gain;
            value.right *= gain;
            if (!std::isfinite(value.left) || !std::isfinite(value.right))
                return false;
            clip.audio[i] = value;
        }
        return valid();
    }

  private:
    static Frame dot(const float* left, const float* right, const float* weights, std::ptrdiff_t count) {
        std::array<float, 16> l{}, r{};
        std::ptrdiff_t j = 0;
        for (; j + 16 <= count; j += 16) {
            for (std::size_t k = 0; k < 16; ++k) {
                const auto i = static_cast<std::size_t>(j) + k;
                l[k] += left[i] * weights[i];
                r[k] += right[i] * weights[i];
            }
        }
        for (; j < count; ++j) {
            l[0] += left[j] * weights[j];
            r[0] += right[j] * weights[j];
        }
        return {std::reduce(l.begin(), l.end(), 0.0f), std::reduce(r.begin(), r.end(), 0.0f)};
    }

    bool exact_ = false;
    double source_ = 0, target_ = 0;
    int radius_ = 0, phases_ = 0;
    std::vector<float> table_;
};

} // namespace kd::detail
