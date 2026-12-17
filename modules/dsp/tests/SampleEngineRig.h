// SPDX-License-Identifier: GPL-3.0-or-later
// Plays a sample engine the way a caller does, call by call, for the engines' tests.
#pragma once

#include "SampleHits.h"

#include <hba/dsp/sample_view.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace hba::dsp::test {

struct Take {
    std::vector<float> left, right;
};

// Calls the engine `frames` samples in calls of `chunk`, moving the head by its step after each call (wrapped at
// the view's loop) unless `each` moves it; `each` may also change the view, the head, the pitch or the params.
template <class Engine> struct Rig {
    using Params = typename Engine::Params;
    std::unique_ptr<Engine> engine = std::make_unique<Engine>();
    Params params{};
    double rate = 48000.0;
    double pitch = 1.0;
    std::uint32_t seed = 1;

    explicit Rig(double outputRate = 48000.0, double maxRate = 192000.0) : rate(outputRate) {
        engine->prepare(maxRate);
    }

    template <class Each>
    Take play(SampleView view, SampleHead head, std::size_t frames, int chunk, bool mono, Each&& each) {
        Take t;
        t.left.assign(frames, 0.0f);
        t.right.assign(frames, 0.0f);
        engine->start(view, head, rate, seed);
        int call = 0;
        for (std::size_t at = 0; at < frames; at += static_cast<std::size_t>(chunk), ++call) {
            const int n = static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(chunk), frames - at));
            each(call, at, view, head);
            engine->render(view, head, rate, pitch, params, t.left.data() + at, mono ? nullptr : t.right.data() + at,
                           n);
            head.position += head.step * n;
            const LoopSpan loop = loopSpan(view);
            if (loop.active() && inLoop(loop, head.position - head.step * n))
                head.position = foldIntoLoop(loop, head.position);
        }
        if (mono)
            t.right = t.left;
        return t;
    }

    Take play(const SampleView& view, SampleHead head, std::size_t frames, int chunk = 32, bool mono = false) {
        return play(view, head, frames, chunk, mono, [](int, std::size_t, SampleView&, SampleHead&) {});
    }
};

// The largest step a sampler cell allows a 0.5 sine at 110 Hz: nine times its own, at pitch 1.
inline constexpr double kCellStepBound = 0.064;

// A 0.5 sine at 110 Hz played round a loop while First (0), End (1) or the loop (2) moves every call, the caller
// folding the head into the loop (or turning it at a ping-pong loop's ends) as a sampler cell does: the largest
// step between two samples.
template <class Engine>
double largestStepWhileMoving(int moving, LoopWrap wrap, double step, double semitones, double rate = 48000.0) {
    constexpr double tau = 2.0 * 3.14159265358979323846;
    const std::vector<float> x = sine(110.0, rate, 6.0);
    SampleView v = monoView(x, rate);
    v.wrap = wrap;
    v.loopA = rate;
    v.loopB = 1.5 * rate;
    Engine engine;
    engine.prepare(rate);
    double pos = 50000.0 / 48000.0 * rate;
    engine.start(v, {pos, step}, rate, 7);
    const typename Engine::Params p{};
    std::array<float, 32> l{}, r{};
    float last = 0.0f, most = 0.0f;
    for (std::size_t at = 0; at < static_cast<std::size_t>(2.0 * rate); at += l.size()) {
        const double t = static_cast<double>(at) / rate;
        if (moving == 0)
            v.first = static_cast<std::size_t>((24000.0 + 23000.0 * std::sin(tau * 0.37 * t)) / 48000.0 * rate);
        if (moving == 1)
            v.frames = static_cast<std::size_t>(static_cast<double>(x.size()) -
                                                (70000.0 - 60000.0 * std::sin(tau * 0.41 * t)) / 48000.0 * rate);
        if (moving == 2) {
            v.loopA = (48000.0 + 12000.0 * std::sin(tau * 0.43 * t)) / 48000.0 * rate;
            v.loopB = v.loopA + (9000.0 + 6000.0 * std::sin(tau * 0.29 * t)) / 48000.0 * rate;
        }
        const LoopSpan loop = loopSpan(v);
        if (wrap == LoopWrap::loop) {
            pos = foldIntoLoop(loop, pos);
        } else if (const double a = loop.a - kPingPongTurn, b = loop.b - kPingPongTurn; pos > b) {
            pos = std::max(a, 2.0 * b - pos);
            step = -std::abs(step);
        } else if (pos < a) {
            pos = std::min(b, 2.0 * a - pos);
            step = std::abs(step);
        }
        engine.render(v, {pos, step}, rate, std::exp2(semitones / 12.0), p, l.data(), r.data(),
                      static_cast<int>(l.size()));
        for (const float y : l) {
            if (at > 0)
                most = std::max(most, std::abs(y - last));
            last = y;
        }
        pos += step * static_cast<double>(l.size());
    }
    return most;
}

