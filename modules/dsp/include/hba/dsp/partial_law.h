// SPDX-License-Identifier: GPL-3.0-or-later
// What the additive bank's parameters do to a model frame (hba/dsp/partial_model.h): the law the bank
// (hba/dsp/partial_engine.h) plays and the editor's picture draws, one code path for both.
//
// For each slot, strongest first, in the file's frequencies (before pitch and Shift):
// - Wobble w (0..1): the partial's frequency drawn toward its steady pitch in log frequency, f' = s (f / s)^w; at 1
//   the partial moves as analysed, at 0 it holds still.
// - Inharmonic i (-1..1): f'' = r (f' / r)^e, e = 1.5^i, about the reference r (the fundamental, else the strongest
//   partial): above 0 the partials spread apart, below it they draw together.
// - Odd/Even b (-1..1): the fundamental (harmonic number 1) keeps its level; above 0 the other odd harmonics fall to
//   1 - b, below 0 the even ones to 1 + b.
// - Partials p: slot k keeps clamp(p - k, 0, 1) of its level.
// - Formant (semitones): the spectrum's shape (hba/dsp/spectral_envelope.h, from the frame's partials and noise)
//   moved by 2^(st / 12), each partial taking formantGain at f''; the noise bands take it at their centres.
// Then as played: f'' times pitch plus Shift (Hz), each partial faded out between 0.45 and 0.5 of the output rate and
// below 10 Hz (hba/dsp/partial_lanes.h, bandLimitGain). Noise n (0..2) scales the noise part. At the defaults
// (Partials at its limit, kPartialLimit, Wobble 1, the rest 0, Noise 1) every partial is the frame's, bit for bit.
#pragma once

#include <hba/dsp/bark_bands.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/partial_lanes.h>
#include <hba/dsp/partial_model.h>
#include <hba/dsp/sample_view.h>
#include <hba/dsp/spectral_envelope.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hba::dsp {

// The Additive rows (hba/core/sample_engine_params.h), in their units. As made, the source as it is (every partial,
// nothing moved); a product sets each from its row, whose defaults are the product's.
struct PartialParams {
    float partials = static_cast<float>(kPartialLimit); // 1..kPartialLimit
    float wobble = 1.0f;                                // 0..1
    float oddEven = 0.0f;                               // -1..1
    float inharmonic = 0.0f;                            // -1..1
    float shift = 0.0f;                                 // Hz, -1000..1000
    float noise = 1.0f;                                 // 0..2
    float formant = 0.0f;                               // semitones, -24..24
};

namespace partial {

// A call's parameters as the law uses them, every value clamped to its row's range.
struct Law {
    float partials = static_cast<float>(kPartialLimit);
    float wobble = 1.0f;
    float oddEven = 0.0f;
    float exponent = 1.0f; // Inharmonic's
    float referenceLog2 = 0.0f;
    double formantRatio = 1.0; // 2^(formant / 12)
    float noise = 1.0f;

    static Law of(const PartialParams& p, const PartialModel& m) noexcept HBA_NONBLOCKING {
        const auto finite = [](float v, float fallback) { return std::isfinite(v) ? v : fallback; };
        Law law;
        law.partials =
            std::clamp(finite(p.partials, static_cast<float>(kPartialLimit)), 1.0f, static_cast<float>(kPartialLimit));
        law.wobble = std::clamp(finite(p.wobble, 1.0f), 0.0f, 1.0f);
        law.oddEven = std::clamp(finite(p.oddEven, 0.0f), -1.0f, 1.0f);
        const float inh = std::clamp(finite(p.inharmonic, 0.0f), -1.0f, 1.0f);
        law.exponent = inh == 0.0f ? 1.0f : fastExp2(inh * 0.5849625007f); // 1.5^i
        law.referenceLog2 = m.referenceHz > 0.0f ? fastLog2(m.referenceHz) : 0.0f;
        const float st = std::clamp(finite(p.formant, 0.0f), -24.0f, 24.0f);
        law.formantRatio = st == 0.0f ? 1.0 : std::exp2(static_cast<double>(st) / 12.0);
        law.noise = std::clamp(finite(p.noise, 1.0f), 0.0f, 2.0f);
        return law;
    }

