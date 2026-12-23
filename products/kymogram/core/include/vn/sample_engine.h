// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "vn/params.h"

#include <hba/dsp/grain_engine.h>
#include <hba/dsp/partial_law.h>
#include <hba/dsp/spectral_engine.h>

namespace vn {

inline hba::dsp::GrainEngine::Params grainParams(const Params& p) noexcept HBA_NONBLOCKING {
    using F = hba::core::SampleField;
    return {.size = p[sampleParam(F::size)],
            .density = p[sampleParam(F::density)],
            .jitter = p[sampleParam(F::jitter)],
            .spread = p[sampleParam(F::spread)],
            .smooth = p[sampleParam(F::smooth)],
            .spacing = p[sampleParam(F::spacing)],
            .taps = 1 + p.choice(sampleParam(F::taps)),
            .taper = static_cast<hba::dsp::GrainTaper>(p.choice(sampleParam(F::taper)))};
}

inline hba::dsp::PartialParams partialParams(const Params& p) noexcept HBA_NONBLOCKING {
    using F = hba::core::SampleField;
    return {.partials = std::round(p[sampleParam(F::partials)]),
            .wobble = p[sampleParam(F::wobble)],
            .oddEven = p[sampleParam(F::oddEven)],
            .inharmonic = p[sampleParam(F::inharmonic)],
            .shift = p[sampleParam(F::shift)],
            .noise = p[sampleParam(F::noise)],
            .formant = p[sampleParam(F::formant)]};
}

inline hba::dsp::SpectralEngine::Params spectralParams(const Params& p) noexcept HBA_NONBLOCKING {
    using F = hba::core::SampleField;
    return {.fill = p[sampleParam(F::fill)],
            .blur = p[sampleParam(F::blur)],
            .sift = p[sampleParam(F::sift)],
            .low = p[sampleParam(F::low)],
            .high = p[sampleParam(F::high)],
            .comb = p[sampleParam(F::comb)],
            .formant = p[sampleParam(F::formant)]};
}

} // namespace vn
