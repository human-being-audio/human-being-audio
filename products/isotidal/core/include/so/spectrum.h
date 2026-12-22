// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "so/image.h"
#include "so/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/random.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace so {

inline constexpr std::size_t kPartials = SpectralImage::harmonics;
using PartialValues = std::array<float, kPartials>;

// Gains are before the amplitude envelope, breath and pan. Index zero is the sub.
struct PartialFrame {
    PartialValues harmonics{};
    PartialValues frequencyHz{};
    float scanPosition = 0.f;
    float fundamentalHz = 0.f;
    float effectiveCutoffHz = 0.f;
    float phaserPhase = 0.f;
    std::size_t count = 0;
};

namespace spectral {

constexpr float square(float x) noexcept { return x * x; }
constexpr float bell(float x) noexcept { return 1.f / (1.f + square(x)); }

struct Mask {
    float lo, hi, resonance, amount, spacing, offset, voice, sharpness;
    std::array<float, 3> bands{};

    Mask(const Params& p, float cutoff, float phase) noexcept HBA_NONBLOCKING
        : lo(p[ParamId::highpass]),
          hi(cutoff),
          resonance(p[ParamId::resonance]),
          amount(p[ParamId::phaserMix]),
          spacing(.35f + 4.65f * p[ParamId::phaserSpacing]),
          offset(phase + p[ParamId::phaserOffset]),
          voice(p[ParamId::formantMix]),
          sharpness(2.f + p[ParamId::focus] * 12.f) {
        // Centre frequencies of the first three resonances, interpolated A, E, I, O, U.
        constexpr float vowels[][3]{
            {800, 1150, 2900}, {400, 1700, 2600}, {280, 2250, 3000}, {500, 870, 2450}, {320, 700, 2250}};
        const float x = 4.f * p[ParamId::formant];
        const auto a = std::min<std::size_t>(3, static_cast<std::size_t>(x));
        for (std::size_t j = 0; j < 3; ++j)
            bands[j] = std::lerp(vowels[a][j], vowels[a + 1][j], x - static_cast<float>(a));
    }

