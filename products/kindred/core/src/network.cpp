// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "network.h"
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace kd::net {
Map Workspace::run(const Features& f, const Stack& stack) {
    for (Index i = 0; i < 9600; ++i) {
        even[2 * i] = f.views[i];
        even[2 * i + 1] = f.views[9600 + i];
    }
    Map m{even.data(), 96, 100, 2};
    for (const auto& layer : stack) {
        const auto h = (m.rows + layer.sy - 1) / layer.sy, w = (m.columns + layer.sx - 1) / layer.sx;
        auto* out = m.pixels == even.data() ? odd.data() : even.data();
        convolve(m, layer, out, h, w);
        m = {out, h, w, layer.bias.size()};
    }
    return m;
}

// The fixed row width lets compilers inline a patch row instead of dispatching each copy to memcpy.
template <Index channels, Index taps> void gather(const Map& m, const Conv& layer, float* p, Index h, Index w) {
    constexpr Index r = taps / 2, row = taps * channels, stride = row * taps;
    const auto interior = (m.columns - 1 - r) / layer.sx;
    for (Index y = 0; y < h; ++y) {
        for (Index tap = 0; tap < taps; ++tap) {
            const Index sy = y * layer.sy + tap - r;
            float* const dest = p + (y * w * taps + tap) * row;
            if (sy >= m.rows) {
                for (Index x = 0; x < w; ++x)
                    std::fill_n(dest + x * stride, row, 0.f);
                continue;
            }
            const float* src = m.pixels + sy * m.columns * channels;
            auto edge = [&](Index x) {
                const Index col = x * layer.sx, from = col < r ? 0 : col - r, end = std::min(m.columns, col + r + 1);
                std::fill_n(dest + x * stride, row, 0.f);
                std::memcpy(dest + x * stride + (from + r - col) * channels, src + from * channels,
                            (end - from) * channels * sizeof(float));
            };
            edge(0);
            for (Index x = 1; x <= interior; ++x)
                std::memcpy(dest + x * stride, src + (x * layer.sx - r) * channels, row * sizeof(float));
            for (Index x = interior + 1; x < w; ++x)
                edge(x);
        }
    }
}

#if defined(__aarch64__)
// Range-reduce exp(-x) by integral powers of two. The residual lies in [-ln(2)/2, ln(2)/2].
// Taylor order seven has error < 8e-9 on this interval, below float roundoff.
static inline float32x4_t silu(float32x4_t x) {
    const auto z = vminq_f32(vdupq_n_f32(80.f), vmaxq_f32(vdupq_n_f32(-80.f), vnegq_f32(x)));
    const auto n = vrndnq_f32(vmulq_n_f32(z, 1.442695041f));
    const auto r = vfmsq_n_f32(vfmsq_n_f32(z, n, .693145751953125f), n, 1.428606765330187e-6f);
    auto poly = vfmaq_n_f32(vdupq_n_f32(1.f / 720), r, 1.f / 5040);
    poly = vfmaq_f32(vdupq_n_f32(1.f / 120), poly, r);
    poly = vfmaq_f32(vdupq_n_f32(1.f / 24), poly, r);
    poly = vfmaq_f32(vdupq_n_f32(1.f / 6), poly, r);
    poly = vfmaq_f32(vdupq_n_f32(.5f), poly, r);
    const auto one = vdupq_n_f32(1.f);
    poly = vfmaq_f32(one, poly, r);
    poly = vfmaq_f32(one, poly, r);
    const auto exponent = vshlq_n_s32(vaddq_s32(vcvtq_s32_f32(n), vdupq_n_s32(127)), 23);
    return vdivq_f32(x, vfmaq_f32(one, poly, vreinterpretq_f32_s32(exponent)));
}
#endif

void Workspace::convolve(const Map& m, const Conv& layer, float* dst, Index h, Index w) {
    const Index depth = m.depth, n = layer.bias.size();
    const Index count = h * w, row = depth * layer.kernel, k = row * layer.kernel;
    if (count * k > patches.size() || count * n > activation.size() || layer.channels != depth)
        throw std::logic_error("Inconsistent Kindred topology");
    float* p = patches.data();
    if (layer.kernel == 5) {
        if (depth == 2)
            gather<2, 5>(m, layer, p, h, w);
        else
            gather<16, 5>(m, layer, p, h, w);
    } else {
        switch (depth) {
        case 2:
            gather<2, 3>(m, layer, p, h, w);
            break;
        case 12:
            gather<12, 3>(m, layer, p, h, w);
            break;
        case 16:
            gather<16, 3>(m, layer, p, h, w);
            break;
        case 20:
            gather<20, 3>(m, layer, p, h, w);
            break;
        case 24:
            gather<24, 3>(m, layer, p, h, w);
            break;
        case 28:
            gather<28, 3>(m, layer, p, h, w);
            break;
        case 36:
            gather<36, 3>(m, layer, p, h, w);
            break;
        case 40:
            gather<40, 3>(m, layer, p, h, w);
            break;
        case 48:
            gather<48, 3>(m, layer, p, h, w);
            break;
        case 56:
            gather<56, 3>(m, layer, p, h, w);
            break;
        case 64:
            gather<64, 3>(m, layer, p, h, w);
            break;
        case 96:
            gather<96, 3>(m, layer, p, h, w);
            break;
        default:
            throw std::logic_error("Unsupported channel count");
        }
    }
#if defined(__APPLE__)
    const int inner = static_cast<int>(k), width = static_cast<int>(n);
    cblas_sgemm(CblasRowMajor, CblasNoTrans, CblasNoTrans, static_cast<int>(count), width, inner, 1.0f, patches.data(),
                inner, layer.weight.data(), width, 0.f, dst, width);
#if defined(__aarch64__)
    // All supported layers have a multiple of four output channels.
    for (Index i = 0; i < count; ++i)
        for (Index j = 0; j < n; j += 4) {
            auto* a = dst + i * n + j;
            vst1q_f32(a, silu(vaddq_f32(vld1q_f32(a), vld1q_f32(layer.bias.data() + j))));
        }
#else
    for (Index i = 0; i < count; ++i)
        for (Index j = 0; j < n; ++j)
            activation[i * n + j] = -(dst[i * n + j] += layer.bias[j]);
    const int len = static_cast<int>(count * n);
    vvexpf(activation.data(), activation.data(), &len);
    for (Index i = 0; i < count * n; ++i)
        dst[i] /= 1.f + activation[i];
#endif
#else
    for (Index i = 0; i < count; ++i) {
        float* out = dst + i * n;
        std::copy(layer.bias.begin(), layer.bias.end(), out);
        for (Index t = 0; t < k; ++t) {
            const float v = patches[i * k + t];
            const float* weight = layer.weight.data() + t * n;
            for (Index j = 0; j < n; ++j)
                out[j] += v * weight[j];
        }
        for (Index j = 0; j < n; ++j)
            out[j] /= 1.f + std::exp(-out[j]);
    }
#endif
}
} // namespace kd::net
