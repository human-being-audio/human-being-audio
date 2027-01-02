// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Apside 12-voice polyphonic 4D Driven Limit-Cycle & Real-Time Neural Jawari Curved-Bridge Engine.
// Every audio-path method is zero-allocation, lock-free, plain-loop, and [[clang::nonblocking]].
#include "aps/engine.h"

#include "aps/jawari_neural_weights.h"
#include "aps/limit_cycle_bank.h"
#include "aps/preset.h"

#include <hba/core/motion.h>
#include <hba/dsp/adsr.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/ensemble_space.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/log_spectrum.h>
#include <hba/dsp/member_notes.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/voice_allocator.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <memory>

#if defined(__aarch64__)
#include <arm_neon.h>
#elif defined(__SSE__) || defined(_M_X64) || defined(_M_IX86)
#include <xmmintrin.h>
#endif

namespace aps {

using hba::dsp::HadamardCrystalEcho;
using hba::dsp::kPi;
using hba::dsp::kTwoPi;
using hba::dsp::SymphonicEnsemble;

inline double wrapPhase01(double p) noexcept HBA_NONBLOCKING { return p - std::floor(p); }

namespace {

inline constexpr int kAudition = hba::dsp::MemberNotes::kAudition;
inline constexpr int kMaxUnison = 5;
inline constexpr int kControlBlock = 32;
inline constexpr float kPiF = 3.14159265358979323846f;
inline constexpr float kTwoPiF = 2.0f * kPiF;

// Padé [3/3] tanh clamped strictly at +-3.0 where it equals EXACT +-1.000000 (never > 1.0 -> GRU-safe).
inline float fastTanh(float x) noexcept HBA_NONBLOCKING {
    const float xc = std::clamp(x, -3.0f, 3.0f);
    const float x2 = xc * xc;
    return xc * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// Minimax degree-4 2^f with IEEE-754 exponent scaling (< 1.5e-5 relative error on [-16, 16], SIMD-friendly).
inline float fastExp(float x) noexcept HBA_NONBLOCKING {
    const float xc = std::clamp(x, -16.0f, 16.0f);
    const float z = xc * 1.4426950408889634f;
    const int k = static_cast<int>(z + (z >= 0.0f ? 0.5f : -0.5f));
    const float f = z - static_cast<float>(k);
    const float p = 1.0f + f * (0.69314718f + f * (0.24022651f + f * (0.05550411f + f * 0.00961813f)));
    const float scale = std::bit_cast<float>(static_cast<std::uint32_t>((k + 127) << 23));
    return p * scale;
}

inline float fastSigmoid(float x) noexcept HBA_NONBLOCKING { return 1.0f / (1.0f + fastExp(-x)); }

inline float simdDot48(const float* w, const float* x, float bias) noexcept HBA_NONBLOCKING {
#if defined(__aarch64__)
    float32x4_t a0 = vdupq_n_f32(0.0f);
    float32x4_t a1 = vdupq_n_f32(0.0f);
    for (int j = 0; j < 48; j += 8) {
        a0 = vfmaq_f32(a0, vld1q_f32(w + j), vld1q_f32(x + j));
        a1 = vfmaq_f32(a1, vld1q_f32(w + j + 4), vld1q_f32(x + j + 4));
    }
    return bias + vaddvq_f32(vaddq_f32(a0, a1));
#elif defined(__SSE__) || defined(_M_X64) || defined(_M_IX86)
    __m128 a0 = _mm_setzero_ps();
    __m128 a1 = _mm_setzero_ps();
    for (int j = 0; j < 48; j += 8) {
        a0 = _mm_add_ps(a0, _mm_mul_ps(_mm_loadu_ps(w + j), _mm_loadu_ps(x + j)));
        a1 = _mm_add_ps(a1, _mm_mul_ps(_mm_loadu_ps(w + j + 4), _mm_loadu_ps(x + j + 4)));
    }
    const __m128 sum = _mm_add_ps(a0, a1);
    float tmp[4];
    _mm_storeu_ps(tmp, sum);
    return bias + (tmp[0] + tmp[1]) + (tmp[2] + tmp[3]);
#else
    float a0 = bias, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
    for (int j = 0; j < 48; j += 4) {
        a0 += w[j] * x[j];
        a1 += w[j + 1] * x[j + 1];
        a2 += w[j + 2] * x[j + 2];
        a3 += w[j + 3] * x[j + 3];
    }
    return (a0 + a1) + (a2 + a3);
#endif
}

inline void simdDot48Stereo(const float* w, const float* xL, const float* xR, float bias, float& outL,
                            float& outR) noexcept HBA_NONBLOCKING {
#if defined(__aarch64__)
    float32x4_t l0 = vdupq_n_f32(0.0f), l1 = vdupq_n_f32(0.0f);
    float32x4_t r0 = vdupq_n_f32(0.0f), r1 = vdupq_n_f32(0.0f);
    for (int j = 0; j < 48; j += 8) {
        const float32x4_t w0 = vld1q_f32(w + j);
        const float32x4_t w1 = vld1q_f32(w + j + 4);
        l0 = vfmaq_f32(l0, w0, vld1q_f32(xL + j));
        l1 = vfmaq_f32(l1, w1, vld1q_f32(xL + j + 4));
        r0 = vfmaq_f32(r0, w0, vld1q_f32(xR + j));
        r1 = vfmaq_f32(r1, w1, vld1q_f32(xR + j + 4));
    }
    outL = bias + vaddvq_f32(vaddq_f32(l0, l1));
    outR = bias + vaddvq_f32(vaddq_f32(r0, r1));
#elif defined(__SSE__) || defined(_M_X64) || defined(_M_IX86)
    __m128 l0 = _mm_setzero_ps(), l1 = _mm_setzero_ps();
    __m128 r0 = _mm_setzero_ps(), r1 = _mm_setzero_ps();
    for (int j = 0; j < 48; j += 8) {
        const __m128 w0 = _mm_loadu_ps(w + j);
        const __m128 w1 = _mm_loadu_ps(w + j + 4);
        l0 = _mm_add_ps(l0, _mm_mul_ps(w0, _mm_loadu_ps(xL + j)));
        l1 = _mm_add_ps(l1, _mm_mul_ps(w1, _mm_loadu_ps(xL + j + 4)));
        r0 = _mm_add_ps(r0, _mm_mul_ps(w0, _mm_loadu_ps(xR + j)));
        r1 = _mm_add_ps(r1, _mm_mul_ps(w1, _mm_loadu_ps(xR + j + 4)));
    }
    float tmpL[4], tmpR[4];
    _mm_storeu_ps(tmpL, _mm_add_ps(l0, l1));
    _mm_storeu_ps(tmpR, _mm_add_ps(r0, r1));
    outL = bias + (tmpL[0] + tmpL[1]) + (tmpL[2] + tmpL[3]);
    outR = bias + (tmpR[0] + tmpR[1]) + (tmpR[2] + tmpR[3]);
#else
    outL = simdDot48(w, xL, bias);
    outR = simdDot48(w, xR, bias);
#endif
}

inline void simdDot10Stereo(const float* w, const float* xL, const float* xR, float biasL, float biasR, float& outL,
                            float& outR) noexcept HBA_NONBLOCKING {
#if defined(__aarch64__)
    const float32x4_t w0 = vld1q_f32(w);
    const float32x4_t w1 = vld1q_f32(w + 4);
    const float32x4_t l0 = vfmaq_f32(vmulq_f32(w0, vld1q_f32(xL)), w1, vld1q_f32(xL + 4));
    const float32x4_t r0 = vfmaq_f32(vmulq_f32(w0, vld1q_f32(xR)), w1, vld1q_f32(xR + 4));
    outL = biasL + vaddvq_f32(l0) + w[8] * xL[8] + w[9] * xL[9];
    outR = biasR + vaddvq_f32(r0) + w[8] * xR[8] + w[9] * xR[9];
#elif defined(__SSE__) || defined(_M_X64) || defined(_M_IX86)
    const __m128 w0 = _mm_loadu_ps(w);
    const __m128 w1 = _mm_loadu_ps(w + 4);
    const __m128 l0 = _mm_add_ps(_mm_mul_ps(w0, _mm_loadu_ps(xL)), _mm_mul_ps(w1, _mm_loadu_ps(xL + 4)));
    const __m128 r0 = _mm_add_ps(_mm_mul_ps(w0, _mm_loadu_ps(xR)), _mm_mul_ps(w1, _mm_loadu_ps(xR + 4)));
    float tmpL[4], tmpR[4];
    _mm_storeu_ps(tmpL, l0);
    _mm_storeu_ps(tmpR, r0);
    outL = biasL + (tmpL[0] + tmpL[1]) + (tmpL[2] + tmpL[3]) + w[8] * xL[8] + w[9] * xL[9];
    outR = biasR + (tmpR[0] + tmpR[1]) + (tmpR[2] + tmpR[3]) + w[8] * xR[8] + w[9] * xR[9];
#else
    outL = biasL + w[0] * xL[0] + w[1] * xL[1] + w[2] * xL[2] + w[3] * xL[3] + w[4] * xL[4] + w[5] * xL[5] +
           w[6] * xL[6] + w[7] * xL[7] + w[8] * xL[8] + w[9] * xL[9];
    outR = biasR + w[0] * xR[0] + w[1] * xR[1] + w[2] * xR[2] + w[3] * xR[3] + w[4] * xR[4] + w[5] * xR[5] +
           w[6] * xR[6] + w[7] * xR[7] + w[8] * xR[8] + w[9] * xR[9];
#endif
}

inline float softplusFast(float x) noexcept HBA_NONBLOCKING { return (x > 20.0f) ? x : std::log(1.0f + std::exp(x)); }

struct AdsrCoefs {
    hba::dsp::AdsrRates rates{};
    double sus = 0.7;
};

inline AdsrCoefs makeAdsrCoefs(double sr, double atkMs, double decMs, double sus,
                               double relMs) noexcept HBA_NONBLOCKING {
    const double fs = std::max(8000.0, sr);
    AdsrCoefs c{};
    c.rates.attack = 1.0 - std::exp(-1.6094379124341003 / (std::max(0.0008, atkMs * 0.001) * fs));
    c.rates.decay = 1.0 - std::exp(-4.605170185988091 / (std::max(0.005, decMs * 0.001) * fs));
    c.sus = std::clamp(sus, 0.0, 1.0);
    c.rates.follow = 1.0 - std::exp(-1.0 / (0.015 * fs));
    c.rates.release = 1.0 - std::exp(-6.907755278982137 / (std::max(0.005, relMs * 0.001) * fs));
    return c;
}

inline constexpr hba::dsp::AdsrShape kEnvShape{.attackAim = 1.25, .snapToSustain = true, .freeLevel = 1.0e-4};

inline double echoDelaySeconds(bool sync, int div, double timeMs, double bpm) noexcept HBA_NONBLOCKING {
    return sync ? (kEchoDivQuarters[static_cast<std::size_t>(div)] * (60.0 / bpm))
                : (std::clamp(timeMs, 40.0, 1200.0) * 0.001);
}

// =================================================================================================
// 1. 4D PITCH-LOCKED DRIVEN LIMIT-CYCLE OSCILLATOR (Bet 1 — 8 GPU-trained species)
// =================================================================================================
struct SpeciesEval {
    float pinchFreqBase = 0.0f;
    float pinchFreqSpan = 0.0f;
    float pinchFoldScale = 0.0f;
    float catchCurlScale = 0.0f;
    float w2Tor = 0.0f;
    float bifDriveScale = 0.0f;
    float bifFoldScale = 0.0f;
    float torusDepthScale = 0.0f;
    float warpGain = 1.0f;

    static SpeciesEval make(const weights::LimitCycleSpecies& sp) noexcept HBA_NONBLOCKING {
        SpeciesEval e{};
        e.pinchFreqBase = softplusFast(sp.pinch_freq_base);
        e.pinchFreqSpan = softplusFast(sp.pinch_freq_span);
        e.pinchFoldScale = 1.2f + 1.05f * fastSigmoid(sp.pinch_fold);
        e.catchCurlScale = 2.4f * fastSigmoid(sp.catch_curl);
        e.w2Tor = 0.06f + 0.34f * fastSigmoid(sp.torus_ratio);
        e.bifDriveScale = 1.05f + 1.15f * fastSigmoid(sp.bif_drive);
        e.bifFoldScale = 1.05f + 0.95f * fastSigmoid(sp.bif_fold);
        e.torusDepthScale = 1.35f + 1.15f * fastSigmoid(sp.torus_depth);
        e.warpGain = std::clamp(softplusFast(sp.warp_gain), 0.5f, 4.0f);
        return e;
    }
};

struct OscStepEval {
    float cBif = 0.0f;
    float cPinch = 0.0f;
    float cTorus = 0.0f;
    float pinDamp = 1.58f;
    float pinchTwistGain = 0.0f;
    float catchCurlScale = 0.0f;
    float actBt = 0.0f;
    float w2 = 2.0f;
    float mu2Drive = 0.0f;
    float mathieuGain = 0.0f;
    float pinchExcScale = 0.0f;
    float bifBack = 0.0f;
    float torBack = 0.0f;
    float warpGain = 1.0f;
    float rw[4]{};
    float bias1[16]{};

    static OscStepEval make(const weights::LimitCycleSpecies& sp, const SpeciesEval& se, float cBif, float cPinch,
                            float cTorus) noexcept HBA_NONBLOCKING {
        OscStepEval p{};
        p.cBif = cBif;
        p.cPinch = cPinch;
        p.cTorus = cTorus;
        p.pinDamp = 1.58f - 0.68f * std::clamp(cPinch + 0.45f * cBif, 0.0f, 1.0f);
        p.pinchTwistGain = cPinch * se.pinchFoldScale;
        p.catchCurlScale = se.catchCurlScale;
        p.actBt = std::clamp(cBif + cTorus, 0.0f, 1.0f);
        const float denom = cBif + cTorus + 1.0e-4f;
        const float w2Bt = (cBif * 0.5f + cTorus * se.w2Tor) / denom;
        const float pW = se.pinchFreqBase + se.pinchFreqSpan * cPinch;
        p.w2 = (1.0f - p.actBt) * (2.0f + 6.2f * fastSigmoid((pW - 5.0f) * 0.35f)) + p.actBt * w2Bt;
        p.mu2Drive = 1.30f * cBif + 1.45f * cTorus;
        p.mathieuGain = cBif * se.bifDriveScale;
        p.pinchExcScale = (1.0f - p.actBt) * cPinch * (4.6f + 3.2f * cPinch);
        p.bifBack = cBif * se.bifFoldScale;
        p.torBack = cTorus * se.torusDepthScale;
        p.warpGain = se.warpGain;

        const float gate = std::clamp(cBif + cPinch + cTorus, 0.0f, 1.0f);
        for (int o = 0; o < 4; ++o) {
            const float acc = cBif * sp.readout_c[0][o] + cPinch * sp.readout_c[1][o] + cTorus * sp.readout_c[2][o];
            p.rw[o] = (1.0f - gate) * (o == 0 ? 1.0f : 0.0f) + gate * (sp.readout_w[o] + 0.50f * fastTanh(acc));
        }
        for (int j = 0; j < 16; ++j)
            p.bias1[j] = sp.b1[j] + cBif * sp.w1[6][j] + cPinch * sp.w1[7][j] + cTorus * sp.w1[8][j];
        return p;
    }
};

struct LimitCycleCore {
    float x[4] = {1.0f, 0.0f, 0.28f, 0.14f};
    float cPh = 1.0f;
    float sPh = 0.0f;
    float eCatch = 0.0f;
    float dcX = 0.0f;
    float dcY = 0.0f;

    void reset(double phase01 = 0.0) noexcept HBA_NONBLOCKING {
        const double ang = kTwoPi * phase01;
        cPh = static_cast<float>(std::cos(ang));
        sPh = static_cast<float>(std::sin(ang));
        x[0] = cPh;
        x[1] = sPh;
        x[2] = 0.28f;
        x[3] = 0.14f;
        eCatch = 0.0f;
        dcX = 0.0f;
        dcY = 0.0f;
    }

    void trigger(const weights::LimitCycleSpecies& sp, float catchAmt, float velocity,
                 double phase01) noexcept HBA_NONBLOCKING {
        const double ang = kTwoPi * phase01;
        cPh = static_cast<float>(std::cos(ang));
        sPh = static_cast<float>(std::sin(ang));
        const float kick = std::clamp(catchAmt, 0.0f, 1.0f) * (0.45f + 0.55f * std::clamp(velocity, 0.0f, 1.0f));
        eCatch = kick;
        x[0] = cPh + kick * sp.catch_init[0];
        x[1] = sPh + kick * sp.catch_init[1];
        x[2] = 0.28f + kick * sp.catch_init[2];
        x[3] = 0.14f + kick * sp.catch_init[3];
    }

    static void rhs(const weights::LimitCycleSpecies& sp, const OscStepEval& ev, const float s[4], float cosT,
                    float sinT, float eCat, float out[4]) noexcept HBA_NONBLOCKING {
        const float x1 = s[0], x2 = s[1], x3 = s[2], x4 = s[3];

        const float r1sq = x1 * x1 + x2 * x2;
        const float r2sq = x3 * x3 + x4 * x4;
        const float sat1 = r1sq / (1.0f + 0.45f * r1sq);
        const float sat2 = r2sq / (1.0f + 0.45f * r2sq);
        const float outer1 = std::max(0.0f, r1sq - 1.55f) / (1.0f + 0.35f * r1sq);
        const float outer2 = std::max(0.0f, r2sq - 1.55f) / (1.0f + 0.35f * r2sq);

        const float pinchTwist = ev.pinchTwistGain * fastTanh(x1 * x1 - x2 * x2 + 0.75f * x3);
        const float catchTwist = ev.catchCurlScale * fastTanh(outer1 + outer2 + 1.4f * eCat);
        const float w1Inst = 1.0f + pinchTwist + catchTwist;

        const float spiralDamp = 0.72f * outer1;
        const float dx1Base = -w1Inst * x2 + ev.pinDamp * (cosT - x1) - (0.35f * sat1 + spiralDamp) * x1;
        const float dx2Base = +w1Inst * x1 + ev.pinDamp * (sinT - x2) - (0.35f * sat1 + spiralDamp) * x2;

        const float mu2 = (-0.42f - 0.55f * outer2) * (1.0f - ev.actBt) + ev.mu2Drive * (1.0f - 0.75f * sat2);
        const float invR2 = 1.0f / (1.0f + 0.35f * r2sq);
        const float mathieu3 = ev.mathieuGain * (cosT * x3 + sinT * x4) * invR2;
        const float mathieu4 = ev.mathieuGain * (sinT * x3 - cosT * x4) * invR2;

        const float dc = cosT - 1.0f;
        const float d2 = dc * dc + sinT * sinT;
        const float pulse = (d2 < 2.2f) ? std::exp(-6.0f * d2) : 0.0f;
        const float pinchExc = ev.pinchExcScale * (pulse - 0.18f);

        const float dx3Base = -ev.w2 * x4 + mu2 * x3 + mathieu3 + pinchExc;
        const float dx4Base = +ev.w2 * x3 + mu2 * x4 + mathieu4;

        const float gate = std::clamp(ev.cBif + ev.cPinch + ev.cTorus + 0.5f * outer1 + 0.85f * eCat, 0.0f, 1.0f);
        const float inp6[6] = {x1, x2, x3, x4, cosT, sinT};
        float h[16];
        for (int j = 0; j < 16; ++j)
            h[j] = ev.bias1[j];
        for (int i = 0; i < 6; ++i) {
            const float vi = inp6[i];
            const float* wRow = sp.w1[i];
            for (int j = 0; j < 16; ++j)
                h[j] += vi * wRow[j];
        }
        for (int j = 0; j < 16; ++j)
            h[j] = fastTanh(h[j]);

        float g[4] = {sp.b2[0], sp.b2[1], sp.b2[2], sp.b2[3]};
        for (int j = 0; j < 16; ++j) {
            const float hj = h[j];
            const float* wRow = sp.w2[j];
            for (int o = 0; o < 4; ++o)
                g[o] += hj * wRow[o];
        }
        for (int o = 0; o < 4; ++o)
            g[o] = 2.8f * fastTanh(g[o]);

        const float z2Sym = fastTanh(1.5f * (x3 + x4));
        const float shadowGScale = (1.0f - ev.actBt) * 0.65f + ev.cBif * 0.25f * z2Sym + ev.cTorus * 0.14f;

        const float cross1 = ev.bifBack * fastTanh(1.7f * x3 * x1 - 1.4f * x4 * x2 + 0.85f * x3) -
                             ev.torBack * fastTanh(1.4f * x3 * x2 + 0.9f * x4 * x1);
        const float cross2 = ev.bifBack * fastTanh(1.7f * x3 * x2 + 1.4f * x4 * x1 + 0.85f * x4) +
                             ev.torBack * fastTanh(1.4f * x3 * x1 - 0.9f * x4 * x2);

        const float esc1 = 0.75f * std::max(0.0f, r1sq - 5.5f) / (1.0f + 0.25f * r1sq);
        const float esc2 = 0.75f * std::max(0.0f, r2sq - 5.5f) / (1.0f + 0.25f * r2sq);

        out[0] = dx1Base + gate * g[0] + cross1 - esc1 * x1 + eCat * 0.55f * sp.catch_init[0];
        out[1] = dx2Base + gate * g[1] + cross2 - esc1 * x2 + eCat * 0.55f * sp.catch_init[1];
        out[2] = dx3Base + gate * shadowGScale * g[2] - esc2 * x3 + eCat * 0.85f * sp.catch_init[2] * cosT;
        out[3] = dx4Base + gate * shadowGScale * g[3] - esc2 * x4 + eCat * 0.85f * sp.catch_init[3] * sinT;
    }

    float tickPrepared(const weights::LimitCycleSpecies& sp, const OscStepEval& ev, int subSteps, float h, float ch,
                       float sh, float eCatchDecay, float dcCoeff) noexcept HBA_NONBLOCKING {
        eCatch *= eCatchDecay;
        if (eCatch < 1.0e-5f)
            eCatch = 0.0f;

        float ySum = 0.0f;
        for (int step = 0; step < subSteps; ++step) {
            const float c0 = cPh;
            const float s0 = sPh;
            const float c1 = c0 * ch - s0 * sh;
            const float s1 = s0 * ch + c0 * sh;

            float k1[4];
            float mid[4];
            float k2[4];
            rhs(sp, ev, x, c0, s0, eCatch, k1);
            for (int i = 0; i < 4; ++i)
                mid[i] = x[i] + h * k1[i];
            rhs(sp, ev, mid, c1, s1, eCatch, k2);
            for (int i = 0; i < 4; ++i) {
                const float nx = x[i] + 0.5f * h * (k1[i] + k2[i]);
                x[i] = std::isfinite(nx) ? std::clamp(nx, -6.0f, 6.0f) : 0.0f;
            }
            cPh = c1;
            sPh = s1;

            const float lin = x[0] * ev.rw[0] + x[1] * ev.rw[1] + x[2] * ev.rw[2] + x[3] * ev.rw[3];
            const float rsq = x[0] * x[0] + x[1] * x[1] + 0.5f * (x[2] * x[2] + x[3] * x[3]);
            const float outer = std::max(0.0f, rsq - 1.9f) / (1.0f + 0.4f * rsq) + eCatch;
            const float foldArg = ev.cPinch * (1.2f + ev.warpGain) * x[2] +
                                  ev.cBif * (1.3f + ev.warpGain) * (x[0] * x[2] + 0.7f * x[1] * x[3]) +
                                  ev.cTorus * (1.2f + 0.85f * ev.warpGain) * (x[0] * x[2] - x[1] * x[3]) +
                                  outer * 3.5f * (x[0] * x[2] + x[1] * x[3] + 0.6f * x[1] * x[1]);
            const float bloom =
                std::clamp(0.82f * ev.cPinch + 0.82f * ev.cBif + 0.78f * ev.cTorus + 1.15f * outer, 0.0f, 1.25f);
            ySum += lin + bloom * std::sin(std::clamp(foldArg, -4.8f, 4.8f)) * 0.72f;
        }

        const float norm2 = cPh * cPh + sPh * sPh;
        if (norm2 > 1.0e-8f) {
            const float invLen = 1.0f / std::sqrt(norm2);
            cPh *= invLen;
            sPh *= invLen;
        } else {
            cPh = 1.0f;
            sPh = 0.0f;
        }

        const float raw = ySum / static_cast<float>(subSteps);
        const float yDc = raw - dcX + dcCoeff * dcY;
        dcX = raw;
        dcY = std::isfinite(yDc) ? yDc : 0.0f;
        return fastTanh(dcY * 0.62f);
    }

    float tickOversampled(const weights::LimitCycleSpecies& sp, const OscStepEval& ev, float freqHz, float effectiveSr,
                          float eCatchDecay, float dcCoeff, int minSubSteps) noexcept HBA_NONBLOCKING {
        const float clampedHz = std::clamp(freqHz, 8.0f, 0.42f * effectiveSr);
        const float dTauFull = kTwoPiF * clampedHz / effectiveSr;
        const int subSteps = std::clamp(static_cast<int>(std::ceil(dTauFull / 0.095f)), minSubSteps, 8);
        const float h = dTauFull / static_cast<float>(subSteps);
        return tickPrepared(sp, ev, subSteps, h, std::cos(h), std::sin(h), eCatchDecay, dcCoeff);
    }
};

// =================================================================================================
// 2. ZERO-LATENCY REAL-TIME HYBRID NEURAL JAWARI CURVED-BRIDGE FILTER (Bet 2 — H=48 GRU + 3-mode barrier)
// =================================================================================================
struct BiquadHpf {
    float x1 = 0.0f, x2 = 0.0f, y1 = 0.0f, y2 = 0.0f;
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;

    void setCutoff(float fc, float sr, float q = 0.7071f) noexcept HBA_NONBLOCKING {
        const float fs = std::max(8000.0f, sr);
        const float w0 = kTwoPiF * std::clamp(fc, 10.0f, 0.42f * fs) / fs;
        const float cw = std::cos(w0);
        const float sw = std::sin(w0);
        const float alpha = sw / (2.0f * q);
        const float a0 = 1.0f + alpha;
        b0 = (1.0f + cw) * 0.5f / a0;
        b1 = -(1.0f + cw) / a0;
        b2 = (1.0f + cw) * 0.5f / a0;
        a1 = (-2.0f * cw) / a0;
        a2 = (1.0f - alpha) / a0;
    }

    void reset() noexcept HBA_NONBLOCKING { x1 = x2 = y1 = y2 = 0.0f; }

    float process(float x) noexcept HBA_NONBLOCKING {
        const float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = std::isfinite(y) ? y : 0.0f;
        return y1;
    }
};

struct JawariChunkParams {
    float press = 0.32f;
    float curve = 0.42f;
    float yield = 0.32f;
    float recoil = 0.30f;
    float recoilHz = 680.0f;
    float span01 = 0.46f;
    float driveGain = 1.36f;
    float mix = 1.0f;
};

struct NeuralJawariChannel {
    static constexpr int H = weights::jawari::kHidden;
    static constexpr int kRingSize = 256;
    static constexpr int kRingMask = kRingSize - 1;

    float h[H] = {};
    float uRing[kRingSize] = {};
    int uPos = 0;
    int scaledTaps[6] = {0, 1, 3, 8, 20, 48};
    float sampleRate = 48000.0f;
    float gruAlpha = 1.0f;
    float srRateScale = 1.0f;
    float srTo48k = 1.0f;
    float envDecay = 0.9996f;
    float atkAlpha = 0.01f;
    float relDecay = 0.9998f;
    float gainAtk = 0.02f;
    float gainRel = 0.001f;
    float inEnv = 0.0f;
    float inLvl = 0.0f;
    float wetLvl = 0.0f;
    float passiveGain = 1.0f;
    float prevBPos = 0.0f;
    float lastBPos = 0.0f;
    float lastImpact = 0.0f;
    float b[3] = {0.0f, 0.0f, 0.0f};
    float bv[3] = {0.0f, 0.0f, 0.0f};
    BiquadHpf hpfBrid;

    // Precomputed once per control chunk (saves 33% of GRU input MACs)
    float paramBias[3 * H] = {};
    float chunkGap = 0.3f;
    float chunkPGate = 1.0f;
    float chunkOutTrim = 1.0f;
    float chunkCoupling = 0.5f;
    float chunkW2[3] = {1.0f, 1.0f, 1.0f};
    float chunkDamp[3] = {1.0f, 1.0f, 1.0f};
    float chunkDvScale = 0.0f;
    float chunkImpCurve = 0.5f;
    float chunkDt = 1.0f / 192000.0f;

    void prepare(double sr) noexcept HBA_NONBLOCKING {
        sampleRate = static_cast<float>(std::clamp(std::isfinite(sr) ? sr : 48000.0, 8000.0, 384000.0));
        const float ratio = sampleRate / 48000.0f;
        for (int t = 0; t < 6; ++t) {
            const int scaled = static_cast<int>(std::lround(static_cast<float>(weights::jawari::kTaps[t]) * ratio));
            scaledTaps[t] = std::clamp(scaled, 0, kRingSize - 2);
        }
        gruAlpha = std::clamp(48000.0f / sampleRate, 0.22f, 1.15f);
        srRateScale = 48000.0f / sampleRate;
        srTo48k = sampleRate / 48000.0f;
        envDecay = std::exp(-1.0f / (0.065f * sampleRate));
        atkAlpha = 1.0f - std::exp(-1.0f / (0.0012f * sampleRate));
        relDecay = std::exp(-1.0f / (0.095f * sampleRate));
        gainAtk = 1.0f - std::exp(-1.0f / (0.0008f * sampleRate));
        gainRel = 1.0f - std::exp(-1.0f / (0.040f * sampleRate));
        hpfBrid.setCutoff(160.0f, sampleRate, 0.7071f);
        warmup();
    }

    void resetStateOnly() noexcept HBA_NONBLOCKING {
        for (int j = 0; j < H; ++j)
            h[j] = 0.0f;
        for (int i = 0; i < kRingSize; ++i)
            uRing[i] = 0.0f;
        uPos = 0;
        inEnv = 0.0f;
        inLvl = 0.0f;
        wetLvl = 0.0f;
        passiveGain = 1.0f;
        prevBPos = 0.0f;
        lastBPos = 0.0f;
        lastImpact = 0.0f;
        for (int m = 0; m < 3; ++m) {
            b[m] = 0.0f;
            bv[m] = 0.0f;
        }
        hpfBrid.reset();
    }

    void warmup() noexcept HBA_NONBLOCKING {
        resetStateOnly();
        JawariChunkParams idle{};
        idle.press = 0.32f;
        idle.curve = 0.42f;
        idle.yield = 0.32f;
        idle.recoil = 0.30f;
        idle.recoilHz = 680.0f;
        idle.span01 = 0.46f;
        idle.driveGain = 1.36f;
        idle.mix = 1.0f;
        prepareChunk(idle);
        for (int i = 0; i < 64; ++i) {
            (void)processSample(0.0f, idle);
            for (int m = 0; m < 3; ++m) {
                b[m] = 0.0f;
                bv[m] = 0.0f;
            }
            prevBPos = 0.0f;
            lastBPos = 0.0f;
            lastImpact = 0.0f;
        }
        hpfBrid.reset();
    }

    void prepareChunk(const JawariChunkParams& p) noexcept HBA_NONBLOCKING {
        const float press = std::clamp(p.press, 0.0f, 1.0f);
        const float curve = std::clamp(p.curve, 0.0f, 1.0f);
        const float yield = std::clamp(p.yield, 0.0f, 1.0f);
        const float recoil = std::clamp(p.recoil, 0.0f, 1.0f);
        const float spanNorm = std::clamp(p.span01, 0.0f, 1.0f);

        for (int r = 0; r < 3 * H; ++r) {
            const float* wRow = weights::jawari::kWih[r];
            paramBias[r] = weights::jawari::kBih[r] + wRow[10] * press + wRow[11] * curve + wRow[12] * yield +
                           wRow[13] * recoil + wRow[14] * spanNorm;
        }

        chunkGap = jawariGap(press);
        chunkPGate = std::clamp(press * 20.0f, 0.0f, 1.0f);
        chunkOutTrim = 1.0f / (1.0f + 0.72f * press * (0.45f + 0.55f * recoil));
        chunkCoupling = 0.25f + 0.75f * recoil;

        const float maxModeHz = 0.36f * sampleRate;
        const float f0 = std::clamp(p.recoilHz, 60.0f, std::min(3600.0f, maxModeHz * 0.25f));
        const float freqs[3] = {
            std::min(f0, maxModeHz),
            std::min(f0 * (2.37f + 0.42f * curve), maxModeHz),
            std::min(f0 * (4.85f + 0.85f * yield), maxModeHz),
        };
        const float qBase = 3.2f + 24.0f * std::pow(std::max(1.0e-5f, recoil), 1.35f);
        const float qs[3] = {qBase, qBase * 0.72f, qBase * 0.55f};
        for (int m = 0; m < 3; ++m) {
            const float w = kTwoPiF * freqs[m];
            chunkW2[m] = w * w;
            chunkDamp[m] = w / qs[m];
        }
        const float mBar = 5.5f * std::pow(std::max(1.0e-5f, 1.0f - 0.92f * yield), 1.8f) + 0.28f;
        const float invM = 1.0f / mBar;
        constexpr int kSub = 4;
        chunkDt = 1.0f / (sampleRate * static_cast<float>(kSub));
        chunkDvScale = (16.0f / static_cast<float>(kSub)) * (768000.0f * 0.032f) * srRateScale * invM;
        chunkImpCurve = 0.45f + 0.35f * curve;
    }

    struct PreStep {
        float uDrv = 0.0f;
        float bPos = 0.0f;
        float pen = 0.0f;
        float pen15 = 0.0f;
        float dynIn[10]{};
    };

    PreStep prepareSample(float inSample, const JawariChunkParams& p) noexcept HBA_NONBLOCKING {
        PreStep st{};
        st.uDrv = std::clamp(inSample * p.driveGain, -6.0f, 6.0f);
        uRing[uPos] = st.uDrv;

        const float modeW[3] = {1.0f, 0.72f, 0.48f};
        st.bPos = (b[0] * modeW[0] + b[1] * modeW[1] + b[2] * modeW[2]) * chunkCoupling;
        const float dbPos = std::clamp((st.bPos - prevBPos) * srTo48k, -4.0f, 4.0f);
        prevBPos = st.bPos;
        lastBPos = st.bPos;

        st.pen = std::max(0.0f, st.bPos - chunkGap - st.uDrv);
        st.pen15 = std::sqrt(st.pen * st.pen * st.pen + 1.0e-8f);

        for (int t = 0; t < 6; ++t)
            st.dynIn[t] = uRing[(uPos - scaledTaps[t]) & kRingMask];
        st.dynIn[6] = st.bPos;
        st.dynIn[7] = dbPos;
        st.dynIn[8] = st.pen;
        st.dynIn[9] = st.pen15;
        uPos = (uPos + 1) & kRingMask;
        return st;
    }

    float finishSample(float inSample, const JawariChunkParams& p, const PreStep& st, const float gi[3 * H],
                       const float gh[3 * H]) noexcept HBA_NONBLOCKING {
        for (int j = 0; j < H; ++j) {
            const float rGate = fastSigmoid(gi[j] + gh[j]);
            const float zGate = fastSigmoid(gi[H + j] + gh[H + j]);
            const float nGate = fastTanh(gi[2 * H + j] + rGate * gh[2 * H + j]);
            const float nextH = h[j] + gruAlpha * (1.0f - zGate) * (nGate - h[j]);
            h[j] = std::isfinite(nextH) ? std::clamp(nextH, -1.5f, 1.5f) : 0.0f;
        }

        const float skip[4] = {st.pen, st.pen15, st.uDrv, st.bPos};
        float outRaw[2] = {weights::jawari::kHeadB[0], weights::jawari::kHeadB[1]};
        for (int o = 0; o < 2; ++o) {
            const float* hw = weights::jawari::kHeadW[o];
            float acc = simdDot48(hw, h, outRaw[o]);
            for (int s = 0; s < 4; ++s)
                acc += hw[H + s] * skip[s];
            outRaw[o] = acc;
        }

        const float absIn = std::abs(inSample);
        inEnv = (absIn > inEnv) ? absIn : (inEnv * envDecay);
        if (inEnv < 1.0e-7f)
            inEnv = 0.0f;
        const float sigGate = std::clamp(inEnv / 0.04f, 0.0f, 1.0f);
        const float activeGate = chunkPGate * sigGate;

        const float yScat = fastTanh(outRaw[0]) * 1.35f * activeGate;
        const float jKickRaw = 0.45f * fastSigmoid(outRaw[1] - 2.0f) * activeGate;
        const float jKick = std::max(0.0f, jKickRaw - 0.00055f);
        lastImpact = std::max(jKick * 12.0f, lastImpact * 0.992f);

        const float modeW[3] = {1.0f, 0.72f, 0.48f};
        const float dvBase = chunkDvScale * jKick;
        const float impRad = fastTanh(jKick * 3.5f) * chunkImpCurve;
        const float radW[3] = {0.00095f, 0.00085f, 0.00072f};
        constexpr int kSub = 4;

        float radSum = 0.0f;
        for (int s = 0; s < kSub; ++s) {
            for (int m = 0; m < 3; ++m) {
                bv[m] -= dvBase * modeW[m];
                const float acc = -chunkDamp[m] * bv[m] - chunkW2[m] * (b[m] + 2.2f * b[m] * b[m] * b[m]);
                bv[m] = std::clamp(bv[m] + acc * chunkDt, -6500.0f, 6500.0f);
                b[m] = std::clamp(b[m] + bv[m] * chunkDt, -1.25f, 1.25f);
            }
            const float rd = (bv[0] * radW[0] + bv[1] * radW[1] + bv[2] * radW[2]) * chunkCoupling + impRad;
            radSum += fastTanh(rd);
        }
        const float yBrid = hpfBrid.process(radSum * (1.0f / static_cast<float>(kSub))) * activeGate;
        const float rawWet = (st.uDrv + 1.15f * yScat + 0.90f * yBrid) * chunkOutTrim / std::max(0.25f, p.driveGain);

        inLvl = (absIn > inLvl) ? (inLvl + atkAlpha * (absIn - inLvl)) : (inLvl * relDecay);
        if (inLvl < 1.0e-7f)
            inLvl = 0.0f;
        const float absWet = std::abs(rawWet);
        wetLvl = (absWet > wetLvl) ? (wetLvl + atkAlpha * (absWet - wetLvl)) : (wetLvl * relDecay);
        if (wetLvl < 1.0e-7f)
            wetLvl = 0.0f;
        const float targetPassive =
            (wetLvl > 1.0e-5f) ? std::min(1.0f, (inLvl * 1.06f + 1.0e-5f) / (wetLvl + 1.0e-5f)) : 1.0f;
        const float gAlpha = (targetPassive < passiveGain) ? gainAtk : gainRel;
        passiveGain += gAlpha * (targetPassive - passiveGain);

        const float wet = static_cast<float>(hba::dsp::softClip(static_cast<double>(rawWet * passiveGain), 0.88, 1.45));
        const float out = inSample + p.mix * (wet - inSample);
        return std::isfinite(out) ? out : inSample;
    }

    float processSample(float inSample, const JawariChunkParams& p) noexcept HBA_NONBLOCKING {
        static_assert(H == 48);
        if (p.mix <= 1.0e-5f) {
            lastBPos *= 0.995f;
            lastImpact *= 0.98f;
            return inSample;
        }
        const PreStep st = prepareSample(inSample, p);
        float gi[3 * H];
        float gh[3 * H];
        for (int r = 0; r < 3 * H; ++r) {
            const float* wRowI = weights::jawari::kWih[r];
            const float i0 = paramBias[r] + wRowI[0] * st.dynIn[0] + wRowI[1] * st.dynIn[1] + wRowI[2] * st.dynIn[2] +
                             wRowI[3] * st.dynIn[3];
            const float i1 = wRowI[4] * st.dynIn[4] + wRowI[5] * st.dynIn[5] + wRowI[6] * st.dynIn[6] +
                             wRowI[7] * st.dynIn[7] + wRowI[8] * st.dynIn[8] + wRowI[9] * st.dynIn[9];
            gi[r] = i0 + i1;
            gh[r] = simdDot48(weights::jawari::kWhh[r], h, weights::jawari::kBhh[r]);
        }
        return finishSample(inSample, p, st, gi, gh);
    }

    static void processStereo(NeuralJawariChannel& L, NeuralJawariChannel& R, float inL, float inR,
                              const JawariChunkParams& pL, const JawariChunkParams& pR, float& outL,
                              float& outR) noexcept HBA_NONBLOCKING {
        static_assert(H == 48);
        if (pL.mix <= 1.0e-5f && pR.mix <= 1.0e-5f) {
            L.lastBPos *= 0.995f;
            L.lastImpact *= 0.98f;
            R.lastBPos *= 0.995f;
            R.lastImpact *= 0.98f;
            outL = inL;
            outR = inR;
            return;
        }
        if (pL.mix <= 1.0e-5f || pR.mix <= 1.0e-5f) {
            outL = L.processSample(inL, pL);
            outR = R.processSample(inR, pR);
            return;
        }

        const PreStep stL = L.prepareSample(inL, pL);
        const PreStep stR = R.prepareSample(inR, pR);

        float giL[3 * H], ghL[3 * H];
        float giR[3 * H], ghR[3 * H];
        for (int r = 0; r < 3 * H; ++r) {
            simdDot10Stereo(weights::jawari::kWih[r], stL.dynIn, stR.dynIn, L.paramBias[r], R.paramBias[r], giL[r],
                            giR[r]);
            simdDot48Stereo(weights::jawari::kWhh[r], L.h, R.h, weights::jawari::kBhh[r], ghL[r], ghR[r]);
        }

        outL = L.finishSample(inL, pL, stL, giL, ghL);
        outR = R.finishSample(inR, pR, stR, giR, ghR);
    }
};

// =================================================================================================
// 3. PER-VOICE BILINEAR TONE FILTER (matches aps::toneFilterResponse exactly)
// =================================================================================================
struct ToneFilterChannel {
    hba::dsp::SvfState s1;
    hba::dsp::SvfState s2;

    void reset() noexcept HBA_NONBLOCKING {
        s1.reset();
        s2.reset();
    }

    double process(ToneModel model, const hba::dsp::SvfCoefs& c1, const hba::dsp::SvfCoefs& c2,
                   double x) noexcept HBA_NONBLOCKING {
        switch (model) {
        case ToneModel::lp24:
            return s2.lowpass(c2, s1.lowpass(c1, x));
        case ToneModel::lp12:
            return s2.lowpass(c2, x);
        case ToneModel::bp12:
            return s2.bandpass(c2, x);
        case ToneModel::hp12:
            return s2.highpass(c2, x);
        case ToneModel::notch:
            return s2.notch(c2, x);
        case ToneModel::bypass:
        case ToneModel::count:
        default:
            return x;
        }
    }
};

struct VoiceSmooth {
    bool init = false;
    double pinch = 0.34;
    double bifurcate = 0.18;
    double torus = 0.12;
    double oscLevel = 0.85;
    double subLevel = 0.20;
    double logToneCut = 13.0;
    double toneRes = 0.16;
    double toneEnvAmt = 0.24;
    double detune = 0.24;
    double spread = 0.68;
};

struct Voice {
    bool active = false;
    bool held = false;
    bool sustained = false;
    int midiNote = 60;
    int memberChannel = 1;
    std::uint64_t age = 0;
    float velocity = 0.8f;
    double playedVelocity = 0.8;
    float voiceRnd = 0.0f;
    float notePressure = 0.0f;
    float releaseVelocity = 0.0f;
    double slideTravel = 0.0;

    double targetPitch = 60.0;
    double currentPitch = 60.0;
    double effectiveToneHz = 8200.0;

    std::array<LimitCycleCore, kMaxUnison> osc{};
    double subPhase = 0.0;

    hba::dsp::Adsr ampEnv{kEnvShape};
    hba::dsp::Adsr brgEnv{kEnvShape};
    hba::dsp::Adsr modEnv{kEnvShape};

    ToneFilterChannel toneL;
    ToneFilterChannel toneR;
    hba::dsp::Decimator decim2L;
    hba::dsp::Decimator decim2R;
    hba::dsp::Decimator decim4L;
    hba::dsp::Decimator decim4R;
    VoiceSmooth sm;

    void prepare() {
        decim2L.prepare(2);
        decim2R.prepare(2);
        decim4L.prepare(4);
        decim4R.prepare(4);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        active = false;
        held = false;
        sustained = false;
        midiNote = 60;
        memberChannel = 1;
        age = 0;
        velocity = 0.8f;
        playedVelocity = 0.8;
        notePressure = 0.0f;
        releaseVelocity = 0.0f;
        slideTravel = 0.0;
        targetPitch = 60.0;
        currentPitch = 60.0;
        effectiveToneHz = 8200.0;
        for (int u = 0; u < kMaxUnison; ++u)
            osc[static_cast<std::size_t>(u)].reset(0.0);
        subPhase = 0.0;
        ampEnv.reset();
        brgEnv.reset();
        modEnv.reset();
        toneL.reset();
        toneR.reset();
        decim2L.reset();
        decim2R.reset();
        decim4L.reset();
        decim4R.reset();
        sm.init = false;
    }
};

} // namespace

// =================================================================================================
// ENGINE IMPLEMENTATION
// =================================================================================================
struct Engine::Impl {
    double sampleRate = 48000.0;
    int osFactor = 2;

    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    hba::dsp::TuningTable tuning;