    // Slots the law can give any level to.
    int count(const PartialModel& m) const noexcept HBA_NONBLOCKING {
        return std::min(m.slots, static_cast<int>(std::ceil(partials)));
    }
};

inline float shiftOf(const PartialParams& p) noexcept HBA_NONBLOCKING {
    return std::isfinite(p.shift) ? std::clamp(p.shift, -1000.0f, 1000.0f) : 0.0f;
}

// The spectrum's shape at a frame, for Formant: its partials' power and its noise bands' power at their centres.
inline void shapeOf(const PartialModel& m, const FrameRead& r, const NoiseRead& noise,
                    SpectralEnvelope& env) noexcept HBA_NONBLOCKING {
    env.clear();
    for (int s = 0; s < m.slots; ++s) {
        const SlotRead v = readSlot(m, r, s);
        if (v.hz > 0.0f)
            env.addPartial(v.hz, 0.5 * (static_cast<double>(v.ampL) * v.ampL + static_cast<double>(v.ampR) * v.ampR));
    }
    for (std::size_t b = 0; b < PartialModel::kBands; ++b)
        env.add(kBarkCentersHz[b], 0.5 * (static_cast<double>(noise.left[b]) + noise.right[b]));
    env.finish();
}

// The first law.count(m) slots at frame read `r`, in the file's frequencies: frequency, levels per side and track.
// With Formant moved, `env` must hold shapeOf the same read. Returns the slots written.
inline int sourceTargets(const PartialModel& m, const FrameRead& r, const Law& law, const SpectralEnvelope& env,
                         float* hz, float* ampL, float* ampR, std::int32_t* track) noexcept HBA_NONBLOCKING {
    const int n = r.segment < 0 ? 0 : law.count(m);
    for (int s = 0; s < n; ++s) {
        const SlotRead v = readSlot(m, r, s);
        float f = v.hz;
        float gain = std::clamp(law.partials - static_cast<float>(s), 0.0f, 1.0f);
        if (f > 0.0f) {
            if (law.wobble != 1.0f && v.steadyHz > 0.0f) {
                const float ls = fastLog2(v.steadyHz);
                f = fastExp2(ls + law.wobble * (fastLog2(f) - ls));
            }
            if (law.exponent != 1.0f && law.referenceLog2 != 0.0f)
                f = fastExp2(law.referenceLog2 + law.exponent * (fastLog2(f) - law.referenceLog2));
            if (law.oddEven != 0.0f && v.order > 1) {
                const bool odd = (v.order & 1) != 0;
                if (odd && law.oddEven > 0.0f)
                    gain *= 1.0f - law.oddEven;
                else if (!odd && law.oddEven < 0.0f)
                    gain *= 1.0f + law.oddEven;
            }
            if (law.formantRatio != 1.0)
                gain *= static_cast<float>(env.formantGain(f, law.formantRatio));
        }
        hz[s] = f;
        ampL[s] = v.ampL * gain;
        ampR[s] = v.ampR * gain;
        track[s] = v.track;
    }
    return n;
}

// Each noise band's power per side after Formant and Noise; `coherence` the sides' correlation.
inline void noiseBands(const NoiseRead& read, const Law& law, const SpectralEnvelope& env,
                       NoiseRead& out) noexcept HBA_NONBLOCKING {
    for (std::size_t b = 0; b < PartialModel::kBands; ++b) {
        float g = law.noise * law.noise;
        if (law.formantRatio != 1.0) {
            const auto fg = static_cast<float>(env.formantGain(kBarkCentersHz[b], law.formantRatio));
            g *= fg * fg;
        }
        out.left[b] = read.left[b] * g;
        out.right[b] = read.right[b] * g;
        out.coherence[b] = read.coherence[b];
    }
}

} // namespace partial

// One partial as the picture draws it: its frequency as played and its level per side.
struct PartialPoint {
    float hz = 0.0f;
    float levelL = 0.0f;
    float levelR = 0.0f;
    int slot = 0;
};

// The partials the bank plays at `position` with these parameters, pitch and output rate, through the same law,
// read bounds and band limit it plays them with. Writes at most `capacity` points, silent ones left out; returns
// how many.
inline int partialPicture(const PartialView& view, double position, const PartialParams& params, double pitchRatio,
                          double rate, PartialPoint* out, int capacity) noexcept HBA_NONBLOCKING {
    if (!matches(view) || out == nullptr || capacity <= 0 || !(rate > 0.0) || !std::isfinite(pitchRatio))
        return 0;
    const PartialModel& m = *view.model;
    const partial::FrameRead r = partial::readFrames(m, view.file, position, inLoop(loopSpan(view.file), position));
    const partial::Law law = partial::Law::of(params, m);
    SpectralEnvelope env;
    if (law.formantRatio != 1.0) {
        partial::NoiseRead noise;
        partial::readNoise(m, r, noise);
        partial::shapeOf(m, r, noise, env);
    }
    std::array<float, kPartialLimit> hz{}, aL{}, aR{};
    std::array<std::int32_t, kPartialLimit> track{};
    const int n = partial::sourceTargets(m, r, law, env, hz.data(), aL.data(), aR.data(), track.data());
    const double shift = partial::shiftOf(params);
    int written = 0;
    for (int s = 0; s < n && written < capacity; ++s) {
        if (!(hz[static_cast<std::size_t>(s)] > 0.0f))
            continue;
        const double played = hz[static_cast<std::size_t>(s)] * pitchRatio + shift;
        const float g = partial::bandLimitGain(static_cast<float>(played / rate), static_cast<float>(rate));
        const float l = aL[static_cast<std::size_t>(s)] * g, rr = aR[static_cast<std::size_t>(s)] * g;
        if (l == 0.0f && rr == 0.0f)
            continue;
        out[written++] = {static_cast<float>(played), l, m.channels == 2 ? rr : l, s};
    }
    return written;
}

} // namespace hba::dsp
