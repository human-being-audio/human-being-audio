// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "engine/ExactEquality.h"
#include "engine/Primitives.h"
#include "hba/dsp/nonblocking.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace livecut::engine
{
struct FrequencyParameters
{
    enum class Mode { ring, frequencyShift };
    bool enabled = false;
    Mode mode = Mode::ring;
    float chance = 1.0f, mix = 1.0f;
    float rateHz = 100.0f, envelopeHz = 0.0f, repeatHz = 0.0f;
    LIVECUT_EXACT_EQUALITY(FrequencyParameters)
};

// Ring retains both sidebands; frequencyShift approximates single-sideband
// translation with rate-designed IIR quadrature. No fixed buffered latency;
// phase/group delay are frequency dependent. Content crossing Nyquist aliases.
// DC is outside the quadrature band and can gain 3 dB when shifted. Neither
// mode is a limiter. Settled zero Hz/mix/selection is exact dry after a 2 ms ramp.
// Finite inputs/controls are required, matching the other engine effects.
class FrequencyEffects
{
public:
    void prepare (double sampleRate);
    void reset() noexcept HBA_NONBLOCKING;
    void setParameters(const FrequencyParameters&) noexcept HBA_NONBLOCKING;
    // Chance is latched by Cutter's independent tagged cut identity. This
    // module consumes its decision, the existing AD envelope and repeat progress.
    void process(float& left, float& right, double envelope = 0.0, double repeatProgress = 0.0,
                 bool selected = true) noexcept HBA_NONBLOCKING;
    // True when the last sample skipped the allpass quadrature: the module is
    // switched off (disabled or zero mix) and faded out, or Ring has settled.
    // The carrier keeps turning; the pair restarts from rest when next needed.
    bool quadratureIdle() const noexcept HBA_NONBLOCKING { return quadratureStale; }

  private:
    struct Allpass
    {
        double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
        double process(double input, double coefficient) noexcept HBA_NONBLOCKING;
    };
    static constexpr std::size_t coefficientCount = 16;
    struct Quadrature
    {
        std::array<Allpass, coefficientCount> sections;
        double delayed = 0.0;
        std::array<double, 2> process(double input,
                                      const std::array<double, coefficientCount>&) noexcept HBA_NONBLOCKING;
    };
    FrequencyParameters parameters;
    std::array<double, coefficientCount> coefficients {};
    std::array<Quadrature, 2> channels;
    TargetRamp frequency, wet, mode;
    double sampleRate = 48000.0, phase = 0.0;
    std::uint32_t rampSamples = 96;
    bool quadratureStale = false;
};
} // namespace livecut::engine