    std::array<Voice, kMaxVoices> voices;
    hba::dsp::MemberNotes monoStack;
    hba::dsp::MemberPedals pedals;
    std::uint64_t noteCounter = 0;
    int lastMidiNote = 48;
    bool hasLastNote = false;
    VoiceMode lastVoiceMode = VoiceMode::poly;
    GlideMode lastGlideMode = GlideMode::legato;
    int lastSpecies = 0;
    float lastCatchAmt = 0.24f;

    // Per-MPE member expression
    float memberBendRangeSt = 48.0f;
    std::array<float, 17> memberBendSt{};
    std::array<float, 17> memberPressure{};
    std::array<float, 17> memberSlide{};

    // Motion clocks
    hba::dsp::LaneClock laneClock{};
    hba::core::ModPlayback<MotionTraits> modPlayback{};
    double freeClockSec = 0.0;
    double internalPpq = 0.0;
    ModSourceValues modSources{};

    // Stereo Bus Neural Jawari Curved Bridge + LR4 Sub-Mono + Space + Limiter
    NeuralJawariChannel jawariL;
    NeuralJawariChannel jawariR;
    double smoothJawariNote = 48.0;
    double smoothPress = 0.32;
    double smoothCurve = 0.42;
    double smoothYield = 0.32;
    double smoothRecoil = 0.30;
    double smoothLogRecoilHz = 9.41;
    double smoothSpan = 0.46;
    double smoothDrive = 0.28;
    double smoothMix = 1.0;
    double smoothTilt = 0.18;
    double smoothExtIn = 0.0;
    bool jawariSmoothInit = false;

