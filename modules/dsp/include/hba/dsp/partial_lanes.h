// SPDX-License-Identifier: GPL-3.0-or-later
// The sine lanes of the additive bank (hba/dsp/partial_engine.h), one per partial, and the small fast math the bank
// and its law (hba/dsp/partial_law.h) share.
//
// A lane is a phase in turns. Its frequency is the source frequency, ramped linearly across a ramp of whole samples,
// times the call's pitch over the call's rate, plus Shift: so pitch, Shift and the output rate apply on every call,
// every sample when a caller renders one frame at a time, at no cost beyond the sample's own. Its level ramps
// linearly over the same ramp. It fades out between 0.45 and 0.5 of the call's rate and below kLowestHz, from its
// frequency where its ramp began. The phase of every sample is worked out from the start of a run of at most kRun
// samples, not from the sample before, so a lane's samples do not wait on one another.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

namespace hba::dsp::partial {

// The bank sets its targets about every 0.67 ms whatever the rate: 32 samples at 48 kHz, 3 at a 4 kHz clock.
inline constexpr double kControlSeconds = 32.0 / 48000.0;
inline int controlPeriod(double rate) noexcept HBA_NONBLOCKING {
    const double r = std::isfinite(rate) ? std::clamp(rate, 1000.0, 1.0e6) : 48000.0;
    return std::clamp(static_cast<int>(std::lround(r * kControlSeconds)), 1, 1024);
}

// A partial sounds from kLowestHz (fading in from 0 Hz) to 0.45 of the rate (fading out to 0.5).
inline constexpr float kLowestHz = 10.0f;
inline constexpr float kNyquistFadeFrom = 0.45f;

// The level a partial keeps at `cycles` turns per output sample, `rate` turning turns back into Hz for the low
// fade: 1 inside the band, 0 at or past Nyquist and at or below 0 Hz.
inline float bandLimitGain(float cycles, float rate) noexcept HBA_NONBLOCKING {
    const float high = std::clamp((0.5f - cycles) * (1.0f / (0.5f - kNyquistFadeFrom)), 0.0f, 1.0f);
    const float low = std::clamp(cycles * rate * (1.0f / kLowestHz), 0.0f, 1.0f);
    return high * low;
}

// log2 and exp2 to about 1e-7 relative, with no table and no call, for the law's per-partial work.
inline float fastLog2(float x) noexcept HBA_NONBLOCKING {
    if (!(x > 0.0f))
        return -126.0f;
    const auto bits = std::bit_cast<std::uint32_t>(x);
    int exponent = static_cast<int>((bits >> 23u) & 0xFFu) - 127;
    float m = std::bit_cast<float>((bits & 0x007FFFFFu) | 0x3F800000u);
    if (m > 1.41421356f) {
        m *= 0.5f;
        ++exponent;
    }
    const float s = (m - 1.0f) / (m + 1.0f);
    const float s2 = s * s;
    // 2 atanh(s) / ln 2 for |s| < 0.172.
    const float series =
        s * (2.8853900817779268f + s2 * (0.9617966939259756f + s2 * (0.5770780163555854f + s2 * 0.4121985831111324f)));
    return static_cast<float>(exponent) + series;
}

inline float fastExp2(float x) noexcept HBA_NONBLOCKING {
    x = std::clamp(x, -126.0f, 126.0f);
    const float whole = std::floor(x);
    const float g = (x - whole - 0.5f) * 0.69314718055994531f;
    const float poly =
        1.0f +
        g * (1.0f + g * (0.5f + g * (1.0f / 6.0f + g * (1.0f / 24.0f + g * (1.0f / 120.0f + g * (1.0f / 720.0f))))));
    const auto scale = std::bit_cast<float>(static_cast<std::uint32_t>(static_cast<int>(whole) + 127) << 23u);
    return poly * 1.41421356237309505f * scale;
}

namespace lanes_detail {

// Always inlined: on x86 built without AVX, an eight-float vector passed to or returned from a call changes the
// calling convention, which clang reports as an error.

// sin(2 pi t) for t in [-0.5, 0.5], folded to a quarter turn; the first term left out is under 6e-8.
template <typename V> [[gnu::always_inline]] inline V sineTurns(const V& t) noexcept HBA_NONBLOCKING {
    const V a = __builtin_elementwise_abs(t);
    const V rest = 0.5f - a;
    const V folded = a < rest ? a : rest;
    const V z = __builtin_elementwise_copysign(folded, t) * 6.28318530717958648f;
    const V z2 = z * z;
    V p = z2 * (-1.0f / 39916800.0f) + 1.0f / 362880.0f;
    p = p * z2 - 1.0f / 5040.0f;
    p = p * z2 + 1.0f / 120.0f;
    p = p * z2 - 1.0f / 6.0f;
    return z + z * z2 * p;
}

// floor(s), exact inside +-2^31, where the phases here stay. Baseline x86-64 has no vector floor, so there
// __builtin_elementwise_floor would call the C library's floorf once a lane; a conversion to int and back gives the
// same value from instructions it has. Where a vector floor is one instruction, that is quicker.
template <typename V> [[gnu::always_inline]] inline V floorWhole(const V& s) noexcept HBA_NONBLOCKING {
#if defined(__aarch64__) || defined(__SSE4_1__)
    return __builtin_elementwise_floor(s);
#else
    if constexpr (std::is_floating_point_v<V>) {
        const auto whole = static_cast<V>(static_cast<std::int32_t>(s));
        return s < whole ? whole - V(1) : whole;
    } else {
        using Mask = decltype(s < s);
        const V whole = __builtin_convertvector(__builtin_convertvector(s, Mask), V);
        // A lane's mask is -1 where it is true, so this takes one from each lane that was rounded up.
        return whole + __builtin_convertvector(s < whole, V);
    }
#endif
}

template <typename V> [[gnu::always_inline]] inline V wrapTurns(const V& t) noexcept HBA_NONBLOCKING {
    return t - floorWhole(t + 0.5f);
}

} // namespace lanes_detail

// What a call applies to every lane: the output rate, pitch and Shift.
struct LaneCall {
    double rate = 48000.0;
    double pitchRatio = 1.0;
    double shiftHz = 0.0;
};

// How a render writes: both sides, the left level alone to `left`, or the middle of the two levels to `left`.
enum class LaneOut : std::uint8_t { stereo, left, middle };

// Lanes in groups of kWidth, their state kept as vectors so a group's run stays in registers. Width 1 is the scalar
// reference the benchmark measures the vector widths against.
template <int Width = 8> class PartialLanesT {
  public:
    static constexpr int kWidth = Width;
    using V = std::conditional_t<Width == 1, float, float __attribute__((vector_size(Width * sizeof(float))))>;
    static constexpr int kMaxRender = 64;
    static constexpr int kRun = 16;

    // Room for `lanes`, rounded up to whole groups. Allocates.
    void prepare(int lanes) {
        groups_ = std::max(1, (lanes + Width - 1) / Width);
        for (auto* v : {&phase_, &hz_, &dhz_, &aL_, &aR_, &dL_, &dR_, &tHz_, &tL_, &tR_, &gain_})
            v->assign(static_cast<std::size_t>(groups_), V{});
        silence();
    }

    int capacity() const noexcept HBA_NONBLOCKING { return groups_ * Width; }
    int active() const noexcept HBA_NONBLOCKING { return active_; }
    // Samples left in the current ramp (0: the lanes hold still).
    int remaining() const noexcept HBA_NONBLOCKING { return remaining_; }

    // Every lane silent and still, its phase where defaultPhase puts it.
    void silence() noexcept HBA_NONBLOCKING {
        for (int i = 0; i < capacity(); ++i) {
            set(phase_, i, defaultPhase(i));
            for (auto* v : {&hz_, &dhz_, &aL_, &aR_, &dL_, &dR_, &tHz_, &tL_, &tR_})
                set(*v, i, 0.0f);
        }
        active_ = 0;
        remaining_ = 0;
        cached_ = false;
    }

    // A lane's phase where nothing set it: spread so partials started together do not all peak at once.
    static float defaultPhase(int lane) noexcept HBA_NONBLOCKING {
        const double golden = 0.6180339887498949 * static_cast<double>(lane);
        return static_cast<float>(golden - std::floor(golden + 0.5));
    }

    void setPhase(int lane, double turns) noexcept HBA_NONBLOCKING {
        if (lane < 0 || lane >= capacity() || !std::isfinite(turns))
            return;
        set(phase_, lane, static_cast<float>(turns - std::floor(turns + 0.5)));
    }

    // The first `lanes` lanes at these frequencies and levels now, still; the rest silent.
    void jumpTo(int lanes, const float* hz, const float* ampL, const float* ampR) noexcept HBA_NONBLOCKING {
        lanes = std::clamp(lanes, 0, capacity());
        int top = 0;
        for (int i = 0; i < capacity(); ++i) {
            const bool on = i < lanes;
            const float h = on ? hz[i] : 0.0f, l = on ? ampL[i] : 0.0f, r = on ? ampR[i] : 0.0f;
            set(hz_, i, h);
            set(tHz_, i, h);
            set(aL_, i, l);
            set(tL_, i, l);
            set(aR_, i, r);
            set(tR_, i, r);
            set(dhz_, i, 0.0f);
            set(dL_, i, 0.0f);
            set(dR_, i, 0.0f);
            if (l != 0.0f || r != 0.0f)
                top = i + 1;
        }
        active_ = top;
        remaining_ = 0;
        cached_ = false;
    }

    // Over the next `samples` samples the first `lanes` lanes ramp to these frequencies and levels and the rest ramp
    // to silence. A lane coming out of silence takes its new frequency at once; one going silent keeps its own.
    void retarget(int lanes, const float* hz, const float* ampL, const float* ampR,
                  int samples) noexcept HBA_NONBLOCKING {
        lanes = std::clamp(lanes, 0, capacity());
        samples = std::max(1, samples);
        const float inv = 1.0f / static_cast<float>(samples);
        const int reach = std::max(lanes, active_);
        int top = 0;
        for (int i = 0; i < reach; ++i) {
            const bool on = i < lanes;
            const float tL = on ? ampL[i] : 0.0f, tR = on ? ampR[i] : 0.0f;
            const float cL = get(aL_, i), cR = get(aR_, i);
            float cHz = get(hz_, i);
            float tHz = on && hz[i] > 0.0f ? hz[i] : cHz;
            if (cL == 0.0f && cR == 0.0f && tHz > 0.0f)
                cHz = tHz;
            if (tL == 0.0f && tR == 0.0f)
                tHz = cHz;
            set(hz_, i, cHz);
            set(tHz_, i, tHz);
            set(tL_, i, tL);
            set(tR_, i, tR);
            set(dhz_, i, (tHz - cHz) * inv);
            set(dL_, i, (tL - cL) * inv);
            set(dR_, i, (tR - cR) * inv);
            if (tL != 0.0f || tR != 0.0f || cL != 0.0f || cR != 0.0f)
                top = i + 1;
        }
        active_ = top;
        remaining_ = samples;
        cached_ = false;
    }

    // Over the next `samples` samples every lane ramps to `factor` times its level now, keeping its frequency.
    void scale(float factor, int samples) noexcept HBA_NONBLOCKING {
        samples = std::max(1, samples);
        const float inv = 1.0f / static_cast<float>(samples);
        for (int i = 0; i < active_; ++i) {
            const float cL = get(aL_, i), cR = get(aR_, i), cHz = get(hz_, i);
            set(tHz_, i, cHz);
            set(tL_, i, cL * factor);
            set(tR_, i, cR * factor);
            set(dhz_, i, 0.0f);
            set(dL_, i, (cL * factor - cL) * inv);
            set(dR_, i, (cR * factor - cR) * inv);
        }
        remaining_ = samples;
        cached_ = false;
    }

    float level(int lane) const noexcept HBA_NONBLOCKING {
        return lane >= 0 && lane < capacity() ? std::max(std::abs(get(aL_, lane)), std::abs(get(aR_, lane))) : 0.0f;
    }
    float frequency(int lane) const noexcept HBA_NONBLOCKING {
        return lane >= 0 && lane < capacity() ? get(hz_, lane) : 0.0f;
    }

    // Adds `frames` (at most kMaxRender) samples of every sounding lane. A ramp ending inside the call lands exactly
    // on its targets, and the lanes hold them after it.
    void render(float* left, float* right, int frames, const LaneCall& call, LaneOut out) noexcept HBA_NONBLOCKING {
        frames = std::clamp(frames, 0, kMaxRender);
        while (frames > 0) {
            const int n = remaining_ > 0 ? std::min(frames, remaining_) : frames;
            renderRun(left, right, n, call, out);
            left += n;
            if (right != nullptr)
                right += n;
            frames -= n;
            if (remaining_ > 0) {
                remaining_ -= n;
                if (remaining_ == 0)
                    land();
            }
        }
    }

  private:
    // Every lane on its target, still.
    void land() noexcept HBA_NONBLOCKING {
        const int groups = (active_ + Width - 1) / Width;
        for (int g = 0; g < groups; ++g) {
            const auto gi = static_cast<std::size_t>(g);
            hz_[gi] = tHz_[gi];
            aL_[gi] = tL_[gi];
            aR_[gi] = tR_[gi];
            dhz_[gi] = V{};
            dL_[gi] = V{};
            dR_[gi] = V{};
        }
        int top = 0;
        for (int i = 0; i < active_; ++i)
            if (get(aL_, i) != 0.0f || get(aR_, i) != 0.0f)
                top = i + 1;
        active_ = top;
    }

    // Each lane's band limit at its frequency where its ramp began, kept until a ramp or the call changes.
    void bandLimits(const LaneCall& call) noexcept HBA_NONBLOCKING {
        const auto k1 = static_cast<float>(call.pitchRatio / call.rate);
        const auto k0 = static_cast<float>(call.shiftHz / call.rate);
        const auto rate = static_cast<float>(call.rate);
        if (cached_ && k1 == k1_ && k0 == k0_ && rate == rate_)
            return;
        const int groups = (active_ + Width - 1) / Width;
        for (int g = 0; g < groups; ++g) {
            V gain{};
            const V hz = hz_[static_cast<std::size_t>(g)];
            for (int i = 0; i < Width; ++i)
                setElem(gain, i, bandLimitGain(elem(hz, i) * k1 + k0, rate));
            gain_[static_cast<std::size_t>(g)] = gain;
        }
        k1_ = k1;
        k0_ = k0;
        rate_ = rate;
        cached_ = true;
    }

    void renderRun(float* left, float* right, int frames, const LaneCall& call, LaneOut out) noexcept HBA_NONBLOCKING {
        if (active_ == 0 || frames <= 0)
            return;
        bandLimits(call);
        V accL[kMaxRender], accR[kMaxRender];
        const bool stereo = out == LaneOut::stereo;
        for (int j = 0; j < frames; ++j) {
            accL[j] = V{};
            accR[j] = V{};
        }
        const float k1 = k1_, k0 = k0_;
        const int groups = (active_ + Width - 1) / Width;
        for (int g = 0; g < groups; ++g) {
            const auto gi = static_cast<std::size_t>(g);
            const V gain = gain_[gi];
            V phase = phase_[gi], hz = hz_[gi];
            const V dhz = dhz_[gi];
            V eL, edL, eR, edR;
            if (out == LaneOut::middle) {
                eL = (aL_[gi] + aR_[gi]) * 0.5f * gain;
                edL = (dL_[gi] + dR_[gi]) * 0.5f * gain;
            } else {
                eL = aL_[gi] * gain;
                edL = dL_[gi] * gain;
            }
            eR = aR_[gi] * gain;
            edR = dR_[gi] * gain;
            for (int j0 = 0; j0 < frames; j0 += kRun) {
                const int n = std::min(kRun, frames - j0);
                // j samples into the run the phase is p + j (hz k1 + k0) + k1 dhz j (j + 1) / 2.
                const V a = hz * k1 + k0, b = dhz * k1;
                V jv = V{}, tv = V{};
                if (stereo) {
                    for (int j = 0; j < n; ++j) {
                        const V s = lanes_detail::sineTurns(lanes_detail::wrapTurns(phase + jv * a + tv * b));
                        accL[j0 + j] += (eL + jv * edL) * s;
                        accR[j0 + j] += (eR + jv * edR) * s;
                        jv += 1.0f;
                        tv += jv;
                    }
                } else {
                    for (int j = 0; j < n; ++j) {
                        const V s = lanes_detail::sineTurns(lanes_detail::wrapTurns(phase + jv * a + tv * b));
                        accL[j0 + j] += (eL + jv * edL) * s;
                        jv += 1.0f;
                        tv += jv;
                    }
                }
                phase = lanes_detail::wrapTurns(phase + jv * a + tv * b);
                hz += jv * dhz;
                eL += jv * edL;
                eR += jv * edR;
            }
            const auto nv = static_cast<float>(frames);
            phase_[gi] = phase;
            hz_[gi] = hz;
            aL_[gi] += nv * dL_[gi];
            aR_[gi] += nv * dR_[gi];
        }
        for (int j = 0; j < frames; ++j)
            left[j] += sum(accL[j]);
        if (stereo)
            for (int j = 0; j < frames; ++j)
                right[j] += sum(accR[j]);
    }

    static float sum(const V& v) noexcept HBA_NONBLOCKING {
        if constexpr (Width == 1) {
            return v;
        } else {
            float s = 0.0f;
            for (int i = 0; i < Width; ++i)
                s += v[i];
            return s;
        }
    }
    static float elem(const V& v, int i) noexcept HBA_NONBLOCKING {
        if constexpr (Width == 1) {
            (void)i;
            return v;
        } else {
            return v[i];
        }
    }
    static void setElem(V& v, int i, float x) noexcept HBA_NONBLOCKING {
        if constexpr (Width == 1) {
            (void)i;
            v = x;
        } else {
            v[i] = x;
        }
    }
    static float get(const std::vector<V>& v, int lane) noexcept HBA_NONBLOCKING {
        return elem(v[static_cast<std::size_t>(lane / Width)], lane % Width);
    }
    static void set(std::vector<V>& v, int lane, float x) noexcept HBA_NONBLOCKING {
        setElem(v[static_cast<std::size_t>(lane / Width)], lane % Width, x);
    }

    int groups_ = 0;
    int active_ = 0;
    int remaining_ = 0;
    bool cached_ = false;
    float k1_ = 0.0f, k0_ = 0.0f, rate_ = 0.0f;
    std::vector<V> phase_, hz_, dhz_, aL_, aR_, dL_, dR_, tHz_, tL_, tR_, gain_;
};

using PartialLanes = PartialLanesT<8>;

} // namespace hba::dsp::partial
