// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/DrumHits.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <numbers>
#include <string_view>
#include <vector>

namespace livecut::engine::testing {

// A drum break whose every strike is known by name, so a test can say what a slice really holds.
struct LabelledBreak {
    enum class Kit { acoustic, machine, bright };
    // Bars in 16ths: K kick, S snare, s a snare played ahead of its line, B a snare on a kick, g ghost snare, h hat, . nothing. A hat also
    // plays with every kick and snare on an eighth.
    struct Strike {
        std::int64_t at;
        char drum;
    };
    static constexpr int rate = 48000, kAhead = rate / 100;

    int sixteenth;
    std::vector<Strike> strikes;
    std::vector<float> samples;

    LabelledBreak(Kit kit, const std::vector<std::string_view>& bars, double bassGain = 0, int step = 4186)
        : sixteenth(step) {
        std::int64_t from = 0;
        for (const auto bar : bars) {
            for (std::size_t i = 0; i < bar.size(); ++i) {
                const auto at = from + static_cast<std::int64_t>(i) * sixteenth;
                if (bar[i] == 's')
                    strikes.push_back({at - kAhead, 'S'});
                else if (bar[i] != '.')
                    strikes.push_back({at, bar[i]});
            }
            from += static_cast<std::int64_t>(bar.size()) * sixteenth;
        }
        samples.resize(static_cast<std::size_t>(from));
        for (const auto& s : strikes)
            strike(kit, s);
        for (std::size_t i = 0; i < samples.size(); ++i)
            samples[i] += static_cast<float>(
                bassGain * std::sin(2 * std::numbers::pi * 43.65 * static_cast<double>(i) / rate));
    }

    // What was struck at a frame the engine calls a hit, or a dot.
    char struckAt(std::int64_t frame) const {
        for (const auto& s : strikes)
            if (std::llabs(frame - s.at) < rate / 100)
                return s.drum;
        return '.';
    }

  private:
    std::uint32_t state = 99;
    double noise() {
        state = state * 1664525u + 1013904223u;
        return static_cast<double>(static_cast<std::int32_t>(state)) / 2147483648.;
    }
    template <typename Voice> void add(std::int64_t at, double seconds, Voice voice) {
        for (int i = 0; i < static_cast<int>(seconds * rate) && at + i < std::ssize(samples); ++i)
            samples[static_cast<std::size_t>(at + i)] += static_cast<float>(voice(static_cast<double>(i) / rate));
    }
    void strike(Kit kit, Strike s) {
        constexpr double turn = 2 * std::numbers::pi;
        const double ring = kit == Kit::acoustic ? 1. : kit == Kit::machine ? 1.6 : .7;
        const bool ghost = s.drum == 'g';
        if (s.drum == 'K' || s.drum == 'B') {
            const double hz = kit == Kit::acoustic ? 62 : kit == Kit::machine ? 48 : 70;
            add(s.at, .3, [&](double t) {
                return .8 * std::exp(-t / (.09 * ring)) *
                           std::sin(turn * (hz * t + 2.6 * (1 - std::exp(-t / .022)))) +
                       .12 * std::exp(-t / .002) * noise();
            });
        }
        if (s.drum == 'S' || s.drum == 'B' || ghost) {
            const double hz = kit == Kit::acoustic ? 190 : kit == Kit::machine ? 180 : 230;
            const double wires = kit == Kit::bright ? .55 : .4, level = ghost ? .13 : 1;
            double last = 0;
            add(s.at, .25, [&](double t) {
                const double white = noise();
                last += .55 * (white - last);
                return level * (wires * std::exp(-t / (.07 * ring)) * (kit == Kit::bright ? white : last) +
                                .32 * std::exp(-t / .05) * std::sin(turn * hz * t));
            });
        }
        const bool eighth = s.at % (2 * sixteenth) == 0;
        if (s.drum == 'h' || (eighth && !ghost)) {
            double last = 0;
            add(s.at, .1, [&](double t) {
                const double white = noise(), high = white - last;
                last = white;
                return .13 * std::exp(-t / .022) * high;
            });
        }
    }
};

} // namespace livecut::engine::testing
