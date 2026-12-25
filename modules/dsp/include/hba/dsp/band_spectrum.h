// SPDX-License-Identifier: GPL-3.0-or-later
// A stereo signal's spectrum as the editors draw it: Hann windowed, the louder bin of each log-spaced band from 20 Hz
// to 20 kHz, falling at a steady rate. An open plug-in's analyser and the off-screen harness both read it here, so a
// picture of a sound is the same in each.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/stft.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace hba::dsp {

// Construction allocates; measure() belongs to a UI thread.
template <int FftOrder, int Bands> class BandSpectrum {
    static_assert(FftOrder >= 6 && FftOrder <= 16, "FftOrder must be in [6, 16]: RealFft's smallest size is 64");
    static_assert(Bands >= 1, "Bands must be >= 1");

  public:
    static constexpr int kFftSize = 1 << FftOrder;
    static constexpr float kFloorDb = -100.0f;
    static constexpr float kCeilingDb = 60.0f; // so a reading falls from a sample that is infinite
    static constexpr float kFallDbPerSecond = 40.0f;

    static float linearToDb(float linear) noexcept {
        return linear > 1.0e-5f ? std::min(20.0f * std::log10(linear), kCeilingDb) : kFloorDb;
    }

    BandSpectrum() {
        fft_.prepare(kFftSize);
        // A symmetric Hann scaled to a mean of 1, so a sine centred on a bin reads its amplitude there.
        window_.resize(static_cast<std::size_t>(kFftSize));
        const double span = static_cast<double>(kFftSize - 1);
        for (int i = 0; i < kFftSize; ++i)
            window_[static_cast<std::size_t>(i)] =
                static_cast<float>((1.0 - std::cos(2.0 * kPi * static_cast<double>(i) / span)) * kFftSize / span);
        for (auto* buffer : {&timeL_, &timeR_, &scratchRe_, &scratchIm_})
            buffer->assign(static_cast<std::size_t>(kFftSize), 0.0f);
        for (auto* bins : {&reL_, &imL_, &reR_, &imR_})
            bins->assign(static_cast<std::size_t>(kFftSize / 2 + 1), 0.0f);
        spectrum_.fill(kFloorDb);
        for (int edge = 0; edge <= Bands; ++edge)
            edgeHz_[static_cast<std::size_t>(edge)] =
                20.0 * std::pow(1000.0, static_cast<double>(edge) / static_cast<double>(Bands));
    }

    // `left(ago)` and `right(ago)` are the samples `ago` before the newest, 0..kFftSize - 1; `seconds` is the time
    // since the previous call.
    template <typename Left, typename Right>
    void measure(Left&& left, Right&& right, double sampleRate, float seconds,
                 std::array<float, static_cast<std::size_t>(Bands)>& bandsDb) {
        for (int i = 0; i < kFftSize; ++i) {
            const int ago = kFftSize - 1 - i;
            const auto at = static_cast<std::size_t>(i);
            timeL_[at] = left(ago) * window_[at];
            timeR_[at] = right(ago) * window_[at];
        }
        fft_.forwardStereo(timeL_.data(), timeR_.data(), reL_.data(), imL_.data(), reR_.data(), imR_.data(),
                           scratchRe_.data(), scratchIm_.data());

        // A sine of amplitude A centred on a bin reads A N / 2 there through the unit-mean window.
        constexpr float scale = 2.0f / static_cast<float>(kFftSize);
        const double safeSr = sampleRate > 1000.0 ? sampleRate : 48000.0;
        const double binHz = safeSr / static_cast<double>(kFftSize);
        const int lastBin = kFftSize / 2 - 1;
        const float fall = kFallDbPerSecond * seconds;

        const auto binMag = [&](int bin) -> float {
            const auto b = static_cast<std::size_t>(bin);
            return std::sqrt(0.5f * (reL_[b] * reL_[b] + imL_[b] * imL_[b] + reR_[b] * reR_[b] + imR_[b] * imR_[b]));
        };

        const double invBinHz = 1.0 / binHz;
        for (int band = 0; band < Bands; ++band) {
            const double low = edgeHz_[static_cast<std::size_t>(band)] * invBinHz;
            const double high = edgeHz_[static_cast<std::size_t>(band + 1)] * invBinHz;
            float magnitude = 0.0f;
            if (high - low < 1.0) {
                const double centre = 0.5 * (low + high);
                const int bin = std::clamp(static_cast<int>(centre), 0, std::max(0, lastBin - 1));
                const auto fraction = static_cast<float>(std::clamp(centre - static_cast<double>(bin), 0.0, 1.0));
                magnitude = binMag(bin) * (1.0f - fraction) + binMag(bin + 1) * fraction;
            } else {
                const int first = std::clamp(static_cast<int>(low), 0, lastBin);
                const int last = std::clamp(static_cast<int>(high), first, lastBin);
                for (int bin = first; bin <= last; ++bin)
                    magnitude = std::max(magnitude, binMag(bin));
            }
            const auto idx = static_cast<std::size_t>(band);
            spectrum_[idx] = std::max(linearToDb(magnitude * scale), spectrum_[idx] - fall);
            bandsDb[idx] = spectrum_[idx];
        }
    }

    // Forgets what the bands are falling from.
    void reset() noexcept { spectrum_.fill(kFloorDb); }

  private:
    RealFft<kFftSize> fft_;
    std::vector<float> window_, timeL_, timeR_, scratchRe_, scratchIm_, reL_, imL_, reR_, imR_;
    std::array<double, static_cast<std::size_t>(Bands) + 1u> edgeHz_{};
    std::array<float, static_cast<std::size_t>(Bands)> spectrum_{};
};

} // namespace hba::dsp
