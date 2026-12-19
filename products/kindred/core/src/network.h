// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "kd/features.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>
#include <stdexcept>
#include <vector>

#if defined(__APPLE__)
#include <Accelerate/Accelerate.h>
#endif

namespace kd::net {

using Index = std::size_t;
using Values = std::span<const float>;

inline Values take(Values& v, Index n) {
    if (v.size() < n)
        throw std::invalid_argument("Incomplete Kindred weights");
    const auto part = v.first(n);
    v = v.subspan(n);
    return part;
}

inline float sumLog(Values x) {
    const float high = *std::max_element(x.begin(), x.end());
    float total = 0;
    for (float a : x)
        total += std::exp(a - high);
    return high + std::log(total);
}

inline void center(std::span<float> x, float mass = 0.0f) {
    const float delta = mass - sumLog(x);
    for (auto& t : x)
        t += delta;
}

inline void normalize(std::span<float> v, float scale = 1.0f) {
    float e = std::inner_product(v.begin(), v.end(), v.begin(), 0.f);
    if (!(e > 1.e-16f) || !std::isfinite(e))
        throw std::invalid_argument("Unusable sample descriptor");
    e = scale / std::sqrt(e);
    for (auto& t : v)
        t *= e;
}

struct Linear {
    Values weight, bias;
    Linear(Values& v, Index in, Index out) : weight(take(v, in * out)), bias(take(v, out)) {}
    void compute(const float* input, float* dst) const {
        const Index n = bias.size(), k = weight.size() / n;
#if defined(__APPLE__)
        cblas_sgemv(CblasRowMajor, CblasNoTrans, static_cast<int>(n), static_cast<int>(k), 1.f, weight.data(),
                    static_cast<int>(k), input, 1, 0.f, dst, 1);
        for (Index i = 0; i < n; ++i)
            dst[i] += bias[i];
#else
        for (Index i = 0; i < n; ++i) {
            const auto* w = weight.data() + i * k;
            dst[i] = std::inner_product(w, w + k, input, bias[i]);
        }
#endif
    }
};

struct Head {
    Linear first, second;
    Head(Values& v, Index in, Index hidden, Index out) : first(v, in, hidden), second(v, hidden, out) {}
    void compute(const float* input, float* dst, bool activate = true) const {
        std::array<float, 176> tmp;
        first.compute(input, tmp.data());
        if (activate)
            for (Index i = 0; i < first.bias.size(); ++i)
                tmp[i] /= 1.f + std::exp(-tmp[i]);
        second.compute(tmp.data(), dst);
    }
};

struct Conv {
    Index channels, kernel, sy, sx;
    Values weight, bias;
    Conv(Values& v, Index c, Index out, Index strideY, Index strideX, Index size = 3)
        : channels(c), kernel(size), sy(strideY), sx(strideX), weight(take(v, size * size * c * out)),
          bias(take(v, out)) {}
};

using Stack = std::array<Conv, 8>;

struct Map {
    const float* pixels;
    Index rows, columns, depth;
    float at(Index y, Index x, Index c) const { return pixels[(y * columns + x) * depth + c]; }
};

class Workspace {
  public:
    Map run(const Features& f, const Stack& stack);

  private:
    // Two channels, 96 bands and 100 frames. The widest activation is 20 x 96 x 100.
    std::vector<float> even = std::vector<float>(192000), odd = std::vector<float>(192000);
    std::vector<float> patches = std::vector<float>(432000), activation = std::vector<float>(192000);
    void convolve(const Map& m, const Conv& layer, float* dst, Index h, Index w);
};

} // namespace kd::net
