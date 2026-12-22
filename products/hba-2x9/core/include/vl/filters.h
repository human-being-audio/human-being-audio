// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// HBA-2X9's two filter slots as the studio's filter models (hba/dsp/filter.h): which model each type is, and
// how a slot's cutoff and resonance become a model's setting. The engine plays this and the editor draws it.
#pragma once

#include "vl/params.h"

#include <hba/dsp/filter.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace vl {

inline constexpr std::array<hba::dsp::FilterModel, 15> kFilt1Models{
    hba::dsp::FilterModel::lp24,     hba::dsp::FilterModel::lp12,      hba::dsp::FilterModel::ladder24,
    hba::dsp::FilterModel::ladder18, hba::dsp::FilterModel::ladder12,  hba::dsp::FilterModel::ladder6,
    hba::dsp::FilterModel::hp12,     hba::dsp::FilterModel::bp12,      hba::dsp::FilterModel::notch,
    hba::dsp::FilterModel::vowel,    hba::dsp::FilterModel::combPos,   hba::dsp::FilterModel::combNeg,
    hba::dsp::FilterModel::stagger5, hba::dsp::FilterModel::freqShift, hba::dsp::FilterModel::variLp,
};

inline constexpr std::array<hba::dsp::FilterModel, 13> kFilt2Models{
    hba::dsp::FilterModel::lp12,   hba::dsp::FilterModel::lp24,     hba::dsp::FilterModel::hp12,
    hba::dsp::FilterModel::bp12,   hba::dsp::FilterModel::notch,    hba::dsp::FilterModel::ladder24,
    hba::dsp::FilterModel::vowel,  hba::dsp::FilterModel::combPos,  hba::dsp::FilterModel::combNeg,
    hba::dsp::FilterModel::thru,   hba::dsp::FilterModel::stagger5, hba::dsp::FilterModel::freqShift,
    hba::dsp::FilterModel::variLp,
};

constexpr hba::dsp::FilterModel filterModel(Filt1Type type) noexcept {
    const auto i = static_cast<std::size_t>(type);
    return i < kFilt1Models.size() ? kFilt1Models[i] : hba::dsp::FilterModel::thru;
}
constexpr hba::dsp::FilterModel filterModel(Filt2Type type) noexcept {
    const auto i = static_cast<std::size_t>(type);
    return i < kFilt2Models.size() ? kFilt2Models[i] : hba::dsp::FilterModel::thru;
}

// A slot's setting as a model's. VariSlope is one knob here: resonance also steepens it, from just past
// 12 dB/oct at none to 36 at full.
inline hba::dsp::FilterSpec filterSpec(hba::dsp::FilterModel model, double cutoffHz, double res01,
                                       bool postPole1Sat) noexcept HBA_NONBLOCKING {
    hba::dsp::FilterSpec spec{model, cutoffHz, res01, 0.5, postPole1Sat};
    if (model == hba::dsp::FilterModel::variLp) {
        const double r = std::clamp(res01, 0.0, hba::dsp::filter_law::kMaxSvfRes);
        spec.res = r * 0.92;
        spec.shape = std::clamp(0.20 + 0.80 * r, 0.0, 1.0);
    }
    return spec;
}

} // namespace vl