    hba::dsp::Lr4Split monoSplitL;
    hba::dsp::Lr4Split monoSplitR;
    SymphonicEnsemble chorus;
    HadamardCrystalEcho echo;
    double smoothChorusMix = 0.0;
    double smoothEchoMix = 0.0;
    double smoothOutGain = 1.0;
    bool spaceSmoothInit = false;

    // Lock-free Touch Play state
    std::atomic<std::uint64_t> touchPacked{0u};
    bool touchWasActive = false;
    std::array<int, 4> touchNotes{-1, -1, -1, -1};
    int touchNoteCount = 0;

    // Telemetry capture
    hba::dsp::LogSpectrum<kTelemetrySpecBins> spectrum;
    std::array<float, kTelemetryOrbitPts> orbitRingX1{};
    std::array<float, kTelemetryOrbitPts> orbitRingX2{};
    std::array<float, kTelemetryOrbitPts> orbitRingX3{};
    std::array<float, kTelemetryOrbitPts> orbitRingX4{};
    int orbitWrite = 0;
    int orbitDecim = 0;

    std::array<float, kTelemetryWavePts> waveRingIn{};
    std::array<float, kTelemetryWavePts> waveRingOut{};
    int waveWrite = 0;
    int waveDecim = 0;
    TelemetrySnapshot telemetry{};

