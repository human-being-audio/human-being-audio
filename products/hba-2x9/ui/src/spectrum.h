// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Turns the engine's per-stage signal taps into the band levels the bench draws as light.
#pragma once

#include "theme.h"

#include <hba/dsp/stft.h>

#include <array>
#include <memory>

namespace vl::ui {

class StageSpectra {
  public:
    static constexpr int kBands = 168; // rows of light from 40 Hz (band 0) to 20 kHz
    static constexpr int kFftSize = 4096;

    StageSpectra();

    // Call once per UI tick. Analyses on alternate ticks and eases the levels in between.
    void update(Model& model, float dt);

    // Brightness of one band, 0..1.
    float level(StageTap tap, int band) const {
        return shown_[static_cast<std::size_t>(tap)][static_cast<std::size_t>(std::clamp(band, 0, kBands - 1))];
    }
    // Brightness at a spectral position 0..1 (interpolated).
    float levelAt(StageTap tap, float spec) const;
    // Loudest band of a stage, 0..1; near zero when the stage is silent.
    float energy(StageTap tap) const { return energy_[static_cast<std::size_t>(tap)]; }
    // True if any stage is still visibly lit (lets the bench stop repainting when idle).
    bool lit() const { return lit_; }

  private:
    void analyse(Model& model, StageTap tap);

    using Bands = std::array<float, kBands>;
    std::unique_ptr<hba::dsp::RealFft<kFftSize>> fft_;
    std::unique_ptr<std::array<float, kFftSize>> window_, re_, im_, mag_;
    std::array<Bands, kStageTapCount> target_{};
    std::array<Bands, kStageTapCount> shown_{};
    std::array<float, kStageTapCount> energy_{};
    std::array<std::uint64_t, kStageTapCount> seen_{}; // frames written when each tap was last analysed
    int phase_ = 0;
    bool lit_ = false;
};

} // namespace vl::ui
