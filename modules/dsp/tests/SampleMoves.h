// SPDX-License-Identifier: GPL-3.0-or-later
// A caller moving First, End and the loop under a sample engine while it plays, and spoiling the frames it gave up
// once the view lets it, for the engines' tests.
#pragma once

#include "SampleHits.h"

#include <hba/dsp/sample_view.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <vector>

namespace hba::dsp::test {

// A file's frames [from, to) a caller gave up at a call.
struct GivenUp {
    std::size_t from = 0, to = 0;
    int call = 0;
};

// `clean` played while First, End and a loop whose ends lie between frames move, as a sampler cell moves them: the
// loop every 8 calls, the bounds every 3 (now 40 frames beside the loop, now on its ends), so the bounds also move
// under a loop that stays. The caller folds the head into the loop or turns it at a ping-pong loop's ends, and with
// no loop jumps it back inside the bounds. Every frame a move gives up is spoiled (NaN) once its crossing and the call
// it began in are over, as the view allows, and given back before a move takes it in again. `viewOf` gives the
// engine's view of a SampleView. How many samples were not finite; `spoiled`, how many ranges were spoiled, and
// `loudest`, the largest finite sample.
template <class Engine, class ViewOf>
int nonFiniteWhileMoving(const std::vector<float>& clean, const typename Engine::Params& p, LoopWrap wrap, double step,
                         double semitones, ViewOf&& viewOf, int& spoiled, float& loudest, double rate = 48000.0) {
    constexpr double tau = 2.0 * 3.14159265358979323846;
    constexpr int chunk = 32;
    constexpr std::array<std::size_t, 4> beside{40, 0, 7, 1};
    std::vector<float> x = clean;
    SampleView v = monoView(x, rate);
    v.wrap = wrap;
    auto engine = std::make_unique<Engine>();
    engine->prepare(rate);
    const double scale = rate / 48000.0;
    const int crossing = static_cast<int>(std::ceil((kSampleCrossSeconds * rate + chunk) / chunk));
    std::vector<GivenUp> pending, spoilt;
    const auto giveBack = [&](std::size_t from, std::size_t to) {
        for (auto* list : {&pending, &spoilt}) {
            std::vector<GivenUp> kept;
            for (const GivenUp& g : *list) {
                const std::size_t a = std::max(g.from, from), b = std::min(g.to, to);
                if (a >= b) {
                    kept.push_back(g);
                    continue;
                }
                std::copy(clean.begin() + static_cast<std::ptrdiff_t>(a),
                          clean.begin() + static_cast<std::ptrdiff_t>(b), x.begin() + static_cast<std::ptrdiff_t>(a));
                if (g.from < a)
                    kept.push_back({g.from, a, g.call});
                if (b < g.to)
                    kept.push_back({b, g.to, g.call});
            }
            *list = std::move(kept);
        }
    };
    double pos = 52000.0 * scale, a = 0.0, b = 0.0;
    int bad = 0;
    spoiled = 0;
    loudest = 0.0f;
    std::array<float, chunk> l{}, r{};
    const auto calls = static_cast<int>(1.5 * rate) / chunk;
    for (int c = 0; c < calls; ++c) {
        if (c % 8 == 0) {
            const double t = c * static_cast<double>(chunk) / rate;
            a = (50000.0 + 8000.0 * std::sin(tau * 0.43 * t)) * scale + 0.13 + 0.0883 * (c / 8 % 7);
            b = a + (4000.0 + 3000.0 * std::sin(tau * 0.29 * t)) * scale + 0.37;
        }
        const std::size_t first = static_cast<std::size_t>(std::floor(a)) - beside[static_cast<std::size_t>(c / 3 % 4)];
        const std::size_t frames =
            static_cast<std::size_t>(std::ceil(b)) + beside[static_cast<std::size_t>((c / 3 + 1) % 4)];
        if (first > v.first)
            pending.push_back({v.first, std::min(first, v.frames), c});
        if (frames < v.frames)
            pending.push_back({std::max(frames, v.first), v.frames, c});
        giveBack(first, frames);
        v.first = first;
        v.frames = frames;
        v.loopA = a;
        v.loopB = b;
        for (auto it = pending.begin(); it != pending.end();) {
            if (c - it->call < crossing) {
                ++it;
                continue;
            }
            std::fill(x.begin() + static_cast<std::ptrdiff_t>(it->from),
                      x.begin() + static_cast<std::ptrdiff_t>(it->to), std::numeric_limits<float>::quiet_NaN());
            spoilt.push_back(*it);
            ++spoiled;
            it = pending.erase(it);
        }
        const LoopSpan loop = loopSpan(v);
        if (loop.wrap == LoopWrap::loop) {
            pos = foldIntoLoop(loop, pos);
        } else if (loop.wrap == LoopWrap::pingPong) {
            const double from = loop.a - kPingPongTurn, to = loop.b - kPingPongTurn;
            if (pos > to) {
                pos = std::max(from, 2.0 * to - pos);
                step = -std::abs(step);
            } else if (pos < from) {
                pos = std::min(to, 2.0 * from - pos);
                step = std::abs(step);
            }
        } else if (pos < static_cast<double>(first) || pos >= static_cast<double>(frames) - 1.0) {
            pos = step > 0.0 ? static_cast<double>(first) + 1.0 : static_cast<double>(frames) - 2.0;
        }
        if (c == 0)
            engine->start(viewOf(v), {pos, step}, rate, 7);
        engine->render(viewOf(v), {pos, step}, rate, std::exp2(semitones / 12.0), p, l.data(), r.data(), chunk);
        for (const auto& side : {l, r})
            for (const float y : side) {
                if (!std::isfinite(y))
                    ++bad;
                else
                    loudest = std::max(loudest, std::abs(y));
            }
        pos += step * chunk;
    }
    return bad;
}

} // namespace hba::dsp::test
