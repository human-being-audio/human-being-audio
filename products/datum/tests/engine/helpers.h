// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Rendering helpers shared by the engine tests.
#pragma once

#include "dt/engine.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace dt::test {

struct Hit {
    int at = 0;
    int slot = 0;
    float velocity = 0.95f;
};

struct Render {
    std::vector<float> left;
    std::vector<float> right;
};

struct Setup {
    Params params = Params::defaults();
    Patch patch{};
    double fs = 48000.0;
    int factor = 4;
    int block = 64;
    // Called before each block with the block's first sample: automation.
    void (*automate)(Params&, int) = nullptr;
};

// Renders `total` samples with the hits triggered at the start of the block that begins on each.
inline Render render(const Setup& s, const std::vector<Hit>& hits, int total, Engine* reuse = nullptr) {
    Engine local;
    Engine& eng = reuse != nullptr ? *reuse : local;
    eng.prepare(s.fs, s.block, s.factor);
    eng.setPatch(s.patch);
    Render out;
    out.left.assign(static_cast<std::size_t>(total), 0.0f);
    out.right.assign(static_cast<std::size_t>(total), 0.0f);
    Params p = s.params;
    for (int pos = 0; pos < total;) {
        int next = total;
        for (const auto& h : hits) {
            if (h.at == pos)
                eng.triggerSlot(h.slot, h.velocity);
            if (h.at > pos)
                next = std::min(next, h.at);
        }
        if (s.automate != nullptr)
            s.automate(p, pos);
        const int n = std::min(s.block, next - pos);
        eng.process(p, {172.0, 0.0, false}, out.left.data() + pos, out.right.data() + pos, n);
        pos += n;
    }
    return out;
}

inline double maxAbsDiff(const std::vector<float>& a, const std::vector<float>& b) {
    double m = 0.0;
    for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i)
        m = std::max(m, std::abs(static_cast<double>(a[i]) - static_cast<double>(b[i])));
    return m;
}

inline double peakOf(const std::vector<float>& a, std::size_t from = 0, std::size_t to = ~std::size_t{0}) {
    double m = 0.0;
    for (std::size_t i = from; i < std::min(a.size(), to); ++i)
        m = std::max(m, std::abs(static_cast<double>(a[i])));
    return m;
}

inline double rmsOf(const std::vector<float>& a, std::size_t from = 0, std::size_t to = ~std::size_t{0}) {
    double sum = 0.0;
    std::size_t n = 0;
    for (std::size_t i = from; i < std::min(a.size(), to); ++i, ++n)
        sum += static_cast<double>(a[i]) * static_cast<double>(a[i]);
    return n > 0 ? std::sqrt(sum / static_cast<double>(n)) : 0.0;
}

inline double toDb(double g) { return 20.0 * std::log10(std::max(g, 1.0e-12)); }

// A route in `routes`' first free slot.
inline void addRoute(ModRoutes& routes, ModSource source, ParamId dest, float amount, hba::dsp::MapCurve map = {}) {
    for (auto& r : routes) {
        if (r.active())
            continue;
        r.source = source;
        r.dest = *modDestFor(dest);
        r.amount = amount;
        r.map = map;
        return;
    }
}

} // namespace dt::test
