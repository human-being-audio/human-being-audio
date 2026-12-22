// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The hit picture's data: Kick Stencil's kick as frequency over time, measured on the studio's hit grid
// (hba/dsp/hit_grid.h) from what the engine renders (dt/hit_render.h), each layer as heard. The stage paints it
// under the lines dt/kick.h's formulas draw.
//
// The layers: the core (sub and body, through the shaper), the impact (beater, FM, noise and the click sample)
// and the sum. The impact never reaches the shaper and everything after the shaper is linear but the ceiling, so
// the core rendered alone (Click band at 0) and the impact alone (Sub and Body at 0) add up to the sum, except where
// the ceiling holds the sum's peaks: `residualDb` says how closely (the energy of sum - core - impact re the sum's).
#pragma once

#include <hba/dsp/hit_grid.h>

#include <array>
#include <cstddef>
#include <cstdint>

namespace dt {

struct HitPicture {
    static constexpr int kColumns = hba::dsp::hit::kColumns;
    static constexpr int kRows = hba::dsp::hit::kRows;
    enum Layer : int { core, impact, sum, layerCount };

    // Where the grid ends: when the sum has fallen 60 dB below its peak, held to 0.1..2 s.
    float seconds = 1.0f;
    float sampleRate = 48000.0f;
    // Each layer's level per cell (hba::dsp::hit::Cells), in dB re the sum's loudest cell, floored.
    std::array<hba::dsp::hit::Cells, layerCount> db{};
    // The core's strongest partial below 4 kHz per column (Hz): its fundamental. 0 where the core is more than
    // 60 dB under its loudest column.
    std::array<float, kColumns> coreHz{};
    // How closely the layers add up to the sum: 10 log10 of sum((sum - core - impact)^2) / sum(sum^2).
    float residualDb = -200.0f;
    // What it was rendered from (parameters, patch, click sample, rate), so a reader knows when it is current.
    std::uint64_t key = 0;

    float columnSeconds(int column) const {
        const float u = hba::dsp::hit::columnU(column);
        return seconds * u * u;
    }
    float at(Layer layer, int column, int row) const {
        return db[static_cast<std::size_t>(layer)][static_cast<std::size_t>(column * kRows + row)];
    }
};

} // namespace dt
