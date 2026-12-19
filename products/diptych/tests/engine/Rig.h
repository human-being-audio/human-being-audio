// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the engine's tests share: a way to play it, signals to play, and its measured response.
#pragma once

#include "dp/circuit.h"
#include "dp/engine.h"

#include <hba/dsp/probe.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <memory>
#include <vector>

namespace rig {

using Complex = std::complex<double>;
using hba::dsp::FilterModel;
inline constexpr double kTwoPi = 6.28318530717958647692;

struct Stereo {
    std::vector<float> l, r;
    explicit Stereo(int frames = 0)
        : l(static_cast<std::size_t>(frames), 0.0f), r(static_cast<std::size_t>(frames), 0.0f) {}
    int frames() const { return static_cast<int>(l.size()); }
};

// Parameters with nothing moving: every modulator off (the engine is given no routes besides).
inline dp::Params still() {
    auto p = dp::Params::defaults();
    p[dp::ParamId::motion] = 0.0f;
    p[dp::ParamId::mod1On] = 0.0f;
    p[dp::ParamId::limit] = 0.0f;
    return p;
}
inline void setModel(dp::Params& p, int filter, FilterModel model) {
    p[dp::filterParam(filter, dp::FilterField::model)] = static_cast<float>(dp::modelChoice(model));
}
inline void setFilter(dp::Params& p, int filter, FilterModel model, float cutoffHz, float res, float shape = 0.5f) {
    setModel(p, filter, model);
    p[dp::filterParam(filter, dp::FilterField::cutoff)] = cutoffHz;
    p[dp::filterParam(filter, dp::FilterField::res)] = res;
    p[dp::filterParam(filter, dp::FilterField::shape)] = shape;
}
inline void setRouting(dp::Params& p, dp::Routing routing) { p[dp::ParamId::routing] = static_cast<float>(routing); }

inline std::unique_ptr<dp::Engine> makeEngine(double rate, int factor, const dp::ModRoutes& routes = {}) {
    auto engine = std::make_unique<dp::Engine>();
    engine->prepare(rate, factor);
    engine->setRoutes(routes);
    return engine;
}

// Plays `in` through `engine` in blocks of `block`, the transport stopped.
inline Stereo play(dp::Engine& engine, const dp::Params& params, const Stereo& in, int block = 256) {
    Stereo out = in;
    for (int pos = 0; pos < in.frames(); pos += block) {
        const int n = std::min(block, in.frames() - pos);
        engine.process(params, dp::Transport{120.0, 0.0, false}, out.l.data() + pos, out.r.data() + pos, n);
    }
    return out;
}
inline Stereo play(const dp::Params& params, const Stereo& in, double rate = 48000.0, int factor = 4,
                   const dp::ModRoutes& routes = {}) {
    const auto engine = makeEngine(rate, factor, routes);
    return play(*engine, params, in);
}

inline Stereo sine(int frames, double hz, double amplitude, double rate = 48000.0, double rightSign = 1.0) {
    Stereo s(frames);
    for (int i = 0; i < frames; ++i) {
        const double v = amplitude * std::sin(kTwoPi * hz * static_cast<double>(i) / rate);
        s.l[static_cast<std::size_t>(i)] = static_cast<float>(v);
        s.r[static_cast<std::size_t>(i)] = static_cast<float>(rightSign * v);
    }
    return s;
}

// Pink noise (Paul Kellet's filter on white) at `rmsDb` dBFS, the two channels unlike.
inline Stereo pink(int frames, double rmsDb, std::uint32_t seed = 0x1234abcdu) {
    Stereo s(frames);
    for (auto* channel : {&s.l, &s.r}) {
        double b0 = 0, b1 = 0, b2 = 0, sum = 0.0;
        std::vector<double> raw(static_cast<std::size_t>(frames));
        for (auto& v : raw) {
            seed = seed * 1664525u + 1013904223u;
            const double white = static_cast<double>(seed >> 8) * (2.0 / 16777216.0) - 1.0;
            b0 = 0.99765 * b0 + white * 0.0990460;
            b1 = 0.96300 * b1 + white * 0.2965164;
            b2 = 0.57000 * b2 + white * 1.0526913;
            v = b0 + b1 + b2 + white * 0.1848;
            sum += v * v;
        }
        const double scale = std::pow(10.0, rmsDb / 20.0) / std::sqrt(sum / std::max(1, frames));
        for (std::size_t i = 0; i < raw.size(); ++i)
            (*channel)[i] = static_cast<float>(raw[i] * scale);
    }
    return s;
}

inline double rmsDb(const std::vector<float>& x, int from = 0) {
    double sum = 0.0;
    for (std::size_t i = static_cast<std::size_t>(from); i < x.size(); ++i)
        sum += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    const auto n = std::max<std::size_t>(1, x.size() - static_cast<std::size_t>(from));
    return 10.0 * std::log10(std::max(sum / static_cast<double>(n), 1.0e-30));
}
inline double peak(const std::vector<float>& x, int from = 0) {
    double m = 0.0;
    for (std::size_t i = static_cast<std::size_t>(from); i < x.size(); ++i)
        m = std::max(m, std::abs(static_cast<double>(x[i])));
    return m;
}
// The largest jump between two samples in a row.
inline double maxStep(const std::vector<float>& x, int from = 1) {
    double m = 0.0;
    for (std::size_t i = static_cast<std::size_t>(std::max(1, from)); i < x.size(); ++i)
        m = std::max(m, std::abs(static_cast<double>(x[i]) - static_cast<double>(x[i - 1])));
    return m;
}
inline double dbOf(Complex h) { return 20.0 * std::log10(std::max(std::abs(h), 1.0e-12)); }

// The engine's impulse response: opposite impulses through two engines and the difference kept, so what a model
// adds of its own (the ladders' noise floor, even-order colour) cancels and its linear part is left. `rightSign`
// -1 feeds the side alone. The left output.
inline std::vector<double> impulse(const dp::Params& params, const dp::ModRoutes& routes, double rate, int factor,
                                   int frames, double rightSign = 1.0, int note = -1, bool rightOut = false,
                                   double level = 0.02) {
    std::vector<double> response(static_cast<std::size_t>(frames));
    std::array<std::unique_ptr<dp::Engine>, 2> engines{makeEngine(rate, factor, routes),
                                                       makeEngine(rate, factor, routes)};
    std::array<Stereo, 2> out{Stereo(frames), Stereo(frames)};
    for (std::size_t e = 0; e < 2; ++e) {
        const double sign = e == 0 ? 1.0 : -1.0;
        out[e].l[0] = static_cast<float>(sign * level);
        out[e].r[0] = static_cast<float>(sign * level * rightSign);
        if (note >= 0)
            engines[e]->noteOn(note);
        out[e] = play(*engines[e], params, out[e]);
    }
    for (std::size_t i = 0; i < response.size(); ++i) {
        const auto& a = rightOut ? out[0].r : out[0].l;
        const auto& b = rightOut ? out[1].r : out[1].l;
        response[i] = (static_cast<double>(a[i]) - static_cast<double>(b[i])) / (2.0 * level);
    }
    return response;
}

// The engine's response in a channel (0: the left, or the mid under Mid/Side; 1: the right, or the side), as
// a ratio to what it plays with Mix at 0 and Output at 0 dB: the oversamplers' and the limiter's own trip, which the
// dry signal takes too, divides out.
class Measured {
  public:
    Measured(const dp::Params& params, const dp::ModRoutes& routes, double rate, int factor, int channel,
             double seconds = 1.5, int note = -1)
        : rate_(rate) {
        const bool midSide = static_cast<dp::Routing>(params.choice(dp::ParamId::routing)) == dp::Routing::midSide;
        const int frames = static_cast<int>(seconds * rate);
        // The right channel is read from the right output; the side by feeding the side alone and reading the left.
        const double rightSign = midSide && channel == 1 ? -1.0 : 1.0;
        const bool rightOut = !midSide && channel == 1;
        auto dry = params;
        dry[dp::ParamId::mix] = 0.0f;
        dry[dp::ParamId::outputGain] = 0.0f; // Output is the level of what leaves, the dry too
        wet_ = impulse(params, routes, rate, factor, frames, rightSign, note, rightOut);
        dry_ = impulse(dry, routes, rate, factor, frames, rightSign, note, rightOut);
    }
    Complex at(double hz) const {
        return hba::dsp::probe::spectrumAt(wet_.data(), wet_.size(), hz, rate_) /
               hba::dsp::probe::spectrumAt(dry_.data(), dry_.size(), hz, rate_);
    }

  private:
    double rate_;
    std::vector<double> wet_, dry_;
};

} // namespace rig
