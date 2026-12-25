// SPDX-License-Identifier: GPL-3.0-or-later
// Shared lock-free multi-channel audio capture ring + stereo goniometer + Hann RMS log spectrum.
#pragma once

#include <hba/dsp/band_spectrum.h>

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <vector>

namespace hba::host {

// The audio thread only calls pushChannels(). Everything else, construction included (it allocates),
// belongs to the UI thread: drainQueue() moves queued samples into the history ring, then history(),
// computeStereo() and computeSpectrum() read it. computeSpectrum() and updatePeakMeters() report
// dB with a floor of kFloorDb and fall at the k*FallDbPerSecond rates; `seconds` is the time since the
// previous call.
template <int NumChannels, int QueueSize, int HistorySize, int FftOrder, int SpectrumBands> class StereoAnalyzerBase {
    static_assert(NumChannels >= 1, "NumChannels must be >= 1");
    static_assert(QueueSize >= 1, "QueueSize must be >= 1");
    static_assert(HistorySize >= 1 && (HistorySize & (HistorySize - 1)) == 0, "HistorySize must be a power of 2");
    static_assert(FftOrder >= 2 && FftOrder <= 16, "FftOrder must be in [2, 16]");
    static_assert((1 << FftOrder) <= HistorySize, "HistorySize must hold one FFT window (1 << FftOrder samples)");
    static_assert(SpectrumBands >= 1, "SpectrumBands must be >= 1");

  public:
    static constexpr int kQueueSize = QueueSize;
    static constexpr int kHistorySize = HistorySize;
    static constexpr int kFftOrder = FftOrder;
    static constexpr int kFftSize = 1 << FftOrder;
    static constexpr int kSpectrumBands = SpectrumBands;
    using Spectrum = hba::dsp::BandSpectrum<std::max(FftOrder, 6), SpectrumBands>;
    static constexpr float kFloorDb = Spectrum::kFloorDb;
    static constexpr float kCeilingDb = Spectrum::kCeilingDb;
    static constexpr float kMeterFallDbPerSecond = 30.0f;

    StereoAnalyzerBase() : queue_(kQueueSize) {
        for (auto& ch : queued_)
            ch.assign(static_cast<std::size_t>(kQueueSize), 0.0f);
        for (auto& ch : history_)
            ch.assign(static_cast<std::size_t>(kHistorySize), 0.0f);
    }

    static float linearToDb(float linear) noexcept { return Spectrum::linearToDb(linear); }

    // Audio thread: lock-free copy of `NumChannels` pointers into the FIFO. A null channel fills with 0, or
    // with the mean of sumLeftCh and sumRightCh if it is fallbackSumChannel. Samples that do not fit are dropped.
    void pushChannels(const std::array<const float*, NumChannels>& sources, int numSamples, int fallbackSumChannel = -1,
                      int sumLeftCh = 0, int sumRightCh = 1) noexcept {
        const auto scope = queue_.write(std::min(numSamples, queue_.getFreeSpace()));
        const bool canSum = sumLeftCh >= 0 && sumLeftCh < NumChannels && sumRightCh >= 0 && sumRightCh < NumChannels;
        for (int ch = 0; ch < NumChannels; ++ch) {
            auto* dst = queued_[static_cast<std::size_t>(ch)].data();
            const float* src = sources[static_cast<std::size_t>(ch)];
            if (src == nullptr) {
                const float* l =
                    (ch == fallbackSumChannel && canSum) ? sources[static_cast<std::size_t>(sumLeftCh)] : nullptr;
                const float* r =
                    (ch == fallbackSumChannel && canSum) ? sources[static_cast<std::size_t>(sumRightCh)] : nullptr;
                if (l != nullptr && r != nullptr) {
                    for (int i = 0; i < scope.blockSize1; ++i)
                        dst[scope.startIndex1 + i] = 0.5f * (l[i] + r[i]);
                    for (int i = 0; i < scope.blockSize2; ++i)
                        dst[scope.startIndex2 + i] = 0.5f * (l[scope.blockSize1 + i] + r[scope.blockSize1 + i]);
                } else {
                    std::fill_n(dst + scope.startIndex1, scope.blockSize1, 0.0f);
                    std::fill_n(dst + scope.startIndex2, scope.blockSize2, 0.0f);
                }
            } else {
                std::copy_n(src, scope.blockSize1, dst + scope.startIndex1);
                std::copy_n(src + scope.blockSize1, scope.blockSize2, dst + scope.startIndex2);
            }
        }
    }

    // UI thread: raises peakLeft / peakRight to the linear peak of the drained samples (never lowers them).
    void drainQueue(int leftCh, int rightCh, float& peakLeft, float& peakRight) {
        const auto scope = queue_.read(queue_.getNumReady());
        const auto take = [&](int start, int count) {
            for (int i = 0; i < count; ++i) {
                const auto from = static_cast<std::size_t>(start + i);
                const auto to = static_cast<std::size_t>(historyWrite_);
                for (std::size_t ch = 0; ch < static_cast<std::size_t>(NumChannels); ++ch)
                    history_[ch][to] = queued_[ch][from];
                peakLeft = std::max(peakLeft, std::abs(history_[static_cast<std::size_t>(leftCh)][to]));
                peakRight = std::max(peakRight, std::abs(history_[static_cast<std::size_t>(rightCh)][to]));
                historyWrite_ = (historyWrite_ + 1) & (kHistorySize - 1);
            }
        };
        take(scope.startIndex1, scope.blockSize1);
        take(scope.startIndex2, scope.blockSize2);
    }

    // UI thread: forgets everything heard so far. While nothing drains it the queue keeps the oldest samples it was
    // given, so an editor that opens starts from here rather than from the sound of when the last one closed.
    void discard() noexcept {
        queue_.read(queue_.getNumReady());
        for (auto& ch : history_)
            std::ranges::fill(ch, 0.0f);
        spectrum_.reset();
        peakLeftDb_ = peakRightDb_ = kFloorDb;
    }

    float history(int channel, int samplesAgo) const noexcept {
        const int idx = (historyWrite_ - 1 - samplesAgo) & (kHistorySize - 1);
        return history_[static_cast<std::size_t>(channel)][static_cast<std::size_t>(idx)];
    }

    template <std::size_t GonioPoints>
    void computeStereo(int leftCh, int rightCh, std::array<float, GonioPoints>& gonioL,
                       std::array<float, GonioPoints>& gonioR, float& correlationOut) const {
        constexpr int stride = 8;
        static_assert(GonioPoints * stride <= static_cast<std::size_t>(HistorySize),
                      "HistorySize must hold stride * GonioPoints samples, or the read wraps around the ring");
        for (int i = 0; i < static_cast<int>(GonioPoints); ++i) {
            const int ago = (static_cast<int>(GonioPoints) - 1 - i) * stride;
            gonioL[static_cast<std::size_t>(i)] = history(leftCh, ago);
            gonioR[static_cast<std::size_t>(i)] = history(rightCh, ago);
        }
        double sumLR = 0.0, sumL = 0.0, sumR = 0.0;
        const int corrSamples = std::min(4096, kHistorySize);
        for (int ago = 0; ago < corrSamples; ++ago) {
            const double l = history(leftCh, ago);
            const double r = history(rightCh, ago);
            sumLR += l * r;
            sumL += l * l;
            sumR += r * r;
        }
        const double energy = std::sqrt(sumL * sumR);
        correlationOut = energy > 1.0e-9 ? static_cast<float>(sumLR / energy) : 0.0f;
    }

    void computeSpectrum(int leftCh, int rightCh, double sampleRate, float seconds,
                         std::array<float, static_cast<std::size_t>(SpectrumBands)>& outBandsDb) {
        static_assert(FftOrder >= 6, "A spectrum needs FftOrder >= 6: hba::dsp::RealFft's smallest size");
        spectrum_.measure([&](int ago) { return history(leftCh, ago); }, [&](int ago) { return history(rightCh, ago); },
                          sampleRate, seconds, outBandsDb);
    }

    void updatePeakMeters(float peakLeft, float peakRight, float seconds, float& outLeftDb,
                          float& outRightDb) noexcept {
        const float fall = kMeterFallDbPerSecond * seconds;
        peakLeftDb_ = std::max(linearToDb(peakLeft), peakLeftDb_ - fall);
        peakRightDb_ = std::max(linearToDb(peakRight), peakRightDb_ - fall);
        outLeftDb = peakLeftDb_;
        outRightDb = peakRightDb_;
    }

  private:
    juce::AbstractFifo queue_;
    std::array<std::vector<float>, static_cast<std::size_t>(NumChannels)> queued_;
    std::array<std::vector<float>, static_cast<std::size_t>(NumChannels)> history_;
    int historyWrite_ = 0;

    // An analyzer that only meters (FftOrder under 6) draws no spectrum, so its unused one is the smallest.
    Spectrum spectrum_;
    float peakLeftDb_ = kFloorDb;
    float peakRightDb_ = kFloorDb;
};

} // namespace hba::host
