// SPDX-License-Identifier: GPL-3.0-or-later
// The spectrum an effect's off-screen harness shows: of the sound its engine takes or plays, measured as the open
// plug-in measures it.
#pragma once

#include <hba/dsp/band_spectrum.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace hba::kit {

template <std::size_t Bands> class SnapshotSpectrum {
    static constexpr int kOrder = 12; // StereoAnalysisChannel's
    static constexpr std::size_t kWindow = std::size_t{1} << kOrder;

  public:
    // Takes one frame's block and fills `bandsDb`.
    void show(const float* left, const float* right, int frames, double sampleRate, std::array<float, Bands>& bandsDb) {
        for (int i = 0; i < frames; ++i) {
            left_[newest_ = (newest_ + 1) % kWindow] = left[i];
            right_[newest_] = right[i];
        }
        const auto read = [this](const auto& side) {
            return
                [this, &side](int ago) { return side[(newest_ + kWindow - static_cast<std::size_t>(ago)) % kWindow]; };
        };
        spectrum_.measure(read(left_), read(right_), sampleRate, static_cast<float>(frames / sampleRate), bandsDb);
    }

  private:
    hba::dsp::BandSpectrum<kOrder, static_cast<int>(Bands)> spectrum_;
    std::array<float, kWindow> left_{}, right_{};
    std::size_t newest_ = 0;
};

} // namespace hba::kit
