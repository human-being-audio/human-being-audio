// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/sample_reader.h>

#include <array>
#include <cstddef>
#include <cmath>

namespace tl {

// A constant group delay keeps a warped head in phase with the dry tape at every Mix setting.
class ToneOversampler {
    using Reader = hba::dsp::SampleReader;
    static constexpr int outer = Reader::kSeamHalfTaps;
    static constexpr int inner = Reader::kHalfTapsOf[1];

    template <int Radius> struct Stage {
        static constexpr std::size_t size = 2 * Radius;
        std::array<float, Radius> coefficients{};
        // Mirroring each write makes the whole symmetric FIR window contiguous.
        std::array<float, 2 * size> upHistory{}, downHistory{};
        std::array<float, Radius> evenHistory{};
        std::size_t upIndex = 0, downIndex = 0, evenIndex = 0;

        void prepare(const float* kernel) {
            double sum = 0.0;
            for (std::size_t i = 0; i < Radius; ++i) {
                coefficients[i] = kernel[(Radius - i) * Reader::kTableResolution - Reader::kTableResolution / 2];
                sum += 2.0 * coefficients[i];
            }
            for (auto& c : coefficients)
                c = static_cast<float>(c / sum);
        }

        void reset() noexcept HBA_NONBLOCKING {
            for (std::size_t i = 0; i < 2 * size; ++i)
                upHistory[i] = downHistory[i] = 0.0f;
            for (auto& x : evenHistory)
                x = 0.0f;
            upIndex = downIndex = evenIndex = 0;
        }

        float odd(const std::array<float, 2 * size>& history, std::size_t index) const noexcept HBA_NONBLOCKING {
            float sum = 0.0f;
            for (std::size_t i = 0; i < Radius; ++i) {
                const float pair = history[index + i] + history[index + size - 1 - i];
#if defined(__FP_FAST_FMAF)
                // Preserve the single rounding of the scalar filter when the loop vectorizes.
                sum = std::fma(coefficients[i], pair, sum);
#else
                sum += coefficients[i] * pair;
#endif
            }
            return sum;
        }

        void up(float x, float* pair) noexcept HBA_NONBLOCKING {
            upIndex = (upIndex + size - 1) % size;
            upHistory[upIndex] = upHistory[upIndex + size] = x;
            pair[0] = upHistory[upIndex + Radius];
            pair[1] = odd(upHistory, upIndex);
        }

        float down(const float* pair, float mix) noexcept HBA_NONBLOCKING {
            const float direct = evenHistory[evenIndex];
            evenHistory[evenIndex] = pair[0];
            evenIndex = (evenIndex + 1) % Radius;
            // The odd phase is half a sample later. Use the preceding window to centre it on the even phase.
            float result = direct;
            if (mix > 0.0f)
                result += 0.5f * mix * (odd(downHistory, downIndex) - direct);
            downIndex = (downIndex + size - 1) % size;
            downHistory[downIndex] = downHistory[downIndex + size] = pair[1];
            return result;
        }
    };

  public:
    void prepare(int factor, double rate) {
        fadeSamples_ = static_cast<int>(std::lround(rate * 0.003));
        factor_ = factor;
        const auto& table = Reader::sharedTable();
        base_.prepare(table.seamValue.data());
        middle_.prepare(table.value[1].data());
        top_.prepare(table.value[1].data());
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        base_.reset();
        middle_.reset();
        top_.reset();
        remaining_ = 0;
        primed_ = false;
    }

    int latencySamples() const noexcept HBA_NONBLOCKING {
        return 2 * outer + (factor_ >= 4 ? inner : 0) + (factor_ == 8 ? inner / 2 : 0);
    }

    void up(float x, float* out) noexcept HBA_NONBLOCKING {
        float two[2], four[4];
        base_.up(x, factor_ == 2 ? out : two);
        if (factor_ >= 4)
            for (int i = 0; i < 2; ++i)
                middle_.up(two[i], (factor_ == 4 ? out : four) + 2 * i);
        if (factor_ == 8)
            for (int i = 0; i < 4; ++i)
                top_.up(four[i], out + 2 * i);
    }

    float down(const float* in, bool changed) noexcept HBA_NONBLOCKING {
        // Untouched even samples are the original tape. Keep all branches warm for automation
        // and let the entire decimator impulse finish before taking just those samples.
        if (changed)
            remaining_ = latencySamples() + 1;
        const double target = remaining_ > 0 ? 1.0 : 0.0;
        if (remaining_ > 0)
            --remaining_;
        // At Nyquist an interpolated half sample can be zero even when both
        // neighbours are loud. Fade the reconstruction as well as the effect.
        if (!primed_) {
            blend_.snap(target);
            primed_ = true;
        } else if (target != blend_.target) {
            blend_.to(target, fadeSamples_);
        }
        const float mix = static_cast<float>(blend_.next());
        float two[2], four[4];
        if (factor_ == 8)
            for (int i = 0; i < 4; ++i)
                four[i] = top_.down(in + 2 * i, mix);
        if (factor_ >= 4)
            for (int i = 0; i < 2; ++i)
                two[i] = middle_.down((factor_ == 4 ? in : four) + 2 * i, mix);
        return base_.down(factor_ == 2 ? in : two, mix);
    }

  private:
    Stage<outer> base_;
    Stage<inner> middle_, top_;
    hba::dsp::Ramp blend_{};
    bool primed_ = false;
    int fadeSamples_ = 0;
    int factor_ = 4;
    int remaining_ = 0;
};

} // namespace tl