    void prepare(double sr, int /*maxBlockSize*/) {
        sampleRate = std::clamp(std::isfinite(sr) ? sr : 48000.0, 8000.0, 384000.0);
        if (!tuning.custom && tuning.keyHz[69] <= 0.0)
            tuning.resetEqual12();
        for (int i = 0; i < kMaxVoices; ++i) {
            auto& v = voices[static_cast<std::size_t>(i)];
            v.voiceRnd =
                -1.0f + 2.0f * (static_cast<float>((i * 7 + 3) % kMaxVoices) / static_cast<float>(kMaxVoices - 1));
            v.prepare();
        }
        jawariL.prepare(sampleRate);
        jawariR.prepare(sampleRate);
        chorus.prepare(sampleRate);
        echo.prepare(sampleRate);
        spectrum.prepare(sampleRate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (int i = 0; i < kMaxVoices; ++i)
            voices[static_cast<std::size_t>(i)].reset();
        monoStack.clear();
        pedals = {};
        noteCounter = 0;
        lastMidiNote = 48;
        hasLastNote = false;
        touchWasActive = false;
        touchNoteCount = 0;
        for (int i = 0; i < 4; ++i)
            touchNotes[static_cast<std::size_t>(i)] = -1;
        for (int ch = 0; ch < 17; ++ch) {
            memberBendSt[static_cast<std::size_t>(ch)] = 0.0f;
            memberPressure[static_cast<std::size_t>(ch)] = 0.0f;
            memberSlide[static_cast<std::size_t>(ch)] = 0.0f;
        }
        laneClock = {};
        freeClockSec = 0.0;
        internalPpq = 0.0;
        for (int m = 0; m < kModCount; ++m)
            modPlayback[static_cast<std::size_t>(m)] = {};
        for (int s = 0; s < kModSourceCount; ++s)
            modSources[static_cast<std::size_t>(s)] = 0.0;
        jawariL.warmup();
        jawariR.warmup();
        smoothJawariNote = 48.0;
        jawariSmoothInit = false;
        monoSplitL.reset();
        monoSplitR.reset();
        chorus.reset();
        echo.reset();
        spaceSmoothInit = false;
        spectrum.reset();
        for (int i = 0; i < kTelemetryOrbitPts; ++i) {
            orbitRingX1[static_cast<std::size_t>(i)] = 0.0f;
            orbitRingX2[static_cast<std::size_t>(i)] = 0.0f;
            orbitRingX3[static_cast<std::size_t>(i)] = 0.0f;
            orbitRingX4[static_cast<std::size_t>(i)] = 0.0f;
        }
        orbitWrite = 0;
        orbitDecim = 0;
        for (int i = 0; i < kTelemetryWavePts; ++i) {
            waveRingIn[static_cast<std::size_t>(i)] = 0.0f;
            waveRingOut[static_cast<std::size_t>(i)] = 0.0f;
        }
        waveWrite = 0;
        waveDecim = 0;
        telemetry = {};
        telemetry.sampleRate = static_cast<float>(sampleRate);
        telemetry.oversampling = osFactor;
    }

    void setOversampling(int factor) noexcept HBA_NONBLOCKING {
        const int next = (factor == 1 || factor == 2 || factor == 4) ? factor : 2;
        if (next == osFactor)
            return;
        osFactor = next;
        for (int i = 0; i < kMaxVoices; ++i) {
            auto& v = voices[static_cast<std::size_t>(i)];
            v.decim2L.reset();
            v.decim2R.reset();
            v.decim4L.reset();
            v.decim4R.reset();
        }
        telemetry.oversampling = osFactor;
    }

    int allocateVoice(int midiNote, int memberChannel) noexcept HBA_NONBLOCKING {
        return static_cast<int>(hba::dsp::chooseVoice(
            voices,
            [&](const Voice& v) { return v.active && v.midiNote == midiNote && v.memberChannel == memberChannel; },
            [](const Voice& v) { return !v.active; },
            [](const Voice& v) {
                return (v.held ? 1000.0 : 0.0) + v.ampEnv.level() * 100.0 + static_cast<double>(v.age) * 1.0e-6;
            }));
    }

    void triggerVoice(int idx, int midiNote, float velocity, int memberChannel, bool legatoSlide, bool shouldGlide,
                      double glideFromPitch) noexcept HBA_NONBLOCKING {
        auto& v = voices[static_cast<std::size_t>(idx)];
        const bool wasActive = v.active;
        v.active = true;
        v.held = true;
        v.sustained = false;
        v.midiNote = midiNote;
        v.memberChannel = std::clamp(memberChannel, kAudition, 16);
        v.velocity = std::clamp(velocity, 0.01f, 1.0f);
        v.notePressure = 0.0f;
        v.releaseVelocity = 0.0f;
        v.slideTravel = 0.0;
        v.age = ++noteCounter;
        v.targetPitch = tuning.keyMidi(midiNote);
        v.currentPitch = shouldGlide ? glideFromPitch : v.targetPitch;

        const auto& sp = weights::kSpecies[std::clamp(lastSpecies, 0, kSpeciesCount - 1)];
        if (!wasActive || !legatoSlide) {
            if (!wasActive) {
                v.subPhase = 0.0;
                v.sm.init = false;
                v.playedVelocity = static_cast<double>(v.velocity);
                v.toneL.reset();
                v.toneR.reset();
                v.decim2L.reset();
                v.decim2R.reset();
                v.decim4L.reset();
                v.decim4R.reset();
            }
            for (int u = 0; u < kMaxUnison; ++u) {
                const double seed =
                    (u == 0) ? 0.0 : wrapPhase01(static_cast<double>(idx * 7 + u * 13) * 0.6180339887498949);
                v.osc[static_cast<std::size_t>(u)].trigger(sp, lastCatchAmt, v.velocity, seed);
            }
            v.ampEnv.setReleaseVelocity(0.0f);
            v.brgEnv.setReleaseVelocity(0.0f);
            v.modEnv.setReleaseVelocity(0.0f);
            v.ampEnv.trigger();
            v.brgEnv.trigger();
            v.modEnv.trigger();
        }
        lastMidiNote = midiNote;
        hasLastNote = true;
        laneClock.noteSec = 0.0;
        laneClock.notePpq = 0.0;
        laneClock.releasePpq = -1.0;
        ++laneClock.seed;
    }

    bool returnToHeld(VoiceMode mode) noexcept HBA_NONBLOCKING {
        const auto key = monoStack.top();
        if (key.note < 0)
            return false;
        auto& v = voices[0];
        v.midiNote = key.note;
        v.targetPitch = tuning.keyMidi(key.note);
        v.held = true;
        v.sustained = false;
        if (key.channel != 1 || v.memberChannel != 1)
            v.velocity = key.velocity;
        v.memberChannel = key.channel;
        v.notePressure = key.channel > 1 ? key.pressure : 0.0f;
        if (mode == VoiceMode::mono) {
            const auto& sp = weights::kSpecies[std::clamp(lastSpecies, 0, kSpeciesCount - 1)];
            for (int u = 0; u < kMaxUnison; ++u) {
                const double seed = (u == 0) ? 0.0 : wrapPhase01(static_cast<double>(u * 13) * 0.6180339887498949);
                v.osc[static_cast<std::size_t>(u)].trigger(sp, lastCatchAmt, v.velocity, seed);
            }
            v.ampEnv.setReleaseVelocity(0.0f);
            v.brgEnv.setReleaseVelocity(0.0f);
            v.modEnv.setReleaseVelocity(0.0f);
            v.ampEnv.trigger();
            v.brgEnv.trigger();
            v.modEnv.trigger();
        }
        return true;
    }

    void releaseAll(bool keepAudition, int member = 0) noexcept HBA_NONBLOCKING {
        if (keepAudition)
            monoStack.clearMidi(member);
        else
            monoStack.clear();
        bool stillHeld = false;
        for (int i = 0; i < kMaxVoices; ++i) {
            auto& v = voices[static_cast<std::size_t>(i)];
            if (keepAudition && v.active) {
                if (v.memberChannel == kAudition || (member && v.memberChannel != member)) {
                    stillHeld |= v.held || v.sustained;
                    continue;
                }
                if (lastVoiceMode != VoiceMode::poly && i == 0 && returnToHeld(lastVoiceMode)) {
                    stillHeld = true;
                    continue;
                }
            }
            v.held = false;
            v.sustained = false;
            v.ampEnv.release();
            v.brgEnv.release();
            v.modEnv.release();
        }
        if (!stillHeld)
            laneClock.releasePpq = laneClock.notePpq;
    }

    void setVoiceMode(VoiceMode mode) noexcept HBA_NONBLOCKING {
        const bool crossed = (mode == VoiceMode::poly) != (lastVoiceMode == VoiceMode::poly);
        lastVoiceMode = mode;
        if (!crossed)
            return;
        releaseAll(false);
        touchWasActive = false;
        touchNoteCount = 0;
        for (int i = 0; i < 4; ++i)
            touchNotes[static_cast<std::size_t>(i)] = -1;
    }

    void noteOn(int midiNote, float velocity, int memberChannel, VoiceMode vMode,
                GlideMode gMode) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        if (!tuning.isMapped(note))
            return;
        const int ch = std::clamp(memberChannel, kAudition, 16);
        if (vMode == VoiceMode::poly) {
            const int idx = allocateVoice(note, ch);
            const bool shouldGlide = (gMode == GlideMode::always) && hasLastNote;
            triggerVoice(idx, note, velocity, ch, false, shouldGlide, tuning.keyMidi(lastMidiNote));
            return;
        }
        const bool hadHeld = monoStack.top().note >= 0;
        monoStack.push(note, ch, std::clamp(velocity, 0.01f, 1.0f));
        auto& v0 = voices[0];
        const bool legatoNoRetrig = (vMode == VoiceMode::legato) && hadHeld && v0.active;
        const bool shouldGlide = ((gMode == GlideMode::always) && hasLastNote) || (hadHeld && v0.active);
        const double glideFrom = v0.active ? v0.currentPitch : tuning.keyMidi(lastMidiNote);
        triggerVoice(0, note, velocity, ch, legatoNoRetrig, shouldGlide, glideFrom);
    }

