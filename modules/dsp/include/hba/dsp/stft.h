// SPDX-License-Identifier: GPL-3.0-or-later
// Zero-allocation, [[clang::nonblocking]]-safe radix-2 Real/Stereo FFT and
// 4x overlap-add (Hann^2 COLA) Stereo STFT processor for Human Being Audio.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace hba::dsp {

// Fixed-capacity radix-2 Cooley-Tukey FFT supporting power-of-2 sizes in [64, MaxN].
// All twiddle and bit-reversal tables are computed once in prepare(); forward/inverse
// transforms are strictly zero-allocation and [[clang::nonblocking]].
template <int MaxN = 2048> class RealFft {
    static_assert((MaxN & (MaxN - 1)) == 0 && MaxN >= 64 && MaxN <= 65536, "MaxN must be a power of 2 in [64, 65536]");

  public:
    static constexpr int kMaxSize = MaxN;
    static constexpr int kMaxBins = MaxN / 2 + 1;
    static constexpr int kDefaultSize = MaxN < 1024 ? MaxN : 1024;

    RealFft() noexcept HBA_NONBLOCKING { prepare(kDefaultSize); }

    void prepare(int fftSize) noexcept HBA_NONBLOCKING {
        int n = 64;
        while (n < fftSize && n < MaxN)
            n <<= 1;
        size_ = n;
        const int half = n / 2;
        invSize_ = 1.0f / static_cast<float>(n);

        int bits = 0;
        for (int tmp = n; tmp > 1; tmp >>= 1)
            ++bits;

        swapCount_ = 0;
        for (int i = 0; i < n; ++i) {
            int rev = 0;
            int x = i;
            for (int b = 0; b < bits; ++b) {
                rev = (rev << 1) | (x & 1);
                x >>= 1;
            }
            bitRev_[static_cast<std::size_t>(i)] = static_cast<std::uint16_t>(rev);
            if (i < rev)
                swaps_[static_cast<std::size_t>(swapCount_++)] = {static_cast<std::uint16_t>(i),
                                                                  static_cast<std::uint16_t>(rev)};
        }

        // Precompute twiddle factors exp(-j * 2*pi*k / N) for the full stage at [half, n),
        // then downsample into contiguous stage slices [halfLen, 2*halfLen) so every butterfly stage reads stride 1.
        for (int k = 0; k < half; ++k) {
            const double angle = -kTwoPi * static_cast<double>(k) / static_cast<double>(n);
            twiddleRe_[static_cast<std::size_t>(half + k)] = static_cast<float>(std::cos(angle));
            twiddleIm_[static_cast<std::size_t>(half + k)] = static_cast<float>(std::sin(angle));
        }
        for (int h = half >> 1; h >= 1; h >>= 1) {
            for (int k = 0; k < h; ++k) {
                twiddleRe_[static_cast<std::size_t>(h + k)] = twiddleRe_[static_cast<std::size_t>(2 * h + 2 * k)];
                twiddleIm_[static_cast<std::size_t>(h + k)] = twiddleIm_[static_cast<std::size_t>(2 * h + 2 * k)];
            }
        }
    }

    int size() const noexcept HBA_NONBLOCKING { return size_; }
    int numBins() const noexcept HBA_NONBLOCKING { return size_ / 2 + 1; }

    // In-place complex FFT (inverse == false) or IFFT with 1/N scaling (inverse == true).
    void transformComplex(float* re, float* im, bool inverse) const noexcept HBA_NONBLOCKING {
        const int n = size_;
        for (int t = 0; t < swapCount_; ++t) {
            const auto [i, j] = swaps_[static_cast<std::size_t>(t)];
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
        if (inverse)
            transformBitReversed<true>(re, im, n);
        else
            transformBitReversed<false>(re, im, n);
    }

    // 2-for-1 stereo real-to-complex forward FFT: packs L + jR into one complex FFT,
    // then unpacks exact half-spectra (0..N/2) for Left and Right.
    void forwardStereo(const float* timeL, const float* timeR, float* reL, float* imL, float* reR, float* imR,
                       float* scratchRe, float* scratchIm) const noexcept HBA_NONBLOCKING {
        const int n = size_;
        const bool aliased = scratchRe == timeL || scratchRe == timeR || scratchIm == timeL || scratchIm == timeR;
        if (aliased) {
            for (int i = 0; i < n; ++i) {
                scratchRe[i] = timeL[i];
                scratchIm[i] = timeR[i];
            }
            transformComplex(scratchRe, scratchIm, false);
        } else {
            stages248Gather<false>(timeL, timeR, scratchRe, scratchIm, n);
            transformFromStage16<false>(scratchRe, scratchIm, n);
        }

        // DC and Nyquist bins are purely real for both real inputs.
        const int half = n / 2;
        reL[0] = scratchRe[0];
        imL[0] = 0.0f;
        reR[0] = scratchIm[0];
        imR[0] = 0.0f;

        reL[half] = scratchRe[half];
        imL[half] = 0.0f;
        reR[half] = scratchIm[half];
        imR[half] = 0.0f;

        for (int k = 1; k < half; ++k) {
            const int nk = n - k;
            const float zr1 = scratchRe[k];
            const float zi1 = scratchIm[k];
            const float zr2 = scratchRe[nk];
            const float zi2 = scratchIm[nk];

            reL[k] = 0.5f * (zr1 + zr2);
            imL[k] = 0.5f * (zi1 - zi2);
            reR[k] = 0.5f * (zi1 + zi2);
            imR[k] = 0.5f * (zr2 - zr1);
        }
    }

    // 2-for-1 stereo complex-to-real inverse FFT: packs modified half-spectra L[0..N/2]
    // and R[0..N/2] into Z = L + jR with exact Hermitian reconstruction and runs one IFFT.
    void inverseStereo(const float* reL, const float* imL, const float* reR, const float* imR, float* timeL,
                       float* timeR) const noexcept HBA_NONBLOCKING {
        const int n = size_;
        const int half = n / 2;
        const bool aliased = timeL == reL || timeL == imL || timeL == reR || timeL == imR || timeR == reL ||
                             timeR == imL || timeR == reR || timeR == imR;
        if (aliased) {
            timeL[0] = reL[0];
            timeR[0] = reR[0];
            timeL[half] = reL[half];
            timeR[half] = reR[half];
            for (int k = 1; k < half; ++k) {
                const int nk = n - k;
                const float rl = reL[k];
                const float il = imL[k];
                const float rr = reR[k];
                const float ir = imR[k];
                timeL[k] = rl - ir;
                timeR[k] = il + rr;
                timeL[nk] = rl + ir;
                timeR[nk] = rr - il;
            }
            transformComplex(timeL, timeR, true);
            return;
        }
        const auto* __restrict rev = bitRev_.data();
        timeL[rev[0]] = reL[0];
        timeR[rev[0]] = reR[0];
        timeL[rev[half]] = reL[half];
        timeR[rev[half]] = reR[half];

        for (int k = 1; k < half; ++k) {
            const int nk = n - k;
            const float rl = reL[k];
            const float il = imL[k];
            const float rr = reR[k];
            const float ir = imR[k];

            const auto rk = rev[k];
            const auto rnk = rev[nk];
            timeL[rk] = rl - ir;
            timeR[rk] = il + rr;
            timeL[rnk] = rl + ir;
            timeR[rnk] = rr - il;
        }
        transformBitReversed<true>(timeL, timeR, n);
    }

  private:
    template <bool Inverse>
    void stages248Block(float r0, float r1, float r2, float r3, float r4, float r5, float r6, float r7, float i0,
                        float i1, float i2, float i3, float i4, float i5, float i6, float i7, float* __restrict r,
                        float* __restrict i) const noexcept HBA_NONBLOCKING {
        const float wr4_1 = twiddleRe_[3];
        const float wi4_1 = Inverse ? -twiddleIm_[3] : twiddleIm_[3];
        const float wr8_1 = twiddleRe_[5];
        const float wi8_1 = Inverse ? -twiddleIm_[5] : twiddleIm_[5];
        const float wr8_2 = twiddleRe_[6];
        const float wi8_2 = Inverse ? -twiddleIm_[6] : twiddleIm_[6];
        const float wr8_3 = twiddleRe_[7];
        const float wi8_3 = Inverse ? -twiddleIm_[7] : twiddleIm_[7];

        // Stage 2 (wr = 1, wi = 0)
        const float a0r = r0 + r1, a0i = i0 + i1;
        const float a1r = r0 - r1, a1i = i0 - i1;
        const float a2r = r2 + r3, a2i = i2 + i3;
        const float a3r = r2 - r3, a3i = i2 - i3;
        const float a4r = r4 + r5, a4i = i4 + i5;
        const float a5r = r4 - r5, a5i = i4 - i5;
        const float a6r = r6 + r7, a6i = i6 + i7;
        const float a7r = r6 - r7, a7i = i6 - i7;

        // Stage 4
        const float b0r = a0r + a2r, b0i = a0i + a2i;
        const float b2r = a0r - a2r, b2i = a0i - a2i;
        const float t3r = wr4_1 * a3r - wi4_1 * a3i;
        const float t3i = wr4_1 * a3i + wi4_1 * a3r;
        const float b1r = a1r + t3r, b1i = a1i + t3i;
        const float b3r = a1r - t3r, b3i = a1i - t3i;

        const float b4r = a4r + a6r, b4i = a4i + a6i;
        const float b6r = a4r - a6r, b6i = a4i - a6i;
        const float t7r = wr4_1 * a7r - wi4_1 * a7i;
        const float t7i = wr4_1 * a7i + wi4_1 * a7r;
        const float b5r = a5r + t7r, b5i = a5i + t7i;
        const float b7r = a5r - t7r, b7i = a5i - t7i;

        // Stage 8
        r[0] = b0r + b4r;
        i[0] = b0i + b4i;
        r[4] = b0r - b4r;
        i[4] = b0i - b4i;
        const float u5r = wr8_1 * b5r - wi8_1 * b5i;
        const float u5i = wr8_1 * b5i + wi8_1 * b5r;
        r[1] = b1r + u5r;
        i[1] = b1i + u5i;
        r[5] = b1r - u5r;
        i[5] = b1i - u5i;
        const float u6r = wr8_2 * b6r - wi8_2 * b6i;
        const float u6i = wr8_2 * b6i + wi8_2 * b6r;
        r[2] = b2r + u6r;
        i[2] = b2i + u6i;
        r[6] = b2r - u6r;
        i[6] = b2i - u6i;
        const float u7r = wr8_3 * b7r - wi8_3 * b7i;
        const float u7i = wr8_3 * b7i + wi8_3 * b7r;
        r[3] = b3r + u7r;
        i[3] = b3i + u7i;
        r[7] = b3r - u7r;
        i[7] = b3i - u7i;
    }

    template <bool Inverse>
    void stages248InPlace(float* __restrict re, float* __restrict im, int n) const noexcept HBA_NONBLOCKING {
        for (int start = 0; start < n; start += 8) {
            float* __restrict r = re + start;
            float* __restrict i = im + start;
            stages248Block<Inverse>(r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], i[0], i[1], i[2], i[3], i[4], i[5],
                                    i[6], i[7], r, i);
        }
    }

    template <bool Inverse>
    void stages248Gather(const float* __restrict srcRe, const float* __restrict srcIm, float* __restrict dstRe,
                         float* __restrict dstIm, int n) const noexcept HBA_NONBLOCKING {
        const auto* __restrict rev = bitRev_.data();
        for (int start = 0; start < n; start += 8) {
            const auto j0 = rev[start + 0];
            const auto j1 = rev[start + 1];
            const auto j2 = rev[start + 2];
            const auto j3 = rev[start + 3];
            const auto j4 = rev[start + 4];
            const auto j5 = rev[start + 5];
            const auto j6 = rev[start + 6];
            const auto j7 = rev[start + 7];
            stages248Block<Inverse>(srcRe[j0], srcRe[j1], srcRe[j2], srcRe[j3], srcRe[j4], srcRe[j5], srcRe[j6],
                                    srcRe[j7], srcIm[j0], srcIm[j1], srcIm[j2], srcIm[j3], srcIm[j4], srcIm[j5],
                                    srcIm[j6], srcIm[j7], dstRe + start, dstIm + start);
        }
    }

    template <bool Inverse>
    void stageDynamic(float* __restrict re, float* __restrict im, int n, int len) const noexcept HBA_NONBLOCKING {
        const int halfLen = len >> 1;
        const float* __restrict twRe = twiddleRe_.data() + halfLen;
        const float* __restrict twIm = twiddleIm_.data() + halfLen;
        for (int start = 0; start < n; start += len) {
            float* __restrict rEven = re + start;
            float* __restrict iEven = im + start;
            float* __restrict rOdd = rEven + halfLen;
            float* __restrict iOdd = iEven + halfLen;
            for (int k = 0; k < halfLen; ++k) {
                const float wr = twRe[k];
                const float wi = Inverse ? -twIm[k] : twIm[k];
                const float orVal = rOdd[k];
                const float oiVal = iOdd[k];
                const float tr = wr * orVal - wi * oiVal;
                const float ti = wr * oiVal + wi * orVal;
                const float er = rEven[k];
                const float ei = iEven[k];
                rOdd[k] = er - tr;
                iOdd[k] = ei - ti;
                rEven[k] = er + tr;
                iEven[k] = ei + ti;
            }
        }
    }

    template <bool Inverse>
    void transformFromStage16(float* __restrict re, float* __restrict im, int n) const noexcept HBA_NONBLOCKING {
        for (int len = 16; len <= n; len <<= 1)
            stageDynamic<Inverse>(re, im, n, len);
        if constexpr (Inverse) {
            const float scale = invSize_;
            for (int i = 0; i < n; ++i) {
                re[i] *= scale;
                im[i] *= scale;
            }
        }
    }

    template <bool Inverse>
    void transformBitReversed(float* __restrict re, float* __restrict im, int n) const noexcept HBA_NONBLOCKING {
        stages248InPlace<Inverse>(re, im, n);
        transformFromStage16<Inverse>(re, im, n);
    }

    int swapCount_ = 0;
    int size_ = kDefaultSize;
    float invSize_ = 1.0f / static_cast<float>(kDefaultSize);
    // Bit reversal is an involution. Fixed points need no work and each remaining index occurs in one pair.
    struct Swap {
        std::uint16_t first, second;
    };
    std::array<Swap, MaxN / 2> swaps_{};
    std::array<std::uint16_t, MaxN> bitRev_{};
    std::array<float, MaxN> twiddleRe_{};
    std::array<float, MaxN> twiddleIm_{};
};

