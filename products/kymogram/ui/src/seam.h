// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The loop's seam as a voice plays it in Classic Varispeed, one source sample at a time: what the deck draws.
#pragma once

#include "drawn.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace vn::ui::seam {

inline constexpr double kMostShown = 4096.0;

// The played signal either side of the seam, sample by sample, and the two signals the crossfade mixes.
struct Stream {
    std::vector<float> played, fadingOut, fadingIn; // NaN where nothing is drawn
    double shown = 0.0;                             // samples each side
    double fadeSamples = 0.0;
};

// How many samples are shown each side of the seam.
inline double shown(const Seam& seam, Direction dir) {
    const double len = seam.window.b - seam.window.a;
    const double period =
        dir == Direction::pingPong || dir == Direction::oneShot ? len : std::max(1.0, len - seam.fade);
    return std::clamp(std::floor(period), 8.0, kMostShown);
}

inline float readSource(const std::vector<float>& d, double pos) {
    const int n = static_cast<int>(d.size());
    if (n < 2 || pos < 0.0 || pos > static_cast<double>(n - 1))
        return 0.0f;
    const int i = std::min(static_cast<int>(pos), n - 2);
    const double f = pos - static_cast<double>(i);
    const double a = static_cast<double>(d[static_cast<std::size_t>(i)]);
    const double b = static_cast<double>(d[static_cast<std::size_t>(i + 1)]);
    return static_cast<float>(a + (b - a) * f);
}

inline Stream stream(const SampleData& s, const Params& p, int slice) {
    const auto dir = static_cast<Direction>(p.choice(ParamId::direction));
    Seam seam = seamOf(s, p, slice);
    Stream st;
    const auto& d = s.mips[0];
    const int n = static_cast<int>(shown(seam, dir));
    st.shown = static_cast<double>(n);
    st.fadeSamples = seam.fade > 1.0 ? seam.fade : 0.0;
    const auto count = static_cast<std::size_t>(2 * n);
    st.played.assign(count, 0.0f);
    st.fadingOut.assign(count, std::nanf(""));
    st.fadingIn.assign(count, std::nanf(""));
    const bool reverse = dir == Direction::reverse;
    double pos = reverse ? seam.window.a + static_cast<double>(n) : seam.window.b - static_cast<double>(n);
    int travel = reverse ? -1 : 1;
    bool done = false;
    for (std::size_t i = 0; i < count; ++i) {
        const auto [a, b] = seam.window;
        const double X = seam.fade;
        // How far the seam sends the head.
        const double jump = reverse ? std::max(1.0, (b - a) - X) : -std::max(1.0, b - X - seam.next.a);
        const double into = reverse ? a + X - pos : pos - (b - X);
        if (!done) {
            st.played[i] = readSource(d, pos);
            if (X > 1.0 && into >= 0.0 && into <= X) {
                const double g = loop::smoothstep(into / X);
                st.fadingOut[i] = st.played[i];
                st.fadingIn[i] = readSource(d, pos + jump);
                st.played[i] = static_cast<float>((1.0 - g) * static_cast<double>(st.fadingOut[i]) +
                                                  g * static_cast<double>(st.fadingIn[i]));
            }
        }
        pos += static_cast<double>(travel);
        switch (dir) {
        case Direction::forward:
            if (pos >= b)
                pos += jump;
            break;
        case Direction::step:
            if (pos >= b) {
                pos += jump;
                seam = seamOf(s, p, slice, seam.walked);
            }
            break;
        case Direction::reverse:
            if (pos < a)
                pos += jump;
            break;
        case Direction::pingPong:
            if (pos >= b) {
                pos = std::max(a, b - (pos - b));
                travel = -1;
            }
            break;
        case Direction::oneShot:
            done = done || pos >= b;
            break;
        case Direction::count:
            break;
        }
    }
    return st;
}

} // namespace vn::ui::seam