    void noteOff(int midiNote, int memberChannel, float releaseVelocity, VoiceMode vMode) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        const int ch = std::clamp(memberChannel, kAudition, 16);
        const float liftVel = (ch > 1) ? std::clamp(releaseVelocity, 0.0f, 1.0f) : 0.0f;
        if (vMode != VoiceMode::poly) {
            monoStack.release(note, ch);
            auto& v0 = voices[0];
            if (!v0.held || note != v0.midiNote || ch != v0.memberChannel || returnToHeld(vMode))
                return;
            v0.releaseVelocity = liftVel;
            if (pedals.holds(ch)) {
                voices[0].held = false;
                voices[0].sustained = true;
            } else {
                voices[0].held = false;
                voices[0].ampEnv.setReleaseVelocity(liftVel);
                voices[0].brgEnv.setReleaseVelocity(liftVel);
                voices[0].modEnv.setReleaseVelocity(liftVel);
                voices[0].ampEnv.release();
                voices[0].brgEnv.release();
                voices[0].modEnv.release();
                if (laneClock.releasePpq < 0.0)
                    laneClock.releasePpq = laneClock.notePpq;
            }
            return;
        }
        bool anyHeld = false;
        for (int i = 0; i < kMaxVoices; ++i) {
            auto& v = voices[static_cast<std::size_t>(i)];
            if (v.active && v.midiNote == note && v.memberChannel == ch) {
                v.held = false;
                v.releaseVelocity = liftVel;
                if (pedals.holds(ch)) {
                    v.sustained = true;
                } else {
                    v.ampEnv.setReleaseVelocity(liftVel);
                    v.brgEnv.setReleaseVelocity(liftVel);
                    v.modEnv.setReleaseVelocity(liftVel);
                    v.ampEnv.release();
                    v.brgEnv.release();
                    v.modEnv.release();
                }
            }
            if (v.active && (v.held || v.sustained))
                anyHeld = true;
        }
        if (!anyHeld && laneClock.releasePpq < 0.0)
            laneClock.releasePpq = laneClock.notePpq;
    }

    void applySustain(bool down, int member = 0) noexcept HBA_NONBLOCKING {
        if (pedals.set(down, member)) {
            bool releasedAny = false;
            bool anyHeld = false;
            for (int i = 0; i < kMaxVoices; ++i) {
                auto& v = voices[static_cast<std::size_t>(i)];
                if (v.active && v.sustained && !pedals.holds(v.memberChannel)) {
                    v.sustained = false;
                    if (!v.held) {
                        v.ampEnv.setReleaseVelocity(v.releaseVelocity);
                        v.brgEnv.setReleaseVelocity(v.releaseVelocity);
                        v.modEnv.setReleaseVelocity(v.releaseVelocity);
                        v.ampEnv.release();
                        v.brgEnv.release();
                        v.modEnv.release();
                        releasedAny = true;
                    }
                }
                if (v.active && (v.held || v.sustained))
                    anyHeld = true;
            }
            if (releasedAny && !anyHeld && laneClock.releasePpq < 0.0)
                laneClock.releasePpq = laneClock.notePpq;
        }
    }

    void syncTouchPlay(VoiceMode vMode, GlideMode gMode) noexcept HBA_NONBLOCKING {
        const std::uint64_t packed = touchPacked.load(std::memory_order_acquire);
        const bool touchActive = (packed & 1u) != 0u;
        const int touchChordMode = static_cast<int>((packed >> 1) & 3u);
        const int touchMidiNote = static_cast<int>((packed >> 3) & 0x7fu);

        auto releaseTouch = [&]() noexcept {
            for (int i = 0; i < touchNoteCount; ++i) {
                if (touchNotes[static_cast<std::size_t>(i)] >= 0)
                    noteOff(touchNotes[static_cast<std::size_t>(i)], kAudition, 0.0f, vMode);
                touchNotes[static_cast<std::size_t>(i)] = -1;
            }
            touchNoteCount = 0;
        };

        if (!touchActive) {
            if (touchWasActive)
                releaseTouch();
            touchWasActive = false;
            return;
        }

        const int root = std::clamp(touchMidiNote, 24, 96);
        int desired[4] = {root, -1, -1, -1};
        int count = 1;
        if (vMode == VoiceMode::poly) {
            if (touchChordMode == 1) {
                desired[1] = root + 3;
                desired[2] = root + 7;
                desired[3] = root + 10;
                count = 4;
            } else if (touchChordMode == 2) {
                desired[1] = root + 4;
                desired[2] = root + 7;
                desired[3] = root + 11;
                count = 4;
            } else if (touchChordMode == 3) {
                desired[1] = root + 7;
                desired[2] = root + 14;
                count = 3;
            }
        }
        bool changed = !touchWasActive || count != touchNoteCount;
        for (int i = 0; i < count && !changed; ++i)
            if (touchNotes[static_cast<std::size_t>(i)] != desired[i])
                changed = true;
        if (changed) {
            if (touchWasActive)
                releaseTouch();
            for (int i = 0; i < count; ++i) {
                touchNotes[static_cast<std::size_t>(i)] = desired[i];
                noteOn(desired[i], i == 0 ? 0.86f : 0.78f, kAudition, vMode, gMode);
            }
            touchNoteCount = count;
            touchWasActive = true;
        }
    }