// 4x overlap-add (Hann analysis * Hann synthesis, COLA gain = 2/3) Stereo STFT
// with optional sample-aligned stereo Sidechain Carrier analysis.
// Exact end-to-end pass-through latency is strictly `fftSize` samples (unity < -110 dB).
template <int MaxN = 2048> class StereoStft {
  public:
    static constexpr int kMaxSize = MaxN;
    static constexpr int kMaxBins = MaxN / 2 + 1;
    static constexpr int kDefaultSize = MaxN < 1024 ? MaxN : 1024;

    StereoStft() noexcept HBA_NONBLOCKING { prepare(kDefaultSize); }

    struct FrameBuffers {
        float* reL = nullptr;
        float* imL = nullptr;
        float* reR = nullptr;
        float* imR = nullptr;
        const float* scReL = nullptr;
        const float* scImL = nullptr;
        const float* scReR = nullptr;
        const float* scImR = nullptr;
        int numBins = 0;
        int fftSize = 0;
        int hopSize = 0;
        bool hasSidechain = false;
    };

    void prepare(int fftSize) noexcept HBA_NONBLOCKING {
        fft_.prepare(fftSize);
        size_ = fft_.size();
        hop_ = size_ / 4;
        mask_ = size_ - 1;

        // Periodic Hann analysis & synthesis windows; with 4x overlap, sum(w^2) == 1.5 exactly.
        const double invN = 1.0 / static_cast<double>(size_);
        for (int i = 0; i < size_; ++i) {
            const float w = static_cast<float>(0.5 * (1.0 - std::cos(kTwoPi * static_cast<double>(i) * invN)));
            anaWin_[static_cast<std::size_t>(i)] = w;
            synWin_[static_cast<std::size_t>(i)] = w * (2.0f / 3.0f);
        }
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : inL_)
            x = 0.0f;
        for (auto& x : inR_)
            x = 0.0f;
        for (auto& x : scInL_)
            x = 0.0f;
        for (auto& x : scInR_)
            x = 0.0f;
        for (auto& x : outL_)
            x = 0.0f;
        for (auto& x : outR_)
            x = 0.0f;
        pos_ = 0;
        hopCounter_ = 0;
    }

    int fftSize() const noexcept HBA_NONBLOCKING { return size_; }
    int hopSize() const noexcept HBA_NONBLOCKING { return hop_; }
    int latencySamples() const noexcept HBA_NONBLOCKING { return size_; }

    // Processes one stereo sample (and optional stereo sidechain sample).
    // Invokes `processFrame(FrameBuffers&)` every `hopSize()` samples.
    template <typename FrameFn>
    void processSample(float inL, float inR, float scL, float scR, bool analyzeSidechain, float& outL, float& outR,
                       FrameFn&& processFrame) noexcept HBA_NONBLOCKING {
        const auto p = static_cast<std::size_t>(pos_);
        outL = outL_[p];
        outR = outR_[p];
        outL_[p] = 0.0f;
        outR_[p] = 0.0f;

        inL_[p] = std::isfinite(inL) ? inL : 0.0f;
        inR_[p] = std::isfinite(inR) ? inR : 0.0f;
        scInL_[p] = std::isfinite(scL) ? scL : 0.0f;
        scInR_[p] = std::isfinite(scR) ? scR : 0.0f;

        pos_ = (pos_ + 1) & mask_;
        ++hopCounter_;

        if (hopCounter_ >= hop_) [[unlikely]] {
            hopCounter_ = 0;
            runHop(analyzeSidechain, processFrame);
        }
    }

    // Analysis-only hop: windows the input and runs the forward stereo FFT without inverse FFT or OLA synthesis.
    template <typename FrameFn>
    void analyzeSample(float inL, float inR, FrameFn&& analyzeFrame) noexcept HBA_NONBLOCKING {
        const auto p = static_cast<std::size_t>(pos_);
        inL_[p] = std::isfinite(inL) ? inL : 0.0f;
        inR_[p] = std::isfinite(inR) ? inR : 0.0f;

        pos_ = (pos_ + 1) & mask_;
        ++hopCounter_;

        if (hopCounter_ >= hop_) [[unlikely]] {
            hopCounter_ = 0;
            runAnalyzeHop(analyzeFrame);
        }
    }

  private:
    template <typename FrameFn>
