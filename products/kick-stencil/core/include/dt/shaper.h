// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Kick Stencil's body shaper: the drive's gain staging and each shaper choice's curve, from one definition the
// engine runs and the editor draws. Eleven choices are shared studio models (hba::dsp::ShaperModel, run
// through ADAA2 in the engine); Asym is Kick Stencil's own: tanh(u + a u^2) with a = 0.38 x Drive, its DC removed
// analytically per hit level, oversampled without ADAA (its antiderivative has no closed form).
#pragma once

#include "dt/params.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/harmonic_phase.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace dt::shaper {

using hba::dsp::ShaperModel;

// Below this much Drive the shaper fades in from a clean pass, so 0 -> a little drive is continuous.
inline constexpr double kDriveFadeIn = 0.04;

// What Drive does around the curve: into it at `gain`, the shaped signal mixed with the clean one at `wet`,
// out at `makeup`, and Asym's bias `asym`.
struct Staging {
    double gain = 1.0;
    double wet = 0.0;
    double makeup = 1.0;
    double asym = 0.0;
};
inline Staging staging(double drive) noexcept HBA_NONBLOCKING {
    const double d = std::clamp(drive, 0.0, 1.0);
    const double fade = std::min(1.0, d / kDriveFadeIn);
    return {1.0 + d * 6.5, fade * fade * (3.0 - 2.0 * fade), 1.0 / (1.0 + d * 1.45), 0.38 * d};
}

// A shaper choice as the engine plays it: the shared model (unless it is Asym), the gains either side of it,
// and the DC blocker after it (Hz at the oversampled rate; 0 = none).
struct Stage {
    ShaperModel model = ShaperModel::tube;
    double pre = 1.0;
    double post = 1.0;
    double dcBlockHz = 0.0;
    bool asym = false;
};
inline constexpr std::array<Stage, 12> kStages{{
    {ShaperModel::tube, 1.0, 1.0, 0.0, false},         // Tube
    {ShaperModel::tape, 1.0, 1.0, 0.0, false},         // Tape
    {ShaperModel::soft, 1.0, 1.0, 0.0, false},         // Soft
    {ShaperModel::clip, 1.0, 1.0, 0.0, false},         // Hard
    {ShaperModel::sine, 0.75, 1.0, 0.0, false},        // Fold
    {ShaperModel::tube, 1.0, 1.0, 0.0, true},          // Asym (Kick Stencil's own curve)
    {ShaperModel::parabolic, 0.85, 1.0, 0.0, false},   // Parabolic
    {ShaperModel::asymSoft, 0.85, 1.45, 10.0, false},  // Asym 7:1
    {ShaperModel::asymTube, 0.95, 1.32, 10.0, false},  // Asym 4:1
    {ShaperModel::wrap, 0.82, 1.0, 0.0, false},        // Digital Wrap
    {ShaperModel::rectifier, 0.90, 1.45, 14.0, false}, // Rectifier
    {ShaperModel::bounce, 0.92, 1.0, 0.0, false},      // Soft Bounce
}};
static_assert(kStages.size() == choices::shaperType.size());

inline const Stage& stage(ShaperType type) noexcept HBA_NONBLOCKING {
    return kStages[std::min(static_cast<std::size_t>(type), kStages.size() - 1)];
}

// Asym's DC, removed analytically for a hit at level `envAmp` x the drive gain (held at most 1.5).
inline double asymDc(double asym, double envAmp, double gain) noexcept HBA_NONBLOCKING {
    return hba::dsp::analyticAsymDcOffset(asym, std::min(1.5, envAmp * gain));
}

// The curve at one oversampled sample `u` (already x the drive gain), static: the ADAA the engine runs
// smooths it, and the DC blockers after Asym 7:1, Asym 4:1 and Rectifier take its offset out over time.
inline double curve(ShaperType type, double u, double asym, double dc) noexcept HBA_NONBLOCKING {
    const auto& s = stage(type);
    if (s.asym)
        return hba::dsp::analyticAsymShapeWithDc(u, asym, dc);
    return hba::dsp::evalShaper(s.model, u * s.pre) * s.post;
}

// The static transfer the picture draws: the body sample `x` into the shaper at Drive `drive` for a hit at
// level `envAmp`, out after the mix and the makeup (before the DC blocker).
inline double transfer(ShaperType type, double x, double drive, double envAmp) noexcept HBA_NONBLOCKING {
    const auto st = staging(drive);
    const double u = x * st.gain;
    const double dc = type == ShaperType::asym ? asymDc(st.asym, envAmp, st.gain) : 0.0;
    const double y = curve(type, u, st.asym, dc);
    return (u + st.wet * (y - u)) * st.makeup;
}

} // namespace dt::shaper