    void process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                 float* outR, int numSamples, const ProcessExtra& extra) noexcept HBA_NONBLOCKING {
        if (numSamples <= 0 || outL == nullptr || outR == nullptr)
            return;

        hba::dsp::ScopedFlushDenormals noDenormals;

        const auto vMode = static_cast<VoiceMode>(params.choice(ParamId::voiceMode));
        const auto gMode = static_cast<GlideMode>(params.choice(ParamId::glideMode));
        setVoiceMode(vMode);
        lastGlideMode = gMode;
        lastSpecies = params.choice(ParamId::oscSpecies);
        lastCatchAmt = params[ParamId::catchAmt];
        syncTouchPlay(vMode, gMode);

        const double bpm = std::clamp(std::isfinite(transport.bpm) ? transport.bpm : 120.0, 20.0, 300.0);
        const double beatsPerSec = bpm / 60.0;
        const double bendRangeSt = static_cast<double>(
            kBendSemitones[static_cast<std::size_t>(std::clamp(params.choice(ParamId::bendRange), 0, 4))]);
        const double masterBendSt = expression.hasMasterBendSt
                                        ? static_cast<double>(expression.masterBendSt)
                                        : static_cast<double>(expression.pitchBend) * bendRangeSt;

        const int globalOctave = static_cast<int>(std::lround(params[ParamId::octave]));
        const int oscOctave = static_cast<int>(std::lround(params[ParamId::oscOctave]));
        const int subOctShift = (params.choice(ParamId::subOctave) == 0) ? -12 : 0;
        const int speciesIdx = std::clamp(params.choice(ParamId::oscSpecies), 0, kSpeciesCount - 1);
        const auto& species = weights::kSpecies[speciesIdx];
        const SpeciesEval speciesEval = SpeciesEval::make(species);
        const int uniCount =
            kUnisonCounts[static_cast<std::size_t>(std::clamp(params.choice(ParamId::unisonVoices), 0, 3))];
        const auto toneModel = static_cast<ToneModel>(params.choice(ParamId::toneModel));
        const bool subToBridge = params.on(ParamId::subToBridge);
        const bool echoSync = params.on(ParamId::echoSync);
        const int echoDiv = params.choice(ParamId::echoDiv);
        const bool limitOn = params.on(ParamId::limit);
        const double ceilingLin = hba::dsp::dbToGain(static_cast<double>(params[ParamId::ceiling]));

        const double effectiveSr = sampleRate * static_cast<double>(osFactor);
        const float effectiveSrF = static_cast<float>(effectiveSr);
        const float eCatchDecay = std::exp(-1.0f / (0.050f * effectiveSrF));
        const float dcCoeff = 1.0f - (kTwoPiF * 15.0f / effectiveSrF);
        const int minSubSteps = (osFactor >= 2) ? 1 : 2;
        const double voiceSmoothAlpha = 1.0 - std::exp(-1.0 / (0.008 * sampleRate));
        const double busSmoothAlpha = 1.0 - std::exp(-1.0 / (0.010 * sampleRate));
        const double glideMs = std::max(0.0, static_cast<double>(params[ParamId::glideMs]));
        const double glideAlpha = (glideMs > 0.1) ? (1.0 - std::exp(-2.302585 / (glideMs * 0.001 * sampleRate))) : 1.0;

        float peakL = 0.0f;
        float peakR = 0.0f;
        float maxLimGrDb = 0.0f;
        double sumLL = 0.0;
        double sumRR = 0.0;
        double sumLR = 0.0;

        Params lastModParams = params;
        ModConfigs lastLiveMods = hba::core::modConfigs<MotionTraits>(params);
        std::array<float, kModSourceCount> lastSources{};
        double lastEffectiveRecoilHz = static_cast<double>(params[ParamId::jawariHz]);
        double lastEffectiveToneHz = static_cast<double>(params[ParamId::toneCutoff]);
        float lastEffectivePinch = params[ParamId::pinch];
        float lastEffectiveBif = params[ParamId::bifurcate];
        float lastEffectiveTorus = params[ParamId::torus];
        float lastEffectiveCatch = 0.0f;

        if (transport.playing)
            internalPpq = transport.ppq;

        bool hasPerVoicePressRoute = false;
        bool hasPerVoiceSlideRoute = false;
        for (int ri = 0; ri < kModSlotCount; ++ri) {
            const auto& rt = routes[static_cast<std::size_t>(ri)];
            if (rt.source == ModSource::off || std::abs(rt.amount) <= 1.0e-4f)
                continue;
            const ParamId destParam = Matrix::destInfo(rt.dest).param;
            const bool perVoiceDest = destParam == ParamId::pinch || destParam == ParamId::bifurcate ||
                                      destParam == ParamId::torus || destParam == ParamId::oscLevel ||
                                      destParam == ParamId::subLevel || destParam == ParamId::toneCutoff ||
                                      destParam == ParamId::toneRes || destParam == ParamId::toneEnvAmt ||
                                      destParam == ParamId::unisonDetune || destParam == ParamId::unisonSpread;
            if (!perVoiceDest)
                continue;
            if (rt.source == ModSource::pressure)
                hasPerVoicePressRoute = true;
            else if (rt.source == ModSource::slide)
                hasPerVoiceSlideRoute = true;
        }

        int pos = 0;
        while (pos < numSamples) {
            const int chunk = std::min(kControlBlock, numSamples - pos);
            const double chunkSec = static_cast<double>(chunk) / sampleRate;
            const double chunkPpq = chunkSec * beatsPerSec;

            // 1. Advance global Motion modulators
            bool anyHeldOrActive = false;
            int leadVoice = -1;
            std::uint64_t bestAge = 0;
            for (int i = 0; i < kMaxVoices; ++i) {
                const auto& v = voices[static_cast<std::size_t>(i)];
                if (v.active) {
                    anyHeldOrActive = true;
                    if (v.age >= bestAge) {
                        bestAge = v.age;
                        leadVoice = i;
                    }
                }
            }

            laneClock.hostPpq = transport.playing
                                    ? (transport.ppq + (static_cast<double>(pos) / sampleRate) * beatsPerSec)
                                    : internalPpq;
            laneClock.freeSec = freeClockSec;

            for (int m = 0; m < kMacroCount; ++m)
                modSources[static_cast<std::size_t>(macroSource(m))] = static_cast<double>(params[macroParam(m)]);
            modSources[static_cast<std::size_t>(ModSource::bend)] = static_cast<double>(expression.pitchBend);
            modSources[static_cast<std::size_t>(ModSource::wheel)] = static_cast<double>(expression.modWheel);
            modSources[static_cast<std::size_t>(ModSource::slide)] = static_cast<double>(expression.slide);
            modSources[static_cast<std::size_t>(ModSource::pressure)] = static_cast<double>(expression.pressure);

            double motionScale = 1.0;
            lastLiveMods = hba::core::runModulators<MotionTraits>(params, routes, curves, laneClock, modSources,
                                                                  motionScale, &modPlayback);

            ModSourceValues globalSources = modSources;

            // Pick lead voice expression for bus-level modulation (Jawari + Space)
            double leadBrgEnv = 0.0;
            double leadModEnv = 0.0;
            double leadVel = 0.8;
            double leadKeyPitch = static_cast<double>(lastMidiNote);
            if (leadVoice >= 0) {
                const auto& lv = voices[static_cast<std::size_t>(leadVoice)];
                leadBrgEnv = lv.brgEnv.level();
                leadModEnv = lv.modEnv.level();
                leadVel = lv.playedVelocity;
                leadKeyPitch = lv.currentPitch;
                globalSources[static_cast<std::size_t>(ModSource::brgEnv)] = leadBrgEnv;
                globalSources[static_cast<std::size_t>(ModSource::modEnv)] = leadModEnv;
                globalSources[static_cast<std::size_t>(ModSource::vel)] = leadVel;
                globalSources[static_cast<std::size_t>(ModSource::key)] =
                    std::clamp((lv.currentPitch - 60.0) / 48.0, -1.0, 1.0);
                globalSources[static_cast<std::size_t>(ModSource::voiceRnd)] = static_cast<double>(lv.voiceRnd);
                const int leadCh = (lv.memberChannel >= 2 && lv.memberChannel <= 16) ? lv.memberChannel : 0;
                if (leadCh) {
                    const double leadChBendSt = static_cast<double>(memberBendSt[static_cast<std::size_t>(leadCh)]);
                    globalSources[static_cast<std::size_t>(ModSource::bend)] = std::clamp(
                        (masterBendSt + leadChBendSt) / std::max(1.0, static_cast<double>(memberBendRangeSt)), -1.0,
                        1.0);
                    globalSources[static_cast<std::size_t>(ModSource::slide)] = std::clamp(
                        static_cast<double>(expression.slide + memberSlide[static_cast<std::size_t>(leadCh)]), -1.0,
                        1.0);
                    globalSources[static_cast<std::size_t>(ModSource::pressure)] =
                        std::max(static_cast<double>(expression.pressure),
                                 std::max(static_cast<double>(memberPressure[static_cast<std::size_t>(leadCh)]),
                                          static_cast<double>(lv.notePressure)));
                } else {
                    globalSources[static_cast<std::size_t>(ModSource::pressure)] =
                        std::max(static_cast<double>(expression.pressure), static_cast<double>(lv.notePressure));
                }
            }

            const Params busMod = Matrix::apply(params, Matrix::sums(routes, globalSources));
            lastModParams = busMod;
            for (int s = 0; s < kModSourceCount; ++s)
                lastSources[static_cast<std::size_t>(s)] =
                    static_cast<float>(globalSources[static_cast<std::size_t>(s)]);

            // Envelope rates (from modulated params)
            const AdsrCoefs ampCoefs = makeAdsrCoefs(sampleRate, busMod[ParamId::ampAttack], busMod[ParamId::ampDecay],
                                                     busMod[ParamId::ampSustain], busMod[ParamId::ampRelease]);
            const AdsrCoefs brgCoefs = makeAdsrCoefs(sampleRate, busMod[ParamId::brgAttack], busMod[ParamId::brgDecay],
                                                     busMod[ParamId::brgSustain], busMod[ParamId::brgRelease]);
            const AdsrCoefs modCoefs = makeAdsrCoefs(sampleRate, busMod[ParamId::modAttack], busMod[ParamId::modDecay],
                                                     busMod[ParamId::modSustain], busMod[ParamId::modRelease]);

            // 2. Render active voices into chunk stereo mix (main + clean-bypass sub bus)
            std::array<double, kControlBlock> mixL{};
            std::array<double, kControlBlock> mixR{};
            std::array<double, kControlBlock> cleanSub{};

            const double velToAmp = static_cast<double>(busMod[ParamId::velToAmp]);
            const double velToBridge = static_cast<double>(busMod[ParamId::velToBridge]);
            const double toneKeyTrack = static_cast<double>(busMod[ParamId::toneKeyTrack]);

            for (int vi = 0; vi < kMaxVoices; ++vi) {
                auto& v = voices[static_cast<std::size_t>(vi)];
                if (!v.active)
                    continue;

                ModSourceValues vSrc = modSources;
                vSrc[static_cast<std::size_t>(ModSource::brgEnv)] = v.brgEnv.level();
                vSrc[static_cast<std::size_t>(ModSource::modEnv)] = v.modEnv.level();
                vSrc[static_cast<std::size_t>(ModSource::vel)] = v.playedVelocity;
                vSrc[static_cast<std::size_t>(ModSource::key)] = std::clamp((v.currentPitch - 60.0) / 48.0, -1.0, 1.0);
                vSrc[static_cast<std::size_t>(ModSource::voiceRnd)] = static_cast<double>(v.voiceRnd);
                const int mCh = (v.memberChannel >= 2 && v.memberChannel <= 16) ? v.memberChannel : 0;
                const double chBendSt = mCh ? static_cast<double>(memberBendSt[static_cast<std::size_t>(mCh)]) : 0.0;
                if (mCh) {
                    const double totalBendNorm = std::clamp(
                        (masterBendSt + chBendSt) / std::max(1.0, static_cast<double>(memberBendRangeSt)), -1.0, 1.0);
                    vSrc[static_cast<std::size_t>(ModSource::bend)] = totalBendNorm;
                    vSrc[static_cast<std::size_t>(ModSource::slide)] = std::clamp(
                        static_cast<double>(expression.slide + memberSlide[static_cast<std::size_t>(mCh)]), -1.0, 1.0);
                    vSrc[static_cast<std::size_t>(ModSource::pressure)] =
                        std::max(static_cast<double>(expression.pressure),
                                 std::max(static_cast<double>(memberPressure[static_cast<std::size_t>(mCh)]),
                                          static_cast<double>(v.notePressure)));
                } else {
                    vSrc[static_cast<std::size_t>(ModSource::pressure)] =
                        std::max(static_cast<double>(expression.pressure), static_cast<double>(v.notePressure));
                }

                const Params vp = Matrix::apply(params, Matrix::sums(routes, vSrc));
                double targetPinch = static_cast<double>(vp[ParamId::pinch]);
                double targetBif = static_cast<double>(vp[ParamId::bifurcate]);
                double targetTorus = static_cast<double>(vp[ParamId::torus]);
                const double targetOscLvl = static_cast<double>(vp[ParamId::oscLevel]);
                const double targetSubLvl = static_cast<double>(vp[ParamId::subLevel]);
                double targetLogCut = std::log2(std::max(20.0, static_cast<double>(vp[ParamId::toneCutoff])));
                const double targetRes = static_cast<double>(vp[ParamId::toneRes]);
                const double targetToneEnv = static_cast<double>(vp[ParamId::toneEnvAmt]);
                const double targetDet = static_cast<double>(vp[ParamId::unisonDetune]);
                const double targetSpread = static_cast<double>(vp[ParamId::unisonSpread]);

                // MPE member fingers touch the oscillator and tone filter directly when no explicit
                // per-voice Pressure or Slide matrix route already owns that expression axis.
                if (mCh) {
                    if (!hasPerVoicePressRoute) {
                        const double mPress =
                            v.held ? std::max(static_cast<double>(memberPressure[static_cast<std::size_t>(mCh)]),
                                              static_cast<double>(v.notePressure))
                                   : 0.0;
                        targetPinch = std::clamp(targetPinch + (1.0 - targetPinch) * (0.45 * mPress), 0.0, 1.0);
                        targetBif = std::clamp(targetBif + (1.0 - targetBif) * (0.28 * mPress), 0.0, 1.0);
                    }
                    if (!hasPerVoiceSlideRoute) {
                        const double touchAlpha = 1.0 - std::exp(-static_cast<double>(chunk) / (0.009 * sampleRate));
                        if (v.held) {
                            v.slideTravel +=
                                (static_cast<double>(memberSlide[static_cast<std::size_t>(mCh)]) - v.slideTravel) *
                                touchAlpha;
                        }
                        const double mSlide = v.slideTravel;
                        targetTorus =
                            std::clamp(targetTorus + (1.0 - targetTorus) * (0.35 * std::abs(mSlide)), 0.0, 1.0);
                        targetLogCut = std::clamp(targetLogCut + 1.8 * mSlide, std::log2(20.0), std::log2(20000.0));
                    }
                }

                if (!v.sm.init) {
                    v.sm.pinch = targetPinch;
                    v.sm.bifurcate = targetBif;
                    v.sm.torus = targetTorus;
                    v.sm.oscLevel = targetOscLvl;
                    v.sm.subLevel = targetSubLvl;
                    v.sm.logToneCut = targetLogCut;
                    v.sm.toneRes = targetRes;
                    v.sm.toneEnvAmt = targetToneEnv;
                    v.sm.detune = targetDet;
                    v.sm.spread = targetSpread;
                    v.sm.init = true;
                }

                // Compute chunk-rate unison detune & equal-power pan tables
                std::array<double, kMaxUnison> uniRatio{};
                std::array<double, kMaxUnison> uniGainL{};
                std::array<double, kMaxUnison> uniGainR{};
                const double uniNorm = 1.0 / std::sqrt(static_cast<double>(uniCount));
                for (int u = 0; u < uniCount; ++u) {
                    const double frac = (uniCount == 1)
                                            ? 0.0
                                            : (-1.0 + 2.0 * static_cast<double>(u) / static_cast<double>(uniCount - 1));
                    const double cents = frac * 28.0 * v.sm.detune;
                    uniRatio[static_cast<std::size_t>(u)] = std::exp2(cents / 1200.0);
                    const double pan = frac * v.sm.spread;
                    const double ang = 0.25 * kPi * (pan + 1.0);
                    uniGainL[static_cast<std::size_t>(u)] = std::cos(ang) * 1.41421356237 * uniNorm;
                    uniGainR[static_cast<std::size_t>(u)] = std::sin(ang) * 1.41421356237 * uniNorm;
                }

                const double velGain = (1.0 - velToAmp) + velToAmp * v.playedVelocity;
                const double velCutOct = velToBridge * (v.playedVelocity - 0.5) * 1.6;
                const double basePitchOffset =
                    static_cast<double>((globalOctave + oscOctave) * 12) + masterBendSt + chBendSt;
                const double subPitchOffset =
                    static_cast<double>(globalOctave * 12 + subOctShift) + masterBendSt + chBendSt;

                // Precompute tone SVF coefficients per voice chunk (updated with brgEnv)
                const double envOct = v.sm.toneEnvAmt * v.brgEnv.level() * 5.0;
                const double ktOct = toneKeyTrack * ((v.currentPitch - 60.0) / 12.0);
                const double effToneHz = std::clamp(std::exp2(v.sm.logToneCut + envOct + ktOct + velCutOct), 20.0,
                                                    std::min(20000.0, 0.45 * sampleRate));
                v.effectiveToneHz = effToneHz;
                const double q1 = 0.7071067811865476 + v.sm.toneRes * 0.45;
                const double q2 = toneFilterQ(toneModel, v.sm.toneRes);
                const auto c1 = hba::dsp::SvfCoefs::make(effToneHz, q1, sampleRate);
                const auto c2 = hba::dsp::SvfCoefs::make(effToneHz, q2, sampleRate);

                if (vi == leadVoice) {
                    lastEffectiveToneHz = effToneHz;
                    lastEffectivePinch = static_cast<float>(v.sm.pinch);
                    lastEffectiveBif = static_cast<float>(v.sm.bifurcate);
                    lastEffectiveTorus = static_cast<float>(v.sm.torus);
                    lastEffectiveCatch = v.osc[0].eCatch;
                }

                for (int s = 0; s < chunk; ++s) {
                    v.playedVelocity += (static_cast<double>(v.velocity) - v.playedVelocity) * voiceSmoothAlpha;
                    v.currentPitch += (v.targetPitch - v.currentPitch) * glideAlpha;

                    v.sm.pinch += (targetPinch - v.sm.pinch) * voiceSmoothAlpha;
                    v.sm.bifurcate += (targetBif - v.sm.bifurcate) * voiceSmoothAlpha;
                    v.sm.torus += (targetTorus - v.sm.torus) * voiceSmoothAlpha;
                    v.sm.oscLevel += (targetOscLvl - v.sm.oscLevel) * voiceSmoothAlpha;
                    v.sm.subLevel += (targetSubLvl - v.sm.subLevel) * voiceSmoothAlpha;
                    v.sm.logToneCut += (targetLogCut - v.sm.logToneCut) * voiceSmoothAlpha;
                    v.sm.toneRes += (targetRes - v.sm.toneRes) * voiceSmoothAlpha;
                    v.sm.toneEnvAmt += (targetToneEnv - v.sm.toneEnvAmt) * voiceSmoothAlpha;
                    v.sm.detune += (targetDet - v.sm.detune) * voiceSmoothAlpha;
                    v.sm.spread += (targetSpread - v.sm.spread) * voiceSmoothAlpha;

                    const double amp = v.ampEnv.tick(ampCoefs.rates, ampCoefs.sus);
                    (void)v.brgEnv.tick(brgCoefs.rates, brgCoefs.sus);
                    (void)v.modEnv.tick(modCoefs.rates, modCoefs.sus);
                    if (!v.ampEnv.active()) {
                        v.active = false;
                        break;
                    }

                    const double glideOffset = v.currentPitch - v.targetPitch;
                    const double baseFreq = tuning.noteToHz(v.midiNote, glideOffset + basePitchOffset);
                    const OscStepEval stepEval =
                        OscStepEval::make(species, speciesEval, static_cast<float>(v.sm.bifurcate),
                                          static_cast<float>(v.sm.pinch), static_cast<float>(v.sm.torus));

                    float osBufL[hba::dsp::kMaxOversampling];
                    float osBufR[hba::dsp::kMaxOversampling];
                    for (int k = 0; k < osFactor; ++k) {
                        osBufL[k] = 0.0f;
                        osBufR[k] = 0.0f;
                    }
                    for (int u = 0; u < uniCount; ++u) {
                        const float fHz = static_cast<float>(baseFreq * uniRatio[static_cast<std::size_t>(u)]);
                        const float clampedHz = std::clamp(fHz, 8.0f, 0.42f * effectiveSrF);
                        const float dTauFull = kTwoPiF * clampedHz / effectiveSrF;
                        const int subSteps = std::clamp(static_cast<int>(std::ceil(dTauFull / 0.095f)), minSubSteps, 8);
                        const float hStep = dTauFull / static_cast<float>(subSteps);
                        const float chStep = std::cos(hStep);
                        const float shStep = std::sin(hStep);
                        const float gL = static_cast<float>(uniGainL[static_cast<std::size_t>(u)]);
                        const float gR = static_cast<float>(uniGainR[static_cast<std::size_t>(u)]);
                        auto& osc = v.osc[static_cast<std::size_t>(u)];
                        for (int k = 0; k < osFactor; ++k) {
                            const float y = osc.tickPrepared(species, stepEval, subSteps, hStep, chStep, shStep,
                                                             eCatchDecay, dcCoeff);
                            osBufL[k] += y * gL;
                            osBufR[k] += y * gR;
                        }
                    }

                    double decL = static_cast<double>(osBufL[0]);
                    double decR = static_cast<double>(osBufR[0]);
                    if (osFactor == 2) {
                        decL = static_cast<double>(v.decim2L.process(osBufL));
                        decR = static_cast<double>(v.decim2R.process(osBufR));
                    } else if (osFactor == 4) {
                        decL = static_cast<double>(v.decim4L.process(osBufL));
                        decR = static_cast<double>(v.decim4R.process(osBufR));
                    }
                    decL *= v.sm.oscLevel;
                    decR *= v.sm.oscLevel;

                    const double filtL = v.toneL.process(toneModel, c1, c2, decL);
                    const double filtR = v.toneR.process(toneModel, c1, c2, decR);

                    const double subFreq =
                        std::clamp(tuning.noteToHz(v.midiNote, glideOffset + subPitchOffset), 16.0, 0.40 * sampleRate);
                    v.subPhase = wrapPhase01(v.subPhase + subFreq / sampleRate);
                    const double subSample = std::sin(kTwoPi * v.subPhase) * v.sm.subLevel * 0.65;

                    const double voiceGain = amp * velGain * 0.36;
                    if (subToBridge) {
                        mixL[static_cast<std::size_t>(s)] += (filtL + subSample) * voiceGain;
                        mixR[static_cast<std::size_t>(s)] += (filtR + subSample) * voiceGain;
                    } else {
                        mixL[static_cast<std::size_t>(s)] += filtL * voiceGain;
                        mixR[static_cast<std::size_t>(s)] += filtR * voiceGain;
                        cleanSub[static_cast<std::size_t>(s)] += subSample * voiceGain;
                    }

                    // Capture live 4D phase-portrait points from the lead active voice
                    if (vi == leadVoice) {
                        if (++orbitDecim >= 2) {
                            orbitDecim = 0;
                            const auto idx = static_cast<std::size_t>(orbitWrite);
                            orbitRingX1[idx] = v.osc[0].x[0];
                            orbitRingX2[idx] = v.osc[0].x[1];
                            orbitRingX3[idx] = v.osc[0].x[2];
                            orbitRingX4[idx] = v.osc[0].x[3];
                            orbitWrite = (orbitWrite + 1) % kTelemetryOrbitPts;
                        }
                    }
                }
            }

            // 3. Stereo Bus Real-Time Neural Jawari Curved-Bridge Contact Filter
            const double targetPress =
                std::clamp(static_cast<double>(busMod[ParamId::jawariPress]) +
                               static_cast<double>(busMod[ParamId::jawariEnvAmt]) * leadBrgEnv * 0.65 +
                               velToBridge * (leadVel - 0.5) * 0.35,
                           0.0, 1.0);
            const double targetCurve = static_cast<double>(busMod[ParamId::jawariCurve]);
            const double targetYield = static_cast<double>(busMod[ParamId::jawariYield]);
            const double targetRecoil = static_cast<double>(busMod[ParamId::jawariRecoil]);
            const double ktRatio = static_cast<double>(busMod[ParamId::jawariKeyTrack]);
            const double baseRecoilHz = static_cast<double>(busMod[ParamId::jawariHz]);
            const double ktMult = std::exp2(ktRatio * ((leadKeyPitch - 48.0) / 12.0));
            const double targetLogRecoilHz =
                std::log2(std::clamp(baseRecoilHz * ktMult, 60.0, std::min(3600.0, 0.35 * sampleRate)));
            const double targetSpan = static_cast<double>(busMod[ParamId::jawariSpan]);
            const double targetDrive = static_cast<double>(busMod[ParamId::jawariDrive]);
            const double targetMix = static_cast<double>(busMod[ParamId::jawariMix]);
            const double targetTilt = static_cast<double>(busMod[ParamId::jawariTilt]);
            const double targetExt = static_cast<double>(busMod[ParamId::extInput]);

            if (!jawariSmoothInit) {
                smoothJawariNote = leadKeyPitch;
                smoothPress = targetPress;
                smoothCurve = targetCurve;
                smoothYield = targetYield;
                smoothRecoil = targetRecoil;
                smoothLogRecoilHz = targetLogRecoilHz;
                smoothSpan = targetSpan;
                smoothDrive = targetDrive;
                smoothMix = targetMix;
                smoothTilt = targetTilt;
                smoothExtIn = targetExt;
                jawariSmoothInit = true;
            } else {
                const double chunkAlpha = 1.0 - std::exp(-static_cast<double>(chunk) / (0.010 * sampleRate));
                smoothJawariNote += (leadKeyPitch - smoothJawariNote) * chunkAlpha;
                smoothPress += (targetPress - smoothPress) * chunkAlpha;
                smoothCurve += (targetCurve - smoothCurve) * chunkAlpha;
                smoothYield += (targetYield - smoothYield) * chunkAlpha;
                smoothRecoil += (targetRecoil - smoothRecoil) * chunkAlpha;
                smoothLogRecoilHz += (targetLogRecoilHz - smoothLogRecoilHz) * chunkAlpha;
                smoothSpan += (targetSpan - smoothSpan) * chunkAlpha;
                smoothDrive += (targetDrive - smoothDrive) * chunkAlpha;
                smoothMix += (targetMix - smoothMix) * chunkAlpha;
                smoothTilt += (targetTilt - smoothTilt) * chunkAlpha;
                smoothExtIn += (targetExt - smoothExtIn) * chunkAlpha;
            }

            const float effRecoilHz = static_cast<float>(std::exp2(smoothLogRecoilHz));
            lastEffectiveRecoilHz = static_cast<double>(effRecoilHz);

            JawariChunkParams jpL{};
            jpL.press = static_cast<float>(std::clamp(smoothPress * (1.0 - 0.08 * smoothTilt), 0.0, 1.0));
            jpL.curve = static_cast<float>(smoothCurve);
            jpL.yield = static_cast<float>(smoothYield);
            jpL.recoil = static_cast<float>(smoothRecoil);
            jpL.recoilHz = static_cast<float>(std::clamp(effRecoilHz * (1.0 - 0.06 * smoothTilt), 60.0, 3600.0));
            jpL.span01 = static_cast<float>(smoothSpan);
            jpL.driveGain = jawariDriveGain(static_cast<float>(smoothDrive));
            jpL.mix = static_cast<float>(smoothMix);

            JawariChunkParams jpR = jpL;
            jpR.press = static_cast<float>(std::clamp(smoothPress * (1.0 + 0.08 * smoothTilt), 0.0, 1.0));
            jpR.recoilHz = static_cast<float>(std::clamp(effRecoilHz * (1.0 + 0.06 * smoothTilt), 60.0, 3600.0));

            jawariL.prepareChunk(jpL);
            jawariR.prepareChunk(jpR);

            // Space & Output params
            const double targetChorusMix = static_cast<double>(busMod[ParamId::chorusMix]);
            const double chorusDepth = static_cast<double>(busMod[ParamId::chorusDepth]);
            const double chorusRate = static_cast<double>(busMod[ParamId::chorusRate]);
            const double targetEchoMix = static_cast<double>(busMod[ParamId::echoMix]);
            const double echoDelaySec =
                echoDelaySeconds(echoSync, echoDiv, static_cast<double>(busMod[ParamId::echoTime]), bpm);
            const double echoFb = static_cast<double>(busMod[ParamId::echoFeedback]);
            const double echoDiff = static_cast<double>(busMod[ParamId::echoDiffusion]);
            const double echoDamp = static_cast<double>(busMod[ParamId::echoDamp]);
            const double targetOutGain = hba::dsp::dbToGain(static_cast<double>(busMod[ParamId::outputGain]));
            const auto monoCoefs = hba::dsp::butterworth(static_cast<double>(busMod[ParamId::monoBelow]), sampleRate);

            if (!spaceSmoothInit) {
                smoothChorusMix = targetChorusMix;
                smoothEchoMix = targetEchoMix;
                smoothOutGain = targetOutGain;
                spaceSmoothInit = true;
            }

            const bool useSidechain = !extra.bypassed && smoothExtIn > 1.0e-5 && extra.sidechainL != nullptr;

            for (int s = 0; s < chunk; ++s) {
                double inL = mixL[static_cast<std::size_t>(s)];
                double inR = mixR[static_cast<std::size_t>(s)];
                if (useSidechain) {
                    const float scL = extra.sidechainL[pos + s];
                    const float scR = extra.sidechainR != nullptr ? extra.sidechainR[pos + s] : scL;
                    if (std::isfinite(scL))
                        inL += static_cast<double>(scL) * smoothExtIn;
                    if (std::isfinite(scR))
                        inR += static_cast<double>(scR) * smoothExtIn;
                }

                float brgOutL = 0.0f;
                float brgOutR = 0.0f;
                NeuralJawariChannel::processStereo(jawariL, jawariR, static_cast<float>(inL), static_cast<float>(inR),
                                                   jpL, jpR, brgOutL, brgOutR);

                if (++waveDecim >= 3) {
                    waveDecim = 0;
                    const auto wIdx = static_cast<std::size_t>(waveWrite);
                    waveRingIn[wIdx] = static_cast<float>(0.5 * (inL + inR));
                    waveRingOut[wIdx] = 0.5f * (brgOutL + brgOutR);
                    waveWrite = (waveWrite + 1) % kTelemetryWavePts;
                }

                double sigL = static_cast<double>(brgOutL) + cleanSub[static_cast<std::size_t>(s)];
                double sigR = static_cast<double>(brgOutR) + cleanSub[static_cast<std::size_t>(s)];

                // LR4 Sub-Mono crossover (keeps sub energy rock-solid mono below Mono Below Hz)
                double loL = 0.0, hiL = 0.0, loR = 0.0, hiR = 0.0;
                monoSplitL.process(monoCoefs, sigL, loL, hiL);
                monoSplitR.process(monoCoefs, sigR, loR, hiR);
                const double loMono = 0.5 * (loL + loR);
                sigL = loMono + hiL;
                sigR = loMono + hiR;

                smoothChorusMix += (targetChorusMix - smoothChorusMix) * busSmoothAlpha;
                smoothEchoMix += (targetEchoMix - smoothEchoMix) * busSmoothAlpha;
                smoothOutGain += (targetOutGain - smoothOutGain) * busSmoothAlpha;

                chorus.process(sampleRate, smoothChorusMix, chorusDepth, chorusRate, sigL, sigR);
                echo.process(sampleRate, smoothEchoMix, echoDelaySec, echoFb, echoDiff, echoDamp, sigL, sigR);

                sigL *= smoothOutGain;
                sigR *= smoothOutGain;

                if (limitOn) {
                    const double limGain = hba::dsp::softClipLinked(sigL, sigR, 0.82 * ceilingLin, ceilingLin);
                    const float grDb = static_cast<float>(hba::dsp::gainToDb(std::clamp(limGain, 1.0e-4, 1.0)));
                    if (grDb < maxLimGrDb)
                        maxLimGrDb = grDb;
                }

                if (!std::isfinite(sigL))
                    sigL = 0.0;
                if (!std::isfinite(sigR))
                    sigR = 0.0;

                const float fL = extra.bypassed ? 0.0f : static_cast<float>(sigL);
                const float fR = extra.bypassed ? 0.0f : static_cast<float>(sigR);
                outL[pos + s] = fL;
                outR[pos + s] = fR;

                const float aL = std::abs(fL);
                const float aR = std::abs(fR);
                if (aL > peakL)
                    peakL = aL;
                if (aR > peakR)
                    peakR = aR;
                sumLL += static_cast<double>(fL) * static_cast<double>(fL);
                sumRR += static_cast<double>(fR) * static_cast<double>(fR);
                sumLR += static_cast<double>(fL) * static_cast<double>(fR);
                spectrum.push(0.5f * (fL + fR));
            }

            freeClockSec += chunkSec;
            internalPpq += chunkPpq;
            if (anyHeldOrActive) {
                laneClock.noteSec += chunkSec;
                laneClock.notePpq += chunkPpq;
            }

            pos += chunk;
        }

        // 4. Publish telemetry snapshot
        int activeCount = 0;
        float ampPeak = 0.0f;
        float brgPeak = 0.0f;
        float modPeak = 0.0f;
        for (int i = 0; i < kMaxVoices; ++i) {
            const auto& v = voices[static_cast<std::size_t>(i)];
            auto& tv = telemetry.voices[static_cast<std::size_t>(i)];
            tv.active = v.active;
            tv.midiNote = v.midiNote;
            tv.ampEnv = static_cast<float>(v.ampEnv.level());
            tv.brgEnv = static_cast<float>(v.brgEnv.level());
            if (v.active) {
                ++activeCount;
                if (tv.ampEnv > ampPeak)
                    ampPeak = tv.ampEnv;
                if (tv.brgEnv > brgPeak)
                    brgPeak = tv.brgEnv;
                const float mv = static_cast<float>(v.modEnv.level());
                if (mv > modPeak)
                    modPeak = mv;
            }
        }

        telemetry.peakL = peakL;
        telemetry.peakR = peakR;
        telemetry.limiterGrDb = maxLimGrDb;
        const double corrDen = std::sqrt(sumLL * sumRR);
        telemetry.stereoCorr = corrDen > 1.0e-12 ? static_cast<float>(std::clamp(sumLR / corrDen, -1.0, 1.0)) : 1.0f;
        telemetry.ampEnvPeak = ampPeak;
        telemetry.brgEnvPeak = brgPeak;
        telemetry.modEnvPeak = modPeak;
        telemetry.effectivePinch = lastEffectivePinch;
        telemetry.effectiveBifurcate = lastEffectiveBif;
        telemetry.effectiveTorus = lastEffectiveTorus;
        telemetry.effectiveCatch = lastEffectiveCatch;
        telemetry.effectivePress = static_cast<float>(smoothPress);
        telemetry.effectiveCurve = static_cast<float>(smoothCurve);
        telemetry.effectiveYield = static_cast<float>(smoothYield);
        telemetry.effectiveRecoil = static_cast<float>(smoothRecoil);
        telemetry.effectiveRecoilHz = static_cast<float>(lastEffectiveRecoilHz);
        telemetry.effectiveToneHz = static_cast<float>(lastEffectiveToneHz);
        telemetry.bridgePosL = jawariL.lastBPos;
        telemetry.bridgePosR = jawariR.lastBPos;
        telemetry.bridgeImpact = std::max(jawariL.lastImpact, jawariR.lastImpact);
        telemetry.activeVoices = activeCount;
        telemetry.active = activeCount > 0 || peakL > 1.0e-4f || peakR > 1.0e-4f;
        telemetry.sampleRate = static_cast<float>(sampleRate);
        telemetry.oversampling = osFactor;
        telemetry.bpm = static_cast<float>(bpm);
        telemetry.source = lastSources;
        telemetry.modulated = lastModParams;

        for (int i = 0; i < kTelemetryOrbitPts; ++i) {
            const auto srcIdx = static_cast<std::size_t>((orbitWrite + i) % kTelemetryOrbitPts);
            const auto dstIdx = static_cast<std::size_t>(i);
            telemetry.orbitX1[dstIdx] = orbitRingX1[srcIdx];
            telemetry.orbitX2[dstIdx] = orbitRingX2[srcIdx];
            telemetry.orbitX3[dstIdx] = orbitRingX3[srcIdx];
            telemetry.orbitX4[dstIdx] = orbitRingX4[srcIdx];
        }
        for (int i = 0; i < kTelemetryWavePts; ++i) {
            const auto srcIdx = static_cast<std::size_t>((waveWrite + i) % kTelemetryWavePts);
            const auto dstIdx = static_cast<std::size_t>(i);
            telemetry.bridgeWaveIn[dstIdx] = waveRingIn[srcIdx];
            telemetry.bridgeWaveOut[dstIdx] = waveRingOut[srcIdx];
        }
        for (int m = 0; m < kModCount; ++m) {
            const auto mi = static_cast<std::size_t>(m);
            const auto time = hba::dsp::resolveLaneTime(lastLiveMods, m);
            telemetry.modTime[mi] = time;
            telemetry.modPhases[mi] = static_cast<float>(hba::dsp::resolveLanePhase(lastLiveMods, m, laneClock));
            telemetry.modClock[mi] = time.mode == hba::dsp::LaneMode::freeRun      ? laneClock.freeSec
                                     : time.mode == hba::dsp::LaneMode::freeRetrig ? laneClock.noteSec
                                     : time.mode == hba::dsp::LaneMode::sync       ? laneClock.hostPpq
                                                                                   : laneClock.notePpq;
            telemetry.modValues[mi] = static_cast<float>(modSources[static_cast<std::size_t>(modulatorSource(m))]);
        }
        telemetry.spectrum = spectrum.smoothed;
    }
};