#if defined(__clang__) || defined(__GNUC__)
    __attribute__((noinline))
#elif defined(_MSC_VER)
    __declspec(noinline)
#endif
    void runHop(bool analyzeSidechain, FrameFn&& processFrame) noexcept HBA_NONBLOCKING {
        windowRing(inL_.data(), inR_.data(), timeL_.data(), timeR_.data());

        fft_.forwardStereo(timeL_.data(), timeR_.data(), reL_.data(), imL_.data(), reR_.data(), imR_.data(),
                           scratchRe_.data(), scratchIm_.data());

        if (analyzeSidechain) {
            windowRing(scInL_.data(), scInR_.data(), timeL_.data(), timeR_.data());
            fft_.forwardStereo(timeL_.data(), timeR_.data(), scReL_.data(), scImL_.data(), scReR_.data(),
                               scImR_.data(), scratchRe_.data(), scratchIm_.data());
        }

        FrameBuffers fb;
        fb.reL = reL_.data();
        fb.imL = imL_.data();
        fb.reR = reR_.data();
        fb.imR = imR_.data();
        fb.scReL = analyzeSidechain ? scReL_.data() : nullptr;
        fb.scImL = analyzeSidechain ? scImL_.data() : nullptr;
        fb.scReR = analyzeSidechain ? scReR_.data() : nullptr;
        fb.scImR = analyzeSidechain ? scImR_.data() : nullptr;
        fb.numBins = fft_.numBins();
        fb.fftSize = size_;
        fb.hopSize = hop_;
        fb.hasSidechain = analyzeSidechain;

        processFrame(fb);

        fft_.inverseStereo(reL_.data(), imL_.data(), reR_.data(), imR_.data(), timeL_.data(), timeR_.data());

        overlapAddRing(timeL_.data(), timeR_.data(), outL_.data(), outR_.data());
    }

    template <typename FrameFn>