    float gain(float hz) const noexcept HBA_NONBLOCKING {
        if (hz <= 0.f)
            return 0.f;
        const float x = hz / hi;
        const float band = 1.f / std::sqrt((1.f + square(square(x))) * (1.f + square(square(lo / hz))));
        float g = band * (1.f + 3.f * resonance * bell((x - 1.f) * (3.f + 9.f * resonance)));
        if (amount > 0.f) {
            const float angle = (std::log2(hz / 440.f) * spacing - offset) * static_cast<float>(hba::dsp::kPi);
            g *= 1.f - amount * square(std::sin(angle));
        }
        if (voice > 0.f) {
            const auto peak = [&](std::size_t i) noexcept HBA_NONBLOCKING {
                return bell((hz / bands[i] - 1.f) * sharpness);
            };
            g *= std::lerp(1.f, .06f + 1.8f * peak(0) + 1.3f * peak(1) + .85f * peak(2), voice);
        }
        return g;
    }
};

// Positive Burgers flux u²/2 moves toward higher harmonics. A minmod reconstruction
// keeps the shock front sharp. The Courant number is <= .48 and diffusion <= .12,
// so the outgoing part fits in its cell even with the half-slope correction.
inline void advect(PartialValues& a, std::size_t end, float flow, float viscosity) noexcept HBA_NONBLOCKING {
    if (end <= 2 || (flow == 0.f && viscosity == 0.f))
        return;
    float peak = 0.f;
    for (std::size_t i = 1; i < end; ++i)
        peak = std::max(peak, a[i]);
    if (peak <= 0.f)
        return;
    const float courant = .48f * flow / peak;
    const float diffusion = .12f * viscosity;
    for (int step = 0; step < 8; ++step) {
        float left = 0.f, incoming = 0.f;
        for (std::size_t i = 1; i < end; ++i) {
            const float u = a[i];
            const float right = i + 1 < end ? a[i + 1] : u;
            const float dl = u - left, dr = right - u;
            const float slope = dl * dr <= 0.f ? 0.f : std::copysign(std::min(std::abs(dl), std::abs(dr)), dl);
            const float edge = u + .5f * (1.f - courant * u) * slope;
            const float outgoing = .5f * courant * square(edge) - diffusion * dr;
            a[i] = u + incoming - outgoing;
            left = u;
            incoming = outgoing;
        }
    }
}

struct Harmonic {
    float octaves, disperse, detune, pan, phase;
    std::array<float, 5> shape;
};

// All voices share a fixed harmonic fingerprint. A moving prism bends the same lines
// on every note, and a patch reload reproduces both their pitch and their phase.
struct Lattice {
    std::array<Harmonic, kPartials> rows{};
    Lattice() noexcept {
        hba::dsp::XorShift32 random;
        for (std::size_t i = 1; i < rows.size(); ++i) {
            const float h = static_cast<float>(i + 1);
            const float octaves = std::log2(h);
            const float reed = i % 2 == 0 ? 1.5f : .09f;
            const float chime = .03f + 2.f * bell((h - 2.f) * 4.f) + 2.5f * bell((h - 5.f) * 3.f) +
                                3.f * bell((h - 11.f) * 2.f) + 3.5f * bell((h - 19.f) * 2.f);
            const float glass = .18f + 3.f * square(square(std::cos(2.29f * h)));
            const float choir =
                .14f + 2.f * bell((h - 4.f) * .8f) + 4.f * bell((h - 13.f) * .4f) + 6.f * bell((h - 28.f) * .3f);
            rows[i] = {octaves,
                       .13f * std::sqrt(octaves) * static_cast<float>(random.nextBipolar()),
                       static_cast<float>(random.nextBipolar()) / 1200.f,
                       static_cast<float>(random.nextUnit()),
                       static_cast<float>(random.nextUnit()),
                       {1.f / h, reed / h, chime / h, glass * std::pow(h, -.74f), choir / h}};
        }
    }
};

inline PartialFrame render(const Lattice& lattice, const Params& p, float fundamental, float sampleRate,
                           const SpectralImage* image, float envelope, float scanPhase,
                           float phaserPhase) noexcept HBA_NONBLOCKING {
    using P = ParamId;
    PartialFrame frame;
    frame.fundamentalHz = fundamental;
    frame.phaserPhase = phaserPhase;
    frame.effectiveCutoffHz = std::clamp(p[P::cutoff] * std::exp2(5.f * envelope * p[P::fltEnvAmt]), 20.f, 20000.f);
    const float scan = p[P::position] + std::sin(static_cast<float>(hba::dsp::kTwoPi) * scanPhase) * p[P::scanDepth];
    frame.scanPosition = 1.f - std::abs(1.f - 2.f * static_cast<float>(hba::dsp::frac(.5 * scan)));
    if (fundamental <= 0.f || fundamental >= .48f * sampleRate)
        return frame;

    const auto fade = [sampleRate](float hz) noexcept HBA_NONBLOCKING {
        return std::clamp((.48f * sampleRate - hz) / (.05f * sampleRate), 0.f, 1.f);
    };
    frame.frequencyHz[0] = fundamental;
    frame.harmonics[0] = p[P::subLevel] * fade(fundamental);
    frame.count = 1;
    const float shape = 4.f * p[P::shape];
    const auto first = std::min<std::size_t>(3, static_cast<std::size_t>(shape));
    const float t = shape - static_cast<float>(first);
    const float tilt = .75f * p[P::tilt];
    const float stretch = .11f * p[P::stretch];
    const float detune = p[P::detune];
    const float prism = p[P::prism];
    const float import = image ? p[P::importMix] : 0.f;
    // Bound the last potentially audible harmonic using the deepest possible negative dispersion.
    const float limit = .48f * sampleRate / fundamental * std::exp2(.39f * prism + detune / 1200.f);
    const auto end =
        static_cast<std::size_t>(std::min(static_cast<float>(kPartials), std::pow(limit, 1.f / (1.f + stretch)) + 9.f));
    auto& a = frame.harmonics;
    for (std::size_t i = 1; i < end; ++i) {
        const auto& row = lattice.rows[i];
        const float h = static_cast<float>(i + 1);
        const float hz =
            fundamental * h * std::exp2(stretch * row.octaves + prism * row.disperse + detune * row.detune);
        frame.frequencyHz[i] = hz;
        if (hz < .48f * sampleRate)
            frame.count = i + 1;
        float g = std::lerp(row.shape[first], row.shape[first + 1], t);
        if (image && import > 0.f)
            g = std::lerp(g, image->amplitude(static_cast<int>(i + 1), frame.scanPosition), import);
        g *= std::exp2(tilt * (row.octaves - 1.f));
        g *= 1.f - std::max(0.f, (i % 2 == 0 ? -1.f : 1.f) * p[P::odd]);
        if (p[P::ripple] > 0.f)
            g *= 1.f - p[P::ripple] * square(std::sin(1.23f * h + static_cast<float>(hba::dsp::kPi) * p[P::phase]));
        a[i] = g;
    }
    advect(a, end, p[P::advection], p[P::viscosity]);
    float power = 0.f;
    for (std::size_t i = 1; i < end; ++i)
        power += square(a[i]);
    // Normalise before the mask, preserving both the filter's exact gain and silence in a dark image.
    const float gain = .86f / std::sqrt(.05f + power);
    const Mask mask(p, frame.effectiveCutoffHz, phaserPhase);
    for (std::size_t i = 1; i < end; ++i) {
        const float hz = frame.frequencyHz[i];
        a[i] *= gain * fade(hz) * mask.gain(hz);
    }
    return frame;
}
} // namespace spectral

inline float spectralMask(const Params& p, float hz, float effectiveCutoffHz,
                          float phaserPhase) noexcept HBA_NONBLOCKING {
    return spectral::Mask(p, effectiveCutoffHz, phaserPhase).gain(hz);
}

inline PartialFrame partialFrame(const Params& p, float fundamentalHz, float sampleRate,
                                 const SpectralImage* image = nullptr, float envelope = 0.f, float scanPhase = 0.f,
                                 float phaserPhase = 0.f) noexcept {
    return spectral::render(spectral::Lattice{}, p, fundamentalHz, sampleRate, image, envelope, scanPhase, phaserPhase);
}

inline PartialFrame beforeFlow(Params params, const PartialFrame& played, float sampleRate,
                               const SpectralImage* image) {
    params[ParamId::advection] = params[ParamId::viscosity] = 0.f;
    params[ParamId::position] = played.scanPosition;
    params[ParamId::cutoff] = played.effectiveCutoffHz;
    return partialFrame(params, played.fundamentalHz, sampleRate, image, 0.f, 0.f, played.phaserPhase);
}
} // namespace so