// =================================================================================================
// PUBLIC ENGINE WRAPPERS
// =================================================================================================
Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int maxBlockSize) { impl_->prepare(sampleRate, maxBlockSize); }
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }

void Engine::setOversamplingOverride(int factor) noexcept HBA_NONBLOCKING { impl_->setOversampling(factor); }

int Engine::latencyForOversampling(int factor) noexcept HBA_NONBLOCKING {
    if (factor == 2)
        return 2;
    if (factor == 4)
        return 3;
    return 0;
}

void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }
void Engine::setVoicing(VoiceMode voiceMode, GlideMode glideMode) noexcept HBA_NONBLOCKING {
    impl_->setVoiceMode(voiceMode);
    impl_->lastGlideMode = glideMode;
}
void Engine::setTuning(const hba::dsp::TuningTable& table) noexcept HBA_NONBLOCKING { impl_->tuning = table; }
const hba::dsp::TuningTable& Engine::tuning() const noexcept HBA_NONBLOCKING { return impl_->tuning; }

void Engine::noteOn(int midiNote, float velocity, int memberChannel) noexcept HBA_NONBLOCKING {
    impl_->noteOn(midiNote, velocity, memberChannel, impl_->lastVoiceMode, impl_->lastGlideMode);
}
void Engine::noteOff(int midiNote, int memberChannel, float releaseVelocity) noexcept HBA_NONBLOCKING {
    impl_->noteOff(midiNote, memberChannel, releaseVelocity, impl_->lastVoiceMode);
}
void Engine::setSustain(bool down, int member) noexcept HBA_NONBLOCKING { impl_->applySustain(down, member); }
void Engine::allNotesOff(int member) noexcept HBA_NONBLOCKING { impl_->releaseAll(true, member); }