#if defined(__clang__) || defined(__GNUC__)
    __attribute__((noinline))
#elif defined(_MSC_VER)
    __declspec(noinline)
#endif
    void runAnalyzeHop(FrameFn&& analyzeFrame) noexcept HBA_NONBLOCKING {
        windowRing(inL_.data(), inR_.data(), timeL_.data(), timeR_.data());

        fft_.forwardStereo(timeL_.data(), timeR_.data(), reL_.data(), imL_.data(), reR_.data(), imR_.data(),
                           scratchRe_.data(), scratchIm_.data());

        FrameBuffers fb;
        fb.reL = reL_.data();
        fb.imL = imL_.data();
        fb.reR = reR_.data();
        fb.imR = imR_.data();
        fb.numBins = fft_.numBins();
        fb.fftSize = size_;
        fb.hopSize = hop_;
        fb.hasSidechain = false;

        analyzeFrame(fb);
    }
    // Windows a stereo ring buffer starting at pos_ in two contiguous runs so the loops vectorise without masking.
    void windowRing(const float* __restrict srcL, const float* __restrict srcR, float* __restrict dstL,
                    float* __restrict dstR) const noexcept HBA_NONBLOCKING {
        const float* __restrict w = anaWin_.data();
        const int pos = pos_;
        const int first = size_ - pos;
        for (int i = 0; i < first; ++i) {
            const float wi = w[i];
            dstL[i] = srcL[pos + i] * wi;
            dstR[i] = srcR[pos + i] * wi;
        }
        for (int i = 0; i < pos; ++i) {
            const float wi = w[first + i];
            dstL[first + i] = srcL[i] * wi;
            dstR[first + i] = srcR[i] * wi;
        }
    }

    // Overlap-adds a stereo synthesis frame into the output ring starting at pos_ in two contiguous runs.
    void overlapAddRing(const float* __restrict srcL, const float* __restrict srcR, float* __restrict dstL,
                        float* __restrict dstR) const noexcept HBA_NONBLOCKING {
        const float* __restrict w = synWin_.data();
        const int pos = pos_;
        const int first = size_ - pos;
        for (int i = 0; i < first; ++i) {
            const float wi = w[i];
            dstL[pos + i] += srcL[i] * wi;
            dstR[pos + i] += srcR[i] * wi;
        }
        for (int i = 0; i < pos; ++i) {
            const float wi = w[first + i];
            dstL[i] += srcL[first + i] * wi;
            dstR[i] += srcR[first + i] * wi;
        }
    }
    int size_ = kDefaultSize;
    int hop_ = kDefaultSize / 4;
    int mask_ = kDefaultSize - 1;
    int pos_ = 0;
    int hopCounter_ = 0;
    RealFft<MaxN> fft_{};

    std::array<float, MaxN> anaWin_{};
    std::array<float, MaxN> synWin_{};
    std::array<float, MaxN> inL_{};
    std::array<float, MaxN> inR_{};
    std::array<float, MaxN> scInL_{};
    std::array<float, MaxN> scInR_{};
    std::array<float, MaxN> outL_{};
    std::array<float, MaxN> outR_{};

    std::array<float, MaxN> timeL_{};
    std::array<float, MaxN> timeR_{};
    std::array<float, MaxN> scratchRe_{};
    std::array<float, MaxN> scratchIm_{};

    std::array<float, kMaxBins> reL_{};
    std::array<float, kMaxBins> imL_{};
    std::array<float, kMaxBins> reR_{};
    std::array<float, kMaxBins> imR_{};
    std::array<float, kMaxBins> scReL_{};
    std::array<float, kMaxBins> scImL_{};
    std::array<float, kMaxBins> scReR_{};
    std::array<float, kMaxBins> scImR_{};
};

} // namespace hba::dsp