// The level of a sine at `hz` in y[from, to) (a least-squares fit).
inline double toneLevel(const std::vector<float>& y, std::size_t from, std::size_t to, double hz, double rate) {
    std::complex<double> acc{};
    for (std::size_t i = from; i < to; ++i)
        acc += static_cast<double>(y[i]) *
               std::polar(1.0, -2.0 * 3.14159265358979323846 * hz * static_cast<double>(i) / rate);
    return 2.0 * std::abs(acc) / static_cast<double>(to - from);
}

// The strongest frequency within 10% of `guess`, to a 2000th of it.
inline double strongest(const std::vector<float>& y, std::size_t from, std::size_t to, double guess, double rate) {
    double best = 0.0, at = guess;
    for (double f = guess * 0.9; f < guess * 1.1; f += guess * 0.0005)
        if (const double l = toneLevel(y, from, to, f, rate); l > best) {
            best = l;
            at = f;
        }
    return at;
}

// A tone's mean period in y[from, to), in samples: between its first and last rising zero crossing, each placed
// between the samples either side of it. 0 where it crosses fewer than twice.
inline double meanPeriod(const std::vector<float>& y, std::size_t from, std::size_t to) {
    double first = -1.0, last = -1.0;
    int crossings = 0;
    for (std::size_t i = from + 1; i < to && i < y.size(); ++i)
        if (y[i - 1] < 0.0f && y[i] >= 0.0f) {
            const double x = static_cast<double>(i - 1) + static_cast<double>(y[i - 1] / (y[i - 1] - y[i]));
            if (crossings++ == 0)
                first = x;
            last = x;
        }
    return crossings > 1 ? (last - first) / (crossings - 1) : 0.0;
}

inline double peakAbs(const std::vector<float>& y, std::size_t from, std::size_t to) {
    double p = 0.0;
    for (std::size_t i = from; i < to && i < y.size(); ++i)
        p = std::max(p, static_cast<double>(std::abs(y[i])));
    return p;
}

inline bool allFinite(const Take& t, double bound) {
    for (std::size_t i = 0; i < t.left.size(); ++i)
        if (!std::isfinite(t.left[i]) || !std::isfinite(t.right[i]) || std::abs(t.left[i]) > bound ||
            std::abs(t.right[i]) > bound)
            return false;
    return true;
}

// A sawtooth rising over each period and falling at once: read backwards it falls and rises at once.
inline std::vector<float> saw(double hz, double rate, double seconds, double amplitude = 0.4) {
    std::vector<float> x(static_cast<std::size_t>(seconds * rate));
    for (std::size_t i = 0; i < x.size(); ++i) {
        double s = 0.0;
        for (int h = 1; h <= 12; ++h)
            s += std::sin(2.0 * 3.14159265358979323846 * hz * h * static_cast<double>(i) / rate) / h;
        x[i] = static_cast<float>(-amplitude * 0.6 * s);
    }
    return x;
}

// Which way a sawtooth runs in y: the third moment of its differences, negative where it rises slowly and falls at
// once, positive where it falls slowly and rises at once.
inline double sawDirection(const std::vector<float>& y, std::size_t from, std::size_t to) {
    double m2 = 0.0, m3 = 0.0;
    for (std::size_t i = from + 1; i < to; ++i) {
        const double d = static_cast<double>(y[i]) - static_cast<double>(y[i - 1]);
        m2 += d * d;
        m3 += d * d * d;
    }
    return m2 > 0.0 ? m3 / std::pow(m2, 1.5) * std::sqrt(static_cast<double>(to - from)) : 0.0;
}

} // namespace hba::dsp::test