void Engine::setMemberBendRange(float semitones) noexcept HBA_NONBLOCKING {
    impl_->memberBendRangeSt = std::clamp(semitones, 1.0f, 96.0f);
}
void Engine::setChannelPitchBend(int channel, float semitones) noexcept HBA_NONBLOCKING {
    if (channel >= 1 && channel <= 16)
        impl_->memberBendSt[static_cast<std::size_t>(channel)] = std::clamp(semitones, -96.0f, 96.0f);
}
void Engine::setChannelPressure(int channel, float norm01) noexcept HBA_NONBLOCKING {
    if (channel >= 1 && channel <= 16)
        impl_->memberPressure[static_cast<std::size_t>(channel)] = std::clamp(norm01, 0.0f, 1.0f);
}
void Engine::setChannelSlide(int channel, float normMinus1To1) noexcept HBA_NONBLOCKING {
    if (channel >= 1 && channel <= 16)
        impl_->memberSlide[static_cast<std::size_t>(channel)] = std::clamp(normMinus1To1, -1.0f, 1.0f);
}
void Engine::setNotePressure(int midiNote, float norm01, int member) noexcept HBA_NONBLOCKING {
    const float p = std::clamp(norm01, 0.0f, 1.0f);
    for (int i = 0; i < kMaxVoices; ++i) {
        auto& v = impl_->voices[static_cast<std::size_t>(i)];
        if (v.active && v.midiNote == midiNote && (member == 0 || v.memberChannel == member))
            v.notePressure = p;
    }
    impl_->monoStack.setPressure(midiNote, p, member);
}
void Engine::clearNotePressures(int member) noexcept HBA_NONBLOCKING {
    for (int i = 0; i < kMaxVoices; ++i) {
        auto& v = impl_->voices[static_cast<std::size_t>(i)];
        if (member == 0 || v.memberChannel == member)
            v.notePressure = 0.0f;
    }
    impl_->monoStack.clearPressures(member);
}
void Engine::clearMemberExpression() noexcept HBA_NONBLOCKING {
    for (int ch = 0; ch < 17; ++ch) {
        impl_->memberBendSt[static_cast<std::size_t>(ch)] = 0.0f;
        impl_->memberPressure[static_cast<std::size_t>(ch)] = 0.0f;
        impl_->memberSlide[static_cast<std::size_t>(ch)] = 0.0f;
    }
    clearNotePressures(0);
}

void Engine::setTouchPlayState(bool active, int midiNote, int chordMode) noexcept HBA_NONBLOCKING {
    const std::uint64_t packed = (active ? 1u : 0u) | (static_cast<std::uint64_t>(chordMode & 3) << 1) |
                                 (static_cast<std::uint64_t>(std::clamp(midiNote, 0, 127)) << 3);
    impl_->touchPacked.store(packed, std::memory_order_release);
}

void Engine::process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                     float* outR, int numSamples, ProcessExtra extra) noexcept HBA_NONBLOCKING {
    impl_->process(params, transport, expression, outL, outR, numSamples, extra);
}

double Engine::tailSeconds(const Params& params, const ModRoutes& /*routes*/) const noexcept HBA_NONBLOCKING {
    const double relSec = static_cast<double>(params[ParamId::ampRelease]) * 0.001;
    double jawariTail = 0.0;
    if (params[ParamId::jawariMix] > 0.01f && params[ParamId::jawariPress] > 0.01f) {
        const double f0 = std::clamp(static_cast<double>(params[ParamId::jawariHz]), 60.0, 3600.0);
        const double recoil = std::clamp(static_cast<double>(params[ParamId::jawariRecoil]), 0.0, 1.0);
        const double qBase = 3.2 + 24.0 * std::pow(std::max(1.0e-5, recoil), 1.35);
        jawariTail = std::clamp(6.9 * qBase / (kPi * f0) + 0.10, 0.10, 1.25);
    }
    const double echoMix = static_cast<double>(params[ParamId::echoMix]);
    double echoTail = 0.0;
    if (echoMix > 0.01) {
        const double fb = std::clamp(static_cast<double>(params[ParamId::echoFeedback]), 0.0, 0.90);
        const double d = echoDelaySeconds(params.on(ParamId::echoSync), params.choice(ParamId::echoDiv),
                                          static_cast<double>(params[ParamId::echoTime]), 120.0);
        const double repeats = fb > 0.01 ? std::min(14.0, -3.0 / std::log10(fb)) : 1.0;
        echoTail = d * repeats;
    }
    return std::clamp(relSec + jawariTail + echoTail + 0.15, 0.1, 12.0);
}

const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

// =================================================================================================
// OFFLINE TRUTH-TEST & DISPLAY HOOKS
// =================================================================================================
void Engine::measureToneFilterBlock(ToneModel model, double cutoffHz, double res01, double sampleRate, const double* in,
                                    double* out, int numSamples) {
    ToneFilterChannel ch;
    const double fc = std::clamp(cutoffHz, 20.0, 0.45 * std::max(8000.0, sampleRate));
    const double q1 = 0.7071067811865476 + std::clamp(res01, 0.0, 1.0) * 0.45;
    const double q2 = toneFilterQ(model, res01);
    const auto c1 = hba::dsp::SvfCoefs::make(fc, q1, sampleRate);
    const auto c2 = hba::dsp::SvfCoefs::make(fc, q2, sampleRate);
    for (int i = 0; i < numSamples; ++i)
        out[i] = ch.process(model, c1, c2, in[i]);
}

void Engine::measureMonoCrossoverBlock(double splitHz, double sampleRate, const double* in, double* lowOut,
                                       double* highOut, int numSamples) {
    hba::dsp::Lr4Split split;
    const auto coefs = hba::dsp::butterworth(splitHz, sampleRate);
    for (int i = 0; i < numSamples; ++i)
        split.process(coefs, in[i], lowOut[i], highOut[i]);
}

void Engine::measureJawariBlock(float press, float curve, float yield, float recoil, float recoilHz, float span01,
                                float drive01, double sampleRate, const float* in, float* out, int numSamples) {
    NeuralJawariChannel ch;
    ch.prepare(sampleRate);
    JawariChunkParams jp{};
    jp.press = press;
    jp.curve = curve;
    jp.yield = yield;
    jp.recoil = recoil;
    jp.recoilHz = recoilHz;
    jp.span01 = span01;
    jp.driveGain = jawariDriveGain(drive01);
    jp.mix = 1.0f;
    ch.prepareChunk(jp);
    for (int i = 0; i < numSamples; ++i)
        out[i] = ch.processSample(in[i], jp);
}

void Engine::measureEchoBlock(const Params& params, double bpm, double sampleRate, float* left, float* right,
                              int numSamples) {
    HadamardCrystalEcho echo;
    echo.prepare(sampleRate);
    const double delaySec =
        echoDelaySeconds(params.on(ParamId::echoSync), params.choice(ParamId::echoDiv),
                         static_cast<double>(params[ParamId::echoTime]), std::clamp(bpm, 20.0, 300.0));
    const double fb = static_cast<double>(params[ParamId::echoFeedback]);
    const double diff = static_cast<double>(params[ParamId::echoDiffusion]);
    const double damp = static_cast<double>(params[ParamId::echoDamp]);
    for (int i = 0; i < numSamples; ++i) {
        double l = (i == 0) ? 1.0 : 0.0;
        double r = (i == 0) ? 1.0 : 0.0;
        echo.process(sampleRate, 1.0, delaySec, fb, diff, damp, l, r);
        left[i] = static_cast<float>(l);
        right[i] = static_cast<float>(r);
    }
}

void Engine::sampleRestingOrbit(int speciesIdx, float pinch, float bifurcate, float torus,
                                std::array<float, kTelemetryOrbitPts>& x1, std::array<float, kTelemetryOrbitPts>& x2,
                                std::array<float, kTelemetryOrbitPts>& x3, std::array<float, kTelemetryOrbitPts>& x4) {
    const auto& sp = weights::kSpecies[std::clamp(speciesIdx, 0, kSpeciesCount - 1)];
    const SpeciesEval se = SpeciesEval::make(sp);
    const OscStepEval ev = OscStepEval::make(sp, se, bifurcate, pinch, torus);
    LimitCycleCore core;
    core.reset(0.0);
    // Warm up 6 cycles (~384 samples at 750 Hz / 48 kHz) so the displayed loop sits squarely on the attractor.
    constexpr float kSr = 48000.0f;
    constexpr float kFreq =
        750.0f; // 64 samples/period -> 128 samples = exact 2 full periods (smooth + period-2 split!)
    const float eDecay = std::exp(-1.0f / (0.050f * kSr));
    const float dc = 1.0f - (kTwoPiF * 15.0f / kSr);
    for (int i = 0; i < 384; ++i)
        (void)core.tickOversampled(sp, ev, kFreq, kSr, eDecay, dc, 2);
    for (int i = 0; i < kTelemetryOrbitPts; ++i) {
        (void)core.tickOversampled(sp, ev, kFreq, kSr, eDecay, dc, 2);
        const auto idx = static_cast<std::size_t>(i);
        x1[idx] = core.x[0];
        x2[idx] = core.x[1];
        x3[idx] = core.x[2];
        x4[idx] = core.x[3];
    }
}

} // namespace aps
